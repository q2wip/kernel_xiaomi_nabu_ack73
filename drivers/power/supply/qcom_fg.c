// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) 2020, The Linux Foundation. All rights reserved. */

#include <linux/delay.h>
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/nvmem-consumer.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/property.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>
#include <linux/string.h>
#include <linux/timekeeping.h>
#include <linux/types.h>
#include <linux/unaligned.h>
#include <linux/workqueue.h>
#include <soc/qcom/qcom-spmi-pmic.h>

/* SOC */
#define BATT_MONOTONIC_SOC		0x009
#define BATT_CAPACITY_MAX		100
#define FULL_SOC_RAW			0xff
#define FULL_SOC_REPORT_THR		250

/* BATT */
#define PARAM_ADDR_BATT_TEMP		0x150
#define BATT_INFO_JEITA_COLD		0x162
#define BATT_INFO_JEITA_COOL		0x163
#define BATT_INFO_JEITA_WARM		0x164
#define BATT_INFO_JEITA_HOT		0x165
#define PARAM_ADDR_BATT_VOLTAGE		0x1a0
#define PARAM_ADDR_BATT_VOLTAGE_CP	0x1a6
#define PARAM_ADDR_BATT_CURRENT		0x1a2
#define PARAM_ADDR_BATT_CURRENT_CP	0x1a8

/* RRADC */
#define ADC_RR_BATT_THERM_CFG		0x281
#define BATT_THERM_PULL_UP_MASK		GENMASK(1, 0)
#define BATT_THERM_PULL_UP_100K		2
#define ADC_RR_BATT_THERM_FREQ		0x282
#define ADC_RR_BATT_TEMP_LSB		0x288

/* MEMIF */
#define MEM_INTF_STS(chip)			(chip->ops->memif_base + 0x10)
#define MEM_IF_INT_RT_STS(chip)			(chip->ops->memif_base + 0x10)
#define MEM_IF_MEM_ARB_CFG(chip)		(chip->ops->memif_base + 0x40)
#define MEM_INTF_CFG(chip)			(chip->ops->memif_base + 0x50)
#define MEM_INTF_CTL(chip)			(chip->ops->memif_base + 0x51)
#define MEM_INTF_IMA_CFG(chip)			(chip->ops->memif_base + 0x52)
#define MEM_INTF_IMA_EXP_STS(chip)		(chip->ops->memif_base + 0x55)
#define MEM_INTF_IMA_HW_STS(chip)		(chip->ops->memif_base + 0x56)
#define MEM_INTF_IMA_ERR_STS(chip)		(chip->ops->memif_base + 0x5f)
#define MEM_INTF_IMA_BYTE_EN(chip)		(chip->ops->memif_base + 0x60)
#define MEM_INTF_ADDR_LSB(chip)			(chip->ops->memif_base + 0x61)
#define MEM_INTF_RD_DATA0(chip)			(chip->ops->memif_base + 0x67)
#define MEM_INTF_WR_DATA0(chip)			(chip->ops->memif_base + 0x63)
#define MEM_IF_DMA_STS(chip)			(chip->ops->memif_base + 0x70)
#define MEM_IF_DMA_CTL(chip)			(chip->ops->memif_base + 0x71)

/* Gen4 DMA/SRAM and battery-profile constants */
#define GEN4_FG_DMA0_BASE			0x4400
#define GEN4_FG_DMA1_BASE			0x4500
#define GEN4_FG_DMA2_BASE			0x4600
#define GEN4_FG_DMA3_BASE			0x4700
#define GEN4_FG_DMA4_BASE			0x4800
#define GEN4_FG_DMA5_BASE			0x4900
#define SRAM_ADDR_OFFSET			0x20
#define FG_GEN4_NUM_PARTITIONS			6
#define FG_GEN4_BYTES_PER_WORD			2
#define GEN4_MEM_GNT_BIT			BIT(3)
#define MEM_ARB_REQ_BIT				BIT(0)
#define MEM_ARB_LO_LATENCY_EN_BIT		BIT(1)
#define MEM_CLR_LOG_BIT				BIT(2)
#define ADDR_KIND_BIT				BIT(1)
#define IACS_SLCT_BIT				BIT(5)
#define DMA_READ_ERROR_BIT			BIT(2)
#define DMA_WRITE_ERROR_BIT			BIT(1)
#define DMA_CLEAR_LOG_BIT			BIT(0)
#define BATT_INFO_PEEK_MUX4			0x1ee
#define BATT_INFO_PEEK_RD			0x1ef
#define ALG_ACTIVE_PEEK_CFG			0xac
#define ALG_ACTIVE_BIT				BIT(3)

#define BATT_THERM_CONFIG_WORD			3
#define BATT_THERM_COEFF_WORD			4
#define BATT_TEMP_WORD				328
#define NOM_CAP_WORD				271
#define ACT_BATT_CAP_WORD_V1			285
#define ACT_BATT_CAP_WORD_V2			287
#define CYCLE_COUNT_WORD			291
#define PROFILE_LOAD_WORD			65
#define PROFILE_INTEGRITY_WORD			299
#define PROFILE_LEN				416
#define PROFILE_LOAD_BIT			BIT(0)
#define BOOTLOADER_LOAD_BIT			BIT(1)
#define BOOTLOADER_RESTART_BIT			BIT(2)
#define HLOS_RESTART_BIT			BIT(3)
#define FIRST_PROFILE_LOAD_BIT			BIT(4)
#define PROFILE_COMP_LEN			24
#define SYS_CONFIG_WORD				60
#define FIRST_LOG_CURRENT_V2_WORD		471
#define BATT_SOC_RESTART_OFF			0x48
#define RESTART_GO_BIT				BIT(0)
#define BATT_SOC_WORD_V1			449
#define BATT_SOC_WORD_V2			455
#define CC_SOC_SW_WORD_V1			458
#define CC_SOC_SW_WORD_V2			464
#define CC_SOC_WORD_V1				460
#define CC_SOC_WORD_V2				466
#define ESR_CAL_SOC_MIN_WORD			10
#define ESR_CAL_THRESH_WORD			11
#define ESR_PULSE_THRESH_WORD			12
#define ESR_TIMER_DISCHG_WORD			17
#define ESR_TIMER_CHG_WORD			18
#define CUTOFF_CURR_WORD			19
#define CUTOFF_VOLT_WORD			20
#define SYS_TERM_CURR_WORD			22
#define KI_COEFF_LOW_CHG_WORD			28
#define KI_COEFF_LOW_CHG_OFFSET			0
#define KI_COEFF_MED_CHG_WORD			28
#define KI_COEFF_MED_CHG_OFFSET			1
#define KI_COEFF_HI_CHG_WORD			29
#define KI_COEFF_HI_CHG_OFFSET			0
#define KI_COEFF_LO_MED_CHG_THR_WORD		29
#define KI_COEFF_LO_MED_CHG_THR_OFFSET		1
#define KI_COEFF_MED_HI_CHG_THR_WORD		30
#define KI_COEFF_MED_HI_CHG_THR_OFFSET		0
#define VBATT_LOW_WORD				35

#define SDAM_COOKIE_OFFSET			0x80
#define SDAM_CYCLE_COUNT_OFFSET			0x81
#define SDAM_CAP_LEARN_OFFSET			0x91
#define SDAM_CYCLE_VALID_OFFSET			0x93
#define SDAM_COOKIE				0xa5
#define SDAM_CYCLE_VALID			0xc35a
#define FG_CYCLE_BUCKET_COUNT			8
#define FG_CYCLE_BUCKET_SOC_RAW			(256 / FG_CYCLE_BUCKET_COUNT)
#define CC_SOC_30BIT				0x3fffffff
#define CC_SOC_MAX				0x3fffffff
#define CENTI_FULL_SOC				10000
#define BATT_SOC_32BIT				0xffffffffU
#define DEFAULT_CL_MIN_TEMP_DECIDEGC		150
#define DEFAULT_CL_MAX_TEMP_DECIDEGC		500
#define QCOM_FG_NOMINAL_VOLTAGE_FLOOR_UV	3700000
#define FG_STATUS_CURRENT_THRESH_UA		150000
#define FG_STATUS_POLL_MS			2000
#define FG_SOC_MONITOR_MS			10000

/* SRAM addresses */
#define TEMP_THRESHOLD			0x454
#define BATT_TEMP			0x550
#define BATT_VOLTAGE_CURRENT		0x5cc

#define BATT_TEMP_LSB_MASK		GENMASK(7, 0)
#define BATT_TEMP_MSB_MASK		GENMASK(2, 0)

#define BATT_TEMP_JEITA_COLD		100
#define BATT_TEMP_JEITA_COOL		50
#define BATT_TEMP_JEITA_WARM		400
#define BATT_TEMP_JEITA_HOT		450

#define MEM_INTF_AVAIL			BIT(0)
#define MEM_INTF_CTL_BURST		BIT(7)
#define MEM_INTF_CTL_WR_EN		BIT(6)
#define RIF_MEM_ACCESS_REQ		BIT(7)

#define MEM_IF_TIMEOUT_MS		5000
#define SRAM_ACCESS_RELEASE_DELAY_MS	500
#define FG_MAX_READ_TRIES		5

struct qcom_fg_chip;

struct qcom_fg_ops {
	int (*get_capacity)(struct qcom_fg_chip *chip, int *);
	int (*get_temperature)(struct qcom_fg_chip *chip, int *);
	int (*get_current)(struct qcom_fg_chip *chip, int *);
	int (*get_voltage)(struct qcom_fg_chip *chip, int *);
	int (*get_temp_threshold)(struct qcom_fg_chip *chip,
			enum power_supply_property psp, int *);
	int (*set_temp_threshold)(struct qcom_fg_chip *chip,
			enum power_supply_property psp, int);

	short memif_base;
};

struct fg_dma_partition {
	u16 partition_start;
	u16 partition_end;
	u16 spmi_addr_base;
};

struct qcom_fg_chip {
	struct power_supply_desc batt_desc;
	bool nabu;
	bool packs_verified;
	bool therm_ready;
	bool soc_tracking;
	struct device *dev;
	unsigned int base;
	struct regmap *regmap;
	const struct qcom_fg_ops *ops;
	struct notifier_block nb;

	bool gen4;
	bool gen4_sram_ok;
	bool v1_layout;
	bool v1_dma_wa;
	bool nb_registered;
	bool soc_ready_irq;

	u16 batt_soc_word;
	u16 cc_soc_sw_word;
	u16 cc_soc_word;
	u16 act_batt_cap_word;

	struct power_supply *batt_psy;
	struct power_supply_battery_info *batt_info;
	struct power_supply *chg_psy;
	int status;
	bool report_full;
	int input_present;
	bool charge_done;
	struct delayed_work status_changed_work;
	struct delayed_work soc_monitor_work;

	struct completion soc_ready;

	/* Smoothed capacity state */
	struct mutex soc_lock;
	time64_t soc_sample_sec;
	time64_t soc_change_sec;
	int raw_soc;
	int batt_soc;
	unsigned long last_soc_change_jiffies;
	bool update_now;

	/* Battery profile / learned capacity */
	struct nvmem_device *nvmem;
	struct mutex dma_lock;
	struct mutex cl_lock;
	struct mutex cycle_lock;
	s64 nom_cap_uah;
	s64 learned_cap_uah;
	int nom_voltage_uv;
	const char *manufacturer;
	const char *model_name;
	bool cl_active;
	int cl_init_cc_soc_sw;
	int cl_init_batt_soc_cp;
	s64 cl_init_cap_uah;
	int cl_max_start_soc;
	int cl_max_cap_inc;
	int cl_max_cap_dec;
	int cl_min_temp;
	int cl_max_temp;

	/* Cycle count buckets */
	u16 cycle_count[FG_CYCLE_BUCKET_COUNT];
	bool cycle_started[FG_CYCLE_BUCKET_COUNT];
	u8 cycle_last_soc[FG_CYCLE_BUCKET_COUNT];
	int cycle_last_bucket;

	struct completion sram_access_granted;
	struct completion sram_access_revoked;
	struct workqueue_struct *sram_wq;
	struct delayed_work sram_release_access_work;
	spinlock_t sram_request_lock;
	spinlock_t sram_rw_lock;
	int sram_requests;
};

static int qcom_fg_gen4_get_charge_counter(struct qcom_fg_chip *chip,
					   int *val);
static int qcom_fg_gen4_get_cycle_count(struct qcom_fg_chip *chip,
					int *count);
static int qcom_fg_read_charger_state(struct qcom_fg_chip *chip,
				      int *chg_status, bool *online);
static int qcom_fg_compute_status(struct qcom_fg_chip *chip,
				  int chg_status, bool online);

/************************
 * IO FUNCTIONS
 * **********************/

/**
 * @brief qcom_fg_read() - Read multiple registers with regmap_bulk_read
 *
 * @param chip Pointer to chip
 * @param val Pointer to read values into
 * @param addr Address to read from
 * @param len Number of registers (bytes) to read
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_read(struct qcom_fg_chip *chip, u8 *val, u16 addr, int len)
{
	if (((chip->base + addr) & 0xff00) == 0)
		return -EINVAL;

	dev_vdbg(chip->dev, "%s: Reading 0x%x bytes from 0x%x", __func__, len, addr);

	return regmap_bulk_read(chip->regmap, chip->base + addr, val, len);
}

/**
 * @brief qcom_fg_write() - Write multiple registers with regmap_bulk_write
 *
 * @param chip Pointer to chip
 * @param val Pointer to write values from
 * @param addr Address to write to
 * @param len Number of registers (bytes) to write
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_write(struct qcom_fg_chip *chip, u8 *val, u16 addr, int len)
{
	bool sec_access = (addr & 0xff) > 0xd0;
	u8 sec_addr_val = 0xa5;
	int ret;

	if (((chip->base + addr) & 0xff00) == 0)
			return -EINVAL;

	dev_vdbg(chip->dev, "%s: Writing 0x%x to 0x%x", __func__, *val, addr);

	if (sec_access) {
		ret = regmap_bulk_write(chip->regmap,
				((chip->base + addr) & 0xff00) | 0xd0,
				&sec_addr_val, 1);
		if (ret)
			return ret;
	}

	return regmap_bulk_write(chip->regmap, chip->base + addr, val, len);
}

/**
 * @brief qcom_fg_masked_write() - like qcom_fg_write but applies
 * a mask first.
 *
 * @param chip Pointer to chip
 * @param val Pointer to write values from
 * @param addr Address to write to
 * @param len Number of registers (bytes) to write
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_masked_write(struct qcom_fg_chip *chip, u16 addr, u8 mask, u8 val)
{
	u8 reg;
	int ret;

	ret = qcom_fg_read(chip, &reg, addr, 1);
	if (ret)
		return ret;

	reg &= ~mask;
	reg |= val & mask;

	return qcom_fg_write(chip, &reg, addr, 1);
}

/************************
 * SRAM FUNCTIONS
 * **********************/

/**
 * @brief qcom_fg_sram_check_access() - Check if SRAM is accessible
 *
 * @param chip Pointer to chip
 * @return bool true if accessible, false otherwise
 */
static bool qcom_fg_sram_check_access(struct qcom_fg_chip *chip)
{
	u8 mem_if_status;
	int ret;

	ret = qcom_fg_read(chip, &mem_if_status,
		MEM_INTF_STS(chip), 1);

	if (ret || !(mem_if_status & MEM_INTF_AVAIL))
		return false;

	ret = qcom_fg_read(chip, &mem_if_status,
		MEM_INTF_CFG(chip), 1);

	if (ret)
		return false;

	return !!(mem_if_status & RIF_MEM_ACCESS_REQ);
}

