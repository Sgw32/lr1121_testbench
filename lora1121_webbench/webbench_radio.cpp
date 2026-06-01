#include "webbench_radio.h"

#include <ctype.h>
#include <string.h>

namespace
{
constexpr uint8_t kMaxPackets = 12;
constexpr uint16_t kMaxPayload = 255;
constexpr uint32_t kRxContinuous = 0xFFFFFF;
constexpr lr11xx_radio_fallback_modes_t kFallbackMode = LR11XX_RADIO_FALLBACK_STDBY_RC;
constexpr lr11xx_radio_ramp_time_t kRampTime = LR11XX_RADIO_RAMP_48_US;
constexpr uint32_t kMinFreqHz = 150000000UL;
constexpr uint32_t kMaxFreqHz = 2500000000UL;

volatile bool g_irq = false;
bool g_started = false;
bool g_rx_enabled = false;
WebBenchConfig g_config;
WebBenchPacket g_packets[kMaxPackets];
uint8_t g_packet_count = 0;
uint32_t g_tx_done_count = 0;
uint32_t g_rx_done_count = 0;
uint32_t g_irq_error_count = 0;
String g_last_error;

void ARDUINO_ISR_ATTR webbench_isr()
{
    g_irq = true;
}

lr11xx_radio_lora_sf_t sf_to_enum(uint8_t sf)
{
    switch (sf)
    {
    case 5: return LR11XX_RADIO_LORA_SF5;
    case 6: return LR11XX_RADIO_LORA_SF6;
    case 7: return LR11XX_RADIO_LORA_SF7;
    case 8: return LR11XX_RADIO_LORA_SF8;
    case 9: return LR11XX_RADIO_LORA_SF9;
    case 10: return LR11XX_RADIO_LORA_SF10;
    case 11: return LR11XX_RADIO_LORA_SF11;
    case 12: return LR11XX_RADIO_LORA_SF12;
    default: return LR11XX_RADIO_LORA_SF7;
    }
}

lr11xx_radio_lora_bw_t bw_to_enum(uint16_t bandwidth_khz)
{
    switch (bandwidth_khz)
    {
    case 10: return LR11XX_RADIO_LORA_BW_10;
    case 15: return LR11XX_RADIO_LORA_BW_15;
    case 20: return LR11XX_RADIO_LORA_BW_20;
    case 31: return LR11XX_RADIO_LORA_BW_31;
    case 41: return LR11XX_RADIO_LORA_BW_41;
    case 62: return LR11XX_RADIO_LORA_BW_62;
    case 125: return LR11XX_RADIO_LORA_BW_125;
    case 250: return LR11XX_RADIO_LORA_BW_250;
    case 400: return LR11XX_RADIO_LORA_BW_400;
    case 500: return LR11XX_RADIO_LORA_BW_500;
    case 800: return LR11XX_RADIO_LORA_BW_800;
    case 200:
    case 203:
    default: return LR11XX_RADIO_LORA_BW_200;
    }
}

lr11xx_radio_lora_cr_t cr_to_enum(uint8_t cr)
{
    switch (cr)
    {
    case 6: return LR11XX_RADIO_LORA_CR_4_6;
    case 7: return LR11XX_RADIO_LORA_CR_4_7;
    case 8: return LR11XX_RADIO_LORA_CR_4_8;
    case 5:
    default: return LR11XX_RADIO_LORA_CR_4_5;
    }
}

bool validate_config(const WebBenchConfig& cfg, String& error)
{
    if (cfg.frequency_hz < kMinFreqHz || cfg.frequency_hz > kMaxFreqHz)
    {
        error = "Frequency must be between 150 MHz and 2.5 GHz";
        return false;
    }
    if (cfg.spreading_factor < 5 || cfg.spreading_factor > 12)
    {
        error = "Spreading factor must be SF5..SF12";
        return false;
    }
    if (cfg.tx_power_dbm < -9 || cfg.tx_power_dbm > 22)
    {
        error = "TX power must be between -9 and 22 dBm";
        return false;
    }
    if (cfg.preamble_symbols < 4 || cfg.preamble_symbols > 65535)
    {
        error = "Preamble must be between 4 and 65535 symbols";
        return false;
    }
    if (cfg.sync_word > 255)
    {
        error = "Sync word must be between 0 and 255";
        return false;
    }
    return true;
}

void configure_lora_packet(uint8_t payload_length)
{
    lr11xx_radio_pkt_params_lora_t pkt = {
        .preamble_len_in_symb = static_cast<uint16_t>(g_config.preamble_symbols),
        .header_type = LR11XX_RADIO_LORA_PKT_EXPLICIT,
        .pld_len_in_bytes = payload_length,
        .crc = g_config.crc_enabled ? LR11XX_RADIO_LORA_CRC_ON : LR11XX_RADIO_LORA_CRC_OFF,
        .iq = g_config.iq_inverted ? LR11XX_RADIO_LORA_IQ_INVERTED : LR11XX_RADIO_LORA_IQ_STANDARD,
    };
    lr11xx_radio_set_lora_pkt_params(&lr1121, &pkt);
}

void configure_lora_modulation()
{
    lr11xx_radio_mod_params_lora_t mod = {
        .sf = sf_to_enum(g_config.spreading_factor),
        .bw = bw_to_enum(g_config.bandwidth_khz),
        .cr = cr_to_enum(g_config.coding_rate),
        .ldro = 0,
    };
    mod.ldro = smtc_shield_lr11xx_common_compute_lora_ldro(mod.sf, mod.bw);
    lr11xx_radio_set_lora_mod_params(&lr1121, &mod);
}

void bytes_to_hex(const uint8_t* data, uint8_t length, char* out, size_t out_size)
{
    static const char* hex = "0123456789ABCDEF";
    size_t pos = 0;
    for (uint8_t i = 0; i < length && pos + 2 < out_size; ++i)
    {
        out[pos++] = hex[(data[i] >> 4) & 0x0F];
        out[pos++] = hex[data[i] & 0x0F];
    }
    out[pos] = '\0';
}

void bytes_to_text(const uint8_t* data, uint8_t length, char* out, size_t out_size)
{
    size_t pos = 0;
    for (uint8_t i = 0; i < length && pos + 1 < out_size; ++i)
    {
        out[pos++] = isprint(data[i]) ? static_cast<char>(data[i]) : '.';
    }
    out[pos] = '\0';
}

void push_packet(const uint8_t* data, uint8_t length)
{
    if (g_packet_count == kMaxPackets)
    {
        memmove(&g_packets[0], &g_packets[1], sizeof(WebBenchPacket) * (kMaxPackets - 1));
        g_packet_count--;
    }

    WebBenchPacket& packet = g_packets[g_packet_count++];
    memset(&packet, 0, sizeof(packet));
    packet.at_ms = millis();
    packet.length = length;
    bytes_to_text(data, length, packet.text, sizeof(packet.text));
    bytes_to_hex(data, length, packet.hex, sizeof(packet.hex));

    lr11xx_radio_pkt_status_lora_t status;
    if (lr11xx_radio_get_lora_pkt_status(&lr1121, &status) == LR11XX_STATUS_OK)
    {
        packet.rssi_dbm = status.rssi_pkt_in_dbm;
        packet.snr_db = status.snr_pkt_in_db;
    }
}

void enter_rx_mode()
{
    configure_lora_packet(kMaxPayload);
    lr11xx_system_set_dio_irq_params(&lr1121,
        static_cast<lr11xx_system_irq_mask_t>(LR11XX_SYSTEM_IRQ_RX_DONE | LR11XX_SYSTEM_IRQ_TIMEOUT |
                                             LR11XX_SYSTEM_IRQ_HEADER_ERROR | LR11XX_SYSTEM_IRQ_CRC_ERROR),
        LR11XX_SYSTEM_IRQ_NONE);
    lr11xx_system_clear_irq_status(&lr1121, LR11XX_SYSTEM_IRQ_ALL_MASK);
    lr11xx_radio_set_rx(&lr1121, 0);
    g_rx_enabled = true;
}

void escape_json(const char* input, String& out)
{
    for (const char* p = input; *p; ++p)
    {
        if (*p == '"' || *p == '\\') out += '\\';
        out += *p;
    }
}
} // namespace

