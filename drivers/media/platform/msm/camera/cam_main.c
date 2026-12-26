// SPDX-License-Identifier: GPL-2.0-only
/*
 * Composite module entry/exit for Qualcomm Spectra Camera ISP stack (ACK 7.3 port).
 * Registers all Spectra sub-drivers in dependency order and unregisters in reverse.
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/delay.h>

static int max_step = 99;
module_param(max_step, int, 0444);
static int step_delay_ms = 0;
module_param(step_delay_ms, int, 0444);
static int loaded_count;

extern int __init cam_smmu_init_module(void);
extern void __exit cam_smmu_exit_module(void);
extern int __init cam_cpas_dev_init_module(void);
extern void __exit cam_cpas_dev_exit_module(void);
extern int __init cam_cdm_intf_init_module(void);
extern void __exit cam_cdm_intf_exit_module(void);
extern int __init cam_hw_cdm_init_module(void);
extern void __exit cam_hw_cdm_exit_module(void);
extern int __init cam_sync_init(void);
extern void __exit cam_sync_exit(void);
extern int __init cam_req_mgr_init(void);
extern int __init cam_req_mgr_late_init(void);
extern void __exit cam_req_mgr_exit(void);
extern int __init cam_res_mgr_init(void);
extern void __exit cam_res_mgr_exit(void);
extern int __init cam_cci_init_module(void);
extern int __init cam_cci_late_init(void);
extern void __exit cam_cci_exit_module(void);
extern int32_t __init cam_csiphy_init_module(void);
extern void __exit cam_csiphy_exit_module(void);
extern int __init cam_actuator_driver_init(void);
extern void __exit cam_actuator_driver_exit(void);
extern int __init cam_eeprom_driver_init(void);
extern void __exit cam_eeprom_driver_exit(void);
extern int32_t __init cam_flash_init_module(void);
extern void __exit cam_flash_exit_module(void);
extern int __init cam_ir_led_init_module(void);
extern void __exit cam_ir_led_exit_module(void);
extern int __init cam_ois_driver_init(void);
extern void __exit cam_ois_driver_exit(void);
extern int __init cam_sensor_driver_init(void);
extern void __exit cam_sensor_driver_exit(void);
extern int __init cam_csid_ppi170_init_module(void);
extern void __exit cam_csid_ppi170_exit_module(void);
extern int __init cam_ife_csid17x_init_module(void);
extern void __exit cam_ife_csid17x_exit_module(void);
extern int __init cam_ife_csid_lite_init_module(void);
extern void __exit cam_ife_csid_lite_exit_module(void);
extern int __init cam_vfe_init_module(void);
extern void __exit cam_vfe_exit_module(void);
extern int __init cam_isp_dev_init_module(void);
extern void __exit cam_isp_dev_exit_module(void);
extern int __init cam_a5_init_module(void);
extern void __exit cam_a5_exit_module(void);
extern int __init cam_bps_init_module(void);
extern void __exit cam_bps_exit_module(void);
extern int __init cam_ipe_init_module(void);
extern void __exit cam_ipe_exit_module(void);
extern int __init cam_icp_init_module(void);
extern void __exit cam_icp_exit_module(void);
extern int __init cam_jpeg_dma_init_module(void);
extern void __exit cam_jpeg_dma_exit_module(void);
extern int __init cam_jpeg_enc_init_module(void);
extern void __exit cam_jpeg_enc_exit_module(void);
extern int __init cam_jpeg_dev_init_module(void);
extern void __exit cam_jpeg_dev_exit_module(void);
extern int __init cam_fd_hw_init_module(void);
extern void __exit cam_fd_hw_exit_module(void);
extern int __init cam_fd_dev_init_module(void);
extern void __exit cam_fd_dev_exit_module(void);
extern int __init cam_lrme_hw_init_module(void);
extern void __exit cam_lrme_hw_exit_module(void);
extern int __init cam_lrme_dev_init_module(void);
extern void __exit cam_lrme_dev_exit_module(void);

struct cam_submod_entry {
	const char *name;
	int (*init)(void);
	void (*exit)(void);
};

static const struct cam_submod_entry cam_submods[] = {
	{ "cam_smmu",          cam_smmu_init_module,         cam_smmu_exit_module },
	{ "cam_sync",          cam_sync_init,                cam_sync_exit },
	{ "cam_req_mgr",       cam_req_mgr_init,             cam_req_mgr_exit },
	{ "cam_cpas",          cam_cpas_dev_init_module,     cam_cpas_dev_exit_module },
	{ "cam_cdm_intf",      cam_cdm_intf_init_module,     cam_cdm_intf_exit_module },
	{ "cam_cdm_hw",        cam_hw_cdm_init_module,       cam_hw_cdm_exit_module },
	{ "cam_res_mgr",       cam_res_mgr_init,             cam_res_mgr_exit },
	{ "cam_cci",           cam_cci_init_module,          cam_cci_exit_module },
	{ "cam_csiphy",        cam_csiphy_init_module,       cam_csiphy_exit_module },
	{ "cam_actuator",      cam_actuator_driver_init,     cam_actuator_driver_exit },
	{ "cam_eeprom",        cam_eeprom_driver_init,       cam_eeprom_driver_exit },
	{ "cam_flash",         cam_flash_init_module,        cam_flash_exit_module },
	{ "cam_ir_led",        cam_ir_led_init_module,       cam_ir_led_exit_module },
	{ "cam_ois",           cam_ois_driver_init,          cam_ois_driver_exit },
	{ "cam_sensor",        cam_sensor_driver_init,       cam_sensor_driver_exit },
	{ "cam_csid_ppi170",   cam_csid_ppi170_init_module,  cam_csid_ppi170_exit_module },
	{ "cam_ife_csid17x",   cam_ife_csid17x_init_module,  cam_ife_csid17x_exit_module },
	{ "cam_ife_csid_lite", cam_ife_csid_lite_init_module,cam_ife_csid_lite_exit_module },
	{ "cam_vfe17x",        cam_vfe_init_module,          cam_vfe_exit_module },
	{ "cam_isp_dev",       cam_isp_dev_init_module,      cam_isp_dev_exit_module },
	{ "cam_a5",            cam_a5_init_module,           cam_a5_exit_module },
	{ "cam_bps",           cam_bps_init_module,          cam_bps_exit_module },
	{ "cam_ipe",           cam_ipe_init_module,          cam_ipe_exit_module },
	{ "cam_icp",           cam_icp_init_module,          cam_icp_exit_module },
	{ "cam_jpeg_dma",      cam_jpeg_dma_init_module,     cam_jpeg_dma_exit_module },
	{ "cam_jpeg_enc",      cam_jpeg_enc_init_module,     cam_jpeg_enc_exit_module },
	{ "cam_jpeg_dev",      cam_jpeg_dev_init_module,     cam_jpeg_dev_exit_module },
	{ "cam_fd_hw",         cam_fd_hw_init_module,        cam_fd_hw_exit_module },
	{ "cam_fd_dev",        cam_fd_dev_init_module,       cam_fd_dev_exit_module },
	{ "cam_lrme_hw",       cam_lrme_hw_init_module,      cam_lrme_hw_exit_module },
	{ "cam_lrme_dev",      cam_lrme_dev_init_module,     cam_lrme_dev_exit_module },
	{ "cam_req_mgr_late",  cam_req_mgr_late_init,        NULL },
	{ "cam_cci_late",      cam_cci_late_init,            NULL },
};

static int __init cam_spectra_init(void)
{
	int i, rc;

	for (i = 0; i < ARRAY_SIZE(cam_submods) && i < max_step; i++) {
		pr_err("cam_spectra: STEP %d/%zu START %s\n", i, ARRAY_SIZE(cam_submods), cam_submods[i].name);
		if (step_delay_ms > 0)
			msleep(step_delay_ms);
		rc = cam_submods[i].init();
		pr_err("cam_spectra: STEP %d/%zu DONE %s rc=%d\n", i, ARRAY_SIZE(cam_submods), cam_submods[i].name, rc);
		if (rc) {
			pr_err("cam_spectra: %s init failed: %d\n",
			       cam_submods[i].name, rc);
			while (--i >= 0) {
				if (cam_submods[i].exit)
					cam_submods[i].exit();
			}
			return rc;
		}
	}
	loaded_count = i;
	return 0;
}

static void __exit cam_spectra_exit(void)
{
	int i;

	for (i = loaded_count - 1; i >= 0; i--) {
		if (cam_submods[i].exit)
			cam_submods[i].exit();
	}
}

module_init(cam_spectra_init);
module_exit(cam_spectra_exit);

MODULE_IMPORT_NS("DMA_BUF");
MODULE_DESCRIPTION("Qualcomm Spectra Camera ISP Stack (ACK 7.3 port)");
MODULE_LICENSE("GPL");
