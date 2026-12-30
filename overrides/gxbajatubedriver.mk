# MOD's UI for this one is CC BY-NC-ND, so keep upstream's own MOD UI
define GXBAJATUBEDRIVER_INSTALL_TARGET_CMDS
	$(GXBAJATUBEDRIVER_TARGET_MAKE) install DESTDIR=$(TARGET_DIR) INSTALL_DIR=/usr/lib/lv2
endef
