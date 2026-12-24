/* SPDX-License-Identifier: GPL-2.0-only */

#include <arch/cbconfig.h>
#include <boot/coreboot_tables.h>
#include <cbmem.h>
#include <commonlib/helpers.h>
#include <console/console.h>
#include <device/device.h>
#include <device/pci.h>
#include <device/pci_def.h>
#include <device/pci_ops.h>
#include <device/pciexp.h>
#include <device/resource.h>
#include <stdint.h>
#include <string.h>

static void fill_bar(struct lb_pci_bar *bar, const struct resource *res)
{
	memset(bar, 0, sizeof(*bar));
	if (res == NULL || res->size == 0)
		return;

	bar->base = res->base;
	bar->size = res->size;
	bar->flags = LB_PCI_BAR_IMPLEMENTED;
	if (res->flags & IORESOURCE_IO)
		bar->flags |= LB_PCI_BAR_IO;
	if (res->flags & IORESOURCE_PCI64)
		bar->flags |= LB_PCI_BAR_MEM64;
	if (res->flags & IORESOURCE_PREFETCH)
		bar->flags |= LB_PCI_BAR_PREFETCH;
}

#if CONFIG(PCIEXP_PLUGIN_SUPPORT)
/*
 * VF BAR records carry TotalVFs times the per-VF BAR size. The resource
 * allocator may reserve a larger rounded hole: pciexp_dev_read_resources()
 * rounds TotalVFs up to a power of two, while Snowridge stores the exact
 * product and leaves gran at the per-VF alignment.
 */
static uint64_t sriov_vf_bar_span(const struct resource *res, uint16_t total_vfs)
{
	uint64_t per_vf;
	unsigned int rounded;

	if (res == NULL || res->size == 0 || total_vfs == 0)
		return 0;

	per_vf = 1ULL << res->gran;
	if (res->size == per_vf * total_vfs)
		return res->size;

	for (rounded = 1; rounded < total_vfs; rounded <<= 1)
		;

	if (res->size % rounded)
		return res->size;

	return (res->size / rounded) * total_vfs;
}
#endif

/*
 * Host-bridge and chipset code attach fixed MMIO and DRAM ranges with small
 * resource indices. Those indices collide with PCI BAR offsets, so a resource
 * found at a BAR index is published only when the live BAR register holds the
 * same base address.
 */
static bool pci_bar_matches_resource(const struct device *dev, unsigned int offset,
				     const struct resource *res)
{
	uint64_t live;
	uint32_t low;

	if (res == NULL || res->size == 0)
		return false;
	if (!(res->flags & (IORESOURCE_MEM | IORESOURCE_IO)))
		return false;
	if (!(res->flags & IORESOURCE_ASSIGNED))
		return false;

	low = pci_read_config32(dev, offset);
	if (res->flags & IORESOURCE_IO) {
		live = low & ~PCI_BASE_ADDRESS_IO_ATTR_MASK;
	} else {
		live = low & ~PCI_BASE_ADDRESS_MEM_ATTR_MASK;
		if (res->flags & IORESOURCE_PCI64)
			live |= (uint64_t)pci_read_config32(dev, offset + 4) << 32;
	}

	return live == res->base;
}

static void fill_pci_bar(struct lb_pci_bar *bar, const struct device *dev,
			 unsigned int offset, const struct resource *res)
{
	if (!pci_bar_matches_resource(dev, offset, res)) {
		memset(bar, 0, sizeof(*bar));
		return;
	}

	fill_bar(bar, res);
}

/*
 * Expansion ROM BARs use a different address mask from memory BARs, and the
 * enable bit is not part of the assigned base. Publish a ROM only when the
 * resource is assigned and the live ROM register holds the same base.
 */
static bool pci_rom_matches_resource(const struct device *dev, unsigned int offset,
				     const struct resource *res)
{
	uint32_t live;

	if (res == NULL || res->size == 0)
		return false;
	if (!(res->flags & IORESOURCE_MEM))
		return false;
	if (!(res->flags & IORESOURCE_ASSIGNED))
		return false;

	live = pci_read_config32(dev, offset) & PCI_ROM_ADDRESS_MASK;
	return live == res->base;
}

