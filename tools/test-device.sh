#!/bin/sh
# Runs ON the device: time every plugin with lv2test, one at a time, normal priority.
# test-device.sh [uri-file]   results in /data/ports-test/result.tsv
cd /data/ports-test || exit 1
ulimit -c 0
export LV2_PATH=/data/ports-test/lv2:/usr/lib/lv2
if [ "$1" = one ]; then
  o=/data/ports-test/tmp.$$
  ./lv2test -s 0.4 "$2" > $o 2> $o.err & p=$!
  ( sleep 40; kill -9 $p ) >/dev/null 2>&1 & w=$!
  wait $p; c=$?
  kill $w 2>/dev/null
  if grep -qE '^(ok|NAN|SILENT|LOUD|FAIL|NOTFOUND)' $o; then grep -E '^(ok|NAN|SILENT|LOUD|FAIL|NOTFOUND)' $o
  else printf 'CRASH(%s)\t%s\t0\t0\t0\t0\t0\t%s\n' $c "$2" "$(tail -n 1 $o.err | cut -c1-150)"; fi
  rm -f $o $o.err
  exit 0
fi
J=${J:-1}   # more than one at a time inflates the CPU figures 3 to 4 times
[ -n "$1" ] || { grep -hoE '^<[^>]+>' lv2/*/manifest.ttl | tr -d '<>' | sort -u > all.txt; ./lv2test -l 2>/dev/null | cut -f1 | sort -u > have.txt; grep -Fxf all.txt have.txt > uris.txt; }
xargs -n 1 -P $J /data/ports-test/test-device.sh one < "${1:-uris.txt}" > result.tsv
wc -l < result.tsv
