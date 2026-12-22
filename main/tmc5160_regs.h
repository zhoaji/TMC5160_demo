#ifndef TMC5160_REGS_H
#define TMC5160_REGS_H

/**
 * @file tmc5160_regs.h
 * @brief Complete TMC5160 / TMC5160A Register Map and Bitfield Definitions
 *        Verified against TMC5160A Datasheet Rev. 1.18 (2023-MAR-01).
 */

#include <stdint.h>

#define TMC5160_WRITE_BIT               0x80U
#define TMC5160_ADDR_MASK               0x7FU
#define TMC5160_VERSION                 0x30U

/* ============================================================================
 * 6.1 General Configuration Registers (0x00 .. 0x0F)
 * ========================================================================== */
#define TMC5160_REG_GCONF               0x00U  // RW   Global configuration flags
#define TMC5160_REG_GSTAT               0x01U  // R+WC Global status flags
#define TMC5160_REG_IFCNT               0x02U  // R    UART interface transmission counter
#define TMC5160_REG_NODECONF            0x03U  // W    UART node address & send delay
#define TMC5160_REG_IOIN                0x04U  // R    Input pin states & IC version
#define TMC5160_REG_OUTPUT              0x04U  // W    UART SDO_CFG0 polarity
#define TMC5160_REG_X_COMPARE           0x05U  // W    Position comparison strobe register
#define TMC5160_REG_OTP_PROG            0x06U  // W    OTP programming
#define TMC5160_REG_OTP_READ            0x07U  // R    OTP read data
#define TMC5160_REG_FACTORY_CONF        0x08U  // RW   Clock frequency trim (FCLKTRIM)
#define TMC5160_REG_SHORT_CONF          0x09U  // W    Short-circuit detector configuration
#define TMC5160_REG_DRV_CONF            0x0AU  // W    Gate driver & BBM & OT configuration
#define TMC5160_REG_GLOBAL_SCALER       0x0BU  // W    Global motor current scaler (32..255, 0=256)
#define TMC5160_REG_OFFSET_READ         0x0CU  // R    Offset calibration results (phase A/B)

/* ============================================================================
 * 6.2 Velocity Dependent Driver Feature Control Registers (0x10 .. 0x1F)
 * ========================================================================== */
#define TMC5160_REG_IHOLD_IRUN          0x10U  // W    Standstill & run current control
#define TMC5160_REG_TPOWERDOWN          0x11U  // W    Delay after standstill before power down
#define TMC5160_REG_TSTEP               0x12U  // R    Measured time between two 1/256 microsteps
#define TMC5160_REG_TPWMTHRS            0x13U  // W    Upper velocity threshold for StealthChop
#define TMC5160_REG_TCOOLTHRS           0x14U  // W    Lower velocity threshold for CoolStep & StallGuard2
#define TMC5160_REG_THIGH               0x15U  // W    High velocity threshold for chopper/fullstep switch

/* ============================================================================
 * 6.3 Ramp Generator Motion Control Registers (0x20 .. 0x36)
 * ========================================================================== */
#define TMC5160_REG_RAMPMODE            0x20U  // RW   0=Pos, 1=Vel+, 2=Vel-, 3=Hold
#define TMC5160_REG_XACTUAL             0x21U  // RW   Actual motor position (signed 32-bit)
#define TMC5160_REG_VACTUAL             0x22U  // R    Actual motor velocity (signed 24-bit)
#define TMC5160_REG_VSTART              0x23U  // W    Motor start velocity (unsigned 18-bit)
#define TMC5160_REG_A1                  0x24U  // W    First acceleration VSTART->V1 (unsigned 16-bit)
#define TMC5160_REG_V1                  0x25U  // W    Transition velocity for A1/D1 (unsigned 20-bit)
#define TMC5160_REG_AMAX                0x26U  // W    Second acceleration V1->VMAX (unsigned 16-bit)
#define TMC5160_REG_VMAX                0x27U  // W    Target / max velocity (unsigned 23-bit)
#define TMC5160_REG_DMAX                0x28U  // W    Deceleration VMAX->V1 (unsigned 16-bit)
#define TMC5160_REG_D1                  0x2AU  // W    Deceleration V1->VSTOP (unsigned 16-bit, !=0 in pos mode)
#define TMC5160_REG_VSTOP               0x2BU  // W    Stop velocity (unsigned 18-bit, !=0 in pos mode)
#define TMC5160_REG_TZEROWAIT           0x2CU  // W    Wait time at zero velocity before reversal
#define TMC5160_REG_XTARGET             0x2DU  // RW   Target position (signed 32-bit)
#define TMC5160_REG_VDCMIN              0x33U  // W    Minimum velocity for DcStep commutation
#define TMC5160_REG_SW_MODE             0x34U  // RW   Reference switch & StallGuard2 stop config
#define TMC5160_REG_RAMP_STAT           0x35U  // R+WC Ramp & switch status flags
#define TMC5160_REG_XLATCH              0x36U  // R    Latched XACTUAL on switch event

