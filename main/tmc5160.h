#ifndef TMC5160_H
#define TMC5160_H

#include <stdbool.h>
#include <stdint.h>

#include "driver/spi_master.h"
#include "esp_err.h"
#include "tmc5160_regs.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TMC5160_RAMP_POSITIONING = 0,
    TMC5160_RAMP_VELOCITY_POS = 1,
    TMC5160_RAMP_VELOCITY_NEG = 2,
    TMC5160_RAMP_HOLD = 3,
} tmc5160_ramp_mode_t;

typedef enum {
    TMC5160_FREEWHEEL_NORMAL = 0,     // Normal standstill current holding
    TMC5160_FREEWHEEL_FREE = 1,       // Freewheeling (coils open when IHOLD=0)
    TMC5160_FREEWHEEL_BRAKE_LS = 2,   // Passive braking via low-side MOSFETs
    TMC5160_FREEWHEEL_BRAKE_HS = 3,   // Passive braking via high-side MOSFETs
} tmc5160_freewheel_t;

typedef enum {
    TMC5160_PRESET_SMOOTH = 0,   // SixPoint S-curve style + StealthChop2 + TPFD anti-resonance
    TMC5160_PRESET_SILENT = 1,   // Ultra-quiet StealthChop2 across speed range + soft ramp
    TMC5160_PRESET_DYNAMIC = 2,  // High-torque SpreadCycle + fast SixPoint ramp
} tmc5160_preset_t;

typedef struct {
    int cs_pin;                  // SPI CS GPIO
    int en_pin;                  // Optional DRV_ENN GPIO (active low), -1 if unused
    int diag1_pin;               // Optional DIAG1 GPIO, -1 if unused
    uint32_t spi_clock_hz;       // SPI SCK frequency (default 500000 Hz)
    float rsense_ohm;            // Sense resistor in Ohms (0.022 for TMC5160T Plus)
    uint32_t fclk_hz;            // TMC5160 clock in Hz (12000000 internal osc)
    uint16_t fullsteps_per_rev;  // Typically 200 (1.8 deg) or 400 (0.9 deg)
} tmc5160_config_t;

typedef struct {
    uint32_t vstart;     // 0 .. 262143 [usteps/t]
    uint16_t a1;         // 0 .. 65535  [usteps/ta^2]
    uint32_t v1;         // 0 .. 1048575 (0 disables A1/D1)
    uint16_t amax;       // 0 .. 65535
    uint32_t vmax;       // 0 .. 8388096
    uint16_t dmax;       // 0 .. 65535
    uint16_t d1;         // 1 .. 65535 (must be >= 1 in positioning mode)
    uint32_t vstop;      // 1 .. 262143 (recommend >= 10 and >= vstart)
    uint16_t tzerowait;  // 0 .. 65535 (* 512 / fCLK)
} tmc5160_ramp_t;

// Physical-unit ramp settings (preserved across MRES microstep changes!)
typedef struct {
    float vmax_rpm;
    float v1_rpm;
    float a1_rps2;
    float amax_rps2;
    float dmax_rps2;
    float d1_rps2;
    uint32_t vstart;
    uint32_t vstop;
    uint16_t tzerowait;
} tmc5160_ramp_phys_t;

typedef struct {
    bool enabled;                    // GCONF.en_pwm_mode
    float switch_rpm;                // Upper RPM for StealthChop (0 = always StealthChop)
    bool autoscale;                  // PWMCONF.pwm_autoscale
    bool autograd;                   // PWMCONF.pwm_autograd
    uint8_t pwm_freq;                // 0..3 (0=2/1024, 1=2/683, 2=2/512, 3=2/410 fCLK)
    uint8_t pwm_reg;                 // 1..15 regulation gradient (default 4)
    uint8_t pwm_lim;                 // 0..15 switch-back amplitude limit (default 8)
    tmc5160_freewheel_t freewheel;   // Standstill option when IHOLD=0
    uint8_t pwm_ofs;                 // 0..255 initial offset (default 30)
    uint8_t pwm_grad;                // 0..255 initial gradient (default 0)
    bool reseed_auto;                // Force hardware re-seed of PWM_OFS_AUTO & PWM_GRAD_AUTO
} tmc5160_stealth_cfg_t;

