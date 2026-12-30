CXXSTD=-std=gnu++23
. "$(dirname "$0")/../lib.sh" "$@"
# this directory comes first: its dfxplugin.h stands in for the library's. MOD_PORT leaves out windows and MIDI
F="-DNDEBUG -DMOD_PORT -w -I$HERE -I$NEW -Idfx-library"
compile g "$F -Igeometer -DPLUGIN_CLASS_NAME=Geometer" geometer/geometer.cpp "$HERE/geometer.cpp"
compile s "$F -Iscrubby -DPLUGIN_CLASS_NAME=Scrubby" scrubby/scrubby{formalities,process}.cpp dfx-library/{iirfilter,temporatetable}.cpp "$HERE/scrubby.cpp"
bundle geometer COPYING g
bundle scrubby COPYING s
