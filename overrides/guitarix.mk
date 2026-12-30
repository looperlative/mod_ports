# one build gives every guitarix LV2 bundle; glibmm is only included, never used
GUITARIX_CXXFLAGS = -I$(TOP)/stub/include
GUITARIX_TARGET_WAF = $(TARGET_MAKE_ENV) $(TARGET_CONFIGURE_OPTS) PKG_CONFIG_LIBDIR=$(STAGING_DIR)/usr/lib/pkgconfig EIGEN3_PATH=$(STAGING_DIR)/usr/include/eigen3/ $(HOST_DIR)/usr/bin/python2 ./waf
define GUITARIX_INSTALL_TARGET_CMDS
	cd $(@D)/trunk
	$(GUITARIX_TARGET_WAF) install --destdir=$(TARGET_DIR)
endef