/* ============================================================================
 * 6.4 Encoder Registers (0x38 .. 0x3D)
 * ========================================================================== */
#define TMC5160_REG_ENCMODE             0x38U  // RW   ABN encoder configuration
#define TMC5160_REG_X_ENC               0x39U  // RW   Actual encoder position (signed 32-bit)
#define TMC5160_REG_ENC_CONST           0x3AU  // W    Encoder accumulation constant
#define TMC5160_REG_ENC_STATUS          0x3BU  // R+WC Encoder status flags (n_event, deviation_warn)
#define TMC5160_REG_ENC_LATCH           0x3CU  // R    Encoder position latched on N event
#define TMC5160_REG_ENC_DEVIATION       0x3DU  // W    Max allowed deviation between X_ENC and XACTUAL

/* ============================================================================
 * 6.5 Motor Driver Registers (0x60 .. 0x73)
 * ========================================================================== */
#define TMC5160_REG_MSLUT0              0x60U  // W    Microstep lookup table 0..7
#define TMC5160_REG_MSLUT1              0x61U
#define TMC5160_REG_MSLUT2              0x62U
#define TMC5160_REG_MSLUT3              0x63U
#define TMC5160_REG_MSLUT4              0x64U
#define TMC5160_REG_MSLUT5              0x65U
#define TMC5160_REG_MSLUT6              0x66U
#define TMC5160_REG_MSLUT7              0x67U
#define TMC5160_REG_MSLUTSEL            0x68U  // W    Microstep table segment widths
#define TMC5160_REG_MSLUTSTART          0x69U  // W    Microstep table start values
#define TMC5160_REG_MSCNT               0x6AU  // R    Microstep counter (0..1023)
#define TMC5160_REG_MSCURACT            0x6BU  // R    Actual microstep coil currents CUR_A/CUR_B
#define TMC5160_REG_CHOPCONF            0x6CU  // RW   Chopper and driver configuration
#define TMC5160_REG_COOLCONF            0x6DU  // W    CoolStep & StallGuard2 configuration
#define TMC5160_REG_DCCTRL              0x6EU  // W    DcStep automatic commutation configuration
#define TMC5160_REG_DRV_STATUS          0x6FU  // R    StallGuard2 value & driver error flags
#define TMC5160_REG_PWMCONF             0x70U  // W    StealthChop2 voltage PWM configuration
#define TMC5160_REG_PWM_SCALE           0x71U  // R    StealthChop2 amplitude regulator results
#define TMC5160_REG_PWM_AUTO            0x72U  // R    StealthChop2 auto-tuned OFS & GRAD
#define TMC5160_REG_LOST_STEPS          0x73U  // R    Skipped steps counter in DcStep (SD_MODE=1)

/* ============================================================================
 * Bitfield Definitions
 * ========================================================================== */

// SPI_STATUS byte (returned in every SPI frame MSB)
#define TMC5160_SPI_STATUS_RESET_FLAG       (1U << 0)
#define TMC5160_SPI_STATUS_DRIVER_ERROR     (1U << 1)
#define TMC5160_SPI_STATUS_SG2              (1U << 2)
#define TMC5160_SPI_STATUS_STANDSTILL       (1U << 3)
#define TMC5160_SPI_STATUS_VEL_REACHED      (1U << 4)
#define TMC5160_SPI_STATUS_POS_REACHED      (1U << 5)
#define TMC5160_SPI_STATUS_STOP_L           (1U << 6)
#define TMC5160_SPI_STATUS_STOP_R           (1U << 7)

// GCONF (0x00)
#define TMC5160_GCONF_RECALIBRATE           (1UL << 0)
#define TMC5160_GCONF_FASTSTANDSTILL        (1UL << 1)
#define TMC5160_GCONF_EN_PWM_MODE           (1UL << 2)
#define TMC5160_GCONF_MULTISTEP_FILT        (1UL << 3)
#define TMC5160_GCONF_SHAFT                 (1UL << 4)
#define TMC5160_GCONF_DIAG0_ERROR           (1UL << 5)
#define TMC5160_GCONF_DIAG0_OTPW            (1UL << 6)
#define TMC5160_GCONF_DIAG0_STALL           (1UL << 7)
#define TMC5160_GCONF_DIAG1_STALL           (1UL << 8)
#define TMC5160_GCONF_DIAG1_INDEX           (1UL << 9)
#define TMC5160_GCONF_DIAG1_ONSTATE         (1UL << 10)
#define TMC5160_GCONF_DIAG1_STEPS_SKIPPED   (1UL << 11)
#define TMC5160_GCONF_DIAG0_INT_PUSHPULL    (1UL << 12)
#define TMC5160_GCONF_DIAG1_POSCOMP_PP      (1UL << 13)
#define TMC5160_GCONF_SMALL_HYSTERESIS      (1UL << 14)
#define TMC5160_GCONF_STOP_ENABLE           (1UL << 15)
#define TMC5160_GCONF_DIRECT_MODE           (1UL << 16)
#define TMC5160_GCONF_TEST_MODE             (1UL << 17)

