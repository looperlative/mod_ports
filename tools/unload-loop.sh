#!/bin/sh
# Runs ON the Pi: unload-loop.sh LV2DIR BUNDLE URI TIMES. Loads and unloads a plugin; counts crashes and hangs.
cd /data/ports-test || exit 1; d=/tmp/g/u$$; mkdir -p $d; ulimit -c 0; ln -s "$1/$2" $d/$2
for x in /usr/lib/lv2/*.lv2; do case ${x##*/} in lv2core.lv2|core.lv2|atom.lv2|urid.lv2|options.lv2|buf-size.lv2|worker.lv2|state.lv2|units.lv2|midi.lv2|patch.lv2) ln -s $x $d/;; esac; done
i=0; ok=0; hang=0; crash=0
while [ $i -lt $4 ]; do
  QUICK=1 LV2_PATH=$d ./lv2test -s 0.02 "$3" >/dev/null 2>&1 & p=$!; n=0
  while kill -0 $p 2>/dev/null && [ $n -lt 100 ]; do usleep 50000; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then hang=$((hang+1)); kill -9 $p; wait $p 2>/dev/null; else wait $p && ok=$((ok+1)) || crash=$((crash+1)); fi
  i=$((i+1))
done
echo "$2: ok $ok, hung $hang, crashed $crash"
