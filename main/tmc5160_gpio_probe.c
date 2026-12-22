#include <inttypes.h>

#include "board_def.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "tmc5160.h"

static const char *const TAG = "spi_gpio_probe";

static uint64_t transfer_ioin_frame(void)
{
    const uint64_t request = (uint64_t)TMC5160_REG_IOIN << 32;
    uint64_t reply = 0;

    gpio_set_level(BOARD_TMC5160_CS_PIN, 0);
    esp_rom_delay_us(20);
    for (int bit = 39; bit >= 0; --bit) {
        // Mode 3: clock idles high, data is sampled on the rising edge.
        gpio_set_level(BOARD_TMC5160_SCK_PIN, 0);
        gpio_set_level(BOARD_TMC5160_MOSI_PIN, (request >> bit) & 1U);
        esp_rom_delay_us(10);
        gpio_set_level(BOARD_TMC5160_SCK_PIN, 1);
        reply = (reply << 1) | (unsigned)gpio_get_level(BOARD_TMC5160_MISO_PIN);
        esp_rom_delay_us(10);
    }
    gpio_set_level(BOARD_TMC5160_CS_PIN, 1);
    esp_rom_delay_us(20);
    return reply;
}

static esp_err_t probe_with_bias(gpio_pull_mode_t bias, const char *label)
{
    const esp_err_t result = gpio_set_pull_mode(BOARD_TMC5160_MISO_PIN, bias);
    if (result != ESP_OK) {
        return result;
    }
    esp_rom_delay_us(20);
    transfer_ioin_frame();
    const uint64_t reply = transfer_ioin_frame();
    const unsigned version = (reply >> 24) & 0xffU;
    ESP_LOGI(TAG, "GPIO SPI %s: RX=%010" PRIX64 " VERSION=0x%02X", label, reply, version);
    return ESP_OK;
}

esp_err_t tmc5160_gpio_probe(void)
{
    gpio_set_level(BOARD_TMC5160_CS_PIN, 1);
    gpio_set_level(BOARD_TMC5160_SCK_PIN, 1);
    gpio_set_level(BOARD_TMC5160_MOSI_PIN, 0);

    const gpio_config_t outputs = {
        .pin_bit_mask = (1ULL << BOARD_TMC5160_CS_PIN) | (1ULL << BOARD_TMC5160_SCK_PIN) |
                        (1ULL << BOARD_TMC5160_MOSI_PIN),
        .mode = GPIO_MODE_OUTPUT,
    };
    esp_err_t result = gpio_config(&outputs);
    if (result != ESP_OK) {
        return result;
    }

    const gpio_config_t input = {
        .pin_bit_mask = 1ULL << BOARD_TMC5160_MISO_PIN,
        .mode = GPIO_MODE_INPUT,
    };
    result = gpio_config(&input);
    if (result != ESP_OK) {
        return result;
    }

    result = probe_with_bias(GPIO_PULLUP_ONLY, "pull-up");
    if (result == ESP_OK) {
        result = probe_with_bias(GPIO_PULLDOWN_ONLY, "pull-down");
    }

    const esp_err_t restore_result = gpio_set_pull_mode(BOARD_TMC5160_MISO_PIN, GPIO_FLOATING);
    return result != ESP_OK ? result : restore_result;
}
