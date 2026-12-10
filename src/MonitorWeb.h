#pragma once
#include "BioWinParameters.h"
#include "MonitorData.h"
#include "TfLuna.h"
#include "HeatNexusDigest.h"
#include "HeatNexusPeer.h"
#include "LonDiscovery.h"
#include <atomic>
#include <esp_http_server.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

class MonitorWeb {
    enum class ScanRequest : uint8_t { Idle, Queued, Running };
    httpd_handle_t server = nullptr;
    heatnexus::Digest digest;
    SemaphoreHandle_t lock = nullptr;
    MonitorData data{};
    biowin::Parameters parameters{};
    lon::NodeInfo nodes[lon::lastNode + 1];
    unsigned scannedThrough = 0;
    bool scanComplete = false;
    std::atomic<ScanRequest> scanRequest{ScanRequest::Idle};
    uint32_t parametersAt = 0;
    std::atomic<TickType_t> parameterRequestAt{0};
    std::atomic<TickType_t> heatNexusRequestAt{0};
    std::atomic<TickType_t> moduleRequestAt{0};
    std::atomic<TickType_t> restartRequestedAt{0};
    TickType_t dataAt = 0;
    portMUX_TYPE levelLock = portMUX_INITIALIZER_UNLOCKED;
    TfLunaReading level;

    static esp_err_t serveHeatNexus(httpd_req_t* request);
    static esp_err_t servePage(httpd_req_t* request);
    static esp_err_t serveStatus(httpd_req_t* request);
    static esp_err_t serveAlarms(httpd_req_t* request);
    static esp_err_t serveParameters(httpd_req_t* request);
    static esp_err_t serveDistance(httpd_req_t* request);
    static esp_err_t serveLonNodes(httpd_req_t* request);
    static esp_err_t startLonScan(httpd_req_t* request);
    static esp_err_t requestRestart(httpd_req_t* request);
    esp_err_t serveHeatNexusNodes(httpd_req_t* request, bool functions);
    esp_err_t serveHeatNexusPeer(httpd_req_t* request, const heatnexus::PeerPath& route);
    esp_err_t serveHeatNexusValues(httpd_req_t* request, const char* path);
    bool read(MonitorData& snapshot, biowin::Parameters* values = nullptr) const;
    bool readNode(unsigned address, lon::NodeInfo& node) const;
    TfLunaReading readPelletLevel();

public:
    bool running() const { return server != nullptr; }
    bool begin(const MonitorData& snapshot, const biowin::Parameters& values,
               const lon::Discovery& discovery, uint32_t now);
    void update(const MonitorData& snapshot, const biowin::Parameters& values,
                const lon::Discovery& discovery, uint32_t now);
    void updatePelletLevel(const TfLunaReading& reading);
    bool parameterViewActive() const;
    bool heatNexusActive() const;
    bool moduleReadActive() const;
    bool takeLonScanRequest();
    bool restartDue() const;
};