static void fill_pci_rom(struct lb_pci_bar *bar, const struct device *dev,
			 unsigned int offset, const struct resource *res)
{
	if (!pci_rom_matches_resource(dev, offset, res)) {
		memset(bar, 0, sizeof(*bar));
		return;
	}

	fill_bar(bar, res);
}

static void pci_read_bridge_io_window(const struct device *dev, uint64_t *base,
				      uint64_t *limit)
{
	uint8_t io_base;
	uint8_t io_limit;
	uint16_t io_base_upper;
	uint16_t io_limit_upper;

	io_base = pci_read_config8(dev, PCI_IO_BASE);
	io_limit = pci_read_config8(dev, PCI_IO_LIMIT);
	io_base_upper = pci_read_config16(dev, PCI_IO_BASE_UPPER16);
	io_limit_upper = pci_read_config16(dev, PCI_IO_LIMIT_UPPER16);

	*base = ((uint64_t)(io_base & PCI_IO_RANGE_MASK) << 8);
	*limit = ((uint64_t)(io_limit & PCI_IO_RANGE_MASK) << 8) | 0xfff;
	if (io_base & PCI_IO_RANGE_TYPE_32) {
		*base |= (uint64_t)io_base_upper << 16;
		*limit |= (uint64_t)io_limit_upper << 16;
	}
}

static void pci_read_bridge_mem_window(const struct device *dev, bool prefetch,
				       uint64_t *base, uint64_t *limit)
{
	uint16_t mem_base;
	uint16_t mem_limit;

	if (prefetch) {
		mem_base = pci_read_config16(dev, PCI_PREF_MEMORY_BASE);
		mem_limit = pci_read_config16(dev, PCI_PREF_MEMORY_LIMIT);
	} else {
		mem_base = pci_read_config16(dev, PCI_MEMORY_BASE);
		mem_limit = pci_read_config16(dev, PCI_MEMORY_LIMIT);
	}

	*base = ((uint64_t)(mem_base & PCI_MEMORY_RANGE_MASK) << 16);
	*limit = ((uint64_t)(mem_limit & PCI_MEMORY_RANGE_MASK) << 16) | 0xfffff;
	if (prefetch && (mem_base & PCI_PREF_RANGE_TYPE_64)) {
		*base |= (uint64_t)pci_read_config32(dev, PCI_PREF_BASE_UPPER32) << 32;
		*limit |= (uint64_t)pci_read_config32(dev, PCI_PREF_LIMIT_UPPER32) << 32;
	}
}

/*
 * Publish a bridge window only when the resource is assigned and the live
 * window registers decode to the same base and limit.
 */
static void fill_bridge_window(lb_uint64_t *table_base, lb_uint64_t *table_limit,
			       const struct device *dev, unsigned int index,
			       const struct resource *res)
{
	uint64_t live_base;
	uint64_t live_limit;
	uint64_t res_limit;

	*table_base = 0;
	*table_limit = 0;
	if (res == NULL || res->size == 0)
		return;
	if (!(res->flags & IORESOURCE_ASSIGNED))
		return;

	if (index == PCI_IO_BASE)
		pci_read_bridge_io_window(dev, &live_base, &live_limit);
	else
		pci_read_bridge_mem_window(dev, index == PCI_PREF_MEMORY_BASE,
					   &live_base, &live_limit);

	res_limit = res->base + res->size - 1;
	if ((live_base != res->base) || (live_limit != res_limit)) {
		printk(BIOS_ERR,
		       "%s: bridge window 0x%x live 0x%llx-0x%llx does not match resource 0x%llx-0x%llx\n",
		       dev_path(dev), index,
		       (unsigned long long)live_base, (unsigned long long)live_limit,
		       (unsigned long long)res->base, (unsigned long long)res_limit);
		return;
	}

	*table_base = res->base;
	*table_limit = res_limit;
}

/*
 * An unused bridge window is published as base 0 and limit 0. A real
 * window may also start at 0, so treat the pair as present when the
 * limit is at least the base and the pair is not the empty encoding.
 */