// GSTAT (0x01) - write '1' to clear
#define TMC5160_GSTAT_RESET                 (1UL << 0)
#define TMC5160_GSTAT_DRV_ERR               (1UL << 1)
#define TMC5160_GSTAT_UV_CP                 (1UL << 2)
#define TMC5160_GSTAT_ALL_MASK              0x07UL

// IOIN (0x04)
#define TMC5160_IOIN_REFL_STEP              (1UL << 0)
#define TMC5160_IOIN_REFR_DIR               (1UL << 1)
#define TMC5160_IOIN_ENCB_DCEN_CFG4         (1UL << 2)
#define TMC5160_IOIN_ENCA_DCIN_CFG5         (1UL << 3)
#define TMC5160_IOIN_DRV_ENN                (1UL << 4)
#define TMC5160_IOIN_ENC_N_DCO_CFG6         (1UL << 5)
#define TMC5160_IOIN_SD_MODE                (1UL << 6)
#define TMC5160_IOIN_SWCOMP_IN              (1UL << 7)
#define TMC5160_IOIN_VERSION_SHIFT          24U
#define TMC5160_IOIN_VERSION_MASK           0xFFUL

// SHORT_CONF (0x09)
#define TMC5160_SHORT_S2VS_SHIFT            0U
#define TMC5160_SHORT_S2G_SHIFT             8U
#define TMC5160_SHORT_FILTER_SHIFT          16U
#define TMC5160_SHORT_DELAY_BIT             (1UL << 18)

// DRV_CONF (0x0A)
#define TMC5160_DRVCONF_BBMTIME_SHIFT       0U
#define TMC5160_DRVCONF_BBMCLKS_SHIFT       8U
#define TMC5160_DRVCONF_OTSELECT_SHIFT      16U
#define TMC5160_DRVCONF_DRVSTRENGTH_SHIFT   18U
#define TMC5160_DRVCONF_FILT_ISENSE_SHIFT   20U

// IHOLD_IRUN (0x10)
#define TMC5160_IHOLD_SHIFT                 0U
#define TMC5160_IRUN_SHIFT                  8U
#define TMC5160_IHOLDDELAY_SHIFT            16U

// SW_MODE (0x34)
#define TMC5160_SWMODE_STOP_L_ENABLE        (1UL << 0)
#define TMC5160_SWMODE_STOP_R_ENABLE        (1UL << 1)
#define TMC5160_SWMODE_POL_STOP_L           (1UL << 2)
#define TMC5160_SWMODE_POL_STOP_R           (1UL << 3)
#define TMC5160_SWMODE_SWAP_LR              (1UL << 4)
#define TMC5160_SWMODE_LATCH_L_ACTIVE       (1UL << 5)
#define TMC5160_SWMODE_LATCH_L_INACTIVE     (1UL << 6)
#define TMC5160_SWMODE_LATCH_R_ACTIVE       (1UL << 7)
#define TMC5160_SWMODE_LATCH_R_INACTIVE     (1UL << 8)
#define TMC5160_SWMODE_EN_LATCH_ENCODER     (1UL << 9)
#define TMC5160_SWMODE_SG_STOP              (1UL << 10)
#define TMC5160_SWMODE_EN_SOFTSTOP          (1UL << 11)

// RAMP_STAT (0x35)
#define TMC5160_RAMPSTAT_STATUS_STOP_L      (1UL << 0)
#define TMC5160_RAMPSTAT_STATUS_STOP_R      (1UL << 1)
#define TMC5160_RAMPSTAT_STATUS_LATCH_L     (1UL << 2)
#define TMC5160_RAMPSTAT_STATUS_LATCH_R     (1UL << 3)
#define TMC5160_RAMPSTAT_EVENT_STOP_L       (1UL << 4)
#define TMC5160_RAMPSTAT_EVENT_STOP_R       (1UL << 5)
#define TMC5160_RAMPSTAT_EVENT_STOP_SG      (1UL << 6)
#define TMC5160_RAMPSTAT_EVENT_POS_REACHED  (1UL << 7)
#define TMC5160_RAMPSTAT_VEL_REACHED        (1UL << 8)
#define TMC5160_RAMPSTAT_POS_REACHED        (1UL << 9)
#define TMC5160_RAMPSTAT_VZERO              (1UL << 10)
#define TMC5160_RAMPSTAT_TZEROWAIT_ACTIVE   (1UL << 11)
#define TMC5160_RAMPSTAT_SECOND_MOVE        (1UL << 12)
#define TMC5160_RAMPSTAT_STATUS_SG          (1UL << 13)
#define TMC5160_RAMPSTAT_CLEAR_MASK         (TMC5160_RAMPSTAT_STATUS_LATCH_L | \
                                             TMC5160_RAMPSTAT_STATUS_LATCH_R | \
                                             TMC5160_RAMPSTAT_EVENT_STOP_SG | \
                                             TMC5160_RAMPSTAT_EVENT_POS_REACHED | \
                                             TMC5160_RAMPSTAT_SECOND_MOVE)

