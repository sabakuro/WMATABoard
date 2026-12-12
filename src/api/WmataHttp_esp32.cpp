// ESP32 implementation of WmataClient::httpGet, using Arduino's HTTPClient.
// Excluded from the desktop (CMake) build.

#include "api/WmataClient.h"
#include "api/WmataRootCa.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <StreamString.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include <cstdio>
#include <ctime>
#include <stdexcept>
#include <string>
#include <tuple>

namespace
{
    auto dateFields(const mbedtls_x509_time &date)
    {
        return std::tie(date.year, date.mon, date.day, date.hour, date.min, date.sec);
    }

    bool certificatesAreCurrent(const mbedtls_x509_crt *peer)
    {
        const auto now = std::time(nullptr);
        // The server need not send the bundled root. Check its UTC validity here.
        constexpr long long rootStart = 1616371200; // 2021-03-22 00:00:00 UTC
        constexpr long long rootEnd = 2405289599;   // 2046-03-21 23:59:59 UTC
        std::tm utc{};
        if (!peer || !peer->version || now < rootStart || now > rootEnd ||
            !gmtime_r(&now, &utc))
            return false;

        const mbedtls_x509_time current{utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
                                        utc.tm_hour, utc.tm_min, utc.tm_sec};
        const auto currentDate = dateFields(current);
        for (; peer && peer->version; peer = peer->next)
            if (currentDate < dateFields(peer->valid_from) || currentDate > dateFields(peer->valid_to))
                return false;
        return true;
    }

    // Our prebuilt Arduino ESP32 SDK has CONFIG_MBEDTLS_HAVE_TIME_DATE disabled.
    // Use WiFiClientSecure directly when the SDK enables native certificate date checks.
    class WmataTlsClient : public WiFiClientSecure
    {
    public:
        int connect(const char *host, uint16_t port, int32_t timeout) override
        {
            // Call the base implementation for the handshake, chain, and hostname checks.
            if (!WiFiClientSecure::connect(host, port, timeout))
                return 0;

            // HTTPClient sends the request and API key only after connect() succeeds.
            if (certificatesAreCurrent(getPeerCertificate()))
                return 1;

            // Report the date failure through the existing TLS error logging path.
            _lastError = MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;
            stop();
            return 0;
        }
    };
}

namespace wmata
{

    static int tryConnection(HTTPClient &http, WiFiClientSecure &client, const std::string &path,
                             const std::string &apiKey, StreamString &body, unsigned long &started)
    {
        if (!http.begin(client, String("https://api.wmata.com") + path.c_str()))
        {
            client.stop();
            http.end();
            throw std::runtime_error("HTTP begin failed");
        }

        // WMATA expects the API key as an HTTP header.
        http.addHeader("api_key", apiKey.c_str());

        started = millis();
        const int status = http.GET();
        const int bodyResult = status == HTTP_CODE_OK ? http.writeToStream(&body) : 0;
        const int code = bodyResult < 0 ? bodyResult : status;

        // Close on failure, since an unread or incomplete response may remain.
        if (code != HTTP_CODE_OK)
            client.stop();
        http.end();
        return code;
    }

    // #region PRIVATE Methods declared in api/WmataClient.h
    std::string WmataClient::httpGet(const std::string &path) const
    {
        // SNTP starts asynchronously after Wi-Fi connects. Defer TLS until the clock is usable.
        constexpr std::time_t earliestValidTime = 1577836800; // 2020-01-01 UTC
        if (std::time(nullptr) < earliestValidTime)
            throw std::runtime_error("Waiting for clock sync before WMATA HTTPS");

        // WMATA requests run serially and share one fixed HTTPS origin.
        static WmataTlsClient client;
        static HTTPClient http;
        // TLS handshake and HTTP read inactivity each have a separate 10-second timeout.
        // A refresh can take longer if it hits both phases or retries a failed attempt.
        client.setHandshakeTimeout(10);
        client.setCACert(WMATA_ROOT_CA);
        http.setTimeout(10000);
        // Keep HTTPS open when WMATA allows it so the next poll can skip TCP and TLS setup.
        http.setReuse(true);

        StreamString body;
        // A failed attempt closes its socket, so a retry opens a fresh connection.
        const bool reused = client.connected();
        unsigned long started = 0;
        int code = tryConnection(http, client, path, apiKey_, body, started);
        if (reused && code < 0)
        {
            body.remove(0);
            code = tryConnection(http, client, path, apiKey_, body, started);
        }

        if (code != HTTP_CODE_OK)
        {
            std::string message = (code > 0)
                                      ? "WMATA API returned HTTP " + std::to_string(code)
                                      : std::string("Connection failed: ") + HTTPClient::errorToString(code).c_str();
            if (code < 0)
            {
                const auto elapsed = millis() - started;
                const auto wifiStatus = WiFi.status();
                const auto rssi = wifiStatus == WL_CONNECTED ? std::to_string(WiFi.RSSI()) : "n/a";
                char tlsDescription[1]; // Only the numeric TLS error fits reliably in flash logs.
                const int tlsError = client.lastError(tlsDescription, sizeof(tlsDescription));

                char diagnostics[64];
                std::snprintf(diagnostics, sizeof(diagnostics), " ms=%lu wifi=%d rssi=%s tls=%d",
                              elapsed, static_cast<int>(wifiStatus), rssi.c_str(), tlsError);
                message += diagnostics;
            }
            throw std::runtime_error(message);
        }

        return body.length() == 0 ? std::string{} : std::string(body.c_str(), body.length());
    }
    // #endregion
}
