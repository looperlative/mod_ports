# Runs one mod-plugin-builder (Buildroot) recipe outside Buildroot.
#   make -f shim.mk P=<recipe> TRY=<unused id>
# Provides just the variables and package macros those recipes use. Every try
# works in its own new directory, so nothing here deletes anything.
TOP := $(CURDIR)
BLD := $(TOP)/build
RECIPES := $(TOP)/build-mpb/plugins/package
ifeq ($(P),)
$(error P=<recipe> is required)
endif
ifeq ($(TRY),)
$(error TRY=<id> is required)
endif
HOST_DIR := $(BLD)/host
STAGING_DIR := $(BLD)/staging
TARGET_DIR := $(BLD)/out/$(TRY)/$(P)
PARALLEL_JOBS ?= 4
INSTALL := install
BR2_aarch64 := y
BR2_TOOLCHAIN_EXTERNAL_CUSTOM_PREFIX := aarch64-ports
BR2_cortex_a72 := y
BR2_EXTERNAL_PLUGINS_DEP := $(TOP)/build-mpb/plugins-dep
# Ports run at 48 kHz with 64-frame periods; the Pi 4 define picks the matching buffer sizes.
# cortex-a72 code also runs on the ROCK 5C's cores.
OPT := -O3 -mcpu=cortex-a72 -ffast-math -fno-finite-math-only -fdata-sections -ffunction-sections -D__MOD_DEVICES__ -D_MOD_DEVICE_RASPBERRYPI4
BR2_TARGET_OPTIMIZATION := $(OPT)
TARGET_CFLAGS := $(OPT) -fPIC
TARGET_CXXFLAGS := $(OPT) -fPIC
TARGET_LDFLAGS := -Wl,--gc-sections -Wl,-O1
X := $(HOST_DIR)/bin/aarch64-ports-
TOOLPATH := $(HOST_DIR)/bin:$(BLD)/venv/bin:$(PATH)
export PATH := $(TOOLPATH)
export QEMU_LD_PREFIX := $(STAGING_DIR)
export HOST_DIR STAGING_DIR
unexport MAKEFLAGS MFLAGS MAKEOVERRIDES
TARGET_MAKE_ENV = PATH="$(TOOLPATH)"
TARGET_CONFIGURE_OPTS = PATH="$(TOOLPATH)" \
	AR="$(X)gcc-ar" AS="$(X)as" LD="$(X)ld" NM="$(X)gcc-nm" CC="$(X)gcc" GCC="$(X)gcc" CPP="$(X)cpp" \
	CXX="$(X)g++" RANLIB="$(X)gcc-ranlib" READELF="$(X)readelf" STRIP="$(X)strip" OBJCOPY="$(X)objcopy" OBJDUMP="$(X)objdump" \
	CFLAGS="$(TARGET_CFLAGS)" CXXFLAGS="$(TARGET_CXXFLAGS) $($(PKG)_CXXFLAGS)" LDFLAGS="$(TARGET_LDFLAGS) $($(PKG)_LDFLAGS)" \
	PKG_CONFIG="$(HOST_DIR)/bin/pkg-config" PKGCONFIG="$(HOST_DIR)/bin/pkg-config"
JUCE_6_1_TOOLCHAIN_FILE = $(STAGING_DIR)/usr/lib/cmake/JUCE-6.1.6/toolchainfile.cmake

github = https://github.com/$(1)/$(2)
PKG := $(shell echo '$(P)' | tr 'a-z.-' 'A-Z__')
# recipes for effects that had no LV2 version live here, in new/<recipe>/ with a build.sh
NEW := $(wildcard $(TOP)/new/$(P))
RDIR := $(or $(NEW),$(RECIPES)/$(P))
$(PKG)_PKGDIR := $(RDIR)
KIND := generic
generic-package = $(eval KIND := generic)
cmake-package = $(eval KIND := cmake)
ifeq ($(NEW),)
include $(RECIPES)/$(P)/$(P).mk
else
define $(PKG)_BUILD_CMDS
	$(TARGET_CONFIGURE_OPTS) TOP=$(TOP) PARALLEL_JOBS=$(PARALLEL_JOBS) bash $(RDIR)/build.sh $(@D) $(TARGET_DIR)/usr/lib/lv2
endef
endif
-include $(TOP)/overrides/$(P).mk

S := $(BLD)/work/$(TRY)/$(P)
ifeq ($(KIND),cmake)
ifndef $(PKG)_CONFIGURE_CMDS
define $(PKG)_CONFIGURE_CMDS
	cd $(@D)/$($(PKG)_SUBDIR)
	$(TARGET_MAKE_ENV) $($(PKG)_CONF_ENV) cmake . \
		-DCMAKE_TOOLCHAIN_FILE=$(HOST_DIR)/usr/share/buildroot/toolchainfile.cmake -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_C_FLAGS="$(TARGET_CFLAGS)" -DCMAKE_CXX_FLAGS="$(TARGET_CXXFLAGS) $($(PKG)_CXXFLAGS)" -DCMAKE_SHARED_LINKER_FLAGS="$(TARGET_LDFLAGS) $($(PKG)_LDFLAGS)" -DCMAKE_MODULE_LINKER_FLAGS="$(TARGET_LDFLAGS) $($(PKG)_LDFLAGS)" \
		-DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_POLICY_VERSION_MINIMUM=3.5 $($(PKG)_CONF_OPTS)
endef
endif
ifndef $(PKG)_BUILD_CMDS
define $(PKG)_BUILD_CMDS
	$(TARGET_MAKE_ENV) $($(PKG)_MAKE_ENV) $(MAKE) -j$(PARALLEL_JOBS) -C $(@D)/$($(PKG)_SUBDIR)
endef
endif
ifndef $(PKG)_INSTALL_TARGET_CMDS
define $(PKG)_INSTALL_TARGET_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D)/$($(PKG)_SUBDIR) install DESTDIR=$(TARGET_DIR)
endef
endif
endif
define sep


endef
hooks = $(foreach h,$(filter-out MOD_PLUGIN_BUILDER_DOWNLOAD_WITH_SUBMODULES,$($(PKG)_$(1)_HOOKS)),$($(h))$(sep))

.ONESHELL:
SHELL := /bin/bash
.SHELLFLAGS := -ec
.PHONY: all
all: $(S)/.done
$(S)/.done: | $(S)/.prepared
	$(call hooks,PRE_CONFIGURE)
	$($(PKG)_CONFIGURE_CMDS)
	cd $(TOP)
	$(call hooks,POST_CONFIGURE)
	$(call hooks,PRE_BUILD)
	$($(PKG)_BUILD_CMDS)
	cd $(TOP)
	$(call hooks,POST_BUILD)
	$(call hooks,PRE_INSTALL_TARGET)
	mkdir -p $(TARGET_DIR)/usr/lib/lv2
	$($(PKG)_INSTALL_TARGET_CMDS)
	cd $(TOP)
	$(call hooks,POST_INSTALL_TARGET)
	touch $@
$(S)/.prepared:
	test ! -e $(S)
	mkdir -p $(BLD)/work/$(TRY) $(TARGET_DIR)
	cp -a $(BLD)/src/$(P) $(S)
	for f in $$(ls $(if $($(PKG)_SKIP_RECIPE_PATCHES),,$(RDIR)/*.patch) $(TOP)/overrides/$(P)-[0-9]*.patch 2>/dev/null)
	do echo "patch $$f"; patch -d $(S) -g0 -p1 -E -t -N < "$$f"; done
	touch $@
