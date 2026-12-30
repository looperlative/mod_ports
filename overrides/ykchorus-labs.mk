# DSP only: no OpenGL UI
define YKCHORUS_LABS_BUILD_CMDS
	$(YKCHORUS_LABS_TARGET_MAKE)/plugins/YKChorus lv2_dsp HAVE_DGL=true
	$(TARGET_MAKE_ENV) $(TARGET_CONFIGURE_OPTS) $(MAKE) -C $(@D)/dpf/utils/lv2-ttl-generator
	cd $(@D)/bin/ykchorus.lv2
	../../dpf/utils/lv2_ttl_generator ./ykchorus_dsp.so
endef
define YKCHORUS_LABS_INSTALL_TARGET_CMDS
	cp -r $(@D)/bin/ykchorus.lv2 $(TARGET_DIR)/usr/lib/lv2/
endef
