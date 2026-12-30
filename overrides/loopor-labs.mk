LOOPOR_LABS_CXXFLAGS = -include cstdio
# upstream's install step leaves out the pedal graphics that its modgui.ttl names
define LOOPOR_LABS_GUI
	cp -r $(@D)/loopor-lv2/source/loopor.lv2/modgui $(TARGET_DIR)/usr/lib/lv2/loopor.lv2/
endef
LOOPOR_LABS_POST_INSTALL_TARGET_HOOKS += LOOPOR_LABS_GUI
