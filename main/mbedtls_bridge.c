#include <stddef.h>
#include <string.h>
#include "esp_random.h"
#include "esp_idf_version.h"

/**
 * @brief Legacy mbedTLS entropy bridge for ESP-IDF 6.x (mbedTLS 4.0+)
 * 
 * This file provides stubs and implementations for the legacy mbedtls_entropy_* API 
 * which was removed in mbedTLS 4.0 but is still required by some precompiled libraries 
 * like esp-zigbee-lib v2.0.0.
 */

// Only compile this bridge if we are on ESP-IDF v5.0 or higher, 
// where mbedTLS 3.x/4.x transitions began.
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)

// Basic structure to satisfy the linker. 
// The actual size of mbedtls_entropy_context in older mbedTLS versions was larger,
// but since we are stubbing out the functionality, we just need enough space 
// to avoid memory corruption if the library expects to write into it.
typedef struct {
    unsigned char opaque[512]; 
} mbedtls_entropy_context;

typedef int (*mbedtls_entropy_f_source_ptr)(void *data, unsigned char *output, size_t len,
                                            size_t *olen);

void mbedtls_entropy_init(mbedtls_entropy_context *ctx) {
    if (ctx) {
        memset(ctx, 0, sizeof(mbedtls_entropy_context));
    }
}

void mbedtls_entropy_free(mbedtls_entropy_context *ctx) {
    // No-op
}

int mbedtls_entropy_add_source(mbedtls_entropy_context *ctx,
                               mbedtls_entropy_f_source_ptr f_source, void *p_source,
                               size_t threshold, int strong) {
    return 0; // Success
}

int mbedtls_entropy_func(void *data, unsigned char *output, size_t len) {
    // Redirect to ESP-IDF's hardware RNG
    esp_fill_random(output, len);
    return 0; // Success
}

#endif // ESP_IDF_VERSION check
