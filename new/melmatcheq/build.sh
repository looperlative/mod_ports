. "$(dirname "$0")/../lib.sh" "$@"
compile m "-I$NEW -I. -Idsp -Iplugin -w" "$HERE/plugin.cpp"
bundle melmatcheq LICENSE m
