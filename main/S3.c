#include <stdio.h>
#include <string.h>
#include <sys/param.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_event.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"

#include "gateway_types.h"
#include "cc1120_driver.h"
#include "ble_manager.h"
#include "wifi_manager.h"
#include "zigbee_manager.h"
#include "rf_manager.h"
#include "mqtt_manager.h"
#include "automation_manager.h"
#include "device_registry.h"
#include "cJSON.h"
#include "lvgl.h"
#include "esp_lvgl_port.h"
#include "lvgl_setup.h"

static const char *TAG = "GATEWAY_S3";

static QueueHandle_t gateway_queue = NULL;

static void send_full_system_sync(void);

/**
 * @brief Maps Zigbee Cluster ID to human-readable string (Level 3 lookup).
 */
const char* zigbee_cluster_id_to_name(const char* clus_hex) {
    uint16_t c = (uint16_t)strtol(clus_hex, NULL, 16);
    switch (c) {
        case 0x0000: return "Basic";
        case 0x0001: return "Power";
        case 0x0006: return "OnOff";
        case 0x0402: return "Temperature";
        case 0x0405: return "Humidity";
        case 0x0702: return "Metering";
        default: return clus_hex;
    }
}

/**
 * @brief Maps Zigbee Endpoint ID to human-readable appliance label (Level 2 lookup).
 */
const char* zigbee_ep_to_appliance(const char* device_nick, const char* ep_str) {
    // This lookup queries the registry for the label assigned to this endpoint index
    return device_registry_get_endpoint_label(device_nick, ep_str);
}

/**
 * @brief Maps Zigbee Attribute ID to human-readable string within a cluster (Level 4 lookup).
 */
const char* zigbee_attr_id_to_name(const char* clus_hex, const char* attr_hex) {
    uint16_t c = (uint16_t)strtol(clus_hex, NULL, 16);
    uint16_t a = (uint16_t)strtol(attr_hex, NULL, 16);

    switch (c) {
        case 0x0000: // Basic
            if (a == 0x0004) return "Manufacturer";
            if (a == 0x0005) return "Model";
            break;
        case 0x0001: // Power
            if (a == 0x0021) return "Battery";
            break;
        case 0x0006: // OnOff
            if (a == 0x0000) return "State";
            break;
        case 0x0402: // Temperature
            if (a == 0x0000) return "Value";
            break;
        case 0x0405: // Humidity
            if (a == 0x0000) return "Value";
            break;
        case 0x0702: // Metering
            if (a == 0x0000) return "Consumption";
            break;
    }
    
    return attr_hex; // Fallback to Hex if unknown
}

/**
 * @brief Maps WiFi resource paths to human-readable strings (Level 3/4 lookup).
 */
const char* wifi_id_to_property(const char* resource) {
    if (strcmp(resource, "relay") == 0) return "Switch";
    if (strcmp(resource, "meter") == 0) return "Power";
    return resource;
}

const char* wifi_id_to_attribute(const char* resource, const char* key) {
    if (strcmp(resource, "relay") == 0 && strcmp(key, "0") == 0) return "State";
    if (strcmp(resource, "meter") == 0 && strcmp(key, "power") == 0) return "Usage";
    return key;
}

/**
 * @brief Maps BLE Service/Characteristic UUIDs to human-readable strings (Level 3/4 lookup).
 */
const char* ble_id_to_property(const char* service_uuid) {
    // Example: 0x180D is Heart Rate Service
    if (strcmp(service_uuid, "180d") == 0) return "HeartRate";
    // Example: 0x180F is Battery Service
    if (strcmp(service_uuid, "180f") == 0) return "Battery";
    return service_uuid;
}

const char* ble_id_to_attribute(const char* service_uuid, const char* char_uuid) {
    if (strcmp(service_uuid, "180d") == 0 && strcmp(char_uuid, "2a37") == 0) return "BPM";
    if (strcmp(service_uuid, "180f") == 0 && strcmp(char_uuid, "2a19") == 0) return "Level";
    return char_uuid;
}

