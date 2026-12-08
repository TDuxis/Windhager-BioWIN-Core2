#pragma once
#include "MonitorData.h"
#include <esp_http_server.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

class MonitorWeb {
    httpd_handle_t server = nullptr;
    SemaphoreHandle_t lock = nullptr;
    MonitorData data{};
    TickType_t dataAt = 0;

    static esp_err_t servePage(httpd_req_t* request);
    static esp_err_t serveStatus(httpd_req_t* request);
    static esp_err_t serveAlarms(httpd_req_t* request);
    bool read(MonitorData& snapshot) const;

public:
    bool running() const { return server != nullptr; }
    bool begin(const MonitorData& snapshot);
    void update(const MonitorData& snapshot);
};
