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
  void begin();

  void write(uint16_t code, uint32_t utcSeconds, const char *file, const char *message);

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

  bool read(unsigned slot, Record &record);

  static void print(const Record &record);

  Preferences storage;
  std::array<uint32_t, capacity> sequences{};
  uint32_t next = 1;
  bool ready = false;
};
