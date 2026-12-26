# SPDX-License-Identifier: GPL-2.0-only
# Composite Spectra camera module (ACK 7.3 port, excludes cam_hyp_intf)

ccflags-y += -DCONFIG_SPECTRA_CAMERA=1
ccflags-y += -DCONFIG_MACH_XIAOMI_SM8150=1
ccflags-y += -DCONFIG_MACH_XIAOMI_NABU=1
ccflags-y += -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-missing-prototypes -Wno-array-bounds
ccflags-y += -include $(srctree)/drivers/media/platform/msm/camera/cam_utils/cam_ack73_compat.h
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_cdm
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_core
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_cpas
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_cpas/camss_top
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_cpas/cpas_top
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_cpas/include
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_fd
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_fd/fd_hw_mgr
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_fd/fd_hw_mgr/fd_hw
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_icp
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_icp/fw_inc
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_icp/icp_hw/a5_hw
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_icp/icp_hw/bps_hw
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_icp/icp_hw/icp_hw_mgr
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_icp/icp_hw/icp_hw_mgr/include
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_icp/icp_hw/include
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_icp/icp_hw/ipe_hw
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_isp/isp_hw_mgr
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_isp/isp_hw_mgr/hw_utils/include
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_isp/isp_hw_mgr/hw_utils/irq_controller
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_isp/isp_hw_mgr/include
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_isp/isp_hw_mgr/isp_hw/include
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_isp/isp_hw_mgr/isp_hw/vfe_hw
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_isp/isp_hw_mgr/isp_hw/vfe_hw/include
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe_bus
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe_bus/include
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe_top
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe_top/include
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_jpeg
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_jpeg/jpeg_hw
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_jpeg/jpeg_hw/include
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_jpeg/jpeg_hw/jpeg_dma_hw
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_jpeg/jpeg_hw/jpeg_enc_hw
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_jpeg/jpeg_hw/jpeg_hw_mgr/include
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_lrme
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_lrme/lrme_hw_mgr
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_lrme/lrme_hw_mgr/lrme_hw
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_req_mgr
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_sensor_module/cam_cci
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_sensor_module/cam_res_mgr
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_sensor_module/cam_sensor_io
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_sensor_module/cam_sensor_utils
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_smmu
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_sync
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/cam_utils
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/isp/isp_hw/hw_utils/include
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/isp/isp_hw/include
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera/isp/isp_hw/isp_hw_mgr
ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera0

CFLAGS_cam_utils/cam_trace.o := -I$(src)/cam_utils

obj-$(CONFIG_SPECTRA_CAMERA) += camera.o

