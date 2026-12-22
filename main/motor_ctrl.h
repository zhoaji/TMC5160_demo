#ifndef MOTOR_CTRL_H
#define MOTOR_CTRL_H

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "tmc5160.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Transport-agnostic motor control & telemetry dispatcher.
 *        Can be called identically from UART serial CLI, USB-CDC, or future
 *        Wi-Fi TCP / WebSocket / HTTP handlers.
 */
esp_err_t motor_ctrl_init(void);
esp_err_t motor_ctrl_register(int ch, tmc5160_t *dev);
tmc5160_t *motor_ctrl_get_device(int ch);
int motor_ctrl_get_active_channel(void);

// Execute a single text command line and write a JSON response into `resp`.
esp_err_t motor_ctrl_execute_command(const char *line, char *resp, size_t resp_len);

// Format complete telemetry & fault state of channel `ch` as a single-line JSON string.
esp_err_t motor_ctrl_format_telemetry_json(int ch, char *buf, size_t buf_len);

// Format complete active configuration snapshot of channel `ch` for UI sync.
esp_err_t motor_ctrl_format_config_json(int ch, char *buf, size_t buf_len);

// Configure/query periodic telemetry stream period in ms (0 = disabled).
void motor_ctrl_set_stream_period_ms(uint32_t period_ms);
uint32_t motor_ctrl_get_stream_period_ms(void);

#ifdef __cplusplus
}
#endif

#endif // MOTOR_CTRL_H
