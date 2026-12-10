#pragma once
#include <Arduino.h>
#include <esp_http_server.h>
#include <esp_system.h>
#include <mbedtls/md5.h>
#include <cstring>
#if __has_include("HeatNexusCredentials.h")
#include "HeatNexusCredentials.h"
#else
constexpr char HEATNEXUS_PASSWORD[] = "123";
#endif

namespace heatnexus {
inline String md5(const String& input) {
    unsigned char hash[16];
    if (mbedtls_md5_ret(reinterpret_cast<const unsigned char*>(input.c_str()), input.length(), hash) != 0) return "";
    char hex[33];
    for (unsigned i = 0; i < 16; ++i) snprintf(hex + i * 2, 3, "%02x", hash[i]);
    return String(hex);
}
inline String field(const String& header, const char* key) {
    const String name = String(key) + "=";
    int pos = 7;
    while (pos < int(header.length())) {
        while (pos < int(header.length()) && (header[pos] == ' ' || header[pos] == ',')) ++pos;
        int eq = header.indexOf('=', pos);
        if (eq < 0) break;
        String k = header.substring(pos, eq + 1);
        k.trim();
        int start = eq + 1, end = start;
        if (header[start] == '"') {
            ++start;
            end = header.indexOf('"', start);
            if (end < 0) return "";
            pos = end + 1;
        } else {
            end = header.indexOf(',', start);
            if (end < 0) end = header.length();
            pos = end;
        }
        if (k == name) {
            String result = header.substring(start, end);
            result.trim();
            return result;
        }
    }
    return "";
}
class Digest {
    String nonce;
    uint32_t issued = 0;
    void renew() {
        char buf[33];
        snprintf(buf, sizeof buf, "%08lx%08lx%08lx%08lx",
                 (unsigned long)esp_random(), (unsigned long)esp_random(),
                 (unsigned long)esp_random(), (unsigned long)esp_random());
        nonce = buf;
        issued = millis();
    }
public:
    bool authenticate(httpd_req_t* req) {
        if (!HEATNEXUS_PASSWORD[0]) {
            httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "API disabled");
            return false;
        }
        if (!nonce.length() || uint32_t(millis() - issued) >= 300000) renew();
        const size_t n = httpd_req_get_hdr_value_len(req, "Authorization");
        if (n && n < 1024) {
            char header[1024];
            if (httpd_req_get_hdr_value_str(req, "Authorization", header, sizeof header) == ESP_OK) {
                String a(header);
                const String uri = field(a, "uri"), nc = field(a, "nc"), cn = field(a, "cnonce");
                const String method = http_method_str(static_cast<httpd_method_t>(req->method));
                const String h1 = md5(String("USER:BioWIN gateway:") + HEATNEXUS_PASSWORD);
                const String h2 = md5(method + ":" + uri);
                const String expected = md5(h1 + ":" + nonce + ":" + nc + ":" + cn + ":auth:" + h2);
                String actual = field(a, "response");
                actual.toLowerCase();
                unsigned diff = 0;
                if (actual.length() == 32 && expected.length() == 32)
                    for (unsigned i=0; i<32; ++i) diff |= actual[i] ^ expected[i];
                else diff = 1;
                if (a.startsWith("Digest ") && field(a,"username") == "USER" &&
                    field(a,"realm") == "BioWIN gateway" && field(a,"nonce") == nonce &&
                    field(a,"qop") == "auth" && nc.length() == 8 && cn.length() &&
                    uri == req->uri && diff == 0) return true;
            }
        }
        String challenge = String("Digest realm=\"BioWIN gateway\", nonce=\"") + nonce +
                           "\", algorithm=MD5, qop=\"auth\"";
        httpd_resp_set_status(req, "401 Unauthorized");
        httpd_resp_set_hdr(req, "WWW-Authenticate", challenge.c_str());
        httpd_resp_sendstr(req, "Authentication required");
        return false;
    }
};
}
