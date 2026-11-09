/* SPDX-License-Identifier: GPL-2.0-or-later */

#include <smbios.h>

/* Shared SMBIOS values that match the vendor firmware and apply across
 * Framework ChromeEC boards, rather than per-unit strings from the EC/flash. */

smbios_wakeup_type smbios_system_wakeup_type(void)
{
	/* Type 1: vendor reports "Power Switch" instead of the default
	 * SMBIOS_WAKEUP_TYPE_RESERVED. */
	return SMBIOS_WAKEUP_TYPE_POWER_SWITCH;
}

u8 smbios_mainboard_feature_flags(void)
{
	/* Type 2: hosting board (bit 0) and replaceable (bit 3). The latter
	 * matches Framework's user-replaceable mainboards. */
	return SMBIOS_FEATURE_FLAGS_HOSTING_BOARD | SMBIOS_FEATURE_FLAGS_REPLACEABLE;
}
