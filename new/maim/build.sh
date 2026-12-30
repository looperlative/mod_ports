. "$(dirname "$0")/../lib.sh" "$@"
srcs() { awk -v m="$2" '/=/ { on = $1 == m } on && /\.c/ { print $1 }' "lib/opus/$1" | sed 's#^#lib/opus/#'; }
L="-DHAVE_CONFIG_H -DNDEBUG -I$HERE/config -Ilib/lame/include -Ilib/lame/libmp3lame -Ilib/lame/mpglib -w"
# the codecs look for broken numbers, which -ffast-math would let them overlook
O="-DOPUS_BUILD -DVAR_ARRAYS -DHAVE_LRINT -DHAVE_LRINTF -DOPUS_ARM_MAY_HAVE_NEON_INTR -DOPUS_ARM_PRESUME_NEON_INTR -DOPUS_ARM_PRESUME_AARCH64_NEON_INTR"
O="$O -Ilib/opus -Ilib/opus/include -Ilib/opus/celt -Ilib/opus/silk -Ilib/opus/silk/float -w -fno-fast-math"
compile m "$L" lib/lame/libmp3lame/*.c lib/lame/mpglib/*.c
compile m "-DNDEBUG -w" lib/blade/bladeenc/*.c
compile m "$O" $(srcs celt_sources.mk CELT_SOURCES) $(srcs celt_sources.mk CELT_SOURCES_ARM_NEON_INTR) \
  $(srcs silk_sources.mk SILK_SOURCES) $(srcs silk_sources.mk SILK_SOURCES_FLOAT) $(srcs silk_sources.mk SILK_SOURCES_ARM_NEON_INTR) \
  $(srcs opus_sources.mk OPUS_SOURCES) $(srcs opus_sources.mk OPUS_SOURCES_FLOAT)
compile m "-I$NEW -Ilib/lame/include -Ilib/blade/bladeenc -Ilib/opus/include" "$HERE/plugin.cpp"
bundle maim LICENSE m
