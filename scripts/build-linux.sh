#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
[[ $(uname -s) == Linux ]] || { echo 'Run this script on Linux.' >&2; exit 1; }
version=$(python3 -c 'import json; print(json.load(open("buildspec.json"))["version"])')
arch=$(uname -m)
build_dir="build_linux_${arch}_v${version}"
package="dist/recording-folder-dock-${version}-linux-${arch}"
[[ ! -e "$package.tar.gz" && ! -e "$package" ]] || { echo "Package already exists: $package" >&2; exit 1; }
cmake -S . -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_TESTING=ON
cmake --build "$build_dir" --parallel 2
ctest --test-dir "$build_dir" --output-on-failure
plugin="$build_dir/recording-folder-dock.so"
install -Dm755 "$plugin" "$package/recording-folder-dock/recording-folder-dock.so"
helper="$build_dir/rfd-filesystem-helper"
install -Dm755 "$helper" "$package/recording-folder-dock/rfd-filesystem-helper"
mkdir -p "$package/recording-folder-dock/data"
# Keep all runtime catalogs/assets, without shipping catalog tooling or its caches.
tar --exclude='*.py' --exclude=README.md --exclude=__pycache__ -cf - -C data . |
    tar -xf - -C "$package/recording-folder-dock/data"
cp scripts/install-linux.sh LICENSE "$package/"
cat > "$package/INSTALL.txt" <<'EOF'
Recording Folder Dock for native Linux

1. Close OBS and extract this archive.
2. Run: bash install-linux.sh
3. Start OBS and enable Docks > Recording Folder.

Requires OBS 33 or newer. Installs to $XDG_DATA_HOME/obs-studio/plugins
(default: ~/.local/share/obs-studio/plugins).

Built with Ubuntu 24.04 / OBS Project PPA SDK dependencies.
Runtime-tested with OBS 33.0.3 on Ubuntu 26.04; installed OBS 33+ is required.
Other distributions should build from source or use OBS Flatpak.
BUILD-INFO.txt records the exact build dependencies.

Help: https://github.com/technicallyalex/recording-folder-dock
EOF
{
    echo "Recording Folder Dock $version / Linux $arch"
    cat /etc/os-release
    echo 'Source revision:'
    git rev-parse HEAD
    echo 'Source/build modifications relative to that revision:'
    git status --porcelain --untracked-files=normal -- buildspec.json CMakeLists.txt CMakePresets.json cmake src data scripts
    echo 'Compiler and build tools:'
    compiler=$(python3 -c 'import pathlib,sys; print(next(line.split("=",1)[1] for line in pathlib.Path(sys.argv[1]).read_text().splitlines() if line.startswith("CMAKE_CXX_COMPILER:FILEPATH=")))' "$build_dir/CMakeCache.txt")
    "$compiler" --version
    cmake --version
    ninja --version
    echo 'Installed package inventory (not a distribution snapshot lock):'
    if command -v dpkg-query >/dev/null; then
        dpkg-query -W -f='${binary:Package}=${Version}\n' | LC_ALL=C sort
    elif command -v rpm >/dev/null; then
        rpm -qa --qf '%{NAME}=%{VERSION}-%{RELEASE}.%{ARCH}\n' | LC_ALL=C sort
    fi
    echo 'Build-time OBS and Qt versions:'
    pkg-config --modversion libobs Qt6Core
    echo 'Required shared libraries:'
    ldd "$plugin"
    ldd "$helper"
} > "$package/BUILD-INFO.txt"
if { ldd "$plugin"; ldd "$helper"; } | grep -q 'not found'; then
    echo 'Unresolved plugin dependencies.' >&2
    exit 1
fi
tar -czf "$package.tar.gz" -C "$package" .
echo "Package ready: $package.tar.gz"
