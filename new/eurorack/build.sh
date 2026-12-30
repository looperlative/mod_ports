. "$(dirname "$0")/../lib.sh" "$@"
# TEST picks the plain C++ code over inline assembly for the original's processor.
# The classes are used in zeroed memory, which the compiler must not take for uninitialised.
F="-DTEST -I. -w -fno-lifetime-dse -std=gnu++14"
W="-DTEST -I. -I$NEW -w -fno-lifetime-dse"
S="stmlib/utils/random.cc stmlib/dsp/units.cc"
compile mist "$F" $S stmlib/dsp/atan.cc clouds/resources.cc clouds/dsp/{correlator,granular_processor,mu_law}.cc clouds/dsp/pvoc/{frame_transformation,phase_vocoder,stft}.cc
compile mist "$W" "$HERE/mist.cpp"
compile bodies "$F" $S rings/resources.cc rings/dsp/{fm_voice,part,resonator,string}.cc
compile bodies "$W" "$HERE/bodies.cpp"
compile weaver "$F" $S warps/resources.cc warps/dsp/{filter_bank,modulator,oscillator,vocoder}.cc
compile weaver "$W" "$HERE/weaver.cpp"
bundle granular-mist "$HERE/LICENSE" mist
bundle resonant-bodies "$HERE/LICENSE" bodies
bundle wave-weaver "$HERE/LICENSE" weaver
