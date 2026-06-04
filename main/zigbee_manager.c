/*
 * Zigbee Manager - UART Bridge to H2 Coordinator (Option B)
 *
 * The S3 communicates with the H2 (which runs the full Zigbee stack)
 * via a simple text protocol over UART.
 *
 * Protocol:
 *   S3 -> H2: PERMIT_JOIN:<seconds>
 *   S3 -> H2: TOGGLE:<shortAddr>
 *   S3 -> H2: ON:<shortAddr>
 *   S3 -> H2: OFF:<shortAddr>
 *   S3 -> H2: ZCL_READ:<addr>:<cluster>:<attr>:<ep>
 *   S3 -> H2: ZCL_WRITE:<addr>:<cluster>:<attr>:<type>:<value>:<ep>
 *
 *   H2 -> S3: ZB_JOINED:IEEE,SHORT,CAP
 *   H2 -> S3: ZB_DESC:addr:ep:profile:deviceId:version:[in]:[out]
 *   H2 -> S3: ZC_READ:addr:ep:cluster:attr:type:value
 *   H2 -> S3: ZC_DISC_ATTR:addr:ep:cluster:attr:type
 *   H2 -> S3: ZC_RPT:addr:ep:cluster:attr:type:value
 *   H2 -> S3: OK:<command>
 *   H2 -> S3: ERR:<reason>
 */

#include "zigbee_manager.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "driver/uart.h"
#include "gateway_types.h"
#include "device_registry.h"
#include "ble_manager.h"
#include "cJSON.h"
#include "sys/param.h"
#include <stdbool.h>

static const char *TAG = "ZIGBEE_MANAGER";

/* UART pins to H2 (NOT GPIO 4/5 — those are display VSYNC/HSYNC!) */
#define H2_TX_PIN   17
#define H2_RX_PIN   18
#define H2_UART_NUM UART_NUM_1
#define H2_UART_BAUD 115200
#define H2_UART_BUF 512

static QueueHandle_t gateway_queue = NULL;
static zigbee_notify_cb_t notify_cb = NULL;
static TaskHandle_t uart_rx_task_handle = NULL;

/* Forward declarations */
static void uart_send_string(const char *str);
static void uart_rx_task(void *pvParameters);

/* ============= UART TX ============= */

static portMUX_TYPE uart_mux = portMUX_INITIALIZER_UNLOCKED;

static void uart_send_string(const char *str) {
    taskENTER_CRITICAL(&uart_mux);
    uart_write_bytes(H2_UART_NUM, str, strlen(str));
    uart_write_bytes(H2_UART_NUM, "\r\n", 2);
    taskEXIT_CRITICAL(&uart_mux);
    ESP_LOGI(TAG, "UART TX -> H2: %s", str);
}

/* ============= Public API ============= */

void zigbee_manager_start_network_steering(void) {
    ESP_LOGI(TAG, "Sending PERMIT_JOIN:180 to H2");
    uart_send_string("PERMIT_JOIN:180");
}

void zigbee_manager_send_toggle(uint16_t short_addr) {
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "TOGGLE:%04X", short_addr);
    uart_send_string(cmd);
}

void zigbee_manager_send_on(uint16_t short_addr) {
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "ON:%04X", short_addr);
    uart_send_string(cmd);
}

void zigbee_manager_send_off(uint16_t short_addr) {
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "OFF:%04X", short_addr);
    uart_send_string(cmd);
}

void zigbee_manager_send_read_attr(uint16_t short_addr, uint16_t cluster_id, uint16_t attr_id) {
    char cmd[48];
    snprintf(cmd, sizeof(cmd), "ZCL_READ:%04X:%04X:%04X:1", short_addr, cluster_id, attr_id);
    uart_send_string(cmd);
}

void zigbee_manager_send_write_attr(uint16_t short_addr, uint16_t cluster_id, uint16_t attr_id, uint8_t type, uint16_t value) {
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "ZCL_WRITE:%04X:%04X:%04X:%02X:%u:1", short_addr, cluster_id, attr_id, type, value);
    uart_send_string(cmd);
}

/* ============= NVS Management ============= */

void zigbee_manager_finalize_enrollment(const char* ieee_str, const char* name, 
                                         const char* report_config_json, const char* endpoint_labels_json) {
    nvs_handle_t handle;
    if (nvs_open("zigbee_db", NVS_READWRITE, &handle) == ESP_OK) {
        char value[1024];
        snprintf(value, sizeof(value), 
                 "{\"ieee\":\"%s\",\"report_config\":%s,\"endpoints\":%s}",
                 ieee_str,
                 report_config_json ? report_config_json : "{}",
                 endpoint_labels_json ? endpoint_labels_json : "[]");
        nvs_set_str(handle, name, value);
        nvs_commit(handle);
        nvs_close(handle);
        ESP_LOGI(TAG, "Zigbee device '%s' (IEEE %s) saved to NVS", name, ieee_str);
    }
    device_registry_register(name, INPUT_SOURCE_ZIGBEE, ieee_str);
    ESP_LOGI(TAG, "Device '%s' enrolled successfully with IEEE %s", name, ieee_str);
    
    // Send ENROLL_OK notification to app (spec Phase 5)
    char ok_msg[64];
    snprintf(ok_msg, sizeof(ok_msg), "ENROLL_OK:ZIGBEE;%s", ieee_str);
    if (notify_cb) notify_cb((const uint8_t*)ok_msg, strlen(ok_msg));
}

