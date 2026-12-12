#include "config/BoardConfig.h"
#include "BoardLog.h"
#include "config/config.h"

#include <Arduino.h>
#include <string_view>

#if __has_include("config/secrets.h")
#include "config/secrets.h"
#else
namespace secrets
{
    constexpr const char *WIFI_NAME = "";
    constexpr const char *WIFI_PASSWORD = "";
    constexpr const char *WMATA_API_KEY = "";
}
#endif

namespace
{
    constexpr char STATION[] = "station";
    constexpr char WIFI_NAME[] = "wifi-name";
    constexpr char WIFI_PASSWORD[] = "wifi-password";
    constexpr char API_KEY[] = "api-key";
    constexpr std::size_t maxCommandLength = 160;

    // Echo only recognized command prefixes and non-secret values.
    bool visibleInput(std::string_view line)
    {
        if (line.find("SET STATION ") == 0 || line.find("SET WIFI_NAME ") == 0)
            return true;
        for (std::string_view command : {"HELP", "STATUS", "CLEAR LOGS", "RESTART",
                                         "SET STATION ", "SET WIFI_NAME ", "SET WIFI_PASSWORD ", "SET API_KEY "})
            if (command.substr(0, line.size()) == line)
                return true;
        return false;
    }

    bool validStation(const std::string &value)
    {
        return value.size() == 3 && value[0] >= 'A' && value[0] <= 'Z' &&
               value.find_first_not_of("0123456789", 1) == std::string::npos;
    }
}

void BoardConfig::begin()
{
    ready = storage.begin("board-config");
    if (!ready)
        Serial.println("ERR Could not open settings in flash");
}

std::string BoardConfig::read(const char *key, const char *fallback)
{
    if (!ready || !storage.isKey(key))
        return fallback;
    return storage.getString(key, fallback).c_str();
}

BoardConfig::Settings BoardConfig::load()
{
    return {
        read(STATION, config::STATION_CODE),
        read(WIFI_NAME, secrets::WIFI_NAME),
        read(WIFI_PASSWORD, secrets::WIFI_PASSWORD),
        read(API_KEY, secrets::WMATA_API_KEY)
    };
}

void BoardConfig::wait(unsigned long duration)
{
    const auto start = millis();
    while (millis() - start < duration)
    {
        for (int remaining = Serial.available(); remaining > 0; --remaining)
        {
            const int ch = Serial.read();
            if (ch == '\r' || ch == '\n')
            {
                if (input.size() > maxCommandLength)
                    Serial.println("ERR Command too long");
                else if (!input.empty())
                    handleCommand(input);
                input.clear();
            }
            else if ((ch == '\b' || ch == 127) && !input.empty() && input.size() <= maxCommandLength)
                input.pop_back();
            // Keep one extra byte to flag an oversized line until its terminator.
            else if (ch >= 32 && ch != 127 && input.size() <= maxCommandLength)
                input += static_cast<char>(ch);
        }
        delay(25);
    }
}

void BoardConfig::handleCommand(const std::string &command)
{
    // Send the prompt and masked command together after the line is complete.
    std::string echo = "\n> ";
    const std::string_view line(command);
    for (size_t i = 0; i < line.size(); ++i)
        echo += visibleInput(line.substr(0, i + 1)) ? line[i] : '*';
    Serial.printf("%s\n", echo.c_str());

    if (command == "HELP")
    {
        Serial.println("--- Commands ---\n"
                       "  SET STATION <code>\n"
                       "  SET WIFI_NAME <ssid>\n"
                       "  SET WIFI_PASSWORD [password]\n"
                       "  SET API_KEY <key>\n"
                       "  STATUS       Show saved settings\n"
                       "  CLEAR LOGS   Erase saved errors\n"
                       "  RESTART      Apply saved settings and restart");
        return;
    }
    if (command == "STATUS")
    {
        const auto settings = load();
        Serial.printf("--- Saved settings ---\n"
                      "  Station    %s\n"
                      "  Wi-Fi      %s\n"
                      "  Password   %s\n"
                      "  API key    %s\n",
                      settings.station.c_str(), settings.wifiName.empty() ? "unset" : "set",
                      settings.wifiPassword.empty() ? "unset" : "set",
                      settings.apiKey.empty() ? "unset" : "set");
        return;
    }
    if (command == "CLEAR LOGS")
    {
        Serial.println(boardLog.clear() ? "OK Logs cleared." : "ERR Could not clear logs.");
        return;
    }
    if (command == "RESTART")
    {
        Serial.println("OK Restarting");
        Serial.flush();
        ESP.restart();
        return;
    }

    if (command.compare(0, 4, "SET ") != 0)
    {
        Serial.println("ERR Unknown command. Send HELP.");
        return;
    }

    const auto separator = command.find(' ', 4);
    const auto field = command.substr(0, separator);
    const auto value = separator == std::string::npos ? std::string{} : command.substr(separator + 1);
    const char *key = nullptr;
    if (field == "SET STATION" && validStation(value))
        key = STATION;
    else if (field == "SET WIFI_NAME" && !value.empty() && value.size() <= 32)
        key = WIFI_NAME;
    else if (field == "SET WIFI_PASSWORD" && (value.empty() || (value.size() >= 8 && value.size() <= 64)))
        key = WIFI_PASSWORD;
    else if (field == "SET API_KEY" && !value.empty() && value.size() <= 128 &&
             value.find(' ') == std::string::npos)
        key = API_KEY;
    else
    {
        Serial.println("ERR Invalid setting or value. Send HELP.");
        return;
    }

    if (ready)
        storage.putString(key, value.c_str());
    // Read back because putString returns zero for both failure and an empty password.
    Serial.println(read(key, "\x01") == value
                       ? "OK Saved. Send RESTART to apply."
                       : "ERR Could not save setting");
}
