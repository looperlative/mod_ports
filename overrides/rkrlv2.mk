# Upstream HEAD (36 commits after MOD's 2015 pin) plus overrides/rkrlv2-10_memory-fixes.patch,
# which also carries MOD's lighter resampling. TTL comes from HEAD, pedal graphics from MOD
# (port symbols are identical).
RKRLV2_SKIP_RECIPE_PATCHES = 1
RKRLV2_CXXFLAGS = -include $(@D)/src/zeroalloc.h
RKRLV2_CONF_OPTS += -DCMAKE_SHARED_LINKER_FLAGS="$(TARGET_LDFLAGS) -Wl,-Bsymbolic"
define RKRLV2_POST_INSTALL_TARGET_TTLFILES
	d=$(TARGET_DIR)/usr/lib/lv2/rkr.lv2
	cp -rL $($(PKG)_PKGDIR)/rkr.lv2/modgui $($(PKG)_PKGDIR)/rkr.lv2/modguis.ttl $$d/
	sed -n 's/^<\(http[^>]*\)>.*/<\1> <http:\/\/www.w3.org\/2000\/01\/rdf-schema#seeAlso> <modguis.ttl> ./p' $$d/modguis.ttl >> $$d/manifest.ttl
endef
