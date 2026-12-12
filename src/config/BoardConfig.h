#pragma once

#include <Preferences.h>
#include <string>

class BoardLog;

class BoardConfig
{
public:
    struct Settings
    {
        std::string station;
        std::string wifiName;
        std::string wifiPassword;
        std::string apiKey;
    };

    explicit BoardConfig(BoardLog &log) : boardLog(log) {}
    void begin();
    Settings load();
    void wait(unsigned long duration);

private:
    void handleCommand(const std::string &command);
    std::string read(const char *key, const char *fallback);

    BoardLog &boardLog;
    Preferences storage;
    std::string input;
    bool ready = false;
};
