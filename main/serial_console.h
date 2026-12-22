#ifndef SERIAL_CONSOLE_H
#define SERIAL_CONSOLE_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Start the UART0 interactive command console and optional JSON telemetry streamer.
 */
esp_err_t serial_console_start(void);

#ifdef __cplusplus
}
#endif

#endif // SERIAL_CONSOLE_H
