#!/bin/bash
# push-device.sh DEST: copy the staged bundles to DEST on the device over ssh ($DEV = ssh wrapper).
# Adds or overwrites; never deletes. SKIP="a.lv2 b.lv2" leaves bundles out; ONLY="..." sends just those.
cd "$(dirname "$0")/../lv2" || exit 1
mapfile -t L < <(printf '%s\n' *.lv2 | grep -vxF "$(printf '%s\n' ${SKIP:-none})")
[ -n "$ONLY" ] && L=($ONLY)
[ -n "$DRY" ] && { printf '%s\n' "${L[@]}"; exit; }
tar --owner=0 --group=0 --mode='u=rwX,go=rX' -cf - "${L[@]}" | gzip -1 | $DEV "mkdir -p '$1' && cd '$1' && gzip -dc | tar xf - && ls | wc -l"