typedef struct {
    uint8_t toff;          // 2..15 (0 disables driver)
    uint8_t tbl;           // 0..3 (0=16, 1=24, 2=36, 3=54 clocks; default 2)
    uint8_t hstrt;         // 0..7 (effective HEND + HSTRT <= 16)
    uint8_t hend;          // 0..15 (effective -3..+12)
    uint8_t tpfd;          // 0..15 Passive Fast Decay for mid-range resonance dampening
    uint8_t mres;          // 0=256 ustep .. 8=fullstep (0 recommended for internal ramp)
    bool intpol;           // Microstep interpolation to 256
    bool vhighfs;          // Switch to fullstep above THIGH
    bool vhighchm;         // Switch to constant off-time chopper above THIGH
    float thigh_rpm;       // High-velocity switch threshold RPM (0 = disabled)
    uint8_t filt_isense;   // 0..3 (100..400ns sense filter against coil cross-coupling)
    uint8_t drvstrength;   // 0..3 gate driver current (0=weak, 2=medium, 3=strong)
    uint8_t bbmclks;       // 0..15 digital break-before-make clocks (default 4)
    uint8_t otselect;      // 0=150C, 1=143C, 2=136C, 3=120C
} tmc5160_chopper_cfg_t;

typedef struct {
    bool stop_on_stall;    // SW_MODE.sg_stop
    int8_t sgt;            // -64 .. +63 (lower = more sensitive)
    bool filter;           // COOLCONF.sfilt (filtered over 4 fullsteps)
    float min_rpm;         // TCOOLTHRS lower velocity threshold RPM
} tmc5160_stallguard_cfg_t;

typedef struct {
    uint8_t semin;         // 0=off, 1..15 lower SG threshold (semin * 32)
    uint8_t semax;         // 0..15 upper hysteresis ((semin+semax+1) * 32)
    uint8_t seup;          // 0..3 current increment step (1, 2, 4, 8)
    uint8_t sedn;          // 0..3 current decrement speed
    bool seimin_quarter;   // false=1/2 IRUN min, true=1/4 IRUN min
    float min_rpm;         // TCOOLTHRS lower velocity threshold RPM
    float max_rpm;         // THIGH upper velocity threshold RPM (0=no upper cutoff)
} tmc5160_coolstep_cfg_t;

typedef struct {
    // Raw registers & SPI status
    uint8_t spi_status;
    uint32_t ioin;
    uint32_t gstat;
    uint32_t drv_status;
    uint32_t ramp_stat;
    uint32_t enc_status;
    uint32_t pwm_scale;
    uint32_t pwm_auto;
    uint32_t offset_read;

    // Decoded identity & input pins
    uint8_t version;
    bool spi_ok;
    bool drv_enn_high;     // true = hardware EN pin is HIGH (power stage disabled!)
    bool sd_mode_pin;      // false = internal ramp mode, true = external STEP/DIR
    bool refl_pin;
    bool refr_pin;

    // Motion state
    tmc5160_ramp_mode_t ramp_mode;
    int32_t xactual;       // Actual position [usteps]
    int32_t xtarget;       // Target position [usteps]
    int32_t vactual;       // Actual velocity [TMC5160 units]
    float pos_deg;         // Actual position [degrees]
    float target_deg;      // Target position [degrees]
    float vel_rpm;         // Actual velocity [RPM]
    uint32_t tstep;        // Measured time between 1/256 microsteps
    int32_t x_enc;         // Encoder position
    uint16_t mscnt;        // Microstep table counter (0..1023)
    int16_t cur_a;         // Raw sine table current phase A (-255..+255)
    int16_t cur_b;         // Raw sine table current phase B (-255..+255)

    // Motion flags
    bool standstill;
    bool vzero;
    bool velocity_reached;
    bool position_reached;
    bool tzerowait_active;
    bool second_move;
    bool stealth_active;
    bool fullstep_active;

    // Current & StealthChop auto-tuning readbacks
    uint8_t cs_actual;         // Actual CS (0..31)
    uint32_t actual_rms_ma;    // Estimated actual RMS current [mA]
    uint8_t pwm_scale_sum;     // 0..255
    int16_t pwm_scale_auto;    // -255..+255
    uint8_t pwm_ofs_auto;      // 0..255
    uint8_t pwm_grad_auto;     // 0..255

    // Load & Fault diagnostics
    uint16_t sg_result;        // StallGuard2 load value (0..1023, lower = higher load)
    bool stall_detected;       // DRV_STATUS.stallguard or RAMP_STAT.event_stop_sg
    bool reset_occurred;       // GSTAT.reset
    bool drv_err;              // GSTAT.drv_err
    bool uv_cp;                // GSTAT.uv_cp (charge pump undervoltage)
    bool overtemp_shutdown;    // DRV_STATUS.ot
    bool overtemp_prewarn;     // DRV_STATUS.otpw
    bool short_gnd_a;          // DRV_STATUS.s2ga
    bool short_gnd_b;          // DRV_STATUS.s2gb
    bool short_vs_a;           // DRV_STATUS.s2vsa
    bool short_vs_b;           // DRV_STATUS.s2vsb
    bool open_load_a;          // DRV_STATUS.ola
    bool open_load_b;          // DRV_STATUS.olb
    bool enc_deviation_warn;   // ENC_STATUS.deviation_warn
    bool any_fault;            // True if any critical fault (drv_err/uv_cp/ot/short/stall)

    // Link health
    uint32_t spi_err_count;
    uint32_t chip_reset_count;
} tmc5160_telemetry_t;

