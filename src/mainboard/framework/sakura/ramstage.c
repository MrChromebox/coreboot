/* SPDX-License-Identifier: GPL-2.0-or-later */

#include <device/device.h>
#include <ec/ec.h>
#include <mainboard/ramstage.h>
#include <smbios.h>
#include <soc/ramstage.h>

void mainboard_silicon_init_params(FSP_S_CONFIG *params)
{
	/*
	 * Disable C10 reporting over eSPI to prevent LED flicker
	 * during S0ix entry/exit on laptops.
	 */
	params->PchEspiHostC10ReportEnable = 0;

	/* Auto-notify iGPU of display changes on USB-C (for hotplug) */
	params->TcNotifyIgd = 2;

	/*
	 * CNVi RF_RESET# and CLKREQ routed to GPP_F04/GPP_F05, not the FSP
	 * default of GPP_A8/GPP_A9, see FspsUpd.h for defaults and values.
	 */
	params->CnviRfResetPinMux = 0x194CE404; /* GPP_F04 */
	params->CnviClkreqPinMux = 0x394CE605;  /* GPP_F05 */
}

static void mainboard_init(void *chip_info)
{
	mainboard_configure_gpios();
	mainboard_ec_init();
}

#if CONFIG(GENERATE_SMBIOS_TABLES)
/*
 * Type 8: the four USB-C ports. The vendor exposes one connector per port
 * (JTYPEC0..3), all "Access Bus (USB)" / port type USB.
 */
static const struct port_information smbios_type8_info[] = {
	{
		.internal_reference_designator = "JTYPEC0",
		.internal_connector_type = CONN_NONE,
		.external_reference_designator = "USB",
		.external_connector_type = CONN_ACCESS_BUS_USB,
		.port_type = TYPE_USB,
	},
	{
		.internal_reference_designator = "JTYPEC1",
		.internal_connector_type = CONN_NONE,
		.external_reference_designator = "USB",
		.external_connector_type = CONN_ACCESS_BUS_USB,
		.port_type = TYPE_USB,
	},
	{
		.internal_reference_designator = "JTYPEC2",
		.internal_connector_type = CONN_NONE,
		.external_reference_designator = "USB",
		.external_connector_type = CONN_ACCESS_BUS_USB,
		.port_type = TYPE_USB,
	},
	{
		.internal_reference_designator = "JTYPEC3",
		.internal_connector_type = CONN_NONE,
		.external_reference_designator = "USB",
		.external_connector_type = CONN_ACCESS_BUS_USB,
		.port_type = TYPE_USB,
	},
};

static int mainboard_smbios_data(struct device *dev, int *handle,
				 unsigned long *current)
{
	return smbios_write_type8(current, handle, smbios_type8_info,
				  ARRAY_SIZE(smbios_type8_info));
}
#endif

static void mainboard_enable(struct device *dev)
{
#if CONFIG(GENERATE_SMBIOS_TABLES)
	dev->ops->get_smbios_data = mainboard_smbios_data;
#endif
}

struct chip_operations mainboard_ops = {
	.init = mainboard_init,
	.enable_dev = mainboard_enable,
};
