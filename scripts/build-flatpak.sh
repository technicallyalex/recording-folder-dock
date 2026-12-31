#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
# Archive exactly one revision, and refuse to silently omit source/build edits.
source_revision=$(git rev-parse HEAD)
source_paths=(buildspec.json CMakeLists.txt CMakePresets.json cmake src data scripts tests)
if ! git diff --quiet "$source_revision" -- "${source_paths[@]}" ||
    [[ -n $(git ls-files --others --exclude-standard -- "${source_paths[@]}") ]]; then
    echo 'Commit source and build-script changes before building the Flatpak archive.' >&2
    exit 1
fi
version=$(git show "$source_revision:buildspec.json" | python3 -c 'import json, sys; print(json.load(sys.stdin)["version"])')
arch=$(uname -m)
package="dist/recording-folder-dock-${version}-flatpak-${arch}.flatpak"
[[ ! -e "$package" ]] || { echo "Package already exists: $package" >&2; exit 1; }
mkdir -p dist
# A fresh root prevents archived source, build output or OSTree refs overlaying a prior run.
work_dir=$(mktemp -d "$PWD/build_flatpak_v${version}.XXXXXXXX")
source_dir="$work_dir/source"
mkdir "$source_dir"
flatpak remote-add --user --if-not-exists flathub https://flathub.org/repo/flathub.flatpakrepo
obs_ref="${RFD_FLATPAK_OBS_REF:-app/com.obsproject.Studio/$arch/stable}"
obs_branch="${obs_ref#app/com.obsproject.Studio/$arch/}"
[[ "$obs_ref" == "app/com.obsproject.Studio/$arch/"* && -n "$obs_branch" && "$obs_branch" != */* ]] || {
    echo "Expected an OBS application ref for $arch: app/com.obsproject.Studio/$arch/<branch>" >&2
    exit 1
}
export RFD_FLATPAK_OBS_REF="$obs_ref"
flatpak install --user --noninteractive --include-sdk flathub "$obs_ref"
if [[ -n ${RFD_FLATPAK_OBS_COMMIT:-} ]]; then
    flatpak update --user --noninteractive --commit="$RFD_FLATPAK_OBS_COMMIT" "$obs_ref"
fi
obs_version=$(flatpak run --command=obs "$obs_ref" --version)
[[ $obs_version =~ ([0-9]+)\. ]] && (( BASH_REMATCH[1] >= 33 )) || { echo 'OBS Flatpak 33 or newer is required.' >&2; exit 1; }
metadata="$work_dir/obs-metadata.ini"
flatpak info --user --show-metadata "$obs_ref" > "$metadata"
mapfile -t refs < <(python3 - "$metadata" <<'PY'
import configparser, sys
c = configparser.ConfigParser(interpolation=None)
c.read(sys.argv[1])
for key in ('runtime', 'sdk'):
    print(c['Application'][key])
PY
)
runtime_ref="runtime/${refs[0]}"
sdk_ref="runtime/${refs[1]}"
flatpak install --user --noninteractive flathub "$runtime_ref" "$sdk_ref"
for kind in RUNTIME SDK; do
    ref_var="${kind,,}_ref"
    commit_var="RFD_FLATPAK_${kind}_COMMIT"
    if [[ -n ${!commit_var:-} ]]; then
        flatpak update --user --noninteractive --commit="${!commit_var}" "${!ref_var}"
    fi
done
RFD_FLATPAK_OBS_COMMIT=$(flatpak info --user --show-commit "$obs_ref")
RFD_FLATPAK_SDK_COMMIT=$(flatpak info --user --show-commit "$sdk_ref")
export RFD_FLATPAK_OBS_COMMIT RFD_FLATPAK_SDK_COMMIT
info="${package%.flatpak}-BUILD-INFO.txt"
{
    echo "Source revision: $source_revision"
    echo "OBS version: $obs_version"
    for ref in "$obs_ref" "$runtime_ref" "$sdk_ref"; do
        echo "Ref: $(flatpak info --user --show-ref "$ref")"
        echo "Commit: $(flatpak info --user --show-commit "$ref")"
    done
    flatpak --version
    flatpak-builder --version
    echo 'SDK compiler:'
    flatpak run --command=c++ "$sdk_ref" --version
    echo 'Resolved inputs are recorded; this is not a guarantee of byte-identical output.'
} > "$info"
git archive "$source_revision" | tar -x -C "$source_dir"
manifest="${package%.flatpak}-manifest.json"
python3 scripts/flatpak-manifest.py "$source_dir" "$metadata" "$manifest"
# The dependencies above are already installed. Automatic dependency updates
# here can replace the pinned OBS headers with a newer minor version.
flatpak-builder --user --repo="$work_dir/repo" \
    "$work_dir/build" "$manifest"
[[ $(flatpak info --user --show-commit "$obs_ref") == "$RFD_FLATPAK_OBS_COMMIT" ]] || {
    echo 'OBS Flatpak changed during the build.' >&2
    exit 1
}
test -f "$work_dir/build/files/lib/obs-modules/plugins/recording-folder-dock.so"
test -x "$work_dir/build/files/lib/obs-modules/plugins/rfd-filesystem-helper"
test -f "$work_dir/build/files/share/obs/obs-modules/plugins/recording-folder-dock/locale/en-US.ini"
flatpak build-bundle --runtime "$work_dir/repo" "$package" \
    com.obsproject.Studio.Plugin.RecordingFolderDock "$obs_branch"
echo "Package ready: $package"
echo "Build evidence: $info (working files retained in $work_dir)"
