#!/bin/bash
# Static dependencies the LoopPad image does not ship, installed in build/staging.
# Each function is independent and runs in parallel. Usage: build-deps.sh [name...]
cd "$(dirname "$0")/.." || exit 1
TOP=$PWD; B=$TOP/build; ST=$B/staging; X=$B/host/bin/aarch64-ports-; DEP=$TOP/build-mpb/plugins-dep/package
export PATH=$B/host/bin:$B/venv/bin:$PATH QEMU_LD_PREFIX=$ST
W=$B/deps/$(date +%m%d-%H%M%S); mkdir -p "$W"
F="-O3 -mcpu=cortex-a72 -fPIC -ffast-math -fno-finite-math-only"
CM="-DCMAKE_TOOLCHAIN_FILE=$B/host/usr/share/buildroot/toolchainfile.cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5"
unpack() { mkdir -p "$W/$1"; tar xf "$2" -C "$W/$1" --strip-components=1; cd "$W/$1" || exit 1; }
gh() { git clone -q "https://github.com/$1.git" "$W/$2" && cd "$W/$2" && git checkout -q "$3"; }

eigen() { unpack eigen "$B/dl/eigen-3.4.0.tar.bz2"; mkdir -p "$ST/usr/include/eigen3" "$ST/usr/share/pkgconfig"; cp -a Eigen unsupported "$ST/usr/include/eigen3/"
  printf 'prefix=/usr\nName: Eigen3\nDescription: Eigen\nVersion: 3.4.0\nCflags: -I${prefix}/include/eigen3\n' > "$ST/usr/share/pkgconfig/eigen3.pc"; }
