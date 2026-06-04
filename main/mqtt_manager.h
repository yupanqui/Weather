#ifndef MQTT_MANAGER_H
#define MQTT_MANAGER_H

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

/**
 * @brief Callback type for reporting status updates to the application
 */
typedef esp_err_t (*mqtt_notify_cb_t)(const uint8_t *data, size_t len);

/**
 * @brief Initialize MQTT client and connection
 * 
 * @param input_queue Queue to send incoming MQTT commands to the gateway
 * @param notify_cb Callback for status notifications (Dependency Injection)
 * @return esp_err_t 
 */
esp_err_t mqtt_manager_init(QueueHandle_t input_queue, mqtt_notify_cb_t notify_cb);

/**
 * @brief Update the MQTT broker address and restart the client
 * 
 * @param uri The new broker URI (e.g., "mqtt://192.168.1.10")
 * @param username MQTT username
 * @param password MQTT password
 * @param instance_name Unique mDNS instance name for secure discovery
 * @return esp_err_t 
 */
esp_err_t mqtt_manager_set_broker(const char *uri, const char *username, const char *password, const char *instance_name);

/**
 * @brief Clear the MQTT broker configuration from NVS and stop the client
 * 
 * @return esp_err_t 
 */
esp_err_t mqtt_manager_clear_broker(void);

/**
 * @brief Requests the current connection status and URI via the notification callback
 */
void mqtt_manager_get_info(void);

/**
 * @brief Publish data to the gateway's telemetry topic
 * 
 * @param data The payload string
 * @return esp_err_t 
 */
esp_err_t mqtt_manager_publish(const char *data);

/**
 * @brief Initiates an mDNS scan for MQTT brokers and reports results via the notification callback.
 */
void mqtt_manager_list_mdns_brokers(void);

#endif // MQTT_MANAGER_H