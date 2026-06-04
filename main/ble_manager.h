#ifndef BLE_MANAGER_H
#define BLE_MANAGER_H

#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

typedef void (*ble_on_connect_cb_t)(void);
typedef void (*ble_notify_cb_t)(const uint8_t *data, size_t len);

esp_err_t ble_manager_init(QueueHandle_t input_queue);
esp_err_t ble_manager_start_advertising(void);
esp_err_t ble_manager_start_scanning(void);
esp_err_t ble_manager_notify_app(const uint8_t *data, size_t len);
void      ble_manager_register_on_connect_cb(ble_on_connect_cb_t cb);

/**
 * @brief Finalizes the enrollment of a BLE device after receiving a name from the app.
 * @param mac_str MAC address string of the device
 * @param name User-assigned short name
 */
void ble_manager_finalize_enrollment(const char* mac_str, const char* name);

/**
 * @brief Iterates through NVS 'ble_db' namespace and sends device info to BLE app
 */
void ble_manager_send_nvs_devices_to_app(void);

/**
 * @brief Removes a BLE device from NVS by its nickname
 * @param name The user-assigned short name
 * @return esp_err_t ESP_OK if found and removed
 */
esp_err_t ble_manager_unpair_by_nickname(const char* name);

/**
 * @brief Renames a BLE device in NVS
 * @param old_name Current nickname
 * @param new_name New nickname to assign
 */
esp_err_t ble_manager_rename_by_nickname(const char* old_name, const char* new_name);

/**
 * @brief Sends a command to a BLE device.
 * @param mac_str MAC address of the target device
 * @param cmd Command string
 */
esp_err_t ble_manager_send_cmd(const char* mac_str, const char* cmd);

#endif
