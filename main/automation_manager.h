#ifndef AUTOMATION_MANAGER_H
#define AUTOMATION_MANAGER_H

#include "esp_err.h"
#include "gateway_types.h"
#include "device_registry.h"

/**
 * @brief Initialize automation manager
 */
void automation_init(void);

/**
 * @brief Rule structure
 */
typedef struct {
    char name[16];           // NVS Key (User chosen)
    char trigger_nick[32];   // Filtering: only eval if this device reports
    char trigger_val[16];    // Filtering: only eval if val matches (or "*" for any)
    char logic[256];         // The IFTTT Grammar
} automation_rule_t;

/**
 * @brief Stores a mapping between a nickname and its hardware identity
 */
esp_err_t automation_register_device(const char* nick, input_source_t source, const char* hardware_id);

/**
 * @brief Looks up a device's hardware info by its nickname
 */
esp_err_t automation_get_device(const char* nick, device_identity_t *out_info);

/**
 * @brief Looks up a device's nickname by its hardware ID
 */
esp_err_t automation_get_nickname(input_source_t source, const char* hardware_id, char* out_nick, size_t max_len);

/**
 * @brief Removes a device from the identity registry
 * @param nick The nickname key to remove
 */
esp_err_t automation_unregister_device(const char* nick);

/**
 * @brief Adds a new automation rule to NVS
 */
esp_err_t automation_add_rule(automation_rule_t *rule);

/**
 * @brief Sends all cached rules to the mobile app via BLE
 */
void automation_send_rules_to_app(void);

/**
 * @brief Evaluates incoming events against stored rules
 */
void automation_evaluate_rules(const char* dev_nick, const char* ep_label, const char* clus_name, const char* attr_name, const char* val);

#endif