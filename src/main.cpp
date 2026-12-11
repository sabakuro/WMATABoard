#include <Arduino.h>
#include <WiFi.h>
#include <display.h>

#include <algorithm>
#include <exception>
#include <string>

#include "BoardLog.h"
#include "ErrorLog.h"
#include "api/WmataClient.h"
#include "api/WmataNetworkDiagnostics.h"
#include "config/config.h"
#include "config/secrets.h"
#include "models/Train.h"

Display *display = nullptr;
BoardLog boardLog;
ErrorLog errorLog(boardLog);

wmata::WmataClient client(secrets::WMATA_API_KEY);
wmata::StationInfo station; // Store latest successful fetch

static const int MAX_ROWS = 3; // Most amount of rows to display on LED Board

// Fetches fresh data. On failure the previous data stays on screen.
bool refreshTrains()
{
  try
  {
    station = client.fetchStation(config::STATION_CODE, config::STATION_NAME);
    return true;
  }
  catch (const std::exception &e)
  {
    errorLog.log("E-0002", __FILE__, e.what());
    return false;
  }
  catch (...)
  {
    errorLog.log("E-0002", __FILE__, "Unknown exception during prediction fetch");
    return false;
  }
}

void setup()
{
  Serial.begin(115200);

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

  if (panel.begin())
  {
    panel.setRotation(2); // The panel is mounted upside down.
    display = new Display(panel);
    display->init();
    display->showSplash("All aboard!");
  }

  delay(1000);
  boardLog.begin();

  if (display == nullptr)
  {
    errorLog.log("E-0001", __FILE__, "Display initialization failed");
    return;
  }

  display->showSplash("Finding bars");
  beginWmataNetworkDiagnostics();
  WiFi.begin(secrets::WIFI_NAME, secrets::WIFI_PASSWORD);

  Serial.println("Connecting");

  while (WiFi.status() != WL_CONNECTED)
  {
    delay(500);
    Serial.print(".");
  }

  Serial.println("WiFi connected!");
  display->showSplash("Mind the wait");
  configTime(0, 0, "pool.ntp.org");
}

void loop()
{
  constexpr unsigned long initialRetryMs = 10000UL;
  constexpr unsigned long maxRetryMs = 2UL * 60 * 1000;
  static unsigned long retryDelayMs = initialRetryMs;
  unsigned long nextRefreshMs = config::REFRESH_SECONDS * 1000UL;

  try
  {
    if (display != nullptr)
    {
      const bool fresh = refreshTrains();
      if (fresh)
      {
        retryDelayMs = initialRetryMs;
      }
      else
      {
        nextRefreshMs = retryDelayMs;
        retryDelayMs = std::min<unsigned long>(retryDelayMs * 2, maxRetryMs);
      }

      display->clear();
      display->printHeader(!fresh && !station.stationCode.empty());
      const std::vector<wmata::Train> &trains = station.trains;
      const int rows = trains.size() < MAX_ROWS ? trains.size() : MAX_ROWS;

      for (int i = 0; i < rows; i++)
      {
        const wmata::Train &train = station.trains[i];
        display->printRow(i + 1, train.destination, train.minutesRaw.c_str());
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

  delay(nextRefreshMs);
}