typedef struct {
    tmc5160_config_t cfg;
    spi_device_handle_t spi;
    bool initialized;
    bool enabled;              // Software power stage enable (CHOPCONF.TOFF != 0)
    bool hw_enabled;           // Hardware EN pin state (true = DRV_ENN LOW = enabled)

    // Shadow registers (TMCStepper-style complete shadow state for atomic push/recovery)
    uint32_t gconf;
    uint32_t chopconf;
    uint32_t pwmconf;
    uint32_t coolconf;
    uint32_t drv_conf;
    uint32_t short_conf;
    uint32_t sw_mode;
    uint32_t ihold_irun;
    uint8_t global_scaler;     // 0=256, 32..255
    uint8_t saved_toff;        // TOFF restored when enabled
    uint8_t tpowerdown;
    uint32_t tpwmthrs;
    uint32_t tcoolthrs;
    uint32_t thigh;

    // Structured high-level configs (source of truth for UI sync & MRES rescaling)
    tmc5160_ramp_t ramp;
    tmc5160_ramp_phys_t ramp_phys;
    tmc5160_stealth_cfg_t stealth_cfg;
    tmc5160_chopper_cfg_t chopper_cfg;
    tmc5160_stallguard_cfg_t sg_cfg;
    tmc5160_coolstep_cfg_t cool_cfg;

    tmc5160_ramp_mode_t ramp_mode;
    uint8_t motor_size_mm;     // Selected motor frame size in mm (28 / 35 / 42 / 57 / 86)
    char motor_preset_id[16];  // Selected motor preset ID (e.g. "28x45", "57x76", "custom")
    float vel_target_rpm;      // Current commanded velocity in vel mode (0 when stopped)
    uint32_t run_current_ma;
    uint32_t hold_current_ma;
    uint32_t target_run_ma;
    uint32_t target_hold_ma;

    // Diagnostics counters
    uint32_t spi_err_count;
    uint32_t chip_reset_count;
} tmc5160_t;

// Boot-time GPIO bit-banged MISO weak-pull diagnostic (run before tmc5160_bus_init)
esp_err_t tmc5160_gpio_probe(void);

// Shared SPI2 bus initialization (call once before adding devices)
esp_err_t tmc5160_bus_init(void);

// Per-channel device initialization & default safe configuration
esp_err_t tmc5160_device_init(tmc5160_t *dev, const tmc5160_config_t *cfg);

// Atomic TMCStepper-style push of all shadow registers to chip (used on init & reset recovery)
esp_err_t tmc5160_push_all_config(tmc5160_t *dev);

// Check whether motor is currently at standstill (RAMP_STAT.vzero)
esp_err_t tmc5160_is_standstill(tmc5160_t *dev, bool *standstill_out);

// Thread-safe raw 40-bit SPI register access (with bus lock & verification)
esp_err_t tmc5160_read_reg(tmc5160_t *dev, uint8_t addr, uint32_t *value, uint8_t *spi_status);
esp_err_t tmc5160_write_reg(tmc5160_t *dev, uint8_t addr, uint32_t value, uint8_t *spi_status);
esp_err_t tmc5160_write_reg_verified(tmc5160_t *dev, uint8_t addr, uint32_t value, uint32_t read_mask);

