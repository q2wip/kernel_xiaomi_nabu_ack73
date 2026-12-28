/*
 * ln8000-charger.c - Charger driver for LIONSEMI LN8000
 *
 * Copyright (C) 2021 Lion Semiconductor Inc.
 * Copyright (C) 2021 XiaoMi, Inc.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the Free
 * Software Foundation; either version 2 of the License, or (at your option)
 * any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 */

#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/version.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/of_irq.h>
#include <linux/of_gpio.h>
#include <linux/of_device.h>
#include <linux/pm_runtime.h>
#include <linux/pm_wakeup.h>
#include <linux/property.h>
#include <linux/power_supply.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/regmap.h>
#include <linux/sysfs.h>
#include <linux/types.h>

/**
 * ln8000 device descripion definition 
 */
#define ASSIGNED_BITS(_end, _start) ((BIT(_end) - BIT(_start)) + BIT(_end))

/* register map description */
enum ln8000_int1_desc {
    LN8000_MASK_FAULT_INT           = BIT(7),
    LN8000_MASK_NTC_PROT_INT	    = BIT(6),
    LN8000_MASK_CHARGE_PHASE_INT    = BIT(5),
    LN8000_MASK_MODE_INT            = BIT(4),
    LN8000_MASK_REV_CURR_INT        = BIT(3),
    LN8000_MASK_TEMP_INT            = BIT(2),
    LN8000_MASK_ADC_DONE_INT        = BIT(1),
    LN8000_MASK_TIMER_INT           = BIT(0),
};

enum ln8000_sys_sts_desc {
    LN8000_MASK_IIN_LOOP_STS        = BIT(7),
    LN8000_MASK_VFLOAT_LOOP_STS     = BIT(6),
    LN8000_MASK_BYPASS_ENABLED      = BIT(3),
    LN8000_MASK_SWITCHING_ENABLED   = BIT(2),
    LN8000_MASK_STANDBY_STS         = BIT(1),
    LN8000_MASK_SHUTDOWN_STS        = BIT(0),
};

enum ln8000_safety_sts_desc {
    LN8000_MASK_TEMP_MAX_STS        = BIT(6),
    LN8000_MASK_TEMP_REGULATION_STS = BIT(5),
    LN8000_MASK_NTC_ALARM_STS       = BIT(4),
    LN8000_MASK_NTC_SHUTDOWN_STS    = BIT(3),
    LN8000_MASK_REV_IIN_STS         = BIT(2),
};

enum ln8000_fault1_sts_desc {
    LN8000_MASK_WATCHDOG_TIMER_STS  = BIT(7),
    LN8000_MASK_VBAT_OV_STS         = BIT(6),
    LN8000_MASK_VAC_UNPLUG_STS      = BIT(4),
    LN8000_MASK_VAC_OV_STS          = BIT(3),
    LN8000_MASK_VIN_OV_STS          = BIT(1),
    LN8000_MASK_VFAULTS	            = ASSIGNED_BITS(6,0),
};

enum ln8000_fault2_sts_desc {
    LN8000_MASK_IIN_OC_DETECTED     = BIT(7),
};

enum ln8000_ldo_sts_desc {
    LN8000_MASK_VBAT_MIN_OK_STS	    = BIT(7),
    LN8000_MASK_CHARGE_TERM_STS	    = BIT(5),
    LN8000_MASK_RECHARGE_STS        = BIT(4),
};

enum ln8000_regulation_ctrl_desc {
    LN8000_BIT_ENABLE_VFLOAT_LOOP_INT   = 7,
    LN8000_BIT_ENABLE_IIN_LOOP_INT      = 6,
    LN8000_BIT_DISABLE_VFLOAT_LOOP      = 5,
    LN8000_BIT_DISABLE_IIN_LOOP         = 4,
    LN8000_BIT_TEMP_MAX_EN              = 2,
    LN8000_BIT_TEMP_REG_EN              = 1,
};

enum ln8000_sys_ctrl_desc {
    LN8000_BIT_STANDBY_EN               = 3,
    LN8000_BIT_REV_IIN_DET              = 2,
    LN8000_BIT_EN_1TO1                  = 0,
};

enum ln8000_fault_ctrl_desc {
    LN8000_BIT_DISABLE_IIN_OCP          = 6,
    LN8000_BIT_DISABLE_VBAT_OV          = 5,
    LN8000_BIT_DISABLE_VAC_OV           = 4,
    LN8000_BIT_DISABLE_VAC_UV           = 3,
    LN8000_BIT_DISABLE_VIN_OV           = 2,
};

enum ln8000_bc_op1_desc {
    LN8000_BIT_DUAL_FUNCTION_EN         = 2,
    LN8000_BIT_DUAL_CFG	                = 1,
    LN8000_BIT_DUAL_LOCKOUT_EN          = 0,
};

enum ln8000_reg_addr {
    LN8000_REG_DEVICE_ID        = 0x00,
    LN8000_REG_INT1             = 0x01,
    LN8000_REG_INT1_MSK         = 0x02,
    LN8000_REG_SYS_STS          = 0x03,
    LN8000_REG_SAFETY_STS       = 0x04,
    LN8000_REG_FAULT1_STS       = 0x05,
    LN8000_REG_FAULT2_STS       = 0x06,
    LN8000_REG_CURR1_STS        = 0x07,
    LN8000_REG_LDO_STS          = 0x08,
    LN8000_REG_ADC01_STS        = 0x09,
    LN8000_REG_ADC02_STS        = 0x0A,
    LN8000_REG_ADC03_STS        = 0x0B,
    LN8000_REG_ADC04_STS        = 0x0C,
    LN8000_REG_ADC05_STS        = 0x0D,
    LN8000_REG_ADC06_STS        = 0x0E,
    LN8000_REG_ADC07_STS        = 0x0F,
    LN8000_REG_ADC08_STS        = 0x10,
    LN8000_REG_ADC09_STS        = 0x11,
    LN8000_REG_ADC10_STS        = 0x12,
    LN8000_REG_IIN_CTRL         = 0x1B,
    LN8000_REG_REGULATION_CTRL  = 0x1C,
    LN8000_REG_PWR_CTRL         = 0x1D,
    LN8000_REG_SYS_CTRL         = 0x1E,
    LN8000_REG_LDO_CTRL         = 0x1F,
    LN8000_REG_GLITCH_CTRL      = 0x20,
    LN8000_REG_FAULT_CTRL       = 0x21,
    LN8000_REG_NTC_CTRL         = 0x22,
    LN8000_REG_ADC_CTRL         = 0x23,
    LN8000_REG_ADC_CFG          = 0x24,
    LN8000_REG_RECOVERY_CTRL    = 0x25,
    LN8000_REG_TIMER_CTRL       = 0x26,
    LN8000_REG_THRESHOLD_CTRL   = 0x27,
    LN8000_REG_V_FLOAT_CTRL     = 0x28,
    LN8000_REG_CHARGE_CTRL      = 0x29,
    LN8000_REG_LION_CTRL        = 0x30,
    LN8000_REG_BC_OP_1          = 0x41,
    LN8000_REG_BC_OP_2          = 0x42,
    LN8000_REG_BC_STS_A         = 0x49,
    LN8000_REG_BC_STS_B         = 0x4A,
    LN8000_REG_BC_STS_C         = 0x4B,
    LN8000_REG_BC_STS_D         = 0x4C,
    LN8000_REG_BC_STS_E         = 0x4D,
    LN8000_REG_MAX,
};

/* device feature configuration desc */
#define LN8000_DEVICE_ID    0x42

enum ln8000_opmode_{
    LN8000_OPMODE_UNKNOWN   = 0x0,
    LN8000_OPMODE_STANDBY   = 0x1,
    LN8000_OPMODE_BYPASS    = 0x2,
    LN8000_OPMODE_SWITCHING = 0x3,
};

enum ln8000_vac_ov_cfg_desc {
    LN8000_VAC_OVP_6P5V     = 0x0,
    LN8000_VAC_OVP_11V      = 0x1,
    LN8000_VAC_OVP_12V      = 0x2,
    LN8000_VAC_OVP_13V      = 0x3,
};

enum ln8000_watchdpg_cfg_desc {
    LN8000_WATCHDOG_5SEC    = 0x0,
    LN8000_WATCHDOG_10SEC   = 0x1,
    LN8000_WATCHDOG_20SEC   = 0x2,
    LN8000_WATCHDOG_40SEC   = 0x3,
    LN8000_WATCHDOG_MAX
};

enum ln8000_adc_channel_index {
    LN8000_ADC_CH_VOUT      = 1,
    LN8000_ADC_CH_VIN,
    LN8000_ADC_CH_VBAT,
    LN8000_ADC_CH_VAC,
    LN8000_ADC_CH_IIN,
    LN8000_ADC_CH_DIETEMP,
    LN8000_ADC_CH_TSBAT,
    LN8000_ADC_CH_TSBUS,
    LN8000_ADC_CH_ALL
};

enum ln8000_adc_mode_desc {     /* used FORCE_ADC_MODE + ADC_SHUTDOWN_CFG */
    ADC_AUTO_HIB_MODE       = 0x0,
    ADC_AUTO_SHD_MODE       = 0x1,
    ADC_SHUTDOWN_MODE       = 0x2,
    ADC_HIBERNATE_MODE      = 0x4,
    ADC_NORMAL_MODE         = 0x6,
};

enum ln8000_adc_hibernate_delay_desc {
    ADC_HIBERNATE_500MS     = 0x0,
    ADC_HIBERNATE_1S        = 0x1,
    ADC_HIBERNATE_2S        = 0x2,
    ADC_HIBERNATE_4S        = 0x3,
};

