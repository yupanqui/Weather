#ifndef RF_PROTOCOLS_H
#define RF_PROTOCOLS_H

#include <stdint.h>

/**
 * @brief Structure to identify RF protocol based on sync word or header
 */
typedef struct {
    const char *vendor;
    const char *protocol;
    uint16_t sync_word;    // 16-bit sync word / header (if applicable)
    uint8_t sync_len_bits; // Length of sync word in bits
    const char *modulation;
} rf_protocol_t;

/**
 * @brief Common OOK RF sensor protocol database
 */
static const rf_protocol_t rf_protocol_db[] = {
    // OOK based protocols (Manchester / PWM / PPM)
    {"Oregon Scientific", "v2.1 / v3.0", 0x000A, 4, "OOK (Manchester)"},
    {"LaCrosse", "TX3 / TX4", 0x000A, 8, "OOK"},
    {"AcuRite", "Tower", 0x07FF, 11, "OOK (PWM)"},
    {"Honeywell", "5800 Series", 0x0000, 12, "OOK (PWM)"}, // 12 zeros
    {"Ambient Weather", "F007TH", 0x0045, 8, "OOK"},     // Starts with 0x45 nibble
    {"Fine Offset", "WH2 (OOK)", 0x00AA, 8, "OOK"},      // Simple preamble
};

#define RF_PROTOCOL_DB_SIZE (sizeof(rf_protocol_db) / sizeof(rf_protocol_db[0]))

#endif // RF_PROTOCOLS_H
