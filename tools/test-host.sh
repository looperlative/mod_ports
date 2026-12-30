#!/bin/bash
# Run every plugin in ./lv2 through lv2test under qemu, one process each.
cd "$(dirname "$0")/.." || exit 1
S=$PWD/build/staging
export LV2_PATH=$PWD/lv2:$S/usr/lib/lv2 QEMU_LD_PREFIX=$S LD_LIBRARY_PATH=
OUT=build/test-host.tsv
one() {
  r=$(timeout 100 build/lv2test -s 0.6 "$1" 2>/tmp/lv2test.$$.err); c=$?
  if [ $c -ne 0 ] && ! grep -qE '^(FAIL|NOTFOUND)' <<<"$r"; then
    [ $c -eq 124 ] && v=TIMEOUT || v="CRASH($c)"
    r="$v	$1	0	0	0	0	0	$(tail -2 /tmp/lv2test.$$.err | tr '\n\t' '  ' | cut -c1-200)"
  fi
  grep -E '^(ok|NAN|SILENT|LOUD|FAIL|NOTFOUND|CRASH|TIMEOUT)' <<<"$r"; : > /tmp/lv2test.$$.err
}
export -f one
if [ $# -gt 0 ]; then printf '%s\n' "$@"; else build/lv2test -l 2>/dev/null | cut -f1 | sort -u; fi | xargs -d '\n' -P 32 -I{} bash -c 'one "$1"' _ {} > "$OUT.new"
[ $# -gt 0 ] && cat "$OUT.new" || { mv "$OUT.new" "$OUT"; wc -l < "$OUT"; cut -f1 "$OUT" | sort | uniq -c; }
