#!/usr/bin/env bash
# Makes ctrlBOARD-<version>-macos.dmg from the bundle in build/qt/app: Qt and
# Open CASCADE (from Homebrew) go into the bundle, with the command line tool,
# the libraries, examples and the icon. Signed only ad hoc (no Apple ID):
# the first start needs right click → Open.
set -euo pipefail
cd "$(dirname "$0")/../.."
version=$(sed -n 's/^project(ctrlBOARD VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
[ -n "$version" ] || { echo "No version in CMakeLists.txt"; exit 1; }
arch=$(uname -m)

rm -rf dmg-out && mkdir -p dmg-out/stage
app=dmg-out/stage/ctrlBOARD.app
cp -R build/qt/app/ctrlBOARD.app "$app"
cp build/qt/cli/ctrlboard-cli "$app/Contents/MacOS/"
# The build copies libraries and examples beside the program already; again in case.
cp -R libraries examples "$app/Contents/MacOS/"
packaging/licenses.sh "$app/Contents/Resources/licenses"
mkdir -p "$app/Contents/MacOS/fonts"

# The icon.
iconset=dmg-out/ctrlBOARD.iconset
mkdir -p "$iconset"
# Only the sizes an iconset may hold: newer iconutil refuses the set when it finds any other file.
for size in 16 32 128 256 512; do
  sips -s format png -z $size $size packaging/ctrlBOARD-1024.png --out "$iconset/icon_${size}x${size}.png" >/dev/null
  double=$((size * 2))
  sips -s format png -z $double $double packaging/ctrlBOARD-1024.png --out "$iconset/icon_${size}x${size}@2x.png" >/dev/null
done
# Packed here: the iconutil of newer macOS refuses sets it took before ("Failed to generate ICNS").
python3 packaging/macos/icns.py "$iconset" "$app/Contents/Resources/ctrlBOARD.icns"
plist="$app/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Delete :CFBundleIconFile" "$plist" 2>/dev/null || true
/usr/libexec/PlistBuddy -c "Add :CFBundleIconFile string ctrlBOARD.icns" "$plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleIdentifier com.ctrl32.ctrlboard" "$plist" 2>/dev/null ||
  /usr/libexec/PlistBuddy -c "Add :CFBundleIdentifier string com.ctrl32.ctrlboard" "$plist"
for key in CFBundleShortVersionString CFBundleVersion; do
  /usr/libexec/PlistBuddy -c "Set :$key $version" "$plist" 2>/dev/null ||
    /usr/libexec/PlistBuddy -c "Add :$key string $version" "$plist"
done
/usr/libexec/PlistBuddy -c "Add :NSHighResolutionCapable bool true" "$plist" 2>/dev/null || true

# Qt and everything else from outside the system into the bundle.
macdeployqt "$app" -executable="$app/Contents/MacOS/ctrlboard-cli" -always-overwrite
# macdeployqt leaves out libraries that only another library asks for (brotli's common part, in 0.6.0): each one
# still named outside the bundle is copied in and named inside it, until none is left.
frameworks="$app/Contents/Frameworks"
outside='^[[:space:]]+(/opt/homebrew|/usr/local|'"$HOME"')'
binaries() { find "$app/Contents" -type f \( -perm -u+x -o -name '*.dylib' \) ! -path '*/libraries/*' ! -path '*/examples/*'; }
for round in 1 2 3 4 5 6 7 8; do
  again=no
  while IFS= read -r binary; do
    named=$(otool -L "$binary" 2>/dev/null | grep -E "$outside" | awk '{print $1}' | sort -u || true)
    [ -n "$named" ] || continue
    chmod u+w "$binary"
    while IFS= read -r library; do
      name=$(basename "$library")
      if [ ! -e "$frameworks/$name" ]; then
        cp -L "$library" "$frameworks/$name"
        chmod u+w "$frameworks/$name"
      fi
      if [ "$(basename "$binary")" = "$name" ]; then
        install_name_tool -id "@executable_path/../Frameworks/$name" "$binary"
      fi
      install_name_tool -change "$library" "@executable_path/../Frameworks/$name" "$binary"
    done <<< "$named"
    again=yes
  done < <(binaries)
  [ "$again" = yes ] || break
done
# Nothing may still point outside the bundle (Homebrew, the Qt of the build).
leftover=$(find "$app/Contents" -type f \( -perm -u+x -o -name '*.dylib' \) -print0 |
  xargs -0 otool -L 2>/dev/null | grep -E '^\s+(/opt/homebrew|/usr/local|'"$HOME"')' | sort -u || true)
if [ -n "$leftover" ]; then
  echo "Libraries outside the bundle:"; echo "$leftover"; exit 1
fi
codesign --force --deep --sign - "$app"

ln -s /Applications dmg-out/stage/Applications
out="dmg-out/ctrlBOARD-$version-macos-$arch.dmg"
hdiutil create -volname "ctrlBOARD $version" -srcfolder dmg-out/stage -ov -format UDZO "$out"
rm -rf dmg-out/stage "$iconset"
echo "$out"
