/* SPDX-License-Identifier: GPL-2.0-or-later */

#include <boot/coreboot_tables.h>
#include <console/console.h>
#include <drivers/option/cfr_frontend.h>
#include <mainboard/framework/common/board_host_command.h>
#include <mainboard/framework/common/device_switches.h>
#include <mainboard/framework/common/ec.h>

#if CONFIG(SOC_INTEL_COMMON)
#include <intelblocks/cfr.h>
#include <soc/cfr.h>
#endif

static const struct sm_object ps2_emulation = SM_DECLARE_BOOL({
	.opt_name	= PS2_EMULATION_OPTION_NAME,
	.ui_name	= "PS/2 Touchpad Emulation",
	.ui_helptext	= "Let the EC emulate the touchpad as PS/2 if no "
			  "Operating System driver is detected (e.g. Windows Installer).",
	.default_value	= true,
});

static const struct sm_object standalone_mode = SM_DECLARE_BOOL({
	.opt_name	= STANDALONE_MODE_OPTION_NAME,
	.ui_name	= "EC Standalone Mode",
	.ui_helptext	= "Enable EC standalone mode, for running the mainboard "
			  "without the rest of the laptop. Skips hardware checks "
			  "for chassis open, display, battery and Input Cover",
	.default_value	= false,
});

static const struct sm_enum_value fp_led_level_values[] = {
	{ "EC default",	FP_LED_LEVEL_EC_DEFAULT },
#if !CONFIG(BOARD_FRAMEWORK_SUNFLOWER)
	{ "Auto",	FP_LED_BRIGHTNESS_AUTO },
#endif
	{ "High",	FP_LED_BRIGHTNESS_HIGH },
	{ "Medium",	FP_LED_BRIGHTNESS_MEDIUM },
	{ "Low",	FP_LED_BRIGHTNESS_LOW },
	{ "Ultra low",	FP_LED_BRIGHTNESS_ULTRA_LOW },
	SM_ENUM_VALUE_END,
};

static const struct sm_object fp_led_level = SM_DECLARE_ENUM({
	.opt_name	= FP_LED_LEVEL_OPTION_NAME,
	.ui_name	= "Power Button Brightness",
	.ui_helptext	= "Set the brightness of the power button LED."
#if !CONFIG(BOARD_FRAMEWORK_SUNFLOWER)
			  "\"Auto\" follows the ambient light sensor.\n"
#endif
			  "\"EC default\" leaves the level as last configured in the EC.",
	.default_value	= FP_LED_LEVEL_EC_DEFAULT,
	.values		= fp_led_level_values,
});

static const struct sm_object battery_charge_limit = SM_DECLARE_NUMBER({
	.opt_name	= BATTERY_CHARGE_LIMIT_OPTION_NAME,
	.ui_name	= "Battery Charge Limit (%)",
	.ui_helptext	= "Maximum battery charge level, to extend battery lifespan.\n"
			  "Range: 50-100%. Charging stops at the selected percentage; "
			  "100 disables the limit and charges the battery fully.\n"
			  "0 keeps the limit as last configured in the EC, e.g. one set "
			  "at runtime via the OS, so a reboot doesn't override it.",
	.default_value	= BATTERY_CHARGE_LIMIT_EC_DEFAULT,
	.min		= 0,
	.max		= 100,
	.step		= 5,
});

static const struct sm_enum_value power_on_ac_attach_values[] = {
	{ "Keep EC setting",	POWER_ON_AC_ATTACH_EC_DEFAULT },
	{ "Enabled",		1 },
	{ "Disabled",		0 },
	SM_ENUM_VALUE_END,
};

static const struct sm_object power_on_ac_attach = SM_DECLARE_ENUM({
	.opt_name	= POWER_ON_AC_ATTACH_OPTION_NAME,
	.ui_name	= "Power on AC Attach",
	.ui_helptext	= "Automatically power on the system when a charger is "
			  "attached.\n"
			  "\"Keep EC setting\" leaves the behavior as last "
			  "configured in the EC, e.g. via the OS.",
	.default_value	= POWER_ON_AC_ATTACH_EC_DEFAULT,
	.values		= power_on_ac_attach_values,
});

#if CONFIG(FRAMEWORK_INPUT_DECK)
static const struct sm_enum_value input_deck_mode_values[] = {
	{ "Require Modules",	INPUT_DECK_MODE_AUTO },
	{ "Force off",		INPUT_DECK_MODE_FORCE_OFF },
	{ "Force on",		INPUT_DECK_MODE_FORCE_ON },
	SM_ENUM_VALUE_END,
};

static const struct sm_object input_deck_mode = SM_DECLARE_ENUM({
	.opt_name	= INPUT_DECK_MODE_OPTION_NAME,
	.ui_name	= "Input Deck Mode",
	.ui_helptext	= "Require Modules will check if all input modules are correctly "
			  "installed before enabling power.",
	.default_value	= INPUT_DECK_MODE_AUTO,
	.values		= input_deck_mode_values,
});
#endif

#if CONFIG(FRAMEWORK_TOUCHSCREEN_STYLUS)
static const struct sm_enum_value stylus_protocol_values[] = {
	{ "MPP 2.0",	STYLUS_PROTOCOL_MPP },
	{ "USI 2.0",	STYLUS_PROTOCOL_USI },
	SM_ENUM_VALUE_END,
};

