#include "tmc5160.h"

#include <math.h>
#include <string.h>

#include "board_def.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *const TAG = "tmc5160";

enum {
    TMC5160_FRAME_SIZE = 5,
    TMC5160_DEFAULT_SPI_HZ = 500000,
    TMC5160_INTERFRAME_DELAY_US = 20,
    TMC5160_USTEPS_PER_FULLSTEP = 256,
    TMC5160_WRITE_VERIFY_RETRIES = 2,
};

static bool s_bus_initialized = false;
static SemaphoreHandle_t s_bus_mutex = NULL;

static inline int32_t sign_extend(uint32_t raw, unsigned bits)
{
    const uint32_t mask = 1UL << (bits - 1U);
    return (int32_t)((raw ^ mask) - mask);
}

static inline uint32_t clamp_u32(uint32_t v, uint32_t lo, uint32_t hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static esp_err_t transfer_frame_locked(tmc5160_t *dev, const uint8_t tx[TMC5160_FRAME_SIZE],
                                       uint8_t rx[TMC5160_FRAME_SIZE])
{
    spi_transaction_t frame = {
        .length = 8 * TMC5160_FRAME_SIZE,
        .tx_buffer = tx,
        .rx_buffer = rx,
    };
    return spi_device_polling_transmit(dev->spi, &frame);
}

static float calc_max_rms_ma(const tmc5160_t *dev)
{
    // I_RMS_max = (V_FS / R_SENSE) / sqrt(2) * 1000 mA
    const float rsense = (dev->cfg.rsense_ohm > 0.001f) ? dev->cfg.rsense_ohm : BOARD_TMC5160_RSENSE_OHM;
    return (BOARD_TMC5160_VFS_VOLT / rsense) * 0.70710678f * 1000.0f;
}

static uint32_t calc_rms_ma_from_cs(const tmc5160_t *dev, uint8_t global_scaler, uint8_t cs)
{
    const float gs = (global_scaler == 0U) ? 256.0f : (float)global_scaler;
    const float i_ma = calc_max_rms_ma(dev) * (gs / 256.0f) * ((float)(cs + 1U) / 32.0f);
    return (uint32_t)lroundf(i_ma);
}

esp_err_t tmc5160_bus_init(void)
{
    if (s_bus_initialized) {
        return ESP_OK;
    }

    const spi_bus_config_t bus_config = {
        .mosi_io_num = BOARD_TMC5160_MOSI_PIN,
        .miso_io_num = BOARD_TMC5160_MISO_PIN,
        .sclk_io_num = BOARD_TMC5160_SCK_PIN,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .data4_io_num = -1,
        .data5_io_num = -1,
        .data6_io_num = -1,
        .data7_io_num = -1,
        .max_transfer_sz = TMC5160_FRAME_SIZE,
    };

    esp_err_t err = spi_bus_initialize(SPI2_HOST, &bus_config, SPI_DMA_DISABLED);
    if (err != ESP_OK) {
        return err;
    }

    s_bus_mutex = xSemaphoreCreateMutex();
    if (s_bus_mutex == NULL) {
        spi_bus_free(SPI2_HOST);
        return ESP_ERR_NO_MEM;
    }

    s_bus_initialized = true;
    return ESP_OK;
}

esp_err_t tmc5160_read_reg(tmc5160_t *dev, uint8_t addr, uint32_t *value, uint8_t *spi_status)
{
    if (dev == NULL || !dev->initialized || dev->spi == NULL || value == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (addr > TMC5160_ADDR_MASK) {
        return ESP_ERR_INVALID_ARG;
    }

    const uint8_t tx[TMC5160_FRAME_SIZE] = {addr, 0, 0, 0, 0};
    uint8_t rx[TMC5160_FRAME_SIZE] = {0};

    xSemaphoreTake(s_bus_mutex, portMAX_DELAY);
    esp_err_t err = transfer_frame_locked(dev, tx, rx);
    if (err == ESP_OK) {
        esp_rom_delay_us(TMC5160_INTERFRAME_DELAY_US);
        err = transfer_frame_locked(dev, tx, rx);
    }
    xSemaphoreGive(s_bus_mutex);

    if (err != ESP_OK) {
        dev->spi_err_count++;
        return err;
    }

    if (spi_status != NULL) {
        *spi_status = rx[0];
    }
    *value = ((uint32_t)rx[1] << 24) | ((uint32_t)rx[2] << 16) |
             ((uint32_t)rx[3] << 8) | (uint32_t)rx[4];
    return ESP_OK;
}

esp_err_t tmc5160_write_reg(tmc5160_t *dev, uint8_t addr, uint32_t value, uint8_t *spi_status)
{
    if (dev == NULL || !dev->initialized || dev->spi == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (addr > TMC5160_ADDR_MASK) {
        return ESP_ERR_INVALID_ARG;
    }

    const uint8_t tx[TMC5160_FRAME_SIZE] = {
        (uint8_t)(addr | TMC5160_WRITE_BIT),
        (uint8_t)((value >> 24) & 0xFFU),
        (uint8_t)((value >> 16) & 0xFFU),
        (uint8_t)((value >> 8) & 0xFFU),
        (uint8_t)(value & 0xFFU),
    };
    uint8_t rx[TMC5160_FRAME_SIZE] = {0};

    xSemaphoreTake(s_bus_mutex, portMAX_DELAY);
    esp_err_t err = transfer_frame_locked(dev, tx, rx);
    esp_rom_delay_us(TMC5160_INTERFRAME_DELAY_US);
    xSemaphoreGive(s_bus_mutex);

    if (err != ESP_OK) {
        dev->spi_err_count++;
        return err;
    }
    if (spi_status != NULL) {
        *spi_status = rx[0];
    }
    return ESP_OK;
}

esp_err_t tmc5160_write_reg_verified(tmc5160_t *dev, uint8_t addr, uint32_t value, uint32_t read_mask)
{
    for (int attempt = 0; attempt <= TMC5160_WRITE_VERIFY_RETRIES; ++attempt) {
        esp_err_t err = tmc5160_write_reg(dev, addr, value, NULL);
        if (err != ESP_OK) {
            return err;
        }
        uint32_t rb = 0;
        err = tmc5160_read_reg(dev, addr, &rb, NULL);
        if (err != ESP_OK) {
            return err;
        }
        if ((rb & read_mask) == (value & read_mask)) {
            return ESP_OK;
        }
        dev->spi_err_count++;
        ESP_LOGW(TAG, "Verify mismatch reg 0x%02X: wrote 0x%08" PRIX32 ", read 0x%08" PRIX32 " (retry %d)",
                 (unsigned)addr, value, rb, attempt + 1);
    }
    return ESP_ERR_INVALID_RESPONSE;
}

esp_err_t tmc5160_is_standstill(tmc5160_t *dev, bool *standstill_out)
{
    if (dev == NULL || !dev->initialized || standstill_out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    uint32_t ramp_stat = 0;
    uint32_t vactual = 0;
    esp_err_t err = tmc5160_read_reg(dev, TMC5160_REG_RAMP_STAT, &ramp_stat, NULL);
    if (err == ESP_OK) {
        err = tmc5160_read_reg(dev, TMC5160_REG_VACTUAL, &vactual, NULL);
    }
    if (err != ESP_OK) {
        return err;
    }
    const bool vzero = (ramp_stat & TMC5160_RAMPSTAT_VZERO) != 0U;
    *standstill_out = vzero && ((vactual & 0xFFFFFFUL) == 0UL);
    return ESP_OK;
}

uint16_t tmc5160_get_microsteps(const tmc5160_t *dev)
{
    if (dev == NULL) {
        return TMC5160_USTEPS_PER_FULLSTEP;
    }
    const uint8_t mres = (uint8_t)((dev->chopconf >> TMC5160_CHOPCONF_MRES_SHIFT) & 0x0FU);
    if (mres >= 8U) {
        return 1U;
    }
    return (uint16_t)(TMC5160_USTEPS_PER_FULLSTEP >> mres);
}

uint32_t tmc5160_rpm_to_vreg(const tmc5160_t *dev, float rpm)
{
    if (dev == NULL || rpm <= 0.0f) {
        return 0;
    }
    const double usc = (double)tmc5160_get_microsteps(dev);
    const double usteps_per_sec = ((double)rpm / 60.0) * (double)dev->cfg.fullsteps_per_rev * usc;
    const double vreg = usteps_per_sec * 16777216.0 / (double)dev->cfg.fclk_hz;
    if (vreg >= 8388096.0) {
        return 8388096UL;
    }
    return (uint32_t)llround(vreg);
}

float tmc5160_vreg_to_rpm(const tmc5160_t *dev, int32_t vreg)
{
    if (dev == NULL || dev->cfg.fullsteps_per_rev == 0U) {
        return 0.0f;
    }
    const double usc = (double)tmc5160_get_microsteps(dev);
    const double usteps_per_sec = (double)vreg * ((double)dev->cfg.fclk_hz / 16777216.0);
    const double rpm = usteps_per_sec * 60.0 / ((double)dev->cfg.fullsteps_per_rev * usc);
    return (float)rpm;
}

uint16_t tmc5160_rps2_to_areg(const tmc5160_t *dev, float rps2)
{
    if (dev == NULL || rps2 <= 0.0f) {
        return 0;
    }
    const double usc = (double)tmc5160_get_microsteps(dev);
    const double a_usteps = (double)rps2 * (double)dev->cfg.fullsteps_per_rev * usc;
    const double fclk = (double)dev->cfg.fclk_hz;
    const double areg = a_usteps * 2199023255552.0 / (fclk * fclk);
    if (areg >= 65535.0) {
        return 65535U;
    }
    if (areg < 1.0) {
        return 1U;
    }
    return (uint16_t)llround(areg);
}

uint32_t tmc5160_rpm_to_tstep(const tmc5160_t *dev, float rpm)
{
    if (dev == NULL || rpm <= 0.0f) {
        return 0;
    }
    // Datasheet 6.2 & 12.1: TSTEP is always referenced to 1/256 microsteps regardless of MRES.
    const double f256 = ((double)rpm / 60.0) * (double)dev->cfg.fullsteps_per_rev *
                        (double)TMC5160_USTEPS_PER_FULLSTEP;
    if (f256 <= 0.0) {
        return 0xFFFFFUL;
    }
    const double tstep = (double)dev->cfg.fclk_hz / f256;
    if (tstep >= 1048575.0) {
        return 0xFFFFFUL;
    }
    return (uint32_t)llround(tstep);
}

int32_t tmc5160_deg_to_usteps(const tmc5160_t *dev, float deg)
{
    if (dev == NULL) {
        return 0;
    }
    const double usteps_per_rev = (double)dev->cfg.fullsteps_per_rev *
                                  (double)tmc5160_get_microsteps(dev);
    return (int32_t)llround(((double)deg / 360.0) * usteps_per_rev);
}

float tmc5160_usteps_to_deg(const tmc5160_t *dev, int32_t usteps)
{
    if (dev == NULL || dev->cfg.fullsteps_per_rev == 0U) {
        return 0.0f;
    }
    const double usteps_per_rev = (double)dev->cfg.fullsteps_per_rev *
                                  (double)tmc5160_get_microsteps(dev);
    return (float)(((double)usteps / usteps_per_rev) * 360.0);
}

esp_err_t tmc5160_set_current_ma(tmc5160_t *dev, uint32_t run_ma, uint32_t hold_ma,
                                 uint8_t iholddelay, uint8_t tpowerdown)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    run_ma = clamp_u32(run_ma, 100U, BOARD_TMC5160_MAX_RMS_MA);
    hold_ma = clamp_u32(hold_ma, 0U, run_ma);
    iholddelay &= 0x0FU;
    if (tpowerdown < 2U) {
        // Datasheet 6.2: TPOWERDOWN >= 2 required for StealthChop2 PWM_OFS_AUTO tuning.
        tpowerdown = 2U;
    }

    const float max_rms_ma = calc_max_rms_ma(dev);
    uint32_t gs_eff = (uint32_t)lroundf(((float)run_ma / max_rms_ma) * 256.0f);
    if (gs_eff < 32U) {
        gs_eff = 32U;
    } else if (gs_eff > 256U) {
        gs_eff = 256U;
    }
    const uint8_t gs_reg = (gs_eff == 256U) ? 0U : (uint8_t)gs_eff;

    const float full_at_gs = max_rms_ma * ((float)gs_eff / 256.0f);
    int irun = (int)lroundf(((float)run_ma / full_at_gs) * 32.0f) - 1;
    if (irun < 0) irun = 0;
    if (irun > 31) irun = 31;

    int ihold = 0;
    if (hold_ma > 0U) {
        ihold = (int)lroundf(((float)hold_ma / full_at_gs) * 32.0f) - 1;
        if (ihold < 0) ihold = 0;
        if (ihold > irun) ihold = irun;
    }

    const uint32_t ihold_irun = ((uint32_t)ihold << TMC5160_IHOLD_SHIFT) |
                                ((uint32_t)irun << TMC5160_IRUN_SHIFT) |
                                ((uint32_t)iholddelay << TMC5160_IHOLDDELAY_SHIFT);

    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_GLOBAL_SCALER, gs_reg, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_IHOLD_IRUN, ihold_irun, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_TPOWERDOWN, tpowerdown, NULL);
    if (err != ESP_OK) {
        return err;
    }

    dev->global_scaler = gs_reg;
    dev->ihold_irun = ihold_irun;
    dev->tpowerdown = tpowerdown;
    dev->target_run_ma = run_ma;
    dev->target_hold_ma = hold_ma;
    dev->run_current_ma = calc_rms_ma_from_cs(dev, gs_reg, (uint8_t)irun);
    dev->hold_current_ma = (hold_ma == 0U) ? 0U : calc_rms_ma_from_cs(dev, gs_reg, (uint8_t)ihold);

    ESP_LOGI(TAG, "Current set: run=%u mA (req %u), hold=%u mA (req %u), GS=%u, IRUN=%d, IHOLD=%d",
             (unsigned)dev->run_current_ma, (unsigned)run_ma,
             (unsigned)dev->hold_current_ma, (unsigned)hold_ma,
             (unsigned)gs_eff, irun, ihold);
    return ESP_OK;
}

esp_err_t tmc5160_set_hw_enable(tmc5160_t *dev, bool enable)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (dev->cfg.en_pin < 0) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    esp_err_t err = gpio_set_level((gpio_num_t)dev->cfg.en_pin, enable ? 0 : 1);
    if (err == ESP_OK) {
        dev->hw_enabled = enable;
    }
    return err;
}

esp_err_t tmc5160_set_enable(tmc5160_t *dev, bool enable)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    const uint8_t toff = enable ? (dev->saved_toff >= 2U ? dev->saved_toff : 4U) : 0U;
    dev->chopconf = (dev->chopconf & ~0x0FUL) | (uint32_t)(toff & 0x0FU);
    esp_err_t err = tmc5160_write_reg_verified(dev, TMC5160_REG_CHOPCONF, dev->chopconf, 0xFFFFFFFFUL);
    if (err != ESP_OK) {
        return err;
    }

    dev->enabled = enable;
    return ESP_OK;
}

