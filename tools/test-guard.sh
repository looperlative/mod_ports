#!/bin/bash
# Run plugins under qemu with tools/guard.c: any bad heap access faults at once. Results: build/test-guard.tsv
cd "$(dirname "$0")/.." || exit 1
S=$PWD/build/staging; export S QEMU_LD_PREFIX=$S LD_LIBRARY_PATH= G=$PWD/build/guard.so SECS=${SECS:-0.2}
export R=$PWD/build/guard/$(date +%m%d-%H%M%S); mkdir -p "$R"
one() {
  IFS=$'\t' read -r b u <<<"$1"; d=$(mktemp -d "$R/XXXXXX"); ln -s "$(readlink -f lv2)/$b" "$d/$b"
  r=$(LV2_PATH=$d:$S/usr/lib/lv2 QEMU_SET_ENV=LD_PRELOAD=$G timeout 110 build/lv2test -s $SECS "$u" 2>"$d/err"); c=$?
  if [ $c -eq 0 ] && grep -q '^ok\|^SILENT\|^FAIL' <<<"$r"; then grep -E '^(ok|SILENT|FAIL)' <<<"$r"
  else printf 'BAD(%s)\t%s\t%s\t%s\n' $c "$u" "$b" "$(grep -E '^(NAN|LOUD)' <<<"$r" | cut -f8) $(tail -2 "$d/err" | tr '\n\t' '  ' | cut -c1-140)"; fi
}
export -f one
python3 -c "
import json,sys
want=set(sys.argv[1:])
for b in json.load(open('build/bundles.json')):
    for u in b['uris']:
        if not want or u['uri'] in want: print(b['bundle']+'\t'+u['uri'])" "$@" | xargs -d '\n' -P 28 -I{} bash -c 'one "$1"' _ {} > "$R/result.tsv"
[ $# -gt 0 ] || cp "$R/result.tsv" build/test-guard.tsv
cut -f1 "$R/result.tsv" | sort | uniq -c; grep '^BAD' "$R/result.tsv"