/**
 * @brief Maps Appliance labels for WiFi/BLE (Level 2 lookup).
 * WiFi/BLE devices often have a 1:1 mapping to appliances.
 */
const char* generic_id_to_appliance(const char* device_nick, const char* sub_id) {
    const char* label = device_registry_get_endpoint_label(device_nick, sub_id); // This needs to be implemented to query protocol managers
    return label ? label : "Main";
}

/**
 * @brief Unified Dispatcher - Protocol Abstraction Layer
 * Handles commands for Zigbee, WiFi, and BLE devices using a common interface.
 * @param target The resolved identity (Hardware ID + Source)
 * @param command The property or action to execute (e.g., "ON", "TOGGLE")
 */
void rule_engine_dispatcher(device_identity_t *target, const char* command) {
    if (target->source == INPUT_SOURCE_ZIGBEE) {
        // With Option B, the H2 handles short address resolution internally.
        // The S3 sends commands to H2 using the IEEE address (hardware_id).
        // The H2 has the mapping and forwards ZCL commands to the correct short address.
        if (strcmp(command, "TOGGLE") == 0) {
            // Parse the last 4 hex chars of IEEE as a fallback short address
            // In production, H2 maintains the IEEE<->short_addr mapping
            const char *hw_id = target->hardware_id;
            int len = strlen(hw_id);
            if (len >= 4) {
                uint16_t short_addr = (uint16_t)strtol(hw_id + len - 4, NULL, 16);
                zigbee_manager_send_toggle(short_addr);
            }
        } else if (strcmp(command, "ON") == 0) {
            const char *hw_id = target->hardware_id;
            int len = strlen(hw_id);
            if (len >= 4) {
                uint16_t short_addr = (uint16_t)strtol(hw_id + len - 4, NULL, 16);
                zigbee_manager_send_on(short_addr);
            }
        } else if (strcmp(command, "OFF") == 0) {
            const char *hw_id = target->hardware_id;
            int len = strlen(hw_id);
            if (len >= 4) {
                uint16_t short_addr = (uint16_t)strtol(hw_id + len - 4, NULL, 16);
                zigbee_manager_send_off(short_addr);
            }
        }
    } 
    else if (target->source == INPUT_SOURCE_WIFI) {
        wifi_manager_send_cmd(target->hardware_id, command);
    } 
    else if (target->source == INPUT_SOURCE_BLE_CMD) {
        // BLE devices often require a connection or specific GATT write
        // The hardware_id here is the MAC address
        ESP_LOGI(TAG, "Dispatcher: Sending BLE cmd '%s' to %s", command, target->hardware_id);
    }
}

/**
 * @brief Main Processor Task - Drains the queue and handles logic
 */