const char* zigbee_manager_get_endpoint_label(const char* device_nick, const char* ep_str) {
    nvs_handle_t handle;
    char value[1024];
    size_t len = sizeof(value);
    
    if (nvs_open("zigbee_db", NVS_READONLY, &handle) == ESP_OK) {
        if (nvs_get_str(handle, device_nick, value, &len) == ESP_OK) {
            cJSON *json = cJSON_Parse(value);
            if (json) {
                cJSON *endpoints_array = cJSON_GetObjectItemCaseSensitive(json, "endpoints");
                if (cJSON_IsArray(endpoints_array)) {
                    cJSON *ep_item;
                    cJSON_ArrayForEach(ep_item, endpoints_array) {
                        cJSON *ep_id_json = cJSON_GetObjectItemCaseSensitive(ep_item, "ep");
                        cJSON *ep_label_json = cJSON_GetObjectItemCaseSensitive(ep_item, "label");
                        if (cJSON_IsNumber(ep_id_json) && cJSON_IsString(ep_label_json) && 
                            ep_id_json->valueint == atoi(ep_str)) {
                            static char label_buf[32];
                            strncpy(label_buf, ep_label_json->valuestring, sizeof(label_buf)-1);
                            cJSON_Delete(json);
                            return label_buf;
                        }
                    }
                }
                cJSON_Delete(json);
            }
        }
        nvs_close(handle);
    }
    return ep_str; // Fallback to raw endpoint ID string
}

esp_err_t zigbee_manager_unpair_by_nickname(const char* name) {
    nvs_handle_t handle;
    if (nvs_open("zigbee_db", NVS_READWRITE, &handle) == ESP_OK) {
        nvs_erase_key(handle, name);
        nvs_commit(handle);
        nvs_close(handle);
    }
    return device_registry_unregister(name);
}

esp_err_t zigbee_manager_rename_by_nickname(const char* old_name, const char* new_name) {
    device_identity_t info;
    if (device_registry_get_by_nick(old_name, &info) != ESP_OK) return ESP_ERR_NOT_FOUND;
    
    zigbee_manager_unpair_by_nickname(old_name);
    zigbee_manager_finalize_enrollment(info.hardware_id, new_name, NULL, NULL);
    return ESP_OK;
}

void zigbee_manager_send_nvs_devices_to_app(void) {
    nvs_iterator_t it = NULL;
    esp_err_t err = nvs_entry_find("nvs", "zigbee_db", NVS_TYPE_STR, &it);
    if (err != ESP_OK) return;

    nvs_handle_t handle;
    if (nvs_open("zigbee_db", NVS_READONLY, &handle) != ESP_OK) {
        nvs_release_iterator(it);
        return;
    }

    while (it != NULL) {
        nvs_entry_info_t info;
        nvs_entry_info(it, &info);
        char value[256];
        size_t len = sizeof(value);
        if (nvs_get_str(handle, info.key, value, &len) == ESP_OK) {
            char ble_msg[300];
            snprintf(ble_msg, sizeof(ble_msg), "NVS_DEV_LIST:%s,%s", info.key, value);
            if (notify_cb) notify_cb((const uint8_t*)ble_msg, strlen(ble_msg));
        }
        err = nvs_entry_next(&it);
        if (err != ESP_OK) break;
    }
    nvs_close(handle);
    nvs_release_iterator(it);
}

/* ============= UART RX: Parse incoming messages from H2 ============= */

static void process_h2_message(const char *line) {
    ESP_LOGI(TAG, "UART RX <- H2: %s", line);
    
    // All H2 messages are forwarded to the gateway queue as INPUT_SOURCE_ZIGBEE
    // The process_task in S3.c will handle them (ZB_JOINED -> WAIT_NAME etc.)
    if (gateway_queue) {
        gateway_msg_t msg = {
            .source = INPUT_SOURCE_ZIGBEE,
            .data_len = strlen(line),
            .timestamp = esp_timer_get_time()
        };
        size_t to_copy = msg.data_len > sizeof(msg.data) ? sizeof(msg.data) : msg.data_len;
        memcpy(msg.data, line, to_copy);
        msg.data_len = to_copy;
        xQueueSend(gateway_queue, &msg, 0);
    }
}

static void uart_rx_task(void *pvParameters) {
    uint8_t buf[H2_UART_BUF];
    char line[H2_UART_BUF];
    int line_pos = 0;
    
    ESP_LOGI(TAG, "UART RX task started, listening for H2 messages...");
    
    while (1) {
        int len = uart_read_bytes(H2_UART_NUM, buf, sizeof(buf) - 1, pdMS_TO_TICKS(50));
        if (len > 0) {
            for (int i = 0; i < len; i++) {
                char c = (char)buf[i];
                if (c == '\r' || c == '\n') {
                    if (line_pos > 0) {
                        line[line_pos] = '\0';
                        process_h2_message(line);
                        line_pos = 0;
                    }
                } else if (line_pos < (int)sizeof(line) - 1) {
                    line[line_pos++] = c;
                }
            }
        }
    }
    vTaskDelete(NULL);
}

/* ============= Initialization ============= */

esp_err_t zigbee_manager_init(QueueHandle_t input_queue, zigbee_notify_cb_t cb) {
    gateway_queue = input_queue;
    notify_cb = cb;
    
    /* Initialize UART for H2 communication */
    uart_config_t uart_cfg = {
        .baud_rate = H2_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(H2_UART_NUM, H2_UART_BUF, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(H2_UART_NUM, &uart_cfg));
    ESP_ERROR_CHECK(uart_set_pin(H2_UART_NUM, H2_TX_PIN, H2_RX_PIN,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_LOGI(TAG, "H2 UART interface ready (port=%d, TX=%d, RX=%d, baud=%d)",
             H2_UART_NUM, H2_TX_PIN, H2_RX_PIN, H2_UART_BAUD);
    
    /* Start UART RX task to receive messages from H2 */
    xTaskCreate(uart_rx_task, "h2_uart_rx", 4096, NULL, 5, &uart_rx_task_handle);
    
    return ESP_OK;
}