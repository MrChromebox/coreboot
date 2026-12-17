/* SPDX-License-Identifier: GPL-2.0-or-later */

#include <amdblocks/gpio_defs.h>
#include <drivers/tpm/cr50.h>
#include <drivers/tpm/tpm_fifo.h>
#include <gpio.h>
#include <stdint.h>

__weak gpio_t cr50_override_gpio(gpio_t irq)
{
	return irq;
}

int cr50_plat_irq_status(void)
{
	gpio_t irq_gpio = CONFIG_GSC_IRQ_GPIO;

	irq_gpio = cr50_override_gpio(irq_gpio);

	return gpio_interrupt_status(irq_gpio);
}

int tpm_fifo_describe_ready(struct lb_tpm_fifo *info)
{
	gpio_t irq_gpio;
	uintptr_t addr;

	if (!info || CONFIG_GSC_IRQ_GPIO == 0)
		return -1;

	irq_gpio = cr50_override_gpio(CONFIG_GSC_IRQ_GPIO);
	addr = gpio_ctrl_address(irq_gpio);
	if (addr == 0 || addr > UINT32_MAX)
		return -1;

	info->ready = LB_TPM_FIFO_READY_MMIO;
	info->i2c.addr = (uint32_t)addr;
	info->i2c.mask = GPIO_INT_STATUS;
	return 0;
}
