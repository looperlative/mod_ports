. "$(dirname "$0")/../lib.sh" "$@"
compile d "-I$NEW -I$NEW/igorski -Isrc -w" src/{allpass,audiobuffer,bitcrusher,comb,limiter,lowpassfilter,plugin_process,reverb,tablepool,wavegenerator,wavetable}.cpp "$HERE/plugin.cpp"
bundle darvaza LICENSE d
