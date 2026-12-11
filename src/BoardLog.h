#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <cstdio>

class BoardLog
{
public:
  void begin()
  {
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
    Serial.println("Onboard log (oldest first):");
    for (unsigned slot : slots)
    {
      Record record{};
      if (sequences[slot] != 0 && read(slot, record))
        print(record);
    }
  }

  void write(uint16_t code, uint32_t utcSeconds, const char *file, const char *message)
  {
    Record record{};
    auto &header = record.header;
    header.sequence = next;
    header.uptimeMs = millis();
    header.utcSeconds = utcSeconds;
    header.code = code;
    header.version = formatVersion;
    header.fileLength = std::min<std::size_t>(std::strlen(file), 24);

    const auto messageLength = std::min(std::strlen(message),
                                        maxTextLength - header.fileLength);
    std::memcpy(record.text, file, header.fileLength);
    std::memcpy(record.text + header.fileLength, message, messageLength);
    record.textLength = header.fileLength + messageLength;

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
        Serial.println("Could not save onboard log entry");
    }
    print(record);
  }

private:
  static constexpr unsigned capacity = 64;
  static constexpr uint8_t formatVersion = 1;

  struct Header
  {
    uint32_t sequence;
    uint32_t uptimeMs;
    uint32_t utcSeconds;
    uint16_t code;
    uint8_t version;
    uint8_t fileLength;
  };
  static_assert(sizeof(Header) == 16, "Unexpected packed log header layout");

  struct LegacyRecord
  {
    uint32_t sequence;
    uint32_t uptimeMs;
    char message[104];
  };

  // Compact records are always shorter than the old fixed-size format.
  static constexpr std::size_t maxTextLength = sizeof(LegacyRecord) - sizeof(Header) - 1;
  struct Record
  {
    Header header;
    char text[sizeof(LegacyRecord::message)];
    std::size_t textLength;
  };

  static_assert(offsetof(Record, text) == sizeof(Header), "Log text must follow its header");

  static void slotKey(unsigned slot, char (&key)[8])
  {
    std::snprintf(key, sizeof(key), "log%02u", slot);
  }

  bool read(unsigned slot, Record &record)
  {
    char key[8];
    slotKey(slot, key);
    if (!storage.isKey(key))
      return false;

    const auto length = storage.getBytes(key, &record, sizeof(LegacyRecord));
    if (length == sizeof(LegacyRecord))
    {
      // Both formats start with sequence and uptime. Move the old text past the new header.
      const auto *bytes = reinterpret_cast<const char *>(&record);
      std::memmove(record.text, bytes + offsetof(LegacyRecord, message), sizeof(LegacyRecord::message));
      record.header.version = 0;
      record.textLength = sizeof(LegacyRecord::message);
      return record.header.sequence != 0;
    }

    if (length < sizeof(Header) || length > sizeof(Header) + maxTextLength)
      return false;

    record.textLength = length - sizeof(Header);
    if (record.header.version != formatVersion || record.header.sequence == 0 ||
        record.header.fileLength > record.textLength)
      return false;

    return true;
  }

  static void print(const Record &record)
  {
    const auto &header = record.header;
    if (header.version == 0)
    {
      Serial.printf("[%lu ms] %.*s\n", static_cast<unsigned long>(header.uptimeMs),
                    static_cast<int>(record.textLength), record.text);
      return;
    }

    char timestamp[21] = "UTC-unsynced";
    const std::time_t seconds = header.utcSeconds;
    std::tm utc{};
    if (seconds > 0 && gmtime_r(&seconds, &utc) != nullptr)
      std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%SZ", &utc);

    Serial.printf("[%lu ms] %s E-%04u %.*s %.*s\n",
                  static_cast<unsigned long>(header.uptimeMs), timestamp,
                  static_cast<unsigned>(header.code), static_cast<int>(header.fileLength),
                  record.text, static_cast<int>(record.textLength - header.fileLength),
                  record.text + header.fileLength);
  }

  Preferences storage;
  std::array<uint32_t, capacity> sequences{};
  uint32_t next = 1;
  bool ready = false;
};
