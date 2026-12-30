# dpf submodule is already at the commit the recipe re-clones
define ZAM_PLUGINS_BUILD_CMDS
	cd $(@D)
	patch -p1 -i $($(PKG)_PKGDIR)/02_fix-win32-ttl-gen.patchx
	$(ZAM_PLUGINS_TARGET_MAKE)
endef