void process_task(void *pvParameters) {
    gateway_msg_t msg;
    ESP_LOGI(TAG, "Starting Process Task");

    while (1) {
        if (xQueueReceive(gateway_queue, &msg, portMAX_DELAY)) {
            ESP_LOGI(TAG, "[PROCESS] Source: %d | Len: %d | Time: %lld", 
                     msg.source, (int)msg.data_len, msg.timestamp);

            if (msg.source == INPUT_SOURCE_BLE_CMD || msg.source == INPUT_SOURCE_MQTT) {
                ESP_LOGI(TAG, "BLE Command: %.*s", (int)msg.data_len, msg.data);
                // Check if the mobile app sent the string "join"
                if (msg.data_len >= 4 && memcmp(msg.data, "join", 4) == 0) {
                    ESP_LOGI(TAG, "BLE trigger: Opening Zigbee network steering for 180s");
                    zigbee_manager_start_network_steering();
                }
                // Check for "toggle:XXXX" where XXXX is hex short address
                else if (msg.data_len >= 11 && memcmp(msg.data, "toggle:", 7) == 0) {
                    char addr_str[5] = {0};
                    memcpy(addr_str, (char*)msg.data + 7, 4);
                    uint16_t target_addr = (uint16_t)strtol(addr_str, NULL, 16);
                    zigbee_manager_send_toggle(target_addr);
                }
                // Check for "read:addr:cluster:attr"
                else if (msg.data_len >= 21 && memcmp(msg.data, "read:", 5) == 0) {
                    char addr_s[5]={0}, clus_s[7]={0}, attr_s[7]={0};
                    sscanf((char*)msg.data, "read:%4s:%6s:%6s", addr_s, clus_s, attr_s);
                    zigbee_manager_send_read_attr((uint16_t)strtol(addr_s, NULL, 16), 
                                         (uint16_t)strtol(clus_s, NULL, 16), 
                                         (uint16_t)strtol(attr_s, NULL, 16));
                }
                // Check for "write:addr:cluster:attr:type:val"
                else if (msg.data_len >= 30 && memcmp(msg.data, "write:", 6) == 0) {
                    char addr_s[5]={0}, clus_s[7]={0}, attr_s[7]={0}, type_s[5]={0}, val_s[7]={0};
                    sscanf((char*)msg.data, "write:%4s:%6s:%6s:%s:%s", addr_s, clus_s, attr_s, type_s, val_s);
                    zigbee_manager_send_write_attr((uint16_t)strtol(addr_s, NULL, 16), 
                                          (uint16_t)strtol(clus_s, NULL, 16), 
                                          (uint16_t)strtol(attr_s, NULL, 16),
                                          (uint8_t)strtol(type_s, NULL, 16),
                                          (uint16_t)strtol(val_s, NULL, 10));
                }
                // Check for "SET_MQTT_BROKER:uri;user;pass;instance_name" (user and pass can be empty)
                else if (msg.data_len >= 17 && memcmp(msg.data, "SET_MQTT_BROKER:", 16) == 0) {
                    char payload[256] = {0};
                    size_t p_len = MIN(msg.data_len - 16, sizeof(payload) - 1);
                    memcpy(payload, (char*)msg.data + 16, p_len);

                    // Ensure payload is null-terminated for strtok_r
                    if (p_len < sizeof(payload)) {
                        payload[p_len] = '\0';
                    } else {
                        payload[sizeof(payload) - 1] = '\0';
                    }

                    char *saveptr;
                    char *uri = strtok_r(payload, ";", &saveptr);
                    char *user = strtok_r(NULL, ";", &saveptr);
                    char *pass = strtok_r(NULL, ";", &saveptr);
                    char *inst = strtok_r(NULL, ";", &saveptr);

                    ESP_LOGI(TAG, "BLE Request: Changing MQTT broker to %s", uri ? uri : "NULL");
                    mqtt_manager_set_broker(uri ? uri : "", user ? user : "", pass ? pass : "", inst ? inst : "NONE");
                }
                // Check for "CLEAR_MQTT_BROKER"
                else if (msg.data_len >= 17 && memcmp(msg.data, "CLEAR_MQTT_BROKER", 17) == 0) {
                    ESP_LOGI(TAG, "BLE Request: Clearing MQTT broker configuration");
                    mqtt_manager_clear_broker();
                }
                // Check for "GET_MQTT_CONFIG"
                else if (msg.data_len >= 15 && memcmp(msg.data, "GET_MQTT_CONFIG", 15) == 0) {
                    ESP_LOGI(TAG, "BLE Request: Getting MQTT configuration");
                    mqtt_manager_get_info();
                }
                // Check for "LIST_MQTT_BROKERS"
                else if (msg.data_len >= 17 && memcmp(msg.data, "LIST_MQTT_BROKERS", 17) == 0) {
                    ESP_LOGI(TAG, "BLE Request: Listing mDNS MQTT brokers");
                    mqtt_manager_list_mdns_brokers();
                }
                // Check for "CONFIRM_NAME:type;id;vendor;model;room;box;label;{config_json}"
                // config_json format: {"types":{"clus:attr":"type",...},"eps":{"1":["clusters"],...}}
                else if (msg.data_len >= 13 && memcmp(msg.data, "CONFIRM_NAME:", 13) == 0) {
                    char payload[1536] = {0};
                    memcpy(payload, (char*)msg.data + 13, MIN(msg.data_len - 13, sizeof(payload) - 1));
                    
                    char *saveptr;
                    char *type = strtok_r(payload, ";", &saveptr);
                    char *id = strtok_r(NULL, ";", &saveptr);
                    char *vendor = strtok_r(NULL, ";", &saveptr);
                    char *model = strtok_r(NULL, ";", &saveptr);
                    char *room = strtok_r(NULL, ";", &saveptr);
                    char *box  = strtok_r(NULL, ";", &saveptr);
                    char *label = strtok_r(NULL, ";", &saveptr);
                    char *config_json = NULL;
                    if (saveptr && *saveptr) {
                        config_json = saveptr;
                    }
                    
                    if (type && id && vendor && model && room && label) {
                        char final_name[128];
                        /* Compose Custom Name from Mobile-provided Vendor/Model + Location Components */
                        snprintf(final_name, sizeof(final_name), "%s %s %s%s%s %s", 
                                 vendor, model, room, 
                                 (box && strlen(box) > 0) ? " " : "", (box && strlen(box) > 0) ? box : "",
                                 label);
                        
                        if (strcmp(type, "ZIGBEE") == 0) {
                            // Parse config JSON to extract endpoint labels
                            char *endpoint_labels_json = NULL;
                            if (config_json && config_json[0] == '{') {
                                cJSON *root = cJSON_Parse(config_json);
                                if (root) {
                                    cJSON *eps_obj = cJSON_GetObjectItem(root, "eps");
                                    if (cJSON_IsObject(eps_obj)) {
                                        // Convert eps object to array for enrollment: [{"ep":1,"label":"Main"},...]
                                        cJSON *ep_array = cJSON_CreateArray();
                                        int ep_count = cJSON_GetArraySize(eps_obj);
                                        for (int i = 0; i < ep_count; i++) {
                                            cJSON *ep_item = cJSON_GetArrayItem(eps_obj, i);
                                            if (ep_item) {
                                                // eps keys are strings like "1", "2", etc.
                                                // For now assign default labels based on EP index
                                                // The actual labels come from the UI but we don't have custom names per EP yet
                                            }
                                        }
                                        // Build simple endpoint labels JSON: [{"ep":1,"label":"Main"},{"ep":2,"label":"Secondary"},...]
                                        int ep_index = 0;
                                        cJSON *ep_element = NULL;
                                        cJSON_ArrayForEach(ep_element, eps_obj) {
                                            cJSON *ep_entry = cJSON_CreateObject();
                                            cJSON_AddNumberToObject(ep_entry, "ep", ++ep_index);
                                            cJSON_AddStringToObject(ep_entry, "label", ep_index == 1 ? "Main" : "Secondary");
                                            cJSON_AddItemToArray(ep_array, ep_entry);
                                        }
                                        if (cJSON_GetArraySize(ep_array) > 0) {
                                            endpoint_labels_json = cJSON_PrintUnformatted(ep_array);
                                        }
                                        cJSON_Delete(ep_array);
                                    }
                                    cJSON_Delete(root);
                                }
                            }
                            
                            zigbee_manager_finalize_enrollment(id, final_name, config_json, endpoint_labels_json);
                            if (endpoint_labels_json) free(endpoint_labels_json);
                        } else if (strcmp(type, "BLE") == 0) {
                            ble_manager_finalize_enrollment(id, final_name);
                        } else if (strcmp(type, "WIFI") == 0) {
                            ESP_LOGI(TAG, "WiFi finalized: %s -> %s", id, final_name);
                            // TODO: Implement actual WiFi persistence in a wifi_db NVS namespace
                            char ok[64];
                            snprintf(ok, sizeof(ok), "ENROLL_OK:WIFI;%s", id);
                            ble_manager_notify_app((const uint8_t*)ok, strlen(ok));
                        }
                    }
                }
                // Check for "UNPAIR_DEVICE:nickname"
                else if (msg.data_len >= 15 && memcmp(msg.data, "UNPAIR_DEVICE:", 14) == 0) {
                    char name[64] = {0};
                    memcpy(name, (char*)msg.data + 14, MIN(msg.data_len - 14, sizeof(name)-1));
                    ESP_LOGI(TAG, "BLE Request: Unpairing device '%s'", name);
                    
                    // Clean up protocol-specific DBs and the global identity registry
                    zigbee_manager_unpair_by_nickname(name);
                    ble_manager_unpair_by_nickname(name);
                    device_registry_unregister(name);

                    ble_manager_notify_app((const uint8_t*)"UNPAIR_OK", 9);
                }
                // Check for "RENAME_DEVICE:old;new"
                else if (msg.data_len >= 15 && memcmp(msg.data, "RENAME_DEVICE:", 14) == 0) {
                    char payload[128] = {0};
                    memcpy(payload, (char*)msg.data + 14, MIN(msg.data_len - 14, sizeof(payload)-1));
                    char *saveptr;
                    char *old_n = strtok_r(payload, ";", &saveptr);
                    char *new_n = strtok_r(NULL, ";", &saveptr);
                    
                    if (old_n && new_n) {
                        ESP_LOGI(TAG, "BLE Request: Renaming '%s' to '%s'", old_n, new_n);
                        
                        // 1. Get identity before deleting old nick
                        device_identity_t ident;
                        if (device_registry_get_by_nick(old_n, &ident) == ESP_OK) {
                            // 2. Update protocol DBs
                            zigbee_manager_rename_by_nickname(old_n, new_n);
                            ble_manager_rename_by_nickname(old_n, new_n);
                            
                            // 3. Update automation registry (Delete old, Register new)
                            device_registry_unregister(old_n);
                            device_registry_register(new_n, ident.source, ident.hardware_id);
                            
                            ble_manager_notify_app((const uint8_t*)"RENAME_OK", 9);
                        } else {
                            ble_manager_notify_app((const uint8_t*)"RENAME_ERR", 10);
                        }
                    }
                }

                // Check for "ADD_RULE:rule_name;trig_nick;trig_val;logic"
                else if (msg.data_len >= 10 && memcmp(msg.data, "ADD_RULE:", 9) == 0) {
                    automation_rule_t rule;
                    char payload[512] = {0};
                    memcpy(payload, (char*)msg.data + 9, MIN(msg.data_len - 9, sizeof(payload)-1));
                    char *saveptr;
                    strncpy(rule.name,         strtok_r(payload, ";", &saveptr), 15);
                    strncpy(rule.trigger_nick, strtok_r(NULL, ";", &saveptr), 31);
                    strncpy(rule.trigger_val,  strtok_r(NULL, ";", &saveptr), 15);
                    strncpy(rule.logic,        strtok_r(NULL, ";", &saveptr), 255);
                    
                    automation_add_rule(&rule);
                    ble_manager_notify_app((const uint8_t*)"RULE_OK", 7);
                }
                // Check for "SYNC_ALL" - Full restoration query
                else if (msg.data_len >= 8 && memcmp(msg.data, "SYNC_ALL", 8) == 0) {
                    ESP_LOGI(TAG, "BLE Request: Full system sync initiated");
                    send_full_system_sync();
                }
                // Check for "LIST_DEVICES"
                else if (msg.data_len >= 12 && memcmp(msg.data, "LIST_DEVICES", 12) == 0) {
                    char json_buffer[512];
                    device_registry_list_json(json_buffer, sizeof(json_buffer));
                    ble_manager_notify_app((const uint8_t*)json_buffer, strlen(json_buffer));
                }

            } else if (msg.source == INPUT_SOURCE_WIFI) {
                // Check if this is an onboarding "Join" request from a newly provisioned device
                if (msg.data_len >= 8 && memcmp(msg.data, "HELLO:", 6) == 0) {
                    char dev_id[64] = {0};
                    memcpy(dev_id, (char*)msg.data + 6, MIN(msg.data_len - 6, sizeof(dev_id)-1));
                    
                    ESP_LOGI(TAG, "WiFi Onboarding: New device identified: %s. Awaiting user name.", dev_id);
                    
                    // Notify app: WAIT_NAME:type;id;metadata
                    char wait_msg[128];
                    snprintf(wait_msg, sizeof(wait_msg), "WAIT_NAME:WIFI;%s;{}", dev_id);
                    ble_manager_notify_app((const uint8_t*)wait_msg, strlen(wait_msg));
                } else {
                    char wifi_log[300];
                    snprintf(wifi_log, sizeof(wifi_log), "WIFI_DATA:%.*s", (int)msg.data_len, msg.data);
                    
                    // Automation Trigger for WiFi
                    char nick[32];
                    // Note: In WiFi, hardware_id is currently the stringified IP or ID
                    if (automation_get_nickname(INPUT_SOURCE_WIFI, (char*)msg.data, nick, sizeof(nick)) == ESP_OK) {
                        // Assumes WiFi sensors send payload as "attribute:value"
                        automation_evaluate_rules(nick, "Main", "WiFi", "Data", (char*)msg.data);
                    }
                    
                    mqtt_manager_publish(wifi_log);
                }
            } else if (msg.source == INPUT_SOURCE_ZIGBEE) {
                char* payload = (char*)msg.data;
                ESP_LOGI(TAG, "Zigbee Data: %s", payload);
                mqtt_manager_publish(payload);

                /* Relay Advertise info to Flutter via BLE */
                if (strncmp(payload, "ZB_JOINED:", 10) == 0) {
                    char ieee[17], addr[5], cap[3];
                    if (sscanf(payload, "ZB_JOINED:%16[^,],%4[^,],%2s", ieee, addr, cap) == 3) {
                        char ble_msg[128];
                        /* Notify App: New device identified, awaiting discovery info and user names */
                         snprintf(ble_msg, sizeof(ble_msg), "WAIT_NAME:ZIGBEE;%s;{\"addr\":\"%s\",\"cap\":\"%s\"}", 
                                  ieee, addr, cap);
                        ble_manager_notify_app((const uint8_t*)ble_msg, strlen(ble_msg));
                    }
                }
                /* Relay Endpoint/Cluster discovery to Flutter */
                else if (strncmp(payload, "ZB_DESC:", 8) == 0) {
                    /* Forward raw descriptor to Flutter. 
                       Flutter will use the DeviceID and Cluster list to perform lookup for UI icons and Data Types. */
                    ble_manager_notify_app((const uint8_t*)payload, strlen(payload));
                }
                else if (strncmp(payload, "ZC_READ:", 8) == 0) {
                    ble_manager_notify_app((const uint8_t*)payload, strlen(payload));
                }
                else if (strncmp(payload, "ZC_DISC_ATTR:", 13) == 0) {
                    ble_manager_notify_app((const uint8_t*)payload, strlen(payload));
                }
                if (strncmp(payload, "ZC_RPT:", 7) == 0) {
                    char addr[5] = {0}, ep[4] = {0}, clus[5] = {0}, attr[5] = {0}, val[16] = {0}, nick[32] = {0};
                    // Expected format: ZC_RPT:ADDR:EP:CLUSTER:ATTR:TYPE:VALUE
                    if (sscanf(payload, "ZC_RPT:%4[^:]:%3[^:]:%4[^:]:%4[^:]:%*[^:]:%15s", addr, ep, clus, attr, val) == 5) {
                        if (device_registry_get_nick(INPUT_SOURCE_ZIGBEE, addr, nick, sizeof(nick)) == ESP_OK) {
                            const char* app_label = zigbee_ep_to_appliance(nick, ep);
                            const char* clus_name = zigbee_cluster_id_to_name(clus);
                            const char* attr_name = zigbee_attr_id_to_name(clus, attr);
                            device_registry_update_attribute_state(nick, app_label, clus_name, attr_name, val);
                            automation_evaluate_rules(nick, app_label, clus_name, attr_name, val);
                        }
                    }
                    ble_manager_notify_app((const uint8_t*)payload, msg.data_len);
                } 
                else if (strncmp(payload, "META:", 5) == 0 ||
                           strncmp(payload, "ZC_READ:", 8) == 0 ||
                           strncmp(payload, "ZC_WRITE:", 9) == 0 ||
                           strncmp(payload, "ZC_CNF:", 7) == 0) {
                    // These are already processed and formatted ZCL messages.
                    // Forward them to the mobile app as well.
                    ble_manager_notify_app((const uint8_t*)payload, msg.data_len);
                } else if (strncmp(payload, "RAW:", 4) == 0) {
                    // Raw APS data, you might want to forward this too or process differently
                    ble_manager_notify_app((const uint8_t*)payload, msg.data_len);
                }
            } else if (msg.source == INPUT_SOURCE_RF_433 || msg.source == INPUT_SOURCE_RF_868) {
                const rf_protocol_t* proto = rf_manager_identify_protocol(msg.data, msg.data_len);
                if (proto) {
                    char rf_log[128];
                    snprintf(rf_log, sizeof(rf_log), "RF_DATA:Vendor=%s:Protocol=%s", proto->vendor, proto->protocol);
                    ESP_LOGI(TAG, "%s", rf_log);
                    mqtt_manager_publish(rf_log);
                } else if (msg.data_len >= 2) {
                    ESP_LOGI(TAG, "RF Unknown: First bytes: 0x%02X 0x%02X", msg.data[0], msg.data[1]);
                }
            }
        }
    }
}

