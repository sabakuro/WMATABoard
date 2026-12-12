#pragma once

#include <Preferences.h>
#include <array>
#include <cstddef>
#include <cstdint>

class BoardLog
{
public:
  // Open flash storage, recover the next sequence number, and replay saved errors oldest first.
  void begin();
  bool clear();

  // Store a compact error record when flash is available and print it to Serial.
  void write(uint16_t code, uint32_t utcSeconds, const char *file, const char *message);

private:
  // Keep up to 64 errors in flash. Once full, replace the oldest entry.
  static constexpr unsigned capacity = 64;
  static constexpr uint8_t formatVersion = 1;

  struct Header
  {
    uint32_t sequence;     // Orders records across reboots and identifies the oldest slot.
    uint32_t uptimeMs;     // Milliseconds since boot when the error was logged.
    uint32_t utcSeconds;   // Seconds since the Unix epoch in UTC, or zero if unsynchronized.
    uint16_t code;         // Numeric error code. For example, 2 prints as E-0002.
    uint8_t version;       // Version of the saved record format.
    uint8_t filenameLength; // Bytes of filename before the error message starts.
  };
  static_assert(sizeof(Header) == 16, "Unexpected packed log header layout");

  static constexpr std::size_t maxTextLength = 95;
  struct Record
  {
    Header header;
    char text[maxTextLength];
    std::size_t textLength;
  };

  static_assert(offsetof(Record, text) == sizeof(Header), "Log text must follow its header");

  // Build the flash key for a slot, such as log03 for slot 3.
  static void slotKey(unsigned slot, char (&key)[8]);

  // Load a slot and return true if it contains a valid record in the current format.
  bool read(unsigned slot, Record &record);

  // Reconstruct a readable error line from the stored fields and write it to Serial.
  static void print(const Record &record);

  Preferences storage;
  std::array<uint32_t, capacity> sequences{};
  uint32_t next = 1;
  bool ready = false;
};