/**
 * @brief qcom_fg_sram_request_access() - Request access to SRAM and wait for it
 * 
 * @param chip Pointer to chip
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_sram_request_access(struct qcom_fg_chip *chip)
{
	bool sram_accessible;
	int ret;

	spin_lock(&chip->sram_request_lock);

	sram_accessible = qcom_fg_sram_check_access(chip);

	dev_vdbg(chip->dev, "Requesting SRAM access, current state: %d, requests: %d\n",
		sram_accessible, chip->sram_requests);

	if (!sram_accessible && chip->sram_requests == 0) {
		ret = qcom_fg_masked_write(chip, MEM_INTF_CFG(chip),
				RIF_MEM_ACCESS_REQ, RIF_MEM_ACCESS_REQ);
		if (ret) {
			dev_err(chip->dev,
				"Failed to set SRAM access request bit: %d\n", ret);

			spin_unlock(&chip->sram_request_lock);
			return ret;
		}
	}

	chip->sram_requests++;

	spin_unlock(&chip->sram_request_lock);

	/* Wait to get access to SRAM, and try again if interrupted */
	do {
		ret = wait_for_completion_interruptible_timeout(
			&chip->sram_access_granted,
			msecs_to_jiffies(MEM_IF_TIMEOUT_MS));
	} while(ret == -ERESTARTSYS);

	if (ret <= 0) {
		ret = -ETIMEDOUT;

		spin_lock(&chip->sram_request_lock);
		chip->sram_requests--;
		spin_unlock(&chip->sram_request_lock);
	} else {
		ret = 0;

		reinit_completion(&chip->sram_access_revoked);
	}

	return ret;
}

/**
 * @brief qcom_fg_sram_release_access() - Release access to SRAM
 *
 * @param chip Pointer to chip
 * @return int 0 on success, negative errno on error
 */
static void qcom_fg_sram_release_access(struct qcom_fg_chip *chip)
{
	spin_lock(&chip->sram_request_lock);

	chip->sram_requests--;

	if(WARN(chip->sram_requests < 0,
			"sram_requests=%d, cannot be negative! resetting to 0.\n",
			chip->sram_requests))
		chip->sram_requests = 0;

	if(chip->sram_requests == 0)
		/* Schedule access release */
		queue_delayed_work(chip->sram_wq, &chip->sram_release_access_work,
			msecs_to_jiffies(SRAM_ACCESS_RELEASE_DELAY_MS));

	spin_unlock(&chip->sram_request_lock);
}

static void qcom_fg_sram_release_access_worker(struct work_struct *work)
{
	struct qcom_fg_chip *chip;
	bool wait = false;
	int ret;

	chip = container_of(work, struct qcom_fg_chip, sram_release_access_work.work);

	spin_lock(&chip->sram_request_lock);

	/* Request access release if there are still no access requests */
	if(chip->sram_requests == 0) {
		qcom_fg_masked_write(chip, MEM_INTF_CFG(chip), RIF_MEM_ACCESS_REQ, 0);
		wait = true;
	}

	spin_unlock(&chip->sram_request_lock);

	if(!wait)
		return;

	/* Wait for SRAM access to be released, and try again if interrupted */
	do {
		ret = wait_for_completion_interruptible_timeout(
			&chip->sram_access_revoked,
			msecs_to_jiffies(MEM_IF_TIMEOUT_MS));
	} while(ret == -ERESTARTSYS);

	reinit_completion(&chip->sram_access_granted);
}

/**
 * @brief qcom_fg_sram_config_access() - Configure access to SRAM
 *
 * @param chip Pointer to chip
 * @param write 0 for read access, 1 for write access
 * @param burst 1 to access mutliple addresses successively
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_sram_config_access(struct qcom_fg_chip *chip,
		bool write, bool burst)
{
	u8 intf_ctl;
	int ret;

	intf_ctl = (write ? MEM_INTF_CTL_WR_EN : 0)
			| (burst ? MEM_INTF_CTL_BURST : 0);

	ret = qcom_fg_write(chip, &intf_ctl,
			MEM_INTF_CTL(chip), 1);
	if (ret) {
		dev_err(chip->dev, "Failed to configure SRAM access: %d\n", ret);
		return ret;
	}

	return 0;
}

/**
 * @brief qcom_fg_sram_read() - Read data from SRAM
 *
 * @param chip Pointer to chip
 * @param val Pointer to read values into
 * @param addr Address to read from
 * @param len Number of bytes to read
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_sram_read(struct qcom_fg_chip *chip,
		u8 *val, u16 addr, int len, int offset)
{
	u8 *rd_data = val;
	int ret = 0;

	ret = qcom_fg_sram_request_access(chip);
	if (ret) {
		dev_err(chip->dev, "Failed to request SRAM access: %d", ret);
		return ret;
	}

	spin_lock(&chip->sram_rw_lock);

	dev_vdbg(chip->dev,
		"Reading address 0x%x with offset %d of length %d from SRAM",
		addr, len, offset);

	ret = qcom_fg_sram_config_access(chip, 0, (len > 4));
	if (ret) {
		dev_err(chip->dev, "Failed to configure SRAM access: %d", ret);
		goto out;
	}

	while(len > 0) {
		/* Set SRAM address register */
		ret = qcom_fg_write(chip, (u8 *) &addr,
				MEM_INTF_ADDR_LSB(chip), 2);
		if (ret) {
			dev_err(chip->dev, "Failed to set SRAM address: %d", ret);
			goto out;
		}

		ret = qcom_fg_read(chip, rd_data,
				MEM_INTF_RD_DATA0(chip) + offset, len);

		addr += 4;

		if (ret)
			goto out;

		rd_data += 4 - offset;
		len -= 4 - offset;
		offset = 0;
	}
out:
	spin_unlock(&chip->sram_rw_lock);
	qcom_fg_sram_release_access(chip);

	return ret;
}

/**
 * @brief qcom_fg_sram_write() - Write data to SRAM
 *
 * @param chip Pointer to chip
 * @param val Pointer to write values from
 * @param addr Address to write to
 * @param len Number of bytes to write
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_sram_write(struct qcom_fg_chip *chip,
		u8 *val, u16 addr, int len, int offset)
{
	u8 *wr_data = val;
	int ret;

	ret = qcom_fg_sram_request_access(chip);
	if (ret) {
		dev_err(chip->dev, "Failed to request SRAM access: %d", ret);
		return ret;
	}

	spin_lock(&chip->sram_rw_lock);

	dev_vdbg(chip->dev,
		"Wrtiting address 0x%x with offset %d of length %d to SRAM",
		addr, len, offset);

	ret = qcom_fg_sram_config_access(chip, 1, (len > 4));
	if (ret) {
		dev_err(chip->dev, "Failed to configure SRAM access: %d", ret);
		goto out;
	}

	while(len > 0) {
		/* Set SRAM address register */
		ret = qcom_fg_write(chip, (u8 *) &addr,
				MEM_INTF_ADDR_LSB(chip), 2);
		if (ret) {
			dev_err(chip->dev, "Failed to set SRAM address: %d", ret);
			goto out;
		}

		ret = qcom_fg_write(chip, wr_data,
				MEM_INTF_WR_DATA0(chip) + offset, len);

		addr += 4;

		if (ret)
			goto out;

		wr_data += 4 - offset;
		len -= 4 - offset;
		offset = 0;
	}
out:
	spin_unlock(&chip->sram_rw_lock);
	qcom_fg_sram_release_access(chip);

	return ret;
}

/*************************
 * BATTERY STATUS
 * ***********************/

/*
 * Translate the raw monotonic SOC to battery capacity percentage. Raw values
 * 0 and 0xff map exactly to 0% and 100%; 1..254 map to 1..99%. When the
 * charger has terminated charging (report_full), raw values close to full
 * scale are reported as full, matching the vendor fuel gauge behavior.
 */
static int qcom_fg_msoc_to_capacity(int msoc, bool report_full)
{
	int capacity;

	if (msoc == FULL_SOC_RAW) {
		capacity = BATT_CAPACITY_MAX;
	} else if (msoc == 0) {
		capacity = 0;
	} else if (report_full && msoc >= FULL_SOC_REPORT_THR - 2 &&
		   msoc < FULL_SOC_RAW) {
		capacity = DIV_ROUND_CLOSEST(msoc * BATT_CAPACITY_MAX,
					     FULL_SOC_RAW) + 1;
		if (capacity > BATT_CAPACITY_MAX)
			capacity = BATT_CAPACITY_MAX;
	} else if (report_full && msoc >= FULL_SOC_REPORT_THR - 4 &&
		   msoc <= FULL_SOC_REPORT_THR - 3) {
		capacity = DIV_ROUND_CLOSEST(msoc * BATT_CAPACITY_MAX,
					     FULL_SOC_RAW);
	} else {
		capacity = DIV_ROUND_CLOSEST((msoc - 1) * (BATT_CAPACITY_MAX - 2),
					     FULL_SOC_RAW - 2) + 1;
	}

	return capacity;
}

/*
 * Read MONOTONIC_SOC and its shadow checkpoint until they agree.
 * Returns the raw register value and the mapped 0..100 capacity.
 */
static int qcom_fg_read_raw_capacity(struct qcom_fg_chip *chip, u8 *raw_msoc,
				     int *capacity)
{
	u8 cap[2];
	int ret, tries = 0, msoc;

	while (tries < FG_MAX_READ_TRIES) {
		ret = qcom_fg_read(chip, cap, BATT_MONOTONIC_SOC, 2);
		if (ret) {
			dev_err(chip->dev, "Failed to read capacity: %d\n", ret);
			return ret;
		}
		if (cap[0] == cap[1])
			break;
		tries++;
	}

	if (tries == FG_MAX_READ_TRIES) {
		/*
		 * Keep the legacy conservative fallback instead of failing a
		 * battery property read if the update raced all retries.
		 */
		dev_dbg(chip->dev,
			"MSOC shadow mismatch after retries, using min\n");
		if (chip->nabu)
			return -ENODATA;
		msoc = min(cap[0], cap[1]);
	} else {
		msoc = cap[0];
	}
	/*
	 * Mirror the vendor fuel gauge near-full reporting: once the charger
	 * terminates charging, treat raw SOC values close to full scale as a
	 * full battery so capacity reaches 100% before raw SOC hits 0xff.
	 * Keep report_full latched until raw SOC drops well below the
	 * near-full window, so unplugging does not immediately drop capacity.
	 */
	if (READ_ONCE(chip->status) == POWER_SUPPLY_STATUS_FULL)
		chip->report_full = true;
	else if (chip->report_full && msoc < FULL_SOC_REPORT_THR - 4)
		chip->report_full = false;

	if (raw_msoc)
		*raw_msoc = msoc;
	if (capacity)
		*capacity = qcom_fg_msoc_to_capacity(msoc, chip->report_full);
	return 0;
}

/*
 * MSOC is already monotonic in the gauge. Do not gate its progress on
 * instantaneous current: a wakeup can draw more than a USB host provides.
 * Allow catch-up only for time actually spent between samples, not for
 * hours spent at the same level while polling. Never defer critical SOC
 * or entry into the charge pump's >= 95% exclusion zone.
 */
static int nabu_soc_step(int last, int target, time64_t gap, time64_t elapsed)
{
	int step;

	if (last < 0 || (target <= 2 && target < last))
		return target;
	if (target >= 95 && last < 95)
		return 95;
	if (elapsed < 20)
		return last;

	step = clamp_t(time64_t, gap / 20, 1, 100);
	return last + clamp(target - last, -step, step);
}

static int nabu_refresh_soc(struct qcom_fg_chip *chip, int *val)
{
	time64_t now;
	int last, target, ret;

	guard(mutex)(&chip->soc_lock);
	now = ktime_get_boottime_seconds();
	last = chip->batt_soc;
	if (last >= 0 && now == chip->soc_sample_sec) {
		*val = last;
		return 0;
	}

	ret = qcom_fg_read_raw_capacity(chip, NULL, &target);
	if (ret)
		return ret;
	if (target >= 95 && READ_ONCE(chip->status) == POWER_SUPPLY_STATUS_FULL)
		target = 100;
	chip->raw_soc = target;
	*val = nabu_soc_step(last, target, now - chip->soc_sample_sec,
			     now - chip->soc_change_sec);
	chip->soc_sample_sec = now;
	if (*val != last) {
		chip->batt_soc = *val;
		chip->soc_change_sec = now;
		if (last >= 0 && chip->batt_psy)
			power_supply_changed(chip->batt_psy);
	}
	return 0;
}

/**
 * @brief qcom_fg_get_capacity() - Get remaining capacity of battery
 *
 * @param chip Pointer to chip
 * @param val Pointer to store value at
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_get_capacity(struct qcom_fg_chip *chip, int *val)
{
	if (chip->nabu) {
		if (!READ_ONCE(chip->soc_tracking))
			return -ENODATA;
		return nabu_refresh_soc(chip, val);
	}

	if (chip->gen4 && READ_ONCE(chip->batt_soc) >= 0) {
		*val = READ_ONCE(chip->batt_soc);
		return 0;
	}

	return qcom_fg_read_raw_capacity(chip, NULL, val);
}

/**
 * @brief qcom_fg_get_temperature() - Get temperature of battery
 *
 * @param chip Pointer to chip
 * @param val Pointer to store value at
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_get_temperature(struct qcom_fg_chip *chip, int *val)
{
	int temp;
	u8 readval[2];
	int ret;

	ret = qcom_fg_sram_read(chip, readval, BATT_TEMP, 2, 2);
	if (ret) {
		dev_err(chip->dev, "Failed to read temperature: %d", ret);
		return ret;
	}

	temp = readval[1] << 8 | readval[0];
	*val = temp * 625 / 1000 - 2730;
	return 0;
}

/**
 * @brief qcom_fg_get_current() - Get current being drawn from battery
 *
 * @param chip Pointer to chip
 * @param val Pointer to store value at
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_get_current(struct qcom_fg_chip *chip, int *val)
{
	s16 temp;
	u8 readval[2];
	int ret;

	ret = qcom_fg_sram_read(chip, readval, BATT_VOLTAGE_CURRENT, 2, 3);
	if (ret) {
		dev_err(chip->dev, "Failed to read current: %d", ret);
		return ret;
	}

	temp = (s16)(readval[1] << 8 | readval[0]);
	*val = div_s64((s64)temp * 152587, 1000);

	return 0;
}

/**
 * @brief qcom_fg_get_voltage() - Get voltage of battery
 *
 * @param chip Pointer to chip
 * @param val Pointer to store value at
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_get_voltage(struct qcom_fg_chip *chip, int *val)
{
	int temp;
	u8 readval[2];
	int ret;

	ret = qcom_fg_sram_read(chip, readval, BATT_VOLTAGE_CURRENT, 2, 1);
	if (ret) {
		dev_err(chip->dev, "Failed to read voltage: %d", ret);
		return ret;
	}

	temp = readval[1] << 8 | readval[0];
	*val = div_u64((u64)temp * 152587, 1000);

	return 0;
}

/**
 * @brief qcom_fg_get_temp_threshold() - Get configured temperature thresholds
 *
 * @param chip Pointer to chip
 * @param psp Power supply property of temperature limit
 * @param val Pointer to store value at
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_get_temp_threshold(struct qcom_fg_chip *chip,
				enum power_supply_property psp, int *val)
{
	u8 temp;
	int offset;
	int ret;

	switch (psp) {
	case POWER_SUPPLY_PROP_TEMP_MIN:
		offset = 0;
		break;
	case POWER_SUPPLY_PROP_TEMP_MAX:
		offset = 1;
		break;
	case POWER_SUPPLY_PROP_TEMP_ALERT_MIN:
		offset = 2;
		break;
	case POWER_SUPPLY_PROP_TEMP_ALERT_MAX:
		offset = 3;
		break;
	default:
		return -EINVAL;
	}

	ret = qcom_fg_sram_read(chip, &temp, TEMP_THRESHOLD, 1, offset);
	if (ret < 0) {
		dev_err(chip->dev, "Failed to read JEITA property %d level: %d\n", psp, ret);
		return ret;
	}

	*val = (temp - 30) * 10;

	return 0;
}

/**
 * @brief qcom_fg_set_temp_threshold() - Configure temperature thresholds
 *
 * @param chip Pointer to chip
 * @param psp Power supply property of temperature limit
 * @param val Pointer to get value from
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_set_temp_threshold(struct qcom_fg_chip *chip,
				enum power_supply_property psp, int val)
{
	u8 temp;
	int offset;
	int ret;

	switch (psp) {
	case POWER_SUPPLY_PROP_TEMP_MIN:
		offset = 0;
		break;
	case POWER_SUPPLY_PROP_TEMP_MAX:
		offset = 1;
		break;
	case POWER_SUPPLY_PROP_TEMP_ALERT_MIN:
		offset = 2;
		break;
	case POWER_SUPPLY_PROP_TEMP_ALERT_MAX:
		offset = 3;
		break;
	default:
		return -EINVAL;
	}

	temp = val / 10 + 30;

	ret = qcom_fg_sram_write(chip, &temp, TEMP_THRESHOLD, 1, offset);
	if (ret < 0) {
		dev_err(chip->dev, "Failed to write JEITA property %d level: %d\n", psp, ret);
		return ret;
	}

	return 0;
}

/*************************
 * BATTERY STATUS, GEN3
 * ***********************/