esp_err_t tmc5160_set_direction_invert(tmc5160_t *dev, bool invert)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    bool standstill = false;
    if (tmc5160_is_standstill(dev, &standstill) == ESP_OK && !standstill) {
        ESP_LOGW(TAG, "Refusing direction invert while motor is moving");
        return ESP_ERR_INVALID_STATE;
    }

    if (invert) {
        dev->gconf |= TMC5160_GCONF_SHAFT;
    } else {
        dev->gconf &= ~TMC5160_GCONF_SHAFT;
    }
    return tmc5160_write_reg_verified(dev, TMC5160_REG_GCONF, dev->gconf, 0x3FFFFUL);
}

esp_err_t tmc5160_set_ramp_profile(tmc5160_t *dev, const tmc5160_ramp_t *ramp)
{
    if (dev == NULL || !dev->initialized || ramp == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    tmc5160_ramp_t safe = *ramp;
    safe.vstart = clamp_u32(safe.vstart, 0U, 0x3FFFFUL);
    safe.v1 = clamp_u32(safe.v1, 0U, 0xFFFFFUL);
    safe.vmax = clamp_u32(safe.vmax, 0U, 8388096UL);
    if (safe.d1 == 0U) {
        safe.d1 = 1U;
    }
    if (safe.vstop < 10U) {
        safe.vstop = 10U;
    }
    if (safe.vstop < safe.vstart) {
        safe.vstop = safe.vstart;
    }
    safe.vstop = clamp_u32(safe.vstop, 10U, 0x3FFFFUL);

    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_VSTART, safe.vstart, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_A1, safe.a1, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_V1, safe.v1, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_AMAX, safe.amax, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_DMAX, safe.dmax, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_D1, safe.d1, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_VSTOP, safe.vstop, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_TZEROWAIT, safe.tzerowait, NULL);

    // SAFETY FIX: Only write live VMAX when in POSITIONING mode!
    // Writing VMAX while in VELOCITY mode after soft_stop (VMAX=0) would
    // unexpectedly launch the motor at full speed!
    if (err == ESP_OK && dev->ramp_mode == TMC5160_RAMP_POSITIONING) {
        err = tmc5160_write_reg(dev, TMC5160_REG_VMAX, safe.vmax, NULL);
    }

    if (err == ESP_OK) {
        dev->ramp = safe;
    }
    return err;
}

