## SPDX-License-Identifier: GPL-2.0-only

unexport KCONFIG_AUTOHEADER
unexport KCONFIG_AUTOCONFIG
unexport KCONFIG_DEPENDENCIES
unexport KCONFIG_SPLITCONFIG
unexport KCONFIG_TRISTATE
unexport KCONFIG_NEGATIVES
unexport $(COREBOOT_EXPORTS)

openbios_dir := openbios
fcode_utils_dir := fcode-utils
build_dir := build

OPENBIOS_REPOSITORY ?= https://github.com/reinauer/openbios
OPENBIOS_TAG_OR_REV ?= origin/forthify
FCODE_UTILS_REPOSITORY ?= https://github.com/openbios/fcode-utils
FCODE_UTILS_TAG_OR_REV ?= origin/master

# $(call checkout,directory,repository,revision)
# This needs no network if the revision is there already.
define checkout
	[ -d $(1) ] || git clone "$(2)" $(1)
	cd $(1) && \
	case "$(3)" in origin/*) git fetch origin || true;; esac && \
	{ git rev-parse --verify -q "$(3)^{commit}" >/dev/null || \
		git fetch --tags "$(2)" "+refs/heads/*:refs/remotes/origin/*"; } && \
	if [ -n "$$(git status --porcelain --untracked-files=no)" ]; then \
		echo "    $(1) has local changes; will not overwrite"; \
	else \
		git checkout -q --detach "$(3)"; \
	fi
endef

all: openbios

fcode-utils:
	echo "    Checking out fcode-utils revision $(FCODE_UTILS_TAG_OR_REV)"
	$(call checkout,$(fcode_utils_dir),$(FCODE_UTILS_REPOSITORY),$(FCODE_UTILS_TAG_OR_REV))
	mkdir -p $(build_dir)/tools
	$(MAKE) -C $(fcode_utils_dir)/toke MAKEFLAGS=
	cp $(fcode_utils_dir)/toke/toke $(build_dir)/tools

openbios: fcode-utils
	echo "    Checking out OpenBIOS revision $(OPENBIOS_TAG_OR_REV)"
	$(call checkout,$(openbios_dir),$(OPENBIOS_REPOSITORY),$(OPENBIOS_TAG_OR_REV))
	echo "    MAKE       OpenBIOS"
	cd $(build_dir) && \
		export PATH="$(CURDIR)/$(build_dir)/tools:$$PATH" && \
		../$(openbios_dir)/config/scripts/switch-arch amd64 && \
		$(MAKE) MAKEFLAGS=
	cp $(build_dir)/obj-amd64/openbios-builtin.elf $(build_dir)/openbios-amd64.elf

clean:
	rm -rf $(build_dir)
	test -d $(fcode_utils_dir)/toke && $(MAKE) -C $(fcode_utils_dir)/toke clean || exit 0

distclean:
	rm -rf $(build_dir) $(openbios_dir) $(fcode_utils_dir)

print-repo-info:
	echo "$(OPENBIOS_REPOSITORY) $(openbios_dir)"
	echo "$(FCODE_UTILS_REPOSITORY) $(fcode_utils_dir)"

.PHONY: all fcode-utils openbios clean distclean print-repo-info