/**
 * @brief qcom_fg_gen3_get_temperature() - Get temperature of battery
 *
 * @param chip Pointer to chip
 * @param val Pointer to store value at
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_gen3_get_temperature(struct qcom_fg_chip *chip, int *val)
{
	int temp;
	u8 readval[2];
	int ret;

	ret = qcom_fg_read(chip, readval, PARAM_ADDR_BATT_TEMP, 2);
	if (ret) {
		dev_err(chip->dev, "Failed to read temperature: %d\n", ret);
		return ret;
	}

	temp = ((readval[1] & BATT_TEMP_MSB_MASK) << 8) |
		(readval[0] & BATT_TEMP_LSB_MASK);
	temp = DIV_ROUND_CLOSEST(temp * 10, 4);

	*val = temp -2730;
	return 0;
}

/*
 * IBATT/VBATT each have a primary and a shadow (checkpoint) register that must
 * agree before the value is consumed. Retry a few times and fail if they never
 * settle; on success @buf holds the matching primary data.
 */
static int qcom_fg_gen3_read_shadow_pair(struct qcom_fg_chip *chip, u16 addr,
					 u16 addr_cp, u8 buf[2],
					 const char *name)
{
	u8 buf_cp[2];
	int ret, tries = 0;

	while (tries < FG_MAX_READ_TRIES) {
		ret = qcom_fg_read(chip, buf, addr, 2);
		if (ret) {
			dev_err(chip->dev, "Failed to read %s: %d\n", name,
				ret);
			return ret;
		}

		ret = qcom_fg_read(chip, buf_cp, addr_cp, 2);
		if (ret) {
			dev_err(chip->dev, "Failed to read %s CP: %d\n", name,
				ret);
			return ret;
		}

		if (buf[0] == buf_cp[0] && buf[1] == buf_cp[1])
			return 0;

		tries++;
	}

	dev_err(chip->dev, "%s: shadow registers do not match\n", name);
	return -EINVAL;
}

/**
 * @brief qcom_fg_gen3_get_current() - Get current being drawn from battery
 *
 * @param chip Pointer to chip
 * @param val Pointer to store value at
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_gen3_get_current(struct qcom_fg_chip *chip, int *val)
{
	s16 temp;
	u8 readval[2];
	int ret;

	ret = qcom_fg_gen3_read_shadow_pair(chip, PARAM_ADDR_BATT_CURRENT,
					    PARAM_ADDR_BATT_CURRENT_CP,
					    readval, "IBATT");
	if (ret)
		return ret;

	//handle rev 1 too
	temp = (s16)(readval[1] << 8 | readval[0]);
	/*
	 * The FG reports discharge-positive current; power_supply ABI uses
	 * positive for charging and negative for discharging.
	 */
	*val = -div_s64((s64)temp * 488281, 1000);

	return 0;
}

/**
 * @brief qcom_fg_gen3_get_voltage() - Get voltage of battery
 *
 * @param chip Pointer to chip
 * @param val Pointer to store value at
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_gen3_get_voltage(struct qcom_fg_chip *chip, int *val)
{
	int temp;
	u8 readval[2];
	int ret;

	ret = qcom_fg_gen3_read_shadow_pair(chip, PARAM_ADDR_BATT_VOLTAGE,
					    PARAM_ADDR_BATT_VOLTAGE_CP,
					    readval, "VBATT");
	if (ret)
		return ret;

	//handle rev 1 too
	temp = readval[1] << 8 | readval[0];
	*val = div_u64((u64)temp * 122070, 1000);
	return 0;
}

/**
 * @brief qcom_fg_gen3_get_temp_threshold() - Get configured temperature thresholds
 *
 * @param chip Pointer to chip
 * @param psp Power supply property of temperature limit
 * @param val Pointer to store value at
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_gen3_get_temp_threshold(struct qcom_fg_chip *chip,
				enum power_supply_property psp, int *val)
{
	u8 temp;
	u16 reg;
	int ret;

	switch (psp) {
	case POWER_SUPPLY_PROP_TEMP_MIN:
		reg = BATT_INFO_JEITA_COLD;
		break;
	case POWER_SUPPLY_PROP_TEMP_MAX:
		reg = BATT_INFO_JEITA_HOT;
		break;
	case POWER_SUPPLY_PROP_TEMP_ALERT_MIN:
		reg = BATT_INFO_JEITA_COOL;
		break;
	case POWER_SUPPLY_PROP_TEMP_ALERT_MAX:
		reg = BATT_INFO_JEITA_WARM;
		break;
	default:
		return -EINVAL;
	}

	ret = qcom_fg_read(chip, &temp, reg, 1);
	if (ret < 0) {
		dev_err(chip->dev, "Failed to read JEITA property %d level: %d\n", psp, ret);
		return ret;
	}

	/* Resolution is 0.5C. Base is -30C. */
	*val = (((5 * temp) / 10) - 30) * 10;
	return 0;
}

/*************************
 * BATTERY STATUS, GEN4
 * ***********************/

static int qcom_fg_gen4_sram_read(struct qcom_fg_chip *chip, u16 sram_addr,
				  u8 offset, u8 *val, int len);

static int nabu_batt_temp(const u8 *raw)
{
	/* Gen4 firmware reports signed quarter degrees in SRAM word 328. */
	return sign_extend32(get_unaligned_le16(raw), 9) * 10 / 4;
}

/**
 * @brief qcom_fg_gen4_get_temperature() - Get temperature of battery
 *
 * @param chip Pointer to chip
 * @param val Pointer to store value at
 * @return int 0 on success, negative errno on error
 */
static int qcom_fg_gen4_get_temperature(struct qcom_fg_chip *chip, int *val)
{
	int temp;
	u8 readval[2];
	int ret;

	if (chip->nabu) {
		/* An uncalibrated RRADC sample is not a temperature. */
		if (!smp_load_acquire(&chip->therm_ready))
			return -ENODATA;

		ret = qcom_fg_gen4_sram_read(chip, BATT_TEMP_WORD, 0, readval, 2);
		if (ret)
			return ret;
		*val = nabu_batt_temp(readval);
		return 0;
	}

	ret = qcom_fg_read(chip, readval, ADC_RR_BATT_TEMP_LSB, 2);
	if (ret) {
		dev_err(chip->dev, "Failed to read temperature: %d", ret);
		return ret;
	}

	temp = readval[1] << 8 | readval[0];
	*val = temp * 10;
	return 0;
}

/************************
 * BATTERY POWER SUPPLY
 * **********************/

/* Pre-Gen3 fuel gauge. PMI8996 and older */
static const struct qcom_fg_ops ops_fg = {
	.get_capacity = qcom_fg_get_capacity,
	.get_temperature = qcom_fg_get_temperature,
	.get_current = qcom_fg_get_current,
	.get_voltage = qcom_fg_get_voltage,
	.get_temp_threshold = qcom_fg_get_temp_threshold,
	.set_temp_threshold = qcom_fg_set_temp_threshold,
	.memif_base = 0x400,
};

/* Gen3 fuel gauge. PMI8998 and newer */
static const struct qcom_fg_ops ops_fg_gen3 = {
	.get_capacity = qcom_fg_get_capacity,
	.get_temperature = qcom_fg_gen3_get_temperature,
	.get_current = qcom_fg_gen3_get_current,
	.get_voltage = qcom_fg_gen3_get_voltage,
	.get_temp_threshold = qcom_fg_gen3_get_temp_threshold,
	.memif_base = 0x400,
};

/* Gen4 fuel gauge. PM8150B and newer */
static const struct qcom_fg_ops ops_fg_gen4 = {
	.get_capacity = qcom_fg_get_capacity,
	.get_temperature = qcom_fg_gen4_get_temperature,
	.get_current = qcom_fg_gen3_get_current,
	.get_voltage = qcom_fg_gen3_get_voltage,
	.get_temp_threshold = qcom_fg_gen3_get_temp_threshold,
	.memif_base = 0x300,
};

static enum power_supply_property qcom_fg_props[] = {
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_CHARGE_COUNTER,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_VOLTAGE_MIN_DESIGN,
	POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN,
	POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN,
	POWER_SUPPLY_PROP_CHARGE_FULL,
	POWER_SUPPLY_PROP_CYCLE_COUNT,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_TEMP,
	POWER_SUPPLY_PROP_TEMP_MIN,
	POWER_SUPPLY_PROP_TEMP_MAX,
	POWER_SUPPLY_PROP_TEMP_ALERT_MIN,
	POWER_SUPPLY_PROP_TEMP_ALERT_MAX,
	POWER_SUPPLY_PROP_AUTHENTIC, /* Last, only exposed on Nabu. */
};

static int qcom_fg_get_property(struct power_supply *psy,
		enum power_supply_property psp,
		union power_supply_propval *val)
{
	struct qcom_fg_chip *chip = power_supply_get_drvdata(psy);
	int temp, ret = 0;

	dev_dbg(chip->dev, "Getting property: %d", psp);

	switch (psp) {
	case POWER_SUPPLY_PROP_AUTHENTIC:
		val->intval = READ_ONCE(chip->packs_verified);
		break;
	case POWER_SUPPLY_PROP_STATUS:
		/* Status is derived from charger state, online and FG current. */
		if (READ_ONCE(chip->status) != POWER_SUPPLY_STATUS_UNKNOWN) {
			val->intval = READ_ONCE(chip->status);
			break;
		}
		if (chip->gen4) {
			int chg_status;
			bool online;

			qcom_fg_read_charger_state(chip, &chg_status, &online);
			val->intval = qcom_fg_compute_status(chip, chg_status,
							     online);
			break;
		}
		/* Legacy fallback: capacity/current based */
		ret = chip->ops->get_capacity(chip, &temp);
		if (ret) {
			val->intval = POWER_SUPPLY_STATUS_UNKNOWN;
			break;
		}
		if (temp == 100) {
			val->intval = POWER_SUPPLY_STATUS_FULL;
			break;
		}
		ret = chip->ops->get_current(chip, &temp);
		if (ret) {
			val->intval = POWER_SUPPLY_STATUS_UNKNOWN;
			break;
		}
		if (temp > 0)
			val->intval = POWER_SUPPLY_STATUS_CHARGING;
		else if (temp < 0)
			val->intval = POWER_SUPPLY_STATUS_DISCHARGING;
		else
			val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;
		break;
	case POWER_SUPPLY_PROP_HEALTH:
		if (chip->chg_psy) {
			ret = power_supply_get_property(chip->chg_psy,
					POWER_SUPPLY_PROP_HEALTH, val);
			if (!ret)
				break;
		}
		ret = 0;
		val->intval = POWER_SUPPLY_HEALTH_UNKNOWN;
		break;
	case POWER_SUPPLY_PROP_TECHNOLOGY:
		val->intval = POWER_SUPPLY_TECHNOLOGY_LION;
		break;
	case POWER_SUPPLY_PROP_CAPACITY:
		ret = chip->ops->get_capacity(chip, &val->intval);
		break;
	case POWER_SUPPLY_PROP_CHARGE_COUNTER:
		if (chip->gen4 && chip->gen4_sram_ok) {
			ret = qcom_fg_gen4_get_charge_counter(chip,
							      &val->intval);
			if (!ret)
				break;
		}
		if (!chip->batt_info) {
			val->intval = 0;
			break;
		}
		ret = chip->ops->get_capacity(chip, &val->intval);
		if (ret)
			break;
		val->intval = div_s64((s64)val->intval *
				      (chip->learned_cap_uah > 0 ?
				       chip->learned_cap_uah :
				       chip->batt_info->charge_full_design_uah),
				      100);
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		ret = chip->ops->get_current(chip, &val->intval);
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		ret = chip->ops->get_voltage(chip, &val->intval);
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_MIN_DESIGN:
		val->intval = chip->batt_info->voltage_min_design_uv;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN:
		val->intval = chip->batt_info->voltage_max_design_uv;
		break;
	case POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN:
		val->intval = chip->batt_info->charge_full_design_uah;
		break;
	case POWER_SUPPLY_PROP_CHARGE_FULL:
		if (chip->gen4) {
			if (chip->learned_cap_uah > 0)
				val->intval = (int)chip->learned_cap_uah;
			else
				ret = -ENODATA;
		} else {
			val->intval = chip->batt_info->charge_full_design_uah;
		}
		break;
	case POWER_SUPPLY_PROP_CYCLE_COUNT:
		if (chip->gen4)
			ret = qcom_fg_gen4_get_cycle_count(chip, &val->intval);
		else
			val->intval = 0;
		break;
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = 1;
		break;
	case POWER_SUPPLY_PROP_TEMP:
		ret = chip->ops->get_temperature(chip, &val->intval);
		break;
	case POWER_SUPPLY_PROP_TEMP_MIN:
	case POWER_SUPPLY_PROP_TEMP_MAX:
	case POWER_SUPPLY_PROP_TEMP_ALERT_MIN:
	case POWER_SUPPLY_PROP_TEMP_ALERT_MAX:
		ret = chip->ops->get_temp_threshold(chip, psp, &val->intval);
		break;
	default:
		dev_err(chip->dev, "invalid property: %d\n", psp);
		return -EINVAL;
	}