esp_err_t tmc5160_set_ramp_phys(tmc5160_t *dev, const tmc5160_ramp_phys_t *phys)
{
    if (dev == NULL || !dev->initialized || phys == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    dev->ramp_phys = *phys;
    const tmc5160_ramp_t r = {
        .vstart = phys->vstart,
        .a1 = tmc5160_rps2_to_areg(dev, phys->a1_rps2),
        .v1 = tmc5160_rpm_to_vreg(dev, phys->v1_rpm),
        .amax = tmc5160_rps2_to_areg(dev, phys->amax_rps2),
        .vmax = tmc5160_rpm_to_vreg(dev, phys->vmax_rpm),
        .dmax = tmc5160_rps2_to_areg(dev, phys->dmax_rps2),
        .d1 = tmc5160_rps2_to_areg(dev, phys->d1_rps2),
        .vstop = phys->vstop,
        .tzerowait = phys->tzerowait,
    };
    return tmc5160_set_ramp_profile(dev, &r);
}

esp_err_t tmc5160_set_stealthchop(tmc5160_t *dev, const tmc5160_stealth_cfg_t *cfg)
{
    if (dev == NULL || !dev->initialized || cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const bool cur_en = (dev->gconf & TMC5160_GCONF_EN_PWM_MODE) != 0U;
    if (cur_en != cfg->enabled) {
        // Datasheet 6.1: Never toggle GCONF.en_pwm_mode while motor is moving!
        bool standstill = false;
        if (tmc5160_is_standstill(dev, &standstill) == ESP_OK && !standstill) {
            ESP_LOGW(TAG, "Refusing StealthChop enable/disable while motor is moving");
            return ESP_ERR_INVALID_STATE;
        }
    }

    // Preserve learned PWM_OFS_AUTO / PWM_GRAD_AUTO unless caller requests a fresh physical re-seed
    uint8_t init_ofs = cfg->pwm_ofs;
    uint8_t init_grad = cfg->pwm_grad;
    if (!cfg->reseed_auto) {
        uint32_t pwm_auto = 0;
        if (tmc5160_read_reg(dev, TMC5160_REG_PWM_AUTO, &pwm_auto, NULL) == ESP_OK) {
            const uint8_t learned_ofs = (uint8_t)(pwm_auto & 0xFFU);
            const uint8_t learned_grad = (uint8_t)((pwm_auto >> 16) & 0xFFU);
            if (learned_ofs > 0U && init_ofs == 30U) {
                init_ofs = learned_ofs;
            }
            if (learned_grad > 0U && init_grad == 0U) {
                init_grad = learned_grad;
            }
        }
    }

    const uint8_t reg = (uint8_t)clamp_u32(cfg->pwm_reg, 1U, 15U);
    const uint32_t pwmconf_base =
        ((uint32_t)init_ofs << TMC5160_PWMCONF_OFS_SHIFT) |
        ((uint32_t)init_grad << TMC5160_PWMCONF_GRAD_SHIFT) |
        ((uint32_t)(cfg->pwm_freq & 0x03U) << TMC5160_PWMCONF_FREQ_SHIFT) |
        ((uint32_t)(cfg->freewheel & 0x03U) << TMC5160_PWMCONF_FREEWHEEL_SHIFT) |
        ((uint32_t)reg << TMC5160_PWMCONF_REG_SHIFT) |
        ((uint32_t)(cfg->pwm_lim & 0x0FU) << TMC5160_PWMCONF_LIM_SHIFT);

    const uint32_t pwmconf = pwmconf_base |
        (cfg->autoscale ? TMC5160_PWMCONF_AUTOSCALE_BIT : 0UL) |
        (cfg->autograd ? TMC5160_PWMCONF_AUTOGRAD_BIT : 0UL);

    if (cfg->enabled) {
        dev->gconf |= TMC5160_GCONF_EN_PWM_MODE;
    } else {
        dev->gconf &= ~TMC5160_GCONF_EN_PWM_MODE;
    }

    // Conflict guard (Datasheet 6.2): TCOOLTHRS disables StealthChop when TSTEP <= TCOOLTHRS.
    // If StealthChop is enabled with switch_rpm > 0, ensure TCOOLTHRS doesn't undercut it.
    const uint32_t tpwmthrs = (cfg->switch_rpm > 0.0f) ? tmc5160_rpm_to_tstep(dev, cfg->switch_rpm) : 0UL;
    if (cfg->enabled && dev->tcoolthrs > 0UL && (tpwmthrs == 0UL || dev->tcoolthrs > tpwmthrs)) {
        ESP_LOGW(TAG, "Aligning TCOOLTHRS (%" PRIu32 ") <= TPWMTHRS (%" PRIu32 ") to prevent StealthChop conflict",
                 dev->tcoolthrs, tpwmthrs);
        dev->tcoolthrs = tpwmthrs;
        (void)tmc5160_write_reg(dev, TMC5160_REG_TCOOLTHRS, dev->tcoolthrs, NULL);
    }

    esp_err_t err = ESP_OK;
    if (cfg->reseed_auto) {
        // Datasheet 6.5.4: Write PWM_OFS & PWM_GRAD with pwm_autoscale=0, pwm_autograd=0 first
        // so the IC latches the new motor's seeds into PWM_OFS_AUTO and PWM_GRAD_AUTO.
        err = tmc5160_write_reg(dev, TMC5160_REG_PWMCONF, pwmconf_base, NULL);
        esp_rom_delay_us(2000);
    }
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_PWMCONF, pwmconf, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_TPWMTHRS, tpwmthrs, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg_verified(dev, TMC5160_REG_GCONF, dev->gconf, 0x3FFFFUL);

    if (err == ESP_OK) {
        dev->pwmconf = pwmconf;
        dev->tpwmthrs = tpwmthrs;
        dev->stealth_cfg = *cfg;
        dev->stealth_cfg.reseed_auto = false;
    }
    return err;
}

esp_err_t tmc5160_run_stealthchop_at1(tmc5160_t *dev, uint8_t *pwm_ofs_auto_out)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    bool standstill = false;
    if (tmc5160_is_standstill(dev, &standstill) == ESP_OK && !standstill) {
        return ESP_ERR_INVALID_STATE;
    }

    // Datasheet 7.1 AT#1: standstill with CS == IRUN for >= 130 ms while StealthChop is enabled.
    const uint32_t saved_ihold_irun = dev->ihold_irun;
    const uint8_t irun = (uint8_t)((saved_ihold_irun >> TMC5160_IRUN_SHIFT) & 0x1FU);
    const uint32_t at1_ihold_irun = (saved_ihold_irun & ~0x1FUL) | (uint32_t)irun;

    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_IHOLD_IRUN, at1_ihold_irun, NULL);
    if (err != ESP_OK) {
        return err;
    }

    const bool was_enabled = dev->enabled;
    if (!was_enabled) {
        err = tmc5160_set_enable(dev, true);
        if (err != ESP_OK) {
            return err;
        }
    }

    vTaskDelay(pdMS_TO_TICKS(180));

    uint32_t pwm_auto = 0;
    err = tmc5160_read_reg(dev, TMC5160_REG_PWM_AUTO, &pwm_auto, NULL);
    (void)tmc5160_write_reg(dev, TMC5160_REG_IHOLD_IRUN, saved_ihold_irun, NULL);
    if (!was_enabled) {
        (void)tmc5160_set_enable(dev, false);
    }

    if (err == ESP_OK && pwm_ofs_auto_out != NULL) {
        *pwm_ofs_auto_out = (uint8_t)(pwm_auto & 0xFFU);
    }
    return err;
}