bool webbench_radio_begin()
{
    if (g_started) return true;

    lora_init_io_context(&lr1121);
    lora_init_io(&lr1121);
    lora_spi_init(&lr1121);

    Serial.printf("===== LR1121 Web Bench =====\nLR11XX driver version: %s\n", lr11xx_driver_version_get_version_string());
    lora_system_init(&lr1121);
    lora_print_version(&lr1121);
    lora_init_irq(&lr1121, webbench_isr);

    String error;
    if (!webbench_radio_apply(g_config, error))
    {
        g_last_error = error;
        return false;
    }

    g_started = true;
    return true;
}

bool webbench_radio_apply(const WebBenchConfig& next_config, String& error)
{
    if (!validate_config(next_config, error)) return false;
    g_config = next_config;

    lr11xx_system_set_standby(&lr1121, LR11XX_SYSTEM_STANDBY_CFG_XOSC);
    lr11xx_radio_set_pkt_type(&lr1121, LR11XX_RADIO_PKT_TYPE_LORA);
    lr11xx_radio_set_rf_freq(&lr1121, g_config.frequency_hz);
    lr11xx_radio_set_rssi_calibration(&lr1121, smtc_shield_lr11xx_get_rssi_calibration_table(g_config.frequency_hz));

    const smtc_shield_lr11xx_pa_pwr_cfg_t* pa = smtc_shield_lr1121mb1gis_get_pa_pwr_cfg(g_config.frequency_hz, static_cast<int8_t>(g_config.tx_power_dbm));
    if (pa == nullptr)
    {
        error = "No PA profile for requested frequency/power";
        return false;
    }
    lr11xx_radio_set_pa_cfg(&lr1121, &(pa->pa_config));
    lr11xx_radio_set_tx_params(&lr1121, pa->power, kRampTime);
    lr11xx_radio_set_rx_tx_fallback_mode(&lr1121, kFallbackMode);
    lr11xx_radio_cfg_rx_boosted(&lr1121, true);
    configure_lora_modulation();
    configure_lora_packet(kMaxPayload);
    lr11xx_radio_set_lora_sync_word(&lr1121, static_cast<uint8_t>(g_config.sync_word));

    if (g_rx_enabled) enter_rx_mode();
    g_last_error = "";
    return true;
}

