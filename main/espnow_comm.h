#ifndef ESPNOW_COMM_H
#define ESPNOW_COMM_H

#include <stdint.h>
#include <stdbool.h>
#include "esp_now.h"

#define ESPNOW_MAX_DATA_LEN 240
#define ESPNOW_CHANNEL 1

typedef struct {
    uint8_t mac[6];
    int8_t rssi;
} espnow_peer_info_t;

typedef struct {
    uint8_t type;
    uint8_t seq_num;
    uint32_t timestamp;
    uint16_t data_len;
    uint8_t data[ESPNOW_MAX_DATA_LEN];
} espnow_packet_t;

typedef void (*espnow_recv_callback_t)(const espnow_packet_t *packet, const uint8_t *src_mac, int8_t rssi);
typedef void (*espnow_send_callback_t)(const uint8_t *dst_mac, esp_now_send_status_t status);

typedef struct {
    uint8_t channel;
    uint32_t send_interval_ms;
    espnow_recv_callback_t recv_cb;
    espnow_send_callback_t send_cb;
    bool enable_wifi_ap;
    char wifi_ssid[32];
    char wifi_password[64];
} espnow_config_t;

esp_err_t espnow_init(const espnow_config_t *config);
esp_err_t espnow_deinit(void);
esp_err_t espnow_add_peer(const uint8_t *peer_mac);
esp_err_t espnow_remove_peer(const uint8_t *peer_mac);
esp_err_t espnow_send_packet(const uint8_t *dst_mac, const espnow_packet_t *packet);
esp_err_t espnow_send_data(const uint8_t *dst_mac, uint8_t type, uint8_t seq_num, const uint8_t *data, uint16_t data_len);

#endif