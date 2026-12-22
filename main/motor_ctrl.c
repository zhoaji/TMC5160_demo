#include "motor_ctrl.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board_def.h"
#include "tmc5160_autotune.h"

static tmc5160_t *s_motors[BOARD_MAX_MOTORS];
static int s_active_ch = 0;
static uint32_t s_stream_period_ms = 0;

static const char *ramp_mode_str(tmc5160_ramp_mode_t mode)
{
    switch (mode) {
        case TMC5160_RAMP_POSITIONING:  return "pos";
        case TMC5160_RAMP_VELOCITY_POS: return "vel+";
        case TMC5160_RAMP_VELOCITY_NEG: return "vel-";
        case TMC5160_RAMP_HOLD:         return "hold";
        default:                        return "unknown";
    }
}

esp_err_t motor_ctrl_init(void)
{
    memset(s_motors, 0, sizeof(s_motors));
    s_active_ch = 0;
    s_stream_period_ms = 0;
    return ESP_OK;
}

esp_err_t motor_ctrl_register(int ch, tmc5160_t *dev)
{
    if (ch < 0 || ch >= BOARD_MAX_MOTORS || dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    s_motors[ch] = dev;
    return ESP_OK;
}

tmc5160_t *motor_ctrl_get_device(int ch)
{
    if (ch < 0 || ch >= BOARD_MAX_MOTORS) {
        return NULL;
    }
    return s_motors[ch];
}

int motor_ctrl_get_active_channel(void)
{
    return s_active_ch;
}

void motor_ctrl_set_stream_period_ms(uint32_t period_ms)
{
    if (period_ms > 0U && period_ms < 50U) {
        period_ms = 50U;
    }
    s_stream_period_ms = period_ms;
}

uint32_t motor_ctrl_get_stream_period_ms(void)
{
    return s_stream_period_ms;
}

esp_err_t motor_ctrl_format_telemetry_json(int ch, char *buf, size_t buf_len)
{
    tmc5160_t *dev = motor_ctrl_get_device(ch);
    if (dev == NULL || buf == NULL || buf_len == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    tmc5160_telemetry_t t;
    esp_err_t err = tmc5160_read_telemetry(dev, &t);
    if (err != ESP_OK) {
        snprintf(buf, buf_len, "{\"ok\":false,\"ch\":%d,\"err\":\"%s\"}", ch, esp_err_to_name(err));
        return err;
    }

    const uint16_t msteps = tmc5160_get_microsteps(dev);
    const bool intpol = (dev->chopconf & TMC5160_CHOPCONF_INTPOL_BIT) != 0U;

    snprintf(buf, buf_len,
             "{\"type\":\"telemetry\",\"ch\":%d,\"spi_ok\":%s,\"ver\":\"0x%02X\","
             "\"en\":%s,\"hw_en\":%s,\"en_pin\":%d,\"drv_enn_high\":%s,\"sd_mode\":%s,"
             "\"msteps\":%u,\"intpol\":%s,"
             "\"mode\":\"%s\",\"xactual\":%" PRId32 ",\"xtarget\":%" PRId32 ","
             "\"pos_deg\":%.2f,\"target_deg\":%.2f,\"vel_rpm\":%.2f,\"tstep\":%" PRIu32 ","
             "\"x_enc\":%" PRId32 ",\"mscnt\":%u,\"cur_a\":%d,\"cur_b\":%d,"
             "\"stst\":%s,\"vzero\":%s,\"pos_ok\":%s,\"vel_ok\":%s,"
             "\"stealth\":%s,\"fs\":%s,\"cs\":%u,\"rms_ma\":%" PRIu32 ","
             "\"run_ma\":%" PRIu32 ",\"hold_ma\":%" PRIu32 ","
             "\"pwm_sum\":%u,\"pwm_auto\":%d,\"ofs_auto\":%u,\"grad_auto\":%u,"
             "\"sg\":%u,\"fault\":%s,\"spi_err\":%" PRIu32 ",\"resets\":%" PRIu32 ","
             "\"flags\":{\"reset\":%s,\"drv_err\":%s,\"uv_cp\":%s,\"ot\":%s,\"otpw\":%s,"
             "\"s2ga\":%s,\"s2gb\":%s,\"s2vsa\":%s,\"s2vsb\":%s,\"ola\":%s,\"olb\":%s,"
             "\"stall\":%s,\"enc_dev\":%s}}",
             ch, t.spi_ok ? "true" : "false", (unsigned)t.version,
             dev->enabled ? "true" : "false",
             dev->hw_enabled ? "true" : "false",
             dev->cfg.en_pin,
             t.drv_enn_high ? "true" : "false",
             t.sd_mode_pin ? "true" : "false",
             (unsigned)msteps, intpol ? "true" : "false",
             ramp_mode_str(t.ramp_mode), t.xactual, t.xtarget,
             t.pos_deg, t.target_deg, t.vel_rpm, t.tstep,
             t.x_enc, (unsigned)t.mscnt, (int)t.cur_a, (int)t.cur_b,
             t.standstill ? "true" : "false",
             t.vzero ? "true" : "false",
             t.position_reached ? "true" : "false",
             t.velocity_reached ? "true" : "false",
             t.stealth_active ? "true" : "false",
             t.fullstep_active ? "true" : "false",
             (unsigned)t.cs_actual, t.actual_rms_ma,
             dev->run_current_ma, dev->hold_current_ma,
             (unsigned)t.pwm_scale_sum, (int)t.pwm_scale_auto,
             (unsigned)t.pwm_ofs_auto, (unsigned)t.pwm_grad_auto,
             (unsigned)t.sg_result,
             t.any_fault ? "true" : "false",
             t.spi_err_count, t.chip_reset_count,
             t.reset_occurred ? "true" : "false",
             t.drv_err ? "true" : "false",
             t.uv_cp ? "true" : "false",
             t.overtemp_shutdown ? "true" : "false",
             t.overtemp_prewarn ? "true" : "false",
             t.short_gnd_a ? "true" : "false",
             t.short_gnd_b ? "true" : "false",
             t.short_vs_a ? "true" : "false",
             t.short_vs_b ? "true" : "false",
             t.open_load_a ? "true" : "false",
             t.open_load_b ? "true" : "false",
             t.stall_detected ? "true" : "false",
             t.enc_deviation_warn ? "true" : "false");
    return ESP_OK;
}

esp_err_t motor_ctrl_format_config_json(int ch, char *buf, size_t buf_len)
{
    tmc5160_t *dev = motor_ctrl_get_device(ch);
    if (dev == NULL || buf == NULL || buf_len == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    const uint8_t iholddelay = (uint8_t)((dev->ihold_irun >> TMC5160_IHOLDDELAY_SHIFT) & 0x0FU);
    const bool dir_inv = (dev->gconf & TMC5160_GCONF_SHAFT) != 0U;

    snprintf(buf, buf_len,
             "{\"type\":\"config\",\"ch\":%d,\"en\":%s,\"hw_en\":%s,\"dir\":%s,"
             "\"size_mm\":%u,\"motor_id\":\"%s\","
             "\"run_ma\":%" PRIu32 ",\"hold_ma\":%" PRIu32 ",\"iholddelay\":%u,"
             "\"msteps\":%u,\"intpol\":%s,"
             "\"stealth\":%s,\"stealth_rpm\":%.1f,\"pwm_freq\":%u,\"freewheel\":%u,"
             "\"tpfd\":%u,\"toff\":%u,\"tbl\":%u,\"hstrt\":%u,\"hend\":%u,"
             "\"filt_isense\":%u,\"drvstrength\":%u,"
             "\"vmax_rpm\":%.1f,\"v1_rpm\":%.1f,\"a1\":%.2f,\"amax\":%.2f,"
             "\"dmax\":%.2f,\"d1\":%.2f,"
             "\"sg_stop\":%s,\"sgt\":%d,\"sg_rpm\":%.1f,\"sg_filt\":%s,"
             "\"semin\":%u,\"semax\":%u,\"cool_rpm\":%.1f}",
             ch, dev->enabled ? "true" : "false", dev->hw_enabled ? "true" : "false",
             dir_inv ? "true" : "false",
             (unsigned)(dev->motor_size_mm > 0U ? dev->motor_size_mm : 57U),
             dev->motor_preset_id[0] ? dev->motor_preset_id : "57x76",
             dev->target_run_ma, dev->target_hold_ma, (unsigned)iholddelay,
             (unsigned)tmc5160_get_microsteps(dev),
             dev->chopper_cfg.intpol ? "true" : "false",
             dev->stealth_cfg.enabled ? "true" : "false",
             dev->stealth_cfg.switch_rpm,
             (unsigned)dev->stealth_cfg.pwm_freq,
             (unsigned)dev->stealth_cfg.freewheel,
             (unsigned)dev->chopper_cfg.tpfd,
             (unsigned)dev->chopper_cfg.toff,
             (unsigned)dev->chopper_cfg.tbl,
             (unsigned)dev->chopper_cfg.hstrt,
             (unsigned)dev->chopper_cfg.hend,
             (unsigned)dev->chopper_cfg.filt_isense,
             (unsigned)dev->chopper_cfg.drvstrength,
             dev->ramp_phys.vmax_rpm, dev->ramp_phys.v1_rpm,
             dev->ramp_phys.a1_rps2, dev->ramp_phys.amax_rps2,
             dev->ramp_phys.dmax_rps2, dev->ramp_phys.d1_rps2,
             dev->sg_cfg.stop_on_stall ? "true" : "false",
             (int)dev->sg_cfg.sgt, dev->sg_cfg.min_rpm,
             dev->sg_cfg.filter ? "true" : "false",
             (unsigned)dev->cool_cfg.semin, (unsigned)dev->cool_cfg.semax,
             dev->cool_cfg.min_rpm);
    return ESP_OK;
}

static int tokenize(char *buf, char *argv[], int max_args)
{
    int argc = 0;
    char *p = buf;
    while (*p != '\0' && argc < max_args) {
        while (*p != '\0' && isspace((unsigned char)*p)) {
            ++p;
        }
        if (*p == '\0') {
            break;
        }
        argv[argc++] = p;
        while (*p != '\0' && !isspace((unsigned char)*p)) {
            ++p;
        }
        if (*p != '\0') {
            *p++ = '\0';
        }
    }
    return argc;
}

esp_err_t motor_ctrl_execute_command(const char *line, char *resp, size_t resp_len)
{
    if (line == NULL || resp == NULL || resp_len == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    char copy[256];
    strncpy(copy, line, sizeof(copy) - 1U);
    copy[sizeof(copy) - 1U] = '\0';

    char *argv[20];
    int argc = tokenize(copy, argv, 20);
    if (argc == 0) {
        resp[0] = '\0';
        return ESP_OK;
    }

    // Optional leading channel selector: "ch <n> <cmd> ..."
    int ch = s_active_ch;
    int arg_off = 0;
    if (strcmp(argv[0], "ch") == 0 && argc >= 3) {
        ch = (int)strtol(argv[1], NULL, 10);
        arg_off = 2;
        argc -= 2;
    }
    char **args = &argv[arg_off];
    const char *cmd = args[0];

    if (strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
        snprintf(resp, resp_len,
                 "Commands (prefix 'ch <0..4>' optional):\n"
                 "  status | telemetry                 - Full JSON status & diagnostics\n"
                 "  faults | clear                     - Inspect or clear latched faults\n"
                 "  select <ch>                        - Set active motor channel\n"
                 "  hw_en <0|1> | enable <0|1>         - Hardware EN GPIO / Software TOFF enable\n"
                 "  dir <0|1>                          - Invert shaft direction\n"
                 "  current <run_mA> [hold_mA] [dly]   - Set RMS current (22mOhm auto GS+CS)\n"
                 "  preset <smooth|silent|dynamic>     - SixPoint + StealthChop2 + TPFD presets\n"
                 "  autotune list                      - List built-in 28/35/42/57/86 motor models\n"
                 "  autotune preset <id> [V] [goal]    - AutoTune by model (e.g. 28x32, 28x45, 42x48, 57x82)\n"
                 "  autotune <R> <L_mH> <T_Nm> <Imax> <Irun> <Ihold> <V> <silent|auto|perf> [size_mm] [id]\n"
                 "  at1 | at2                          - Standstill AT#1 / Active ±360° AT#1+AT#2 tune\n"
                 "  ramp <vmax_rpm> <a1> <v1> <amax> <dmax> <d1> [vstart] [vstop] [tz]\n"
                 "  stealth <0|1> [sw_rpm] [freq] [fw] - StealthChop2 & freewheel config\n"
                 "  at1                                - Run StealthChop2 AT#1 auto-tune\n"
                 "  mres <256|128|64|32|16|8|4|2|1> [intpol 0|1] - Microstep resolution\n"
                 "  tpfd <0..15>                       - Mid-range resonance dampening\n"
                 "  chopper <toff> <tbl> <hstrt> <hend> <tpfd> [filt] [drvstr]\n"
                 "  sg <stop 0|1> <sgt -64..63> <min_rpm> [filt 0|1]\n"
                 "  coolstep <semin> <semax> <min_rpm> [quarter 0|1]\n"
                 "  dcstep <min_rpm> <dc_time> <dc_sg>\n"
                 "  move <usteps> | moverel <delta>    - Positioning mode (256 ustep/FS)\n"
                 "  deg <angle> | degrel <delta_deg>   - Positioning in degrees\n"
                 "  vel <rpm> | stop | estop | zero    - Velocity / soft stop / estop / zero\n"
                 "  sw <hex> | enc <hex_m> <c> <dev>   - Switches / ABN encoder\n"
                 "  reg r <hex_addr> | reg w <hex_addr> <val>\n"
                 "  stream <period_ms>                 - Periodic JSON telemetry (0=off)");
        return ESP_OK;
    }

    if (strcmp(cmd, "select") == 0 && argc >= 2) {
        int new_ch = (int)strtol(args[1], NULL, 10);
        if (motor_ctrl_get_device(new_ch) == NULL) {
            snprintf(resp, resp_len, "{\"ok\":false,\"err\":\"channel %d not registered\"}", new_ch);
            return ESP_ERR_INVALID_ARG;
        }
        s_active_ch = new_ch;
        snprintf(resp, resp_len, "{\"ok\":true,\"active_ch\":%d}", s_active_ch);
        return ESP_OK;
    }

    if (strcmp(cmd, "stream") == 0 && argc >= 2) {
        uint32_t ms = (uint32_t)strtoul(args[1], NULL, 10);
        motor_ctrl_set_stream_period_ms(ms);
        snprintf(resp, resp_len, "{\"ok\":true,\"stream_ms\":%" PRIu32 "}",
                 motor_ctrl_get_stream_period_ms());
        return ESP_OK;
    }

    tmc5160_t *dev = motor_ctrl_get_device(ch);
    if (dev == NULL) {
        snprintf(resp, resp_len, "{\"ok\":false,\"err\":\"invalid channel %d\"}", ch);
        return ESP_ERR_INVALID_ARG;
    }

    if (strcmp(cmd, "status") == 0 || strcmp(cmd, "telemetry") == 0) {
        return motor_ctrl_format_telemetry_json(ch, resp, resp_len);
    }

    if (strcmp(cmd, "config") == 0) {
        return motor_ctrl_format_config_json(ch, resp, resp_len);
    }

    if (strcmp(cmd, "faults") == 0) {
        tmc5160_telemetry_t t;
        esp_err_t err = tmc5160_read_telemetry(dev, &t);
        if (err != ESP_OK) {
            snprintf(resp, resp_len, "{\"ok\":false,\"err\":\"%s\"}", esp_err_to_name(err));
            return err;
        }
        snprintf(resp, resp_len,
                 "{\"ok\":true,\"ch\":%d,\"any_fault\":%s,\"drv_enn_high\":%s,"
                 "\"gstat\":\"0x%02" PRIX32 "\",\"drv_status\":\"0x%08" PRIX32 "\","
                 "\"ramp_stat\":\"0x%04" PRIX32 "\",\"reset\":%s,\"drv_err\":%s,"
                 "\"uv_cp\":%s,\"ot\":%s,\"otpw\":%s,\"s2ga\":%s,\"s2gb\":%s,"
                 "\"s2vsa\":%s,\"s2vsb\":%s,\"ola\":%s,\"olb\":%s,\"stall\":%s}",
                 ch, t.any_fault ? "true" : "false", t.drv_enn_high ? "true" : "false",
                 t.gstat, t.drv_status, t.ramp_stat,
                 t.reset_occurred ? "true" : "false", t.drv_err ? "true" : "false",
                 t.uv_cp ? "true" : "false", t.overtemp_shutdown ? "true" : "false",
                 t.overtemp_prewarn ? "true" : "false",
                 t.short_gnd_a ? "true" : "false", t.short_gnd_b ? "true" : "false",
                 t.short_vs_a ? "true" : "false", t.short_vs_b ? "true" : "false",
                 t.open_load_a ? "true" : "false", t.open_load_b ? "true" : "false",
                 t.stall_detected ? "true" : "false");
        return ESP_OK;
    }

    if (strcmp(cmd, "clear") == 0) {
        esp_err_t err = tmc5160_clear_faults(dev);
        snprintf(resp, resp_len, "{\"ok\":%s,\"cmd\":\"clear\"}", err == ESP_OK ? "true" : "false");
        return err;
    }

    if ((strcmp(cmd, "hw_en") == 0 || strcmp(cmd, "enpin") == 0) && argc >= 2) {
        bool en = (strtol(args[1], NULL, 10) != 0);
        esp_err_t err = tmc5160_set_hw_enable(dev, en);
        uint32_t ioin = 0;
        (void)tmc5160_read_reg(dev, TMC5160_REG_IOIN, &ioin, NULL);
        bool drv_enn_high = (ioin & TMC5160_IOIN_DRV_ENN) != 0U;
        snprintf(resp, resp_len,
                 "{\"ok\":%s,\"hw_en\":%s,\"en_pin\":%d,\"drv_enn_high\":%s}",
                 err == ESP_OK ? "true" : "false",
                 dev->hw_enabled ? "true" : "false",
                 dev->cfg.en_pin,
                 drv_enn_high ? "true" : "false");
        return err;
    }

    if (strcmp(cmd, "enable") == 0 && argc >= 2) {
        bool en = (strtol(args[1], NULL, 10) != 0);
        esp_err_t err = tmc5160_set_enable(dev, en);
        uint32_t ioin = 0;
        (void)tmc5160_read_reg(dev, TMC5160_REG_IOIN, &ioin, NULL);
        bool drv_enn_high = (ioin & TMC5160_IOIN_DRV_ENN) != 0U;
        if (err == ESP_OK && en && drv_enn_high) {
            snprintf(resp, resp_len,
                     "{\"ok\":true,\"en\":true,\"warn\":\"P4-6 DRV_ENN is HIGH; enable hw_en 1 (GPIO%d -> P4-6)\"}",
                     dev->cfg.en_pin);
        } else {
            snprintf(resp, resp_len, "{\"ok\":%s,\"en\":%s}",
                     err == ESP_OK ? "true" : "false", en ? "true" : "false");
        }
        return err;
    }

    if (strcmp(cmd, "dir") == 0 && argc >= 2) {
        bool inv = (strtol(args[1], NULL, 10) != 0);
        esp_err_t err = tmc5160_set_direction_invert(dev, inv);
        if (err == ESP_ERR_INVALID_STATE) {
            snprintf(resp, resp_len, "{\"ok\":false,\"warn\":\"请先停止电机再切换旋转方向\"}");
            return err;
        }
        snprintf(resp, resp_len, "{\"ok\":%s,\"invert\":%s}",
                 err == ESP_OK ? "true" : "false", inv ? "true" : "false");
        return err;
    }

    if (strcmp(cmd, "current") == 0 && argc >= 2) {
        uint32_t run_ma = (uint32_t)strtoul(args[1], NULL, 10);
        uint32_t hold_ma = (argc >= 3) ? (uint32_t)strtoul(args[2], NULL, 10) : (run_ma / 2U);
        uint8_t dly = (argc >= 4) ? (uint8_t)strtoul(args[3], NULL, 10) : 6U;
        uint8_t tpd = (argc >= 5) ? (uint8_t)strtoul(args[4], NULL, 10) : 10U;
        esp_err_t err = tmc5160_set_current_ma(dev, run_ma, hold_ma, dly, tpd);
        snprintf(resp, resp_len,
                 "{\"ok\":%s,\"run_ma\":%" PRIu32 ",\"hold_ma\":%" PRIu32 ",\"gs\":%u}",
                 err == ESP_OK ? "true" : "false",
                 dev->run_current_ma, dev->hold_current_ma,
                 (unsigned)(dev->global_scaler == 0U ? 256U : dev->global_scaler));
        return err;
    }

    if (strcmp(cmd, "preset") == 0 && argc >= 2) {
        tmc5160_preset_t p = TMC5160_PRESET_SMOOTH;
        if (strcmp(args[1], "silent") == 0) {
            p = TMC5160_PRESET_SILENT;
        } else if (strcmp(args[1], "dynamic") == 0) {
            p = TMC5160_PRESET_DYNAMIC;
        } else if (strcmp(args[1], "smooth") != 0) {
            snprintf(resp, resp_len, "{\"ok\":false,\"err\":\"use smooth|silent|dynamic\"}");
            return ESP_ERR_INVALID_ARG;
        }
        esp_err_t err = tmc5160_apply_motion_preset(dev, p);
        if (err == ESP_ERR_INVALID_STATE) {
            snprintf(resp, resp_len, "{\"ok\":false,\"warn\":\"请先停止电机再切换驱动预设\"}");
            return err;
        }
        snprintf(resp, resp_len, "{\"ok\":%s,\"preset\":\"%s\"}",
                 err == ESP_OK ? "true" : "false", args[1]);
        return err;
    }

    if (strcmp(cmd, "autotune") == 0 && argc >= 2) {
        if (strcmp(args[1], "list") == 0) {
            size_t count = 0;
            const tmc5160_motor_preset_t *list = tmc5160_autotune_get_presets(&count);
            size_t off = (size_t)snprintf(resp, resp_len, "Built-in motor presets (%u):\n", (unsigned)count);
            for (size_t i = 0; i < count && off + 80U < resp_len; ++i) {
                off += (size_t)snprintf(resp + off, resp_len - off,
                                        "  %-7s [%2umm] R=%.2f L=%.1fmH T=%.3fNm Irated=%.2fA Irun=%.2fA\n",
                                        list[i].id, (unsigned)list[i].size_mm, list[i].resistance_ohm,
                                        list[i].inductance_mh, list[i].holding_torque_nm,
                                        list[i].rated_current_a, list[i].default_run_a);
            }
            return ESP_OK;
        }

        if (strcmp(args[1], "preset") == 0 && argc >= 3) {
            const float volts = (argc >= 4) ? strtof(args[3], NULL) : 24.0f;
            tmc5160_tune_goal_t goal = TMC5160_TUNE_AUTOSWITCH;
            if (argc >= 5) {
                if (strcmp(args[4], "silent") == 0) goal = TMC5160_TUNE_SILENT;
                else if (strcmp(args[4], "perf") == 0 || strcmp(args[4], "performance") == 0) {
                    goal = TMC5160_TUNE_PERFORMANCE;
                }
            }
            tmc5160_autotune_result_t res;
            esp_err_t err = tmc5160_autotune_apply_preset(dev, args[2], volts, goal, &res);
            if (err == ESP_ERR_NOT_FOUND) {
                snprintf(resp, resp_len, "{\"ok\":false,\"warn\":\"未找到电机型号 '%s'，输入 autotune list 查看支持列表\"}", args[2]);
                return err;
            }
            if (err == ESP_ERR_INVALID_STATE) {
                snprintf(resp, resp_len, "{\"ok\":false,\"warn\":\"请先停止电机再执行电机型号自整定\"}");
                return err;
            }
            if (err != ESP_OK) {
                snprintf(resp, resp_len, "{\"ok\":false,\"warn\":\"电机预设自整定失败\"}");
                return err;
            }
            snprintf(resp, resp_len,
                     "{\"type\":\"autotune\",\"ok\":true,\"size_mm\":%u,\"motor_id\":\"%s\","
                     "\"run_ma\":%u,\"hold_ma\":%u,\"clamped\":%s,\"at1\":%s,"
                     "\"tbl\":%u,\"toff\":%u,\"hstrt\":%u,\"hend\":%u,\"tpfd\":%u,"
                     "\"pwm_freq\":%u,\"pwm_ofs\":%u,\"pwm_grad\":%u,"
                     "\"ofs_auto\":%u,\"grad_auto\":%u,"
                     "\"max_pwm_rpm\":%.1f,\"switch_rpm\":%.1f,\"cbemf\":%.3f}",
                     (unsigned)res.size_mm, dev->motor_preset_id,
                     (unsigned)(res.applied_run_a * 1000.0f + 0.5f),
                     (unsigned)(res.applied_hold_a * 1000.0f + 0.5f),
                     res.current_clamped ? "true" : "false",
                     res.at1_executed ? "true" : "false",
                     (unsigned)res.tbl, (unsigned)res.toff, (unsigned)res.hstrt, (unsigned)res.hend,
                     (unsigned)res.tpfd, (unsigned)res.pwm_freq, (unsigned)res.pwm_ofs, (unsigned)res.pwm_grad,
                     (unsigned)res.pwm_ofs_auto, (unsigned)res.pwm_grad_auto,
                     res.max_pwm_rpm, res.switch_rpm, res.cbemf);
            return ESP_OK;
        }
    }

    if (strcmp(cmd, "autotune") == 0 && argc >= 9) {
        tmc5160_tune_goal_t goal = TMC5160_TUNE_AUTOSWITCH;
        if (strcmp(args[8], "silent") == 0) {
            goal = TMC5160_TUNE_SILENT;
        } else if (strcmp(args[8], "perf") == 0 || strcmp(args[8], "performance") == 0) {
            goal = TMC5160_TUNE_PERFORMANCE;
        }
        uint8_t size_mm = dev->motor_size_mm;
        if (argc >= 10) {
            const long v = strtol(args[9], NULL, 10);
            if (v >= 20 && v <= 110) {
                size_mm = (uint8_t)v;
            }
        }
        const char *preset_id = (argc >= 11) ? args[10] : "custom";
        const bool apply_ramp = (argc >= 12) ? (strtol(args[11], NULL, 10) != 0) : false;

        const tmc5160_motor_spec_t spec = {
            .size_mm = size_mm,
            .fullsteps = 200,
            .resistance_ohm = strtof(args[1], NULL),
            .inductance_mh = strtof(args[2], NULL),
            .holding_torque_nm = strtof(args[3], NULL),
            .rated_current_a = strtof(args[4], NULL),
            .run_current_a = strtof(args[5], NULL),
            .hold_current_a = strtof(args[6], NULL),
            .supply_voltage_v = strtof(args[7], NULL),
            .extra_hysteresis = 0,
            .goal = goal,
            .apply_size_ramp = apply_ramp,
        };
        tmc5160_autotune_result_t res;
        esp_err_t err = tmc5160_autotune_apply(dev, &spec, preset_id, &res);
        if (err == ESP_ERR_INVALID_STATE) {
            snprintf(resp, resp_len, "{\"ok\":false,\"warn\":\"请先停止电机再执行电气参数自动整定 (AutoTune)\"}");
            return err;
        }
        if (err != ESP_OK) {
            snprintf(resp, resp_len, "{\"ok\":false,\"warn\":\"AutoTune 参数无效，请检查电阻/电感/电压/电流\"}");
            return err;
        }
        snprintf(resp, resp_len,
                 "{\"type\":\"autotune\",\"ok\":true,\"size_mm\":%u,\"motor_id\":\"%s\","
                 "\"run_ma\":%u,\"hold_ma\":%u,\"clamped\":%s,\"at1\":%s,"
                 "\"tbl\":%u,\"toff\":%u,\"hstrt\":%u,\"hend\":%u,\"tpfd\":%u,"
                 "\"pwm_freq\":%u,\"pwm_ofs\":%u,\"pwm_grad\":%u,"
                 "\"ofs_auto\":%u,\"grad_auto\":%u,"
                 "\"max_pwm_rpm\":%.1f,\"switch_rpm\":%.1f,\"cbemf\":%.3f}",
                 (unsigned)res.size_mm, dev->motor_preset_id,
                 (unsigned)(res.applied_run_a * 1000.0f + 0.5f),
                 (unsigned)(res.applied_hold_a * 1000.0f + 0.5f),
                 res.current_clamped ? "true" : "false",
                 res.at1_executed ? "true" : "false",
                 (unsigned)res.tbl, (unsigned)res.toff, (unsigned)res.hstrt, (unsigned)res.hend,
                 (unsigned)res.tpfd, (unsigned)res.pwm_freq, (unsigned)res.pwm_ofs, (unsigned)res.pwm_grad,
                 (unsigned)res.pwm_ofs_auto, (unsigned)res.pwm_grad_auto,
                 res.max_pwm_rpm, res.switch_rpm, res.cbemf);
        return ESP_OK;
    }

    if (strcmp(cmd, "ramp") == 0 && argc >= 7) {
        tmc5160_ramp_phys_t rp = dev->ramp_phys;
        rp.vmax_rpm = strtof(args[1], NULL);
        rp.a1_rps2 = strtof(args[2], NULL);
        rp.v1_rpm = strtof(args[3], NULL);
        rp.amax_rps2 = strtof(args[4], NULL);
        rp.dmax_rps2 = strtof(args[5], NULL);
        rp.d1_rps2 = strtof(args[6], NULL);
        if (argc >= 8) rp.vstart = (uint32_t)strtoul(args[7], NULL, 10);
        if (argc >= 9) rp.vstop = (uint32_t)strtoul(args[8], NULL, 10);
        if (argc >= 10) rp.tzerowait = (uint16_t)strtoul(args[9], NULL, 10);
        esp_err_t err = tmc5160_set_ramp_phys(dev, &rp);
        snprintf(resp, resp_len,
                 "{\"ok\":%s,\"vmax\":%" PRIu32 ",\"a1\":%u,\"v1\":%" PRIu32
                 ",\"amax\":%u,\"dmax\":%u,\"d1\":%u}",
                 err == ESP_OK ? "true" : "false",
                 dev->ramp.vmax, (unsigned)dev->ramp.a1, dev->ramp.v1,
                 (unsigned)dev->ramp.amax, (unsigned)dev->ramp.dmax, (unsigned)dev->ramp.d1);
        return err;
    }

    if (strcmp(cmd, "stealth") == 0 && argc >= 2) {
        tmc5160_stealth_cfg_t sc = {
            .enabled = (strtol(args[1], NULL, 10) != 0),
            .switch_rpm = (argc >= 3) ? strtof(args[2], NULL) : 40.0f,
            .autoscale = true,
            .autograd = true,
            .pwm_freq = (argc >= 4) ? (uint8_t)strtoul(args[3], NULL, 10) : 1U,
            .pwm_reg = 4,
            .pwm_lim = 8,
            .freewheel = (argc >= 5) ? (tmc5160_freewheel_t)strtoul(args[4], NULL, 10)
                                     : TMC5160_FREEWHEEL_NORMAL,
            .pwm_ofs = 30,
            .pwm_grad = 0,
        };
        esp_err_t err = tmc5160_set_stealthchop(dev, &sc);
        if (err == ESP_ERR_INVALID_STATE) {
            snprintf(resp, resp_len, "{\"ok\":false,\"warn\":\"请先停止电机再开关 StealthChop2（运行中切换会导致剧烈抖动）\"}");
            return err;
        }
        snprintf(resp, resp_len,
                 "{\"ok\":%s,\"stealth\":%s,\"tpwmthrs\":%" PRIu32 "}",
                 err == ESP_OK ? "true" : "false",
                 sc.enabled ? "true" : "false", dev->tpwmthrs);
        return err;
    }

    if (strcmp(cmd, "at1") == 0) {
        uint8_t ofs_auto = 0;
        esp_err_t err = tmc5160_run_stealthchop_at1(dev, &ofs_auto);
        if (err == ESP_ERR_INVALID_STATE) {
            snprintf(resp, resp_len, "{\"ok\":false,\"warn\":\"请先停止电机再执行 AT#1 静止自动调谐\"}");
            return err;
        }
        snprintf(resp, resp_len, "{\"ok\":%s,\"pwm_ofs_auto\":%u}",
                 err == ESP_OK ? "true" : "false", (unsigned)ofs_auto);
        return err;
    }

    if (strcmp(cmd, "at2") == 0) {
        uint8_t ofs_auto = 0;
        uint8_t grad_auto = 0;
        esp_err_t err = tmc5160_run_stealthchop_at_full(dev, &ofs_auto, &grad_auto);
        if (err == ESP_ERR_INVALID_STATE) {
            snprintf(resp, resp_len,
                     "{\"ok\":false,\"warn\":\"执行 AT#1+AT#2 动态校准前，请先使能硬件 EN 与软件功率级，并确保电机处于静止状态\"}");
            return err;
        }
        snprintf(resp, resp_len,
                 "{\"type\":\"at2\",\"ok\":%s,\"pwm_ofs_auto\":%u,\"pwm_grad_auto\":%u}",
                 err == ESP_OK ? "true" : "false", (unsigned)ofs_auto, (unsigned)grad_auto);
        return err;
    }

    if (strcmp(cmd, "mres") == 0 && argc >= 2) {
        uint16_t ms = (uint16_t)strtoul(args[1], NULL, 10);
        bool intpol = (argc >= 3) ? (strtol(args[2], NULL, 10) != 0) : true;
        esp_err_t err = tmc5160_set_microsteps(dev, ms, intpol);
        if (err == ESP_ERR_INVALID_STATE) {
            snprintf(resp, resp_len, "{\"ok\":false,\"warn\":\"请先停止电机再修改细分数 MRES\"}");
            return err;
        }
        snprintf(resp, resp_len, "{\"ok\":%s,\"msteps\":%u,\"intpol\":%s}",
                 err == ESP_OK ? "true" : "false",
                 (unsigned)tmc5160_get_microsteps(dev),
                 intpol ? "true" : "false");
        return err;
    }

    if (strcmp(cmd, "tpfd") == 0 && argc >= 2) {
        uint8_t tpfd = (uint8_t)strtoul(args[1], NULL, 10);
        esp_err_t err = tmc5160_set_tpfd(dev, tpfd);
        snprintf(resp, resp_len, "{\"ok\":%s,\"tpfd\":%u}",
                 err == ESP_OK ? "true" : "false", (unsigned)(tpfd & 0x0FU));
        return err;
    }

    if (strcmp(cmd, "chopper") == 0 && argc >= 6) {
        const uint8_t cur_mres = (uint8_t)((dev->chopconf >> TMC5160_CHOPCONF_MRES_SHIFT) & 0x0FU);
        const bool cur_intpol = (dev->chopconf & TMC5160_CHOPCONF_INTPOL_BIT) != 0U;
        tmc5160_chopper_cfg_t cc = {
            .toff = (uint8_t)strtoul(args[1], NULL, 10),
            .tbl = (uint8_t)strtoul(args[2], NULL, 10),
            .hstrt = (uint8_t)strtoul(args[3], NULL, 10),
            .hend = (uint8_t)strtoul(args[4], NULL, 10),
            .tpfd = (uint8_t)strtoul(args[5], NULL, 10),
            .mres = cur_mres,
            .intpol = cur_intpol,
            .vhighfs = false,
            .vhighchm = false,
            .thigh_rpm = 0.0f,
            .filt_isense = (argc >= 7) ? (uint8_t)strtoul(args[6], NULL, 10) : 1U,
            .drvstrength = (argc >= 8) ? (uint8_t)strtoul(args[7], NULL, 10) : 2U,
            .bbmclks = 4,
            .otselect = 0,
        };
        esp_err_t err = tmc5160_set_chopper(dev, &cc);
        snprintf(resp, resp_len, "{\"ok\":%s,\"chopconf\":\"0x%08" PRIX32 "\"}",
                 err == ESP_OK ? "true" : "false", dev->chopconf);
        return err;
    }

    if (strcmp(cmd, "sg") == 0 && argc >= 4) {
        tmc5160_stallguard_cfg_t sg = {
            .stop_on_stall = (strtol(args[1], NULL, 10) != 0),
            .sgt = (int8_t)strtol(args[2], NULL, 10),
            .min_rpm = strtof(args[3], NULL),
            .filter = (argc >= 5) ? (strtol(args[4], NULL, 10) != 0) : true,
        };
        esp_err_t err = tmc5160_set_stallguard(dev, &sg);
        snprintf(resp, resp_len,
                 "{\"ok\":%s,\"sg_stop\":%s,\"sgt\":%d,\"tcoolthrs\":%" PRIu32 "}",
                 err == ESP_OK ? "true" : "false",
                 sg.stop_on_stall ? "true" : "false", (int)sg.sgt, dev->tcoolthrs);
        return err;
    }

    if (strcmp(cmd, "coolstep") == 0 && argc >= 4) {
        tmc5160_coolstep_cfg_t cs = {
            .semin = (uint8_t)strtoul(args[1], NULL, 10),
            .semax = (uint8_t)strtoul(args[2], NULL, 10),
            .seup = 1,
            .sedn = 1,
            .min_rpm = strtof(args[3], NULL),
            .max_rpm = 0.0f,
            .seimin_quarter = (argc >= 5) ? (strtol(args[4], NULL, 10) != 0) : false,
        };
        esp_err_t err = tmc5160_set_coolstep(dev, &cs);
        snprintf(resp, resp_len, "{\"ok\":%s,\"coolconf\":\"0x%08" PRIX32 "\"}",
                 err == ESP_OK ? "true" : "false", dev->coolconf);
        return err;
    }

    if (strcmp(cmd, "dcstep") == 0 && argc >= 4) {
        float min_rpm = strtof(args[1], NULL);
        uint16_t dc_time = (uint16_t)strtoul(args[2], NULL, 10);
        uint8_t dc_sg = (uint8_t)strtoul(args[3], NULL, 10);
        esp_err_t err = tmc5160_set_dcstep(dev, min_rpm, dc_time, dc_sg);
        snprintf(resp, resp_len, "{\"ok\":%s,\"dcstep_min_rpm\":%.1f}",
                 err == ESP_OK ? "true" : "false", min_rpm);
        return err;
    }

    if (strcmp(cmd, "move") == 0 && argc >= 2) {
        int32_t target = (int32_t)strtol(args[1], NULL, 10);
        esp_err_t err = tmc5160_move_to(dev, target);
        snprintf(resp, resp_len, "{\"ok\":%s,\"xtarget\":%" PRId32 "}",
                 err == ESP_OK ? "true" : "false", target);
        return err;
    }

    if (strcmp(cmd, "moverel") == 0 && argc >= 2) {
        int32_t delta = (int32_t)strtol(args[1], NULL, 10);
        esp_err_t err = tmc5160_move_rel(dev, delta);
        snprintf(resp, resp_len, "{\"ok\":%s,\"delta\":%" PRId32 "}",
                 err == ESP_OK ? "true" : "false", delta);
        return err;
    }

    if (strcmp(cmd, "deg") == 0 && argc >= 2) {
        float deg = strtof(args[1], NULL);
        esp_err_t err = tmc5160_move_deg(dev, deg, false);
        snprintf(resp, resp_len, "{\"ok\":%s,\"target_deg\":%.2f}",
                 err == ESP_OK ? "true" : "false", deg);
        return err;
    }

    if (strcmp(cmd, "degrel") == 0 && argc >= 2) {
        float deg = strtof(args[1], NULL);
        esp_err_t err = tmc5160_move_deg(dev, deg, true);
        snprintf(resp, resp_len, "{\"ok\":%s,\"delta_deg\":%.2f}",
                 err == ESP_OK ? "true" : "false", deg);
        return err;
    }

    if (strcmp(cmd, "vel") == 0 && argc >= 2) {
        float rpm = strtof(args[1], NULL);
        esp_err_t err = tmc5160_set_velocity_rpm(dev, rpm);
        snprintf(resp, resp_len, "{\"ok\":%s,\"vel_rpm\":%.2f}",
                 err == ESP_OK ? "true" : "false", rpm);
        return err;
    }

    if (strcmp(cmd, "stop") == 0) {
        esp_err_t err = tmc5160_soft_stop(dev);
        snprintf(resp, resp_len, "{\"ok\":%s,\"cmd\":\"stop\"}", err == ESP_OK ? "true" : "false");
        return err;
    }

    if (strcmp(cmd, "estop") == 0) {
        esp_err_t err = tmc5160_emergency_stop(dev);
        snprintf(resp, resp_len, "{\"ok\":%s,\"cmd\":\"estop\"}", err == ESP_OK ? "true" : "false");
        return err;
    }

    if (strcmp(cmd, "zero") == 0) {
        esp_err_t err = tmc5160_set_zero_position(dev);
        snprintf(resp, resp_len, "{\"ok\":%s,\"cmd\":\"zero\"}", err == ESP_OK ? "true" : "false");
        return err;
    }

    if (strcmp(cmd, "sw") == 0 && argc >= 2) {
        uint32_t sw = (uint32_t)strtoul(args[1], NULL, 0);
        esp_err_t err = tmc5160_set_switches(dev, sw);
        snprintf(resp, resp_len, "{\"ok\":%s,\"sw_mode\":\"0x%03" PRIX32 "\"}",
                 err == ESP_OK ? "true" : "false", dev->sw_mode);
        return err;
    }

    if (strcmp(cmd, "enc") == 0 && argc >= 4) {
        uint32_t mode = (uint32_t)strtoul(args[1], NULL, 0);
        int32_t c = (int32_t)strtol(args[2], NULL, 0);
        uint32_t dev_lim = (uint32_t)strtoul(args[3], NULL, 0);
        esp_err_t err = tmc5160_set_encoder(dev, mode, c, dev_lim);
        snprintf(resp, resp_len, "{\"ok\":%s,\"cmd\":\"enc\"}", err == ESP_OK ? "true" : "false");
        return err;
    }

    if (strcmp(cmd, "reg") == 0 && argc >= 3) {
        uint8_t addr = (uint8_t)strtoul(args[2], NULL, 0);
        if (strcmp(args[1], "r") == 0) {
            uint32_t val = 0;
            uint8_t st = 0;
            esp_err_t err = tmc5160_read_reg(dev, addr, &val, &st);
            snprintf(resp, resp_len,
                     "{\"ok\":%s,\"addr\":\"0x%02X\",\"val\":\"0x%08" PRIX32 "\",\"status\":\"0x%02X\"}",
                     err == ESP_OK ? "true" : "false", (unsigned)addr, val, (unsigned)st);
            return err;
        }
        if (strcmp(args[1], "w") == 0 && argc >= 4) {
            uint32_t val = (uint32_t)strtoul(args[3], NULL, 0);
            uint8_t st = 0;
            esp_err_t err = tmc5160_write_reg(dev, addr, val, &st);
            snprintf(resp, resp_len,
                     "{\"ok\":%s,\"addr\":\"0x%02X\",\"val\":\"0x%08" PRIX32 "\",\"status\":\"0x%02X\"}",
                     err == ESP_OK ? "true" : "false", (unsigned)addr, val, (unsigned)st);
            return err;
        }
    }

    snprintf(resp, resp_len, "{\"ok\":false,\"err\":\"unknown or malformed command (type 'help')\"}");
    return ESP_ERR_INVALID_ARG;
}
