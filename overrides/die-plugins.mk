# MOD's UI for the fluidsynth player is CC BY-NC-ND, so it is not used
define DIE_PLUGINS_INSTALL_TARGET_CMDS
	$(DIE_PLUGINS_TARGET_MAKE) install PREFIX=/usr DESTDIR=$(TARGET_DIR)
endef