	return ret;
}

static const struct power_supply_desc batt_psy_desc = {
	/* Android health HAL / batterysecret expect power_supply/battery. */
	.name = "battery",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = qcom_fg_props,
	.num_properties = ARRAY_SIZE(qcom_fg_props),
	.get_property = qcom_fg_get_property,
};

/********************
 * INIT FUNCTIONS
 * ******************/

static int qcom_fg_iacs_clear_sequence(struct qcom_fg_chip *chip)
{
	u8 temp;
	int ret;

	/* clear the error */
	ret = qcom_fg_masked_write(chip, MEM_INTF_IMA_CFG(chip), BIT(2), BIT(2));
	if (ret) {
		dev_err(chip->dev, "Failed to write IMA_CFG: %d\n", ret);
		return ret;
	}

	temp = 0x4;
	ret = qcom_fg_write(chip, &temp, MEM_INTF_ADDR_LSB(chip) + 1, 1);
	if (ret) {
		dev_err(chip->dev, "Failed to write MEM_INTF_ADDR_MSB: %d\n", ret);
		return ret;
	}

	temp = 0x0;
	ret = qcom_fg_write(chip, &temp, MEM_INTF_WR_DATA0(chip) + 3, 1);
	if (ret) {
		dev_err(chip->dev, "Failed to write WR_DATA3: %d\n", ret);
		return ret;
	}

	ret = qcom_fg_read(chip, &temp, MEM_INTF_RD_DATA0(chip) + 3, 1);
	if (ret) {
		dev_err(chip->dev, "Failed to write RD_DATA3: %d\n", ret);
		return ret;
	}

	ret = qcom_fg_masked_write(chip, MEM_INTF_IMA_CFG(chip), BIT(2), 0);
	if (ret) {
		dev_err(chip->dev, "Failed to write IMA_CFG: %d\n", ret);
		return ret;
	}

	return 0;
}

static int qcom_fg_clear_ima(struct qcom_fg_chip *chip,
		bool check_hw_sts)
{
	u8 err_sts, exp_sts, hw_sts;
	bool run_err_clr_seq = false;
	int ret;

	ret = qcom_fg_read(chip, &err_sts,
			MEM_INTF_IMA_ERR_STS(chip), 1);
	if (ret) {
		dev_err(chip->dev, "Failed to read IMA_ERR_STS: %d\n", ret);
		return ret;
	}

	ret = qcom_fg_read(chip, &exp_sts,
			MEM_INTF_IMA_EXP_STS(chip), 1);
	if (ret) {
		dev_err(chip->dev, "Failed to read IMA_EXP_STS: %d\n", ret);
		return ret;
	}

	if (check_hw_sts) {
		ret = qcom_fg_read(chip, &hw_sts,
				MEM_INTF_IMA_HW_STS(chip), 1);
		if (ret) {
			dev_err(chip->dev, "Failed to read IMA_HW_STS: %d\n", ret);
			return ret;
		}
		/*
		 * Lower nibble should be equal to upper nibble before SRAM
		 * transactions begins from SW side.
		 */
		if ((hw_sts & 0x0f) != hw_sts >> 4) {
			dev_dbg(chip->dev, "IMA HW not in correct state, hw_sts=%x\n",
					hw_sts);
			run_err_clr_seq = true;
		}
	}

	if (exp_sts & (BIT(0) | BIT(1) | BIT(3) |
		BIT(4) | BIT(5) | BIT(6) |
		BIT(7))) {
		dev_dbg(chip->dev, "IMA exception bit set, exp_sts=%x\n", exp_sts);
		run_err_clr_seq = true;
	}

	if (run_err_clr_seq) {
		ret = qcom_fg_iacs_clear_sequence(chip);
		if (!ret)
			return -EAGAIN;
	}

	return 0;
}

/********************
 * GEN4 SRAM / PROFILE / CAPACITY LEARNING
 ********************/

static const struct fg_dma_partition fg_gen4_partitions[] = {
	{ 0, 63, GEN4_FG_DMA0_BASE + SRAM_ADDR_OFFSET },
	{ 64, 169, GEN4_FG_DMA1_BASE + SRAM_ADDR_OFFSET },
	{ 170, 274, GEN4_FG_DMA2_BASE + SRAM_ADDR_OFFSET },
	{ 275, 299, GEN4_FG_DMA3_BASE + SRAM_ADDR_OFFSET },
	{ 300, 405, GEN4_FG_DMA4_BASE + SRAM_ADDR_OFFSET },
	{ 406, 486, GEN4_FG_DMA5_BASE + SRAM_ADDR_OFFSET },
};

static int qcom_fg_gen4_dma_resolve(struct qcom_fg_chip *chip,
				    u16 sram_addr, u8 offset, int len,
				    u16 *addr, int *avail)
{
	int i;

	for (i = 0; i < FG_GEN4_NUM_PARTITIONS; i++) {
		const struct fg_dma_partition *p = &fg_gen4_partitions[i];

		if (sram_addr >= p->partition_start &&
		    sram_addr <= p->partition_end) {
			*addr = p->spmi_addr_base + offset +
				(sram_addr - p->partition_start) *
					FG_GEN4_BYTES_PER_WORD;
			*avail = (p->partition_end - sram_addr + 1) *
					 FG_GEN4_BYTES_PER_WORD -
				 offset;
			if (*avail > len)
				*avail = len;
			return 0;
		}
	}

	dev_err(chip->dev, "Couldn't find DMA partition for SRAM word %d\n",
		sram_addr);
	return -ENXIO;
}

static int qcom_fg_gen4_clear_dma_errors(struct qcom_fg_chip *chip)
{
	u8 sts;
	int ret;

	ret = qcom_fg_read(chip, &sts, MEM_IF_DMA_STS(chip), 1);
	if (ret)
		return ret;

	return qcom_fg_masked_write(chip, MEM_IF_DMA_CTL(chip),
				    DMA_CLEAR_LOG_BIT,
				    (sts & (DMA_READ_ERROR_BIT |
					    DMA_WRITE_ERROR_BIT)) ?
					    DMA_CLEAR_LOG_BIT : 0);
}

static int qcom_fg_gen4_dma_release(struct qcom_fg_chip *chip)
{
	int ret, arb_ret;

	ret = qcom_fg_masked_write(chip, MEM_INTF_CFG(chip),
				   RIF_MEM_ACCESS_REQ | IACS_SLCT_BIT, 0);
	arb_ret = qcom_fg_masked_write(chip, MEM_IF_MEM_ARB_CFG(chip),
				       MEM_ARB_REQ_BIT, 0);
	return ret ?: arb_ret;
}

static int qcom_fg_gen4_wait_alg_inactive(struct qcom_fg_chip *chip)
{
	u32 retries = 35;
	u8 val = 0;
	int ret;

	while (retries--) {
		ret = qcom_fg_read(chip, &val, BATT_INFO_PEEK_RD, 1);
		if (ret)
			return ret;
		if (!(val & ALG_ACTIVE_BIT))
			break;
		usleep_range(10000, 10001);
	}

	if (val & ALG_ACTIVE_BIT)
		return -ETIMEDOUT;

	/* Wait for 1 ms after ALG active is asserted low */
	usleep_range(1000, 1001);
	return 0;
}

static int qcom_fg_gen4_dma_request(struct qcom_fg_chip *chip)
{
	u8 val = 0;
	int ret, i;

	if (chip->v1_dma_wa) {
		ret = qcom_fg_gen4_wait_alg_inactive(chip);
		if (ret) {
			dev_warn_ratelimited(chip->dev,
					     "FG ALG active wait failed: %d\n",
					     ret);
			return ret;
		}
	}

	ret = qcom_fg_masked_write(chip, MEM_IF_MEM_ARB_CFG(chip),
				   MEM_ARB_REQ_BIT, MEM_ARB_REQ_BIT);
	if (ret)
		return ret;

	ret = qcom_fg_masked_write(chip, MEM_INTF_CFG(chip),
				   RIF_MEM_ACCESS_REQ | IACS_SLCT_BIT,
				   RIF_MEM_ACCESS_REQ);
	if (ret)
		goto out_release_arb;

	/* HW needs ~5 cycles (200 kHz) to grant DMA access. */
	usleep_range(40, 41);

	for (i = 0; i < 50; i++) {
		ret = qcom_fg_read(chip, &val, MEM_IF_INT_RT_STS(chip), 1);
		if (ret)
			goto out_release;
		if (val & GEN4_MEM_GNT_BIT) {
			if (chip->v1_dma_wa)
				usleep_range(1000, 1001);
			return 0;
		}
		usleep_range(10000, 10001);
	}

	ret = -ETIMEDOUT;
	dev_warn_ratelimited(chip->dev,
			     "FG DMA grant timeout (status=0x%02x)\n", val);
out_release:
	qcom_fg_masked_write(chip, MEM_INTF_CFG(chip),
			     RIF_MEM_ACCESS_REQ | IACS_SLCT_BIT, 0);
out_release_arb:
	qcom_fg_masked_write(chip, MEM_IF_MEM_ARB_CFG(chip),
			     MEM_ARB_REQ_BIT, 0);
	return ret;
}

static int qcom_fg_gen4_sram_xfer(struct qcom_fg_chip *chip, u16 sram_addr,
				  u8 offset, u8 *val, int len, bool write)
{
	u8 *ptr = val;
	u16 addr;
	int num_bytes, ret;

	if (WARN_ON_ONCE(offset >= FG_GEN4_BYTES_PER_WORD || len <= 0))
		return -EINVAL;

	mutex_lock(&chip->dma_lock);

	ret = qcom_fg_gen4_dma_request(chip);
	if (ret) {
		dev_warn_ratelimited(chip->dev,
				     "Failed to request FG DMA access: %d\n",
				     ret);
		mutex_unlock(&chip->dma_lock);
		return ret;
	}

	while (len > 0) {
		ret = qcom_fg_gen4_dma_resolve(chip, sram_addr, offset, len,
					       &addr, &num_bytes);
		if (ret)
			goto out;

		if (write)
			ret = regmap_bulk_write(chip->regmap, addr, ptr,
						num_bytes);
		else
			ret = regmap_bulk_read(chip->regmap, addr, ptr,
					       num_bytes);
		if (ret) {
			dev_warn_ratelimited(chip->dev,
					     "FG DMA %s failed at word %d: %d\n",
					     write ? "write" : "read",
					     sram_addr, ret);
			goto out;
		}

		ptr += num_bytes;
		len -= num_bytes;
		sram_addr += num_bytes / FG_GEN4_BYTES_PER_WORD;
		offset = 0;
	}

out:
	{
		int release_ret = qcom_fg_gen4_dma_release(chip);

		if (!ret)
			ret = release_ret;
	}
	mutex_unlock(&chip->dma_lock);
	return ret;
}

static int qcom_fg_gen4_sram_write(struct qcom_fg_chip *chip, u16 sram_addr,
				   u8 offset, u8 *val, int len)
{
	return qcom_fg_gen4_sram_xfer(chip, sram_addr, offset, val, len, true);
}

static int qcom_fg_gen4_sram_read(struct qcom_fg_chip *chip, u16 sram_addr,
				  u8 offset, u8 *val, int len)
{
	return qcom_fg_gen4_sram_xfer(chip, sram_addr, offset, val, len,
				      false);
}

static int qcom_fg_gen4_dma_init(struct qcom_fg_chip *chip)
{
	u8 val = ALG_ACTIVE_PEEK_CFG;
	int ret;

	ret = qcom_fg_gen4_clear_dma_errors(chip);
	if (ret) {
		dev_err(chip->dev, "Failed to clear FG DMA errors: %d\n", ret);
		return ret;
	}

	ret = qcom_fg_masked_write(chip, MEM_IF_DMA_CTL(chip),
				   ADDR_KIND_BIT, ADDR_KIND_BIT);
	if (ret) {
		dev_err(chip->dev, "Failed to configure FG DMA_CTL: %d\n",
			ret);
		return ret;
	}

	ret = qcom_fg_gen4_dma_release(chip);
	if (ret) {
		dev_err(chip->dev, "Failed to release FG DMA: %d\n", ret);
		return ret;
	}

	ret = qcom_fg_masked_write(chip, MEM_IF_MEM_ARB_CFG(chip),
				   MEM_ARB_LO_LATENCY_EN_BIT | MEM_CLR_LOG_BIT,
				   MEM_ARB_LO_LATENCY_EN_BIT);
	if (ret) {
		dev_err(chip->dev, "Failed to configure FG MEM_ARB_CFG: %d\n",
			ret);
		return ret;
	}

	ret = qcom_fg_write(chip, &val, BATT_INFO_PEEK_MUX4, 1);
	if (ret) {
		dev_err(chip->dev, "Failed to configure FG PEEK_MUX4: %d\n",
			ret);
		return ret;
	}

	return 0;
}

static int qcom_fg_gen4_get_cc_soc_sw(struct qcom_fg_chip *chip, int *cc_soc_sw)
{
	u8 buf[4];
	int ret;

	ret = qcom_fg_gen4_sram_read(chip, chip->cc_soc_sw_word, 0, buf,
				     sizeof(buf));
	if (ret)
		return ret;

	*cc_soc_sw = get_unaligned_le32(buf) & CC_SOC_30BIT;
	return 0;
}

static int qcom_fg_gen4_prime_cc_soc_sw(struct qcom_fg_chip *chip,
					u32 cc_soc_sw)
{
	u8 buf[4];

	put_unaligned_le32(cc_soc_sw & CC_SOC_30BIT, buf);
	return qcom_fg_gen4_sram_write(chip, chip->cc_soc_sw_word, 0, buf,
				       sizeof(buf));
}

static u32 qcom_fg_cp_to_cc_soc(int batt_soc_cp)
{
	if (batt_soc_cp < 0)
		batt_soc_cp = 0;
	if (batt_soc_cp > CENTI_FULL_SOC)
		batt_soc_cp = CENTI_FULL_SOC;
	return (u32)div64_u64((u64)batt_soc_cp * CC_SOC_MAX,
			      CENTI_FULL_SOC);
}

static int qcom_fg_gen4_prime_cc_soc_sw_from_cp(struct qcom_fg_chip *chip,
						int batt_soc_cp)
{
	return qcom_fg_gen4_prime_cc_soc_sw(chip,
					    qcom_fg_cp_to_cc_soc(batt_soc_cp));
}

static int qcom_fg_gen4_get_batt_soc(struct qcom_fg_chip *chip,
				     int *batt_soc_cp, u8 *batt_soc_raw)
{
	u8 buf[4];
	u32 batt_soc;
	int ret;

	ret = qcom_fg_gen4_sram_read(chip, chip->batt_soc_word, 0, buf,
				     sizeof(buf));
	if (ret)
		return ret;

	batt_soc = get_unaligned_le32(buf);
	if (batt_soc_cp)
		*batt_soc_cp = div64_u64((u64)batt_soc * CENTI_FULL_SOC,
					 BATT_SOC_32BIT);
	if (batt_soc_raw)
		*batt_soc_raw = batt_soc >> 24;
	return 0;
}

static int qcom_fg_gen4_read_sram_learned_capacity(struct qcom_fg_chip *chip,
						   s64 *cap_uah)
{
	u8 buf[2];
	int ret;

	ret = qcom_fg_gen4_sram_read(chip, chip->act_batt_cap_word, 0, buf,
				     sizeof(buf));
	if (ret)
		return ret;

	*cap_uah = (s64)get_unaligned_le16(buf) * 1000;
	return *cap_uah > 0 ? 0 : -ENODATA;
}

