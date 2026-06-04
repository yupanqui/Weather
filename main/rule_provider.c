#include "rule_provider.h"
#include "device_registry.h"
#include "zigbee_manager.h"
#include "wifi_manager.h"
#include "ble_manager.h"
#include "esp_zigbee.h"
#include "esp_log.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static const char *TAG = "rule_provider";

static Trigger _current_event_context;

// Simple internal state for 3 timers
static int _timer_seconds[3] = {0, 0, 0};
static bool _timer_active[3] = {false, false, false};

/**
 * @brief Retrieves the last known state of a specific attribute for a device.
 */
static bool sys_get_value(const Subject *s, Value *out) {
    if (s->type == SUBJECT_TIMER) {
        int idx = s->timer_num - 1;
        if (idx < 0 || idx >= 3) return false;
        out->type = VAL_SCALAR;
        strcpy(out->text, _timer_active[idx] ? "ACTIVE" : "INACTIVE");
        return true;
    }

    // Normalized Device Nickname and Path
    const char* nick = NULL;
    char path[128];

    if (s->num_levels == 3) {
        // Appliance.Property.Attribute (Device is inferred or broad)
        nick = ""; // device_registry should handle empty nick as "find first match" or "any"
        snprintf(path, sizeof(path), "%s.%s.%s", s->levels[0], s->levels[1], s->levels[2]);
    } else if (s->num_levels == 4) {
        // Device.Appliance.Property.Attribute
        nick = s->levels[0];
        snprintf(path, sizeof(path), "%s.%s.%s", s->levels[1], s->levels[2], s->levels[3]);
    } else {
        return false;
    }

    const char* attr_state = device_registry_get_attribute_state(nick, path);
    if (!attr_state) return false;

    if (strcmp(attr_state, "ON") == 0) { out->type = VAL_ON; strcpy(out->text, "ON"); }
    else if (strcmp(attr_state, "OFF") == 0) { out->type = VAL_OFF; strcpy(out->text, "OFF"); }
    else {
        out->type = VAL_SCALAR;
        strncpy(out->text, attr_state, sizeof(out->text) - 1);
    }
    return true;
}

static bool subjects_equal(const Subject *a, const Subject *b) {
    if (a->type != b->type) return false;
    if (a->type == SUBJECT_TIMER) return a->timer_num == b->timer_num;
    if (a->num_levels != b->num_levels) return false;
    for (int i = 0; i < a->num_levels; i++) {
        if (strcmp(a->levels[i], b->levels[i]) != 0) return false;
    }
    return true;
}

static bool sys_check_event(const Trigger *rule_trigger) {
    if (rule_trigger->type != _current_event_context.type) return false;

    if (rule_trigger->type == TRIG_DEVICE_EVENT) {
        if (!subjects_equal(&rule_trigger->subject, &_current_event_context.subject)) return false;
        // If event_name is empty in context, it's a generic "any event" for that subject
        if (rule_trigger->event_name[0] == '\0') return true;
        return (strcmp(rule_trigger->event_name, _current_event_context.event_name) == 0);
    }

    if (rule_trigger->type == TRIG_TIMER_EXPIRES) {
        return subjects_equal(&rule_trigger->subject, &_current_event_context.subject);
    }

    if (rule_trigger->type == TRIG_TIME_IS) {
        // Time triggers are usually handled by a background task checking rules every minute
        // In this context-based dispatcher, we just compare literals
        return (strcmp(rule_trigger->time_literal, _current_event_context.time_literal) == 0);
    }

    return false;
}

static void sys_perform_action(const Statement *s) {
    if (s->type == STMT_DELAY) {
        ESP_LOGI(TAG, "Executing DELAY %d seconds", s->number);
        vTaskDelay(pdMS_TO_TICKS(s->number * 1000));
        return;
    }

    if (s->type == STMT_SET_TIMER) {
        if (s->subject.type == SUBJECT_TIMER) {
            int idx = s->subject.timer_num - 1;
            if (idx >= 0 && idx < 3) {
                _timer_seconds[idx] = s->number;
                _timer_active[idx] = true;
                ESP_LOGI(TAG, "Timer %d set for %d seconds", s->subject.timer_num, s->number);
            }
        }
        return;
    }

    if (s->type == STMT_CLEAR_TIMER) {
        if (s->subject.type == SUBJECT_TIMER) {
            int idx = s->subject.timer_num - 1;
            if (idx >= 0 && idx < 3) {
                _timer_active[idx] = false;
                ESP_LOGI(TAG, "Timer %d cleared", s->subject.timer_num);
            }
        }
        return;
    }

    // Device Actions
    const char *nick = (s->subject.num_levels == 4) ? s->subject.levels[0] : s->subject.levels[0]; // Simplification
    device_identity_t target;
    if (device_registry_get_by_nick(nick, &target) != ESP_OK) {
        ESP_LOGW(TAG, "Device %s not found in registry", nick);
        return;
    }

    if (target.source == INPUT_SOURCE_ZIGBEE) {
        ezb_extaddr_t ieee;
        uint16_t addr = EZB_NWK_ADDR_UNKNOWN;
        for (int i = 0; i < 8; i++) {
            sscanf(target.hardware_id + (i * 2), "%02hhx", &ieee.u8[7 - i]);
        }

        if (ezb_address_short_by_extended(&ieee, &addr) == EZB_ERR_NONE) {
            if (s->type == STMT_TOGGLE) {
                zigbee_manager_send_toggle(addr);
            } else if (s->type == STMT_ON) {
                zigbee_manager_send_on(addr);
            } else if (s->type == STMT_OFF) {
                zigbee_manager_send_off(addr);
            } else if (s->type == STMT_ASSIGN) {
                // Generic write - needs cluster/attr inference from subject
                // Using 0x0006/0x0000 as a default for binary-like assigns
                uint16_t val = (atoi(s->val.text) > 0 || strcmp(s->val.text, "ON") == 0) ? 1 : 0;
                zigbee_manager_send_write_attr(addr, 0x0006, 0x0000, 0x10, val);
            }
        }
    } else if (target.source == INPUT_SOURCE_WIFI) {
        const char *cmd = "TOGGLE";
        if (s->type == STMT_ON) cmd = "ON";
        else if (s->type == STMT_OFF) cmd = "OFF";
        else if (s->type == STMT_ASSIGN) cmd = s->val.text;
        wifi_manager_send_cmd(target.hardware_id, cmd);
    } else if (target.source == INPUT_SOURCE_BLE_CMD) {
        const char *cmd = "TOGGLE";
        if (s->type == STMT_ON) cmd = "ON";
        else if (s->type == STMT_OFF) cmd = "OFF";
        else if (s->type == STMT_ASSIGN) cmd = s->val.text;
        ble_manager_send_cmd(target.hardware_id, cmd);
    }
}

