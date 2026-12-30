. "$(dirname "$0")/../lib.sh" "$@"
compile t "-I$NEW -I$NEW/igorski -Isrc -w" src/{audiobuffer,automakeupgain,bitcrusher,formantfilter,lfo,limiter,pluginprocess,waveshaper}.cpp "$HERE/plugin.cpp"
bundle transformant LICENSE t