// ENC_STATUS (0x3B)
#define TMC5160_ENCSTAT_N_EVENT             (1UL << 0)
#define TMC5160_ENCSTAT_DEVIATION_WARN      (1UL << 1)

// CHOPCONF (0x6C)
#define TMC5160_CHOPCONF_TOFF_SHIFT         0U
#define TMC5160_CHOPCONF_HSTRT_SHIFT        4U
#define TMC5160_CHOPCONF_HEND_SHIFT         7U
#define TMC5160_CHOPCONF_FD3_BIT            (1UL << 11)
#define TMC5160_CHOPCONF_DISFDCC_BIT        (1UL << 12)
#define TMC5160_CHOPCONF_CHM_BIT            (1UL << 14)
#define TMC5160_CHOPCONF_TBL_SHIFT          15U
#define TMC5160_CHOPCONF_VHIGHFS_BIT        (1UL << 18)
#define TMC5160_CHOPCONF_VHIGHCHM_BIT       (1UL << 19)
#define TMC5160_CHOPCONF_TPFD_SHIFT         20U
#define TMC5160_CHOPCONF_MRES_SHIFT         24U
#define TMC5160_CHOPCONF_INTPOL_BIT         (1UL << 28)
#define TMC5160_CHOPCONF_DEDGE_BIT          (1UL << 29)
#define TMC5160_CHOPCONF_DISS2G_BIT         (1UL << 30)
#define TMC5160_CHOPCONF_DISS2VS_BIT        (1UL << 31)

// COOLCONF (0x6D)
#define TMC5160_COOLCONF_SEMIN_SHIFT        0U
#define TMC5160_COOLCONF_SEUP_SHIFT         5U
#define TMC5160_COOLCONF_SEMAX_SHIFT        8U
#define TMC5160_COOLCONF_SEDN_SHIFT         13U
#define TMC5160_COOLCONF_SEIMIN_BIT         (1UL << 15)
#define TMC5160_COOLCONF_SGT_SHIFT          16U
#define TMC5160_COOLCONF_SFILT_BIT          (1UL << 24)

// DCCTRL (0x6E)
#define TMC5160_DCCTRL_DC_TIME_SHIFT        0U
#define TMC5160_DCCTRL_DC_SG_SHIFT          16U

// DRV_STATUS (0x6F)
#define TMC5160_DRVSTAT_SG_RESULT_MASK      0x3FFUL
#define TMC5160_DRVSTAT_S2VSA               (1UL << 12)
#define TMC5160_DRVSTAT_S2VSB               (1UL << 13)
#define TMC5160_DRVSTAT_STEALTH             (1UL << 14)
#define TMC5160_DRVSTAT_FSACTIVE            (1UL << 15)
#define TMC5160_DRVSTAT_CS_ACTUAL_SHIFT     16U
#define TMC5160_DRVSTAT_CS_ACTUAL_MASK      0x1FUL
#define TMC5160_DRVSTAT_STALLGUARD          (1UL << 24)
#define TMC5160_DRVSTAT_OT                  (1UL << 25)
#define TMC5160_DRVSTAT_OTPW                (1UL << 26)
#define TMC5160_DRVSTAT_S2GA                (1UL << 27)
#define TMC5160_DRVSTAT_S2GB                (1UL << 28)
#define TMC5160_DRVSTAT_OLA                 (1UL << 29)
#define TMC5160_DRVSTAT_OLB                 (1UL << 30)
#define TMC5160_DRVSTAT_STST                (1UL << 31)

// PWMCONF (0x70)
#define TMC5160_PWMCONF_OFS_SHIFT           0U
#define TMC5160_PWMCONF_GRAD_SHIFT          8U
#define TMC5160_PWMCONF_FREQ_SHIFT          16U
#define TMC5160_PWMCONF_AUTOSCALE_BIT       (1UL << 18)
#define TMC5160_PWMCONF_AUTOGRAD_BIT        (1UL << 19)
#define TMC5160_PWMCONF_FREEWHEEL_SHIFT     20U
#define TMC5160_PWMCONF_REG_SHIFT           24U
#define TMC5160_PWMCONF_LIM_SHIFT           28U

#endif // TMC5160_REGS_H
