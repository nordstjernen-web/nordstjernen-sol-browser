#!/usr/bin/env bash
# Sign a staged App Store build through Apple's cloud signing and make its .pkg.
#
#   export-macos-app-store.sh [--upload] APP OUTDIR
#
# APP is what "pack-macos.sh --app-store" staged, signed ad-hoc. Xcode swaps
# that signature for the team's cloud-managed distribution certificate and
# keeps the entitlements. --upload sends the .pkg to App Store Connect, which
# makes it a build there and submits nothing for review.
#
# APPSTORE_API_KEY_PATH, APPSTORE_API_KEY_ID, APPSTORE_API_ISSUER_ID: an App
# Store Connect API key with the Admin role. MACOS_TEAM_ID: the team.
set -euo pipefail

UPLOAD=0
if [ "${1:-}" = "--upload" ]; then UPLOAD=1; shift; fi
APP=$1
OUT=$2
: "${APPSTORE_API_KEY_PATH:?}" "${APPSTORE_API_KEY_ID:?}" "${APPSTORE_API_ISSUER_ID:?}" "${MACOS_TEAM_ID:?}"

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
ARCHIVE="$WORK/Nordstjernen.xcarchive"
mkdir -p "$ARCHIVE/Products/Applications" "$OUT"
ditto "$APP" "$ARCHIVE/Products/Applications/Nordstjernen.app"

app_value() { /usr/libexec/PlistBuddy -c "Print :$1" "$APP/Contents/Info.plist"; }
BUNDLE_ID=$(app_value CFBundleIdentifier)
/usr/libexec/PlistBuddy \
    -c "Add :ArchiveVersion integer 2" \
    -c "Add :CreationDate date $(date)" \
    -c "Add :Name string Nordstjernen" \
    -c "Add :SchemeName string Nordstjernen" \
    -c "Add :ApplicationProperties:ApplicationPath string Applications/Nordstjernen.app" \
    -c "Add :ApplicationProperties:Architectures array" \
    -c "Add :ApplicationProperties:Architectures:0 string $(uname -m)" \
    -c "Add :ApplicationProperties:CFBundleIdentifier string $BUNDLE_ID" \
    -c "Add :ApplicationProperties:CFBundleShortVersionString string $(app_value CFBundleShortVersionString)" \
    -c "Add :ApplicationProperties:CFBundleVersion string $(app_value CFBundleVersion)" \
    -c "Add :ApplicationProperties:SigningIdentity string -" \
    -c "Add :ApplicationProperties:Team string $MACOS_TEAM_ID" \
    "$ARCHIVE/Info.plist" > /dev/null

/usr/libexec/PlistBuddy \
    -c "Add :method string app-store-connect" \
    -c "Add :destination string export" \
    -c "Add :signingStyle string automatic" \
    -c "Add :teamID string $MACOS_TEAM_ID" \
    -c "Add :uploadSymbols bool false" \
    -c "Add :manageAppVersionAndBuildNumber bool false" \
    "$WORK/options.plist" > /dev/null

xcodebuild -exportArchive -archivePath "$ARCHIVE" -exportPath "$WORK/export" \
    -exportOptionsPlist "$WORK/options.plist" -allowProvisioningUpdates \
    -authenticationKeyPath "$APPSTORE_API_KEY_PATH" \
    -authenticationKeyID "$APPSTORE_API_KEY_ID" \
    -authenticationKeyIssuerID "$APPSTORE_API_ISSUER_ID"

PKG="$OUT/nordstjernen-$(app_value CFBundleShortVersionString)-$(app_value CFBundleVersion)-app-store.pkg"
cp "$WORK"/export/*.pkg "$PKG"
pkgutil --check-signature "$PKG"
pkgutil --expand-full "$PKG" "$WORK/expanded"
SIGNED=$(find "$WORK/expanded" -name Nordstjernen.app -type d | head -1)
codesign --verify --deep --strict "$SIGNED"
for code in "$SIGNED" "$SIGNED"/Contents/MacOS/nordstjernen-*; do
    echo "--- $(basename "$code")"
    codesign -d --entitlements - --xml "$code" 2>/dev/null | plutil -p - | tee "$WORK/entitlements.txt"
    if ! grep -q '"com.apple.security.app-sandbox" => \(true\|1\)' "$WORK/entitlements.txt"; then
        echo "export-macos-app-store.sh: $(basename "$code") lost its App Sandbox entitlement" >&2
        exit 1
    fi
done

export API_PRIVATE_KEYS_DIR="$WORK/keys"
mkdir -p "$API_PRIVATE_KEYS_DIR"
cp "$APPSTORE_API_KEY_PATH" "$API_PRIVATE_KEYS_DIR/AuthKey_$APPSTORE_API_KEY_ID.p8"
xcrun altool --validate-app -f "$PKG" -t macos \
    --apiKey "$APPSTORE_API_KEY_ID" --apiIssuer "$APPSTORE_API_ISSUER_ID"
if [ "$UPLOAD" = 1 ]; then
    xcrun altool --upload-app -f "$PKG" -t macos \
        --apiKey "$APPSTORE_API_KEY_ID" --apiIssuer "$APPSTORE_API_ISSUER_ID"
fi
