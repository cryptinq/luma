#!/usr/bin/env python3
"""Writes THIRD_PARTY.md: the licences of everything that is inside the programs, in full.

  python tools/licences.py           writes the file
  python tools/licences.py --check   fails when it no longer matches the dependencies
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
J = "external/JUCE/modules/"
PARTS = [
    ("JUCE 9.0.7", "AGPLv3", None),
    ("Steinberg VST 3 SDK", "MIT", J + "juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt"),
    ("pffft", "BSD type", "external/pffft/LICENSE.txt"),
    ("Signalsmith Stretch", "MIT", "external/signalsmith-stretch/LICENSE.txt"),
    ("Surge tuning-library", "MIT", "external/tuning-library/LICENSE.md"),
    ("MTS-ESP client", "0BSD", "external/MTS-ESP/LICENSE"),
    ("B612 and B612 Mono fonts", "SIL Open Font License", "assets/fonts/OFL.txt"),
    ("zlib, in JUCE", "zlib", J + "juce_core/zip/zlib/LICENSE"),
    ("FLAC, in JUCE", "BSD", J + "juce_audio_formats/codecs/flac/Flac Licence.txt"),
    ("Ogg, in JUCE", "BSD", J + "juce_audio_formats/codecs/ogg/COPYING"),
    ("Vorbis, in JUCE", "BSD", J + "juce_audio_formats/codecs/vorbis/COPYING"),
    ("Opus, in JUCE", "BSD", J + "juce_audio_formats/codecs/opus/opus/COPYING"),
    ("libpng, in JUCE", "libpng", J + "juce_graphics/image_formats/pnglib/LICENSE"),
    ("libwebp, in JUCE", "BSD", J + "juce_graphics/image_formats/libwebp/COPYING"),
    ("LunaSVG and PlutoVG, in JUCE", "MIT", J + "juce_graphics/drawables/lunasvg/LICENSE"),
    ("HarfBuzz, in JUCE", "MIT", J + "juce_graphics/fonts/harfbuzz/COPYING"),
    ("SheenBidi, in JUCE", "Apache 2.0", J + "juce_graphics/unicode/sheenbidi/LICENSE"),
]


def text():
    out = ["# Third-party software", "", "Written by `tools/licences.py`. What Houle contains and was not written for it.", "", "| Part | Licence |", "|---|---|"]
    out += [f"| {name} | {kind} |" for name, kind, _ in PARTS]
    out += ["", "JUCE is used under the GNU Affero General Public License, version 3, whose text is in `LICENSE`. The complete inventory of what JUCE contains is its file `JUCE.spdx.json`."]
    for name, _, path in PARTS:
        if path:
            body = (ROOT / path).read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n").strip()
            out += ["", f"## {name}", "", "```", "\n".join(l.rstrip() for l in body.split("\n")), "```"]
    return "\n".join(out) + "\n"


if __name__ == "__main__":
    f = ROOT / "THIRD_PARTY.md"
    if "--check" in sys.argv:
        sys.exit(0 if f.exists() and f.read_text(encoding="utf-8") == text() else "THIRD_PARTY.md is not up to date: python tools/licences.py")
    f.write_text(text(), encoding="utf-8", newline="\n")
