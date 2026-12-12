#include <Arduino.h>
#include <WiFi.h>
#include <display.h>

#include <exception>
#include <optional>
#include <string>

#include "BoardLog.h"
#include "ErrorLog.h"
#include "api/WmataClient.h"
#include "config/BoardConfig.h"
#include "config/config.h"
#include "models/Train.h"

Display *display = nullptr;
BoardLog boardLog;
ErrorLog errorLog(boardLog);

BoardConfig boardConfig(boardLog);
std::optional<wmata::WmataClient> client;
std::string stationCode;
wmata::StationInfo station; // Store latest successful fetch
static unsigned long predictionRequestedAt = 0;

static const int MAX_ROWS = 3; // Most amount of rows to display on LED Board

// Fetches fresh data. On failure the previous data stays on screen.
bool refreshTrains()
{
  try
  {
    const unsigned long requestedAt = millis();
    station = client->fetchStation(stationCode, stationCode == config::STATION_CODE ? config::STATION_NAME : "");
    // A failed fetch leaves the previous snapshot and its timestamp intact.
    predictionRequestedAt = requestedAt;
    return true;
  }
  catch (const std::exception &e)
  {
    errorLog.log("E-0002", __FILE__, e.what());
    return false;
  }
}

void setup()
{
  Serial.begin(115200);
  boardLog.begin();
  Serial.println("\n--- WMATA Board startup ---");
  boardConfig.begin();
  Serial.println("USB ready. Type HELP and press Enter for commands.");

  HUB75_I2S_CFG::i2s_pins pins = {
      25, 27, 26,     // R1, G1, B1
      14, 32, 13,     // R2, G2, B2
      33, 21, 22, 23, // A, B, C, D
      -1,             // E unused
      19, 17, 18      // LAT, OE, CLK
  };

  HUB75_I2S_CFG config(64, 32, 1, pins);
  config.clkphase = false;
  static MatrixPanel_I2S_DMA panel(config);

  if (!panel.begin())
  {
    errorLog.log("E-0001", __FILE__, "Display initialization failed");
    return;
  }

  display = new Display(panel);
  display->init();
  display->showSplash("All aboard!");
  boardConfig.wait(1000);

  const auto settings = boardConfig.load();
  if (settings.wifiName.empty() || settings.apiKey.empty())
  {
    display->showSplash("Setup via USB");
    Serial.println("[SETUP] Wi-Fi name or WMATA API key missing. Send HELP to configure the board.");
    return;
  }

  stationCode = settings.station;
  client.emplace(settings.apiKey);
  display->showSplash("Finding bars");
  WiFi.begin(settings.wifiName.c_str(), settings.wifiPassword.c_str());

  while (WiFi.status() != WL_CONNECTED)
  {
    boardConfig.wait(500);
  }

  display->showSplash("Mind the wait");
  // Sync the clock with the public NTP pool using UTC with no daylight-saving offset.
  configTime(0, 0, "pool.ntp.org");
}

void loop()
{
  // Keep the startup splash visible and check again quickly until TLS can start.
  struct tm clock{};
  if (client && station.stationCode.empty() && !getLocalTime(&clock, 25))
  {
    boardConfig.wait(25);
    return;
  }

  try
  {
    if (display != nullptr && client)
    {
      const bool fresh = refreshTrains();

      display->clear();
      display->printHeader(!fresh && !station.stationCode.empty());
      const std::vector<wmata::Train> &trains = station.trains;
      const int rows = trains.size() < MAX_ROWS ? trains.size() : MAX_ROWS;
      const unsigned long elapsedMs = millis() - predictionRequestedAt;
      const int roundedAgeMinutes = (elapsedMs + 29999ULL) / 60000ULL;

      for (int i = 0; i < rows; i++)
      {
        const wmata::Train &train = station.trains[i];
        std::string minutes = train.minutesRaw;
        if (train.hasEstimate() && !train.isArriving() && !train.isBoarding())
        {
          const int remaining = train.minutes - roundedAgeMinutes;
          minutes = remaining > 0 ? std::to_string(remaining) : "--";
        }
        display->printRow(i + 1, train.line, train.destination, minutes);
      }
    }
  }
  catch (const std::exception &e)
  {
    errorLog.log("E-0003", __FILE__, e.what());
  }
  catch (...)
  {
    errorLog.log("E-0003", __FILE__, "Unknown exception during refresh");
  }

  boardConfig.wait(config::REFRESH_SECONDS * 1000);
}
