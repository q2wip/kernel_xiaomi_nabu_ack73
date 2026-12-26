/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _CAM_SMMU_ACK73_COMPAT_H_
#define _CAM_SMMU_ACK73_COMPAT_H_

#include <linux/device.h>
#include <linux/iommu.h>
#include <linux/iova.h>
#include <linux/types.h>

/**
 * struct cam_smmu_mapping - ACK 7.3 replacement for legacy struct dma_iommu_mapping
 * @domain:       IOMMU domain attached to the context-bank device
 * @dev:          Context-bank device owning or attached to @domain
 * @base:         Base IOVA address of the IO region
 * @size:         Size of the IO region
 * @owned_domain: True if allocated via iommu_paging_domain_alloc() (must free)
 * @attached:     True if explicitly attached via iommu_attach_device()
 */
struct cam_smmu_mapping {
	struct iommu_domain *domain;
	struct device *dev;
	dma_addr_t base;
	size_t size;
	bool owned_domain;
	bool attached;
};

struct cam_smmu_mapping *cam_smmu_ack73_create_mapping(struct device *dev,
	dma_addr_t base, size_t size);
void cam_smmu_ack73_release_mapping(struct cam_smmu_mapping *mapping);
int cam_smmu_ack73_attach_device(struct device *dev,
	struct cam_smmu_mapping *mapping);
void cam_smmu_ack73_detach_device(struct device *dev,
	struct cam_smmu_mapping *mapping);

#endif /* _CAM_SMMU_ACK73_COMPAT_H_ */
