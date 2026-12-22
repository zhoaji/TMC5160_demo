#include "tmc5160_autotune.h"

#include <math.h>
#include <string.h>

#include "board_def.h"
#include "esp_log.h"

static const char *const TAG = "tmc_autotune";

// Built-in multi-size stepper motor database (28 / 35 / 42 / 57 / 86 mm)
static const tmc5160_motor_preset_t k_motor_presets[] = {
    // 28 Stepper Motors (NEMA 11, 28x28mm)
    { "28x32",  "28×32mm 标准短机身 (0.67A / 5.6Ω / 3.4mH / 0.06N·m)", 28, 200, 5.60f, 3.40f, 0.060f, 0.67f, 0.48f, 0.18f },
    { "28x45",  "28×45mm 大转矩低阻款 (0.95A / 3.2Ω / 2.5mH / 0.10N·m)", 28, 200, 3.20f, 2.50f, 0.100f, 0.95f, 0.68f, 0.25f },
    { "28x45h", "28×45mm 标准高阻款 (0.67A / 6.8Ω / 4.9mH / 0.095N·m)", 28, 200, 6.80f, 4.90f, 0.095f, 0.67f, 0.50f, 0.20f },
    { "28x51",  "28×51mm 加长高转矩款 (1.0A / 3.8Ω / 3.2mH / 0.12N·m)",  28, 200, 3.80f, 3.20f, 0.120f, 1.00f, 0.72f, 0.25f },

    // 35 Stepper Motors (NEMA 14, 35x35mm)
    { "35x36",  "35×36mm 标准款 (1.0A / 2.7Ω / 4.3mH / 0.18N·m)",       35, 200, 2.70f, 4.30f, 0.180f, 1.00f, 0.72f, 0.28f },
    { "35x52",  "35×52mm 加长款 (1.5A / 2.0Ω / 3.2mH / 0.40N·m)",       35, 200, 2.00f, 3.20f, 0.400f, 1.50f, 1.10f, 0.40f },

    // 42 Stepper Motors (NEMA 17, 42x42mm)
    { "42x40",  "42×40mm 标准款 (1.5A / 2.1Ω / 4.0mH / 0.42N·m)",       42, 200, 2.10f, 4.00f, 0.420f, 1.50f, 1.05f, 0.40f },
    { "42x48",  "42×48mm 主流高扭款 (1.7A / 1.6Ω / 3.2mH / 0.55N·m)",   42, 200, 1.60f, 3.20f, 0.550f, 1.70f, 1.25f, 0.45f },
    { "42x60",  "42×60mm 加长高速款 (2.0A / 1.4Ω / 3.0mH / 0.75N·m)",   42, 200, 1.40f, 3.00f, 0.750f, 2.00f, 1.45f, 0.50f },

    // 57 Stepper Motors (NEMA 23, 57x57mm)
    { "57x56",  "57×56mm 短机身 (2.8A / 0.9Ω / 2.5mH / 1.2N·m)",        57, 200, 0.90f, 2.50f, 1.200f, 2.80f, 1.85f, 0.60f },
    { "57x76",  "57×76mm 标准款 (3.0A / 1.0Ω / 3.2mH / 1.8N·m)",        57, 200, 1.00f, 3.20f, 1.800f, 3.00f, 2.00f, 0.65f },
    { "57x82",  "57×82mm 大电流款 (4.0A / 0.7Ω / 2.2mH / 2.2N·m)",      57, 200, 0.70f, 2.20f, 2.200f, 4.00f, 2.40f, 0.75f },
    { "57x112", "57×112mm 重载加长款 (4.2A / 0.9Ω / 3.8mH / 3.0N·m)",   57, 200, 0.90f, 3.80f, 3.000f, 4.20f, 2.60f, 0.80f },

    // 86 Stepper Motors (NEMA 34, 86x86mm)
    { "86x80",  "86×80mm 标准工业款 (5.6A / 0.45Ω / 3.5mH / 4.5N·m)",   86, 200, 0.45f, 3.50f, 4.500f, 5.60f, 3.50f, 1.00f },
};

