#!/bin/sh
# Runs ON the Pi: load, touch every knob and unload each plugin under guard.so, several times.
# Needs lv2test, guard.so and guard-list.txt (REPEATS|BUNDLE|URI) in /data/ports-test. Results: guard-result.txt
cd /data/ports-test || exit 1
if [ $# -eq 0 ]; then
  : > guard-result.txt; tr '\n' '\0' < guard-list.txt | xargs -0 -n 1 -P 4 "$0"; sync; exit
fi
n=${1%%|*}; r=${1#*|}; b=${r%%|*}; u=${r#*|}; d=/tmp/g/w$$; mkdir -p $d/l; ulimit -c 0
ln -s /data/mod/lv2/$b $d/l/$b
for x in lv2core.lv2 core.lv2 atom.lv2 urid.lv2 options.lv2 buf-size.lv2 worker.lv2 state.lv2 units.lv2 port-props.lv2 midi.lv2 patch.lv2; do [ -d /usr/lib/lv2/$x ] && ln -s /usr/lib/lv2/$x $d/l/$x; done
bad=0; i=0
while [ $i -lt $n ]; do
  QUICK=1 LV2_PATH=$d/l LD_PRELOAD=/data/ports-test/guard.so ./lv2test -s 0.02 "$u" >$d/o 2>$d/e; c=$?
  if [ $c -ne 0 ] && ! grep -q ^FAIL $d/o; then bad=$((bad+1)); w="$c $(grep GUARD $d/e | head -7 | sed 's/GUARD://' | tr '\n' ' ')"; fi
  i=$((i+1))
done
if [ $bad -gt 0 ]; then echo "BAD $bad/$n|$b|$u|$w"; else echo "ok|$b|$u|$(cut -f1 $d/o | tail -1)"; fi >> guard-result.txt