static bool sys_check_time(CompareOp op, const char *literal, ExprType type) {
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);

    if (type == EXPR_TIME_COMPARE) {
        int h, m;
        if (sscanf(literal, "%d:%d", &h, &m) != 2) return false;
        int cur_m = timeinfo.tm_hour * 60 + timeinfo.tm_min;
        int tgt_m = h * 60 + m;
        switch (op) {
            case OP_EQ: return cur_m == tgt_m;
            case OP_GT: return cur_m > tgt_m;
            case OP_LT: return cur_m < tgt_m;
            case OP_GTE: return cur_m >= tgt_m;
            case OP_LTE: return cur_m <= tgt_m;
            case OP_NEQ: return cur_m != tgt_m;
        }
    } else if (type == EXPR_DATE_COMPARE) {
        int y, m, d;
        if (sscanf(literal, "%d-%d-%d", &y, &m, &d) != 3) return false;
        
        // Convert current date and target date to a comparable integer YYYYMMDD
        int cur_date = (timeinfo.tm_year + 1900) * 10000 + (timeinfo.tm_mon + 1) * 100 + timeinfo.tm_mday;
        int tgt_date = y * 10000 + m * 100 + d;
        
        switch (op) {
            case OP_EQ: return cur_date == tgt_date;
            case OP_GT: return cur_date > tgt_date;
            case OP_LT: return cur_date < tgt_date;
            case OP_GTE: return cur_date >= tgt_date;
            case OP_LTE: return cur_date <= tgt_date;
            case OP_NEQ: return cur_date != tgt_date;
        }
    } else if (type == EXPR_DAY_COMPARE) {
        const char* days[] = {"SUNDAY", "MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY", "FRIDAY", "SATURDAY"};
        int tgt_day = -1;
        for (int i = 0; i < 7; i++) {
            if (strcmp(literal, days[i]) == 0) { tgt_day = i; break; }
        }
        if (tgt_day == -1) return false;
        
        int cur_day = timeinfo.tm_wday; // 0 is Sunday
        if (op == OP_EQ) return cur_day == tgt_day;
        if (op == OP_NEQ) return cur_day != tgt_day;
        // Comparisons for days (e.g. DAY > MONDAY) are usually not useful but supported
        if (op == OP_GT) return cur_day > tgt_day;
        if (op == OP_LT) return cur_day < tgt_day;
    } else if (type == EXPR_MONTH_COMPARE) {
        const char* months[] = {"JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE", 
                                "JULY", "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER"};
        int tgt_mon = -1;
        for (int i = 0; i < 12; i++) {
            if (strcmp(literal, months[i]) == 0) { tgt_mon = i; break; }
        }
        if (tgt_mon == -1) return false;

        int cur_mon = timeinfo.tm_mon; // 0 is January
        switch (op) {
            case OP_EQ: return cur_mon == tgt_mon;
            case OP_GT: return cur_mon > tgt_mon;
            case OP_LT: return cur_mon < tgt_mon;
            case OP_GTE: return cur_mon >= tgt_mon;
            case OP_LTE: return cur_mon <= tgt_mon;
            case OP_NEQ: return cur_mon != tgt_mon;
        }
    }
    return false;
}

static const RuleProvider _system_provider = {
    .get_value = sys_get_value,
    .check_event = sys_check_event,
    .perform_action = sys_perform_action,
    .check_time = sys_check_time
};

const RuleProvider* get_system_rule_provider(void) { return &_system_provider; }

void rule_provider_set_context_event(const Trigger *event) {
    if (event) _current_event_context = *event;
}
