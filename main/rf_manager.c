#include "rf_manager.h"
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "cc1120_driver.h"
#include "gateway_types.h"

static const char *TAG = "RF_MANAGER";

// SPI Pins
// Shared with LCD Init SPI: CLK (39) and MOSI (40)
// Unique: MISO (42)
#define SPI_HOST    SPI2_HOST
#define PIN_MISO    42
#define PIN_MOSI    40
#define PIN_CLK     39
#define CS_433      38
#define CS_868      2

// Interrupt Pins (Freed by moving console to USB)
#define INT_433     43
#define INT_868     44

static QueueHandle_t gateway_queue = NULL;
static TaskHandle_t rf_433_task_handle = NULL;
static TaskHandle_t rf_868_task_handle = NULL;

typedef struct {
    input_source_t source;
    spi_device_handle_t spi_handle;
} rf_task_config_t;

static rf_task_config_t rf433_cfg;
static rf_task_config_t rf868_cfg;

static void IRAM_ATTR cc1120_isr_handler(void* arg) {
    TaskHandle_t task_to_notify = (TaskHandle_t)arg;
    vTaskNotifyGiveFromISR(task_to_notify, NULL);
}

static void rf_task(void *pvParameters) {
    rf_task_config_t *config = (rf_task_config_t*)pvParameters;
    const char* task_name = (config->source == INPUT_SOURCE_RF_433) ? "RF_433" : "RF_868";
    
    ESP_LOGI(TAG, "Starting %s task", task_name);

    while (1) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        uint8_t pkt_len = 0;
        if (cc1120_read_fifo(config->spi_handle, &pkt_len, 1) == ESP_OK && pkt_len > 0) {
            gateway_msg_t msg = { .source = config->source, .timestamp = esp_timer_get_time() };
            if (cc1120_read_fifo(config->spi_handle, msg.data, pkt_len) == ESP_OK) {
                msg.data_len = pkt_len;
                xQueueSend(gateway_queue, &msg, 0);
            }
        }
        cc1120_strobe(config->spi_handle, 0x34); // SRX strobe
    }
}

const rf_protocol_t* rf_manager_identify_protocol(const uint8_t *data, size_t len) {
    if (len < 1) return NULL;

    for (int i = 0; i < RF_PROTOCOL_DB_SIZE; i++) {
        if (len >= 2) {
            uint16_t received_sync = (data[0] << 8) | data[1];
            if (received_sync == rf_protocol_db[i].sync_word && rf_protocol_db[i].sync_len_bits >= 16) {
                return &rf_protocol_db[i];
            }
        }
        if (rf_protocol_db[i].sync_len_bits <= 8 && data[0] == (uint8_t)rf_protocol_db[i].sync_word) {
            return &rf_protocol_db[i];
        }
    }
    return NULL;
}

static void init_radio_instance(spi_device_handle_t handle) {
    cc1120_set_gpio_config(handle, 0, 0x0E); // Carrier Sense threshold reached
    cc1120_disable_sync_word(handle);
    cc1120_set_ook_mode(handle);
    cc1120_set_rssi_threshold(handle, -90);
    cc1120_set_pqt_threshold(handle, 16);
    cc1120_strobe(handle, 0x34); // Enter RX
}

esp_err_t rf_manager_init(QueueHandle_t input_queue) {
    gateway_queue = input_queue;

    spi_device_handle_t cc433_handle;
    spi_device_handle_t cc868_handle;

    cc1120_config_t config_433 = { 
        .host = SPI_HOST, .miso_pin = PIN_MISO, .mosi_pin = PIN_MOSI, 
        .sclk_pin = PIN_CLK, .cs_pin = CS_433, .freq_hz = 10 * 1000 * 1000 
    };
    cc1120_config_t config_868 = { 
        .host = SPI_HOST, .miso_pin = PIN_MISO, .mosi_pin = PIN_MOSI, 
        .sclk_pin = PIN_CLK, .cs_pin = CS_868, .freq_hz = 10 * 1000 * 1000 
    };

    // Initialize hardware modules
    if (cc1120_init(&config_433, &cc433_handle) != ESP_OK ||
        cc1120_init(&config_868, &cc868_handle) != ESP_OK) {
        return ESP_FAIL;
    }

    init_radio_instance(cc433_handle);
    init_radio_instance(cc868_handle);

    // Setup GPIO Interrupts
    gpio_config_t io_conf = { 
        .intr_type = GPIO_INTR_POSEDGE, 
        .mode = GPIO_MODE_INPUT, 
        .pull_down_en = 1, 
        .pin_bit_mask = (1ULL << INT_433) | (1ULL << INT_868) 
    };
    gpio_config(&io_conf);
    gpio_install_isr_service(0);

    // Create Tasks
    rf433_cfg.source = INPUT_SOURCE_RF_433;
    rf433_cfg.spi_handle = cc433_handle;
    xTaskCreate(rf_task, "rf_433_task", 4096, &rf433_cfg, 4, &rf_433_task_handle);
    gpio_isr_handler_add(INT_433, cc1120_isr_handler, (void*)rf_433_task_handle);

    rf868_cfg.source = INPUT_SOURCE_RF_868;
    rf868_cfg.spi_handle = cc868_handle;
    xTaskCreate(rf_task, "rf_868_task", 4096, &rf868_cfg, 4, &rf_868_task_handle);
    gpio_isr_handler_add(INT_868, cc1120_isr_handler, (void*)rf_868_task_handle);

    ESP_LOGI(TAG, "RF Manager initialized (433MHz & 868MHz)");
    return ESP_OK;
}