static bool pci_window_present(uint64_t base, uint64_t limit)
{
	return (limit >= base) && ((base != 0) || (limit != 0));
}

static void merge_range(lb_uint64_t *base, lb_uint64_t *size,
			uint64_t start, uint64_t length)
{
	uint64_t end;
	uint64_t cur_end;

	if (length == 0)
		return;

	end = start + length - 1;
	if (*size == 0) {
		*base = start;
		*size = length;
		return;
	}

	cur_end = *base + *size - 1;
	if (start < *base)
		*base = start;
	if (end > cur_end)
		cur_end = end;
	*size = cur_end - *base + 1;
}

static bool range_overlaps_ecam(const struct lb_pci_root *root, uint64_t start,
				uint64_t length)
{
	uint64_t end;

	if (root->ecam_size == 0 || length == 0)
		return false;

	end = start + length - 1;
	return start < (root->ecam_base + root->ecam_size) && end >= root->ecam_base;
}

static bool range_above_ecam(const struct lb_pci_root *root, uint64_t start)
{
	return root->ecam_size && start >= (root->ecam_base + root->ecam_size);
}

static bool range_below_ecam(const struct lb_pci_root *root, uint64_t start,
			     uint64_t length)
{
	if (root->ecam_size == 0 || length == 0)
		return false;

	return (start + length - 1) < root->ecam_base;
}

/*
 * Each root publishes one Mem window and one PMem window below 4G.
 * When ECAM is present, keep every below-ECAM range in Mem, including
 * prefetch, and put every above-ECAM range in PMem. A prefetch BAR below
 * ECAM must not share PMem with a BAR above ECAM, or the min-max merge
 * covers ECAM.
 *
 * Without ECAM, keep the prefetch / non-prefetch split.
 */
static void merge_mem_range(struct lb_pci_root *root, uint64_t start, uint64_t length,
			    bool prefetch)
{
	if (length == 0)
		return;

	if (range_overlaps_ecam(root, start, length)) {
		printk(BIOS_ERR,
		       "PCI resource handoff skipped range 0x%llx+0x%llx overlapping ECAM\n",
		       (unsigned long long)start, (unsigned long long)length);
		return;
	}

	if ((start + length - 1) > 0xffffffffULL) {
		if (prefetch)
			merge_range(&root->pmem64_base, &root->pmem64_size, start, length);
		else
			merge_range(&root->mem64_base, &root->mem64_size, start, length);
		return;
	}

	if (root->ecam_size) {
		if (range_above_ecam(root, start))
			merge_range(&root->pmem_base, &root->pmem_size, start, length);
		else if (range_below_ecam(root, start, length))
			merge_range(&root->mem_base, &root->mem_size, start, length);
		return;
	}

	if (prefetch)
		merge_range(&root->pmem_base, &root->pmem_size, start, length);
	else
		merge_range(&root->mem_base, &root->mem_size, start, length);
}

static void merge_bar(struct lb_pci_root *root, const struct lb_pci_bar *bar)
{
	if (!(bar->flags & LB_PCI_BAR_IMPLEMENTED) || bar->size == 0)
		return;

	if (bar->flags & LB_PCI_BAR_IO) {
		merge_range(&root->io_base, &root->io_size, bar->base, bar->size);
		return;
	}

	merge_mem_range(root, bar->base, bar->size, bar->flags & LB_PCI_BAR_PREFETCH);
}

static bool ranges_overlap(uint64_t base_a, uint64_t size_a, uint64_t base_b,
			   uint64_t size_b)
{
	if (size_a == 0 || size_b == 0)
		return false;

	return base_a <= (base_b + size_b - 1) && base_b <= (base_a + size_a - 1);
}

/*
 * Prefetchable and non-prefetchable BARs can interleave above 4G. Each root
 * publishes one Mem window and one PMem window, so combine an overlapping
 * pair into the Mem aperture.
 */
