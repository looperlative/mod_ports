#!/bin/bash
# MOD's recipes are not kept here because their repository states no licence. Fetch them from MOD.
cd "$(dirname "$0")/.." || exit 1
[ -d build-mpb ] || git clone -q https://github.com/mod-audio/mod-plugin-builder.git build-mpb
git -C build-mpb checkout -q eb11ff827e7531465854c7432c46332aa85a82d5
[ -e recipes ] || ln -s build-mpb/plugins/package recipes
