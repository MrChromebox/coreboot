/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef DRIVERS_TPM_TPM_FIFO_H
#define DRIVERS_TPM_TPM_FIFO_H

#include <commonlib/coreboot_tables.h>
#include <stdint.h>

/*
 * Remember the controller that probed. The record itself is filled when
 * the coreboot table is written, after PCI has assigned the controller BAR.
 * The weak describe copies fail, and then no record is published.
 * describe_ready() fills the I2C IRQ; on failure ready stays
 * LB_TPM_FIFO_READY_NONE and the payload waits 20 ms.
 */
int tpm_fifo_describe_i2c(unsigned int bus, uint32_t addr, struct lb_tpm_fifo *info);
int tpm_fifo_describe_spi(unsigned int bus, unsigned int cs, struct lb_tpm_fifo *info);
int tpm_fifo_describe_ready(struct lb_tpm_fifo *info);

void tpm_fifo_note_i2c(unsigned int bus, uint32_t addr);
void tpm_fifo_note_spi(unsigned int bus, unsigned int cs);

void lb_tpm_fifo(struct lb_header *header);

#endif