camera-y := \
	cam_main.o \
	cam_smmu/cam_smmu_ack73_compat.o \
	cam_cdm/cam_cdm_core_common.o \
	cam_cdm/cam_cdm_hw_core.o \
	cam_cdm/cam_cdm_intf.o \
	cam_cdm/cam_cdm_soc.o \
	cam_cdm/cam_cdm_util.o \
	cam_cdm/cam_cdm_virtual_core.o \
	cam_core/cam_context.o \
	cam_core/cam_context_utils.o \
	cam_core/cam_node.o \
	cam_core/cam_subdev.o \
	cam_cpas/cam_cpas_hw.o \
	cam_cpas/cam_cpas_intf.o \
	cam_cpas/cam_cpas_soc.o \
	cam_cpas/camss_top/cam_camsstop_hw.o \
	cam_cpas/cpas_top/cam_cpastop_hw.o \
	cam_fd/cam_fd_context.o \
	cam_fd/cam_fd_dev.o \
	cam_fd/fd_hw_mgr/cam_fd_hw_mgr.o \
	cam_fd/fd_hw_mgr/fd_hw/cam_fd_hw_core.o \
	cam_fd/fd_hw_mgr/fd_hw/cam_fd_hw_dev.o \
	cam_fd/fd_hw_mgr/fd_hw/cam_fd_hw_soc.o \
	cam_icp/cam_icp_context.o \
	cam_icp/cam_icp_subdev.o \
	cam_icp/hfi.o \
	cam_icp/icp_hw/a5_hw/a5_core.o \
	cam_icp/icp_hw/a5_hw/a5_dev.o \
	cam_icp/icp_hw/a5_hw/a5_soc.o \
	cam_icp/icp_hw/bps_hw/bps_core.o \
	cam_icp/icp_hw/bps_hw/bps_dev.o \
	cam_icp/icp_hw/bps_hw/bps_soc.o \
	cam_icp/icp_hw/icp_hw_mgr/cam_icp_hw_mgr.o \
	cam_icp/icp_hw/ipe_hw/ipe_core.o \
	cam_icp/icp_hw/ipe_hw/ipe_dev.o \
	cam_icp/icp_hw/ipe_hw/ipe_soc.o \
	cam_isp/cam_isp_context.o \
	cam_isp/cam_isp_dev.o \
	cam_isp/isp_hw_mgr/cam_ife_hw_mgr.o \
	cam_isp/isp_hw_mgr/cam_isp_hw_mgr.o \
	cam_isp/isp_hw_mgr/hw_utils/cam_isp_packet_parser.o \
	cam_isp/isp_hw_mgr/hw_utils/cam_tasklet_util.o \
	cam_isp/isp_hw_mgr/hw_utils/irq_controller/cam_irq_controller.o \
	cam_isp/isp_hw_mgr/isp_hw/ife_csid_hw/cam_csid_ppi170.o \
	cam_isp/isp_hw_mgr/isp_hw/ife_csid_hw/cam_csid_ppi_core.o \
	cam_isp/isp_hw_mgr/isp_hw/ife_csid_hw/cam_csid_ppi_dev.o \
	cam_isp/isp_hw_mgr/isp_hw/ife_csid_hw/cam_ife_csid17x.o \
	cam_isp/isp_hw_mgr/isp_hw/ife_csid_hw/cam_ife_csid_core.o \
	cam_isp/isp_hw_mgr/isp_hw/ife_csid_hw/cam_ife_csid_dev.o \
	cam_isp/isp_hw_mgr/isp_hw/ife_csid_hw/cam_ife_csid_lite17x.o \
	cam_isp/isp_hw_mgr/isp_hw/ife_csid_hw/cam_ife_csid_soc.o \
	cam_isp/isp_hw_mgr/isp_hw/vfe_hw/cam_vfe_core.o \
	cam_isp/isp_hw_mgr/isp_hw/vfe_hw/cam_vfe_dev.o \
	cam_isp/isp_hw_mgr/isp_hw/vfe_hw/cam_vfe_soc.o \
	cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe17x/cam_vfe17x.o \
	cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe_bus/cam_vfe_bus.o \
	cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe_bus/cam_vfe_bus_rd_ver1.o \
	cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe_bus/cam_vfe_bus_ver2.o \
	cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe_top/cam_vfe_camif_lite_ver2.o \
	cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe_top/cam_vfe_camif_ver2.o \
	cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe_top/cam_vfe_fe_ver1.o \
	cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe_top/cam_vfe_rdi.o \
	cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe_top/cam_vfe_top.o \
	cam_isp/isp_hw_mgr/isp_hw/vfe_hw/vfe_top/cam_vfe_top_ver2.o \
	cam_jpeg/cam_jpeg_context.o \
	cam_jpeg/cam_jpeg_dev.o \
	cam_jpeg/jpeg_hw/cam_jpeg_hw_mgr.o \
	cam_jpeg/jpeg_hw/jpeg_dma_hw/jpeg_dma_core.o \
	cam_jpeg/jpeg_hw/jpeg_dma_hw/jpeg_dma_dev.o \
	cam_jpeg/jpeg_hw/jpeg_dma_hw/jpeg_dma_soc.o \
	cam_jpeg/jpeg_hw/jpeg_enc_hw/jpeg_enc_core.o \
	cam_jpeg/jpeg_hw/jpeg_enc_hw/jpeg_enc_dev.o \
	cam_jpeg/jpeg_hw/jpeg_enc_hw/jpeg_enc_soc.o \
	cam_lrme/cam_lrme_context.o \
	cam_lrme/cam_lrme_dev.o \
	cam_lrme/lrme_hw_mgr/cam_lrme_hw_mgr.o \
	cam_lrme/lrme_hw_mgr/lrme_hw/cam_lrme_hw_core.o \
	cam_lrme/lrme_hw_mgr/lrme_hw/cam_lrme_hw_dev.o \
	cam_lrme/lrme_hw_mgr/lrme_hw/cam_lrme_hw_soc.o \
	cam_req_mgr/cam_mem_mgr.o \
	cam_req_mgr/cam_req_mgr_core.o \
	cam_req_mgr/cam_req_mgr_debug.o \
	cam_req_mgr/cam_req_mgr_dev.o \
	cam_req_mgr/cam_req_mgr_timer.o \
	cam_req_mgr/cam_req_mgr_util.o \
	cam_req_mgr/cam_req_mgr_workq.o \
	cam_sensor_module/cam_actuator/cam_actuator_core.o \
	cam_sensor_module/cam_actuator/cam_actuator_dev.o \
	cam_sensor_module/cam_actuator/cam_actuator_soc.o \
	cam_sensor_module/cam_cci/cam_cci_core.o \
	cam_sensor_module/cam_cci/cam_cci_dev.o \
	cam_sensor_module/cam_cci/cam_cci_soc.o \
	cam_sensor_module/cam_csiphy/cam_csiphy_core.o \
	cam_sensor_module/cam_csiphy/cam_csiphy_dev.o \
	cam_sensor_module/cam_csiphy/cam_csiphy_soc.o \
	cam_sensor_module/cam_eeprom/cam_eeprom_core.o \
	cam_sensor_module/cam_eeprom/cam_eeprom_dev.o \
	cam_sensor_module/cam_eeprom/cam_eeprom_soc.o \
	cam_sensor_module/cam_flash/cam_flash_core.o \
	cam_sensor_module/cam_flash/cam_flash_dev.o \
	cam_sensor_module/cam_flash/cam_flash_soc.o \
	cam_sensor_module/cam_ir_led/cam_ir_led_core.o \
	cam_sensor_module/cam_ir_led/cam_ir_led_dev.o \
	cam_sensor_module/cam_ir_led/cam_ir_led_soc.o \
	cam_sensor_module/cam_ois/cam_ois_core.o \
	cam_sensor_module/cam_ois/cam_ois_dev.o \
	cam_sensor_module/cam_ois/cam_ois_soc.o \
	cam_sensor_module/cam_res_mgr/cam_res_mgr.o \
	cam_sensor_module/cam_sensor/cam_sensor_core.o \
	cam_sensor_module/cam_sensor/cam_sensor_dev.o \
	cam_sensor_module/cam_sensor/cam_sensor_soc.o \
	cam_sensor_module/cam_sensor_io/cam_sensor_cci_i2c.o \
	cam_sensor_module/cam_sensor_io/cam_sensor_io.o \
	cam_sensor_module/cam_sensor_io/cam_sensor_qup_i2c.o \
	cam_sensor_module/cam_sensor_io/cam_sensor_spi.o \
	cam_sensor_module/cam_sensor_utils/cam_sensor_util.o \
	cam_smmu/cam_smmu_api.o \
	cam_sync/cam_sync.o \
	cam_sync/cam_sync_util.o \
	cam_utils/cam_common_util.o \
	cam_utils/cam_debug_util.o \
	cam_utils/cam_cx_ipeak.o \
	cam_utils/cam_io_util.o \
	cam_utils/cam_packet_util.o \
	cam_utils/cam_soc_util.o \
	cam_utils/cam_trace.o

# 4.14 Spectra UAPI/internal structs use legacy [1] fake flexible arrays
ccflags-y += -fno-sanitize=bounds -fstrict-flex-arrays=0
