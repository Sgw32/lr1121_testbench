#include <Arduino.h>
#include <SPIFFS.h>
#include <WebServer.h>
#include <WiFi.h>

#include "webbench_radio.h"

namespace
{
const char* kApSsid = "LR1121-WebBench";
const char* kApPassword = "lr1121bench";
constexpr uint16_t kHttpPort = 80;
constexpr uint16_t kMaxScanPoints = 220;

WebServer server(kHttpPort);
WebBenchScanPoint scan_points[kMaxScanPoints];

void send_json(int code, const String& body)
{
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.send(code, "application/json", body);
}

uint32_t arg_u32(const String& name, uint32_t fallback)
{
    return server.hasArg(name) ? strtoul(server.arg(name).c_str(), nullptr, 10) : fallback;
}

int32_t arg_i32(const String& name, int32_t fallback)
{
    return server.hasArg(name) ? strtol(server.arg(name).c_str(), nullptr, 10) : fallback;
}

bool arg_bool(const String& name, bool fallback)
{
    if (!server.hasArg(name)) return fallback;
    const String value = server.arg(name);
    return value == "1" || value == "true" || value == "on";
}

void serve_file(const String& path, const char* content_type)
{
    if (!SPIFFS.exists(path))
    {
        server.send(404, "text/plain", String("Missing SPIFFS asset: ") + path);
        return;
    }
    File file = SPIFFS.open(path, "r");
    server.streamFile(file, content_type);
    file.close();
}

void handle_config_get()
{
    send_json(200, webbench_radio_config_json());
}

void handle_config_post()
{
    WebBenchConfig cfg = webbench_radio_config();
    cfg.frequency_hz = arg_u32("freq", cfg.frequency_hz);
    cfg.spreading_factor = arg_u32("sf", cfg.spreading_factor);
    cfg.bandwidth_khz = arg_u32("bw", cfg.bandwidth_khz);
    cfg.coding_rate = arg_u32("cr", cfg.coding_rate);
    cfg.tx_power_dbm = arg_i32("power", cfg.tx_power_dbm);
    cfg.preamble_symbols = arg_u32("preamble", cfg.preamble_symbols);
    cfg.sync_word = arg_u32("sync", cfg.sync_word);
    cfg.crc_enabled = arg_bool("crc", cfg.crc_enabled);
    cfg.iq_inverted = arg_bool("iq", cfg.iq_inverted);

    String error;
    if (!webbench_radio_apply(cfg, error))
    {
        send_json(400, String("{\"ok\":false,\"error\":\"") + error + "\"}");
        return;
    }
    send_json(200, String("{\"ok\":true,\"config\":") + webbench_radio_config_json() + "}");
}

void handle_status()
{
    send_json(200, webbench_radio_status_json());
}

void handle_tx()
{
    const String payload = server.hasArg("payload") ? server.arg("payload") : "";
    String error;
    if (!webbench_radio_send_text(payload, error))
    {
        send_json(400, String("{\"ok\":false,\"error\":\"") + error + "\"}");
        return;
    }
    send_json(200, "{\"ok\":true}");
}

void handle_rx_start()
{
    String error;
    if (!webbench_radio_start_rx(error))
    {
        send_json(400, String("{\"ok\":false,\"error\":\"") + error + "\"}");
        return;
    }
    send_json(200, "{\"ok\":true}");
}

void handle_rx_stop()
{
    String error;
    if (!webbench_radio_stop_rx(error))
    {
        send_json(400, String("{\"ok\":false,\"error\":\"") + error + "\"}");
        return;
    }
    send_json(200, "{\"ok\":true}");
}

void handle_packets()
{
    send_json(200, webbench_radio_packets_json());
}

void handle_packets_clear()
{
    webbench_radio_clear_packets();
    send_json(200, "{\"ok\":true}");
}

void handle_scan()
{
    const WebBenchConfig& cfg = webbench_radio_config();
    const uint32_t start_hz = arg_u32("start", cfg.frequency_hz - 5000000UL);
    const uint32_t stop_hz = arg_u32("stop", cfg.frequency_hz + 5000000UL);
    const uint32_t step_hz = arg_u32("step", 200000UL);
    const uint16_t samples = arg_u32("samples", 4);

    String error;
    const uint16_t count = webbench_radio_scan(start_hz, stop_hz, step_hz, samples, scan_points, kMaxScanPoints, error);
    if (count == 0 && error.length())
    {
        send_json(400, String("{\"ok\":false,\"error\":\"") + error + "\"}");
        return;
    }

    String json = "{\"ok\":true,\"points\":[";
    for (uint16_t i = 0; i < count; ++i)
    {
        if (i) json += ',';
        json += "{\"freq\":";
        json += String(scan_points[i].frequency_hz);
        json += ",\"rssi\":";
        json += String(scan_points[i].rssi_dbm);
        json += "}";
    }
    json += "]}";
    send_json(200, json);
}

void setup_routes()
{
    server.on("/", HTTP_GET, []() { serve_file("/index.html", "text/html"); });
    server.on("/style.css", HTTP_GET, []() { serve_file("/style.css", "text/css"); });
    server.on("/app.js", HTTP_GET, []() { serve_file("/app.js", "application/javascript"); });
    server.on("/api/config", HTTP_GET, handle_config_get);
    server.on("/api/config", HTTP_POST, handle_config_post);
    server.on("/api/status", HTTP_GET, handle_status);
    server.on("/api/tx", HTTP_POST, handle_tx);
    server.on("/api/rx/start", HTTP_POST, handle_rx_start);
    server.on("/api/rx/stop", HTTP_POST, handle_rx_stop);
    server.on("/api/rx/packets", HTTP_GET, handle_packets);
    server.on("/api/rx/clear", HTTP_POST, handle_packets_clear);
    server.on("/api/scan", HTTP_GET, handle_scan);
    server.onNotFound([]() { send_json(404, "{\"ok\":false,\"error\":\"not found\"}"); });
}
} // namespace

void setup()
{
    Serial.begin(115200);
    delay(1000);

    if (!SPIFFS.begin(true))
    {
        Serial.println("SPIFFS mount failed");
    }

    webbench_radio_begin();

    WiFi.mode(WIFI_AP);
    WiFi.softAP(kApSsid, kApPassword);
    Serial.printf("Web bench AP: %s / %s\n", kApSsid, kApPassword);
    Serial.printf("Open http://%s/\n", WiFi.softAPIP().toString().c_str());

    setup_routes();
    server.begin();
}

void loop()
{
    server.handleClient();
    webbench_radio_loop();
}
