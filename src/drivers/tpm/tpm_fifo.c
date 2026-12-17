/* SPDX-License-Identifier: GPL-2.0-only */

#include <boot/coreboot_tables.h>
#include <console/console.h>
#include <drivers/tpm/tpm_fifo.h>
#include <stddef.h>
#include <string.h>
#include <types.h>

static unsigned int fifo_link;
static unsigned int fifo_bus;
static unsigned int fifo_dev;

_Static_assert(sizeof(struct lb_tpm_fifo) == 32, "lb_tpm_fifo size");
_Static_assert(sizeof(struct lb_tpm_fifo) % 4 == 0, "lb_tpm_fifo alignment");
_Static_assert(offsetof(struct lb_tpm_fifo, mmio) == 12, "lb_tpm_fifo mmio");
_Static_assert(offsetof(struct lb_tpm_fifo, spi) == 24, "lb_tpm_fifo spi");
_Static_assert(offsetof(struct lb_tpm_fifo, i2c) == 24, "lb_tpm_fifo i2c");

int __weak tpm_fifo_describe_i2c(unsigned int bus, uint32_t addr,
				 struct lb_tpm_fifo *info)
{
	(void)bus;
	(void)addr;
	(void)info;
	return -1;
}

int __weak tpm_fifo_describe_spi(unsigned int bus, unsigned int cs,
				 struct lb_tpm_fifo *info)
{
	(void)bus;
	(void)cs;
	(void)info;
	return -1;
}

int __weak tpm_fifo_describe_ready(struct lb_tpm_fifo *info)
{
	(void)info;
	return -1;
}

void tpm_fifo_note_i2c(unsigned int bus, uint32_t addr)
{
	if (!ENV_RAMSTAGE)
		return;

	fifo_link = LB_TPM_FIFO_LINK_I2C;
	fifo_bus = bus;
	fifo_dev = addr;
}

void tpm_fifo_note_spi(unsigned int bus, unsigned int cs)
{
	if (!ENV_RAMSTAGE)
		return;

	fifo_link = LB_TPM_FIFO_LINK_SPI;
	fifo_bus = bus;
	fifo_dev = cs;
}

/*
 * Fill the record when the table is written. The probe can run before PCI
 * assigns the controller BAR: dedede does that from mainboard_init(), and
 * the early GSPI window is gone by the time the payload runs.
 */
static bool tpm_fifo_fill(struct lb_tpm_fifo *info)
{
	memset(info, 0, sizeof(*info));

	if (fifo_link == LB_TPM_FIFO_LINK_SPI) {
		if (tpm_fifo_describe_spi(fifo_bus, fifo_dev, info)) {
			printk(BIOS_WARNING,
			       "TPM FIFO: SPI bus %u cs %u is not described for the payload\n",
			       fifo_bus, fifo_dev);
			return false;
		}
	} else if (fifo_link == LB_TPM_FIFO_LINK_I2C) {
		if (tpm_fifo_describe_i2c(fifo_bus, fifo_dev, info)) {
			printk(BIOS_WARNING,
			       "TPM FIFO: I2C bus %u addr %#x is not described for the payload\n",
			       fifo_bus, fifo_dev);
			return false;
		}
		tpm_fifo_describe_ready(info);
	} else {
		return false;
	}

	if (!info->mmio)
		return false;

	if (info->link == LB_TPM_FIFO_LINK_I2C)
		printk(BIOS_INFO,
		       "TPM FIFO: I2C ctrl %u mmio %#llx device %#x ready %u %#x/%#x\n",
		       info->ctrl, (unsigned long long)info->mmio, info->device,
		       info->ready, info->i2c.addr, info->i2c.mask);
	else
		printk(BIOS_INFO,
		       "TPM FIFO: SPI ctrl %u mmio %#llx device %#x cs %#x/%#x\n",
		       info->ctrl, (unsigned long long)info->mmio, info->device,
		       info->spi.cs_assert, info->spi.cs_deassert);

	return true;
}

void lb_tpm_fifo(struct lb_header *header)
{
	struct lb_tpm_fifo info;
	struct lb_tpm_fifo *rec;

	if (!tpm_fifo_fill(&info))
		return;

	rec = (struct lb_tpm_fifo *)lb_new_record(header);
	rec->tag = LB_TAG_TPM_FIFO;
	rec->size = sizeof(*rec);
	rec->link = info.link;
	rec->ctrl = info.ctrl;
	rec->ready = info.ready;
	rec->reserved = 0;
	rec->mmio = info.mmio;
	rec->device = info.device;
	rec->i2c = info.i2c;
}
