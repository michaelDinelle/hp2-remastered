#!/bin/bash
# app.sh: puts the program into an app next to the game's folder
cd "$(dirname "$0")"; set -e
A="../Chamber of Secrets.app"; N=build/new.app; rm -rf "$N"; mkdir -p "$N/Contents/MacOS" "$N/Contents/Frameworks" "$N/Contents/Resources"
cp build/chamber "$N/Contents/MacOS/chamber"; cp -R lib/mac/SDL3.framework "$N/Contents/Frameworks/"
install_name_tool -delete_rpath "$PWD/lib/mac" -add_rpath @executable_path/../Frameworks "$N/Contents/MacOS/chamber" 2>/dev/null
cp ../game/System/Game.ico build/icon.ico; sips -s format icns -z 256 256 build/icon.ico --out "$N/Contents/Resources/icon.icns" >/dev/null 2>&1 || true
cat > "$N/Contents/Info.plist" <<'P'
<?xml version="1.0" encoding="UTF-8"?><!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>chamber</string><key>CFBundleIdentifier</key><string>local.chamber.native</string>
<key>CFBundleName</key><string>Chamber of Secrets</string><key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>0.1</string><key>CFBundleIconFile</key><string>icon</string>
<key>LSMinimumSystemVersion</key><string>27.0</string><key>NSHighResolutionCapable</key><true/>
<key>LSApplicationCategoryType</key><string>public.app-category.games</string>
</dict></plist>
P
codesign -s - --force --deep "$N" 2>/dev/null; rm -rf "$A"; mv "$N" "$A"; echo "made $A"
