#include "automation_manager.h"
#include "ble_manager.h"
#include <string.h>
#include "esp_log.h"
#include "nvs.h"
#include "device_registry.h"
#include "rule_engine.h"
#include "rule_provider.h"
#include "cJSON.h"

static const char *TAG = "AUTO_MGR";

typedef struct rule_node {
    automation_rule_t rule;
    RuleAST *ast;
    struct rule_node *next;
} rule_node_t;

static rule_node_t *rules_cache = NULL;

static void add_rule_to_cache(automation_rule_t *rule) {
    char err_buf[64];
    rule_node_t *node = malloc(sizeof(rule_node_t));
    if (node) {
        memcpy(&node->rule, rule, sizeof(automation_rule_t));
        node->ast = rule_parse(rule->logic, err_buf, sizeof(err_buf));
        if (!node->ast) ESP_LOGE(TAG, "Rule parse error (%s): %s", rule->name, err_buf);
        node->next = rules_cache;
        rules_cache = node;
    }
}

void automation_init(void) {
    nvs_iterator_t it = NULL;
    if (nvs_entry_find("nvs", "rules_db", NVS_TYPE_STR, &it) != ESP_OK) {
        it = NULL;
    }
    while (it != NULL) {
        nvs_entry_info_t info;
        nvs_entry_info(it, &info);

        nvs_handle_t handle;
        char val[512];
        size_t len = sizeof(val);
        if (nvs_open("rules_db", NVS_READONLY, &handle) == ESP_OK) {
            if (nvs_get_str(handle, info.key, val, &len) == ESP_OK) {
                cJSON *json = cJSON_Parse(val);
                if (json) {
                    automation_rule_t rule;
                    memset(&rule, 0, sizeof(rule));
                    strncpy(rule.name, info.key, sizeof(rule.name) - 1);
                    cJSON *item;
                    if ((item = cJSON_GetObjectItem(json, "trig_n")) && item->valuestring)
                        strncpy(rule.trigger_nick, item->valuestring, sizeof(rule.trigger_nick) - 1);
                    if ((item = cJSON_GetObjectItem(json, "trig_v")) && item->valuestring)
                        strncpy(rule.trigger_val, item->valuestring, sizeof(rule.trigger_val) - 1);
                    if ((item = cJSON_GetObjectItem(json, "logic")) && item->valuestring)
                        strncpy(rule.logic, item->valuestring, sizeof(rule.logic) - 1);
                    add_rule_to_cache(&rule);
                    cJSON_Delete(json);
                }
            }
            nvs_close(handle);
        }
        if (nvs_entry_next(&it) != ESP_OK) {
            it = NULL;
        }
    }
    ESP_LOGI(TAG, "Automation Manager: Rules loaded into RAM cache.");
}

esp_err_t automation_add_rule(automation_rule_t *rule) {
    if (strlen(rule->name) > 15) return ESP_ERR_INVALID_ARG;

    nvs_handle_t handle;
    if (nvs_open("rules_db", NVS_READWRITE, &handle) != ESP_OK) return ESP_FAIL;

    cJSON *json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "trig_n", rule->trigger_nick);
    cJSON_AddStringToObject(json, "trig_v", rule->trigger_val);
    cJSON_AddStringToObject(json, "logic", rule->logic);
    char *val_str = cJSON_PrintUnformatted(json);

    esp_err_t err = nvs_set_str(handle, rule->name, val_str);
    nvs_commit(handle);
    nvs_close(handle);

    free(val_str);
    cJSON_Delete(json);
    if (err == ESP_OK) add_rule_to_cache(rule);
    return err;
}

esp_err_t automation_register_device(const char* nick, input_source_t source, const char* hardware_id) {
    return device_registry_register(nick, source, hardware_id);
}

esp_err_t automation_get_device(const char* nick, device_identity_t *out_info) {
    return device_registry_get_by_nick(nick, out_info);
}

esp_err_t automation_get_nickname(input_source_t source, const char* hardware_id, char* out_nick, size_t max_len) {
    return device_registry_get_nick(source, hardware_id, out_nick, max_len);
}

esp_err_t automation_unregister_device(const char* nick) {
    return device_registry_unregister(nick);
}

void automation_evaluate_rules(const char* dev, const char* ep, const char* clus, const char* attr, const char* val) {
    const RuleProvider *prov = get_system_rule_provider();
    
    Trigger event;
    memset(&event, 0, sizeof(event));
    event.type = TRIG_DEVICE_EVENT;
    
    // Populate subject levels
    if (dev && dev[0]) {
        event.subject.type = SUBJECT_DEVICE;
        strncpy(event.subject.levels[0], dev, 31);
        strncpy(event.subject.levels[1], ep, 31);
        strncpy(event.subject.levels[2], clus, 31);
        strncpy(event.subject.levels[3], attr, 31);
        event.subject.num_levels = 4;
    } else {
        event.subject.type = SUBJECT_DEVICE;
        strncpy(event.subject.levels[0], ep, 31);
        strncpy(event.subject.levels[1], clus, 31);
        strncpy(event.subject.levels[2], attr, 31);
        event.subject.num_levels = 3;
    }
    
    strncpy(event.event_name, "CHANGED", 31);
    rule_provider_set_context_event(&event);

    rule_node_t *curr = rules_cache;
    while (curr) {
        if (curr->ast && rule_is_triggered(curr->ast, prov)) {
            ESP_LOGI(TAG, "Executing Rule: %s", curr->rule.name);
            rule_execute(curr->ast, prov);
        }
        curr = curr->next;
    }
}

void automation_send_rules_to_app(void) {
    rule_node_t *curr = rules_cache;
    while (curr) {
        char frame[512];
        // Format: RULE_DATA:name;trig_nick;trig_val;logic
        snprintf(frame, sizeof(frame), "RULE_DATA:%s;%s;%s;%s", 
                 curr->rule.name, curr->rule.trigger_nick, 
                 curr->rule.trigger_val, curr->rule.logic);
        ble_manager_notify_app((const uint8_t*)frame, strlen(frame));
        curr = curr->next;
    }
}
