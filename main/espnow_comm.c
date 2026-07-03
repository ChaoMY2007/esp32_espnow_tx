#include "espnow_comm.h"
#include <string.h>
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_mac.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "espnow_comm";

static espnow_recv_callback_t s_recv_cb = NULL;
static espnow_send_callback_t s_send_cb = NULL;
static uint8_t s_channel = ESPNOW_CHANNEL;
static bool s_init_done = false;

static void espnow_recv_cb(const esp_now_recv_info_t *recv_info, const uint8_t *data, int len);
static void espnow_send_cb(const esp_now_send_info_t *tx_info, esp_now_send_status_t status);
static esp_err_t wifi_init_softap(const char *ssid, const char *password, uint8_t channel);

esp_err_t espnow_init(const espnow_config_t *config)
{
    if (!config) {
        ESP_LOGE(TAG, "config is NULL");
        return ESP_ERR_INVALID_ARG;
    }

    if (s_init_done) {
        ESP_LOGW(TAG, "espnow already initialized");
        return ESP_OK;
    }

    esp_err_t ret = ESP_OK;

    s_channel = config->channel;
    s_recv_cb = config->recv_cb;
    s_send_cb = config->send_cb;

    ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ret = nvs_flash_erase();
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "nvs_flash_erase failed: %s", esp_err_to_name(ret));
            return ret;
        }
        ret = nvs_flash_init();
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "nvs_flash_init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = esp_netif_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_netif_init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = esp_event_loop_create_default();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_event_loop_create_default failed: %s", esp_err_to_name(ret));
        return ret;
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ret = esp_wifi_init(&cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_set_storage failed: %s", esp_err_to_name(ret));
        return ret;
    }

    if (config->enable_wifi_ap) {
        ret = wifi_init_softap(config->wifi_ssid, config->wifi_password, s_channel);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "wifi_init_softap failed: %s", esp_err_to_name(ret));
            return ret;
        }
    } else {
        ret = esp_wifi_set_mode(WIFI_MODE_STA);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "esp_wifi_set_mode failed: %s", esp_err_to_name(ret));
            return ret;
        }

        ret = esp_wifi_start();
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "esp_wifi_start failed: %s", esp_err_to_name(ret));
            return ret;
        }

        ret = esp_wifi_set_channel(s_channel, WIFI_SECOND_CHAN_NONE);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "esp_wifi_set_channel failed: %s", esp_err_to_name(ret));
            return ret;
        }
    }

    ret = esp_now_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_now_init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = esp_now_register_recv_cb(espnow_recv_cb);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_now_register_recv_cb failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = esp_now_register_send_cb(espnow_send_cb);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_now_register_send_cb failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_init_done = true;
    ESP_LOGI(TAG, "espnow initialized on channel %d", s_channel);

    return ESP_OK;
}

esp_err_t espnow_deinit(void)
{
    if (!s_init_done) {
        return ESP_OK;
    }

    esp_err_t ret = esp_now_deinit();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_now_deinit failed: %s", esp_err_to_name(ret));
    }

    ret = esp_wifi_stop();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_stop failed: %s", esp_err_to_name(ret));
    }

    s_init_done = false;
    ESP_LOGI(TAG, "espnow deinitialized");

    return ESP_OK;
}

esp_err_t espnow_add_peer(const uint8_t *peer_mac)
{
    if (!peer_mac || !s_init_done) {
        return ESP_ERR_INVALID_ARG;
    }

    wifi_mode_t mode;
    esp_wifi_get_mode(&mode);

    esp_now_peer_info_t peer_info = {
        .channel = s_channel,
        .ifidx = (mode == WIFI_MODE_AP) ? ESP_IF_WIFI_AP : ESP_IF_WIFI_STA,
        .encrypt = false,
    };
    memcpy(peer_info.peer_addr, peer_mac, 6);

    esp_err_t ret = esp_now_add_peer(&peer_info);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_now_add_peer failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "added peer: %02x:%02x:%02x:%02x:%02x:%02x",
             peer_mac[0], peer_mac[1], peer_mac[2],
             peer_mac[3], peer_mac[4], peer_mac[5]);

    return ESP_OK;
}

esp_err_t espnow_remove_peer(const uint8_t *peer_mac)
{
    if (!peer_mac || !s_init_done) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t ret = esp_now_del_peer(peer_mac);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_now_del_peer failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "removed peer: %02x:%02x:%02x:%02x:%02x:%02x",
             peer_mac[0], peer_mac[1], peer_mac[2],
             peer_mac[3], peer_mac[4], peer_mac[5]);

    return ESP_OK;
}

