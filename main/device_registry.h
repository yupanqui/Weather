#ifndef DEVICE_REGISTRY_H
#define DEVICE_REGISTRY_H

#include "esp_err.h"
#include "gateway_types.h"

/**
 * @brief Initializes the registry and loads all mappings from NVS into RAM cache.
 */
esp_err_t device_registry_init(void);

/**
 * @brief Registers a link between a human-readable nickname and hardware info.
 */
esp_err_t device_registry_register(const char* nick, input_source_t source, const char* hardware_id);

/**
 * @brief Removes a device from the registry.
 */
esp_err_t device_registry_unregister(const char* nick);

/**
 * @brief Resolves a nickname to a hardware identity (RAM lookup).
 */
esp_err_t device_registry_get_by_nick(const char* nick, device_identity_t *out_info);

/**
 * @brief Resolves hardware info to a nickname (RAM lookup).
 */
esp_err_t device_registry_get_nick(input_source_t source, const char* hardware_id, char* out_nick, size_t max_len);

/**
 * @brief Generates a JSON list of all enrolled devices for the UI.
 */
void device_registry_list_json(char *buffer, size_t max_len);

/**
 * @brief Updates the last known state for a specific attribute of a device.
 * This state is stored in RAM only and is not persisted to NVS.
 *
 * @param nick The nickname of the device.
 * @param ep_label The appliance label (Level 2).
 * @param clus_name The cluster name (Level 3).
 * @param attr_name The attribute name (Level 4).
 * @param val The new value to store.
 */
void device_registry_update_attribute_state(const char* nick, const char* ep_label, const char* clus_name, const char* attr_name, const char* val);

/**
 * @brief Retrieves the last known state for a specific attribute of a device.
 * @param nick The nickname of the device.
 * @param full_attr_path The full path to the attribute (e.g., "Main_Light.OnOff.State").
 */
const char* device_registry_get_attribute_state(const char* nick, const char* full_attr_path);

/**
 * @brief Retrieves the user-defined appliance label for a specific endpoint of a device.
 * This function delegates to protocol-specific managers.
 * @param device_nick The nickname of the device.
 * @param ep_str The string representation of the endpoint ID (e.g., "1", "2").
 * @return const char* The appliance label, or ep_str if no custom label is found.
 */
const char* device_registry_get_endpoint_label(const char* device_nick, const char* ep_str);

#endif
