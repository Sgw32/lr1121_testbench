#ifndef WEBBENCH_RADIO_H
#define WEBBENCH_RADIO_H

#include <Arduino.h>
#include "lr1121_config.h"

struct WebBenchConfig
{
    uint32_t frequency_hz = 2400000000UL;
    uint16_t spreading_factor = 7;
    uint16_t bandwidth_khz = 203;
    uint16_t coding_rate = 5;
    int16_t tx_power_dbm = 13;
    uint32_t preamble_symbols = 8;
    bool crc_enabled = false;
    bool iq_inverted = false;
    uint16_t sync_word = 0x12;
};

struct WebBenchPacket
{
    uint32_t at_ms = 0;
    int16_t rssi_dbm = 0;
    int8_t snr_db = 0;
    uint8_t length = 0;
    char text[256] = {0};
    char hex[512] = {0};
};

struct WebBenchScanPoint
{
    uint32_t frequency_hz = 0;
    int8_t rssi_dbm = 0;
};

bool webbench_radio_begin();
bool webbench_radio_apply(const WebBenchConfig& next_config, String& error);
const WebBenchConfig& webbench_radio_config();
String webbench_radio_config_json();
String webbench_radio_status_json();

bool webbench_radio_send_text(const String& payload, String& error);
bool webbench_radio_start_rx(String& error);
bool webbench_radio_stop_rx(String& error);
void webbench_radio_loop();
String webbench_radio_packets_json();
void webbench_radio_clear_packets();

uint16_t webbench_radio_scan(uint32_t start_hz, uint32_t stop_hz, uint32_t step_hz,
                             uint16_t samples_per_point, WebBenchScanPoint* points,
                             uint16_t max_points, String& error);

#endif
