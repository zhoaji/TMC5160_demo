#include <inttypes.h>

#include "board_def.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "motor_ctrl.h"
#include "sdkconfig.h"
#include "serial_console.h"
#include "tmc5160.h"

static const char *const TAG = "motodrive";

static tmc5160_t s_motor0;

static void fault_monitor_task(void *arg)
{
    (void)arg;
    bool prev_fault = false;
    bool prev_spi_ok = true;

    for (;;) {
        tmc5160_telemetry_t t;
        if (tmc5160_read_telemetry(&s_motor0, &t) == ESP_OK) {
            if (!t.spi_ok && prev_spi_ok) {
                ESP_LOGW(TAG, "CH0 SPI link lost (IOIN=0x%08" PRIX32 " VER=0x%02X)",
                         t.ioin, (unsigned)t.version);
            } else if (t.spi_ok && !prev_spi_ok) {
                ESP_LOGI(TAG, "CH0 SPI link restored (VER=0x%02X)", (unsigned)t.version);
            }
            prev_spi_ok = t.spi_ok;

            if (t.spi_ok && t.any_fault && !prev_fault) {
                ESP_LOGE(TAG,
                         "CH0 FAULT: gstat=0x%02" PRIX32 " drv=0x%08" PRIX32
                         " [drv_err=%d uv_cp=%d ot=%d otpw=%d s2ga=%d s2gb=%d s2vsa=%d s2vsb=%d stall=%d]",
                         t.gstat, t.drv_status,
                         t.drv_err, t.uv_cp, t.overtemp_shutdown, t.overtemp_prewarn,
                         t.short_gnd_a, t.short_gnd_b, t.short_vs_a, t.short_vs_b,
                         t.stall_detected);
            } else if (t.spi_ok && !t.any_fault && prev_fault) {
                ESP_LOGI(TAG, "CH0 faults cleared");
            }
            prev_fault = t.any_fault;
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

void app_main(void)
{
#ifdef CONFIG_MOTODRIVE_GPIO_BOOT_PROBE
    const esp_err_t probe_result = tmc5160_gpio_probe();
    if (probe_result != ESP_OK) {
        ESP_LOGW(TAG, "GPIO SPI probe failed: %s", esp_err_to_name(probe_result));
    }
#endif

    esp_err_t err = tmc5160_bus_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SPI bus init failed: %s", esp_err_to_name(err));
        return;
    }

    const tmc5160_config_t cfg0 = {
        .cs_pin = BOARD_TMC5160_CS_PIN,
        .en_pin = BOARD_TMC5160_EN_PIN,
        .diag1_pin = BOARD_TMC5160_DIAG1_PIN,
        .spi_clock_hz = 500000,
        .rsense_ohm = BOARD_TMC5160_RSENSE_OHM,
        .fclk_hz = BOARD_TMC5160_FCLK_HZ,
        .fullsteps_per_rev = 200,
    };

    err = tmc5160_device_init(&s_motor0, &cfg0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "CH0 TMC5160 init failed: %s", esp_err_to_name(err));
        return;
    }

    (void)motor_ctrl_init();
    (void)motor_ctrl_register(0, &s_motor0);

    tmc5160_telemetry_t t;
    if (tmc5160_read_telemetry(&s_motor0, &t) == ESP_OK) {
        ESP_LOGI(TAG, "CH0 Ready: SPI=%s VER=0x%02X DRV_ENN=%d(power %s) SD_MODE=%d run=%" PRIu32 "mA",
                 t.spi_ok ? "OK" : "ERR", (unsigned)t.version,
                 t.drv_enn_high ? 1 : 0, t.drv_enn_high ? "hw-disabled" : "hw-enabled",
                 t.sd_mode_pin ? 1 : 0, s_motor0.run_current_ma);
    }

    xTaskCreate(fault_monitor_task, "fault_mon", 4096, NULL, 4, NULL);
    (void)serial_console_start();
}