esp_err_t tmc5160_run_stealthchop_at_full(tmc5160_t *dev, uint8_t *pwm_ofs_auto_out, uint8_t *pwm_grad_auto_out)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    bool standstill = false;
    if (tmc5160_is_standstill(dev, &standstill) == ESP_OK && !standstill) {
        return ESP_ERR_INVALID_STATE;
    }

    // Require hardware DRV_ENN low & software TOFF enabled so the motor actually moves
    uint32_t ioin = 0;
    if (tmc5160_read_reg(dev, TMC5160_REG_IOIN, &ioin, NULL) != ESP_OK ||
        (ioin & TMC5160_IOIN_DRV_ENN) != 0U || !dev->enabled) {
        return ESP_ERR_INVALID_STATE;
    }

    // Ensure StealthChop2 stays active throughout AT#1 and AT#2
    const uint32_t saved_gconf = dev->gconf;
    const uint32_t saved_tpwmthrs = dev->tpwmthrs;
    const tmc5160_ramp_phys_t saved_ramp = dev->ramp_phys;

    if ((dev->gconf & TMC5160_GCONF_EN_PWM_MODE) == 0U) {
        dev->gconf |= TMC5160_GCONF_EN_PWM_MODE;
        (void)tmc5160_write_reg_verified(dev, TMC5160_REG_GCONF, dev->gconf, 0x3FFFFUL);
    }
    (void)tmc5160_write_reg(dev, TMC5160_REG_TPWMTHRS, 0UL, NULL);

    // Step 1: AT#1 standstill calibration at nominal IRUN (>= 130 ms)
    esp_err_t err = tmc5160_run_stealthchop_at1(dev, NULL);
    if (err != ESP_OK) {
        return err;
    }

    // Step 2: AT#2 closed-loop medium-velocity move (+360 deg and back -360 deg = 400 fullsteps)
    const tmc5160_ramp_phys_t cal_ramp = {
        .vmax_rpm = 75.0f,
        .v1_rpm = 30.0f,
        .a1_rps2 = 1.5f,
        .amax_rps2 = 3.0f,
        .dmax_rps2 = 3.0f,
        .d1_rps2 = 1.5f,
        .vstart = 10,
        .vstop = 20,
        .tzerowait = 600,
    };
    (void)tmc5160_set_ramp_phys(dev, &cal_ramp);

    uint32_t raw_x0 = 0;
    (void)tmc5160_read_reg(dev, TMC5160_REG_XACTUAL, &raw_x0, NULL);
    const int32_t x0 = (int32_t)raw_x0;
    const int32_t one_rev = tmc5160_deg_to_usteps(dev, 360.0f);

    const int32_t targets[2] = {x0 + one_rev, x0};
    for (int leg = 0; leg < 2; ++leg) {
        err = tmc5160_move_to(dev, targets[leg]);
        if (err != ESP_OK) break;
        for (int poll = 0; poll < 60; ++poll) {
            vTaskDelay(pdMS_TO_TICKS(50));
            uint32_t rs = 0;
            if (tmc5160_read_reg(dev, TMC5160_REG_RAMP_STAT, &rs, NULL) == ESP_OK &&
                (rs & TMC5160_RAMPSTAT_POS_REACHED) != 0U &&
                (rs & TMC5160_RAMPSTAT_VZERO) != 0U) {
                break;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(80));
    }

    // Read calibrated PWM_OFS_AUTO & PWM_GRAD_AUTO and restore user's thresholds & ramp
    uint32_t pwm_auto = 0;
    err = tmc5160_read_reg(dev, TMC5160_REG_PWM_AUTO, &pwm_auto, NULL);

    dev->tpwmthrs = saved_tpwmthrs;
    (void)tmc5160_write_reg(dev, TMC5160_REG_TPWMTHRS, saved_tpwmthrs, NULL);
    if (saved_gconf != dev->gconf) {
        dev->gconf = saved_gconf;
        (void)tmc5160_write_reg_verified(dev, TMC5160_REG_GCONF, saved_gconf, 0x3FFFFUL);
    }
    (void)tmc5160_set_ramp_phys(dev, &saved_ramp);

    if (err == ESP_OK) {
        if (pwm_ofs_auto_out != NULL) *pwm_ofs_auto_out = (uint8_t)(pwm_auto & 0xFFU);
        if (pwm_grad_auto_out != NULL) *pwm_grad_auto_out = (uint8_t)((pwm_auto >> 16) & 0xFFU);
    }
    return err;
}

esp_err_t tmc5160_set_chopper(tmc5160_t *dev, const tmc5160_chopper_cfg_t *cfg)
{
    if (dev == NULL || !dev->initialized || cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const uint8_t toff_cfg = (uint8_t)clamp_u32(cfg->toff, 2U, 15U);
    const uint8_t active_toff = dev->enabled ? toff_cfg : 0U;

    // Datasheet 6.5.2: Effective HEND + HSTRT <= 16 -> (hend - 3) + (hstrt + 1) <= 16 -> hend + hstrt <= 18
    uint8_t hstrt = cfg->hstrt & 0x07U;
    uint8_t hend = cfg->hend & 0x0FU;
    if ((unsigned)hend + (unsigned)hstrt > 18U) {
        hend = (uint8_t)(18U - hstrt);
    }

    const uint32_t chopconf =
        ((uint32_t)(active_toff & 0x0FU) << TMC5160_CHOPCONF_TOFF_SHIFT) |
        ((uint32_t)hstrt << TMC5160_CHOPCONF_HSTRT_SHIFT) |
        ((uint32_t)hend << TMC5160_CHOPCONF_HEND_SHIFT) |
        ((uint32_t)(cfg->tbl & 0x03U) << TMC5160_CHOPCONF_TBL_SHIFT) |
        (cfg->vhighfs ? TMC5160_CHOPCONF_VHIGHFS_BIT : 0UL) |
        (cfg->vhighchm ? TMC5160_CHOPCONF_VHIGHCHM_BIT : 0UL) |
        ((uint32_t)(cfg->tpfd & 0x0FU) << TMC5160_CHOPCONF_TPFD_SHIFT) |
        ((uint32_t)(cfg->mres & 0x0FU) << TMC5160_CHOPCONF_MRES_SHIFT) |
        (cfg->intpol ? TMC5160_CHOPCONF_INTPOL_BIT : 0UL);

    const uint32_t drv_conf =
        ((uint32_t)(cfg->bbmclks & 0x0FU) << TMC5160_DRVCONF_BBMCLKS_SHIFT) |
        ((uint32_t)(cfg->otselect & 0x03U) << TMC5160_DRVCONF_OTSELECT_SHIFT) |
        ((uint32_t)(cfg->drvstrength & 0x03U) << TMC5160_DRVCONF_DRVSTRENGTH_SHIFT) |
        ((uint32_t)(cfg->filt_isense & 0x03U) << TMC5160_DRVCONF_FILT_ISENSE_SHIFT);

    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_DRV_CONF, drv_conf, NULL);
    if (err == ESP_OK) {
        err = tmc5160_write_reg_verified(dev, TMC5160_REG_CHOPCONF, chopconf, 0xFFFFFFFFUL);
    }
    if (err == ESP_OK && cfg->thigh_rpm >= 0.0f) {
        const uint32_t thigh = (cfg->thigh_rpm > 0.0f) ? tmc5160_rpm_to_tstep(dev, cfg->thigh_rpm) : 0UL;
        err = tmc5160_write_reg(dev, TMC5160_REG_THIGH, thigh, NULL);
        if (err == ESP_OK) {
            dev->thigh = thigh;
        }
    }

    if (err == ESP_OK) {
        dev->saved_toff = toff_cfg;
        dev->chopconf = chopconf;
        dev->drv_conf = drv_conf;
        dev->chopper_cfg = *cfg;
        dev->chopper_cfg.toff = toff_cfg;
        dev->chopper_cfg.hstrt = hstrt;
        dev->chopper_cfg.hend = hend;
    }
    return err;
}