static inline int clamp_i(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static uint32_t tbl_to_clocks(uint8_t tbl)
{
    switch (tbl & 0x03U) {
        case 0: return 16U;
        case 1: return 24U;
        case 2: return 36U;
        default: return 54U;
    }
}

const tmc5160_motor_preset_t *tmc5160_autotune_get_presets(size_t *count_out)
{
    if (count_out != NULL) {
        *count_out = sizeof(k_motor_presets) / sizeof(k_motor_presets[0]);
    }
    return k_motor_presets;
}

const tmc5160_motor_preset_t *tmc5160_autotune_find_preset(const char *id)
{
    if (id == NULL || id[0] == '\0') {
        return NULL;
    }
    // Also support short size aliases: "28", "35", "42", "57", "86"
    if (strcmp(id, "28") == 0) id = "28x45";
    else if (strcmp(id, "35") == 0) id = "35x36";
    else if (strcmp(id, "42") == 0) id = "42x48";
    else if (strcmp(id, "57") == 0) id = "57x76";
    else if (strcmp(id, "86") == 0) id = "86x80";

    const size_t n = sizeof(k_motor_presets) / sizeof(k_motor_presets[0]);
    for (size_t i = 0; i < n; ++i) {
        if (strcmp(k_motor_presets[i].id, id) == 0) {
            return &k_motor_presets[i];
        }
    }
    return NULL;
}

esp_err_t tmc5160_autotune_compute(const tmc5160_t *dev,
                                   const tmc5160_motor_spec_t *spec,
                                   tmc5160_autotune_result_t *out)
{
    if (dev == NULL || spec == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (spec->resistance_ohm <= 0.05f || spec->inductance_mh <= 0.05f ||
        spec->supply_voltage_v < 8.0f || spec->rated_current_a < 0.08f ||
        spec->run_current_a < 0.08f) {
        return ESP_ERR_INVALID_ARG;
    }

    memset(out, 0, sizeof(*out));

    const uint8_t size_mm = (spec->size_mm > 0U) ? spec->size_mm :
                            (dev->motor_size_mm > 0U ? dev->motor_size_mm : 57U);
    out->size_mm = size_mm;

    // Thermal safety guard: never allow run current > 105% of motor's rated current
    // (critical when switching down from a 3-4A 57 motor to a 0.67A 28 motor!).
    float safe_run_a = spec->run_current_a;
    const float max_safe_a = spec->rated_current_a * 1.05f;
    if (safe_run_a > max_safe_a) {
        safe_run_a = spec->rated_current_a * 0.80f;
        out->current_clamped = true;
    }
    float safe_hold_a = spec->hold_current_a;
    if (safe_hold_a > safe_run_a) {
        safe_hold_a = safe_run_a * 0.40f;
    }
    out->applied_run_a = safe_run_a;
    out->applied_hold_a = safe_hold_a;

    const double fclk = (double)(dev->cfg.fclk_hz > 0U ? dev->cfg.fclk_hz : 12000000UL);
    const double steps = (double)(spec->fullsteps > 0U ? spec->fullsteps :
                                  (dev->cfg.fullsteps_per_rev > 0U ? dev->cfg.fullsteps_per_rev : 200U));
    const double r_coil = (double)spec->resistance_ohm;
    const double l_coil = (double)spec->inductance_mh * 1e-3;  // mH -> H
    const double volts = (double)spec->supply_voltage_v;
    const double i_run = (double)safe_run_a;
    const double i_rated = (double)spec->rated_current_a;
    // Support small 28/20 motors down to 0.01 N*m (previously had a 0.05 N*m floor!)
    const double torque = (double)(spec->holding_torque_nm > 0.005f ? spec->holding_torque_nm : 0.06f);

    // 1. Back-EMF constant: C_bemf = holding_torque / (2 * I_rated)
    const double cbemf = torque / (2.0 * i_rated);
    out->cbemf = (float)cbemf;

    // 2. Size & current adaptive StealthChop2 PWM frequency:
    //    - Small motors (28 / 35 or I_run <= 1.1A): 35.1 kHz (pwm_freq=1) minimizes current ripple
    //      in small rotor inertia coils while MOSFET switching loss at <1A is negligible.
    //    - Large motors (42 / 57 / 86 with higher current): 23.4 kHz (pwm_freq=0) keeps external MOSFETs cool.
    out->pwm_freq = (size_mm <= 35U || safe_run_a <= 1.10f) ? 1U : 0U;

    // 3. Exact PWM_OFS compensation for 22 mOhm board at low currents (<1.31 A, e.g. 28 motors):
    //    Datasheet 6.5.4: PWM_OFS is referenced to CS_ACTUAL=31 (I_full_at_gs), and hardware scales
    //    initial PWM amplitude by PWM_OFS * ((IRUN + 1) / 32).
    const double rsense = (double)(dev->cfg.rsense_ohm > 0.001f ? dev->cfg.rsense_ohm : BOARD_TMC5160_RSENSE_OHM);
    const double max_rms_a = ((double)BOARD_TMC5160_VFS_VOLT / rsense) * 0.70710678;
    int gs_eff = (int)llround((i_run / max_rms_a) * 256.0);
    gs_eff = clamp_i(gs_eff, 32, 256);
    const double i_full_at_gs = max_rms_a * ((double)gs_eff / 256.0);

    // Effective offset at I_run (used for max_pwm_rpm voltage headroom)
    const int ofs_at_irun = clamp_i((int)ceil((374.0 * r_coil * i_run) / volts), 1, 254);
    // Register PWM_OFS scaled to CS_ACTUAL=31 so PWM_OFS * ((IRUN+1)/32) == ofs_at_irun
    const int pwm_ofs_reg = (int)ceil((374.0 * r_coil * i_full_at_gs) / volts);
    out->pwm_ofs = (uint8_t)clamp_i(pwm_ofs_reg, 1, 255);

    // 4. PWM_GRAD = ceil(C_bemf * 2*pi * fCLK * 1.46 / (V_M * 256 * steps))
    const int pwm_grad = (int)ceil((cbemf * 2.0 * M_PI * fclk * 1.46) / (volts * 256.0 * steps));
    out->pwm_grad = (uint8_t)clamp_i(pwm_grad, 1, 255);

    // 5. Max StealthChop RPM before 100% PWM duty saturation
    const double headroom = (double)clamp_i(255 - ofs_at_irun, 1, 254);
    const double max_pwm_rps = (fclk * headroom) / ((double)out->pwm_grad * 65536.0 * steps);
    out->max_pwm_rpm = (float)(max_pwm_rps * 60.0);

    // 6. SpreadCycle TBL, TOFF & sense filter adapted to motor size / current on 22 mOhm shunt:
    //    For small 28/35 motors (<1.1A), sense voltage across 22 mOhm is only 10-25 mV peak,
    //    so shorter blanking (TBL=1: 24 clocks = 2us) + stronger sense filter (FILT_ISENSE=3: 400ns)
    //    gives cleaner current regulation without over-blanking.
    if (size_mm <= 35U || safe_run_a <= 1.10f) {
        out->tbl = 1U;
        out->toff = 3U;
        out->filt_isense = 3U;
        out->tpfd = 2U;  // Low rotor inertia needs minimal passive fast decay
    } else {
        out->tbl = 2U;
        out->toff = (l_coil < 0.0015 && volts >= 36.0) ? 4U : 3U;
        out->filt_isense = 2U;
        out->tpfd = (size_mm >= 86U) ? 5U : 4U;
    }

    // 7. SpreadCycle Hysteresis (klipper_tmc_autotune physical coil ripple model)
    const double t_blank = (double)tbl_to_clocks(out->tbl) / fclk;
    const double t_sd = (24.0 + 32.0 * (double)out->toff) / fclk;
    const double d_coil_blank = (volts * t_blank) / l_coil;
    const double d_coil_sd = (r_coil * i_run * 2.0 * t_sd) / l_coil;

    const double h_expr = 0.5 + ((d_coil_blank + d_coil_sd) * 2.0 * 248.0) / i_run - 8.0;
    const double h_clamped = (h_expr < -2.0) ? -2.0 : h_expr;
    int h_total = (int)spec->extra_hysteresis + (int)llround(h_clamped);
    h_total = clamp_i(h_total, -2, 14);

    const int hstrt_eff = clamp_i(h_total, 1, 8);
    const int hend_eff = clamp_i(h_total - hstrt_eff, -3, 12);
    out->hstrt = (uint8_t)clamp_i(hstrt_eff - 1, 0, 7);
    out->hend = (uint8_t)clamp_i(hend_eff + 3, 0, 15);

    // 8. StealthChop transition policy
    out->pwm_reg = 4U;
    out->pwm_lim = 8U;

    if (spec->goal == TMC5160_TUNE_SILENT) {
        out->stealth_en = true;
        out->switch_rpm = 0.0f;
        out->thigh_rpm = 0.0f;
    } else if (spec->goal == TMC5160_TUNE_PERFORMANCE) {
        out->stealth_en = false;
        out->switch_rpm = 0.0f;
        out->thigh_rpm = fmaxf(350.0f, fminf(1200.0f, out->max_pwm_rpm * 1.5f));
    } else {
        out->stealth_en = true;
        // For small 28/35 motors at 24V, voltage headroom is huge (max_pwm_rpm > 1000 RPM),
        // so keeping StealthChop up to 240 RPM (or 0 for full silent) avoids unnecessary switching;
        // for 57/86 motors, switch cleanly at 40..120 RPM before back-EMF builds up.
        if (size_mm <= 35U && out->max_pwm_rpm >= 600.0f) {
            out->switch_rpm = 240.0f;
        } else {
            float sw = out->max_pwm_rpm * 0.75f;
            if (sw < 35.0f) sw = 35.0f;
            if (sw > 120.0f) sw = 120.0f;
            out->switch_rpm = sw;
        }
        out->thigh_rpm = fmaxf(400.0f, fminf(1200.0f, out->max_pwm_rpm * 1.6f));
    }

    ESP_LOGI(TAG,
             "AutoTune [%umm] R=%.2f L=%.2fmH T=%.3fNm V=%.1fV I=%.2fA%s -> "
             "TBL=%u TOFF=%u HSTRT=%u HEND=%u TPFD=%u FILT=%u | FREQ=%u OFS=%u GRAD=%u maxPWM=%.0fRPM sw=%.0fRPM",
             (unsigned)size_mm, spec->resistance_ohm, spec->inductance_mh, spec->holding_torque_nm,
             spec->supply_voltage_v, out->applied_run_a, out->current_clamped ? "(CLAMPED)" : "",
             (unsigned)out->tbl, (unsigned)out->toff, (unsigned)out->hstrt, (unsigned)out->hend,
             (unsigned)out->tpfd, (unsigned)out->filt_isense, (unsigned)out->pwm_freq,
             (unsigned)out->pwm_ofs, (unsigned)out->pwm_grad, out->max_pwm_rpm, out->switch_rpm);
    return ESP_OK;
}

esp_err_t tmc5160_autotune_apply(tmc5160_t *dev,
                                 const tmc5160_motor_spec_t *spec,
                                 const char *preset_id,
                                 tmc5160_autotune_result_t *out)
{
    if (dev == NULL || !dev->initialized || spec == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    bool standstill = false;
    if (tmc5160_is_standstill(dev, &standstill) == ESP_OK && !standstill) {
        ESP_LOGW(TAG, "Refusing autotune while motor is moving");
        return ESP_ERR_INVALID_STATE;
    }

    tmc5160_autotune_result_t res;
    esp_err_t err = tmc5160_autotune_compute(dev, spec, &res);
    if (err != ESP_OK) {
        return err;
    }

    if (spec->fullsteps == 200U || spec->fullsteps == 400U) {
        dev->cfg.fullsteps_per_rev = spec->fullsteps;
    }
    dev->motor_size_mm = res.size_mm;
    if (preset_id != NULL && preset_id[0] != '\0') {
        strncpy(dev->motor_preset_id, preset_id, sizeof(dev->motor_preset_id) - 1U);
        dev->motor_preset_id[sizeof(dev->motor_preset_id) - 1U] = '\0';
    }

    // 1. Apply safe motor RMS current
    const uint32_t run_ma = (uint32_t)lroundf(res.applied_run_a * 1000.0f);
    const uint32_t hold_ma = (uint32_t)lroundf(res.applied_hold_a * 1000.0f);
    err = tmc5160_set_current_ma(dev, run_ma, hold_ma, 8U, 10U);
    if (err != ESP_OK) {
        return err;
    }

    // 2. Apply SpreadCycle chopper settings (preserving user's MRES & intpol)
    const uint8_t cur_mres = (uint8_t)((dev->chopconf >> TMC5160_CHOPCONF_MRES_SHIFT) & 0x0FU);
    const bool cur_intpol = (dev->chopconf & TMC5160_CHOPCONF_INTPOL_BIT) != 0U;
    const tmc5160_chopper_cfg_t chop = {
        .toff = res.toff,
        .tbl = res.tbl,
        .hstrt = res.hstrt,
        .hend = res.hend,
        .tpfd = res.tpfd,
        .mres = cur_mres,
        .intpol = cur_intpol,
        .vhighfs = false,
        .vhighchm = (spec->goal == TMC5160_TUNE_PERFORMANCE),
        .thigh_rpm = res.thigh_rpm,
        .filt_isense = res.filt_isense,
        .drvstrength = 2U,
        .bbmclks = 4U,
        .otselect = 0U,
    };
    err = tmc5160_set_chopper(dev, &chop);
    if (err != ESP_OK) {
        return err;
    }

    // 3. Apply StealthChop2 settings with forced hardware re-seed (pwm_autoscale=0 -> 1)
    const tmc5160_stealth_cfg_t stealth = {
        .enabled = res.stealth_en,
        .switch_rpm = res.switch_rpm,
        .autoscale = true,
        .autograd = true,
        .pwm_freq = res.pwm_freq,
        .pwm_reg = res.pwm_reg,
        .pwm_lim = res.pwm_lim,
        .freewheel = TMC5160_FREEWHEEL_NORMAL,
        .pwm_ofs = res.pwm_ofs,
        .pwm_grad = res.pwm_grad,
        .reseed_auto = true,
    };
    err = tmc5160_set_stealthchop(dev, &stealth);
    if (err != ESP_OK) {
        return err;
    }

    // 4. Optionally adapt SixPoint ramp to motor rotor inertia class
    if (spec->apply_size_ramp) {
        tmc5160_ramp_phys_t rp = dev->ramp_phys;
        if (res.size_mm <= 35U) {
            // Low-inertia 28/35 stepper: crisp yet smooth response
            rp.vmax_rpm = 300.0f;
            rp.v1_rpm = 80.0f;
            rp.a1_rps2 = 2.0f;
            rp.amax_rps2 = 5.0f;
            rp.dmax_rps2 = 5.0f;
            rp.d1_rps2 = 1.8f;
        } else if (res.size_mm <= 42U) {
            rp.vmax_rpm = 300.0f;
            rp.v1_rpm = 75.0f;
            rp.a1_rps2 = 1.6f;
            rp.amax_rps2 = 3.8f;
            rp.dmax_rps2 = 3.8f;
            rp.d1_rps2 = 1.4f;
        } else if (res.size_mm >= 86U) {
            rp.vmax_rpm = 240.0f;
            rp.v1_rpm = 60.0f;
            rp.a1_rps2 = 0.8f;
            rp.amax_rps2 = 1.8f;
            rp.dmax_rps2 = 1.8f;
            rp.d1_rps2 = 0.7f;
        } else {
            rp.vmax_rpm = 300.0f;
            rp.v1_rpm = 75.0f;
            rp.a1_rps2 = 1.2f;
            rp.amax_rps2 = 2.8f;
            rp.dmax_rps2 = 2.8f;
            rp.d1_rps2 = 1.0f;
        }
        (void)tmc5160_set_ramp_phys(dev, &rp);
    }

    // 5. If hardware DRV_ENN is LOW (power stage active) & StealthChop enabled,
    //    automatically run standstill AT#1 hardware current calibration right away!
    uint32_t ioin = 0;
    if (res.stealth_en && dev->enabled &&
        tmc5160_read_reg(dev, TMC5160_REG_IOIN, &ioin, NULL) == ESP_OK &&
        (ioin & TMC5160_IOIN_DRV_ENN) == 0U) {
        uint8_t ofs_cal = 0;
        if (tmc5160_run_stealthchop_at1(dev, &ofs_cal) == ESP_OK) {
            res.at1_executed = true;
        }
    }

    uint32_t pwm_auto = 0;
    if (tmc5160_read_reg(dev, TMC5160_REG_PWM_AUTO, &pwm_auto, NULL) == ESP_OK) {
        res.pwm_ofs_auto = (uint8_t)(pwm_auto & 0xFFU);
        res.pwm_grad_auto = (uint8_t)((pwm_auto >> 16) & 0xFFU);
    } else {
        res.pwm_ofs_auto = res.pwm_ofs;
        res.pwm_grad_auto = res.pwm_grad;
    }

    if (out != NULL) {
        *out = res;
    }
    return ESP_OK;
}

esp_err_t tmc5160_autotune_apply_preset(tmc5160_t *dev,
                                        const char *preset_id,
                                        float supply_voltage_v,
                                        tmc5160_tune_goal_t goal,
                                        tmc5160_autotune_result_t *out)
{
    const tmc5160_motor_preset_t *p = tmc5160_autotune_find_preset(preset_id);
    if (p == NULL) {
        return ESP_ERR_NOT_FOUND;
    }
    const tmc5160_motor_spec_t spec = {
        .size_mm = p->size_mm,
        .fullsteps = p->fullsteps,
        .resistance_ohm = p->resistance_ohm,
        .inductance_mh = p->inductance_mh,
        .holding_torque_nm = p->holding_torque_nm,
        .rated_current_a = p->rated_current_a,
        .run_current_a = p->default_run_a,
        .hold_current_a = p->default_hold_a,
        .supply_voltage_v = (supply_voltage_v >= 8.0f) ? supply_voltage_v : 24.0f,
        .extra_hysteresis = 0,
        .goal = goal,
        .apply_size_ramp = true,
    };
    return tmc5160_autotune_apply(dev, &spec, p->id, out);
}
