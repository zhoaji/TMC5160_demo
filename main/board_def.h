#ifndef BOARD_DEF_H
#define BOARD_DEF_H

/**
 * @file board_def.h
 * @brief ESP32-S3 Core Board & TMC5160T Plus V1.0 Hardware Definitions
 */

// Native USB OTG Pins (Fixed on ESP32-S3 hardware)
#define BOARD_USB_DMINUS_PIN        19  // USB_D-
#define BOARD_USB_DPLUS_PIN         20  // USB_D+

// On-board WS2812B RGB LED Pin
#define BOARD_RGB_LED_PIN           48  // RGB_CTRL

// On-board Buttons
#define BOARD_BOOT_KEY_PIN          0   // BOOT Button / GPIO0

// On-board UART0 Debugging / Control Pins (CH343 USB-UART)
#define BOARD_UART_TXD_PIN          43  // U0TXD
#define BOARD_UART_RXD_PIN          44  // U0RXD

// Shared SPI2 bus for TMC5160 drivers on ESP32-S3-COREBOARD V1.4 header J1
#define BOARD_TMC5160_MOSI_PIN      11  // J1-17 -> P4-4 (MOSI)
#define BOARD_TMC5160_SCK_PIN       12  // J1-18 -> P4-3 (SCK)
#define BOARD_TMC5160_MISO_PIN      13  // J1-19 -> P4-5 (MISO)

// Channel 0 Chip Select
#define BOARD_TMC5160_CS_PIN        10  // J1-16 -> P4-2 (CS)

// Hardware EN (DRV_ENN, active low) on J1-20 -> P4-6 (EN).
// Boot default is HIGH (power stage safely disabled until enabled via command/UI).
#define BOARD_TMC5160_EN_PIN        14  // J1-20 -> P4-6 (EN / DRV_ENN)
#define BOARD_TMC5160_DIAG1_PIN     (-1)

// TMC5160T Plus V1.0 electrical constants (verified against schematic & datasheet)
#define BOARD_TMC5160_RSENSE_OHM    0.022f      // On-board 22 mOhm sense resistors
#define BOARD_TMC5160_FCLK_HZ       12000000UL  // Internal 12 MHz oscillator (CLK tied to GND)
#define BOARD_TMC5160_VFS_VOLT      0.325f      // TMC5160A full-scale sense voltage (VSRT)
#define BOARD_TMC5160_MAX_RMS_MA    10000U      // Safety software cap (hardware max ~10.6A RMS)

// Scalable channel count (currently 1 channel active, architecture supports up to 5)
#define BOARD_MAX_MOTORS            5
#define BOARD_ACTIVE_MOTORS         1

#endif // BOARD_DEF_H
