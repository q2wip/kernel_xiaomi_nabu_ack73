/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _CAM_SMMU_ACK73_COMPAT_H_
#define _CAM_SMMU_ACK73_COMPAT_H_

#include <linux/device.h>
#include <linux/dma-direction.h>
#include <linux/iommu.h>
#include <linux/iova.h>
#include <linux/scatterlist.h>
#include <linux/types.h>

/**
 * struct cam_smmu_mapping - ACK 7.3 unmanaged IOMMU domain + bounded IOVA allocator
 * @domain:            Dedicated unmanaged IOMMU domain from iommu_paging_domain_alloc()
 * @iovad:             IOVA allocator strictly bounded to the DT IO region [base, base+size)
 * @dev:               Context-bank device attached to @domain
 * @base:              Start IOVA of the IO region (non-overlapping with FW/SHARED/SECHEAP/QDSS/SCRATCH)
 * @size:              Size of the IO region
 * @limit_pfn:         Inclusive max PFN allowed inside the IO region
 * @iovad_initialized: True once init_iova_domain() succeeded
 * @attached:          True while @dev is attached to @domain via iommu_attach_device()
 */
struct cam_smmu_mapping {
	struct iommu_domain *domain;
	struct iova_domain iovad;
	struct device *dev;
	dma_addr_t base;
	size_t size;
	unsigned long limit_pfn;
	bool iovad_initialized;
	bool attached;
};

struct cam_smmu_mapping *cam_smmu_ack73_create_mapping(struct device *dev,
	dma_addr_t base, size_t size);
void cam_smmu_ack73_release_mapping(struct cam_smmu_mapping *mapping);
int cam_smmu_ack73_attach_device(struct device *dev,
	struct cam_smmu_mapping *mapping);
void cam_smmu_ack73_detach_device(struct device *dev,
	struct cam_smmu_mapping *mapping);
int cam_smmu_ack73_map_io_sgt(struct cam_smmu_mapping *mapping,
	struct sg_table *sgt, enum dma_data_direction dma_dir,
	dma_addr_t *iova_out, size_t *len_out);
void cam_smmu_ack73_unmap_io_sgt(struct cam_smmu_mapping *mapping,
	dma_addr_t iova, size_t len);

#endif /* _CAM_SMMU_ACK73_COMPAT_H_ */