// Unit conversion helpers (MRES-aware for ramp/pos, 1/256 fixed for TSTEP)
uint16_t tmc5160_get_microsteps(const tmc5160_t *dev);
uint32_t tmc5160_rpm_to_vreg(const tmc5160_t *dev, float rpm);
float tmc5160_vreg_to_rpm(const tmc5160_t *dev, int32_t vreg);
uint16_t tmc5160_rps2_to_areg(const tmc5160_t *dev, float rps2);
uint32_t tmc5160_rpm_to_tstep(const tmc5160_t *dev, float rpm);
int32_t tmc5160_deg_to_usteps(const tmc5160_t *dev, float deg);
float tmc5160_usteps_to_deg(const tmc5160_t *dev, int32_t usteps);

// Current, power stage & direction control
esp_err_t tmc5160_set_current_ma(tmc5160_t *dev, uint32_t run_ma, uint32_t hold_ma,
                                 uint8_t iholddelay, uint8_t tpowerdown);
esp_err_t tmc5160_set_hw_enable(tmc5160_t *dev, bool enable);
esp_err_t tmc5160_set_enable(tmc5160_t *dev, bool enable);
esp_err_t tmc5160_set_direction_invert(tmc5160_t *dev, bool invert);

// Signature TMC5160 features (with conflict guards & standstill safety)
esp_err_t tmc5160_set_ramp_phys(tmc5160_t *dev, const tmc5160_ramp_phys_t *phys);
esp_err_t tmc5160_set_ramp_profile(tmc5160_t *dev, const tmc5160_ramp_t *ramp);
esp_err_t tmc5160_apply_motion_preset(tmc5160_t *dev, tmc5160_preset_t preset);
esp_err_t tmc5160_set_stealthchop(tmc5160_t *dev, const tmc5160_stealth_cfg_t *cfg);
esp_err_t tmc5160_run_stealthchop_at1(tmc5160_t *dev, uint8_t *pwm_ofs_auto_out);
esp_err_t tmc5160_run_stealthchop_at_full(tmc5160_t *dev, uint8_t *pwm_ofs_auto_out, uint8_t *pwm_grad_auto_out);
esp_err_t tmc5160_set_chopper(tmc5160_t *dev, const tmc5160_chopper_cfg_t *cfg);
esp_err_t tmc5160_set_microsteps(tmc5160_t *dev, uint16_t microsteps, bool intpol);
esp_err_t tmc5160_set_tpfd(tmc5160_t *dev, uint8_t tpfd);
esp_err_t tmc5160_set_short_conf(tmc5160_t *dev, uint8_t s2vs_level, uint8_t s2g_level,
                                 uint8_t shortfilter, bool high_delay);
esp_err_t tmc5160_set_stallguard(tmc5160_t *dev, const tmc5160_stallguard_cfg_t *cfg);
esp_err_t tmc5160_set_coolstep(tmc5160_t *dev, const tmc5160_coolstep_cfg_t *cfg);
esp_err_t tmc5160_set_dcstep(tmc5160_t *dev, float min_rpm, uint16_t dc_time, uint8_t dc_sg);

// Motion commands
esp_err_t tmc5160_move_to(tmc5160_t *dev, int32_t target_usteps);
esp_err_t tmc5160_move_rel(tmc5160_t *dev, int32_t delta_usteps);
esp_err_t tmc5160_move_deg(tmc5160_t *dev, float deg, bool relative);
esp_err_t tmc5160_set_velocity_rpm(tmc5160_t *dev, float rpm);
esp_err_t tmc5160_soft_stop(tmc5160_t *dev);
esp_err_t tmc5160_emergency_stop(tmc5160_t *dev);
esp_err_t tmc5160_set_zero_position(tmc5160_t *dev);

// Switches, encoder & position compare
esp_err_t tmc5160_set_switches(tmc5160_t *dev, uint32_t sw_mode);
esp_err_t tmc5160_set_encoder(tmc5160_t *dev, uint32_t encmode, int32_t enc_const, uint32_t enc_deviation);
esp_err_t tmc5160_set_x_compare(tmc5160_t *dev, int32_t x_compare);

// Telemetry & Fault handling (includes auto chip-reset detection & recovery)
esp_err_t tmc5160_read_telemetry(tmc5160_t *dev, tmc5160_telemetry_t *out);
esp_err_t tmc5160_clear_faults(tmc5160_t *dev);

#ifdef __cplusplus
}
#endif

#endif // TMC5160_H