void send_full_system_sync(void) {
    // 1. Send the global device registry (Nicks <-> HW IDs)
    char json_buffer[512];
    device_registry_list_json(json_buffer, sizeof(json_buffer));
    ble_manager_notify_app((const uint8_t*)json_buffer, strlen(json_buffer));

    // 2. Send protocol-specific metadata (includes Level 2 Appliance Labels)
    zigbee_manager_send_nvs_devices_to_app();
    ble_manager_send_nvs_devices_to_app();

    // 3. Send all automation rules
    automation_send_rules_to_app();
}

static esp_err_t zigbee_notify_callback(const uint8_t *data, size_t len) {
    // Dummy callback
    return ESP_OK;
}

static esp_err_t mqtt_notify_callback(const uint8_t *data, size_t len) {
    // Dummy callback
    return ESP_OK;
}

void lvgl_ui_task(void *pvParameters);

void app_main(void)
{
    ESP_LOGI(TAG, "Display Test Starting...");

    bsp_display_start();

    bsp_display_brightness_set(100);

    if (bsp_display_lock(0)) {
        lv_obj_t *scr = lv_screen_active();
        lv_obj_t *label = lv_label_create(scr);
        lv_label_set_text(label, "Gateway multi canale");
        lv_obj_set_style_text_font(label, &lv_font_montserrat_32, 0);
        lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 0);
        bsp_display_unlock();
    }

    // WiFi and Network run on Core 0. UI Pinned to Core 1 to avoid contention.
    xTaskCreatePinnedToCore(lvgl_ui_task, "lvgl_ui_task", 4096, NULL, 20, NULL, 1);

    ESP_LOGI(TAG, "Display Test Running...");

    ESP_LOGI(TAG, "Initializing gateway...");

    // Initialize NVS
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    // Create the gateway message queue
    gateway_queue = xQueueCreate(20, sizeof(gateway_msg_t));

    // Initialize all managers
    device_registry_init();
    wifi_manager_init(gateway_queue);
    ble_manager_init(gateway_queue);
    rf_manager_init(gateway_queue);
    zigbee_manager_init(gateway_queue, zigbee_notify_callback);
    // mqtt_manager_init(gateway_queue, mqtt_notify_callback);
    automation_init();

    // Start the main processing task
    xTaskCreate(process_task, "process_task", 8192, NULL, 5, NULL);


}

void lvgl_ui_task(void *pvParameters) {
    ESP_LOGI(TAG, "LVGL UI task started");
    
    while (1) {
        if (bsp_display_lock(10)) {
            lv_timer_handler();
            bsp_display_unlock();
        }
        // REDUCE BUS LOAD: 25Hz refresh instead of 100Hz (Match Working Example logic)
        vTaskDelay(pdMS_TO_TICKS(40)); 
    }
}
