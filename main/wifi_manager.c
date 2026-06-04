#include "wifi_manager.h"
#include <string.h>
#include <sys/param.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "mdns.h"
#include "esp_wifi.h"
#include "gateway_types.h"

static const char *TAG = "WIFI_DRIVER";
static QueueHandle_t gateway_queue = NULL;

/**
 * @brief WiFi Task - Handles data from WiFi sensors via UDP
 */
static void wifi_task(void *pvParameters) {
    ESP_LOGI(TAG, "Starting WiFi task (UDP Listener)");

    char rx_buffer[512];
    struct sockaddr_in dest_addr;
    dest_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    dest_addr.sin_family = AF_INET;
    dest_addr.sin_port = htons(5555); // Generic capture port

    while (1) {
        int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
        if (sock < 0) {
            ESP_LOGE(TAG, "Unable to create socket: errno %d", errno);
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        if (bind(sock, (struct sockaddr *)&dest_addr, sizeof(dest_addr)) < 0) {
            ESP_LOGE(TAG, "Socket unable to bind: errno %d", errno);
            close(sock);
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        while (1) {
            struct sockaddr_storage source_addr;
            socklen_t socklen = sizeof(source_addr);
            int len = recvfrom(sock, rx_buffer, sizeof(rx_buffer) - 1, 0, (struct sockaddr *)&source_addr, &socklen);

            if (len > 0) {
                if (gateway_queue) {
                    gateway_msg_t msg = { .source = INPUT_SOURCE_WIFI, .timestamp = esp_timer_get_time() };
                    size_t to_copy = MIN(len, sizeof(msg.data));
                    memcpy(msg.data, rx_buffer, to_copy);
                    msg.data_len = to_copy;
                    xQueueSend(gateway_queue, &msg, 0);
                }
            } else {
                ESP_LOGE(TAG, "recvfrom failed: errno %d", errno);
                break;
            }
        }
        close(sock);
    }
}

esp_err_t wifi_manager_init(QueueHandle_t input_queue) {
    gateway_queue = input_queue;

    // Disable WiFi Power Management to prevent display flashing/jitters
    // Force high-performance mode for DMA stability
    esp_wifi_set_ps(WIFI_PS_NONE);

    // Initialize mDNS
    ESP_ERROR_CHECK(mdns_init());
    ESP_ERROR_CHECK(mdns_hostname_set("s3-gateway"));
    ESP_ERROR_CHECK(mdns_instance_name_set("S3 Multi-Protocol Gateway"));

    // Add TXT records to tell WiFi devices that we are a local listener
    mdns_txt_item_t service_txt_data[2] = {
        {"port", "5555"},
        {"proto", "gateway-api"}
    };

    ESP_ERROR_CHECK(mdns_service_add("S3_Gateway_Listener", "_iot-gateway", "_udp", 5555, service_txt_data, 2));

    xTaskCreate(wifi_task, "wifi_task", 4096, NULL, 4, NULL);
    return ESP_OK;
}

esp_err_t wifi_manager_send_cmd(const char* ip_addr, const char* cmd) {
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    if (sock < 0) return ESP_FAIL;

    struct sockaddr_in dest_addr;
    dest_addr.sin_addr.s_addr = inet_addr(ip_addr);
    dest_addr.sin_family = AF_INET;
    dest_addr.sin_port = htons(5555); // Standard port for your ecosystem

    int err = sendto(sock, cmd, strlen(cmd), 0, (struct sockaddr *)&dest_addr, sizeof(dest_addr));
    close(sock);

    if (err < 0) {
        ESP_LOGE(TAG, "Error sending WiFi command to %s", ip_addr);
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Command sent to %s: %s", ip_addr, cmd);
    return ESP_OK;
}