esp_err_t tmc5160_set_microsteps(tmc5160_t *dev, uint16_t microsteps, bool intpol)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    // SAFETY FIX: Changing MRES while moving causes immediate phase jump & speed surge!
    bool standstill = false;
    if (tmc5160_is_standstill(dev, &standstill) == ESP_OK && !standstill) {
        ESP_LOGW(TAG, "Refusing MRES change while motor is moving");
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t mres = 0;
    switch (microsteps) {
        case 256: mres = 0; break;
        case 128: mres = 1; break;
        case 64:  mres = 2; break;
        case 32:  mres = 3; break;
        case 16:  mres = 4; break;
        case 8:   mres = 5; break;
        case 4:   mres = 6; break;
        case 2:   mres = 7; break;
        case 1:   mres = 8; break;
        default:  return ESP_ERR_INVALID_ARG;
    }

    // Capture current physical position in degrees before changing resolution
    uint32_t raw_x = 0;
    (void)tmc5160_read_reg(dev, TMC5160_REG_XACTUAL, &raw_x, NULL);
    const float cur_deg = tmc5160_usteps_to_deg(dev, (int32_t)raw_x);

    dev->chopconf &= ~((0x0FUL << TMC5160_CHOPCONF_MRES_SHIFT) | TMC5160_CHOPCONF_INTPOL_BIT);
    dev->chopconf |= ((uint32_t)mres << TMC5160_CHOPCONF_MRES_SHIFT);
    if (intpol) {
        dev->chopconf |= TMC5160_CHOPCONF_INTPOL_BIT;
    }
    dev->chopper_cfg.mres = mres;
    dev->chopper_cfg.intpol = intpol;

    esp_err_t err = tmc5160_write_reg_verified(dev, TMC5160_REG_CHOPCONF, dev->chopconf, 0xFFFFFFFFUL);
    if (err != ESP_OK) {
        return err;
    }

    // Rescale XACTUAL/XTARGET to preserve physical angle AND recalculate ramp registers
    // so physical RPM & acceleration stay identical across MRES changes!
    const int32_t new_x = tmc5160_deg_to_usteps(dev, cur_deg);
    (void)tmc5160_write_reg(dev, TMC5160_REG_RAMPMODE, TMC5160_RAMP_HOLD, NULL);
    (void)tmc5160_write_reg(dev, TMC5160_REG_XACTUAL, (uint32_t)new_x, NULL);
    (void)tmc5160_write_reg(dev, TMC5160_REG_XTARGET, (uint32_t)new_x, NULL);
    (void)tmc5160_write_reg(dev, TMC5160_REG_RAMPMODE, (uint32_t)dev->ramp_mode, NULL);
    return tmc5160_set_ramp_phys(dev, &dev->ramp_phys);
}

esp_err_t tmc5160_set_tpfd(tmc5160_t *dev, uint8_t tpfd)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    tpfd &= 0x0FU;
    dev->chopconf = (dev->chopconf & ~(0x0FUL << TMC5160_CHOPCONF_TPFD_SHIFT)) |
                    ((uint32_t)tpfd << TMC5160_CHOPCONF_TPFD_SHIFT);
    dev->chopper_cfg.tpfd = tpfd;
    return tmc5160_write_reg_verified(dev, TMC5160_REG_CHOPCONF, dev->chopconf, 0xFFFFFFFFUL);
}

esp_err_t tmc5160_set_short_conf(tmc5160_t *dev, uint8_t s2vs_level, uint8_t s2g_level,
                                 uint8_t shortfilter, bool high_delay)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    s2vs_level = (uint8_t)clamp_u32(s2vs_level, 4U, 15U);
    s2g_level = (uint8_t)clamp_u32(s2g_level, 6U, 15U);
    shortfilter &= 0x03U;

    const uint32_t short_conf =
        ((uint32_t)s2vs_level << TMC5160_SHORT_S2VS_SHIFT) |
        ((uint32_t)s2g_level << TMC5160_SHORT_S2G_SHIFT) |
        ((uint32_t)shortfilter << TMC5160_SHORT_FILTER_SHIFT) |
        (high_delay ? TMC5160_SHORT_DELAY_BIT : 0UL);

    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_SHORT_CONF, short_conf, NULL);
    if (err == ESP_OK) {
        dev->short_conf = short_conf;
    }
    return err;
}

esp_err_t tmc5160_set_stallguard(tmc5160_t *dev, const tmc5160_stallguard_cfg_t *cfg)
{
    if (dev == NULL || !dev->initialized || cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    int8_t sgt = cfg->sgt;
    if (sgt < -64) sgt = -64;
    if (sgt > 63) sgt = 63;

    dev->coolconf &= ~((0x7FUL << TMC5160_COOLCONF_SGT_SHIFT) | TMC5160_COOLCONF_SFILT_BIT);
    dev->coolconf |= (((uint32_t)((uint8_t)sgt & 0x7FU)) << TMC5160_COOLCONF_SGT_SHIFT);
    if (cfg->filter) {
        dev->coolconf |= TMC5160_COOLCONF_SFILT_BIT;
    }

    if (cfg->stop_on_stall) {
        // Datasheet 6.3.2.1: Never combine en_softstop with sg_stop!
        dev->sw_mode |= TMC5160_SWMODE_SG_STOP;
        dev->sw_mode &= ~TMC5160_SWMODE_EN_SOFTSTOP;
    } else {
        dev->sw_mode &= ~TMC5160_SWMODE_SG_STOP;
    }

    // Conflict guard: TCOOLTHRS disables StealthChop when TSTEP <= TCOOLTHRS.
    // Clamp TCOOLTHRS <= TPWMTHRS when StealthChop is enabled so StealthChop isn't silently killed.
    uint32_t tcoolthrs = (cfg->min_rpm > 0.0f) ? tmc5160_rpm_to_tstep(dev, cfg->min_rpm) : 0UL;
    if (dev->stealth_cfg.enabled && dev->tpwmthrs > 0UL && tcoolthrs > dev->tpwmthrs) {
        ESP_LOGW(TAG, "Clamping TCOOLTHRS to TPWMTHRS (%" PRIu32 ") to avoid StealthChop conflict", dev->tpwmthrs);
        tcoolthrs = dev->tpwmthrs;
    }

    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_COOLCONF, dev->coolconf, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_TCOOLTHRS, tcoolthrs, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg_verified(dev, TMC5160_REG_SW_MODE, dev->sw_mode, 0xFFFUL);
    if (err == ESP_OK) {
        dev->tcoolthrs = tcoolthrs;
        dev->sg_cfg = *cfg;
        dev->sg_cfg.sgt = sgt;
    }
    return err;
}

esp_err_t tmc5160_set_coolstep(tmc5160_t *dev, const tmc5160_coolstep_cfg_t *cfg)
{
    if (dev == NULL || !dev->initialized || cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    dev->coolconf &= ((0x7FUL << TMC5160_COOLCONF_SGT_SHIFT) | TMC5160_COOLCONF_SFILT_BIT);
    dev->coolconf |=
        ((uint32_t)(cfg->semin & 0x0FU) << TMC5160_COOLCONF_SEMIN_SHIFT) |
        ((uint32_t)(cfg->seup & 0x03U) << TMC5160_COOLCONF_SEUP_SHIFT) |
        ((uint32_t)(cfg->semax & 0x0FU) << TMC5160_COOLCONF_SEMAX_SHIFT) |
        ((uint32_t)(cfg->sedn & 0x03U) << TMC5160_COOLCONF_SEDN_SHIFT) |
        (cfg->seimin_quarter ? TMC5160_COOLCONF_SEIMIN_BIT : 0UL);

    uint32_t tcoolthrs = (cfg->semin > 0U && cfg->min_rpm > 0.0f) ? tmc5160_rpm_to_tstep(dev, cfg->min_rpm) : 0UL;
    if (dev->stealth_cfg.enabled && dev->tpwmthrs > 0UL && tcoolthrs > dev->tpwmthrs) {
        tcoolthrs = dev->tpwmthrs;
    }
    const uint32_t thigh = (cfg->max_rpm > 0.0f) ? tmc5160_rpm_to_tstep(dev, cfg->max_rpm) : 0UL;

    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_COOLCONF, dev->coolconf, NULL);
    if (err == ESP_OK && cfg->semin > 0U) {
        err = tmc5160_write_reg(dev, TMC5160_REG_TCOOLTHRS, tcoolthrs, NULL);
        if (err == ESP_OK) dev->tcoolthrs = tcoolthrs;
    }
    if (err == ESP_OK && cfg->max_rpm > 0.0f) {
        err = tmc5160_write_reg(dev, TMC5160_REG_THIGH, thigh, NULL);
        if (err == ESP_OK) dev->thigh = thigh;
    }
    if (err == ESP_OK) {
        dev->cool_cfg = *cfg;
    }
    return err;
}

esp_err_t tmc5160_set_dcstep(tmc5160_t *dev, float min_rpm, uint16_t dc_time, uint8_t dc_sg)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    uint32_t vdcmin = (min_rpm > 0.0f) ? tmc5160_rpm_to_vreg(dev, min_rpm) : 0UL;
    vdcmin &= 0x7FFF00UL;
    const uint32_t dcctrl = ((uint32_t)(dc_time & 0x3FFU) << TMC5160_DCCTRL_DC_TIME_SHIFT) |
                            ((uint32_t)dc_sg << TMC5160_DCCTRL_DC_SG_SHIFT);

    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_DCCTRL, dcctrl, NULL);
    if (err == ESP_OK) {
        err = tmc5160_write_reg(dev, TMC5160_REG_VDCMIN, vdcmin, NULL);
    }
    return err;
}

