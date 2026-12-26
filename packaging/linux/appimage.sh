#!/usr/bin/env bash
# Makes ctrlEDA-<version>-linux-x86_64.AppImage from the build in build/qt:
# the program, the command line tool, Qt, Open CASCADE and every library they
# need, with the libraries, examples and fonts beside the program.
# Needs qmake of the Qt used for the build on PATH (install-qt-action puts it there).
set -euo pipefail
cd "$(dirname "$0")/../.."
version=$(sed -n 's/^project(ctrlEDA VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
[ -n "$version" ] || { echo "No version in CMakeLists.txt"; exit 1; }

rm -rf AppDir appimage-out && mkdir -p AppDir/usr/bin appimage-out
cp build/qt/app/ctrlEDA build/qt/cli/ctrleda-cli AppDir/usr/bin/
# The program looks for these beside itself.
for data in libraries examples; do cmake -DFROM=$data -DTO=AppDir/usr/bin/$data -P cmake/CopyData.cmake; done
packaging/licenses.sh AppDir/usr/bin/licenses
mkdir -p AppDir/usr/bin/fonts

# ngspice for the simulation, beside the program in spice/bin (the program looks there first), with the
# libraries it needs. Without it the AppImage still works and uses an installed ngspice.
spice=()
if command -v ngspice >/dev/null 2>&1; then
  mkdir -p AppDir/usr/bin/spice/bin
  cp "$(command -v ngspice)" AppDir/usr/bin/spice/bin/ngspice
  spice=(--executable AppDir/usr/bin/spice/bin/ngspice)
else
  echo "ngspice is not installed: the AppImage goes without it"
fi

tools=$PWD/.appimage-tools
mkdir -p "$tools"
for tool in linuxdeploy-x86_64.AppImage linuxdeploy-plugin-qt-x86_64.AppImage; do
  [ -x "$tools/$tool" ] || {
    case $tool in
      linuxdeploy-x86_64.AppImage) url=https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/$tool ;;
      *) url=https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/$tool ;;
    esac
    curl -fsSL -o "$tools/$tool" "$url"
    chmod +x "$tools/$tool"
  }
done
# The runners have no FUSE: the tools unpack themselves instead.
export APPIMAGE_EXTRACT_AND_RUN=1
export PATH="$tools:$PATH"
# The offscreen platform too, so the program can be checked without a screen.
# Wayland when this Qt has it (newer Qt keeps it in a module of its own); X11 is always there.
plugins="${QT_ROOT_DIR:+$QT_ROOT_DIR/plugins}"
[ -n "$plugins" ] || plugins=$(qmake6 -query QT_INSTALL_PLUGINS 2>/dev/null || qmake -query QT_INSTALL_PLUGINS 2>/dev/null || true)
if [ -n "$plugins" ] && [ -f "$plugins/platforms/libqwayland-generic.so" ]; then
  export EXTRA_PLATFORM_PLUGINS="libqoffscreen.so;libqwayland-generic.so"
else
  echo "Qt has no Wayland platform plugin here: the AppImage runs on X11 (and XWayland)."
  export EXTRA_PLATFORM_PLUGINS="libqoffscreen.so"
fi
export EXTRA_QT_MODULES="svg"
export LDAI_OUTPUT="appimage-out/ctrlEDA-$version-linux-x86_64.AppImage"
export OUTPUT="$LDAI_OUTPUT"
"$tools/linuxdeploy-x86_64.AppImage" --appdir AppDir \
  --executable AppDir/usr/bin/ctrlEDA --executable AppDir/usr/bin/ctrleda-cli ${spice[@]+"${spice[@]}"} \
  --desktop-file packaging/linux/ctrleda.desktop \
  --icon-file packaging/ctrlEDA.png --icon-filename ctrleda \
  --plugin qt --output appimage
[ -f "$OUTPUT" ] || { echo "The AppImage was not made"; exit 1; }
echo "$OUTPUT"