static int qcom_fg_gen4_write_sram_learned_capacity(struct qcom_fg_chip *chip,
						    u8 *buf)
{
	return qcom_fg_gen4_sram_write(chip, chip->act_batt_cap_word, 0, buf,
				       2);
}

static int qcom_fg_gen4_read_sdam_learned_capacity(struct qcom_fg_chip *chip,
						   s64 *cap_uah)
{
	u8 buf[2], cookie;
	int ret;

	ret = nvmem_device_read(chip->nvmem, SDAM_COOKIE_OFFSET, 1, &cookie);
	if (ret < 0)
		return ret;
	if (ret != 1)
		return -EIO;
	if (cookie != SDAM_COOKIE)
		return -ENODATA;

	ret = nvmem_device_read(chip->nvmem, SDAM_CAP_LEARN_OFFSET, sizeof(buf),
				buf);
	if (ret < 0)
		return ret;
	if (ret != sizeof(buf))
		return -EIO;

	*cap_uah = (s64)get_unaligned_le16(buf) * 1000;
	return *cap_uah > 0 ? 0 : -ENODATA;
}

static int qcom_fg_gen4_write_sdam_learned_capacity(struct qcom_fg_chip *chip,
						    u8 *buf)
{
	u8 cookie = SDAM_COOKIE;
	int ret;

	ret = nvmem_device_write(chip->nvmem, SDAM_CAP_LEARN_OFFSET, 2, buf);
	if (ret < 0)
		return ret;
	if (ret != 2)
		return -EIO;

	ret = nvmem_device_write(chip->nvmem, SDAM_COOKIE_OFFSET, 1, &cookie);
	if (ret < 0)
		return ret;
	return ret == 1 ? 0 : -EIO;
}

static int qcom_fg_gen4_get_learned_capacity(struct qcom_fg_chip *chip,
					     s64 *cap_uah)
{
	u8 buf[2];
	int ret;

	if (!chip->nvmem)
		return qcom_fg_gen4_read_sram_learned_capacity(chip, cap_uah);

	ret = qcom_fg_gen4_read_sdam_learned_capacity(chip, cap_uah);
	if (!ret) {
		put_unaligned_le16(div_s64(*cap_uah, 1000), buf);
		ret = qcom_fg_gen4_write_sram_learned_capacity(chip, buf);
		if (ret)
			dev_warn(chip->dev,
				 "Failed to restore learned capacity to SRAM: %d\n",
				 ret);
		return 0;
	}

	if (ret != -ENODATA)
		dev_warn(chip->dev,
			 "Failed to read learned capacity from SDAM: %d\n", ret);

	ret = qcom_fg_gen4_read_sram_learned_capacity(chip, cap_uah);
	if (ret)
		return ret;

	put_unaligned_le16(div_s64(*cap_uah, 1000), buf);
	ret = qcom_fg_gen4_write_sdam_learned_capacity(chip, buf);
	if (ret)
		dev_warn(chip->dev,
			 "Failed to seed learned capacity in SDAM: %d\n", ret);
	return 0;
}

static int qcom_fg_gen4_store_learned_capacity(struct qcom_fg_chip *chip,
					       s64 learned_cap_uah)
{
	u8 buf[2];
	int cc_mah, ret;

	if (learned_cap_uah <= 0 || learned_cap_uah > (s64)U16_MAX * 1000)
		return -ERANGE;

	cc_mah = (int)div_s64(learned_cap_uah, 1000);
	put_unaligned_le16(cc_mah, buf);

	ret = qcom_fg_gen4_write_sram_learned_capacity(chip, buf);
	if (ret || !chip->nvmem)
		return ret;

	return qcom_fg_gen4_write_sdam_learned_capacity(chip, buf);
}

static int qcom_fg_gen4_get_charge_counter(struct qcom_fg_chip *chip, int *val)
{
	int cc_soc_sw, ret;
	s64 cap;

	if (chip->learned_cap_uah <= 0)
		return -ENODATA;

	ret = qcom_fg_gen4_get_cc_soc_sw(chip, &cc_soc_sw);
	if (ret)
		return ret;

	cap = READ_ONCE(chip->learned_cap_uah);
	*val = (int)div64_s64((s64)cc_soc_sw * cap, CC_SOC_MAX);
	return 0;
}

static int qcom_fg_gen4_write_cycle_marker(struct qcom_fg_chip *chip)
{
	u8 marker[2];
	int ret;

	put_unaligned_le16(SDAM_CYCLE_VALID, marker);
	ret = nvmem_device_write(chip->nvmem, SDAM_CYCLE_VALID_OFFSET,
				 sizeof(marker), marker);
	if (ret < 0)
		return ret;
	return ret == sizeof(marker) ? 0 : -EIO;
}

static int qcom_fg_gen4_write_sdam_cycle_counts(struct qcom_fg_chip *chip,
						u8 *buf, size_t len,
						unsigned int offset)
{
	int ret;

	ret = nvmem_device_write(chip->nvmem,
				 SDAM_CYCLE_COUNT_OFFSET + offset, len, buf);
	if (ret < 0)
		return ret;
	return ret == len ? 0 : -EIO;
}

static int qcom_fg_gen4_restore_cycle_count(struct qcom_fg_chip *chip)
{
	u8 buf[FG_CYCLE_BUCKET_COUNT * sizeof(u16)] = {};
	u8 marker[2] = {};
	bool restore_sdam = false;
	int i, ret;

	if (chip->nvmem) {
		ret = nvmem_device_read(chip->nvmem, SDAM_CYCLE_VALID_OFFSET,
					sizeof(marker), marker);
		if (ret == sizeof(marker) &&
		    get_unaligned_le16(marker) == SDAM_CYCLE_VALID) {
			ret = nvmem_device_read(chip->nvmem,
						SDAM_CYCLE_COUNT_OFFSET,
						sizeof(buf), buf);
			if (ret == sizeof(buf))
				restore_sdam = true;
			else
				dev_warn(chip->dev,
					 "Failed to restore cycle count from SDAM: %d\n",
					 ret < 0 ? ret : -EIO);
		} else if (ret < 0) {
			dev_warn(chip->dev,
				 "Failed to read cycle-count SDAM marker: %d\n",
				 ret);
		}
	}

	if (!restore_sdam) {
		ret = qcom_fg_gen4_sram_read(chip, CYCLE_COUNT_WORD, 0, buf,
					     sizeof(buf));
		if (ret)
			return ret;

		/* Drop erased/OTP junk before seeding SDAM/SRAM. */
		for (i = 0; i < FG_CYCLE_BUCKET_COUNT; i++)
			if (get_unaligned_le16(buf + i * 2) == U16_MAX)
				put_unaligned_le16(0, buf + i * 2);

		if (chip->nvmem) {
			ret = qcom_fg_gen4_write_sdam_cycle_counts(chip, buf,
								   sizeof(buf),
								   0);
			if (!ret)
				ret = qcom_fg_gen4_write_cycle_marker(chip);
			if (ret)
				dev_warn(chip->dev,
					 "Failed to seed cycle count in SDAM: %d\n",
					 ret);
		}
	} else {
		ret = qcom_fg_gen4_sram_write(chip, CYCLE_COUNT_WORD, 0, buf,
					      sizeof(buf));
		if (ret)
			dev_warn(chip->dev,
				 "Failed to restore cycle count to SRAM: %d\n",
				 ret);
	}

	mutex_lock(&chip->cycle_lock);
	for (i = 0; i < FG_CYCLE_BUCKET_COUNT; i++)
		chip->cycle_count[i] = get_unaligned_le16(buf + i * 2);
	mutex_unlock(&chip->cycle_lock);

	return 0;
}

static int qcom_fg_gen4_store_cycle_bucket(struct qcom_fg_chip *chip, int id,
					   u16 count)
{
	u8 buf[2];
	int ret;

	put_unaligned_le16(count, buf);

	if (chip->nvmem) {
		ret = qcom_fg_gen4_write_sdam_cycle_counts(chip, buf,
							   sizeof(buf),
							   id * sizeof(u16));
		if (ret)
			return ret;

		ret = qcom_fg_gen4_sram_write(chip, CYCLE_COUNT_WORD + id, 0,
					      buf, sizeof(buf));
		if (ret)
			dev_warn(chip->dev,
				 "Failed to mirror cycle bucket %d to SRAM: %d\n",
				 id, ret);
		return 0;
	}

	return qcom_fg_gen4_sram_write(chip, CYCLE_COUNT_WORD + id, 0, buf,
				       sizeof(buf));
}

static void qcom_fg_gen4_cycle_count_update(struct qcom_fg_chip *chip,
					    u8 batt_soc, int status,
					    bool charge_done,
					    bool input_present)
{
	int id = batt_soc / FG_CYCLE_BUCKET_SOC_RAW;
	int i, ret;
	u16 count;

	mutex_lock(&chip->cycle_lock);

	if (status == POWER_SUPPLY_STATUS_CHARGING) {
		if (!chip->cycle_started[id] &&
		    id != chip->cycle_last_bucket) {
			chip->cycle_started[id] = true;
			chip->cycle_last_soc[id] = batt_soc;
		}
	} else if (charge_done || !input_present) {
		for (i = 0; i < FG_CYCLE_BUCKET_COUNT; i++) {
			if (!chip->cycle_started[i] ||
			    batt_soc <= chip->cycle_last_soc[i] +
					       FG_CYCLE_BUCKET_SOC_RAW / 2)
				continue;

			if (chip->cycle_count[i] == U16_MAX) {
				chip->cycle_started[i] = false;
				chip->cycle_last_soc[i] = 0;
				chip->cycle_last_bucket = i;
				continue;
			}

			count = chip->cycle_count[i] + 1;
			ret = qcom_fg_gen4_store_cycle_bucket(chip, i, count);
			if (ret) {
				dev_warn(chip->dev,
					 "Failed to store cycle bucket %d: %d\n",
					 i, ret);
				continue;
			}

			chip->cycle_count[i] = count;
			chip->cycle_started[i] = false;
			chip->cycle_last_soc[i] = 0;
			chip->cycle_last_bucket = i;
		}
	}

	mutex_unlock(&chip->cycle_lock);
}

static int qcom_fg_gen4_get_cycle_count(struct qcom_fg_chip *chip, int *count)
{
	u32 sum = 0;
	int i;

	mutex_lock(&chip->cycle_lock);
	for (i = 0; i < FG_CYCLE_BUCKET_COUNT; i++)
		sum += chip->cycle_count[i];
	mutex_unlock(&chip->cycle_lock);

	*count = sum / FG_CYCLE_BUCKET_COUNT;
	return 0;
}

static void qcom_fg_gen4_restart_soc(struct qcom_fg_chip *chip)
{
	int ret;

	/* Clear any stale request, then pulse RESTART_GO and wait for ready. */
	qcom_fg_masked_write(chip, BATT_SOC_RESTART_OFF, RESTART_GO_BIT, 0);

	if (chip->soc_ready_irq)
		reinit_completion(&chip->soc_ready);

	ret = qcom_fg_masked_write(chip, BATT_SOC_RESTART_OFF,
				   RESTART_GO_BIT, RESTART_GO_BIT);
	if (ret) {
		dev_warn(chip->dev, "Failed to trigger FG restart: %d\n", ret);
		return;
	}

	if (chip->soc_ready_irq) {
		unsigned long left;

		left = wait_for_completion_timeout(&chip->soc_ready,
						   msecs_to_jiffies(1000));
		if (!left)
			dev_warn(chip->dev,
				 "Timed out waiting for FG SOC ready\n");
	} else {
		msleep(200);
	}

	ret = qcom_fg_masked_write(chip, BATT_SOC_RESTART_OFF,
				   RESTART_GO_BIT, 0);
	if (ret)
		dev_warn(chip->dev,
			 "Failed to clear FG restart request: %d\n", ret);
}

static bool qcom_fg_profile_integrity_valid(u8 val)
{
	static const u8 valid_values[] = {
		HLOS_RESTART_BIT,
		BOOTLOADER_LOAD_BIT,
		BOOTLOADER_LOAD_BIT | BOOTLOADER_RESTART_BIT,
		BOOTLOADER_RESTART_BIT | HLOS_RESTART_BIT,
		BOOTLOADER_LOAD_BIT | FIRST_PROFILE_LOAD_BIT,
		BOOTLOADER_LOAD_BIT | BOOTLOADER_RESTART_BIT |
			FIRST_PROFILE_LOAD_BIT,
		HLOS_RESTART_BIT | BOOTLOADER_RESTART_BIT |
			FIRST_PROFILE_LOAD_BIT,
	};
	int i;

	val &= ~PROFILE_LOAD_BIT;
	for (i = 0; i < ARRAY_SIZE(valid_values); i++)
		if (val == valid_values[i])
			return true;
	return false;
}

static int qcom_fg_gen4_load_profile(struct qcom_fg_chip *chip)
{
	struct device_node *node = chip->dev->of_node;
	const u8 *data;
	int ret, len;
	u8 val = 0, cfg, zero[2] = {};
	u8 cached[PROFILE_COMP_LEN];

	data = of_get_property(node, "qcom,fg-profile-data", &len);
	if (!data) {
		dev_info(chip->dev,
			 "No battery profile data, skipping profile load\n");
		return 0;
	}

	if (len != PROFILE_LEN) {
		dev_err(chip->dev,
			"Battery profile incorrect size: %d (expected %d)\n",
			len, PROFILE_LEN);
		return -EINVAL;
	}

	/*
	 * Match 4.14: if the FG already has the same profile loaded (first
	 * 24 bytes identify the profile), do not rewrite it or restart SOC.
	 */
	if (!qcom_fg_gen4_sram_read(chip, PROFILE_LOAD_WORD, 0, cached,
				    sizeof(cached)) &&
	    !qcom_fg_gen4_sram_read(chip, PROFILE_INTEGRITY_WORD, 0,
				    &val, 1) &&
	    (val & PROFILE_LOAD_BIT) &&
	    qcom_fg_profile_integrity_valid(val) &&
	    !memcmp(cached, data, sizeof(cached))) {
		dev_info(chip->dev, "Battery profile already loaded\n");
		return 0;
	}

	/* Mirror the 4.14 profile-load handshake with the FG firmware. */
	qcom_fg_masked_write(chip, BATT_SOC_RESTART_OFF, RESTART_GO_BIT, 0);

	ret = qcom_fg_gen4_sram_write(chip, PROFILE_LOAD_WORD, 0, (u8 *)data,
				      PROFILE_LEN);
	if (ret) {
		dev_err(chip->dev, "Failed to write battery profile: %d\n",
			ret);
		return ret;
	}

	/* Enable voltage/current side loading and clear first ADC sample. */
	cfg = 1;
	ret = qcom_fg_gen4_sram_write(chip, SYS_CONFIG_WORD, 0, &cfg, 1);
	if (ret)
		dev_warn(chip->dev, "Failed to set SYS_CONFIG: %d\n", ret);
	ret = qcom_fg_gen4_sram_write(chip, FIRST_LOG_CURRENT_V2_WORD, 0,
				      zero, sizeof(zero));
	if (ret)
		dev_warn(chip->dev,
			 "Failed to clear FIRST_LOG_CURRENT: %d\n", ret);

	val = HLOS_RESTART_BIT | PROFILE_LOAD_BIT;
	ret = qcom_fg_gen4_sram_write(chip, PROFILE_INTEGRITY_WORD, 0, &val,
				      1);
	if (ret)
		return ret;

	qcom_fg_gen4_restart_soc(chip);

	/* Disable side loading again. */
	cfg = 0;
	qcom_fg_gen4_sram_write(chip, SYS_CONFIG_WORD, 0, &cfg, 1);

	dev_info(chip->dev, "Battery profile loaded successfully\n");
	return 0;
}

