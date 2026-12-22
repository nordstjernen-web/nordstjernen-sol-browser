#!/usr/bin/env bash
# Sign a staged Nordstjernen.app for the Mac App Store and wrap it in a .pkg.
#
#   sign-macos-app-store.sh APP PKG
#
# MACOS_STORE_SIGN_IDENTITY       "Apple Distribution: NAME (TEAMID)"
# MACOS_STORE_INSTALLER_IDENTITY  "3rd Party Mac Developer Installer: NAME (TEAMID)"
# MACOS_STORE_PROFILE             path of the Mac App Store .provisionprofile
#
# With none of them the app is signed ad-hoc and no .pkg is made: the App
# Sandbox still applies, so the result is good for testing on this Mac.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
APP=$1
PKG=$2
IDENTITY=${MACOS_STORE_SIGN_IDENTITY:--}
INSTALLER=${MACOS_STORE_INSTALLER_IDENTITY:-}
PROFILE=${MACOS_STORE_PROFILE:-}
HELPER_ENTITLEMENTS="$ROOT/packaging/macos/entitlements-app-store-helper.plist"

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
APP_ENTITLEMENTS="$WORK/entitlements.plist"
cp "$ROOT/packaging/macos/entitlements-app-store.plist" "$APP_ENTITLEMENTS"

if [ "$IDENTITY" != "-" ]; then
    if [ -z "$INSTALLER" ] || [ ! -f "$PROFILE" ]; then
        echo "sign-macos-app-store.sh: a store signature also needs MACOS_STORE_INSTALLER_IDENTITY and MACOS_STORE_PROFILE" >&2
        exit 1
    fi
    security cms -D -i "$PROFILE" > "$WORK/profile.plist"
    team=$(/usr/libexec/PlistBuddy -c "Print :TeamIdentifier:0" "$WORK/profile.plist")
    bundle_id=$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$APP/Contents/Info.plist")
    app_id=$(/usr/libexec/PlistBuddy \
        -c "Print :Entitlements:com.apple.application-identifier" "$WORK/profile.plist")
    if [ "${app_id#*.}" != "$bundle_id" ]; then
        echo "sign-macos-app-store.sh: the profile is for $app_id, not $bundle_id" >&2
        exit 1
    fi
    /usr/libexec/PlistBuddy \
        -c "Add :com.apple.application-identifier string $app_id" \
        -c "Add :com.apple.developer.team-identifier string $team" "$APP_ENTITLEMENTS"
    cp "$PROFILE" "$APP/Contents/embedded.provisionprofile"
fi

chmod -R u+w,a+rX "$APP"
xattr -cr "$APP"

while IFS= read -r -d '' lib; do
    codesign --force --sign "$IDENTITY" "$lib"
done < <(find "$APP/Contents" -type f \( -name '*.dylib' -o -name '*.so' \) -print0)
for helper in nordstjernen-renderer nordstjernen-audio; do
    [ -f "$APP/Contents/MacOS/$helper" ] || continue
    codesign --force --sign "$IDENTITY" --entitlements "$HELPER_ENTITLEMENTS" \
        --identifier "org.nordstjernen.Nordstjernen.${helper#nordstjernen-}" \
        "$APP/Contents/MacOS/$helper"
done
codesign --force --sign "$IDENTITY" --entitlements "$APP_ENTITLEMENTS" "$APP"
codesign --verify --deep --strict --verbose=2 "$APP"

if [ "$IDENTITY" = "-" ]; then
    echo "Built: $APP (ad-hoc signed, App Sandbox on; no .pkg without a store identity)"
    exit 0
fi

rm -f "$PKG"
productbuild --component "$APP" /Applications --sign "$INSTALLER" "$PKG"
pkgutil --check-signature "$PKG"
echo "Built: $PKG ($(du -h "$PKG" | cut -f1))"
