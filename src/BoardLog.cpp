#include "BoardLog.h"

#include <Arduino.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

void BoardLog::begin()
{
  Serial.println("\n--- Saved errors (oldest first) ---");
  ready = storage.begin("board-log");
  if (!ready)
  {
    Serial.println("Could not open onboard log");
    return;
  }

  std::array<unsigned, capacity> slots{};
  for (unsigned slot = 0; slot < capacity; ++slot)
  {
    slots[slot] = slot;
    Record record{};
    if (read(slot, record))
    {
      sequences[slot] = record.header.sequence;
      next = std::max(next, record.header.sequence + 1);
    }
  }

  std::sort(slots.begin(), slots.end(), [this](unsigned a, unsigned b) {
    return sequences[a] < sequences[b];
  });
  if (sequences[slots.back()] == 0)
    Serial.println("No saved errors.");
  for (unsigned slot : slots)
  {
    Record record{};
    if (sequences[slot] != 0 && read(slot, record))
      print(record);
  }
}

bool BoardLog::clear()
{
  if (!ready || !storage.clear())
    return false;

  sequences.fill(0);
  next = 1;
  return true;
}

void BoardLog::write(uint16_t code, uint32_t utcSeconds, const char *file, const char *message)
{
  Record record{};
  auto &header = record.header;
  header.sequence = next;
  header.uptimeMs = millis();
  header.utcSeconds = utcSeconds;
  header.code = code;
  header.version = formatVersion;
  header.filenameLength = std::min<std::size_t>(std::strlen(file), 24);

  const auto messageLength = std::min(std::strlen(message),
                                      maxTextLength - header.filenameLength);
  std::memcpy(record.text, file, header.filenameLength);
  std::memcpy(record.text + header.filenameLength, message, messageLength);
  record.textLength = header.filenameLength + messageLength;

  Serial.print("\n[ERROR] ");
  if (ready)
  {
    // Prefer a free slot; once full, replace the oldest saved entry.
    auto oldest = std::min_element(sequences.begin(), sequences.end());
    char key[8];
    slotKey(static_cast<unsigned>(oldest - sequences.begin()), key);

    const auto length = sizeof(header) + record.textLength;
    if (storage.putBytes(key, &record, length) == length)
      *oldest = next++;
    else
      Serial.print("(not saved) ");
  }
  print(record);
}

void BoardLog::slotKey(unsigned slot, char (&key)[8])
{
  std::snprintf(key, sizeof(key), "log%02u", slot);
}

bool BoardLog::read(unsigned slot, Record &record)
{
  char key[8];
  slotKey(slot, key);
  if (!storage.isKey(key))
    return false;

  const auto length = storage.getBytesLength(key);
  if (length < sizeof(Header) || length > sizeof(Header) + maxTextLength)
    return false;
  if (storage.getBytes(key, &record, length) != length)
    return false;

  record.textLength = length - sizeof(Header);
  if (record.header.version != formatVersion || record.header.sequence == 0 ||
      record.header.filenameLength > record.textLength)
    return false;

  return true;
}

void BoardLog::print(const Record &record)
{
  const auto &header = record.header;
  char timestamp[21] = "UTC-unsynced";
  const std::time_t seconds = header.utcSeconds;
  std::tm utc{};
  if (seconds > 0 && gmtime_r(&seconds, &utc) != nullptr)
    std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%SZ", &utc);

  Serial.printf("[%lu ms] %s E-%04u %.*s %.*s\n",
                static_cast<unsigned long>(header.uptimeMs), timestamp,
                static_cast<unsigned>(header.code), static_cast<int>(header.filenameLength),
                record.text, static_cast<int>(record.textLength - header.filenameLength),
                record.text + header.filenameLength);
}
