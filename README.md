<div align="center">

# Luma

**A free, open-source hybrid synthesizer**<br>
VST3 plug-in and standalone application for Windows, macOS and Linux

![Licence: AGPL v3](https://img.shields.io/badge/licence-AGPL--3.0-93a1ff?style=flat-square)
![Format: VST3 and standalone](https://img.shields.io/badge/format-VST3%20%2B%20standalone-2bc8dc?style=flat-square)
![Systems: Windows, macOS, Linux](https://img.shields.io/badge/systems-Windows%20%7C%20macOS%20%7C%20Linux-f98db4?style=flat-square)
![C++20](https://img.shields.io/badge/C%2B%2B-20-7cc576?style=flat-square)

[Features](#features) · [Install](#install) · [User guide](docs/GUIDE.md) · [Build](#build) · [Changelog](CHANGELOG.md) · [Français](README.fr.md)

<img src="docs/images/osc.png" alt="The oscillator page of Luma: three oscillators, two filters, the signal path, macros and an envelope" width="100%">

</div>

Luma mixes wavetables, samples, grains and spectral resynthesis in one instrument, and everything can be modulated by dragging. Every function is unlocked: no account, no telemetry, no network access.

## Features

| | |
|---|---|
| **Three oscillators** | Each one a wavetable, a sample, a multisample (SFZ), a cloud of grains or a spectral resynthesis, plus a sub and a noise. Up to 16 voices of unison, two warps each, FM, PM, AM and RM from any source. |
| **Wavetable editor** | Draw, move harmonics, write formulas, import audio and pictures. Up to 256 images per table. |
| **Two filters** | About a hundred types, in series or in parallel. One of them, you draw yourself. |
| **Modulation** | Four envelopes, ten LFOs (drawn, paths, chaos, sample & hold), eight macros and a matrix of 64 lines, each with its curve and a second source. |
| **Effects** | Three racks: distortion, flanger, phaser, chorus, delay, compressor, reverb, EQ, filter, convolution and more, with splitters by band or mid/side, and a direct output that bypasses them. |
| **Arpeggiator and clips** | Twelve slots each, drawn steps, a piano roll, automation, MIDI output to other tracks. |
| **MPE and tunings** | Scala files, MTS-ESP, MIDI Tuning Standard, A4 from 380 to 500 Hz. |
| **Content** | 200 presets, 80 wavetables, 30 noises, 20 impulse responses, 60 LFO shapes and 20 arpeggios, all under CC0. |

## Screenshots

| Mixer | Effects |
|:---:|:---:|
| ![Mixer: a strip for each source, filter and bus](docs/images/mix.png) | ![Effects: a rack of four modules](docs/images/fx.png) |
| **Arpeggiator** | **Clips** |
| ![Arpeggiator: its settings and its steps](docs/images/arp.png) | ![Clips: twelve slots and a piano roll](docs/images/clip.png) |
| **Matrix** | **Wavetable editor** |
| ![Matrix: a list of modulations](docs/images/matrix.png) | ![Wavetable editor: a wave, its harmonics and the images of the table](docs/images/table.png) |

## Install

> [!NOTE]
> No release is published yet. Until then, [build Luma](#build), or take the installers that each successful CI run on `main` attaches as artifacts.

Nothing is signed for now, so Windows and macOS ask for a confirmation. Files can be checked with the sums of `SHA256SUMS-*.txt`.

<details>
<summary><b>Windows 10 or later (x64)</b></summary>

Run `Luma-…-Windows.exe`. It puts the plug-in in `C:\Program Files\Common Files\VST3`. Windows may show a blue warning, since the program is not signed: *More info*, then *Run anyway*. Without the installer, open the zip and copy `Luma.vst3` to that folder.

</details>

<details>
<summary><b>macOS 11 or later (Apple Silicon and Intel)</b></summary>

Open `Luma-…-macOS.pkg`. macOS blocks it the first time, since it is not notarised: open *System Settings → Privacy & Security* and choose *Open Anyway*. The plug-in goes to `/Library/Audio/Plug-Ins/VST3`. If your music software still refuses it, run `sudo xattr -dr com.apple.quarantine /Library/Audio/Plug-Ins/VST3/Luma.vst3`.

</details>

<details>
<summary><b>Linux (x86-64, glibc 2.35 or later: Ubuntu 22.04, Debian 12, Fedora 36)</b></summary>

Extract the archive and run `./install.sh`: the plug-in goes to `~/.vst3`, the application to `~/.local/bin`. `./install.sh --remove` takes them away. Your presets are never touched.

</details>

Then ask your music software to look for new plug-ins. The [user guide](docs/GUIDE.md) starts with the first five minutes.

## Known limits

- VST3 and standalone only: no AU (so no Logic Pro), AAX, CLAP or LV2.
- It does not read the presets of other synthesizers. It does read their wavetables when these are WAV files.
- Tuning files are Scala's (`.scl` and `.kbm`), not `.tun`.
- The clip that a host records from the MIDI output depends on that host: some do not take MIDI from a plug-in.
- The granular and spectral types are the heavy ones. *Global → Oversampling* at 1x halves the cost of everything else.
- Decoding of MP3 is for import only, and compressed files are converted when they are loaded.

## Build

You need CMake 3.24, Ninja, Python 3.9 and a C++20 compiler (GCC 11, Clang 14, Visual Studio 2022 or Xcode 14 at least). On Linux, JUCE also needs the packages listed in `external/JUCE/docs/Linux Dependencies.md`.

```sh
git clone --recursive https://github.com/cryptinq/luma.git
cd luma
cmake -S . -B build -G Ninja
cmake --build build
python tools/verify.py --quick
```

The results are in `build/Luma_artefacts/Release`.

| Where | What |
|---|---|
| `src/core`, `src/engine`, `src/params` | The sound, in plain C++, without JUCE |
| `src/state`, `src/plugin`, `src/ui` | Files, plug-in, interface |
| `tests`, `tools/verify.py` | Each requirement has its measure and its threshold |
| `tools/render` | Plays a preset to a WAV file, without any host |
| `tools/shot` | Draws the interface to a picture |
| `tools/package.py` | Makes the installers for the current system |

## Licence

The program is free software, under the [GNU Affero General Public License, version 3](LICENSE). Its content (presets, wavetables, noises, impulse responses, shapes) is in the public domain under [CC0](tools/factory/LICENSE.txt): what you make with it is yours. The parts written by others are listed with their licences in [THIRD_PARTY.md](THIRD_PARTY.md).

VST is a registered trademark of Steinberg Media Technologies GmbH.
