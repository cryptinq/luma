# Houle

[Français](README.fr.md)

A free, open-source hybrid synthesizer: a VST3 plug-in and a standalone application for Windows, macOS and Linux. Every function is unlocked. No account, no telemetry, no network access.

![The oscillator page](docs/images/osc.png)

## What it does

- **Three oscillators**, each a wavetable, a sample, a multisample (SFZ), a cloud of grains or a spectral resynthesis, plus a sub and a noise. Unison up to 16 voices, two warps each, with FM, PM, AM and RM from any source.
- **A wavetable editor**: draw, harmonics, formulas, import of audio and pictures, up to 256 images.
- **Two filters** out of about a hundred types, in series or in parallel, one of which you draw yourself.
- **Modulation by dragging**: four envelopes, ten LFOs (drawn, paths, chaos, sample & hold), eight macros, 64 lines in the matrix, each with its curve and a second source.
- **Three effect racks**, with splitters by band or mid/side, and an optional direct output that bypasses them.
- **An arpeggiator and clips**: twelve slots each, a piano roll, automation, MIDI output to other tracks.
- **MPE and tunings**: Scala files, MTS-ESP, MIDI Tuning Standard, A4 from 380 to 500 Hz.
- **Content**: 200 presets, 80 wavetables, 30 noises, 20 impulse responses, 60 LFO shapes and 20 arpeggios, all released under CC0.

| | |
|---|---|
| ![Mixer](docs/images/mix.png) | ![Effects](docs/images/fx.png) |
| ![Arpeggiator](docs/images/arp.png) | ![Clips](docs/images/clip.png) |
| ![Matrix](docs/images/matrix.png) | ![Wavetable editor](docs/images/table.png) |

The [user guide](docs/GUIDE.md) says how to use it in a few minutes. Changes are in the [changelog](CHANGELOG.md).

## Install

Files are checked with the sums of `SHA256SUMS-*.txt`. Nothing is signed for now.

**Windows 10 or later (x64).** Run `Houle-…-Windows.exe`. It puts the plug-in in `C:\Program Files\Common Files\VST3`. Windows may show a blue warning, since the program is not signed: *More info*, then *Run anyway*. Without the installer, open the zip and copy `Houle.vst3` to that folder.

**macOS 11 or later (Apple Silicon and Intel).** Open `Houle-…-macOS.pkg`. macOS blocks it the first time, since it is not notarised: open *System Settings → Privacy & Security* and choose *Open Anyway*. The plug-in goes to `/Library/Audio/Plug-Ins/VST3`. If your music software still refuses it, run `sudo xattr -dr com.apple.quarantine /Library/Audio/Plug-Ins/VST3/Houle.vst3`.

**Linux (x86-64, glibc 2.35 or later: Ubuntu 22.04, Debian 12, Fedora 36).** Extract the archive and run `./install.sh`: the plug-in goes to `~/.vst3`, the application to `~/.local/bin`. `./install.sh --remove` takes them away. Your presets are never touched.

Then ask your music software to look for new plug-ins.

## Known limits

- VST3 and standalone only: no AU (so no Logic Pro), AAX, CLAP or LV2.
- It does not read the presets of other synthesizers. It does read their wavetables when these are WAV files.
- Tuning files are Scala's (`.scl` and `.kbm`), not `.tun`.
- The clip that a host records from the MIDI output depends on that host: some do not take MIDI from a plug-in.
- The granular and spectral types are the heavy ones. *GLOBAL → Oversampling* at 1x halves the cost of everything else.
- Decoding of MP3 is for import only, and compressed files are converted when they are loaded.

## Build

You need CMake 3.24, Ninja, Python 3.9 and a C++20 compiler (GCC 11, Clang 14, Visual Studio 2022 or Xcode 14 at least). On Linux, JUCE also needs the packages listed in `external/JUCE/docs/Linux Dependencies.md`.

```
git clone --recursive <this repository>
cmake -S . -B build -G Ninja
cmake --build build
python tools/verify.py --quick
```

The results are in `build/Houle_artefacts/Release`. `python tools/package.py` makes the installers for the current system. `tools/render` plays a preset to a WAV file without any host, `tools/shot` draws the interface to a picture.

- `src/core`, `src/engine`, `src/params`: the sound, in plain C++, without JUCE.
- `src/state`, `src/plugin`, `src/ui`: files, plug-in, interface.
- `tests`, `tools/verify.py`: each requirement has its measure and its threshold.

## Licence

The program is free software, under the [GNU Affero General Public License, version 3](LICENSE). Its content (presets, wavetables, noises, impulse responses, shapes) is in the public domain under [CC0](tools/factory/LICENSE.txt): what you make with it is yours. The parts written by others are listed with their licences in [THIRD_PARTY.md](THIRD_PARTY.md).

VST is a registered trademark of Steinberg Media Technologies GmbH.
