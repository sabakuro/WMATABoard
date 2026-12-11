#include <Arduino.h>
#include <WiFi.h>
#include <display.h>

#include <algorithm>
#include <exception>
#include <string>

#include "api/WmataClient.h"
#include "config/config.h"
#include "config/secrets.h"
#include "models/train.h"

Display *display = nullptr;

wmata::WmataClient client(secrets::WMATA_API_KEY);
wmata::StationInfo station; // Store latest successful fetch
static unsigned long predictionRequestedAt = 0;

static const int MAX_ROWS = 3; // Most amount of rows to display on LED Board

// Fetches fresh data. On failure the previous data stays on screen.
bool refreshTrains()
{
  try
  {
    const unsigned long requestedAt = millis();
    station = client.fetchStation(config::STATION_CODE, config::STATION_NAME);
    // A failed fetch leaves the previous snapshot and its timestamp intact.
    predictionRequestedAt = requestedAt;
    return true;
  }
  catch (const std::exception &e)
  {
    Serial.printf("Fetch failed: %s\n", e.what());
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

  if (!panel.begin())
  {
    Serial.println("Display initialization failed");
    return;
  }

  display = new Display(panel);
  display->init();
  display->showSplash("All aboard!");
  delay(1000);

  display->showSplash("Finding bars");
  WiFi.begin(secrets::WIFI_NAME, secrets::WIFI_PASSWORD);

  Serial.println("Connecting");

  while (WiFi.status() != WL_CONNECTED)
  {
    delay(500);
    Serial.print(".");
  }

  Serial.println("WiFi connected!");
  display->showSplash("Mind the wait");
}

void loop()
{
  if (display != nullptr)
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
      const auto minutes = train.minutes > 0 && roundedAgeMinutes > 0
                               ? std::to_string(std::max(0, train.minutes - roundedAgeMinutes))
                               : train.minutesRaw;
      display->printRow(i + 1, train.destination, minutes);
    }
  }

  delay(config::REFRESH_SECONDS * 1000);
}