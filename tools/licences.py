#!/usr/bin/env python3
"""Writes THIRD_PARTY.md: the licences of everything that is inside the programs, in full.

  python tools/licences.py           writes the file
  python tools/licences.py --check   fails when it no longer matches the dependencies
"""
import json, sys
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
    ("opusfile, in JUCE", "BSD", J + "juce_audio_formats/codecs/opus/opusfile/COPYING"),
    ("libopusenc, in JUCE", "BSD", J + "juce_audio_formats/codecs/opus/libopusenc/COPYING"),
    ("libpng, in JUCE", "libpng", J + "juce_graphics/image_formats/pnglib/LICENSE"),
    ("jpeglib, in JUCE", "Independent JPEG Group", J + "juce_graphics/image_formats/jpglib/README"),
    ("libwebp, in JUCE", "BSD", J + "juce_graphics/image_formats/libwebp/COPYING"),
    ("LunaSVG and PlutoVG, in JUCE", "MIT", J + "juce_graphics/drawables/lunasvg/LICENSE"),
    ("HarfBuzz, in JUCE", "MIT", J + "juce_graphics/fonts/harfbuzz/COPYING"),
    ("SheenBidi, in JUCE", "Apache 2.0", J + "juce_graphics/unicode/sheenbidi/LICENSE"),
]

# What JUCE.spdx.json lists: the part above that holds it, or why Houle does not contain it.
KNOWN = {"zlib": "zlib", "HarfBuzz": "HarfBuzz", "SheenBidi": "SheenBidi", "LunaSVG": "LunaSVG", "PlutoVG": "LunaSVG", "libpng": "libpng", "jpeglib": "jpeglib",
         "libwebp": "libwebp", "FLAC": "FLAC", "libogg": "Ogg", "libvorbis": "Vorbis", "Opus": "Opus", "opusfile": "opusfile", "libopusenc": "libopusenc", "VST3 SDK": "Steinberg"}
ABSENT = {"Chromium cubic_bezier": "juce_animation is not used", "Oboe": "Android", "ASIO SDK": "JUCE_ASIO is off", "LV2": "no LV2", "lilv": "no LV2", "serd": "no LV2", "sord": "no LV2",
          "sratom": "no LV2", "pslextensions": "VST2 hosts", "AAX SDK": "no AAX", "AudioUnitSDK": "no AU", "Box2D": "juce_box2d is not used", "CHOC": "juce_javascript is not used",
          "QuickJS": "juce_javascript is not used", "OpenGL registry headers": "juce_opengl is not used", "@juce-framework/webview": "no web view", "reaper-sdk": "not used",
          "Box2D testbed": "examples", "Projucer icons": "extras", "Gradle wrapper": "Android", "examples": "not built", "extras": "not built", "build-system": "not in the programs"}


def unknown():
    """What JUCE says it contains and this file does not speak of."""
    names = [p["name"] for p in json.loads((ROOT / "external/JUCE/JUCE.spdx.json").read_text(encoding="utf-8"))["packages"]]
    ours = " ".join(name for name, _, _ in PARTS)
    return [n for n in names if n != "JUCE" and not n.startswith("juce_") and n not in ABSENT and KNOWN.get(n, "?") not in ours]


def text():
    out = ["# Third-party software", "", "Written by `tools/licences.py`. What Houle contains and was not written for it.", "", "| Part | Licence |", "|---|---|"]
    out += [f"| {name} | {kind} |" for name, kind, _ in PARTS]
    out += ["", "JUCE is used under the GNU Affero General Public License, version 3, whose text is in `LICENSE`. This software is based in part on the work of the Independent JPEG Group. The complete inventory of what JUCE contains is its file `JUCE.spdx.json`."]
    for name, _, path in PARTS:
        if path:
            body = (ROOT / path).read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n").strip()
            out += ["", f"## {name}", "", "```", "\n".join(l.rstrip() for l in body.split("\n")), "```"]
    return "\n".join(out) + "\n"


if __name__ == "__main__":
    f = ROOT / "THIRD_PARTY.md"
    if unknown():
        sys.exit("not in tools/licences.py: " + ", ".join(unknown()))
    if "--check" in sys.argv:
        sys.exit(0 if f.exists() and f.read_text(encoding="utf-8") == text() else "THIRD_PARTY.md is not up to date: python tools/licences.py")
    f.write_text(text(), encoding="utf-8", newline="\n")