esp_err_t tmc5160_apply_motion_preset(tmc5160_t *dev, tmc5160_preset_t preset)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    // Require standstill to safely switch chopper/StealthChop presets
    bool standstill = false;
    if (tmc5160_is_standstill(dev, &standstill) == ESP_OK && !standstill) {
        ESP_LOGW(TAG, "Refusing preset switch while motor is moving");
        return ESP_ERR_INVALID_STATE;
    }

    const uint8_t cur_mres = (uint8_t)((dev->chopconf >> TMC5160_CHOPCONF_MRES_SHIFT) & 0x0FU);
    const bool cur_intpol = (dev->chopconf & TMC5160_CHOPCONF_INTPOL_BIT) != 0U;

    // Tuned defaults for 57 (NEMA 23) low-inductance stepper at 24V
    tmc5160_chopper_cfg_t chop = {
        .toff = 4,
        .tbl = 2,          // 36 clocks (~3us)
        .hstrt = 2,        // Tighter hysteresis for low-inductance 57 motors
        .hend = 1,
        .tpfd = 4,         // Mid-range resonance dampening without high-speed distortion
        .mres = cur_mres,  // Preserve user's microstep resolution
        .intpol = cur_intpol,
        .vhighfs = false,
        .vhighchm = false,
        .thigh_rpm = 0.0f,
        .filt_isense = 2,  // 300ns filter against dual-coil cross-coupling
        .drvstrength = 2,  // Medium gate drive for TMC5160T Plus external MOSFETs
        .bbmclks = 4,
        .otselect = 0,     // 150C shutdown
    };

    tmc5160_stealth_cfg_t stealth = {
        .enabled = true,
        .switch_rpm = 40.0f,  // Low switch point avoids mid-speed (120-150 RPM) jolt!
        .autoscale = true,
        .autograd = true,
        .pwm_freq = 1,        // 35.1 kHz ultrasonic
        .pwm_reg = 4,
        .pwm_lim = 8,         // Smooth switch-back into StealthChop
        .freewheel = TMC5160_FREEWHEEL_NORMAL,
        .pwm_ofs = 30,
        .pwm_grad = 0,
    };

    tmc5160_ramp_phys_t phys = {
        .vmax_rpm = 300.0f,
        .v1_rpm = 75.0f,
        .a1_rps2 = 1.2f,
        .amax_rps2 = 2.8f,
        .dmax_rps2 = 2.8f,
        .d1_rps2 = 1.0f,
        .vstart = 10,
        .vstop = 20,
        .tzerowait = 1200,
    };

    if (preset == TMC5160_PRESET_SILENT) {
        chop.tpfd = 4;
        chop.filt_isense = 2;
        stealth.enabled = true;
        stealth.switch_rpm = 0.0f;  // Stay in StealthChop2 across entire speed range
        phys.vmax_rpm = 120.0f;
        phys.v1_rpm = 35.0f;
        phys.a1_rps2 = 0.8f;
        phys.amax_rps2 = 1.8f;
        phys.dmax_rps2 = 1.8f;
        phys.d1_rps2 = 0.7f;
    } else if (preset == TMC5160_PRESET_DYNAMIC) {
        chop.tpfd = 4;
        chop.vhighchm = true;
        chop.thigh_rpm = 400.0f;
        stealth.enabled = false;    // Pure SpreadCycle: zero mode transitions
        stealth.switch_rpm = 0.0f;
        phys.vmax_rpm = 450.0f;
        phys.v1_rpm = 120.0f;
        phys.a1_rps2 = 6.0f;
        phys.amax_rps2 = 3.5f;
        phys.dmax_rps2 = 5.0f;
        phys.d1_rps2 = 8.0f;
        phys.tzerowait = 500;
    }

    esp_err_t err = tmc5160_set_chopper(dev, &chop);
    if (err == ESP_OK) err = tmc5160_set_stealthchop(dev, &stealth);
    if (err == ESP_OK) err = tmc5160_set_ramp_phys(dev, &phys);
    return err;
}

esp_err_t tmc5160_push_all_config(tmc5160_t *dev)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    // TMCStepper-style atomic push in strict datasheet order; CHOPCONF written last!
    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_SHORT_CONF, dev->short_conf, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_DRV_CONF, dev->drv_conf, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_GLOBAL_SCALER, dev->global_scaler, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_IHOLD_IRUN, dev->ihold_irun, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_TPOWERDOWN, dev->tpowerdown, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_PWMCONF, dev->pwmconf, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_TPWMTHRS, dev->tpwmthrs, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_TCOOLTHRS, dev->tcoolthrs, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_THIGH, dev->thigh, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_COOLCONF, dev->coolconf, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg_verified(dev, TMC5160_REG_SW_MODE, dev->sw_mode, 0xFFFUL);
    if (err == ESP_OK) err = tmc5160_set_ramp_profile(dev, &dev->ramp);
    if (err == ESP_OK) err = tmc5160_write_reg_verified(dev, TMC5160_REG_GCONF, dev->gconf, 0x3FFFFUL);
    if (err == ESP_OK) err = tmc5160_write_reg_verified(dev, TMC5160_REG_CHOPCONF, dev->chopconf, 0xFFFFFFFFUL);
    return err;
}

esp_err_t tmc5160_move_to(tmc5160_t *dev, int32_t target_usteps)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    dev->vel_target_rpm = 0.0f;
    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_VMAX, dev->ramp.vmax, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg_verified(dev, TMC5160_REG_RAMPMODE, TMC5160_RAMP_POSITIONING, 0x03UL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_XTARGET, (uint32_t)target_usteps, NULL);
    if (err == ESP_OK) {
        dev->ramp_mode = TMC5160_RAMP_POSITIONING;
    }
    return err;
}

esp_err_t tmc5160_move_rel(tmc5160_t *dev, int32_t delta_usteps)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    uint32_t raw_x = 0;
    esp_err_t err = tmc5160_read_reg(dev, TMC5160_REG_XACTUAL, &raw_x, NULL);
    if (err != ESP_OK) {
        return err;
    }
    const int32_t target = (int32_t)raw_x + delta_usteps;
    return tmc5160_move_to(dev, target);
}

esp_err_t tmc5160_move_deg(tmc5160_t *dev, float deg, bool relative)
{
    const int32_t steps = tmc5160_deg_to_usteps(dev, deg);
    return relative ? tmc5160_move_rel(dev, steps) : tmc5160_move_to(dev, steps);
}

