#pragma once

#include "BoardLog.h"

#include <cstdlib>
#include <cstring>
#include <ctime>

class ErrorLog
{
public:
  explicit ErrorLog(BoardLog &boardLog) : boardLog(boardLog) {}

  // Callers supply a literal in E-NNNN format so codes are searchable in source.
  void log(const char (&code)[7], const char *file, const char *message)
  {
    const std::time_t now = std::time(nullptr);
    // Treat the ESP32's epoch-based clock as unsynchronized until network time is available.
    constexpr std::time_t earliestValidTime = 1577836800; // 2020-01-01 UTC
    const uint32_t utcSeconds = now >= earliestValidTime ? static_cast<uint32_t>(now) : 0;

    const char *name = std::strrchr(file, '/');
    name = name ? name + 1 : file;
    const char *windowsSeparator = std::strrchr(name, '\\');
    if (windowsSeparator)
      name = windowsSeparator + 1;

    const auto number = static_cast<uint16_t>(std::strtoul(code + 2, nullptr, 10));
    boardLog.write(number, utcSeconds, name, message);
  }

private:
  BoardLog &boardLog;
};
