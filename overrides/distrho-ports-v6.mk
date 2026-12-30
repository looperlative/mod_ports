# MOD's patch hides the TTL generator; export it again, so the TTL always matches the binary
define DISTRHO_PORTS_V6_KEEP_TTLGEN
	sed -i 's/lv2_descriptor;/lv2_descriptor; lv2_generate_ttl;/' $(@D)/scripts/plugin-symbols-lv2.version
endef
DISTRHO_PORTS_V6_PRE_CONFIGURE_HOOKS += DISTRHO_PORTS_V6_KEEP_TTLGEN
# all embeddable plugins, from the newest of the commits MOD pins
define DISTRHO_PORTS_V6_CONFIGURE_CMDS
	$(TARGET_MAKE_ENV) $(TARGET_CONFIGURE_OPTS) meson setup $(@D)/build $(@D) --buildtype release --prefix /usr \
		-Dlinux-embed=true -Doptimizations=false -Dbuild-lv2=true -Dbuild-vst2=false -Dbuild-vst3=false \
		-Dplugins=swankyamp,vitalium,arctican-function,arctican-pilgrim,drowaudio-distortion,drowaudio-distortionshaper,drowaudio-flanger,drowaudio-reverb,drowaudio-tremolo,luftikus,obxd,tal-dub-3,tal-filter,tal-filter-2,tal-noisemaker,tal-reverb,tal-reverb-2,tal-reverb-3,tal-vocoder-2,temper,vex,wolpertinger
endef
define DISTRHO_PORTS_V6_BUILD_CMDS
	$(TARGET_MAKE_ENV) ninja -j$(PARALLEL_JOBS) -C $(@D)/build
endef
define DISTRHO_PORTS_V6_INSTALL_TARGET_CMDS
	$(TARGET_MAKE_ENV) DESTDIR=$(TARGET_DIR) meson install -C $(@D)/build
	# embedded builds skip the TTL step, so run the generator (through qemu)
	for b in $(TARGET_DIR)/usr/lib/lv2/*.lv2; do
		cd $$b
		for so in ./*.so; do [ ! -e $$so ] || $(@D)/build/libs/lv2-ttl-generator/lv2_ttl_generator $$so; done
	done
endef