esp_err_t espnow_send_packet(const uint8_t *dst_mac, const espnow_packet_t *packet)
{
    if (!dst_mac || !packet || !s_init_done) {
        return ESP_ERR_INVALID_ARG;
    }

    if (packet->data_len > ESPNOW_MAX_DATA_LEN) {
        ESP_LOGE(TAG, "data length exceeds max: %d > %d", packet->data_len, ESPNOW_MAX_DATA_LEN);
        return ESP_ERR_INVALID_ARG;
    }

    size_t send_len = offsetof(espnow_packet_t, data) + packet->data_len;
    if (send_len > 250) {
        ESP_LOGE(TAG, "total packet size exceeds 250 bytes: %d", send_len);
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t ret = esp_now_send(dst_mac, (const uint8_t *)packet, send_len);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_now_send failed: %s", esp_err_to_name(ret));
        return ret;
    }

    return ESP_OK;
}

esp_err_t espnow_send_data(const uint8_t *dst_mac, uint8_t type, uint8_t seq_num, const uint8_t *data, uint16_t data_len)
{
    if (!dst_mac || !data || !s_init_done) {
        return ESP_ERR_INVALID_ARG;
    }

    if (data_len > ESPNOW_MAX_DATA_LEN) {
        ESP_LOGE(TAG, "data length exceeds max: %d > %d", data_len, ESPNOW_MAX_DATA_LEN);
        return ESP_ERR_INVALID_ARG;
    }

    espnow_packet_t packet = {
        .type = type,
        .seq_num = seq_num,
        .timestamp = xTaskGetTickCount(),
        .data_len = data_len,
    };
    memcpy(packet.data, data, data_len);

    return espnow_send_packet(dst_mac, &packet);
}

static void espnow_recv_cb(const esp_now_recv_info_t *recv_info, const uint8_t *data, int len)
{
    if (!recv_info || !data || len < (int)offsetof(espnow_packet_t, data_len)) {
        ESP_LOGE(TAG, "invalid receive data");
        return;
    }

    espnow_packet_t *packet = (espnow_packet_t *)data;

    if (len < (int)(offsetof(espnow_packet_t, data) + packet->data_len)) {
        ESP_LOGE(TAG, "received data too short");
        return;
    }

    int8_t rssi = recv_info->rx_ctrl->rssi;

    ESP_LOGI(TAG, "received packet from %02x:%02x:%02x:%02x:%02x:%02x, type=%d, seq=%d, len=%d, rssi=%d",
             recv_info->src_addr[0], recv_info->src_addr[1], recv_info->src_addr[2],
             recv_info->src_addr[3], recv_info->src_addr[4], recv_info->src_addr[5],
             packet->type, packet->seq_num, packet->data_len, rssi);

    if (s_recv_cb) {
        s_recv_cb(packet, recv_info->src_addr, rssi);
    }
}

static void espnow_send_cb(const esp_now_send_info_t *tx_info, esp_now_send_status_t status)
{
    if (!tx_info) {
        return;
    }

    uint8_t *mac_addr = tx_info->des_addr;

    ESP_LOGI(TAG, "send to %02x:%02x:%02x:%02x:%02x:%02x, status=%s",
             mac_addr[0], mac_addr[1], mac_addr[2],
             mac_addr[3], mac_addr[4], mac_addr[5],
             status == ESP_NOW_SEND_SUCCESS ? "success" : "fail");

    if (s_send_cb) {
        s_send_cb(mac_addr, status);
    }
}

static esp_err_t wifi_init_softap(const char *ssid, const char *password, uint8_t channel)
{
    esp_netif_create_default_wifi_ap();

    wifi_config_t wifi_config = {
        .ap = {
            .ssid_len = strlen(ssid),
            .channel = channel,
            .max_connection = 4,
        },
    };
    strncpy((char *)wifi_config.ap.ssid, ssid, 32);

    if (password && strlen(password) > 0) {
        strncpy((char *)wifi_config.ap.password, password, 64);
        wifi_config.ap.authmode = WIFI_AUTH_WPA_WPA2_PSK;
    } else {
        wifi_config.ap.authmode = WIFI_AUTH_OPEN;
    }

    esp_err_t ret = esp_wifi_set_mode(WIFI_MODE_AP);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = esp_wifi_set_config(WIFI_IF_AP, &wifi_config);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = esp_wifi_start();
    if (ret != ESP_OK) {
        return ret;
    }

    ESP_LOGI(TAG, "WiFi AP started: SSID=%s, channel=%d, auth=%s",
             ssid, channel,
             wifi_config.ap.authmode == WIFI_AUTH_OPEN ? "OPEN" : "WPA/WPA2");

    return ESP_OK;
}