esp_err_t tmc5160_set_velocity_rpm(tmc5160_t *dev, float rpm)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (fabsf(rpm) < 0.01f) {
        return tmc5160_soft_stop(dev);
    }

    const tmc5160_ramp_mode_t mode = (rpm > 0.0f) ? TMC5160_RAMP_VELOCITY_POS : TMC5160_RAMP_VELOCITY_NEG;
    const uint32_t vreg = tmc5160_rpm_to_vreg(dev, fabsf(rpm));

    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_AMAX, dev->ramp.amax, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_VMAX, vreg, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg_verified(dev, TMC5160_REG_RAMPMODE, (uint32_t)mode, 0x03UL);
    if (err == ESP_OK) {
        dev->ramp_mode = mode;
        dev->vel_target_rpm = rpm;
    }
    return err;
}

esp_err_t tmc5160_soft_stop(tmc5160_t *dev)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    dev->vel_target_rpm = 0.0f;
    esp_err_t err = tmc5160_write_reg_verified(dev, TMC5160_REG_RAMPMODE, TMC5160_RAMP_VELOCITY_POS, 0x03UL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_VMAX, 0, NULL);
    if (err == ESP_OK) {
        dev->ramp_mode = TMC5160_RAMP_VELOCITY_POS;
    }
    return err;
}

esp_err_t tmc5160_emergency_stop(tmc5160_t *dev)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    dev->vel_target_rpm = 0.0f;
    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_RAMPMODE, TMC5160_RAMP_HOLD, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_VMAX, 0, NULL);
    if (err == ESP_OK) err = tmc5160_set_enable(dev, false);
    if (dev->cfg.en_pin >= 0) {
        (void)tmc5160_set_hw_enable(dev, false);
    }
    if (err == ESP_OK) {
        dev->ramp_mode = TMC5160_RAMP_HOLD;
    }
    return err;
}

esp_err_t tmc5160_set_zero_position(tmc5160_t *dev)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    dev->vel_target_rpm = 0.0f;
    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_RAMPMODE, TMC5160_RAMP_HOLD, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_XACTUAL, 0, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_XTARGET, 0, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_X_ENC, 0, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_RAMPMODE, TMC5160_RAMP_POSITIONING, NULL);
    if (err == ESP_OK) {
        dev->ramp_mode = TMC5160_RAMP_POSITIONING;
    }
    return err;
}

esp_err_t tmc5160_set_switches(tmc5160_t *dev, uint32_t sw_mode)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    sw_mode &= 0xFFFUL;
    if ((sw_mode & TMC5160_SWMODE_SG_STOP) && (sw_mode & TMC5160_SWMODE_EN_SOFTSTOP)) {
        sw_mode &= ~TMC5160_SWMODE_EN_SOFTSTOP;  // Datasheet 6.3.2.1 prohibition
    }
    esp_err_t err = tmc5160_write_reg_verified(dev, TMC5160_REG_SW_MODE, sw_mode, 0xFFFUL);
    if (err == ESP_OK) {
        dev->sw_mode = sw_mode;
    }
    return err;
}

esp_err_t tmc5160_set_encoder(tmc5160_t *dev, uint32_t encmode, int32_t enc_const, uint32_t enc_deviation)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_ENCMODE, encmode & 0x7FFUL, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_ENC_CONST, (uint32_t)enc_const, NULL);
    if (err == ESP_OK) err = tmc5160_write_reg(dev, TMC5160_REG_ENC_DEVIATION, enc_deviation & 0xFFFFFUL, NULL);
    return err;
}

esp_err_t tmc5160_set_x_compare(tmc5160_t *dev, int32_t x_compare)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    return tmc5160_write_reg(dev, TMC5160_REG_X_COMPARE, (uint32_t)x_compare, NULL);
}

esp_err_t tmc5160_read_telemetry(tmc5160_t *dev, tmc5160_telemetry_t *out)
{
    if (dev == NULL || !dev->initialized || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    memset(out, 0, sizeof(*out));
    uint32_t raw_rampmode = 0;
    uint32_t raw_xactual = 0;
    uint32_t raw_xtarget = 0;
    uint32_t raw_vactual = 0;
    uint32_t raw_tstep = 0;
    uint32_t raw_xenc = 0;
    uint32_t raw_mscnt = 0;
    uint32_t raw_mscuract = 0;

    esp_err_t err = tmc5160_read_reg(dev, TMC5160_REG_IOIN, &out->ioin, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_GSTAT, &out->gstat, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_DRV_STATUS, &out->drv_status, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_RAMP_STAT, &out->ramp_stat, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_RAMPMODE, &raw_rampmode, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_XACTUAL, &raw_xactual, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_XTARGET, &raw_xtarget, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_VACTUAL, &raw_vactual, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_TSTEP, &raw_tstep, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_PWM_SCALE, &out->pwm_scale, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_PWM_AUTO, &out->pwm_auto, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_MSCNT, &raw_mscnt, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_MSCURACT, &raw_mscuract, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_ENC_STATUS, &out->enc_status, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_X_ENC, &raw_xenc, &out->spi_status);
    if (err == ESP_OK) err = tmc5160_read_reg(dev, TMC5160_REG_OFFSET_READ, &out->offset_read, &out->spi_status);
    if (err != ESP_OK) {
        return err;
    }

    // Identity & pins
    out->version = (uint8_t)((out->ioin >> TMC5160_IOIN_VERSION_SHIFT) & TMC5160_IOIN_VERSION_MASK);
    out->spi_ok = (out->version == TMC5160_VERSION);
    if (!out->spi_ok) {
        dev->spi_err_count++;
    }

    // INDUSTRIAL SAFETY: Detect unexpected TMC5160 power-on/brownout reset!
    // Re-push all shadow registers safely (with TOFF=0) so chip never runs with wiped defaults.
    if (out->spi_ok && (out->gstat & TMC5160_GSTAT_RESET) != 0U) {
        dev->chip_reset_count++;
        ESP_LOGW(TAG, "TMC5160 unexpected reset detected (#%" PRIu32 ") - restoring shadow config safely!",
                 dev->chip_reset_count);
        dev->enabled = false;
        dev->chopconf &= ~0x0FUL;  // Keep bridges OFF until operator re-enables
        (void)tmc5160_write_reg(dev, TMC5160_REG_GSTAT, TMC5160_GSTAT_RESET, NULL);
        (void)tmc5160_push_all_config(dev);
    }

    out->drv_enn_high = (out->ioin & TMC5160_IOIN_DRV_ENN) != 0U;
    out->sd_mode_pin = (out->ioin & TMC5160_IOIN_SD_MODE) != 0U;
    out->refl_pin = (out->ioin & TMC5160_IOIN_REFL_STEP) != 0U;
    out->refr_pin = (out->ioin & TMC5160_IOIN_REFR_DIR) != 0U;

    // Motion
    out->ramp_mode = (tmc5160_ramp_mode_t)(raw_rampmode & 0x03U);
    out->xactual = (int32_t)raw_xactual;
    out->xtarget = (int32_t)raw_xtarget;
    out->vactual = sign_extend(raw_vactual & 0xFFFFFFUL, 24U);
    out->pos_deg = tmc5160_usteps_to_deg(dev, out->xactual);
    out->target_deg = tmc5160_usteps_to_deg(dev, out->xtarget);
    out->vel_rpm = tmc5160_vreg_to_rpm(dev, out->vactual);
    out->tstep = raw_tstep & 0xFFFFFUL;
    out->x_enc = (int32_t)raw_xenc;
    out->mscnt = (uint16_t)(raw_mscnt & 0x3FFU);
    out->cur_b = (int16_t)sign_extend(raw_mscuract & 0x1FFUL, 9U);
    out->cur_a = (int16_t)sign_extend((raw_mscuract >> 16) & 0x1FFUL, 9U);

    // Flags
    out->standstill = (out->drv_status & TMC5160_DRVSTAT_STST) != 0U;
    out->vzero = (out->ramp_stat & TMC5160_RAMPSTAT_VZERO) != 0U;
    out->velocity_reached = (out->ramp_stat & TMC5160_RAMPSTAT_VEL_REACHED) != 0U;
    out->position_reached = (out->ramp_stat & TMC5160_RAMPSTAT_POS_REACHED) != 0U;
    out->tzerowait_active = (out->ramp_stat & TMC5160_RAMPSTAT_TZEROWAIT_ACTIVE) != 0U;
    out->second_move = (out->ramp_stat & TMC5160_RAMPSTAT_SECOND_MOVE) != 0U;
    out->stealth_active = (out->drv_status & TMC5160_DRVSTAT_STEALTH) != 0U;
    out->fullstep_active = (out->drv_status & TMC5160_DRVSTAT_FSACTIVE) != 0U;

    // Current & StealthChop readbacks
    out->cs_actual = (uint8_t)((out->drv_status >> TMC5160_DRVSTAT_CS_ACTUAL_SHIFT) &
                               TMC5160_DRVSTAT_CS_ACTUAL_MASK);
    out->actual_rms_ma = (dev->enabled && !out->drv_enn_high)
                             ? calc_rms_ma_from_cs(dev, dev->global_scaler, out->cs_actual)
                             : 0U;
    out->pwm_scale_sum = (uint8_t)(out->pwm_scale & 0xFFU);
    out->pwm_scale_auto = (int16_t)sign_extend((out->pwm_scale >> 16) & 0x1FFUL, 9U);
    out->pwm_ofs_auto = (uint8_t)(out->pwm_auto & 0xFFU);
    out->pwm_grad_auto = (uint8_t)((out->pwm_auto >> 16) & 0xFFU);

    // Load & faults
    out->sg_result = (uint16_t)(out->drv_status & TMC5160_DRVSTAT_SG_RESULT_MASK);
    out->stall_detected = ((out->drv_status & TMC5160_DRVSTAT_STALLGUARD) != 0U) ||
                          ((out->ramp_stat & TMC5160_RAMPSTAT_EVENT_STOP_SG) != 0U);
    out->reset_occurred = (out->gstat & TMC5160_GSTAT_RESET) != 0U;
    out->drv_err = (out->gstat & TMC5160_GSTAT_DRV_ERR) != 0U;
    out->uv_cp = (out->gstat & TMC5160_GSTAT_UV_CP) != 0U;
    out->overtemp_shutdown = (out->drv_status & TMC5160_DRVSTAT_OT) != 0U;
    out->overtemp_prewarn = (out->drv_status & TMC5160_DRVSTAT_OTPW) != 0U;
    out->short_gnd_a = (out->drv_status & TMC5160_DRVSTAT_S2GA) != 0U;
    out->short_gnd_b = (out->drv_status & TMC5160_DRVSTAT_S2GB) != 0U;
    out->short_vs_a = (out->drv_status & TMC5160_DRVSTAT_S2VSA) != 0U;
    out->short_vs_b = (out->drv_status & TMC5160_DRVSTAT_S2VSB) != 0U;
    out->open_load_a = (out->drv_status & TMC5160_DRVSTAT_OLA) != 0U;
    out->open_load_b = (out->drv_status & TMC5160_DRVSTAT_OLB) != 0U;
    out->enc_deviation_warn = (out->enc_status & TMC5160_ENCSTAT_DEVIATION_WARN) != 0U;

    out->any_fault = out->drv_err || out->uv_cp || out->overtemp_shutdown ||
                     out->short_gnd_a || out->short_gnd_b ||
                     out->short_vs_a || out->short_vs_b ||
                     out->stall_detected || out->enc_deviation_warn;
    out->spi_err_count = dev->spi_err_count;
    out->chip_reset_count = dev->chip_reset_count;
    return ESP_OK;
}

esp_err_t tmc5160_clear_faults(tmc5160_t *dev)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    uint32_t drv_status = 0;
    (void)tmc5160_read_reg(dev, TMC5160_REG_DRV_STATUS, &drv_status, NULL);
    const bool had_short = (drv_status & (TMC5160_DRVSTAT_S2GA | TMC5160_DRVSTAT_S2GB |
                                          TMC5160_DRVSTAT_S2VSA | TMC5160_DRVSTAT_S2VSB)) != 0U;
    if (had_short && dev->enabled) {
        (void)tmc5160_set_enable(dev, false);
        vTaskDelay(pdMS_TO_TICKS(5));
        (void)tmc5160_set_enable(dev, true);
    }

    esp_err_t err = tmc5160_write_reg(dev, TMC5160_REG_GSTAT, TMC5160_GSTAT_ALL_MASK, NULL);
    if (err == ESP_OK) {
        err = tmc5160_write_reg(dev, TMC5160_REG_RAMP_STAT, TMC5160_RAMPSTAT_CLEAR_MASK, NULL);
    }
    if (err == ESP_OK) {
        err = tmc5160_write_reg(dev, TMC5160_REG_ENC_STATUS,
                                TMC5160_ENCSTAT_N_EVENT | TMC5160_ENCSTAT_DEVIATION_WARN, NULL);
    }
    return err;
}

