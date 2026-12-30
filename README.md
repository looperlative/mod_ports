# MOD plugin ports for LoopPad

Open source LV2 plugins that MOD's plugin-builder had recipes for but LoopPad did not have, built for
64-bit ARM LoopPads. They are published in the [LoopPad Pedal Collection](https://plugins.looperlative.com/).

This repository holds our changes to them, the build scripts and the metadata of every published package.
The plugins themselves are by their own authors: `ports.list` names each upstream and the exact commit used.

- `PORTS.md`: every port with its upstream, pinned commit, licence, CPU load and test results.
- `new/`: pedals that had no recipe, or were not LV2 plugins at all, with our adapters for them (see below).
- `overrides/`: our patches to the upstream sources and our build changes.
- `bundles/`: the metadata and licence text of every published package.
- `lv2/`: the finished bundles after a build (a link to the newest `build/stage/`).

## Rebuild

    tools/get-recipes.sh                                      # once: MOD's own recipes, from MOD
    python3 tools/setup-toolchain.py && tools/build-deps.sh   # once
    python3 build.py [recipe...]                              # build (all by default)
    build/venv/bin/python tools/gather.py                     # collect, check, draw missing UIs
    tools/test-host.sh [uri...]                               # run under emulation
    ../../PedalCollection/.venv/bin/python tools/package.py   # packages for the collection

The toolchain comes from a built LoopPad_Unified tree in `../../LoopPad_Unified`, which is only read.

`ports.list` pins each upstream. `overrides/<recipe>.mk` and `overrides/<recipe>-*.patch` hold our changes.

## Pedals made from other kinds of plugins

`new/<recipe>/build.sh` builds these, after `new/<recipe>/*.patch` is applied. They have no window: everything
is a knob, a switch or a menu.

| Recipe | Pedals | Made from |
|---|---|---|
| maim | Maim | JUCE plugin; its codecs with a new adapter |
| eurorack | Granular Mist, Resonant Bodies, Wave Weaver | firmware of the Clouds, Rings and Warps modules, by Emilie Gillet |
| nih-plug | Diopser, Spectral Compressor | Rust plugins, carried over to C++ |
| destroyfx | Geometer, Scrubby | VST/AU plugins |
| transformant, darvaza | Transformant, Darvaza | VST3 plugins |
| melmatcheq | MelMatchEQ | LV2 plugin whose matching happened in its window; now in the plugin |

- `new/lv2wrap.hpp` turns one C++ class into an LV2 plugin and writes its metadata.
- `new/background.hpp` gives work that is too long for one audio block to a thread of its own, always with the
  same delay. A chunk that is not ready in time is silent.
- `tools/render.c` runs a plugin with chosen settings and saves the sound. With `LIVE=1` it runs at the pace of
  a sound card; the result only stays the same if the background thread keeps up.

## Device

`DEV` is a command that runs its argument on the device (for example `ssh root@looppad`).

    DEV="ssh root@HOST" tools/push-device.sh /data/mod/lv2
    /etc/init.d/S65modhost restart; /etc/init.d/S66modui restart     # on the device, in this order
    tools/live-test.py HOST                                          # add and remove each one in mod-ui

`tools/test-device.sh` times every plugin on the device itself.

`tools/guard.c` is an allocator that faults at the exact bad memory access. `tools/test-guard.sh` runs every
plugin with it under emulation, and `tools/guard-device.sh` does so on the Pi, which also shows thread races
that emulation hides. Run both after changing a port: ordinary runs did not show any of the memory faults above.

## Fixes made to upstream code

| Port | Problem fixed |
|---|---|
| rkrlv2 | moved to upstream HEAD; out-of-bounds reads and writes, use after free, uninitialised state (13 effects), silent default settings |
| sooperlooper | crash when Undo and Reset arrive together |
| ams | FFT vocoder heap corruption; VC Panning and VC Switch produced NaN |
| infamous | Lushlife produced NaN when no pitch was found |
| beatslash | crash after a setting changed; memory leak; about 40% CPU wasted while recording |
| drowaudio reverb | read outside its delay buffers |
| TAL Reverb 2 | metadata did not match the build's units, making the EQ unstable |
| a-comp, a-exp | wrote to their meter ports in `deactivate()`; mod-host has already freed them, so removing the pedal corrupted mod-host's memory |
| JUCE plugins (TAL, drowaudio, OB-Xd, Temper, ChowTape...) | removing the last instance raced with JUCE's own message thread and corrupted mod-host's memory |
| deteriorate granulators | read outside their grains (crashed mod-host) and never freed them |
| gx_detune, gx_livelooper | read or wrote outside their buffers; a long WAV overran the looper's tape |
| gx_vibe | uninitialised filters (NaN); all instances shared one LFO |
| ratatouille | removing it while a model or IR was loading froze mod-host |
| ams FFT vocoder | planned its FFTs in the audio thread: a dropout when added, and removing it then could freeze mod-host |
| MOD pitch shifters | same freeze, right after a Fidelity change |
| bentdelay | played uninitialised memory at start |
| mod-cabsim-IR-loader | read past the end of the file name when saving; did not expand a shortened path when restoring (LoopPad's own saves do not need that) |
| ams, beatslash, envfollower | CV jacks were invisible in mod-ui |
| gxechocat, gxtubetremelo | their switches were lists without choices, which do not work in mod-ui |
| Maim | upside-down bands wrote past the end of LAME's spectrum; Opus mixed up left and right when it split packets, and Stick lost packets instead of repeating them |
| Clouds | time stretching was silent; a shift by 32 bits |
| Geometer | leftover sound at the end of some frames; random point counts were wrong |
| airwindows Console7Channel | NaN with the fader at zero |

## Pedal graphics

MOD's own artwork is not included, as its repositories state no licence or a non-commercial one. Those
plugins use upstream's graphics or a plain pedal made by `tools/basic_gui.py`.

## Licences

Each plugin keeps the licence of its authors; `bundles/<name>.lv2/LICENSE` has it in full, and a patch in
`overrides/` has the licence of the plugin it changes. Our scripts, the plain pedals in `art/` and the rest
are under the GNU GPL version 3 (`LICENSE`).

MOD's pitch shifters and MrFreeze say only "GPL" upstream, without a version, which lets anyone choose one.
They are distributed here under version 3.

The authors of The Function, The Pilgrim and Wolpertinger state no licence in their source, and neither does
DISTRHO-Ports, which publishes it. Their packages say so.

AidaDSP's sample models are left out because they may not be used commercially.
mod-cabsim-IR-loader comes without its default recording, whose maker states no licence, so it is silent until
you choose a cabinet file.
