#!/usr/bin/env bash
#

set -e

build_one() {
	local outfile="$1"
	local build_params="$2"
	local extra="${3-}"

	rm -rf ./build
	rm -f .config
	make clean
	cat > .config << EOF
CONFIG_BOARD_EMULATION_QEMU_X86_Q35=y
# CONFIG_VPD is not set
CONFIG_EDK2_TAG_OR_REV="origin/uefipayload_rwl_2612"
CONFIG_EDK2_DISABLE_TPM=y
# CONFIG_SMMSTORE is not set
# CONFIG_EDK2_HAVE_EFI_SHELL is not set
# CONFIG_EDK2_PRIORITIZE_INTERNAL is not set
# CONFIG_EDK2_CBFS_ASSETS is not set
CONFIG_EDK2_CUSTOM_BUILD_PARAMS="${build_params}"
${extra}
EOF

	if ! make olddefconfig || ! make -j"$(nproc)"; then
		echo "Error building ${outfile}"
		exit 1
	fi
	cp ./build/UEFIPAYLOAD.fd "./${outfile}"
}

# standard payload
build_one rwl_payload.fd "-DPS2_MOUSE_ENABLE=FALSE"
# CML-specific payload with CPU timer library enabled
build_one rwl_payload_cml.fd "-DPS2_MOUSE_ENABLE=FALSE -DCPU_TIMER_LIB_ENABLE=TRUE"
# StoneyRidge-specific payload with LVGL renderer disabled
build_one rwl_payload_str.fd "-DPS2_MOUSE_ENABLE=FALSE" \
	"# CONFIG_EDK2_USE_LVGL_RENDERER is not set"