esp_err_t tmc5160_device_init(tmc5160_t *dev, const tmc5160_config_t *cfg)
{
    if (dev == NULL || cfg == NULL || !s_bus_initialized) {
        return ESP_ERR_INVALID_ARG;
    }

    memset(dev, 0, sizeof(*dev));
    dev->cfg = *cfg;
    if (dev->cfg.spi_clock_hz == 0U) dev->cfg.spi_clock_hz = TMC5160_DEFAULT_SPI_HZ;
    if (dev->cfg.rsense_ohm <= 0.001f) dev->cfg.rsense_ohm = BOARD_TMC5160_RSENSE_OHM;
    if (dev->cfg.fclk_hz == 0U) dev->cfg.fclk_hz = BOARD_TMC5160_FCLK_HZ;
    if (dev->cfg.fullsteps_per_rev == 0U) dev->cfg.fullsteps_per_rev = 200U;

    if (dev->cfg.en_pin >= 0) {
        gpio_set_level((gpio_num_t)dev->cfg.en_pin, 1);
        const gpio_config_t en_cfg = {
            .pin_bit_mask = 1ULL << dev->cfg.en_pin,
            .mode = GPIO_MODE_OUTPUT,
        };
        esp_err_t gpio_err = gpio_config(&en_cfg);
        if (gpio_err != ESP_OK) {
            return gpio_err;
        }
    }

    const spi_device_interface_config_t dev_cfg = {
        .mode = 3,
        .clock_speed_hz = (int)dev->cfg.spi_clock_hz,
        .spics_io_num = dev->cfg.cs_pin,
        .cs_ena_posttrans = 1,
        .queue_size = 1,
    };
    esp_err_t err = spi_bus_add_device(SPI2_HOST, &dev_cfg, &dev->spi);
    if (err != ESP_OK) {
        return err;
    }

    dev->initialized = true;
    dev->enabled = false;
    dev->hw_enabled = false;
    dev->motor_size_mm = 57;
    strncpy(dev->motor_preset_id, "57x76", sizeof(dev->motor_preset_id) - 1U);
    dev->saved_toff = 4;
    dev->gconf = TMC5160_GCONF_MULTISTEP_FILT | TMC5160_GCONF_EN_PWM_MODE;
    dev->chopconf = TMC5160_CHOPCONF_INTPOL_BIT;  // MRES=0 (256 usteps), TOFF=0 (disabled)

    uint32_t ioin = 0;
    uint8_t status = 0;
    err = tmc5160_read_reg(dev, TMC5160_REG_IOIN, &ioin, &status);
    if (err != ESP_OK) {
        return err;
    }
    const uint8_t version = (uint8_t)((ioin >> TMC5160_IOIN_VERSION_SHIFT) & 0xFFU);
    if (version != TMC5160_VERSION) {
        ESP_LOGW(TAG, "CS=%d unexpected IOIN=0x%08" PRIX32 " VERSION=0x%02X (expected 0x30)",
                 dev->cfg.cs_pin, ioin, (unsigned)version);
    } else {
        ESP_LOGI(TAG, "CS=%d TMC5160 detected: IOIN=0x%08" PRIX32 " VERSION=0x%02X DRV_ENN=%d SD_MODE=%d",
                 dev->cfg.cs_pin, ioin, (unsigned)version,
                 (int)((ioin & TMC5160_IOIN_DRV_ENN) != 0U),
                 (int)((ioin & TMC5160_IOIN_SD_MODE) != 0U));
    }

    // Clear boot reset flag first, then apply safe industrial defaults
    (void)tmc5160_clear_faults(dev);
    (void)tmc5160_set_short_conf(dev, 6, 6, 1, false);
    (void)tmc5160_set_current_ma(dev, 1200, 500, 8, 10);
    (void)tmc5160_apply_motion_preset(dev, TMC5160_PRESET_SMOOTH);
    (void)tmc5160_set_zero_position(dev);
    return ESP_OK;
}