/* electrical numeric calculation unit description */
#define LN8000_VBAT_FLOAT_MIN           3725000     /* unit = uV */
#define LN8000_VBAT_FLOAT_MAX           5000000
#define LN8000_VBAT_FLOAT_LSB           5000
#define LN8000_ADC_VOUT_STEP	        5000        /* 5mV= 5000uV LSB	(0V ~ 5.115V) */
#define LN8000_ADC_VIN_STEP             16000       /* 16mV=16000uV LSB	(0V ~ 16.386V) */
#define LN8000_ADC_VBAT_STEP	        5000        /* 5mV= 5000uV LSB	(0V ~ 5.115V) */
#define LN8000_ADC_VBAT_MIN             1000000     /* 1V */
#define LN8000_ADC_VAC_STEP             16000       /* 16mV=16000uV LSB	(0V ~ 16.386V) */
#define LN8000_ADC_VAC_OS               5	        
#define LN8000_ADC_IIN_STEP             4890        /* 4.89mA=4890uA LSB	(0A ~ 5A) */
#define LN8000_ADC_DIETEMP_STEP	        4350        /* 0.435C LSB = 4350dC/1000 (-25C ~ 160C) */
#define LN8000_ADC_DIETEMP_DENOM        1000        /* 1000 */
#define LN8000_ADC_DIETEMP_MIN	        (-250)      /* -25C = -250dC */
#define LN8000_ADC_DIETEMP_MAX	        1600        /* 160C = 1600dC */
#define LN8000_ADC_NTCV_STEP	        2933        /* 2.933mV=2933uV LSB	(0V ~ 3V) */
#define LN8000_IIN_CFG_MIN              500000      /* 500mA=500,000uA */
#define LN8000_IIN_CFG_LSB              50000       /* 50mA=50,000uA */

/* device default values */
#define LN8000_BAT_OVP_DEFAULT          4440000
#define LN8000_BUS_OVP_DEFAULT          9500000
#define LN8000_BUS_OCP_DEFAULT          2000000

#define LN8000_NTC_ALARM_CFG_DEFAULT    226         /* NTC alarm threshold (~40C) */
#define LN8000_NTC_SHUTDOWN_CFG         2           /* NTC shutdown config (-16LSB ~ 4.3C) */
#define LN8000_DEFAULT_FSW_CFG          8           /* 8=440kHz, switching freq */
#define LN8000_IIN_CFG_DEFAULT          2000000     /* 2A=2,000,000uA, input current limit */

/* bus protection values for QC */
#define BUS_OVP_FOR_QC                  13000000 /* ln8000 didn't used 10V, (support tot 6.5V, 11V, 12V, 13V) */
#define BUS_OVP_ALARM_FOR_QC			9500000
#define BUS_OCP_FOR_QC_CLASS_A			3250000
#define BUS_OCP_ALARM_FOR_QC_CLASS_A    2000000
#define BUS_OCP_FOR_QC_CLASS_B			3750000
#define BUS_OCP_ALARM_FOR_QC_CLASS_B	2800000
#define BUS_OCP_FOR_QC3P5_CLASS_A		3000000
#define BUS_OCP_ALARM_FOR_QC3P5_CLASS_A	2500000
#define BUS_OCP_FOR_QC3P5_CLASS_B		3500000
#define BUS_OCP_ALARM_FOR_QC3P5_CLASS_B	3200000

/**
 * driver instance structure definition
 */
struct ln8000_platform_data {
    struct gpio_desc *irq_gpio;     /* GPIO pin for (generic/power-on) interrupt  */

    /* feature configuration */
    unsigned int bat_ovp_th;        /* battery ovp threshold (mV) */
    unsigned int bat_ovp_alarm_th;  /* battery ovp alarm threshold (mV) */
    unsigned int bus_ovp_th;        /* IIN ovp threshold (mV) */
    unsigned int bus_ovp_alarm_th;  /* IIN ovp alarm threshold (mV) */
    unsigned int bus_ocp_th;        /* IIN ocp threshold (mA) */
    unsigned int bus_ocp_alarm_th;  /* IIN ocp alarm threshold */
    unsigned int ntc_alarm_cfg;     /* input/battery NTC voltage threshold code: 0~1023 */

    /* protection enable/disable */
    bool vbat_ovp_disable;          /* disable battery voltage OVP */
    bool vbat_reg_disable;          /* disable battery voltage (float) regulation */
    bool iin_ocp_disable;           /* disable input current OCP */
    bool iin_reg_disable;           /* disable input current regulation */
    bool tbus_mon_disable;          /* disable BUS temperature monitor (prot/alarm) */
    bool tbat_mon_disable;          /* disable BAT temperature monitor (prot/alarm) */
    bool tdie_prot_disable;         /* disable die temperature protection */
    bool tdie_reg_disable;          /* disable die temperature regulation */
    bool revcurr_prot_disable;      /* disable reverse current protection */
};

struct ln8000_info {
    struct device *dev;
    struct i2c_client *client;
    struct ln8000_platform_data *pdata;
    struct power_supply	*psy_chg;
    struct power_supply *typec_psy;

    struct notifier_block nb;
	struct power_supply *fg;
	struct power_supply *buck;
	struct delayed_work charge_work;
	struct delayed_work guard_work;
	atomic_t detached;
	bool session;
	bool aborting;
	bool blocked;
	bool thermal_hold;
	bool stopping;
	int request_uv;
	int min_uv;
	unsigned long ramp_at;
	int pump_ua;
	int fcc_ua;
	int adjustments;
	unsigned long settle;
	unsigned long refresh;
	unsigned long deadline;
	unsigned long taper;

    struct mutex data_lock;
    struct mutex i2c_lock;
    struct mutex irq_lock;
    struct regmap *regmap;
    struct power_supply_config psy_cfg;
    struct power_supply_desc psy_desc;

    unsigned int op_mode;       /* target operation mode */
    unsigned int pwr_status;    /* current device status */

    /* system/device status */
    bool vbat_regulated;        /* vbat loop is active (+ OV alarm) */
    bool iin_regulated;         /* iin loop is active (+ OC alarm) */
    bool tdie_fault;            /* die temperature fault */
    bool tbus_tbat_fault;       /* BUS/BAT temperature fault */
    bool tdie_alarm;            /* die temperature alarm (regulated) */
    bool tbus_tbat_alarm;       /* BUS/BAT temperature alarm */
    bool wdt_fault;             /* watchdog timer expiration */
    bool vbat_ov;               /* vbat OV fault */
    bool vac_ov;                /* vac OV fault */
    bool vbus_ov;               /* vbus OV fault */
    bool iin_oc;                /* iin OC fault */
    bool vac_unplug;            /* vac unplugged */
    bool iin_rc;                /* iin reverse current detected */
    bool volt_qual;             /* all voltages are qualified */
    bool usb_present;           /* usb plugged (present) */
    bool chg_en;                /* charging enavbled */
    bool suspended;             /* device is suspended; defer I2C work */
    bool rcp_en;                /* reverse current protection enabled */
    int low_iin_cnt;            /* consecutive low/no-delivery samples */
    int vbat_ovp_alarm_th;      /* vbat ovp alarm threshold */
    int vin_ovp_alarm_th;       /* vin ovp alarm threshold */
    int iin_ocp_alarm_th;       /* iin ocp alarm threshold */

};