static void qcom_fg_encode_ki_coeff(u8 *buf, int val)
{
	buf[0] = (u8)div_s64((s64)val * 1000, 61035);
}

static void qcom_fg_encode_ki_coeff_thresh(u8 *buf, int val)
{
	buf[0] = (u8)div_s64((s64)val * 1000, 15625);
}

static void qcom_fg_encode_voltage(u8 *buf, int val_mv)
{
	s64 raw = div_s64((s64)val_mv * 1000000, 244141);

	put_unaligned_le16((u16)raw, buf);
}

static void qcom_fg_encode_current(u8 *buf, int val_ma)
{
	s64 raw = div_s64((s64)val_ma * 100000, 48828);

	put_unaligned_le16((u16)raw, buf);
}

static void qcom_fg_encode_vbatt_low(u8 *buf, int val_mv)
{
	buf[0] = (u8)div_s64((s64)(val_mv - 2000) * 1000, 15625);
}

struct qcom_fg_u32_param {
	const char *prop;
	u16 word;
	u8 offset;
	u8 len;
	void (*encode)(u8 *buf, int val);
};

static const struct qcom_fg_u32_param qcom_fg_u32_params[] = {
	{ "qcom,fg-cutoff-voltage", CUTOFF_VOLT_WORD, 0, 2,
	  qcom_fg_encode_voltage },
	{ "qcom,fg-cutoff-current", CUTOFF_CURR_WORD, 0, 2,
	  qcom_fg_encode_current },
	{ "qcom,fg-empty-voltage", VBATT_LOW_WORD, 1, 1,
	  qcom_fg_encode_vbatt_low },
	{ "qcom,fg-sys-term-current", SYS_TERM_CURR_WORD, 0, 2,
	  qcom_fg_encode_current },
	{ "qcom,ki-coeff-low-chg", KI_COEFF_LOW_CHG_WORD,
	  KI_COEFF_LOW_CHG_OFFSET, 1, qcom_fg_encode_ki_coeff },
	{ "qcom,ki-coeff-med-chg", KI_COEFF_MED_CHG_WORD,
	  KI_COEFF_MED_CHG_OFFSET, 1, qcom_fg_encode_ki_coeff },
	{ "qcom,ki-coeff-hi-chg", KI_COEFF_HI_CHG_WORD,
	  KI_COEFF_HI_CHG_OFFSET, 1, qcom_fg_encode_ki_coeff },
	{ "qcom,ki-coeff-chg-low-med-thresh-ma",
	  KI_COEFF_LO_MED_CHG_THR_WORD, KI_COEFF_LO_MED_CHG_THR_OFFSET, 1,
	  qcom_fg_encode_ki_coeff_thresh },
	{ "qcom,ki-coeff-chg-med-hi-thresh-ma",
	  KI_COEFF_MED_HI_CHG_THR_WORD, KI_COEFF_MED_HI_CHG_THR_OFFSET, 1,
	  qcom_fg_encode_ki_coeff_thresh },
};

static int qcom_fg_gen4_write_u32_param(struct qcom_fg_chip *chip,
					struct device_node *node,
					const struct qcom_fg_u32_param *p)
{
	u32 val;
	u8 buf[2] = {};

	if (of_property_read_u32(node, p->prop, &val))
		return 0;

	p->encode(buf, (int)val);
	return qcom_fg_gen4_sram_write(chip, p->word, p->offset, buf,
				       p->len);
}

static int qcom_fg_gen4_configure_params(struct qcom_fg_chip *chip)
{
	struct device_node *node = chip->dev->of_node;
	const struct qcom_fg_u32_param *p;
	u32 arr[2];
	u8 buf[2];
	int ret, i;

	for (i = 0; i < ARRAY_SIZE(qcom_fg_u32_params); i++) {
		p = &qcom_fg_u32_params[i];
		ret = qcom_fg_gen4_write_u32_param(chip, node, p);
		if (ret)
			return ret;
	}

	if (!of_property_read_u32_array(node, "qcom,fg-esr-timer-chg-slow",
					arr, 2)) {
		/* DT order [init, max]; SRAM layout byte0=max, byte1=init */
		buf[0] = (u8)arr[1];
		buf[1] = (u8)arr[0];
		ret = qcom_fg_gen4_sram_write(chip, ESR_TIMER_CHG_WORD, 0, buf,
					      2);
		if (ret)
			return ret;
	}

	if (!of_property_read_u32_array(node,
					"qcom,fg-esr-timer-dischg-slow",
					arr, 2)) {
		buf[0] = (u8)arr[1];
		buf[1] = (u8)arr[0];
		ret = qcom_fg_gen4_sram_write(chip, ESR_TIMER_DISCHG_WORD, 0,
					      buf, 2);
		if (ret)
			return ret;
	}

	if (!of_property_read_u32_array(node, "qcom,fg-esr-cal-soc-thresh",
					arr, 2)) {
		u8 b = (u8)arr[0];

		ret = qcom_fg_gen4_sram_write(chip, ESR_CAL_SOC_MIN_WORD, 1,
					      &b, 1);
		if (ret)
			return ret;
		b = (u8)arr[1];
		ret = qcom_fg_gen4_sram_write(chip, ESR_CAL_THRESH_WORD, 0,
					      &b, 1);
		if (ret)
			return ret;
	}

	if (!of_property_read_u32_array(node, "qcom,fg-esr-cal-temp-thresh",
					arr, 2)) {
		u8 b = (u8)arr[0];

		ret = qcom_fg_gen4_sram_write(chip, ESR_CAL_THRESH_WORD, 1,
					      &b, 1);
		if (ret)
			return ret;
		b = (u8)arr[1];
		ret = qcom_fg_gen4_sram_write(chip, ESR_PULSE_THRESH_WORD, 0,
					      &b, 1);
		if (ret)
			return ret;
	}

	dev_info(chip->dev, "FG parameters configured\n");
	return 0;
}

static int qcom_fg_gen4_init_capacity(struct qcom_fg_chip *chip)
{
	struct device_node *node = chip->dev->of_node;
	s64 nom_cap = 0, learned = 0, d;
	bool store_learned = false;
	int nom_cap_mah;
	u8 buf[2];
	int ret;

	ret = qcom_fg_gen4_sram_read(chip, NOM_CAP_WORD, 0, buf, 2);
	if (!ret) {
		nom_cap_mah = get_unaligned_le16(buf);
		nom_cap = (s64)nom_cap_mah * 1000;
	}
	if (nom_cap <= 0) {
		if (chip->batt_info->charge_full_design_uah <= 0)
			return -EINVAL;

		nom_cap = chip->batt_info->charge_full_design_uah;
		nom_cap_mah = (int)div_s64(nom_cap, 1000);
		put_unaligned_le16(nom_cap_mah, buf);
		ret = qcom_fg_gen4_sram_write(chip, NOM_CAP_WORD, 0, buf, 2);
		if (ret)
			dev_warn(chip->dev, "Failed to write NOM_CAP: %d\n",
				 ret);
	}

	mutex_lock(&chip->cl_lock);
	ret = qcom_fg_gen4_get_learned_capacity(chip, &learned);
	if (ret || learned <= 0) {
		learned = nom_cap;
		store_learned = true;
	} else {
		d = learned > nom_cap ? learned - nom_cap : nom_cap - learned;
		if (d > nom_cap / 2) {
			dev_warn(chip->dev,
				 "Learned capacity %lld uAh outside 50%% of nominal; resetting to %lld uAh\n",
				 learned, nom_cap);
			learned = nom_cap;
			store_learned = true;
		}
	}

	if (store_learned) {
		ret = qcom_fg_gen4_store_learned_capacity(chip, learned);
		if (ret)
			dev_warn(chip->dev,
				 "Failed to initialize learned capacity: %d\n",
				 ret);
	}
	mutex_unlock(&chip->cl_lock);

	chip->nom_cap_uah = nom_cap;
	WRITE_ONCE(chip->learned_cap_uah, learned);

	if (of_property_read_u32(node, "qcom,battery-nominal-voltage-uv",
				 &chip->nom_voltage_uv)) {
		u32 vmin = chip->batt_info->voltage_min_design_uv;
		u32 vmax = chip->batt_info->voltage_max_design_uv;

		if (vmin > 0 && vmax > 0)
			chip->nom_voltage_uv = (vmin + vmax) / 2;
		else
			chip->nom_voltage_uv =
				QCOM_FG_NOMINAL_VOLTAGE_FLOOR_UV;
	}

	chip->manufacturer = "Unknown";
	chip->model_name = "Unknown";
	of_property_read_string(node, "qcom,battery-manufacturer",
				&chip->manufacturer);
	of_property_read_string(node, "qcom,battery-model-name",
				&chip->model_name);

	if (of_property_read_u32(node, "qcom,cl-start-capacity",
				 &chip->cl_max_start_soc) ||
	    !chip->cl_max_start_soc)
		chip->cl_max_start_soc = 15;

	if (of_property_read_u32(node, "qcom,cl-max-increment",
				 &chip->cl_max_cap_inc))
		chip->cl_max_cap_inc = 5;

	if (of_property_read_u32(node, "qcom,cl-max-decrement",
				 &chip->cl_max_cap_dec))
		chip->cl_max_cap_dec = 100;

	if (of_property_read_u32(node, "qcom,cl-min-temp",
				 &chip->cl_min_temp))
		chip->cl_min_temp = DEFAULT_CL_MIN_TEMP_DECIDEGC;

	if (of_property_read_u32(node, "qcom,cl-max-temp",
				 &chip->cl_max_temp))
		chip->cl_max_temp = DEFAULT_CL_MAX_TEMP_DECIDEGC;

	if (chip->cl_min_temp > chip->cl_max_temp)
		chip->cl_min_temp = DEFAULT_CL_MIN_TEMP_DECIDEGC,
		chip->cl_max_temp = DEFAULT_CL_MAX_TEMP_DECIDEGC;
	if (chip->cl_max_cap_inc > 1000)
		chip->cl_max_cap_inc = 1000;
	if (chip->cl_max_cap_dec > 1000)
		chip->cl_max_cap_dec = 1000;

	dev_info(chip->dev,
		 "FG gen4 initialized: nom_cap=%lld uAh learned=%lld uAh\n",
		 chip->nom_cap_uah, learned);
	return 0;
}

static int qcom_fg_gen4_prime_if_needed(struct qcom_fg_chip *chip,
					u32 target)
{
	int cc_soc, ret, diff;

	ret = qcom_fg_gen4_get_cc_soc_sw(chip, &cc_soc);
	if (ret)
		return ret;

	diff = cc_soc > (int)target ? cc_soc - (int)target :
				      (int)target - cc_soc;
	if (diff <= CC_SOC_MAX / 200)
		return 0;

	return qcom_fg_gen4_prime_cc_soc_sw(chip, target);
}

static s64
qcom_fg_gen4_cap_learning_post_process(struct qcom_fg_chip *chip, s64 final)
{
	s64 max_inc, min_dec;

	max_inc = div64_s64(chip->learned_cap_uah *
			    (1000 + chip->cl_max_cap_inc), 1000);
	min_dec = div64_s64(chip->learned_cap_uah *
			    (1000 - chip->cl_max_cap_dec), 1000);
	if (min_dec < 0)
		min_dec = 0;

	return clamp_t(s64, final, min_dec, max_inc);
}

static int qcom_fg_gen4_cap_learning_done(struct qcom_fg_chip *chip,
					  int batt_soc_cp)
{
	int cc_soc_sw, delta_pct, frac = 0, ret;
	s64 init_cap, frac_cap, cap_delta, final, new_cap;

	ret = qcom_fg_gen4_get_cc_soc_sw(chip, &cc_soc_sw);
	if (ret)
		return ret;

	delta_pct = div_s64_rem((s64)(cc_soc_sw - chip->cl_init_cc_soc_sw) *
				100, CC_SOC_MAX, &frac);
	if (delta_pct < 50) {
		if (delta_pct < 0)
			dev_warn(chip->dev,
				 "Capacity learning: negative delta %d%%, skipping\n",
				 delta_pct);
		else
			dev_dbg(chip->dev,
				"Capacity learning: delta %d%% too small\n",
				delta_pct);
		return -ERANGE;
	}

	init_cap = div64_s64(chip->learned_cap_uah *
			     chip->cl_init_batt_soc_cp, CENTI_FULL_SOC);
	cap_delta = div64_s64(chip->learned_cap_uah * delta_pct, 100);
	frac_cap = div64_s64(chip->learned_cap_uah * frac,
			     (s64)CC_SOC_MAX * 100);
	final = init_cap + cap_delta + frac_cap;
	new_cap = qcom_fg_gen4_cap_learning_post_process(chip, final);

	ret = qcom_fg_gen4_store_learned_capacity(chip, new_cap);
	if (ret)
		return ret;

	WRITE_ONCE(chip->learned_cap_uah, new_cap);
	dev_info(chip->dev,
		 "Capacity learning done: %lld uAh (delta %lld uAh)\n",
		 new_cap, new_cap - init_cap);

	ret = qcom_fg_gen4_prime_cc_soc_sw(chip, CC_SOC_MAX);
	if (ret)
		dev_warn(chip->dev,
			 "Failed to prime CC_SOC_SW after learning: %d\n",
			 ret);
	return 0;
}

static void qcom_fg_gen4_cap_learning_abort(struct qcom_fg_chip *chip,
					    int batt_soc_cp, const char *reason)
{
	chip->cl_active = false;
	qcom_fg_gen4_prime_cc_soc_sw_from_cp(chip, batt_soc_cp);
	dev_dbg(chip->dev, "Capacity learning aborted: %s\n", reason);
}

