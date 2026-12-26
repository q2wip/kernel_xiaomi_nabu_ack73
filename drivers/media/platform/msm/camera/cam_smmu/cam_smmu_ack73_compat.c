// SPDX-License-Identifier: GPL-2.0-only
/*
 * ACK 7.3 IOMMU compatibility layer for QTI Spectra cam_smmu.
 *
 * Each camera SMMU context bank mixes fixed DT IOVA regions (firmware @ 0x0,
 * shared @ 0x7400000, secheap @ 0x10a00000, qdss @ 0x10b00000, scratch) with
 * dynamically allocated IO buffers (io @ 0x7400000+ or 0x10c00000+).
 *
 * Reusing the kernel default IOMMU_DOMAIN_DMA domain risks IOVA collisions
 * between dma-iommu and fixed iommu_map() regions. Instead, each CB allocates
 * an exclusive unmanaged paging domain via iommu_paging_domain_alloc() +
 * iommu_attach_device() (compatible with arm-smmu / apps_smmu on SM8150) and
 * manages dynamic IO IOVAs inside an iova_domain strictly bounded to the DT
 * IO region [base, base + size).
 */

#include <linux/err.h>
#include <linux/mm.h>
#include <linux/slab.h>
#include "cam_smmu_ack73_compat.h"
#include "cam_debug_util.h"

static int cam_smmu_dma_dir_to_prot(enum dma_data_direction dir)
{
	switch (dir) {
	case DMA_TO_DEVICE:
		return IOMMU_READ;
	case DMA_FROM_DEVICE:
		return IOMMU_WRITE;
	case DMA_BIDIRECTIONAL:
	default:
		return IOMMU_READ | IOMMU_WRITE;
	}
}

struct cam_smmu_mapping *cam_smmu_ack73_create_mapping(struct device *dev,
	dma_addr_t base, size_t size)
{
	struct cam_smmu_mapping *mapping;
	struct iommu_domain *domain;
	unsigned long start_pfn;

	if (!dev || !size)
		return ERR_PTR(-EINVAL);

	mapping = kzalloc(sizeof(*mapping), GFP_KERNEL);
	if (!mapping)
		return ERR_PTR(-ENOMEM);

	domain = iommu_paging_domain_alloc(dev);
	if (IS_ERR(domain)) {
		kfree(mapping);
		return ERR_CAST(domain);
	}

	mapping->domain = domain;
	mapping->dev = dev;
	mapping->base = base;
	mapping->size = size;

	start_pfn = max_t(unsigned long, base >> PAGE_SHIFT, 1UL);
	mapping->limit_pfn = (base + size - 1) >> PAGE_SHIFT;
	init_iova_domain(&mapping->iovad, PAGE_SIZE, start_pfn);
	mapping->iovad_initialized = true;

	return mapping;
}

int cam_smmu_ack73_attach_device(struct device *dev,
	struct cam_smmu_mapping *mapping)
{
	int rc;

	if (!dev || !mapping || !mapping->domain)
		return -EINVAL;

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

	if (mapping->domain)
		iommu_detach_device(mapping->domain, dev);

	mapping->attached = false;
}

void cam_smmu_ack73_release_mapping(struct cam_smmu_mapping *mapping)
{
	if (!mapping)
		return;

	if (mapping->attached)
		cam_smmu_ack73_detach_device(mapping->dev, mapping);

	if (mapping->iovad_initialized) {
		put_iova_domain(&mapping->iovad);
		mapping->iovad_initialized = false;
	}

	if (mapping->domain)
		iommu_domain_free(mapping->domain);

	kfree(mapping);
}

int cam_smmu_ack73_map_io_sgt(struct cam_smmu_mapping *mapping,
	struct sg_table *sgt, enum dma_data_direction dma_dir,
	dma_addr_t *iova_out, size_t *len_out)
{
	struct scatterlist *sg;
	struct iova *iova_node;
	size_t total_len = 0;
	unsigned long nr_pages;
	dma_addr_t iova;
	ssize_t mapped;
	int i, prot;

	if (!mapping || !mapping->domain || !mapping->iovad_initialized ||
	    !sgt || !sgt->sgl || !iova_out || !len_out)
		return -EINVAL;

	for_each_sg(sgt->sgl, sg, sgt->orig_nents, i)
		total_len += sg->length;

	total_len = PAGE_ALIGN(total_len);
	if (!total_len)
		return -EINVAL;

	nr_pages = total_len >> PAGE_SHIFT;
	iova_node = alloc_iova(&mapping->iovad, nr_pages, mapping->limit_pfn, true);
	if (!iova_node) {
		CAM_ERR(CAM_SMMU, "alloc_iova failed for %zu bytes in [0x%llx, 0x%llx]",
			total_len, (u64)mapping->base,
			(u64)(mapping->base + mapping->size));
		return -ENOMEM;
	}

	iova = iova_dma_addr(&mapping->iovad, iova_node);
	prot = cam_smmu_dma_dir_to_prot(dma_dir);
	mapped = iommu_map_sg(mapping->domain, iova, sgt->sgl,
		sgt->orig_nents, prot, GFP_KERNEL);
	if (mapped < (ssize_t)total_len) {
		CAM_ERR(CAM_SMMU, "iommu_map_sg failed iova=0x%llx req=%zu got=%zd",
			(u64)iova, total_len, mapped);
		if (mapped > 0)
			iommu_unmap(mapping->domain, iova, mapped);
		free_iova(&mapping->iovad, iova_node->pfn_lo);
		return -ENOMEM;
	}

	*iova_out = iova;
	*len_out = (size_t)mapped;
	return 0;
}

void cam_smmu_ack73_unmap_io_sgt(struct cam_smmu_mapping *mapping,
	dma_addr_t iova, size_t len)
{
	if (!mapping || !mapping->domain || !iova || !len)
		return;

	iommu_unmap(mapping->domain, iova, len);
	if (mapping->iovad_initialized)
		free_iova(&mapping->iovad, iova >> PAGE_SHIFT);
}
