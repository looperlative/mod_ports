# hvcc comes from build/venv; DSP only, no OpenGL UI
define WSTD_DLAY_CONFIGURE_CMDS
endef
define WSTD_DLAY_BUILD_CMDS
	cd $(@D)
	sed -i 's/"enable_ui": true/"enable_ui": false/; s/"lv2_sep"/"lv2"/; /"vst2",/d; /"vst3",/d; /"clap"$$/d; s/"lv2",/"lv2"/' WSTD_DLAY.json
	hvcc WSTD_DLAY.pd -m WSTD_DLAY.json -n WSTD_DLAY -g dpf -p dep dep/heavylib -o build
	ln -sfn $(STAGING_DIR)/usr/src/dpf build/dpf
	$(TARGET_MAKE_ENV) $(TARGET_CONFIGURE_OPTS) $(MAKE) NOOPT=true -C build
endef