static const struct sm_object stylus_protocol = SM_DECLARE_ENUM({
	.opt_name	= STYLUS_PROTOCOL_OPTION_NAME,
	.ui_name	= "Touchscreen Stylus Protocol",
	.ui_helptext	= "Use this setting to change the touchscreen stylus protocol "
			  "to match what your stylus supports.\n\n"
			  "Framework Stylus supports both protocols.\n\n"
			  "Modern Microsoft Surface compatible styluses support MPP.\n"
			  "Modern Chromebook compatible styluses support USI.",
	.default_value	= STYLUS_PROTOCOL_MPP,
	.values		= stylus_protocol_values,
});
#endif

static const struct sm_object battery_disconnect = SM_DECLARE_BOOL({
	.opt_name	= BATTERY_DISCONNECT_OPTION_NAME,
	.ui_name	= "Disconnect Battery",
	.ui_helptext	= "Disconnect the battery (ship mode) on the next boot. The "
			  "system powers off and stays off until a charger is "
			  "connected. This is a one-shot action that resets itself "
			  "automatically, so it does not stay enabled.",
	.default_value	= false,
});

/*
 * Onboard device on/off switches. The payload writes the selected value to the
 * option backend (UEFI variable store / SMMSTORE); each board reads it back in
 * mb_devtree_update() (see the board's devtree.c) and disables the matching
 * device before FSP-S runs. Boards that lack one of these devices simply do not
 * act on its option.
 */
static const struct sm_object camera = SM_DECLARE_BOOL({
	.opt_name	= CAMERA_OPTION_NAME,
	.ui_name	= "Camera",
	.ui_helptext	= "Enable or disable the internal webcam.",
	.default_value	= true,
});

static const struct sm_object bluetooth = SM_DECLARE_BOOL({
	.opt_name	= BLUETOOTH_OPTION_NAME,
	.ui_name	= "Bluetooth",
	.ui_helptext	= "Enable or disable the internal Bluetooth radio.",
	.default_value	= true,
});

static const struct sm_object wifi = SM_DECLARE_BOOL({
	.opt_name	= WIFI_OPTION_NAME,
	.ui_name	= "Wi-Fi",
	.ui_helptext	= "Enable or disable the onboard Wi-Fi module in the "
			  "M.2/E 2230 (WLAN) slot.",
	.default_value	= true,
});

static const struct sm_object fingerprint = SM_DECLARE_BOOL({
	.opt_name	= FINGERPRINT_OPTION_NAME,
	.ui_name	= "Fingerprint Reader",
	.ui_helptext	= "Enable or disable the fingerprint reader in the power button.",
	.default_value	= true,
});

static const struct sm_object typec = SM_DECLARE_BOOL({
	.opt_name	= TYPEC_OPTION_NAME,
	.ui_name	= "USB-C Ports",
	.ui_helptext	= "Enable or disable all USB-C ports, including USB data, "
			  "DisplayPort Alt Mode and Thunderbolt/USB4. Charging over "
			  "USB-C is unaffected and keeps working.\n"
			  "Disabling turns off external display output through the "
			  "USB-C ports and blocks Thunderbolt/USB4 (including DMA), "
			  "which can be useful in high-security environments.",
	.default_value	= true,
});

static struct sm_obj_form devices = {
	.ui_name = "Devices",
	.obj_list = (const struct sm_object *[]) {
		&camera,
		&bluetooth,
		&wifi,
		&fingerprint,
		&typec,
		NULL
	},
};

static struct sm_obj_form ec = {
	.ui_name = "Embedded Controller",
	.obj_list = (const struct sm_object *[]) {
		&ps2_emulation,
		&standalone_mode,
		&fp_led_level,
		&battery_charge_limit,
#if CONFIG(FRAMEWORK_INPUT_DECK)
		&input_deck_mode,
#endif
#if CONFIG(FRAMEWORK_TOUCHSCREEN_STYLUS)
		&stylus_protocol,
#endif
		&battery_disconnect,
		&power_on_ac_attach,
		NULL
	},
};

#if CONFIG(SOC_INTEL_COMMON)
static const struct sm_object tdp_pl1_override = SM_DECLARE_NUMBER({
	.opt_name	= "tdp_pl1_override",
	.ui_name	= "CPU Power Limit 1 (W)",
	.ui_helptext	= "Long-term CPU package power limit (PL1) in Watts.\n"
			  "0 uses the processor's default TDP. Values outside the "
			  "hardware limits are clamped.",
	.default_value	= 0,
	.min		= 0,
	.max		= 120,
	.step		= 1,
});

static const struct sm_object tdp_pl2_override = SM_DECLARE_NUMBER({
	.opt_name	= "tdp_pl2_override",
	.ui_name	= "CPU Power Limit 2 (W)",
	.ui_helptext	= "Short-term CPU package power limit (PL2) in Watts.\n"
			  "0 uses the default of 1.25x TDP. Never set below PL1.",
	.default_value	= 0,
	.min		= 0,
	.max		= 120,
	.step		= 1,
});

static struct sm_obj_form chipset = {
	.ui_name = "Chipset",
	.obj_list = (const struct sm_object *[]) {
#if CONFIG(SOC_INTEL_ALDERLAKE) || CONFIG(SOC_INTEL_METEORLAKE)
		&hyper_threading,
#endif
		&vtd,
		&s0ix_enable,
		&igd_dvmt,
		&legacy_8254_timer,
		&intel_tme,
		&me_state,
		&me_state_counter,
		&power_on_after_fail,
		&tdp_pl1_override,
		&tdp_pl2_override,
		&pkg_power_limit_lock,
		NULL
	},
};
#endif

static struct sm_obj_form *sm_root[] = {
	&devices,
	&ec,
#if CONFIG(SOC_INTEL_COMMON)
	&chipset,
#endif
	NULL
};

void mb_cfr_setup_menu(struct lb_cfr *cfr_root)
{
	cfr_write_setup_menu(cfr_root, sm_root);
}