#define ln_err(fmt, ...)                \
do {                                    \
        printk(KERN_ERR "ln8000@pri: %s: " fmt, __func__, ##__VA_ARGS__);   \
} while (0);

#define ln_info(fmt, ...)               \
do {                                    \
        printk(KERN_INFO "ln8000@pri: %s: " fmt, __func__, ##__VA_ARGS__);  \
} while (0);

#define ln_dbg(fmt, ...)                \
do {                                    \
        printk(KERN_DEBUG "ln8000@pri: %s: " fmt, __func__, ##__VA_ARGS__); \
} while (0);

#define LN8000_REG_PRINT(reg_addr, val)                         \
do {                                                            \
    ln_info("  --> [%-20s]   0x%02X   :   0x%02X\n",            \
            #reg_addr, LN8000_REG_##reg_addr, (val) & 0xFF);    \
} while (0);

#define LN8000_PARSE_PROP(ret, pdata, field, prop, default_prop)        \
do {                                                                    \
    if (ret) {                                                          \
        ln_info("%s = %d (set to default)\n", #field, default_prop);    \
        pdata->field = default_prop;                                    \
    } else {                                                            \
        ln_info("%s = %d\n", #field, prop);                             \
        pdata->field = prop;                                            \
    }                                                                   \
} while (0);

#define LN8000_BIT_CHECK(val, idx, desc) if(val & (1<<idx)) ln_info("-> %s\n", desc)
#define LN8000_USE_GPIO(pdata) ((pdata != NULL) && (!IS_ERR_OR_NULL(pdata->irq_gpio)))
#define LN8000_STATUS(val, mask) ((val & mask) ? true : false)

/**
 * I2C control functions : when occurred I2C tranfer fault, we 
 * will retry to it. (default count:3) 
 */
#define I2C_RETRY_CNT   3
static int ln8000_read_reg(struct ln8000_info *info, u8 addr, void *data)
{
    int i, ret = 0;

    mutex_lock(&info->i2c_lock);
    for (i=0; i < I2C_RETRY_CNT; ++i) {
        ret = regmap_read(info->regmap, addr, data);
        if (IS_ERR_VALUE((unsigned long)ret)) {
            ln_info("failed-read, reg(0x%02X), ret(%d)\n", addr, ret);
        } else {
            break;
        }
    }
    mutex_unlock(&info->i2c_lock);
    return ret;
}

static int ln8000_bulk_read_reg(struct ln8000_info *info, u8 addr, void *data, int count)
{
    int i, ret = 0;

    mutex_lock(&info->i2c_lock);
    for (i=0; i < I2C_RETRY_CNT; ++i) {
        ret = regmap_bulk_read(info->regmap, addr, data, count);
        if (IS_ERR_VALUE((unsigned long)ret)) {
            ln_info("failed-bulk-read, reg(0x%02X, %d bytes), ret(%d)\n", addr, count, ret);
        } else {
            break;
        }
    }
    mutex_unlock(&info->i2c_lock);
    return ret;
}

static int ln8000_write_reg(struct ln8000_info *info, u8 addr, u8 data)
{
    int i, ret = 0;

    mutex_lock(&info->i2c_lock);
    for (i=0; i < I2C_RETRY_CNT; ++i) {
        ret = regmap_write(info->regmap, addr, data);
        if (IS_ERR_VALUE((unsigned long)ret)) {
            ln_info("failed-write, reg(0x%02X), ret(%d)\n", addr, ret);
        } else {
            break;
        }
    }
    mutex_unlock(&info->i2c_lock);
    return ret;
}

static int ln8000_update_reg(struct ln8000_info *info, u8 addr, u8 mask, u8 data)
{
    int i, ret = 0;

    mutex_lock(&info->i2c_lock);
    for (i=0; i < I2C_RETRY_CNT; ++i) {
        ret = regmap_update_bits(info->regmap, addr, mask, data);
        if (IS_ERR_VALUE((unsigned long)ret)) {
            ln_info("failed-update, reg(0x%02X), ret(%d)\n", addr, ret);
        } else {
            break;
        }
    }
    mutex_unlock(&info->i2c_lock);
    return ret;
}

static int ln8000_set_vac_ovp(struct ln8000_info *info, unsigned int ovp_th)
{
    u8 cfg;

    if (ovp_th <= 6500000) {
        cfg = LN8000_VAC_OVP_6P5V;
    } else if (ovp_th <= 11000000) {
        cfg = LN8000_VAC_OVP_11V;
    } else if (ovp_th <= 12000000) {
        cfg = LN8000_VAC_OVP_12V;
    } else {
        cfg = LN8000_VAC_OVP_13V;
    }

    return ln8000_update_reg(info, LN8000_REG_GLITCH_CTRL, 0x3 << 2, cfg << 2);
}

/* battery float voltage */
static int ln8000_set_vbat_float(struct ln8000_info *info, unsigned int cfg)
{
    u8 val;

    if (cfg < LN8000_VBAT_FLOAT_MIN)
       val = 0x00;
    else if (cfg > LN8000_VBAT_FLOAT_MAX)
       val = 0xFF;
    else
       val = (cfg - LN8000_VBAT_FLOAT_MIN) / LN8000_VBAT_FLOAT_LSB;

    return ln8000_write_reg(info, LN8000_REG_V_FLOAT_CTRL, val);
}

static int ln8000_set_iin_limit(struct ln8000_info *info, unsigned int cfg)
{
    u8 val = cfg / LN8000_IIN_CFG_LSB;

    return ln8000_update_reg(info, LN8000_REG_IIN_CTRL, 0x7F, val);
}

static int ln8000_set_ntc_alarm(struct ln8000_info *info, unsigned int cfg)
{
    int ret;

    /* update lower bits */
    ret = ln8000_write_reg(info, LN8000_REG_NTC_CTRL, (cfg & 0xFF));
    if (ret < 0)
       return ret;

    /* update upper bits */
    ret = ln8000_update_reg(info, LN8000_REG_ADC_CTRL, 0x3, (cfg >> 8));
    return ret;
}

/* battery voltage OV protection */
static int ln8000_enable_vbat_ovp(struct ln8000_info *info, bool enable)
{
    u8 val;

    val = (enable) ? 0 : 1;//disable
    val <<= LN8000_BIT_DISABLE_VBAT_OV;

    return ln8000_update_reg(info, LN8000_REG_FAULT_CTRL, BIT(LN8000_BIT_DISABLE_VBAT_OV), val);
}

static int ln8000_enable_vbat_regulation(struct ln8000_info *info, bool enable)
{
    return ln8000_update_reg(info, LN8000_REG_REGULATION_CTRL, 
                             0x1 << LN8000_BIT_DISABLE_VFLOAT_LOOP, 
                             !(enable) << LN8000_BIT_DISABLE_VFLOAT_LOOP);
}

static int ln8000_enable_vbat_loop_int(struct ln8000_info *info, bool enable)
{
    return ln8000_update_reg(info, LN8000_REG_REGULATION_CTRL, 
                             0x1 << LN8000_BIT_ENABLE_VFLOAT_LOOP_INT, 
                             enable << LN8000_BIT_ENABLE_VFLOAT_LOOP_INT);
}

/* input current OC protection */
static int ln8000_enable_iin_ocp(struct ln8000_info *info, bool enable)
{
    return ln8000_update_reg(info, LN8000_REG_FAULT_CTRL, 
                             0x1 << LN8000_BIT_DISABLE_IIN_OCP, 
                             !(enable) << LN8000_BIT_DISABLE_IIN_OCP);
}

static int ln8000_enable_iin_regulation(struct ln8000_info *info, bool enable)
{
    return ln8000_update_reg(info, LN8000_REG_REGULATION_CTRL, 
                             0x1 << LN8000_BIT_DISABLE_IIN_LOOP, 
                             !(enable) << LN8000_BIT_DISABLE_IIN_LOOP);
}

static int ln8000_enable_iin_loop_int(struct ln8000_info *info, bool enable)
{
    return ln8000_update_reg(info, LN8000_REG_REGULATION_CTRL, 
                             0x1 << LN8000_BIT_ENABLE_IIN_LOOP_INT, 
                             enable << LN8000_BIT_ENABLE_IIN_LOOP_INT);
}

static int ln8000_enable_vac_ov(struct ln8000_info *info, bool enable)
{
    return ln8000_update_reg(info, LN8000_REG_FAULT_CTRL, 
                             0x1 << LN8000_BIT_DISABLE_VAC_OV, 
                             !(enable) << LN8000_BIT_DISABLE_VAC_OV);
}

static int ln8000_enable_tdie_prot(struct ln8000_info *info, bool enable)
{
    return ln8000_update_reg(info, LN8000_REG_REGULATION_CTRL, 
                             0x1 << LN8000_BIT_TEMP_MAX_EN, enable << LN8000_BIT_TEMP_MAX_EN);
}

static int ln8000_enable_tdie_regulation(struct ln8000_info *info, bool enable)
{
    return ln8000_update_reg(info, LN8000_REG_REGULATION_CTRL, 
                             0x1 << LN8000_BIT_TEMP_REG_EN, enable << LN8000_BIT_TEMP_REG_EN);
}

/* ADC channel enable */
static int ln8000_set_adc_ch(struct ln8000_info *info, unsigned int ch, bool enable)
{
    u8 mask;
    u8 val;
    int ret;

    if ((ch > LN8000_ADC_CH_ALL) || (ch < 1))
       return -EINVAL;

    if (ch == LN8000_ADC_CH_ALL) {
       // update all channels
       val  = (enable) ? 0x3E : 0x00;
       ret  = ln8000_write_reg(info, LN8000_REG_ADC_CFG, val);
    } else {
       // update selected channel
       mask = 1<<(ch-1);
       val  = (enable) ? 1 : 0;
       val <<= (ch-1);
       ret  = ln8000_update_reg(info, LN8000_REG_ADC_CFG, mask, val);
    }

    return ret;
}

/* BUS temperature monitoring (protection+alarm) */
static int ln8000_enable_tbus_monitor(struct ln8000_info *info, bool enable)
{
    int ret;

    /* enable BUS monitoring */
    ret = ln8000_update_reg(info, LN8000_REG_RECOVERY_CTRL, 0x1 << 1, enable << 1);
    if (ret < 0) 
       return ret;

    /* enable BUS ADC channel */
    if (enable) {
       ret = ln8000_set_adc_ch(info, LN8000_ADC_CH_TSBUS, true);
    }
    return ret;
}

/* BAT temperature monitoring (protection+alarm) */
static int ln8000_enable_tbat_monitor(struct ln8000_info *info, bool enable)
{
    int ret;

    /* enable BAT monitoring */
    ret = ln8000_update_reg(info, LN8000_REG_RECOVERY_CTRL, 0x1 << 0, enable << 0);
    if (ret < 0)
       return ret;

    /* enable BAT ADC channel */
    if (enable) {
       ret = ln8000_set_adc_ch(info, LN8000_ADC_CH_TSBAT, true);
    }
    return ret;
}

/* watchdog timer */
static int ln8000_enable_wdt(struct ln8000_info *info, bool enable)
{
    return ln8000_update_reg(info, LN8000_REG_TIMER_CTRL, 0x1 << 7, enable << 7);
}

/* unplug / reverse-current detection */
static int ln8000_enable_rcp(struct ln8000_info *info, bool enable)
{
    int ret;

    ret = ln8000_update_reg(info, LN8000_REG_SYS_CTRL,
                            BIT(LN8000_BIT_REV_IIN_DET),
                            enable << LN8000_BIT_REV_IIN_DET);
    if (ret >= 0)
        info->rcp_en = enable;

    return ret;
}

/* auto-recovery */
static int ln8000_enable_auto_recovery(struct ln8000_info *info, bool enable)
{
    return ln8000_update_reg(info, LN8000_REG_RECOVERY_CTRL, 0xF << 4, ((0xF << 4) * enable));
}

static int ln8000_set_adc_mode(struct ln8000_info *info, unsigned int cfg)
{
    return ln8000_update_reg(info, LN8000_REG_ADC_CTRL, 0x7 << 5, cfg << 5);
}

static int ln8000_set_adc_hib_delay(struct ln8000_info *info, unsigned int cfg)
{
    return ln8000_update_reg(info, LN8000_REG_ADC_CTRL, 0x3 << 3, cfg << 3);
}

/* grab programmed battery float voltage (uV) */
static int ln8000_get_vbat_float(struct ln8000_info *info)
{
    int ret, val;

    ret = ln8000_read_reg(info, LN8000_REG_V_FLOAT_CTRL, &val);
    if (ret < 0)
       return ret;

    return ((val & 0xFF) * LN8000_VBAT_FLOAT_LSB  + LN8000_VBAT_FLOAT_MIN);//uV
}

/* grab programmed input current limit (uA) */
static int ln8000_get_iin_limit(struct ln8000_info *info)
{
    int ret, val;
    int iin;

    ret = ln8000_read_reg(info, LN8000_REG_IIN_CTRL, &val);
    if (ret < 0)
       return ret;

    iin = ((val & 0x7F) * LN8000_IIN_CFG_LSB);

    if (iin < LN8000_IIN_CFG_MIN) {
       iin = LN8000_IIN_CFG_MIN;
    }

    return iin;
}

/* Convert Raw ADC Code */
static void ln8000_convert_adc_code(struct ln8000_info *info, unsigned int ch, u8 *sts, int *result)
{
    int adc_raw;	// raw ADC value
    int adc_final;	// final (converted) ADC value

    switch (ch) {
      case LN8000_ADC_CH_VOUT:
        adc_raw   = ((sts[1] & 0xFF)<<2) | ((sts[0] & 0xC0)>>6);
        adc_final = adc_raw * LN8000_ADC_VOUT_STEP;//uV
        break;
      case LN8000_ADC_CH_VIN:
        adc_raw   = ((sts[1] & 0x3F)<<4) | ((sts[0] & 0xF0)>>4);
        adc_final = adc_raw * LN8000_ADC_VIN_STEP;//uV
        break;
      case LN8000_ADC_CH_VBAT:
        adc_raw   = ((sts[1] & 0x03)<<8) | (sts[0] & 0xFF);
        adc_final = adc_raw * LN8000_ADC_VBAT_STEP;//uV
        break;
      case LN8000_ADC_CH_VAC:
        adc_raw   = (((sts[1] & 0x0F)<<6) | ((sts[0] & 0xFC)>>2)) + LN8000_ADC_VAC_OS;
        adc_final = adc_raw * LN8000_ADC_VAC_STEP;//uV
        break;
      case LN8000_ADC_CH_IIN:
        adc_raw   = ((sts[1] & 0x03)<<8) | (sts[0] & 0xFF);
        adc_final = adc_raw * LN8000_ADC_IIN_STEP;//uA
        break;
      case LN8000_ADC_CH_DIETEMP:
        adc_raw   = ((sts[1] & 0x0F)<<6) | ((sts[0] & 0xFC)>>2);
        adc_final = (935 - adc_raw) * LN8000_ADC_DIETEMP_STEP / LN8000_ADC_DIETEMP_DENOM;//dC
        if (adc_final > LN8000_ADC_DIETEMP_MAX)
           adc_final = LN8000_ADC_DIETEMP_MAX;
        else if (adc_final < LN8000_ADC_DIETEMP_MIN)
           adc_final = LN8000_ADC_DIETEMP_MIN;
        break;
      case LN8000_ADC_CH_TSBAT:
        adc_raw   = ((sts[1] & 0x3F)<<4) | ((sts[0] & 0xF0)>>4);
        adc_final = adc_raw * LN8000_ADC_NTCV_STEP;//(NTC) uV
        break;
      case LN8000_ADC_CH_TSBUS:
        adc_raw   = ((sts[1] & 0xFF)<<2) | ((sts[0] & 0xC0)>>6);
        adc_final = adc_raw * LN8000_ADC_NTCV_STEP;//(NTC) uV
        break;
      default:
        adc_raw   = -EINVAL;
        adc_final = -EINVAL;
        break;
    }

    *result = adc_final;
    return;
}

static int ln8000_check_status(struct ln8000_info *info)
{
    u8 val[4];

    if (ln8000_bulk_read_reg(info, LN8000_REG_SYS_STS, val, 4) < 0) {
        return -EINVAL;
    }

    mutex_lock(&info->data_lock);

    info->vbat_regulated  = LN8000_STATUS(val[0], LN8000_MASK_VFLOAT_LOOP_STS);
    info->iin_regulated   = LN8000_STATUS(val[0], LN8000_MASK_IIN_LOOP_STS);
    info->pwr_status      = val[0] & (LN8000_MASK_BYPASS_ENABLED | LN8000_MASK_SWITCHING_ENABLED | \
                                      LN8000_MASK_STANDBY_STS | LN8000_MASK_SHUTDOWN_STS);
    info->tdie_fault      = LN8000_STATUS(val[1], LN8000_MASK_TEMP_MAX_STS);
    info->tdie_alarm      = LN8000_STATUS(val[1], LN8000_MASK_TEMP_REGULATION_STS);
    if (!info->pdata->tbat_mon_disable || !info->pdata->tbus_mon_disable) {
        info->tbus_tbat_fault = LN8000_STATUS(val[1], LN8000_MASK_NTC_SHUTDOWN_STS); //tbus or tbat
        info->tbus_tbat_alarm = LN8000_STATUS(val[1], LN8000_MASK_NTC_ALARM_STS);//tbus or tbat
    }
    info->iin_rc          = LN8000_STATUS(val[1], LN8000_MASK_REV_IIN_STS);

    info->wdt_fault  = LN8000_STATUS(val[2], LN8000_MASK_WATCHDOG_TIMER_STS);
    info->vbat_ov    = LN8000_STATUS(val[2], LN8000_MASK_VBAT_OV_STS);
    info->vac_unplug = LN8000_STATUS(val[2], LN8000_MASK_VAC_UNPLUG_STS);
    info->vac_ov     = LN8000_STATUS(val[2], LN8000_MASK_VAC_OV_STS);
    info->vbus_ov    = LN8000_STATUS(val[2], LN8000_MASK_VIN_OV_STS);
    info->volt_qual  = !(LN8000_STATUS(val[2], 0x7F));
    if (info->volt_qual == 1 && info->chg_en == 1) {
        info->volt_qual = !(LN8000_STATUS(val[3], 1 << 5));
        if (info->volt_qual == 0) {
            ln_info("volt_fault_detected (volt_qual=%d)\n", info->volt_qual);
		/* clear latched status */
		ln8000_update_reg(info, LN8000_REG_TIMER_CTRL, 0x1 << 2, 0x1 << 2);
		ln8000_update_reg(info, LN8000_REG_TIMER_CTRL, 0x1 << 2, 0x0 << 2);
        }
    }
    info->iin_oc     = LN8000_STATUS(val[3], LN8000_MASK_IIN_OC_DETECTED);

    mutex_unlock(&info->data_lock);

    return 0;
}

static int ln8000_change_opmode(struct ln8000_info *info, unsigned int target_mode)
{
    int ret = 0;
    u8 val, msk = (0x1 << LN8000_BIT_STANDBY_EN | 0x1 << LN8000_BIT_EN_1TO1);

    switch(target_mode) {
      case LN8000_OPMODE_STANDBY:
        val = (1 << LN8000_BIT_STANDBY_EN);
        break;
      case LN8000_OPMODE_BYPASS:
        val = (0 << LN8000_BIT_STANDBY_EN) | (1 << LN8000_BIT_EN_1TO1);
        break;
      case LN8000_OPMODE_SWITCHING:
        val = (0 << LN8000_BIT_STANDBY_EN) | (0 << LN8000_BIT_EN_1TO1);
        break;
    default:
        ln_err("invalid index (target_mode=%d)\n", target_mode);
        return -EINVAL;
    }
    ret = ln8000_update_reg(info, LN8000_REG_SYS_CTRL, msk, val);
    if (IS_ERR_VALUE((unsigned long)ret)) {
        return -EINVAL;
    }
    ln_info("changed opmode [%d] -> [%d]\n", info->op_mode, target_mode);
    info->op_mode = target_mode;

    return 0;
}

/* Nabu 4.14 pd_policy_manager limits, in power_supply units. */
#define NABU_FV_UV		4400000
#define NABU_PPS_STEP_UV	20000
#define NABU_PPS_MAX_UV		10000000
#define NABU_BUCK_UA		100000
#define NABU_PPS_ONLINE		2
#define NABU_FIXED_ONLINE	1

static int ln8000_init_device(struct ln8000_info *info)
{
	int ret;

	ret = ln8000_set_vbat_float(info, NABU_FV_UV);
	if (ret)
		return ret;
	info->vbat_ovp_alarm_th = info->pdata->bat_ovp_alarm_th;
	ret = ln8000_set_vac_ovp(info, info->pdata->bus_ovp_th);
	if (ret)
		return ret;
	info->vin_ovp_alarm_th = info->pdata->bus_ovp_alarm_th;
	ret = ln8000_set_iin_limit(info, 1000000);
	if (ret)
		return ret;
	info->iin_ocp_alarm_th = info->pdata->bus_ocp_alarm_th;
	ret = ln8000_set_ntc_alarm(info, info->pdata->ntc_alarm_cfg);
	if (ret)
		return ret;

	ret = ln8000_update_reg(info, LN8000_REG_REGULATION_CTRL, 0x3 << 2,
				LN8000_NTC_SHUTDOWN_CFG);
	if (ret)
		return ret;
	ret = ln8000_enable_auto_recovery(info, 0);
	if (ret)
		return ret;

	/* config charging protection */
	ret = ln8000_enable_vbat_ovp(info, !info->pdata->vbat_ovp_disable);
	if (ret)
		return ret;
	ret = ln8000_enable_vbat_regulation(info, !info->pdata->vbat_reg_disable);
	if (ret)
		return ret;
	ret = ln8000_enable_vbat_loop_int(info, !info->pdata->vbat_reg_disable);
	if (ret)
		return ret;
	ret = ln8000_enable_iin_ocp(info, !info->pdata->iin_ocp_disable);
	if (ret)
		return ret;
	ret = ln8000_enable_iin_regulation(info, !info->pdata->iin_reg_disable);
	if (ret)
		return ret;
	ret = ln8000_enable_iin_loop_int(info, !info->pdata->iin_reg_disable);
	if (ret)
		return ret;
	ret = ln8000_enable_tdie_regulation(info, !info->pdata->tdie_reg_disable);
	if (ret)
		return ret;
	ret = ln8000_enable_tdie_prot(info, !info->pdata->tdie_prot_disable);
	if (ret)
		return ret;
	ret = ln8000_enable_rcp(info, 0);
	if (ret)
		return ret;
	ret = ln8000_change_opmode(info, LN8000_OPMODE_STANDBY);
	if (ret)
		return ret;
	ret = ln8000_enable_vac_ov(info, 1);
	if (ret)
		return ret;

	/* wdt : disable, adc : shutdown mode */
	ret = ln8000_enable_wdt(info, false);
	if (ret)
		return ret;
	ret = ln8000_set_adc_mode(info, ADC_SHUTDOWN_MODE);
	if (ret)
		return ret;
	ret = ln8000_set_adc_hib_delay(info, ADC_HIBERNATE_4S);
	if (ret)
		return ret;
	ret = ln8000_set_adc_ch(info, LN8000_ADC_CH_ALL, true);
	if (ret)
		return ret;
	ret = ln8000_enable_tbus_monitor(info, !info->pdata->tbus_mon_disable);
	if (ret)
		return ret;
	ret = ln8000_enable_tbat_monitor(info, !info->pdata->tbat_mon_disable);
	if (ret)
		return ret;
	ret = ln8000_set_adc_mode(info, ADC_AUTO_HIB_MODE);
	if (ret)
		return ret;

	/* mark sw initialized (used CHARGE_CTRL bit:7) */
	ret = ln8000_update_reg(info, LN8000_REG_CHARGE_CTRL, 0x1 << 7, 0x1 << 7);
	if (ret)
		return ret;
	ret = ln8000_write_reg(info, LN8000_REG_THRESHOLD_CTRL, 0x0E);
	if (ret)
		return ret;

	return 0;
}

/**
 * Support power_supply platform for charger block. 
 * propertis are compatible by Xiaomi platform
 */
static int ln8000_get_adc_data(struct ln8000_info *info, unsigned int ch, int *result)
{
    int ret;
    u8 sts[2];

    /* pause adc update */
    ret  = ln8000_update_reg(info, LN8000_REG_TIMER_CTRL, 0x1 << 1, 0x1 << 1);
    if (ret < 0) {
       ln_err("fail to update bit PAUSE_ADC_UPDATE:1 (ret=%d)\n", ret);
       return ret;
    }

    switch (ch) {
    case LN8000_ADC_CH_VOUT:
        ret = ln8000_bulk_read_reg(info, LN8000_REG_ADC04_STS, sts, 2);
        break;
    case LN8000_ADC_CH_VIN:
        ret = ln8000_bulk_read_reg(info, LN8000_REG_ADC03_STS, sts, 2);
        break;
    case LN8000_ADC_CH_VBAT:
        ret = ln8000_bulk_read_reg(info, LN8000_REG_ADC06_STS, sts, 2);
        break;
    case LN8000_ADC_CH_VAC:
        ret = ln8000_bulk_read_reg(info, LN8000_REG_ADC02_STS, sts, 2);
        break;
    case LN8000_ADC_CH_IIN:
        ret = ln8000_bulk_read_reg(info, LN8000_REG_ADC01_STS, sts, 2);
        break;
    case LN8000_ADC_CH_DIETEMP:
        ret = ln8000_bulk_read_reg(info, LN8000_REG_ADC07_STS, sts, 2);
        break;
    case LN8000_ADC_CH_TSBAT:
        ret = ln8000_bulk_read_reg(info, LN8000_REG_ADC08_STS, sts, 2);
        break;
    case LN8000_ADC_CH_TSBUS:
        ret = ln8000_bulk_read_reg(info, LN8000_REG_ADC09_STS, sts, 2);
        break;
    default:
        ln_err("invalid ch(%d)\n", ch);
        ret = -EINVAL;
        break;
    }

    /* resume adc update */
	if (ln8000_update_reg(info, LN8000_REG_TIMER_CTRL, BIT(1), 0))
		return -EIO;

    if (IS_ERR_VALUE((unsigned long)ret) == false) {
        ln8000_convert_adc_code(info, ch, sts, result);
    }

    return ret;
}

static int ln8000_get(struct power_supply *psy, enum power_supply_property prop)
{
	union power_supply_propval val;
	int ret = power_supply_get_property(psy, prop, &val);

	return ret ?: val.intval;
}

static int ln8000_set(struct power_supply *psy, enum power_supply_property prop, int value)
{
	union power_supply_propval val = { .intval = value };

	return power_supply_set_property(psy, prop, &val);
}

static bool ln8000_idle(unsigned int status)
{
	return (status & (LN8000_MASK_SHUTDOWN_STS | LN8000_MASK_STANDBY_STS)) &&
	       !(status & (LN8000_MASK_SWITCHING_ENABLED | LN8000_MASK_BYPASS_ENABLED));
}

static bool ln8000_supply_fault(struct ln8000_info *info)
{
	return !info->volt_qual || info->vac_unplug || info->iin_oc ||
	       info->wdt_fault || info->tdie_fault || info->tdie_alarm ||
	       info->tbus_tbat_fault || info->tbus_tbat_alarm;
}

static bool ln8000_fault(struct ln8000_info *info)
{
	return info->iin_rc || ln8000_supply_fault(info);
}

/* irq_lock protects hardware transitions. Never wait on TCPM with it held. */
static int ln8000_stop(struct ln8000_info *info)
{
	unsigned int sts;
	int ret;

	lockdep_assert_held(&info->irq_lock);
	if (!info->chg_en)
		return 0;

	ret = ln8000_change_opmode(info, LN8000_OPMODE_STANDBY);
	if (!ret)
		ret = ln8000_read_reg(info, LN8000_REG_SYS_STS, &sts);
	if (ret || !ln8000_idle(sts)) {
		dev_err_ratelimited(info->dev, "standby unconfirmed, retrying\n");
		return ret ?: -EBUSY;
	}
	info->chg_en = false;
	info->low_iin_cnt = 0;
	power_supply_changed(info->psy_chg);
	return 0;
}

/* Independent of the policy worker, which may be waiting for a PD reply. */
static void ln8000_guard_work(struct work_struct *work)
{
	struct ln8000_info *info = container_of(work, struct ln8000_info, guard_work.work);
	int vin = -1, iin = -1, vbat = -1;
	unsigned int ctrl = 0;

	guard(mutex)(&info->irq_lock);
	if (!info->chg_en)
		return;

	if (info->aborting || time_after(jiffies, info->deadline) ||
	    ln8000_read_reg(info, LN8000_REG_SYS_CTRL, &ctrl) ||
	    !(ctrl & BIT(LN8000_BIT_REV_IIN_DET)) ||
	    ln8000_get(info->typec_psy, POWER_SUPPLY_PROP_ONLINE) != NABU_PPS_ONLINE ||
	    ln8000_check_status(info) || ln8000_fault(info) ||
	    info->pwr_status != LN8000_MASK_SWITCHING_ENABLED ||
	    ln8000_get_adc_data(info, LN8000_ADC_CH_VIN, &vin) ||
	    ln8000_get_adc_data(info, LN8000_ADC_CH_VBAT, &vbat) ||
	    ln8000_get_adc_data(info, LN8000_ADC_CH_IIN, &iin) ||
	    vin < 2 * vbat - 50000 || vin > info->vin_ovp_alarm_th ||
	    vbat > NABU_FV_UV || iin > info->iin_ocp_alarm_th ||
	    (iin < 100000 && ++info->low_iin_cnt >= 2)) {
		dev_warn_ratelimited(info->dev,
				     "guard stop: ctrl=%x mode=%x fault=%d vin=%d vbat=%d iin=%d\n",
				     ctrl, info->pwr_status, ln8000_fault(info), vin, vbat, iin);
		WRITE_ONCE(info->aborting, true);
		WRITE_ONCE(info->blocked, true);
		ln8000_stop(info);
		mod_delayed_work(system_wq, &info->charge_work, 0);
	} else if (iin >= 100000) {
		info->low_iin_cnt = 0;
	}
	if (info->chg_en)
		schedule_delayed_work(&info->guard_work, msecs_to_jiffies(100));
}

static int ln8000_apdo_limit(int max_uv, int max_ua)
{
	if (max_uv < NABU_PPS_MAX_UV || max_uv > 11000000 || max_ua < 2000000)
		return -EINVAL;
	return max_ua == 2000000 ? 1500000 : min(max_ua, 3000000);
}

/* Nabu 4.14 FCC votes. Keep elevated currents inside a narrower thermal window. */
static int ln8000_battery_limit(struct ln8000_info *info)
{
	int temp = ln8000_get(info->fg, POWER_SUPPLY_PROP_TEMP);

	if (temp < 150 || temp >= 410 ||
	    ln8000_get(info->fg, POWER_SUPPLY_PROP_AUTHENTIC) != 1)
		return 2000000;
	if (ln8000_get(info->typec_psy, POWER_SUPPLY_PROP_AUTHENTIC) != 1)
		return 4800000;
	return 6000000;
}

static bool ln8000_battery_ok(struct ln8000_info *info, int vbat, bool entry)
{
	struct power_supply *fg = info->fg;
	int temp = ln8000_get(fg, POWER_SUPPLY_PROP_TEMP);
	int soc = ln8000_get(fg, POWER_SUPPLY_PROP_CAPACITY);

	if (temp < 100 || temp >= 450)
		info->thermal_hold = true;
	else if (temp >= 120 && temp < 430)
		info->thermal_hold = false;
	return !info->thermal_hold && soc >= 0 && soc < 95 &&
	       vbat >= 3500000 && vbat < NABU_FV_UV - (entry ? 50000 : 0) &&
	       ln8000_get(fg, POWER_SUPPLY_PROP_PRESENT) == 1 &&
	       ln8000_get(fg, POWER_SUPPLY_PROP_HEALTH) == POWER_SUPPLY_HEALTH_GOOD &&
	       ln8000_get(info->buck, POWER_SUPPLY_PROP_ONLINE) == 1;
}

static int ln8000_pps_voltage(struct ln8000_info *info, int uv)
{
	int ret;

	if (uv < info->min_uv || uv > NABU_PPS_MAX_UV || uv % NABU_PPS_STEP_UV)
		return -ERANGE;
	ret = ln8000_set(info->typec_psy, POWER_SUPPLY_PROP_VOLTAGE_NOW, uv);
	if (ret)
		return ret;
	info->request_uv = uv;
	info->refresh = jiffies + msecs_to_jiffies(5000);
	return 0;
}

static int ln8000_pps_prepare(struct ln8000_info *info)
{
	struct power_supply *tcpm = info->typec_psy;
	int ret, limit, vbat;

	ret = ln8000_set(info->buck, POWER_SUPPLY_PROP_CHARGE_BEHAVIOUR,
			 POWER_SUPPLY_CHARGE_BEHAVIOUR_INHIBIT_CHARGE);
	if (ret)
		return ret;

	/* Let the gauge sample VBAT without the buck's charging current. */
	msleep(1200);
	if (atomic_read(&info->detached) ||
	    ln8000_get(tcpm, POWER_SUPPLY_PROP_ONLINE) != NABU_FIXED_ONLINE)
		return -ENOTCONN;
	vbat = ln8000_get(info->fg, POWER_SUPPLY_PROP_VOLTAGE_NOW);
	if (!ln8000_battery_ok(info, vbat, true))
		return -ERANGE;

	ret = ln8000_set(tcpm, POWER_SUPPLY_PROP_ONLINE, NABU_PPS_ONLINE);
	if (ret)
		return ret;
	if (ln8000_get(tcpm, POWER_SUPPLY_PROP_ONLINE) != NABU_PPS_ONLINE)
		return -ENOTCONN;

	/* Let the preceding PD exchange finish before another request. */
	usleep_range(60000, 65000);
	if (atomic_read(&info->detached) ||
	    ln8000_get(tcpm, POWER_SUPPLY_PROP_ONLINE) != NABU_PPS_ONLINE)
		return -ENOTCONN;
	info->min_uv = ln8000_get(tcpm, POWER_SUPPLY_PROP_VOLTAGE_MIN);
	limit = ln8000_apdo_limit(ln8000_get(tcpm, POWER_SUPPLY_PROP_VOLTAGE_MAX),
				  ln8000_get(tcpm, POWER_SUPPLY_PROP_CURRENT_MAX));
	if (limit < 0 || info->min_uv <= 0)
		return -EINVAL;
	info->min_uv = max(info->min_uv, 5000000);
	/* Start each session at the fallback limit, even with a verified pack. */
	info->fcc_ua = 2000000;
	info->pump_ua = 1000000;
	ret = ln8000_set(tcpm, POWER_SUPPLY_PROP_CURRENT_NOW, info->pump_ua + NABU_BUCK_UA);
	if (ret)
		return ret;
	/* Let the preceding PD exchange finish before another request. */
	usleep_range(60000, 65000);
	if (atomic_read(&info->detached) ||
	    ln8000_get(tcpm, POWER_SUPPLY_PROP_ONLINE) != NABU_PPS_ONLINE)
		return -ENOTCONN;
	info->adjustments = 0;
	info->taper = 0;
	return ln8000_pps_voltage(info, rounddown(2 * vbat + 400000, NABU_PPS_STEP_UV));
}

/*
 * After unplug, REV_IIN can remain latched in standby across an OTG
 * session. Only rearm at a qualified PPS bias, with the converter off.
 * As on initial probe, reset the detector in standby and recheck.
 */
static int ln8000_rearm(struct ln8000_info *info)
{
	unsigned int ctrl;
	int ret;

	lockdep_assert_held(&info->irq_lock);
	if (ln8000_supply_fault(info))
		return -EIO;
	if (!info->iin_rc)
		return 0;
	if (info->chg_en || !ln8000_idle(info->pwr_status) ||
	    atomic_read(&info->detached) ||
	    ln8000_read_reg(info, LN8000_REG_SYS_CTRL, &ctrl) ||
	    !(ctrl & BIT(LN8000_BIT_STANDBY_EN)) ||
	    ln8000_get(info->typec_psy, POWER_SUPPLY_PROP_ONLINE) != NABU_PPS_ONLINE)
		return -EBUSY;

	ret = ln8000_enable_rcp(info, false);
	if (ret)
		return ret;
	usleep_range(10000, 11000);
	if (ln8000_check_status(info) || !ln8000_idle(info->pwr_status) ||
	    ln8000_fault(info) || atomic_read(&info->detached))
		return -EIO;

	dev_info(info->dev, "reset standby reverse-current detector before PPS\n");
	return 0;
}

static int ln8000_start(struct ln8000_info *info)
{
	int ret;

	lockdep_assert_held(&info->irq_lock);
	ret = ln8000_set_iin_limit(info, info->pump_ua);
	if (ret || atomic_read(&info->detached) ||
	    ln8000_get_iin_limit(info) != info->pump_ua ||
	    ln8000_get_vbat_float(info) != NABU_FV_UV ||
	    ln8000_enable_rcp(info, false) ||
	    ln8000_get(info->typec_psy, POWER_SUPPLY_PROP_ONLINE) != NABU_PPS_ONLINE)
		return -EIO;

	/* A failed write may still have reached the converter. */
	info->chg_en = true;
	ret = ln8000_change_opmode(info, LN8000_OPMODE_SWITCHING);
	if (!ret) {
		usleep_range(10000, 11000);
		ret = ln8000_enable_rcp(info, true);
	}
	if (ret || atomic_read(&info->detached) ||
	    ln8000_get(info->typec_psy, POWER_SUPPLY_PROP_ONLINE) != NABU_PPS_ONLINE ||
	    ln8000_check_status(info) || ln8000_fault(info) ||
	    info->pwr_status != LN8000_MASK_SWITCHING_ENABLED) {
		ln8000_stop(info);
		return -EIO;
	}
	info->deadline = jiffies + msecs_to_jiffies(1500);
	info->ramp_at = jiffies + msecs_to_jiffies(1000);
	mod_delayed_work(system_wq, &info->guard_work, msecs_to_jiffies(100));
	power_supply_changed(info->psy_chg);
	dev_info(info->dev, "PPS direct charging at %d uV, pump limit %d uA\n",
		 info->request_uv, info->pump_ua);
	return 0;
}

static int ln8000_step(struct ln8000_info *info, int vbat, int ibat, int iin)
{
	if (vbat >= NABU_FV_UV - 20000 || ibat > info->fcc_ua ||
	    iin > info->pump_ua || info->vbat_regulated || info->iin_regulated)
		return -1;
	if (vbat < NABU_FV_UV - 40000 && ibat < info->fcc_ua - 100000 &&
	    iin < info->pump_ua - 100000)
		return 1;
	return 0;
}

/* Negotiate headroom before raising IIN. Never hold irq_lock over PD I/O. */
static int ln8000_ramp(struct ln8000_info *info, int target)
{
	struct power_supply *tcpm = info->typec_psy;
	int next = min(target, info->pump_ua + 250000);
	int ret;

	ret = ln8000_set(tcpm, POWER_SUPPLY_PROP_CURRENT_NOW, next + NABU_BUCK_UA);
	if (ret)
		return ret;

	guard(mutex)(&info->irq_lock);
	if (info->aborting || !info->chg_en || atomic_read(&info->detached) ||
	    ln8000_get(tcpm, POWER_SUPPLY_PROP_ONLINE) != NABU_PPS_ONLINE ||
	    ln8000_get(tcpm, POWER_SUPPLY_PROP_CURRENT_NOW) != next + NABU_BUCK_UA ||
	    ln8000_get(tcpm, POWER_SUPPLY_PROP_VOLTAGE_NOW) != info->request_uv ||
	    ln8000_battery_limit(info) < 2 * next ||
	    ln8000_set_iin_limit(info, next) || ln8000_get_iin_limit(info) != next)
		return -EIO;

	info->pump_ua = next;
	info->fcc_ua = 2 * next;
	info->ramp_at = jiffies + msecs_to_jiffies(1000);
	info->refresh = jiffies + msecs_to_jiffies(5000);
	dev_info(info->dev, "PPS pump limit %d uA, target %d uA\n", next, target);
	return 200;
}

/* Return the next polling interval, or a negative error to leave PPS. */
static int ln8000_pps_tick(struct ln8000_info *info, int fg_uv)
{
	struct power_supply *tcpm = info->typec_psy;
	union power_supply_propval ibat;
	int vin, vbat, iin, step, ret, offset, limit, target, die;
	bool ramp = false;

	limit = ln8000_apdo_limit(ln8000_get(tcpm, POWER_SUPPLY_PROP_VOLTAGE_MAX),
				  ln8000_get(tcpm, POWER_SUPPLY_PROP_CURRENT_MAX));
	target = min(limit - NABU_BUCK_UA, ln8000_battery_limit(info) / 2);

	if (ln8000_get(tcpm, POWER_SUPPLY_PROP_ONLINE) != NABU_PPS_ONLINE ||
	    ln8000_get(tcpm, POWER_SUPPLY_PROP_VOLTAGE_NOW) != info->request_uv ||
	    ln8000_get(tcpm, POWER_SUPPLY_PROP_CURRENT_NOW) != info->pump_ua + NABU_BUCK_UA ||
	    target < info->pump_ua ||
	    ln8000_get(info->buck, POWER_SUPPLY_PROP_CHARGE_BEHAVIOUR) !=
			POWER_SUPPLY_CHARGE_BEHAVIOUR_INHIBIT_CHARGE ||
	    power_supply_get_property(info->fg, POWER_SUPPLY_PROP_CURRENT_NOW, &ibat))
		return -ENOTCONN;

	scoped_guard(mutex, &info->irq_lock) {
		if (info->aborting || ln8000_check_status(info) ||
		    ln8000_get_adc_data(info, LN8000_ADC_CH_VIN, &vin) ||
		    ln8000_get_adc_data(info, LN8000_ADC_CH_VBAT, &vbat) ||
		    ln8000_get_adc_data(info, LN8000_ADC_CH_IIN, &iin)) {
			dev_warn(info->dev, "PPS sample failed: abort=%d\n", info->aborting);
			return -EIO;
		}
		if (abs(vbat - fg_uv) > 150000 || vbat < 3500000 || vbat >= NABU_FV_UV ||
		    vin > info->vin_ovp_alarm_th || iin > info->iin_ocp_alarm_th ||
		    abs(vin - info->request_uv) > 800000) {
			dev_warn(info->dev, "PPS range: vin=%d target=%d vbat=%d fg=%d iin=%d\n",
				 vin, info->request_uv, vbat, fg_uv, iin);
			return -ERANGE;
		}
		offset = vin - 2 * vbat;
		if (!info->chg_en) {
			if (++info->adjustments > 60 || !ln8000_idle(info->pwr_status))
				return -ETIMEDOUT;
			if (offset >= 350000 && offset <= 600000) {
				ret = ln8000_rearm(info);
				if (ret)
					return ret;
				return ln8000_start(info) ?: 100;
			}
			step = offset < 350000 ? 1 : -1;
		} else {
			if (ln8000_fault(info) || offset < -50000 ||
			    info->pwr_status != LN8000_MASK_SWITCHING_ENABLED ||
			    ibat.intval > info->fcc_ua + 200000 || iin > info->pump_ua + 150000) {
				dev_warn(info->dev,
					 "PPS stop: mode=%x fault=%d rc=%d vin=%d vbat=%d ibat=%d iin=%d\n",
					 info->pwr_status, ln8000_fault(info), info->iin_rc,
					 vin, vbat, ibat.intval, iin);
				return -EIO;
			}
			info->deadline = jiffies + msecs_to_jiffies(1500);
			vbat = max(vbat, fg_uv);
			if (vbat > NABU_FV_UV - 80000 && ibat.intval < 2300000) {
				if (!info->taper)
					info->taper = jiffies + msecs_to_jiffies(25000);
				else if (time_after_eq(jiffies, info->taper))
					return -ENODATA;
			} else {
				info->taper = 0;
			}
			step = ln8000_step(info, vbat, ibat.intval, iin);
			if (info->pump_ua > 1000000 || target > info->pump_ua) {
				if (ln8000_get_adc_data(info, LN8000_ADC_CH_DIETEMP, &die) ||
				    die < 0 || die >= 800)
					return -ERANGE;
				ramp = target > info->pump_ua && die < 700 &&
				       time_after_eq(jiffies, info->ramp_at) &&
				       vbat < NABU_FV_UV - 80000 && !info->vbat_regulated &&
				       iin >= 100000 && iin <= info->pump_ua &&
				       ibat.intval <= info->fcc_ua;
			}
		}
	}
	if (READ_ONCE(info->aborting) || atomic_read(&info->detached))
		return -ENOTCONN;
	if (ramp)
		return ln8000_ramp(info, target);
	if (step || time_after_eq(jiffies, info->refresh)) {
		ret = ln8000_pps_voltage(info, info->request_uv + step * NABU_PPS_STEP_UV);
		if (ret)
			return ret;
	}
	return !READ_ONCE(info->chg_en) ? 100 : step ? 200 : 500;
}

static int ln8000_restore(struct ln8000_info *info)
{
	int ret;

	scoped_guard(mutex, &info->irq_lock) {
		WRITE_ONCE(info->aborting, true);
		ret = ln8000_stop(info);
		if (ret)
			return ret;
	}
	ret = ln8000_get(info->typec_psy, POWER_SUPPLY_PROP_ONLINE);
	if (ret < 0)
		return ret;
	if (ret == NABU_PPS_ONLINE) {
		ret = ln8000_set(info->typec_psy, POWER_SUPPLY_PROP_ONLINE, NABU_FIXED_ONLINE);
		if (ret)
			return ret;
		ret = ln8000_get(info->typec_psy, POWER_SUPPLY_PROP_ONLINE);
		if (ret < 0 || ret == NABU_PPS_ONLINE)
			return -EAGAIN;
	}
	ret = ln8000_set(info->buck, POWER_SUPPLY_PROP_CHARGE_BEHAVIOUR,
			 POWER_SUPPLY_CHARGE_BEHAVIOUR_AUTO);
	if (!ret) {
		WRITE_ONCE(info->session, false);
		pm_relax(info->dev);
	}
	return ret;
}

static void ln8000_charge_work(struct work_struct *work)
{
	struct ln8000_info *info = container_of(work, struct ln8000_info, charge_work.work);
	struct power_supply *tcpm = info->typec_psy;
	int online, type, vbat, delay = 0, ret;

	if (READ_ONCE(info->suspended))
		return;

	online = ln8000_get(tcpm, POWER_SUPPLY_PROP_ONLINE);
	type = ln8000_get(tcpm, POWER_SUPPLY_PROP_USB_TYPE);
	if (info->usb_present != (online > 0)) {
		WRITE_ONCE(info->usb_present, online > 0);
		power_supply_changed(info->psy_chg);
	}

	if (atomic_xchg(&info->detached, 0) || !online) {
		WRITE_ONCE(info->blocked, false);
		info->settle = 0;
		if (info->session)
			goto restore;
		if (!online)
			return;
	}

	if (info->session && READ_ONCE(info->aborting))
		goto restore;
	if (online <= 0 || (type != POWER_SUPPLY_USB_TYPE_PD_PPS &&
			    type != POWER_SUPPLY_USB_TYPE_PD_PPS_SPR_AVS)) {
		info->settle = 0;
		if (!info->session)
			return;
		goto fail;
	}
	if (!info->session && (READ_ONCE(info->blocked) || online != NABU_FIXED_ONLINE))
		return;

	vbat = ln8000_get(info->fg, POWER_SUPPLY_PROP_VOLTAGE_NOW);
	if (!ln8000_battery_ok(info, vbat, !info->session)) {
		info->settle = 0;
		if (info->session)
			goto fail;
		delay = 5000;
		goto requeue;
	}

	if (!info->session) {
		if (!info->settle)
			info->settle = jiffies + msecs_to_jiffies(5000);
		if (time_before(jiffies, info->settle)) {
			delay = 500;
			goto requeue;
		}
		pm_stay_awake(info->dev);
		WRITE_ONCE(info->session, true);
		WRITE_ONCE(info->aborting, false);
		ret = ln8000_pps_prepare(info);
		if (ret) {
			dev_warn(info->dev, "PPS preparation failed: %d\n", ret);
			goto fail;
		}
		delay = 200;
	} else {
		delay = ln8000_pps_tick(info, vbat);
		if (delay < 0) {
			dev_info(info->dev, "leaving PPS: %d\n", delay);
			goto fail;
		}
	}
	goto requeue;

fail:
	WRITE_ONCE(info->blocked, !info->thermal_hold);
restore:
	info->settle = 0;
	ret = ln8000_restore(info);
	delay = ret ? 100 : 1000;
requeue:
	if (!READ_ONCE(info->suspended))
		schedule_delayed_work(&info->charge_work, msecs_to_jiffies(delay));
}

static int ln8000_charger_get_property(struct power_supply *psy,
				       enum power_supply_property prop,
				       union power_supply_propval *val)
{
	struct ln8000_info *info = power_supply_get_drvdata(psy);
	unsigned int sts;
	int ret;

	guard(mutex)(&info->irq_lock);
	switch (prop) {
	case POWER_SUPPLY_PROP_ONLINE:
	case POWER_SUPPLY_PROP_STATUS:
		ret = ln8000_read_reg(info, LN8000_REG_SYS_STS, &sts);
		if (ret)
			return ret;
		if (prop == POWER_SUPPLY_PROP_ONLINE) {
			if (!ln8000_idle(sts) && !(sts & LN8000_MASK_SWITCHING_ENABLED))
				return -EBUSY;
			val->intval = !ln8000_idle(sts) || info->chg_en;
		} else if (info->chg_en && (sts & LN8000_MASK_SWITCHING_ENABLED)) {
			val->intval = POWER_SUPPLY_STATUS_CHARGING;
		} else {
			val->intval = READ_ONCE(info->usb_present) ?
				POWER_SUPPLY_STATUS_NOT_CHARGING : POWER_SUPPLY_STATUS_DISCHARGING;
		}
		return 0;
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = READ_ONCE(info->usb_present);
		return 0;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		return ln8000_get_adc_data(info, LN8000_ADC_CH_IIN, &val->intval);
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		return ln8000_get_adc_data(info, LN8000_ADC_CH_VIN, &val->intval);
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		val->intval = ln8000_get_vbat_float(info);
		return val->intval < 0 ? val->intval : 0;
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		val->intval = ln8000_get_iin_limit(info);
		return val->intval < 0 ? val->intval : 0;
	case POWER_SUPPLY_PROP_MODEL_NAME:
		val->strval = "ln8000";
		return 0;
	default:
		return -EINVAL;
	}
}

static enum power_supply_property ln8000_charger_props[] = {
    POWER_SUPPLY_PROP_PRESENT,
    POWER_SUPPLY_PROP_ONLINE,
    POWER_SUPPLY_PROP_STATUS,
    POWER_SUPPLY_PROP_CURRENT_NOW,
    POWER_SUPPLY_PROP_VOLTAGE_NOW,
    POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE,
    POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT,
    POWER_SUPPLY_PROP_MODEL_NAME,
};

/**
 * Support IRQ interface 
 */
static int ln8000_read_int_value(struct ln8000_info *info, u32 *reg_val)
{
    int ret;

	ret = ln8000_update_reg(info, LN8000_REG_TIMER_CTRL, BIT(0), BIT(0));
	if (ret)
		return ret;
	usleep_range(1000, 1500);
	ret = ln8000_read_reg(info, LN8000_REG_INT1, reg_val);
	if (ln8000_update_reg(info, LN8000_REG_TIMER_CTRL, BIT(0), 0))
		return -EIO;
	return ret;
}

static irqreturn_t ln8000_interrupt_handler(int irq, void *data)
{
	struct ln8000_info *info = data;
	unsigned int cause;
	int ret;

	guard(mutex)(&info->irq_lock);
	ret = ln8000_read_int_value(info, &cause);
	if (info->chg_en && (ret || (cause & LN8000_MASK_REV_CURR_INT) ||
			     ln8000_check_status(info) || ln8000_fault(info) ||
			     info->pwr_status != LN8000_MASK_SWITCHING_ENABLED)) {
		dev_warn_ratelimited(info->dev, "IRQ stop: cause=%x mode=%x fault=%d\n",
				     ret ? 0 : cause, info->pwr_status, ln8000_fault(info));
		WRITE_ONCE(info->aborting, true);
		WRITE_ONCE(info->blocked, true);
		ln8000_stop(info);
		mod_delayed_work(system_wq, &info->charge_work, 0);
	}
	return IRQ_HANDLED;
}

static int ln8000_irq_init(struct ln8000_info *info)
{
	const struct ln8000_platform_data *pdata = info->pdata;
	u8 mask = LN8000_MASK_ADC_DONE_INT | LN8000_MASK_TIMER_INT;
	unsigned int cause;
	int ret;

	if (pdata->irq_gpio) {
		ret = gpiod_to_irq(pdata->irq_gpio);
		if (ret < 0)
			return ret;
		info->client->irq = ret;
	}

	/* Keep fault, mode and reverse-current interrupts unmasked. */
	if (pdata->tdie_prot_disable && pdata->tdie_reg_disable)
		mask |= LN8000_MASK_TEMP_INT;
	if (pdata->iin_reg_disable && pdata->vbat_reg_disable)
		mask |= LN8000_MASK_CHARGE_PHASE_INT;
	if (pdata->tbat_mon_disable && pdata->tbus_mon_disable)
		mask |= LN8000_MASK_NTC_PROT_INT;
	ret = ln8000_write_reg(info, LN8000_REG_INT1_MSK, mask);
	if (ret)
		return ret;
	return ln8000_read_int_value(info, &cause);
}

static const struct of_device_id ln8000_dt_match[] = {
    { .compatible = "lionsemi,ln8000" },
    { },
};
MODULE_DEVICE_TABLE(of, ln8000_dt_match);

static const struct regmap_config ln8000_regmap_config = {
    .reg_bits	= 8,
    .val_bits	= 8,
    .max_register	= LN8000_REG_MAX,
};

static int ln8000_parse_dt(struct ln8000_info *info)
{
    struct device *dev = info->dev;
    struct ln8000_platform_data *pdata = info->pdata;
    struct device_node *np = dev->of_node;
    u32 prop;
    int ret;

	if (!np)
		return -EINVAL;

	if (!info->client->irq) {
		pdata->irq_gpio = devm_gpiod_get(dev, "irq", GPIOD_IN);
		if (IS_ERR(pdata->irq_gpio))
			return PTR_ERR(pdata->irq_gpio);
	}

    /* device configuration */
    ret = of_property_read_u32(np, "ln8000_charger,bat-ovp-threshold", &prop);
    LN8000_PARSE_PROP(ret, pdata, bat_ovp_th, (prop*1000/*uV*/), LN8000_BAT_OVP_DEFAULT);
    ret = of_property_read_u32(np, "ln8000_charger,bat-ovp-alarm-threshold", &prop);
    LN8000_PARSE_PROP(ret, pdata, bat_ovp_alarm_th, (prop*1000/*uV*/), 0);
    ret = of_property_read_u32(np, "ln8000_charger,bus-ovp-threshold", &prop);
    LN8000_PARSE_PROP(ret, pdata, bus_ovp_th, (prop*1000/*uV*/), LN8000_BUS_OVP_DEFAULT);
    ret = of_property_read_u32(np, "ln8000_charger,bus-ovp-alarm-threshold", &prop);
    LN8000_PARSE_PROP(ret, pdata, bus_ovp_alarm_th, (prop*1000/*uA*/), 0);
    ret = of_property_read_u32(np, "ln8000_charger,bus-ocp-threshold", &prop);
    LN8000_PARSE_PROP(ret, pdata, bus_ocp_th, (prop*1000/*uA*/), LN8000_BUS_OCP_DEFAULT);
    ret = of_property_read_u32(np, "ln8000_charger,bus-ocp-alarm-threshold", &prop);
    LN8000_PARSE_PROP(ret, pdata, bus_ocp_alarm_th, (prop*1000/*uA*/), 0);
    ret = of_property_read_u32(np, "ln8000_charger,ntc-alarm-cfg", &prop);
    LN8000_PARSE_PROP(ret, pdata, ntc_alarm_cfg, prop, LN8000_NTC_ALARM_CFG_DEFAULT);

    /* protection/alarm disable (defaults to enable) */
    pdata->vbat_ovp_disable     = of_property_read_bool(np, "ln8000_charger,vbat-ovp-disable");
    pdata->vbat_reg_disable     = of_property_read_bool(np, "ln8000_charger,vbat-reg-disable");
    pdata->iin_ocp_disable      = of_property_read_bool(np, "ln8000_charger,iin-ocp-disable");
    pdata->iin_reg_disable      = of_property_read_bool(np, "ln8000_charger,iin-reg-disable");
    pdata->tbus_mon_disable     = of_property_read_bool(np, "ln8000_charger,tbus-mon-disable");
    pdata->tbat_mon_disable     = of_property_read_bool(np, "ln8000_charger,tbat-mon-disable");
    pdata->tdie_prot_disable    = of_property_read_bool(np, "ln8000_charger,tdie-prot-disable");
    pdata->tdie_reg_disable     = of_property_read_bool(np, "ln8000_charger,tdie-reg-disable");
    pdata->revcurr_prot_disable = of_property_read_bool(np, "ln8000_charger,revcurr-prot-disable");

    ln_info("vbat_ovp_disable = %d\n", pdata->vbat_ovp_disable);
    ln_info("vbat_reg_disable = %d\n", pdata->vbat_reg_disable);
    ln_info("iin_ocp_disable = %d\n", pdata->iin_ocp_disable);
    ln_info("iin_reg_disable = %d\n", pdata->iin_reg_disable);
    ln_info("tbus_mon_disable = %d\n", pdata->tbus_mon_disable);
    ln_info("tbat_mon_disable = %d\n", pdata->tbat_mon_disable);
    ln_info("tdie_prot_disable = %d\n", pdata->tdie_prot_disable);
    ln_info("tdie_reg_disable = %d\n", pdata->tdie_reg_disable);
    ln_info("revcurr_prot_disable = %d\n", pdata->revcurr_prot_disable);

    return 0;
}

static int ln8000_psy_register(struct ln8000_info *info)
{
    info->psy_cfg.drv_data = info;
    info->psy_cfg.fwnode   = dev_fwnode(&info->client->dev);
    info->psy_desc.name 		= "ln8000-charger";
    info->psy_desc.type 		= POWER_SUPPLY_TYPE_MAINS;
    info->psy_desc.properties	= ln8000_charger_props;
    info->psy_desc.num_properties = ARRAY_SIZE(ln8000_charger_props);
    info->psy_desc.get_property	= ln8000_charger_get_property;
    info->psy_chg = devm_power_supply_register(&info->client->dev, &info->psy_desc, &info->psy_cfg);
    if (IS_ERR(info->psy_chg)) {
       ln_err("failed to register power supply\n");
       return PTR_ERR(info->psy_chg);
    }

    ln_info("successfully registered power supply\n");

    return 0;
}

static int ln8000_notifier_call(struct notifier_block *nb, unsigned long event, void *data)
{
	struct ln8000_info *info = container_of(nb, struct ln8000_info, nb);
	int online;

	if (data != info->typec_psy || event != PSY_EVENT_PROP_CHANGED)
		return NOTIFY_DONE;

	online = ln8000_get(info->typec_psy, POWER_SUPPLY_PROP_ONLINE);
	if (!online)
		atomic_set(&info->detached, 1);
	/* Our own PPS requests also generate notifications. */
	if (!READ_ONCE(info->suspended) &&
	    (!READ_ONCE(info->session) || !online ||
	     (online != NABU_PPS_ONLINE && !READ_ONCE(info->aborting))))
		mod_delayed_work(system_wq, &info->charge_work, 0);
	return NOTIFY_OK;
}

static int ln8000_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct ln8000_info *info;
	int ret;

	info = devm_kzalloc(dev, sizeof(*info), GFP_KERNEL);
	if (!info)
		return -ENOMEM;
	info->dev = dev;
	info->client = client;
	info->pdata = devm_kzalloc(dev, sizeof(*info->pdata), GFP_KERNEL);
	if (!info->pdata)
		return -ENOMEM;
	ret = ln8000_parse_dt(info);
	if (ret)
		return ret;
	info->regmap = devm_regmap_init_i2c(client, &ln8000_regmap_config);
	if (IS_ERR(info->regmap))
		return PTR_ERR(info->regmap);
	mutex_init(&info->data_lock);
	mutex_init(&info->i2c_lock);
	mutex_init(&info->irq_lock);
	INIT_DELAYED_WORK(&info->charge_work, ln8000_charge_work);
	INIT_DELAYED_WORK(&info->guard_work, ln8000_guard_work);
	i2c_set_clientdata(client, info);

	ret = i2c_smbus_read_byte_data(client, LN8000_REG_DEVICE_ID);
	if (ret < 0)
		return dev_err_probe(dev, ret, "cannot read device ID\n");
	ret = ln8000_change_opmode(info, LN8000_OPMODE_STANDBY);
	if (ret)
		return ret;

	info->typec_psy = devm_power_supply_get_by_reference(dev, "usb-tcpm");
	if (IS_ERR_OR_NULL(info->typec_psy))
		return dev_err_probe(dev, PTR_ERR_OR_ZERO(info->typec_psy) ?: -EPROBE_DEFER,
				     "waiting for TCPM\n");
	info->buck = devm_power_supply_get_by_reference(dev, "xiaomi,switch-charger");
	if (IS_ERR_OR_NULL(info->buck))
		return dev_err_probe(dev, PTR_ERR_OR_ZERO(info->buck) ?: -EPROBE_DEFER,
				     "waiting for SMB5\n");
	info->fg = devm_power_supply_get_by_reference(dev, "fuel-gauge");
	if (IS_ERR_OR_NULL(info->fg))
		return dev_err_probe(dev, PTR_ERR_OR_ZERO(info->fg) ?: -EPROBE_DEFER,
				     "waiting for fuel gauge\n");

	ret = ln8000_init_device(info);
	if (ret)
		return dev_err_probe(dev, ret, "cannot configure protection\n");
	ret = ln8000_irq_init(info);
	if (ret)
		return ret;
	if (client->irq <= 0)
		return dev_err_probe(dev, -EINVAL, "missing protection interrupt\n");
	ret = devm_request_threaded_irq(dev, client->irq, NULL, ln8000_interrupt_handler,
					IRQF_TRIGGER_FALLING | IRQF_ONESHOT, "ln8000", info);
	if (ret)
		return ret;
	ret = devm_device_init_wakeup(dev);
	if (ret)
		return ret;
	ret = ln8000_psy_register(info);
	if (ret)
		return ret;
	info->nb.notifier_call = ln8000_notifier_call;
	ret = power_supply_reg_notifier(&info->nb);
	if (ret)
		return ret;
	schedule_delayed_work(&info->charge_work, 0);
	return 0;
}

static void ln8000_shutdown(struct i2c_client *client)
{
	struct ln8000_info *info = i2c_get_clientdata(client);
	int i;

	if (info->stopping)
		return;
	info->stopping = true;
	WRITE_ONCE(info->suspended, true);
	power_supply_unreg_notifier(&info->nb);
	disable_irq(client->irq);
	disable_delayed_work_sync(&info->charge_work);
	disable_delayed_work_sync(&info->guard_work);
	for (i = 0; info->session && i < 3; i++) {
		if (!ln8000_restore(info))
			break;
		msleep(100);
	}
	if (info->session)
		dev_err(info->dev, "failed to restore charging at shutdown\n");
}

#if defined(CONFIG_PM)
static int ln8000_suspend(struct device *dev)
{
	struct ln8000_info *info = dev_get_drvdata(dev);

	WRITE_ONCE(info->suspended, true);
	cancel_delayed_work_sync(&info->charge_work);
	if (info->session) {
		WRITE_ONCE(info->suspended, false);
		mod_delayed_work(system_wq, &info->charge_work, 0);
		return -EBUSY;
	}
	disable_irq(info->client->irq);
	return 0;
}

static int ln8000_resume(struct device *dev)
{
	struct ln8000_info *info = dev_get_drvdata(dev);

	enable_irq(info->client->irq);
	WRITE_ONCE(info->suspended, false);
	mod_delayed_work(system_wq, &info->charge_work, 0);
	return 0;
}

static const struct dev_pm_ops ln8000_pm_ops = {
    .suspend    = ln8000_suspend,
    .resume		= ln8000_resume,
};
#endif

static struct i2c_driver ln8000_driver = {
    .driver   = {
        .name = "ln8000_charger",
        .owner = THIS_MODULE,
        .of_match_table = of_match_ptr(ln8000_dt_match),
#if defined(CONFIG_PM)
        .pm   = &ln8000_pm_ops,
#endif
    },
    .probe    = ln8000_probe,
	.remove   = ln8000_shutdown,
    .shutdown = ln8000_shutdown,
};
module_i2c_driver(ln8000_driver);

MODULE_AUTHOR("sungdae choi<sungdae@lionsemi.com>");
MODULE_DESCRIPTION("LIONSEMI LN8000 charger driver");
MODULE_LICENSE("GPL v2");
MODULE_VERSION("0.3.0");
