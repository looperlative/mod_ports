# the "maybe_unused" macro breaks libstdc++ 13's own [[maybe_unused]]
define REGRADER_RENAME_MACRO
	grep -rlZ maybe_unused $(@D)/sources | xargs -0 sed -i -E 's/(^|[^[])\bmaybe_unused\b/\1REG_UNUSED/g'
endef
REGRADER_PRE_BUILD_HOOKS += REGRADER_RENAME_MACRO
