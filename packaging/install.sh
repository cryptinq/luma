#!/bin/sh
# Installs Houle for this user: the plug-in in ~/.vst3, the application in ~/.local.
# ./install.sh --remove takes them away. Your presets, in ~/.local/share/houle, are never touched.
set -e
here=$(cd "$(dirname "$0")" && pwd)
plugins="${VST3_DIR:-$HOME/.vst3}"
prefix="${PREFIX:-$HOME/.local}"
rm -rf "$plugins/Houle.vst3"
rm -f "$prefix/bin/houle" "$prefix/share/applications/houle.desktop"
if [ "$1" = "--remove" ]; then
    echo "Houle is removed. Your presets are still in ${XDG_DATA_HOME:-$HOME/.local/share}/houle."
    exit 0
fi
mkdir -p "$plugins" "$prefix/bin" "$prefix/share/applications"
cp -r "$here/Houle.vst3" "$plugins/"
install -m 755 "$here/Houle" "$prefix/bin/houle"
printf '[Desktop Entry]\nType=Application\nName=Houle\nComment=Software synthesizer\nExec="%s"\nCategories=AudioVideo;Audio;Midi;\n' "$prefix/bin/houle" > "$prefix/share/applications/houle.desktop"
echo "Installed: $plugins/Houle.vst3 and $prefix/bin/houle"
echo "Ask your music software to look for new plug-ins."
