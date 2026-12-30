#!/usr/bin/env python3
"""Create build/host (compiler wrappers) and build/staging (a private copy of the
LoopPad sysroot, so dependencies can be added). LoopPad_Unified is only read."""
import os, shutil, subprocess
from pathlib import Path

TOP = Path(__file__).resolve().parent.parent
B = TOP / 'build'
R = TOP.parent.parent / 'LoopPad_Unified/Buildroot/build/output/host'
T = 'aarch64-buildroot-linux-gnu'
STAGING, BIN = B / 'staging', B / 'host/bin'


def script(path, text):
    path.write_text(text)
    path.chmod(0o755)


def link(path, target):
    if not path.is_symlink():
        path.symlink_to(target)


BIN.mkdir(parents=True, exist_ok=True)
(B / 'host/usr/share/buildroot').mkdir(parents=True, exist_ok=True)
link(B / 'host/usr/bin', '../bin')
if not STAGING.exists():
    shutil.copytree(R / T / 'sysroot', STAGING, symlinks=True)
link(B / 'target', 'staging')
for t in ('gcc', 'g++', 'cpp'):
    script(BIN / f'aarch64-ports-{t}', f'#!/bin/sh\nexec {R}/bin/{T}-{t} --sysroot={STAGING} "$@"\n')
link(BIN / 'aarch64-ports-cc', 'aarch64-ports-gcc')
for t in 'ar as ld nm strip objcopy objdump ranlib readelf gcc-ar gcc-ranlib gcc-nm'.split():
    link(BIN / f'aarch64-ports-{t}', f'{R}/bin/{T}-{t}')
script(BIN / 'pkg-config', f'''#!/bin/sh
unset PKG_CONFIG_PATH
export PKG_CONFIG_SYSROOT_DIR={STAGING}
export PKG_CONFIG_LIBDIR={STAGING}/usr/lib/pkgconfig:{STAGING}/usr/share/pkgconfig
exec /usr/bin/pkg-config "$@"
''')
link(BIN / 'cmake', os.environ.get('CMAKE') or shutil.which('cmake'))      # 3.22 or newer
link(BIN / 'python2', B / 'py2/bin/python2')
(B / 'host/usr/share/buildroot/toolchainfile.cmake').write_text(f'''set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER {BIN}/aarch64-ports-gcc)
set(CMAKE_CXX_COMPILER {BIN}/aarch64-ports-g++)
set(CMAKE_AR {BIN}/aarch64-ports-gcc-ar CACHE FILEPATH "")
set(CMAKE_RANLIB {BIN}/aarch64-ports-gcc-ranlib CACHE FILEPATH "")
set(CMAKE_SYSROOT {STAGING})
set(CMAKE_FIND_ROOT_PATH {STAGING})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(PKG_CONFIG_EXECUTABLE {BIN}/pkg-config CACHE FILEPATH "")
''')
subprocess.run([str(BIN / 'aarch64-ports-g++'), '-print-sysroot'], check=True)
