# Helpers for new/<recipe>/build.sh. shim.mk sets CC, CXX and the flags; $1 = source tree, $2 = where bundles go.
set -e -o pipefail
SRC=$1 OUT=$2 HERE=$(cd "$(dirname "$0")" && pwd) NEW=$(cd "$(dirname "$0")/.." && pwd) OBJ=$1/.obj
mkdir -p "$OBJ" "$OUT"
cd "$SRC"
CXXSTD=${CXXSTD:--std=gnu++20}

# compile GROUP "FLAGS" files...    objects land in .obj/GROUP, 8 at a time
compile() {
  local g=$1 f=$2; shift 2; mkdir -p "$OBJ/$g"
  printf '%s\n' "$@" | F="$f" D="$OBJ/$g" STD="$CXXSTD" xargs -P 8 -I{} bash -c '
    o=$D/$(echo "$1" | sed "s#^/##; s#/#_#g").o
    case $1 in *.c) $CC $CFLAGS -fvisibility=hidden $F -c "$1" -o "$o";; *) $CXX $CXXFLAGS $STD -fvisibility=hidden $F -c "$1" -o "$o";; esac' _ {}
}
# bundle NAME LICENCE-FILE GROUP... [-- link flags]
bundle() {
  local n=$1 lic=$2 o=(); shift 2
  while [ $# -gt 0 ] && [ "$1" != -- ]; do o+=("$OBJ/$1"/*.o); shift; done
  [ "$1" = -- ] && shift
  mkdir -p "$OUT/$n.lv2"
  $CXX $CXXFLAGS -shared -o "$OUT/$n.lv2/$n.so" "${o[@]}" "$@" $LDFLAGS -Wl,--no-undefined
  [ -x "$OBJ/ttlgen" ] || $CC $CFLAGS "$NEW/ttlgen.c" -o "$OBJ/ttlgen" -ldl
  "$OBJ/ttlgen" "$OUT/$n.lv2" "$n.so"
  cp "$lic" "$OUT/$n.lv2/LICENSE"
}
