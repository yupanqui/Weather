#ifndef RULE_PROVIDER_H
#define RULE_PROVIDER_H

#include "rule_engine.h"

/* Returns the global provider instance for the ESP32 system */
const RuleProvider* get_system_rule_provider(void);

/* Sets the specific event that just occurred to trigger check logic */
void rule_provider_set_context_event(const Trigger *event);

#endif