static void combine_overlapping_apertures(struct lb_pci_root *root)
{
	if (ranges_overlap(root->mem_base, root->mem_size,
			   root->pmem_base, root->pmem_size)) {
		merge_range(&root->mem_base, &root->mem_size,
			    root->pmem_base, root->pmem_size);
		root->pmem_base = 0;
		root->pmem_size = 0;
	}

	if (ranges_overlap(root->mem64_base, root->mem64_size,
			   root->pmem64_base, root->pmem64_size)) {
		merge_range(&root->mem64_base, &root->mem64_size,
			    root->pmem64_base, root->pmem64_size);
		root->pmem64_base = 0;
		root->pmem64_size = 0;
	}
}

/*
 * Publish only functions that ramstage enumerated and left enabled.
 * Hidden devices skip probe, and disabled devices skip resource
 * assignment, so neither belongs in the assignment table.
 */
static bool pci_function_present(const struct device *dev)
{
	return is_enabled_pci(dev) && !dev->hidden && (dev->vendor != 0);
}

static unsigned int count_roots(void)
{
	const struct device *dev;
	unsigned int count = 0;

	for (dev = all_devices; dev; dev = dev->next) {
		if (dev->path.type == DEVICE_PATH_DOMAIN && dev->downstream)
			count++;
	}

	return count;
}

static unsigned int count_functions(void)
{
	const struct device *dev;
	unsigned int count = 0;

	for (dev = all_devices; dev; dev = dev->next) {
		if (pci_function_present(dev))
			count++;
	}

	return count;
}

static void fill_function(struct lb_pci_function *func, const struct device *dev)
{
	const struct resource *res;
	unsigned int i;
	unsigned int rom_index;
#if CONFIG(PCIEXP_PLUGIN_SUPPORT)
	unsigned int sriovpos;
#endif

	memset(func, 0, sizeof(*func));
	func->segment = dev->upstream ? dev->upstream->segment_group : 0;
	func->bus = dev->upstream ? dev->upstream->secondary : 0;
	func->devfn = dev->path.pci.devfn;
	/* Publish live IDs; enable can change the DID after scan. */
	func->vendor = pci_read_config16(dev, PCI_VENDOR_ID);
	func->device = pci_read_config16(dev, PCI_DEVICE_ID);
	func->header_type = dev->hdr_type & 0x7f;

	for (i = 0; i < LB_PCI_HANDOFF_MAX_BARS; i++) {
		unsigned int offset = PCI_BASE_ADDRESS_0 + (i * 4);

		res = probe_resource(dev, offset);
		fill_pci_bar(&func->bar[i], dev, offset, res);
		if ((func->bar[i].flags & LB_PCI_BAR_MEM64) &&
		    (i + 1) < LB_PCI_HANDOFF_MAX_BARS) {
			i++;
			memset(&func->bar[i], 0, sizeof(func->bar[i]));
		}
	}

	rom_index = (func->header_type == PCI_HEADER_TYPE_BRIDGE) ?
		    PCI_ROM_ADDRESS1 : PCI_ROM_ADDRESS;
	fill_pci_rom(&func->rom, dev, rom_index, probe_resource(dev, rom_index));

	if (func->header_type == PCI_HEADER_TYPE_BRIDGE) {
		func->primary = pci_read_config8(dev, PCI_PRIMARY_BUS);
		func->secondary = pci_read_config8(dev, PCI_SECONDARY_BUS);
		func->subordinate = pci_read_config8(dev, PCI_SUBORDINATE_BUS);

		fill_bridge_window(&func->io_base, &func->io_limit, dev, PCI_IO_BASE,
				   probe_resource(dev, PCI_IO_BASE));
		fill_bridge_window(&func->mem_base, &func->mem_limit, dev, PCI_MEMORY_BASE,
				   probe_resource(dev, PCI_MEMORY_BASE));
		fill_bridge_window(&func->pmem_base, &func->pmem_limit, dev,
				   PCI_PREF_MEMORY_BASE,
				   probe_resource(dev, PCI_PREF_MEMORY_BASE));
	}

#if CONFIG(PCIEXP_PLUGIN_SUPPORT)
	if (!pci_find_capability(dev, PCI_CAP_ID_PCIE))
		return;

	sriovpos = pciexp_find_extended_cap(dev, PCIE_EXT_CAP_SRIOV_ID, 0);
	if (!sriovpos)
		return;

	func->sriov_cap = sriovpos;
	func->total_vfs = pci_read_config16(dev, sriovpos + PCIE_EXT_CAP_SRIOV_TOTAL_VFS);
	if (func->total_vfs) {
		uint16_t walk_end;
		uint32_t first_rid;
		uint32_t last_rid;

		if (!pciexp_sriov_read_routing((struct device *)dev, func->total_vfs,
					       &func->first_vf_offset, &func->vf_stride)) {
			func->first_vf_offset = 0;
			func->vf_stride = 0;
		} else {
			first_rid = ((uint32_t)func->bus << 8) + func->devfn +
				    func->first_vf_offset;
			last_rid = first_rid +
				   ((uint32_t)(func->total_vfs - 1) * func->vf_stride);

			if ((first_rid > UINT16_MAX) || (last_rid > UINT16_MAX)) {
				printk(BIOS_ERR,
				       "%s: SR-IOV VF RID 0x%x-0x%x overflows the 16-bit RID space\n",
				       dev_path(dev), first_rid, last_rid);
			} else {
				func->vf_bus_start = first_rid >> 8;
				func->vf_bus_end = last_rid >> 8;
			}
		}

		/*
		 * Reservation walks every NumVFs. Publish VF buses only when
		 * that same walk succeeds, so a later TotalVFs read cannot
		 * record a range that was never reserved.
		 */
		if (!pciexp_sriov_walk_vf_buses((struct device *)dev, func->total_vfs,
						&walk_end)) {
			func->vf_bus_start = 0;
			func->vf_bus_end = 0;
		}
	}

	for (i = 0; i < LB_PCI_HANDOFF_MAX_BARS; i++) {
		unsigned int offset = sriovpos + PCIE_EXT_CAP_SRIOV_VF_BAR0 + (i * 4);

		res = probe_resource(dev, offset);
		fill_pci_bar(&func->vf_bar[i], dev, offset, res);
		if ((func->vf_bar[i].flags & LB_PCI_BAR_IMPLEMENTED) &&
		    func->total_vfs)
			func->vf_bar[i].size = sriov_vf_bar_span(res, func->total_vfs);
		if ((func->vf_bar[i].flags & LB_PCI_BAR_MEM64) &&
		    (i + 1) < LB_PCI_HANDOFF_MAX_BARS) {
			i++;
			memset(&func->vf_bar[i], 0, sizeof(func->vf_bar[i]));
		}
	}
#endif
}

