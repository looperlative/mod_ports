. "$(dirname "$0")/../lib.sh" "$@"
compile d "-I$NEW" "$HERE/diopser.cpp"
compile s "-I$NEW" "$HERE/compressor.cpp"
bundle diopser plugins/diopser/COPYING d
bundle spectral-compressor plugins/spectral_compressor/COPYING s -- -lfftw3f
