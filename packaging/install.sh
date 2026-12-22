#!/bin/sh
# Installs @NAME@ for this user: the plug-in in ~/.vst3, the application in ~/.local.
# ./install.sh --remove takes them away. Your presets, in ~/.local/share/@ID@, are never touched.
set -e
here=$(cd "$(dirname "$0")" && pwd)
plugins="${VST3_DIR:-$HOME/.vst3}"
prefix="${PREFIX:-$HOME/.local}"
rm -rf "$plugins/@NAME@.vst3"
rm -f "$prefix/bin/@ID@" "$prefix/share/applications/@ID@.desktop"
if [ "$1" = "--remove" ]; then
    echo "@NAME@ is removed. Your presets are still in ${XDG_DATA_HOME:-$HOME/.local/share}/@ID@."
    exit 0
fi
mkdir -p "$plugins" "$prefix/bin" "$prefix/share/applications"
cp -r "$here/@NAME@.vst3" "$plugins/"
install -m 755 "$here/@NAME@" "$prefix/bin/@ID@"
printf '[Desktop Entry]\nType=Application\nName=@NAME@\nComment=Software synthesizer\nExec="%s"\nCategories=AudioVideo;Audio;Midi;\n' "$prefix/bin/@ID@" > "$prefix/share/applications/@ID@.desktop"
echo "Installed: $plugins/@NAME@.vst3 and $prefix/bin/@ID@"
echo "Ask your music software to look for new plug-ins."