static bool qcom_fg_gen4_cap_learning_update(struct qcom_fg_chip *chip,
					     int batt_temp, int batt_soc_cp,
					     int status, bool charge_done,
					     bool input_present)
{
	s64 old_cap = READ_ONCE(chip->learned_cap_uah);
	bool prime_check_done = false;

	if (old_cap <= 0)
		return false;

	mutex_lock(&chip->cl_lock);

	if (batt_temp < chip->cl_min_temp || batt_temp > chip->cl_max_temp) {
		if (chip->cl_active)
			qcom_fg_gen4_cap_learning_abort(chip, batt_soc_cp,
							"temperature");
		goto check_prime;
	}

	if (chip->cl_active) {
		if (charge_done) {
			if (qcom_fg_gen4_cap_learning_done(chip,
							   batt_soc_cp) == 0)
				prime_check_done = true;
			chip->cl_active = false;
		} else if (status == POWER_SUPPLY_STATUS_NOT_CHARGING) {
			qcom_fg_gen4_cap_learning_abort(chip, batt_soc_cp,
							"not charging");
		} else if (status == POWER_SUPPLY_STATUS_DISCHARGING &&
			   !input_present) {
			qcom_fg_gen4_cap_learning_abort(chip, batt_soc_cp,
							"input removed");
		}
	} else if (status == POWER_SUPPLY_STATUS_CHARGING &&
		   input_present) {
		int pct = DIV_ROUND_CLOSEST(batt_soc_cp, 100);

		if (pct <= chip->cl_max_start_soc) {
			chip->cl_init_batt_soc_cp = batt_soc_cp;
			if (qcom_fg_gen4_prime_cc_soc_sw_from_cp(
				    chip, batt_soc_cp) == 0 &&
			    qcom_fg_gen4_get_cc_soc_sw(
				    chip, &chip->cl_init_cc_soc_sw) == 0) {
				chip->cl_active = true;
				dev_info(chip->dev,
					 "Capacity learning started at SOC %d%%\n",
					 pct);
			}
		}
	}

check_prime:
	if (!chip->cl_active && !prime_check_done &&
	    status != POWER_SUPPLY_STATUS_CHARGING) {
		if (charge_done)
			qcom_fg_gen4_prime_if_needed(chip, CC_SOC_MAX);
		else
			qcom_fg_gen4_prime_if_needed(
				chip, qcom_fg_cp_to_cc_soc(batt_soc_cp));
	}

	mutex_unlock(&chip->cl_lock);
	return READ_ONCE(chip->learned_cap_uah) != old_cap;
}

static int qcom_fg_read_charger_state(struct qcom_fg_chip *chip,
				      int *chg_status, bool *online)
{
	union power_supply_propval prop;
	int ret;

	*chg_status = POWER_SUPPLY_STATUS_UNKNOWN;
	*online = false;
	if (!chip->chg_psy)
		return -ENODEV;

	ret = power_supply_get_property(chip->chg_psy,
					POWER_SUPPLY_PROP_STATUS, &prop);
	if (!ret)
		*chg_status = prop.intval;

	ret = power_supply_get_property(chip->chg_psy,
					POWER_SUPPLY_PROP_ONLINE, &prop);
	if (!ret)
		*online = !!prop.intval;
	else
		*online = (*chg_status == POWER_SUPPLY_STATUS_CHARGING ||
			   *chg_status == POWER_SUPPLY_STATUS_FULL);

	return 0;
}

static int qcom_fg_compute_status(struct qcom_fg_chip *chip,
				  int chg_status, bool online)
{
	int cur = 0, ret;
	bool have_cur = false;

	if (chip->ops && chip->ops->get_current) {
		ret = chip->ops->get_current(chip, &cur);
		have_cur = !ret;
	}

	if (have_cur && cur > FG_STATUS_CURRENT_THRESH_UA) {
		if (chg_status == POWER_SUPPLY_STATUS_FULL && cur < 300000)
			return POWER_SUPPLY_STATUS_FULL;
		return POWER_SUPPLY_STATUS_CHARGING;
	}

	/*
	 * Real discharge current is authoritative even if a stale charger
	 * driver still reports VBUS/FULL after an unplug.
	 */
	if (have_cur && cur < -FG_STATUS_CURRENT_THRESH_UA)
		return POWER_SUPPLY_STATUS_DISCHARGING;

	if (chg_status == POWER_SUPPLY_STATUS_FULL)
		return online ? POWER_SUPPLY_STATUS_FULL :
				POWER_SUPPLY_STATUS_DISCHARGING;
	if (chg_status == POWER_SUPPLY_STATUS_CHARGING)
		return online ? POWER_SUPPLY_STATUS_CHARGING :
				POWER_SUPPLY_STATUS_DISCHARGING;
	if (chg_status == POWER_SUPPLY_STATUS_NOT_CHARGING)
		return online ? POWER_SUPPLY_STATUS_NOT_CHARGING :
				POWER_SUPPLY_STATUS_DISCHARGING;
	return POWER_SUPPLY_STATUS_DISCHARGING;
}

static void qcom_fg_update_status_once(struct qcom_fg_chip *chip)
{
	int chg_status, new_status;
	bool online, input_present, was_online;
	bool changed = false;

	qcom_fg_read_charger_state(chip, &chg_status, &online);
	new_status = qcom_fg_compute_status(chip, chg_status, online);
	/*
	 * While charging the FG current is also a reliable input-present
	 * indication, even if the charger online property lags. If the FG
	 * reports real discharge, do not trust a stale charger-online bit.
	 */
	input_present = new_status == POWER_SUPPLY_STATUS_CHARGING ||
			(online && new_status != POWER_SUPPLY_STATUS_DISCHARGING);
	was_online = READ_ONCE(chip->input_present);

	if (new_status != POWER_SUPPLY_STATUS_UNKNOWN &&
	    READ_ONCE(chip->status) != new_status) {
		WRITE_ONCE(chip->status, new_status);
		changed = true;
	}
	if (was_online != input_present) {
		WRITE_ONCE(chip->input_present, input_present);
		changed = true;
	}
	WRITE_ONCE(chip->charge_done,
		   READ_ONCE(chip->status) == POWER_SUPPLY_STATUS_FULL);

	if (changed && chip->batt_psy) {
		dev_dbg(chip->dev, "battery status %d online %d\n",
			READ_ONCE(chip->status), online);
		power_supply_changed(chip->batt_psy);
		if (chip->gen4)
			mod_delayed_work(system_wq, &chip->soc_monitor_work, 0);
	}
}

static void qcom_fg_smooth_soc(struct qcom_fg_chip *chip, int raw_soc,
			       int current_ua)
{
	int last = chip->batt_soc;
	unsigned long elapsed_jiffies;
	int elapsed_sec, delta_time, soc_changed;
	int diff, batt_temp = 250;

	chip->raw_soc = raw_soc;
	if (last < 0) {
		chip->batt_soc = raw_soc;
		chip->last_soc_change_jiffies = jiffies;
		chip->update_now = false;
		return;
	}

	if (chip->ops && chip->ops->get_temperature &&
	    chip->ops->get_temperature(chip, &batt_temp))
		batt_temp = 250;

	elapsed_jiffies = jiffies - chip->last_soc_change_jiffies;
	elapsed_sec = (int)(elapsed_jiffies / HZ);
	diff = abs(raw_soc - last);

	/* Ported from 4.14 fg_battery_soc_smooth_tracking(). */
	if (batt_temp > 150) {
		/* Normal temperature: 1% per 20 s while charging or on >2% jumps. */
		if (current_ua > 0 || diff > 2)
			delta_time = elapsed_sec / 20;
		else
			delta_time = elapsed_sec / 60;
	} else {
		/* Low temperature: faster tracking under heavy load. */
		if (abs(current_ua) > 1000000 || diff > 2)
			delta_time = elapsed_sec / 10;
		else
			delta_time = elapsed_sec / 20;
	}

	soc_changed = min(1, max(0, delta_time));

	if (last != 100 && raw_soc >= 95 &&
	    READ_ONCE(chip->status) == POWER_SUPPLY_STATUS_FULL)
		last = chip->update_now ? 100 : min(100, last + soc_changed);
	else if (last < raw_soc && current_ua > 0)
		last = chip->update_now ? raw_soc : min(raw_soc,
						       last + soc_changed);
	else if (last > raw_soc &&
		 READ_ONCE(chip->status) != POWER_SUPPLY_STATUS_FULL &&
		 current_ua < 0)
		last = chip->update_now ? raw_soc : max(raw_soc,
						       last - soc_changed);

	chip->update_now = false;
	if (last != chip->batt_soc) {
		chip->batt_soc = last;
		chip->last_soc_change_jiffies = jiffies;
	}
}

static void qcom_fg_gen4_algorithms_update(struct qcom_fg_chip *chip)
{
	bool charge_done, input_present, cap_changed;
	int status, batt_soc_cp = 0, batt_temp = 0;
	u8 batt_soc_raw = 0;
	int ret;

	ret = qcom_fg_gen4_get_batt_soc(chip, &batt_soc_cp, &batt_soc_raw);
	if (ret) {
		dev_warn_ratelimited(chip->dev,
				     "Failed to read FG BATT_SOC: %d\n", ret);
		return;
	}

	status = READ_ONCE(chip->status);
	charge_done = READ_ONCE(chip->charge_done);
	input_present = READ_ONCE(chip->input_present);

	qcom_fg_gen4_cycle_count_update(chip, batt_soc_raw, status,
					charge_done, input_present);

	if (chip->ops && chip->ops->get_temperature) {
		ret = chip->ops->get_temperature(chip, &batt_temp);
		if (ret)
			return;
	}

	cap_changed = qcom_fg_gen4_cap_learning_update(
		chip, batt_temp, batt_soc_cp, status, charge_done,
		input_present);
	if (cap_changed && chip->batt_psy)
		power_supply_changed(chip->batt_psy);
}

static void qcom_fg_soc_monitor_work(struct work_struct *work)
{
	struct qcom_fg_chip *chip = container_of(work, struct qcom_fg_chip,
						 soc_monitor_work.work);
	int current_ua = 0, raw_pct = 0, ret;
	u8 raw_msoc = 0;
	bool have_cur = false;

	if (!chip->gen4)
		return;

	if (chip->nabu) {
		if (!READ_ONCE(chip->soc_tracking))
			return;
		nabu_refresh_soc(chip, &raw_pct);
		goto algorithms;
	}

	if (chip->ops && chip->ops->get_current)
		have_cur = !chip->ops->get_current(chip, &current_ua);

	ret = qcom_fg_read_raw_capacity(chip, &raw_msoc, &raw_pct);
	if (!ret) {
		int old_soc = chip->batt_soc;

		qcom_fg_smooth_soc(chip, raw_pct,
				   have_cur ? current_ua : 0);
		if (chip->batt_soc != old_soc && chip->batt_psy)
			power_supply_changed(chip->batt_psy);
	}

algorithms:
	if (chip->gen4_sram_ok)
		qcom_fg_gen4_algorithms_update(chip);

	schedule_delayed_work(&chip->soc_monitor_work,
			      msecs_to_jiffies(FG_SOC_MONITOR_MS));
}

static irqreturn_t qcom_fg_handle_soc_delta(int irq, void *data)
{
	struct qcom_fg_chip *chip = data;

	dev_dbg(chip->dev, "SOC changed");
	if (chip->gen4) {
		mod_delayed_work(system_wq, &chip->soc_monitor_work, 0);
	} else if (chip->batt_psy) {
		power_supply_changed(chip->batt_psy);
	}

	return IRQ_HANDLED;
}

static irqreturn_t qcom_fg_handle_soc_ready(int irq, void *data)
{
	struct qcom_fg_chip *chip = data;

	complete(&chip->soc_ready);
	return IRQ_HANDLED;
}

static irqreturn_t qcom_fg_handle_mem_avail(int irq, void *data)
{
	struct qcom_fg_chip *chip = data;

	if (qcom_fg_sram_check_access(chip)) {
		complete_all(&chip->sram_access_granted);
		dev_dbg(chip->dev, "SRAM access granted");
	} else {
		complete_all(&chip->sram_access_revoked);
		dev_dbg(chip->dev, "SRAM access revoked");
	}

	return IRQ_HANDLED;
}

static void qcom_fg_status_changed_worker(struct work_struct *work)
{
	struct qcom_fg_chip *chip = container_of(work, struct qcom_fg_chip,
						status_changed_work.work);

	qcom_fg_update_status_once(chip);
	if (chip->gen4)
		schedule_delayed_work(&chip->status_changed_work,
				      msecs_to_jiffies(FG_STATUS_POLL_MS));
}

static int qcom_fg_notifier_call(struct notifier_block *nb,
		unsigned long val, void *v)
{
	struct qcom_fg_chip *chip = container_of(nb, struct qcom_fg_chip, nb);
	struct power_supply *psy = v;

	if (psy != chip->chg_psy)
		return NOTIFY_OK;

	if (chip->gen4) {
		mod_delayed_work(system_wq, &chip->status_changed_work, 0);
	} else {
		union power_supply_propval propval;
		int new_status;

		if (power_supply_get_property(psy, POWER_SUPPLY_PROP_STATUS,
					      &propval))
			return NOTIFY_OK;
		new_status = propval.intval;
		if (chip->status != new_status) {
			WRITE_ONCE(chip->status, new_status);
			if (chip->batt_psy)
				power_supply_changed(chip->batt_psy);
		}
	}

	return NOTIFY_OK;
}

/* The bootloader reports authentication and ROM detection for each pack. */
static bool nabu_packs_verified(const char *args)
{
	static const char key[] = "androidboot.batt_verified_result=";
	bool found = false;
	size_t len;

	while (*args) {
		args += strspn(args, " \t");
		len = strcspn(args, " \t");
		if (!strncmp(args, key, sizeof(key) - 1)) {
			if (found || len != sizeof(key) - 1 + 4 ||
			    memcmp(args + sizeof(key) - 1, "1111", 4))
				return false;
			found = true;
		}
		args += len;
	}
	return found;
}

/*
 * The K82 Sunwoda thermistor calibration is outside the 416-byte profile.
 * Match the board's Gen4 setup even when the bootloader cached the profile.
 */
static int nabu_init_thermistor(struct qcom_fg_chip *chip)
{
	static const u16 coeff[] = { 0x2319, 0x0cb5, 0xdb70, 0xc48e, 0x856b };
	u8 data[sizeof(coeff)], check[sizeof(coeff)];
	u8 center = 0x70, freq = 8, val;
	int ret, i;

	for (i = 0; i < ARRAY_SIZE(coeff); i++)
		put_unaligned_le16(coeff[i], data + 2 * i);

	ret = qcom_fg_gen4_sram_write(chip, BATT_THERM_COEFF_WORD, 0, data, sizeof(data));
	if (ret)
		return ret;
	ret = qcom_fg_gen4_sram_write(chip, BATT_THERM_CONFIG_WORD, 1, &center, 1);
	if (ret)
		return ret;
	ret = qcom_fg_masked_write(chip, ADC_RR_BATT_THERM_CFG,
				   BATT_THERM_PULL_UP_MASK, BATT_THERM_PULL_UP_100K);
	if (ret)
		return ret;
	ret = qcom_fg_write(chip, &freq, ADC_RR_BATT_THERM_FREQ, 1);
	if (ret)
		return ret;

	ret = qcom_fg_gen4_sram_read(chip, BATT_THERM_COEFF_WORD, 0, check, sizeof(check));
	if (ret || memcmp(check, data, sizeof(data)))
		return ret ?: -EIO;
	ret = qcom_fg_gen4_sram_read(chip, BATT_THERM_CONFIG_WORD, 1, &val, 1);
	if (ret || val != center)
		return ret ?: -EIO;
	ret = qcom_fg_read(chip, &val, ADC_RR_BATT_THERM_CFG, 1);
	if (ret || (val & BATT_THERM_PULL_UP_MASK) != BATT_THERM_PULL_UP_100K)
		return ret ?: -EIO;
	ret = qcom_fg_read(chip, &val, ADC_RR_BATT_THERM_FREQ, 1);
	if (ret || val != freq)
		return ret ?: -EIO;

	/* Publish the completed calibration to concurrent temperature readers. */
	smp_store_release(&chip->therm_ready, true);
	dev_info(chip->dev, "Nabu Gen4 thermistor calibration verified\n");
	return 0;
}

