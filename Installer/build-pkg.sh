#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Leviathan Audio
#
# Builds the macOS installer: one .pkg with three optional components (AU, VST3, standalone app).
#
#   Installer/build-pkg.sh [artefacts-dir] [output-dir]
#
# The pages it shows are in Installer/resources. LICENSE.txt there has the words of the repository's LICENSE
# with each paragraph on one line, because the Installer wraps text itself (`ctest` checks the two agree).
#
# Unsigned by default. Signing and notarization switch on when these are set in the environment:
#   DEVELOPER_ID_APPLICATION   "Developer ID Application: Name (TEAMID)"  signs the three bundles
#   DEVELOPER_ID_INSTALLER     "Developer ID Installer: Name (TEAMID)"    signs the .pkg
#   NOTARY_KEY_FILE, NOTARY_KEY_ID, NOTARY_ISSUER_ID   App Store Connect API key; notarizes and staples
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
repo="$(dirname "$here")"
artefacts="${1:-$repo/build/Leviathan_artefacts/Release}"
out="${2:-$repo/build/installer}"
id="com.leviathanaudio.leviathan"

# The one version number lives in CMakeLists.txt.
version="$(sed -nE 's/^project\(Leviathan VERSION ([0-9]+(\.[0-9]+)*).*/\1/p' "$repo/CMakeLists.txt")"
[ -n "$version" ] || { echo "could not read the version from CMakeLists.txt" >&2; exit 1; }

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$out" "$work/packages"

# component <key> <bundle path> <install location> [scripts dir]
component() {
    local key="$1" bundle="$2" location="$3" scripts="${4:-}"
    [ -d "$bundle" ] || { echo "missing $bundle (build the plug-in first)" >&2; exit 1; }

    local root="$work/root-$key"
    mkdir -p "$root"
    ditto "$bundle" "$root/$(basename "$bundle")"

    if [ -n "${DEVELOPER_ID_APPLICATION:-}" ]; then
        local sign=(codesign --force --timestamp --options runtime --sign "$DEVELOPER_ID_APPLICATION")
        [ "$key" = app ] && sign+=(--entitlements "$here/standalone.entitlements")
        "${sign[@]}" "$root/$(basename "$bundle")"
    fi

    # Without this, Installer "relocates": it updates any other copy of the bundle it finds on the
    # disk (a build folder, say) instead of installing to the location below.
    local plist="$work/$key.plist" i=0
    pkgbuild --analyze --root "$root" "$plist" >/dev/null
    while /usr/libexec/PlistBuddy -c "Print :$i" "$plist" >/dev/null 2>&1; do
        /usr/libexec/PlistBuddy -c "Set :$i:BundleIsRelocatable false" "$plist" 2>/dev/null \
            || /usr/libexec/PlistBuddy -c "Add :$i:BundleIsRelocatable bool false" "$plist"   # plug-in bundles come without the key
        i=$((i + 1))
    done

    local args=(--root "$root" --component-plist "$plist" --install-location "$location"
                --identifier "$id.$key" --version "$version")
    [ -n "$scripts" ] && args+=(--scripts "$scripts")
    pkgbuild "${args[@]}" "$work/packages/Leviathan-$key.pkg"
}

component au   "$artefacts/AU/Leviathan.component"   /Library/Audio/Plug-Ins/Components "$here/scripts-au"
component vst3 "$artefacts/VST3/Leviathan.vst3"      /Library/Audio/Plug-Ins/VST3
component app  "$artefacts/Standalone/Leviathan.app" /Applications

sed "s/@VERSION@/$version/g" "$here/distribution.xml" > "$work/distribution.xml"

name="Leviathan-$version-macOS"
[ -n "${DEVELOPER_ID_INSTALLER:-}" ] || name="$name-unsigned"
pkg="$out/$name.pkg"

args=(--distribution "$work/distribution.xml" --package-path "$work/packages" --resources "$here/resources")
[ -n "${DEVELOPER_ID_INSTALLER:-}" ] && args+=(--sign "$DEVELOPER_ID_INSTALLER" --timestamp)
productbuild "${args[@]}" "$pkg"

if [ -n "${NOTARY_KEY_FILE:-}" ]; then
    xcrun notarytool submit "$pkg" --key "$NOTARY_KEY_FILE" --key-id "$NOTARY_KEY_ID" --issuer "$NOTARY_ISSUER_ID" --wait
    xcrun stapler staple "$pkg"
fi

echo "$pkg"
