#!/bin/bash
# Removes everything the Leviathan installer put on this Mac. Double-click to run.
set -u
echo "This removes the Leviathan Audio Unit, VST3 and standalone app. Your presets inside DAW projects are not touched."
read -r -p "Continue? [y/N] " answer
[ "$answer" = y ] || [ "$answer" = Y ] || exit 0

sudo rm -rf "/Library/Audio/Plug-Ins/Components/Leviathan.component" \
            "/Library/Audio/Plug-Ins/VST3/Leviathan.vst3" \
            "/Applications/Leviathan.app"
for part in au vst3 app; do
    sudo pkgutil --forget "com.leviathanaudio.leviathan.$part" >/dev/null 2>&1
done
killall -9 AudioComponentRegistrar 2>/dev/null
echo "Leviathan removed."