const WebBenchConfig& webbench_radio_config()
{
    return g_config;
}

String webbench_radio_config_json()
{
    String json = "{";
    json += "\"frequencyHz\":";
    json += String(g_config.frequency_hz);
    json += ",\"spreadingFactor\":";
    json += String(g_config.spreading_factor);
    json += ",\"bandwidthKHz\":";
    json += String(g_config.bandwidth_khz);
    json += ",\"codingRate\":";
    json += String(g_config.coding_rate);
    json += ",\"txPowerDbm\":";
    json += String(g_config.tx_power_dbm);
    json += ",\"preambleSymbols\":";
    json += String(g_config.preamble_symbols);
    json += ",\"crcEnabled\":";
    json += (g_config.crc_enabled ? "true" : "false");
    json += ",\"iqInverted\":";
    json += (g_config.iq_inverted ? "true" : "false");
    json += ",\"syncWord\":";
    json += String(g_config.sync_word);
    json += "}";
    return json;
}

String webbench_radio_status_json()
{
    String json = "{";
    json += "\"started\":";
    json += (g_started ? "true" : "false");
    json += ",\"rxEnabled\":";
    json += (g_rx_enabled ? "true" : "false");
    json += ",\"txDone\":";
    json += String(g_tx_done_count);
    json += ",\"rxDone\":";
    json += String(g_rx_done_count);
    json += ",\"irqErrors\":";
    json += String(g_irq_error_count);
    json += ",\"lastError\":\"";
    escape_json(g_last_error.c_str(), json);
    json += "\",\"config\":";
    json += webbench_radio_config_json();
    json += "}";
    return json;
}

bool webbench_radio_send_text(const String& payload, String& error)
{
    if (payload.length() == 0 || payload.length() > kMaxPayload)
    {
        error = "Payload must be 1..255 bytes";
        return false;
    }

    lr11xx_system_set_standby(&lr1121, LR11XX_SYSTEM_STANDBY_CFG_XOSC);
    configure_lora_packet(payload.length());
    lr11xx_system_set_dio_irq_params(&lr1121, LR11XX_SYSTEM_IRQ_TX_DONE, LR11XX_SYSTEM_IRQ_NONE);
    lr11xx_system_clear_irq_status(&lr1121, LR11XX_SYSTEM_IRQ_ALL_MASK);
    lr11xx_regmem_write_buffer8(&lr1121, reinterpret_cast<const uint8_t*>(payload.c_str()), payload.length());
    lr11xx_radio_set_tx(&lr1121, 0);
    g_rx_enabled = false;
    return true;
}

bool webbench_radio_start_rx(String& error)
{
    (void) error;
    lr11xx_system_set_standby(&lr1121, LR11XX_SYSTEM_STANDBY_CFG_XOSC);
    enter_rx_mode();
    return true;
}

bool webbench_radio_stop_rx(String& error)
{
    (void) error;
    lr11xx_system_set_standby(&lr1121, LR11XX_SYSTEM_STANDBY_CFG_XOSC);
    g_rx_enabled = false;
    return true;
}

