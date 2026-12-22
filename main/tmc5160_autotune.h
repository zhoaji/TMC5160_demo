#ifndef TMC5160_AUTOTUNE_H
#define TMC5160_AUTOTUNE_H

/**
 * @file tmc5160_autotune.h
 * @brief Multi-size stepper motor (28 / 35 / 42 / 57 / 86 mm) physics-based
 *        TMC5160 auto-tuner + closed-loop hardware AT#1/AT#2 calibration.
 *
 * Inspired by andrewmcgr/klipper_tmc_autotune, enhanced for TMC5160T Plus
 * 22 mOhm high-power sense stages (including low-current <1.3A CS scaling
 * compensation for small NEMA 11 / 28mm and NEMA 14 / 35mm motors).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "tmc5160.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TMC5160_TUNE_SILENT = 0,       // Keep StealthChop2 active across full range
    TMC5160_TUNE_AUTOSWITCH = 1,   // StealthChop2 low-speed + auto SpreadCycle before saturation
    TMC5160_TUNE_PERFORMANCE = 2,  // Pure SpreadCycle (zero mode-switch jolt, max torque)
} tmc5160_tune_goal_t;

typedef struct {
    uint8_t size_mm;           // Motor flange size: 28, 35, 42, 57, 86 (0 = keep current)
    uint16_t fullsteps;        // Fullsteps per rev: 200 (1.8 deg) or 400 (0.9 deg), 0 = keep current
    float resistance_ohm;      // Phase resistance R [Ohm]
    float inductance_mh;       // Phase inductance L [mH]
    float holding_torque_nm;   // Holding torque [N*m]
    float rated_current_a;     // Motor rated RMS current [A]
    float run_current_a;       // Desired run RMS current [A] (auto-clamped to safe limit)
    float hold_current_a;      // Desired hold RMS current [A]
    float supply_voltage_v;    // HVIN supply voltage [V]
    int8_t extra_hysteresis;   // Optional extra hysteresis margin (-2..+8, default 0)
    tmc5160_tune_goal_t goal;  // Acoustic vs torque optimization goal
    bool apply_size_ramp;      // Also update SixPoint ramp defaults matched to motor inertia
} tmc5160_motor_spec_t;

typedef struct {
    const char *id;            // Short preset key, e.g. "28x32", "28x45", "42x48", "57x76"
    const char *label;         // Human-readable model description
    uint8_t size_mm;           // 28 / 35 / 42 / 57 / 86
    uint16_t fullsteps;        // 200 or 400
    float resistance_ohm;
    float inductance_mh;
    float holding_torque_nm;
    float rated_current_a;
    float default_run_a;
    float default_hold_a;
} tmc5160_motor_preset_t;

typedef struct {
    uint8_t size_mm;
    float applied_run_a;       // Actual safe run current applied [A]
    float applied_hold_a;      // Actual safe hold current applied [A]
    bool current_clamped;      // True if requested current exceeded motor rated limit

    // Computed physical intermediates
    float cbemf;               // Back-EMF constant [V*s/rad]
    float max_pwm_rpm;         // Max StealthChop RPM before 100% duty saturation

    // Computed TMC5160 register values
    uint8_t tbl;
    uint8_t toff;
    uint8_t hstrt;
    uint8_t hend;
    uint8_t tpfd;
    uint8_t filt_isense;
    uint8_t pwm_freq;
    uint8_t pwm_ofs;           // Seeded PWM_OFS (compensated for CS_ACTUAL=31 scale)
    uint8_t pwm_grad;          // Seeded PWM_GRAD
    uint8_t pwm_ofs_auto;      // Live chip PWM_OFS_AUTO after reseed / AT#1
    uint8_t pwm_grad_auto;     // Live chip PWM_GRAD_AUTO after reseed
    bool at1_executed;         // True if hardware AT#1 standstill calibration ran
    uint8_t pwm_reg;
    uint8_t pwm_lim;
    bool stealth_en;
    float switch_rpm;
    float thigh_rpm;
} tmc5160_autotune_result_t;

// Lookup built-in motor preset catalog (28 / 35 / 42 / 57 / 86 mm).
const tmc5160_motor_preset_t *tmc5160_autotune_get_presets(size_t *count_out);
const tmc5160_motor_preset_t *tmc5160_autotune_find_preset(const char *id);

// Compute optimal TMC5160 parameters without modifying hardware.
esp_err_t tmc5160_autotune_compute(const tmc5160_t *dev,
                                   const tmc5160_motor_spec_t *spec,
                                   tmc5160_autotune_result_t *out);

// Compute AND atomically apply optimal parameters to TMC5160 (requires standstill).
esp_err_t tmc5160_autotune_apply(tmc5160_t *dev,
                                 const tmc5160_motor_spec_t *spec,
                                 const char *preset_id,
                                 tmc5160_autotune_result_t *out);

// Apply AutoTune directly from a built-in motor preset ID (e.g. "28x45", "57x82").
esp_err_t tmc5160_autotune_apply_preset(tmc5160_t *dev,
                                        const char *preset_id,
                                        float supply_voltage_v,
                                        tmc5160_tune_goal_t goal,
                                        tmc5160_autotune_result_t *out);

#ifdef __cplusplus
}
#endif

#endif // TMC5160_AUTOTUNE_H