static void fill_root(struct lb_pci_root *root, const struct device *domain)
{
	const struct device *dev;
#if CONFIG(PCIEXP_PLUGIN_SUPPORT)
	const struct resource *res;
#endif
	struct lb_pci_function func;
	unsigned int i;

	memset(root, 0, sizeof(*root));
	root->segment = domain->downstream->segment_group;
	root->bus_start = domain->downstream->secondary;
	root->bus_end = domain->downstream->subordinate;
#if CONFIG(ECAM_MMCONF_SUPPORT)
	root->ecam_base = CONFIG_ECAM_MMCONF_BASE_ADDRESS;
	root->ecam_size = CONFIG_ECAM_MMCONF_LENGTH;
#endif

	for (dev = all_devices; dev; dev = dev->next) {
		if (!pci_function_present(dev) || !dev->upstream)
			continue;
		if (dev->upstream->segment_group != root->segment)
			continue;
		/* Domains on one segment split the bus range. */
		if (dev->upstream->secondary < root->bus_start ||
		    dev->upstream->secondary > root->bus_end)
			continue;

		fill_function(&func, dev);
		for (i = 0; i < LB_PCI_HANDOFF_MAX_BARS; i++)
			merge_bar(root, &func.bar[i]);
#if CONFIG(PCIEXP_PLUGIN_SUPPORT)
		/*
		 * Root apertures cover the MMIO coreboot reserved. VF BAR
		 * records publish the smaller spec span when TotalVFs is
		 * not a power of two.
		 */
		if (func.sriov_cap) {
			for (i = 0; i < LB_PCI_HANDOFF_MAX_BARS; i++) {
				unsigned int offset = func.sriov_cap +
					PCIE_EXT_CAP_SRIOV_VF_BAR0 + (i * 4);

				if (!(func.vf_bar[i].flags & LB_PCI_BAR_IMPLEMENTED))
					continue;

				res = probe_resource(dev, offset);
				if (res == NULL || res->size == 0)
					continue;

				merge_mem_range(root, res->base, res->size,
						res->flags & IORESOURCE_PREFETCH);
				if (func.vf_bar[i].flags & LB_PCI_BAR_MEM64)
					i++;
			}
		}
#endif
		merge_bar(root, &func.rom);
		if (pci_window_present(func.io_base, func.io_limit))
			merge_range(&root->io_base, &root->io_size,
				    func.io_base, func.io_limit - func.io_base + 1);
		if (pci_window_present(func.mem_base, func.mem_limit))
			merge_mem_range(root, func.mem_base,
					func.mem_limit - func.mem_base + 1, false);
		if (pci_window_present(func.pmem_base, func.pmem_limit))
			merge_mem_range(root, func.pmem_base,
					func.pmem_limit - func.pmem_base + 1, true);
	}

	combine_overlapping_apertures(root);
}