void webbench_radio_loop()
{
    if (!g_irq) return;
    g_irq = false;

    lr11xx_system_irq_mask_t radio_irq = LR11XX_SYSTEM_IRQ_NONE;
    if (lr11xx_system_get_irq_status(&lr1121, &radio_irq) != LR11XX_STATUS_OK)
    {
        g_irq_error_count++;
        g_last_error = "Failed to read IRQ status";
        return;
    }
    lr11xx_system_clear_irq_status(&lr1121, radio_irq);

    if ((radio_irq & LR11XX_SYSTEM_IRQ_TX_DONE) == LR11XX_SYSTEM_IRQ_TX_DONE)
    {
        g_tx_done_count++;
        if (g_rx_enabled) enter_rx_mode();
        return;
    }
    if ((radio_irq & LR11XX_SYSTEM_IRQ_RX_DONE) == LR11XX_SYSTEM_IRQ_RX_DONE)
    {
        lr11xx_radio_rx_buffer_status_t rx_status;
        uint8_t rx_buffer[kMaxPayload] = {0};
        if (lr11xx_radio_get_rx_buffer_status(&lr1121, &rx_status) == LR11XX_STATUS_OK)
        {
            const uint8_t length = (rx_status.pld_len_in_bytes > kMaxPayload) ? kMaxPayload : rx_status.pld_len_in_bytes;
            lr11xx_regmem_read_buffer8(&lr1121, rx_buffer, rx_status.buffer_start_pointer, length);
            push_packet(rx_buffer, length);
            g_rx_done_count++;
        }
        if (g_rx_enabled) enter_rx_mode();
        return;
    }
    if (radio_irq & (LR11XX_SYSTEM_IRQ_TIMEOUT | LR11XX_SYSTEM_IRQ_HEADER_ERROR | LR11XX_SYSTEM_IRQ_CRC_ERROR))
    {
        g_irq_error_count++;
        g_last_error = "RX timeout/header/CRC IRQ";
        if (g_rx_enabled) enter_rx_mode();
    }
}

String webbench_radio_packets_json()
{
    String json = "[";
    for (uint8_t i = 0; i < g_packet_count; ++i)
    {
        if (i) json += ',';
        json += "{\"atMs\":";
        json += String(g_packets[i].at_ms);
        json += ",\"rssiDbm\":";
        json += String(g_packets[i].rssi_dbm);
        json += ",\"snrDb\":";
        json += String(g_packets[i].snr_db);
        json += ",\"length\":";
        json += String(g_packets[i].length);
        json += ",\"text\":\"";
        escape_json(g_packets[i].text, json);
        json += "\",\"hex\":\"";
        json += g_packets[i].hex;
        json += "\"}";
    }
    json += "]";
    return json;
}

void webbench_radio_clear_packets()
{
    g_packet_count = 0;
}

uint16_t webbench_radio_scan(uint32_t start_hz, uint32_t stop_hz, uint32_t step_hz,
                             uint16_t samples_per_point, WebBenchScanPoint* points,
                             uint16_t max_points, String& error)
{
    if (start_hz < kMinFreqHz || stop_hz > kMaxFreqHz || start_hz > stop_hz || step_hz == 0)
    {
        error = "Invalid scan range";
        return 0;
    }
    if (samples_per_point == 0 || samples_per_point > 64) samples_per_point = 4;

    const bool resume_rx = g_rx_enabled;
    g_rx_enabled = false;
    lr11xx_system_set_standby(&lr1121, LR11XX_SYSTEM_STANDBY_CFG_XOSC);

    uint16_t count = 0;
    for (uint32_t freq = start_hz; freq <= stop_hz && count < max_points;)
    {
        lr11xx_radio_set_rf_freq(&lr1121, freq);
        lr11xx_radio_set_rssi_calibration(&lr1121, smtc_shield_lr11xx_get_rssi_calibration_table(freq));
        lr11xx_radio_set_rx_with_timeout_in_rtc_step(&lr1121, kRxContinuous);
        delay(1);

        int16_t total = 0;
        for (uint16_t i = 0; i < samples_per_point; ++i)
        {
            int8_t rssi = 0;
            delayMicroseconds(800);
            lr11xx_radio_get_rssi_inst(&lr1121, &rssi);
            total += rssi;
        }

        points[count].frequency_hz = freq;
        points[count].rssi_dbm = total / samples_per_point;
        count++;
        lr11xx_system_set_standby(&lr1121, LR11XX_SYSTEM_STANDBY_CFG_XOSC);
        if (UINT32_MAX - freq < step_hz) break;
        freq += step_hz;
    }

    webbench_radio_apply(g_config, error);
    if (resume_rx) enter_rx_mode();
    return count;
}
