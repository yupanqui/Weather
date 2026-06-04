#include "mqtt_manager.h"
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "mqtt_client.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "mdns.h"
#include "ble_manager.h"
#include "gateway_types.h"
#include "sys/param.h"

static const char *TAG = "MQTT_MANAGER";
static esp_mqtt_client_handle_t client = NULL;
static QueueHandle_t gateway_queue = NULL;
static mqtt_notify_cb_t notify_cb = NULL;
static esp_timer_handle_t connection_timeout_timer;
static bool connection_pending = false;
static char current_uri[128] = {0};

#define MQTT_TOPIC_TELEMETRY "s3/gateway/telemetry"
#define MQTT_TOPIC_COMMANDS  "s3/gateway/cmd"

static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data) {
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;
    switch ((esp_mqtt_event_id_t)event_id) {
        case MQTT_EVENT_CONNECTED:
            esp_timer_stop(connection_timeout_timer);
            connection_pending = false;
            esp_mqtt_client_subscribe(client, MQTT_TOPIC_COMMANDS, 0);
            ble_manager_notify_app((const uint8_t*)"MQTT_STATUS:CONNECTED", 21);
            break;
        case MQTT_EVENT_DISCONNECTED:
            if (connection_pending) {
                esp_timer_stop(connection_timeout_timer);
                connection_pending = false;
                ble_manager_notify_app((const uint8_t*)"MQTT_STATUS:UNREACHABLE", 23);
            }
            break;
        case MQTT_EVENT_DATA:
            if (gateway_queue) {
                gateway_msg_t msg = { .source = INPUT_SOURCE_MQTT, .timestamp = esp_timer_get_time() };
                msg.data_len = MIN(event->data_len, sizeof(msg.data));
                memcpy(msg.data, event->data, msg.data_len);
                xQueueSend(gateway_queue, &msg, 0);
            }
            break;
        default: break;
    }
}

static esp_err_t mqtt_start_client(const char *uri, const char *username, const char *password) {
    if (client) {
        esp_mqtt_client_stop(client);
        esp_mqtt_client_destroy(client);
        client = NULL;
    }
    strncpy(current_uri, uri, sizeof(current_uri) - 1);
    esp_mqtt_client_config_t mqtt_cfg = { 
        .broker.address.uri = uri,
        .credentials.username = username,
        .credentials.authentication.password = password
    };
    client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, mqtt_event_handler, NULL);
    return esp_mqtt_client_start(client);
}

esp_err_t mqtt_manager_set_broker(const char *uri, const char *username, const char *password, const char *instance_name) {
    nvs_handle_t handle;
    if (nvs_open("mqtt_config", NVS_READWRITE, &handle) == ESP_OK) {
        nvs_set_str(handle, "broker_uri", uri);
        nvs_set_str(handle, "mqtt_user", username);
        nvs_set_str(handle, "mqtt_pass", password);
        nvs_set_str(handle, "instance_name", instance_name);
        nvs_commit(handle);
        nvs_close(handle);
    }
    connection_pending = true;
    return mqtt_start_client(uri, username, password);
}

esp_err_t mqtt_manager_init(QueueHandle_t input_queue, mqtt_notify_cb_t cb) {
    gateway_queue = input_queue;
    notify_cb = cb;
    const esp_timer_create_args_t timer_args = { .callback = NULL, .name = "mqtt_conn" }; // Placeholder
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &connection_timeout_timer));
    return ESP_OK;
}

esp_err_t mqtt_manager_publish(const char *data) {
    if (!client) return ESP_FAIL;
    return esp_mqtt_client_publish(client, MQTT_TOPIC_TELEMETRY, data, 0, 1, 0) != -1 ? ESP_OK : ESP_FAIL;
}

esp_err_t mqtt_manager_clear_broker(void) {
    nvs_handle_t handle;
    if (nvs_open("mqtt_config", NVS_READWRITE, &handle) == ESP_OK) {
        nvs_erase_key(handle, "broker_uri");
        nvs_erase_key(handle, "mqtt_user");
        nvs_erase_key(handle, "mqtt_pass");
        nvs_erase_key(handle, "instance_name");
        nvs_commit(handle);
        nvs_close(handle);
    }
    if (client) {
        esp_mqtt_client_stop(client);
        esp_mqtt_client_destroy(client);
        client = NULL;
    }
    memset(current_uri, 0, sizeof(current_uri));
    if (notify_cb) notify_cb((const uint8_t*)"MQTT_STATUS:CLEARED", 19);
    return ESP_OK;
}

void mqtt_manager_get_info(void) {
    if (!notify_cb) return;
    char buf[160];
    if (client && current_uri[0]) {
        snprintf(buf, sizeof(buf), "MQTT_INFO:uri=%s,connected=%d", current_uri, !connection_pending);
    } else {
        snprintf(buf, sizeof(buf), "MQTT_INFO:not_configured");
    }
    notify_cb((const uint8_t*)buf, strlen(buf));
}

void mqtt_manager_list_mdns_brokers(void) {
    if (!notify_cb) return;
    mdns_result_t *results = NULL;
    esp_err_t err = mdns_query_ptr("_mqtt", "_tcp", 3000, 10, &results);
    if (err != ESP_OK || !results) {
        notify_cb((const uint8_t*)"MDNS_BROKERS:none", 17);
        return;
    }
    mdns_result_t *r = results;
    while (r) {
        char buf[160];
        snprintf(buf, sizeof(buf), "MDNS_BROKER:%s:%d", r->hostname ? r->hostname : "?", r->port);
        notify_cb((const uint8_t*)buf, strlen(buf));
        r = r->next;
    }
    mdns_query_results_free(results);
}
