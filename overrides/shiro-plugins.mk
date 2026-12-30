# dpf submodule is already at the commit the recipe re-clones
define SHIRO_PLUGINS_CONFIGURE_CMDS
endef
define SHIRO_PLUGINS_BUILD_CMDS
	$(SHIRO_PLUGINS_TARGET_MAKE)
endef