size_t lb_pci_resource_handoff_size(void)
{
	size_t size;

	if (!CONFIG(PCI))
		return 0;

	size = sizeof(struct lb_pci_resource_handoff) +
	       (count_roots() * sizeof(struct lb_pci_root)) +
	       (count_functions() * sizeof(struct lb_pci_function));
	return ALIGN_UP(size, LB_ENTRY_ALIGN);
}

void lb_pci_resource_handoff(struct lb_header *header)
{
	struct lb_pci_resource_handoff *rec;
	struct lb_pci_root *roots;
	struct lb_pci_function *functions;
	const struct device *dev;
	unsigned int root_count;
	unsigned int function_count;
	unsigned int root_index;
	unsigned int function_index;
	size_t size;
	size_t table_limit;

	if (!CONFIG(PAYLOAD_PCI_RESOURCE_HANDOFF) || !CONFIG(PCI))
		return;

	root_count = count_roots();
	function_count = count_functions();
	size = lb_pci_resource_handoff_size();

	{
		size_t used = sizeof(*header) + header->table_bytes;
		const struct cbmem_entry *entry;

		if (header->table_entries) {
			const struct lb_record *last =
				(const struct lb_record *)((const char *)header +
							   sizeof(*header) +
							   header->table_bytes);
			used += last->size;
		}

		table_limit = COREBOOT_TABLE_SIZE;
		entry = cbmem_entry_find(CBMEM_ID_CBTABLE);
		if (entry != NULL)
			table_limit = cbmem_entry_size(entry);

		if ((used + size) > table_limit) {
			printk(BIOS_ERR,
			       "PCI resource handoff needs %zu bytes and does not fit in the coreboot table\n",
			       size);
			return;
		}
	}

	rec = (struct lb_pci_resource_handoff *)lb_new_record(header);
	memset(rec, 0, size);
	rec->tag = LB_TAG_PCI_RESOURCE_HANDOFF;
	rec->size = size;
	rec->revision = LB_PCI_RESOURCE_HANDOFF_REVISION;
	rec->root_count = root_count;
	rec->function_count = function_count;

	roots = (struct lb_pci_root *)(rec + 1);
	functions = (struct lb_pci_function *)(roots + root_count);

	root_index = 0;
	for (dev = all_devices; dev; dev = dev->next) {
		if (dev->path.type != DEVICE_PATH_DOMAIN || !dev->downstream)
			continue;
		fill_root(&roots[root_index++], dev);
	}

	function_index = 0;
	for (dev = all_devices; dev; dev = dev->next) {
		if (!pci_function_present(dev))
			continue;
		fill_function(&functions[function_index++], dev);
	}

	printk(BIOS_INFO, "PCI resource handoff: %u roots, %u functions\n",
	       root_count, function_count);
}