static int qcom_fg_gen4_hw_init(struct qcom_fg_chip *chip)
{
	struct device_node *node = chip->dev->of_node;
	const struct qcom_spmi_pmic *pmic;
	const char *args;
	bool ready;
	int ret;

	if (of_find_property(node, "nvmem", NULL)) {
		chip->nvmem = devm_nvmem_device_get(chip->dev, "fg_sdam");
		if (IS_ERR(chip->nvmem)) {
			ret = PTR_ERR(chip->nvmem);
			chip->nvmem = NULL;
			if (ret == -EPROBE_DEFER)
				return ret;
			dev_warn(chip->dev,
				 "Failed to get FG SDAM, using SRAM only: %d\n",
				 ret);
		}
	}

	pmic = qcom_pmic_get(chip->dev);
	if (!IS_ERR_OR_NULL(pmic)) {
		dev_info(chip->dev,
			 "PM8150B subtype 0x%x major %u\n",
			 pmic->subtype, pmic->major);
		if (pmic->subtype == PM8150B_SUBTYPE && pmic->major == 1) {
			chip->v1_layout = true;
			chip->v1_dma_wa = true;
		}
	} else {
		dev_warn(chip->dev,
			 "PMIC revision unavailable, assuming PM8150B v2 layout\n");
	}

	if (chip->v1_layout) {
		dev_info(chip->dev, "Using PM8150B v1 FG SRAM layout with DMA WA\n");
		chip->batt_soc_word = BATT_SOC_WORD_V1;
		chip->cc_soc_sw_word = CC_SOC_SW_WORD_V1;
		chip->cc_soc_word = CC_SOC_WORD_V1;
		chip->act_batt_cap_word = ACT_BATT_CAP_WORD_V1;
	} else {
		dev_info(chip->dev, "Using PM8150B v2 FG SRAM layout\n");
		chip->batt_soc_word = BATT_SOC_WORD_V2;
		chip->cc_soc_sw_word = CC_SOC_SW_WORD_V2;
		chip->cc_soc_word = CC_SOC_WORD_V2;
		chip->act_batt_cap_word = ACT_BATT_CAP_WORD_V2;
	}

	ret = qcom_fg_gen4_dma_init(chip);
	if (ret) {
		dev_warn(chip->dev,
			 "FG gen4 DMA init failed, using legacy capacity path: %d\n",
			 ret);
		return 0;
	}
	WRITE_ONCE(chip->gen4_sram_ok, true);

	ret = qcom_fg_gen4_load_profile(chip);
	ready = !ret && of_property_present(node, "qcom,fg-profile-data");
	if (ret)
		dev_warn(chip->dev,
			 "Failed to load battery profile, continuing: %d\n",
			 ret);

	if (chip->v1_dma_wa)
		msleep(1000);

	ret = qcom_fg_gen4_configure_params(chip);
	ready = ready && !ret;
	if (ret)
		dev_warn(chip->dev,
			 "Failed to configure FG parameters: %d\n", ret);

	if (chip->nabu && ready) {
		ret = nabu_init_thermistor(chip);
		if (ret) {
			dev_err(chip->dev, "Nabu thermistor setup failed: %d\n", ret);
			ready = false;
		}
	}

	ret = qcom_fg_gen4_init_capacity(chip);
	if (ret)
		dev_warn(chip->dev,
			 "Failed to initialize FG capacity: %d\n", ret);

	if (chip->nabu) {
		ready = ready && !ret && of_chosen &&
			!of_property_read_string(of_chosen, "bootargs", &args) &&
			nabu_packs_verified(args);
		WRITE_ONCE(chip->packs_verified, ready);
		dev_info(chip->dev, "Nabu bootloader pack verification and FG ready: %d\n",
			 ready);
		power_supply_changed(chip->batt_psy);
	}

	ret = qcom_fg_gen4_restore_cycle_count(chip);
	if (ret)
		dev_warn(chip->dev,
			 "Failed to initialize cycle count: %d\n", ret);

	return 0;
}

static int qcom_fg_probe(struct platform_device *pdev)
{
	struct power_supply_config supply_config = {};
	struct qcom_fg_chip *chip;
	const __be32 *prop_addr;
	int irq;
	u8 dma_status;
	bool error_present;
	int ret;

	chip = devm_kzalloc(&pdev->dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->dev = &pdev->dev;
	chip->ops = of_device_get_match_data(&pdev->dev);
	chip->gen4 = chip->ops == &ops_fg_gen4;
	chip->status = POWER_SUPPLY_STATUS_UNKNOWN;
	chip->batt_soc = -1;
	chip->cycle_last_bucket = -1;

	mutex_init(&chip->soc_lock);
	mutex_init(&chip->dma_lock);
	mutex_init(&chip->cl_lock);
	mutex_init(&chip->cycle_lock);
	init_completion(&chip->soc_ready);
	INIT_DELAYED_WORK(&chip->status_changed_work,
			  qcom_fg_status_changed_worker);
	INIT_DELAYED_WORK(&chip->soc_monitor_work, qcom_fg_soc_monitor_work);

	chip->regmap = dev_get_regmap(pdev->dev.parent, NULL);
	if (!chip->regmap) {
		dev_err(chip->dev, "Failed to locate the regmap\n");
		return -ENODEV;
	}

	/* Get base address */
	prop_addr = of_get_address(pdev->dev.of_node, 0, NULL, NULL);
	if (!prop_addr) {
		dev_err(chip->dev, "Failed to read SOC base address from dt\n");
		return -EINVAL;
	}
	chip->base = be32_to_cpu(*prop_addr);

	/*
	 * Change the FG_MEM_INT interrupt to track IACS_READY
	 * condition instead of end-of-transaction. This makes sure
	 * that the next transaction starts only after the hw is ready.
	 * IACS_INTR_SRC_SLCT is BIT(3)
	 */
	ret = qcom_fg_masked_write(chip,
		MEM_INTF_IMA_CFG(chip), BIT(3), BIT(3));
	if (ret) {
		dev_err(chip->dev,
			"Failed to configure interrupt sourete: %d\n", ret);
		return ret;
	}

	ret = qcom_fg_clear_ima(chip, true);
	if (ret && ret != -EAGAIN) {
		dev_err(chip->dev, "Failed to clear IMA exception: %d\n", ret);
		return ret;
	}

	/* Check and clear DMA errors */
	ret = qcom_fg_read(chip, &dma_status, MEM_IF_DMA_STS(chip), 1);
	if (ret < 0) {
		dev_err(chip->dev, "Failed to read dma_status: %d\n", ret);
		return ret;
	}

	error_present = dma_status & (BIT(1) | BIT(2));
	ret = qcom_fg_masked_write(chip, MEM_IF_DMA_CTL(chip), BIT(0),
			error_present ? BIT(0) : 0);
	if (ret < 0) {
		dev_err(chip->dev, "Failed to write dma_ctl: %d\n", ret);
		return ret;
	}

	supply_config.drv_data = chip;
	supply_config.fwnode = dev_fwnode(&pdev->dev);

	chip->batt_desc = batt_psy_desc;
	chip->nabu = chip->gen4 && of_device_is_compatible(of_root, "xiaomi,nabu");
	if (!chip->nabu)
		chip->batt_desc.num_properties--;
	chip->batt_psy = devm_power_supply_register(chip->dev,
			&chip->batt_desc, &supply_config);
	if (IS_ERR(chip->batt_psy)) {
		if (PTR_ERR(chip->batt_psy) != -EPROBE_DEFER)
			dev_err(&pdev->dev, "Failed to register battery\n");
		return PTR_ERR(chip->batt_psy);
	}

	platform_set_drvdata(pdev, chip);

	ret = power_supply_get_battery_info(chip->batt_psy, &chip->batt_info);
	if (ret) {
		dev_err(&pdev->dev, "Failed to get battery info: %d\n", ret);
		return ret;
	}

	if (chip->gen4) {
		/*
		 * The profile-load handshake waits for SOC_READY. Request the
		 * interrupt before touching SRAM; if the DT lacks it, fall
		 * back to a fixed delay in qcom_fg_gen4_restart_soc().
		 */
		irq = of_irq_get_byname(pdev->dev.of_node, "soc-ready");
		if (irq > 0) {
			ret = devm_request_threaded_irq(chip->dev, irq, NULL,
					qcom_fg_handle_soc_ready,
					IRQF_ONESHOT, "soc-ready", chip);
			if (ret) {
				dev_warn(chip->dev,
					 "Failed to request soc-ready IRQ: %d\n",
					 ret);
			} else {
				chip->soc_ready_irq = true;
			}
		} else if (irq != -ENOENT) {
			dev_warn(chip->dev,
				 "Failed to get soc-ready IRQ: %d\n", irq);
		}

		ret = qcom_fg_gen4_hw_init(chip);
		if (ret) {
			dev_err(&pdev->dev, "FG gen4 init failed: %d\n", ret);
			return ret;
		}
	}

	/* Ignore transient MSOC during the initial profile restart. */
	if (chip->nabu)
		WRITE_ONCE(chip->soc_tracking, true);

	/* Initialize SRAM */
	if (of_device_is_compatible(pdev->dev.of_node, "qcom,pmi8994-fg")) {
		irq = of_irq_get_byname(pdev->dev.of_node, "mem-avail");
		if (irq < 0) {
			dev_err(&pdev->dev, "Failed to get irq mem-avail byname: %d\n",
				irq);
			return irq;
		}

		init_completion(&chip->sram_access_granted);
		init_completion(&chip->sram_access_revoked);

		chip->sram_wq = create_singlethread_workqueue("qcom_fg");
		INIT_DELAYED_WORK(&chip->sram_release_access_work,
			qcom_fg_sram_release_access_worker);

		ret = devm_request_threaded_irq(chip->dev, irq, NULL,
						qcom_fg_handle_mem_avail,
						IRQF_ONESHOT, "mem-avail", chip);
		if (ret < 0) {
			dev_err(&pdev->dev, "Failed to request mem-avail IRQ: %d\n", ret);
			return ret;
		}

		spin_lock_init(&chip->sram_request_lock);
		spin_lock_init(&chip->sram_rw_lock);
		chip->sram_requests = 0;
	}

	/* Set default temperature thresholds */
	if (chip->ops->set_temp_threshold) {
		ret = chip->ops->set_temp_threshold(chip,
						POWER_SUPPLY_PROP_TEMP_MIN,
						BATT_TEMP_JEITA_COLD);
		if (ret) {
			dev_err(chip->dev,
				"Failed to set cold threshold: %d\n", ret);
			return ret;
		}

		ret = chip->ops->set_temp_threshold(chip,
						POWER_SUPPLY_PROP_TEMP_MAX,
						BATT_TEMP_JEITA_WARM);
		if (ret) {
			dev_err(chip->dev,
				"Failed to set warm threshold: %d\n", ret);
			return ret;
		}

		ret = chip->ops->set_temp_threshold(chip,
						POWER_SUPPLY_PROP_TEMP_ALERT_MIN,
						BATT_TEMP_JEITA_COOL);
		if (ret) {
			dev_err(chip->dev,
				"Failed to set cool threshold: %d\n", ret);
			return ret;
		}

		ret = chip->ops->set_temp_threshold(chip,
						POWER_SUPPLY_PROP_TEMP_ALERT_MAX,
						BATT_TEMP_JEITA_HOT);
		if (ret) {
			dev_err(chip->dev,
				"Failed to set hot threshold: %d\n", ret);
			return ret;
		}
	}

	/* Get soc-delta IRQ */
	irq = of_irq_get_byname(pdev->dev.of_node, "soc-delta");
	if (irq < 0) {
		dev_err(&pdev->dev, "Failed to get irq soc-delta byname: %d\n",
			irq);
		return irq;
	}

	ret = devm_request_threaded_irq(chip->dev, irq, NULL,
					qcom_fg_handle_soc_delta,
					IRQF_ONESHOT, "soc-delta", chip);
	if (ret < 0) {
		dev_err(&pdev->dev, "Failed to request soc-delta IRQ: %d\n", ret);
		return ret;
	}

	/* Optional: Get charger power supply for status checking */
	chip->chg_psy = power_supply_get_by_reference(dev_fwnode(chip->dev),
							"power-supplies");
	if (IS_ERR(chip->chg_psy)) {
		ret = PTR_ERR(chip->chg_psy);
		chip->chg_psy = NULL;
		if (ret == -EPROBE_DEFER)
			return ret;
		dev_warn(chip->dev, "Failed to get charger supply: %d\n", ret);
	}

	if (chip->chg_psy) {
		if (!chip->gen4) {
			union power_supply_propval propval;

			if (!power_supply_get_property(chip->chg_psy,
					POWER_SUPPLY_PROP_STATUS, &propval))
				chip->status = propval.intval;
		}
		chip->nb.notifier_call = qcom_fg_notifier_call;
		ret = power_supply_reg_notifier(&chip->nb);
		if (ret) {
			dev_err(chip->dev,
				"Failed to register notifier: %d\n", ret);
			return ret;
		}
		chip->nb_registered = true;
	}

	if (chip->gen4) {
		/*
		 * Establish the initial status immediately, then keep polling
		 * as a safety net for missed charger events (status/online and
		 * FG current sign are combined in update_status_once()).
		 */
		qcom_fg_update_status_once(chip);
		schedule_delayed_work(&chip->status_changed_work,
				      msecs_to_jiffies(FG_STATUS_POLL_MS));
		schedule_delayed_work(&chip->soc_monitor_work, 0);
	}

	return 0;
}

static void qcom_fg_remove(struct platform_device *pdev)
{
	struct qcom_fg_chip *chip = platform_get_drvdata(pdev);

	cancel_delayed_work_sync(&chip->soc_monitor_work);
	cancel_delayed_work_sync(&chip->status_changed_work);
	if (chip->nb_registered)
		power_supply_unreg_notifier(&chip->nb);
	if (chip->chg_psy)
		power_supply_put(chip->chg_psy);

	power_supply_put_battery_info(chip->batt_psy, chip->batt_info);

	if (chip->sram_wq)
		destroy_workqueue(chip->sram_wq);

	return;
}

static int qcom_fg_resume(struct device *dev)
{
	struct qcom_fg_chip *chip = dev_get_drvdata(dev);

	if (chip->nabu)
		mod_delayed_work(system_wq, &chip->soc_monitor_work, 0);
	return 0;
}

static DEFINE_SIMPLE_DEV_PM_OPS(qcom_fg_pm_ops, NULL, qcom_fg_resume);

static const struct of_device_id fg_match_id_table[] = {
	{ .compatible = "qcom,pmi8994-fg", .data = &ops_fg },
	{ .compatible = "qcom,pmi8998-fg", .data = &ops_fg_gen3 },
	{ .compatible = "qcom,pm8150b-fg", .data = &ops_fg_gen4 },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, fg_match_id_table);

static struct platform_driver qcom_fg_driver = {
	.probe = qcom_fg_probe,
	.remove = qcom_fg_remove,
	.driver = {
		.name = "qcom-fg",
		.of_match_table = fg_match_id_table,
		.pm = pm_sleep_ptr(&qcom_fg_pm_ops),
	},
};

module_platform_driver(qcom_fg_driver);

MODULE_AUTHOR("Caleb Connolly <caleb@connolly.tech>");
MODULE_AUTHOR("Joel Selvaraj <jo@jsfamily.in>");
MODULE_AUTHOR("Yassine Oudjana <y.oudjana@protonmail.com>");
MODULE_DESCRIPTION("Qualcomm PMIC Fuel Gauge Driver");
MODULE_LICENSE("GPL v2");
