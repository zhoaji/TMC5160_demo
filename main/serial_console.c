#include "serial_console.h"

#include <stdio.h>
#include <string.h>

#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "motor_ctrl.h"

static const char *const TAG = "console";

static void console_task(void *arg)
{
    (void)arg;
    static char line[256];
    static char resp[1536];
    size_t pos = 0;
    TickType_t last_stream = xTaskGetTickCount();

    printf("\n=== Motodrive TMC5160 Console Ready (type 'help') ===\n> ");
    fflush(stdout);

    for (;;) {
        uint8_t ch = 0;
        const int n = uart_read_bytes(UART_NUM_0, &ch, 1, pdMS_TO_TICKS(50));
        if (n > 0) {
            if (ch == '\r' || ch == '\n') {
                if (pos > 0) {
                    line[pos] = '\0';
                    printf("\n");
                    resp[0] = '\0';
                    (void)motor_ctrl_execute_command(line, resp, sizeof(resp));
                    if (resp[0] != '\0') {
                        printf("%s\n", resp);
                    }
                    pos = 0;
                    printf("> ");
                    fflush(stdout);
                }
            } else if (ch == '\b' || ch == 0x7FU) {
                if (pos > 0) {
                    --pos;
                    printf("\b \b");
                    fflush(stdout);
                }
            } else if (ch >= 0x20U && ch < 0x7FU && pos + 1U < sizeof(line)) {
                line[pos++] = (char)ch;
                putchar((int)ch);
                fflush(stdout);
            }
        }

        // Periodic JSON telemetry stream (for WebSerial / plotting / live monitoring)
        const uint32_t stream_ms = motor_ctrl_get_stream_period_ms();
        if (stream_ms > 0U) {
            const TickType_t now = xTaskGetTickCount();
            if ((now - last_stream) >= pdMS_TO_TICKS(stream_ms)) {
                last_stream = now;
                if (motor_ctrl_format_telemetry_json(motor_ctrl_get_active_channel(),
                                                     resp, sizeof(resp)) == ESP_OK) {
                    printf("%s\n", resp);
                    fflush(stdout);
                }
            }
        }
    }
}

esp_err_t serial_console_start(void)
{
    if (!uart_is_driver_installed(UART_NUM_0)) {
        esp_err_t err = uart_driver_install(UART_NUM_0, 512, 0, 0, NULL, 0);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "uart_driver_install failed: %s", esp_err_to_name(err));
            return err;
        }
    }

    const BaseType_t ok = xTaskCreate(console_task, "serial_cli", 6144, NULL, 5, NULL);
    return (ok == pdPASS) ? ESP_OK : ESP_ERR_NO_MEM;
}
