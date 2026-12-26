// SPDX-License-Identifier: GPL-2.0-only
/*
 * ACK 7.3 IOMMU compatibility layer for QTI Spectra cam_smmu.
 * Replaces legacy 4.14 arm_iommu_create_mapping / arm_iommu_attach_device /
 * msm_dma_iommu_mapping with standard Linux 7.3 IOMMU domain APIs.
 */

#include <linux/slab.h>
#include <linux/err.h>
#include "cam_smmu_ack73_compat.h"
#include "cam_debug_util.h"

struct cam_smmu_mapping *cam_smmu_ack73_create_mapping(struct device *dev,
	dma_addr_t base, size_t size)
{
	struct cam_smmu_mapping *mapping;
	struct iommu_domain *domain;

	if (!dev)
		return ERR_PTR(-EINVAL);

	mapping = kzalloc(sizeof(*mapping), GFP_KERNEL);
	if (!mapping)
		return ERR_PTR(-ENOMEM);

	mapping->dev = dev;
	mapping->base = base;
	mapping->size = size;

	/*
	 * On ACK 7.3 arm64 (CONFIG_IOMMU_DMA=y), DT nodes with iommus = <&apps_smmu ...>
	 * already receive a kernel-managed IOMMU_DOMAIN_DMA domain during probe.
	 * Reusing that domain keeps dma_buf_map_attachment() and direct iommu_map_sg()
	 * on the same context bank page table. Fall back to a private paging domain
	 * only if no default domain exists.
	 */
	domain = iommu_get_domain_for_dev(dev);
	if (domain) {
		mapping->domain = domain;
		mapping->owned_domain = false;
		return mapping;
	}

	domain = iommu_paging_domain_alloc(dev);
	if (IS_ERR(domain)) {
		kfree(mapping);
		return ERR_CAST(domain);
	}

	mapping->domain = domain;
	mapping->owned_domain = true;
	return mapping;
}

int cam_smmu_ack73_attach_device(struct device *dev,
	struct cam_smmu_mapping *mapping)
{
	int rc;

	if (!dev || !mapping || !mapping->domain)
		return -EINVAL;

	if (!mapping->owned_domain) {
		/* Kernel DMA domain is already attached by IOMMU core */
		mapping->attached = true;
		return 0;
	}

	if (mapping->attached)
		return 0;

	rc = iommu_attach_device(mapping->domain, dev);
	if (rc)
		return rc;

	mapping->attached = true;
	return 0;
}

void cam_smmu_ack73_detach_device(struct device *dev,
	struct cam_smmu_mapping *mapping)
{
	if (!dev || !mapping || !mapping->attached)
		return;

	if (mapping->owned_domain && mapping->domain)
		iommu_detach_device(mapping->domain, dev);

	mapping->attached = false;
}

void cam_smmu_ack73_release_mapping(struct cam_smmu_mapping *mapping)
{
	if (!mapping)
		return;

	if (mapping->attached)
		cam_smmu_ack73_detach_device(mapping->dev, mapping);

	if (mapping->owned_domain && mapping->domain)
		iommu_domain_free(mapping->domain);

	kfree(mapping);
}