boost() { unpack boost "$B/dl/boost_1_74_0.tar.bz2"; cp -a boost "$ST/usr/include/"; }
armadillo() { unpack armadillo "$B/dl/armadillo-12.8.4.tar.xz"; cp -a include/* "$ST/usr/include/"
  # header-only: no BLAS/LAPACK on the device
  sed -i -e 's|^ *#define ARMA_USE_\(LAPACK\|BLAS\|ARPACK\|SUPERLU\|WRAPPER\|OPENMP\)|//&|' "$ST/usr/include/armadillo_bits/config.hpp"; }
sndfile() { unpack sndfile "$B/dl/libsndfile-1.2.2.tar.xz"; cmake -S . -B b $CM -DCMAKE_C_FLAGS="$F" -DENABLE_EXTERNAL_LIBS=OFF -DENABLE_MPEG=OFF -DBUILD_PROGRAMS=OFF -DBUILD_EXAMPLES=OFF -DENABLE_CPACK=OFF && make -C b -j6 && make -C b install DESTDIR="$ST"; }
samplerate() { unpack samplerate "$B/dl/libsamplerate-0.2.2.tar.xz"; cmake -S . -B b $CM -DCMAKE_C_FLAGS="$F" -DLIBSAMPLERATE_EXAMPLES=OFF && make -C b -j6 && make -C b install DESTDIR="$ST"; }
zitaconv() { unpack zitaconv "$B/dl/zita-convolver_3.1.0.orig.tar.bz2"; cd libs && ${X}g++ $F -D_REENTRANT -I. -c zita-convolver.cc && ${X}ar rcs "$ST/usr/lib/libzita-convolver_static.a" zita-convolver.o && printf "GROUP ( -lzita-convolver_static -lfftw3f )\n" > "$ST/usr/lib/libzita-convolver.a" && cp zita-convolver.h "$ST/usr/include/"; }
zitares() { unpack zitares "$DEP/zita-resampler/zita-resampler-1.6.0.tar.bz2"; cd libs || cd source; for f in *.cc; do ${X}g++ $F -I. -c "$f" || return 1; done; ${X}ar rcs "$ST/usr/lib/libzita-resampler.a" *.o && cp -a zita-resampler "$ST/usr/include/"; }
lv2ext() { gh KXStudio/LV2-Extensions kx 8b5f6cb9cd75e300958c9aacac253d44c964e80b; gh Darkglass-Electronics/LV2-Extensions dg 6d34a7111d49a260d2ad2e2fa83d48d3db2c670b; gh mod-audio/mod-lv2-extensions me f4341a6c2b2f50e2eb405b06ce19f9f0b4b1a62b; ls "$W/kx" "$W/dg" "$W/me"
  mkdir -p "$ST/usr/include/lv2"; cp "$W"/kx/*.h "$ST/usr/include/lv2/"; cp "$W"/dg/*.h "$ST/usr/include/lv2/"; cp "$W"/me/*.h "$ST/usr/include/"; true; }
dpf() { gh DISTRHO/DPF dpf 6b042628933f220a05571bde6a02fe0198a96b5d; git submodule -q update --init --depth 1; mkdir -p "$ST/usr/src"; cp -a . "$ST/usr/src/dpf"; }
lvtk() { gh mod-audio/lvtk lvtk c105fd5077b4f7d963ad543b9979b94b9b052551; CC=${X}gcc CXX=${X}g++ AR=${X}ar CXXFLAGS="$F -I$ST/usr/include" python2 ./waf configure --prefix=/usr --disable-examples --disable-tools --disable-ui && python2 ./waf build -j6 && python2 ./waf install --destdir="$ST"; ls "$ST"/usr/lib/liblvtk* "$ST"/usr/lib/pkgconfig/lvtk*; }

juce61() { unpack juce61 "$B/dl/juce-6.1-ebbd5300df69e4a736cb2d1048ead56a4e6bf2ca.tar.gz"; for p in "$DEP"/juce-6.1/*.patch; do patch -p1 -t -N < "$p" || return 1; done
  V=JUCE-6.1.6; H=$B/host
  cmake -S . -B b -DCMAKE_TOOLCHAIN_FILE="$TOP/stub/juceaide-host.cmake" -DCMAKE_INSTALL_PREFIX="$H/usr" -DJUCE_BUILD_HELPER_TOOLS=ON -DJUCE_INSTALL_DESTINATION=lib/cmake/$V -DCMAKE_POLICY_VERSION_MINIMUM=3.5 && make -C b -j8 && make -C b install || return 1
  install -m755 $(find b -name juceaide -type f -perm -u+x | head -1) "$H/bin/juceaide61"
  cp extras/Build/CMake/lv2_ttl_generator.c "$DEP/juce-6.1/toolchainfile.cmake" "$H/usr/lib/cmake/$V/"
  mkdir -p "$ST/usr/lib/cmake"; cp "$H/bin/juceaide61" "$ST/usr/bin/"; cp -r "$H/usr/include/$V" "$ST/usr/include/"; cp -r "$H/usr/lib/cmake/$V" "$ST/usr/lib/cmake/"
  ln -sf JUCEConfig.cmake "$ST/usr/lib/cmake/$V/${V}Config.cmake"
  sed -i 's|/host/|/staging/|' "$ST/usr/lib/cmake/$V/JUCEConfig.cmake"; sed -i 's|juce::juceaide|juceaide61|' "$ST/usr/lib/cmake/$V"/*.cmake; }
links() { printf '#!/bin/sh\nexit 0\n' > "$B/host/bin/intltool-merge"; chmod +x "$B/host/bin/intltool-merge"; ln -sf "$B/venv/bin/hvcc" "$ST/usr/bin/hvcc"; ln -sf python2 "$B/host/bin/python"; cp "$TOP"/stub/pkgconfig/*.pc "$ST/usr/lib/pkgconfig/"; ${X}ar rcs "$ST/usr/lib/libarmadillo.a"; }

# glib + fluidsynth, only for distrho-a-fluidsynth
fluidsynth() { unpack glib "$B/dl/glib-2.78.6.tar.xz"
  printf "[binaries]\nc='${X}gcc'\ncpp='${X}g++'\nar='${X}ar'\nstrip='${X}strip'\npkg-config='$B/host/bin/pkg-config'\n[host_machine]\nsystem='linux'\ncpu_family='aarch64'\ncpu='cortex-a72'\nendian='little'\n" > cross.ini
  meson setup b --cross-file cross.ini --prefix /usr --buildtype release --default-library static --wrap-mode default -Dtests=false -Dselinux=disabled -Dlibmount=disabled -Dnls=disabled -Dforce_fallback_for=pcre2,libffi && ninja -C b -j10 && DESTDIR="$ST" ninja -C b install || return 1
  unpack fluidsynth "$B/dl/fluidsynth-1.1.6.tar.bz2"
  cmake -S . -B b $CM -DCMAKE_C_FLAGS="$F -fcommon -Wno-error" -Denable-dbus=OFF -Denable-readline=OFF -Denable-jack=OFF -Denable-alsa=OFF -Denable-pulseaudio=OFF -Denable-libsndfile=OFF -Denable-ladspa=OFF -Denable-lash=OFF -Denable-oss=OFF && make -C b -j6 libfluidsynth && make -C b/src install DESTDIR="$ST" -k; ls -la "$ST"/usr/lib/libfluidsynth* "$ST"/usr/include/fluidsynth.h; }

all="juce61 links eigen boost armadillo sndfile samplerate zitaconv zitares lv2ext dpf"
[ $# -gt 0 ] && all="$*"
for d in $all; do ( $d ) >"$TOP/build/log/dep-$d.log" 2>&1 && echo "dep $d ok" || echo "dep $d FAIL: $(tail -3 "$TOP/build/log/dep-$d.log" | tr '\n' ' ')" & done; wait
