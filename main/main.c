#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_now.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_mac.h"
#include "espnow_comm.h"

static const char *TAG = "main";

#define SEND_INTERVAL_MS 1000
#define PEER_MAC {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}

static uint8_t s_seq_num = 0;
static uint8_t s_peer_mac[6] = PEER_MAC;

static void on_recv_packet(const espnow_packet_t *packet, const uint8_t *src_mac, int8_t rssi)  //接收数据回调函数
{
    ESP_LOGI(TAG, "Received from %02x:%02x:%02x:%02x:%02x:%02x, type=%d, seq=%d, rssi=%d dBm",  //发送日志
             src_mac[0], src_mac[1], src_mac[2],
             src_mac[3], src_mac[4], src_mac[5],
             packet->type, packet->seq_num, rssi);

    if (packet->data_len > 0) {
        ESP_LOGI(TAG, "Data: %.*s", packet->data_len, packet->data);
    }
}

static void on_send_complete(const uint8_t *dst_mac, esp_now_send_status_t status)  //发送完成回调函数
{
    ESP_LOGI(TAG, "Send to %02x:%02x:%02x:%02x:%02x:%02x %s",
             dst_mac[0], dst_mac[1], dst_mac[2],
             dst_mac[3], dst_mac[4], dst_mac[5],
             status == ESP_NOW_SEND_SUCCESS ? "succeeded" : "failed");
}

static void send_task(void *arg)    //发送任务
{
    char send_data[64];
    uint32_t send_count = 0;    //发送计数器

    while (1) {
        snprintf(send_data, sizeof(send_data), "ESP-NOW test packet %lu", send_count++);    //构造发送数据

        esp_err_t ret = espnow_send_data(s_peer_mac, 0x01, s_seq_num++, (uint8_t *)send_data, strlen(send_data));   //发送数据
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to send packet");
        }

        vTaskDelay(pdMS_TO_TICKS(SEND_INTERVAL_MS));    //延时
    }
}

void app_main(void)
{
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    ESP_LOGI(TAG, "My MAC address: %02x:%02x:%02x:%02x:%02x:%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    espnow_config_t config = {
        .channel = 1,
        .send_interval_ms = SEND_INTERVAL_MS,
        .recv_cb = on_recv_packet,
        .send_cb = on_send_complete,
        .enable_wifi_ap = true,
    };
    strcpy(config.wifi_ssid, "ESP32-ESPNOW-AP");
    strcpy(config.wifi_password, "espnowtx");

    esp_err_t ret = espnow_init(&config);       //espnow初始化
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "espnow_init failed: %s", esp_err_to_name(ret));
        return;
    }

    ret = espnow_add_peer(s_peer_mac);      //添加espnow设备
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Failed to add peer, will broadcast instead");
    }

    xTaskCreate(send_task, "send_task", 4096, NULL, 5, NULL);   //创建发送任务

    ESP_LOGI(TAG, "ESP-NOW TX/RX example started");     //打印日志
}