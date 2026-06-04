#ifndef ZIGBEE_MANAGER_H
#define ZIGBEE_MANAGER_H

#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

/**
 * @brief Callback type for reporting data to the external application
 */
typedef esp_err_t (*zigbee_notify_cb_t)(const uint8_t *data, size_t len);

/**
 * @brief Initialize Zigbee manager (platform config, UART, stack start)
 * 
 * @param input_queue Queue to send incoming Zigbee sensor/status data
 * @param notify_cb Callback for status notifications (Dependency Injection)
 * @return esp_err_t 
 */
esp_err_t zigbee_manager_init(QueueHandle_t input_queue, zigbee_notify_cb_t notify_cb);

/**
 * @brief Start Zigbee network steering (open network for joining)
 */
void zigbee_manager_start_network_steering(void);

/**
 * @brief Finalizes the enrollment of a Zigbee device after receiving a name from the app.
 * @param ieee_str IEEE address of the device
 * @param name User-assigned short name
 * @param report_config_json Optional JSON object that defines report configuration for output clusters
 */
void zigbee_manager_finalize_enrollment(const char* ieee_str, const char* name, const char* report_config_json, const char* endpoint_labels_json);

/**
 * @brief Retrieves the user-defined appliance label for a specific Zigbee endpoint.
 * @param device_nick The nickname of the device.
 * @param ep_str The string representation of the endpoint ID (e.g., "1", "2").
 * @return const char* The appliance label, or ep_str if no custom label is found.
 */
const char* zigbee_manager_get_endpoint_label(const char* device_nick, const char* ep_str);

/**
 * @brief Removes a Zigbee device from NVS by its nickname
 * @param name The user-assigned short name
 * @return esp_err_t ESP_OK if found and removed
 */
esp_err_t zigbee_manager_unpair_by_nickname(const char* name);

/**
 * @brief Renames a Zigbee device in NVS
 * @param old_name Current nickname
 * @param new_name New nickname to assign
 */
esp_err_t zigbee_manager_rename_by_nickname(const char* old_name, const char* new_name);

/**
 * @brief Iterates through NVS 'zigbee_db' namespace and sends device info to BLE app
 */
void zigbee_manager_send_nvs_devices_to_app(void);

/**
 * @brief Helper to send a Zigbee Toggle command to a specific device
 * @param short_addr The 16-bit network address of the target device
 */
void zigbee_manager_send_toggle(uint16_t short_addr);

/**
 * @brief Helper to send a Zigbee ON command to a specific device
 */
void zigbee_manager_send_on(uint16_t short_addr);

/**
 * @brief Helper to send a Zigbee OFF command to a specific device
 */
void zigbee_manager_send_off(uint16_t short_addr);

/**
 * @brief Helper to read a Zigbee attribute
 */
void zigbee_manager_send_read_attr(uint16_t short_addr, uint16_t cluster_id, uint16_t attr_id);

/**
 * @brief Helper to write a Zigbee attribute
 */
void zigbee_manager_send_write_attr(uint16_t short_addr, uint16_t cluster_id, uint16_t attr_id, uint8_t type, uint16_t value);

#endif // ZIGBEE_MANAGER_H