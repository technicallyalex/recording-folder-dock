"""Use the installed OBS Flatpak's SDK, rather than a mismatched host Qt build."""
import configparser
import json
import os
from pathlib import Path
import sys

source, metadata, output = map(Path, sys.argv[1:])
config = configparser.ConfigParser(interpolation=None)
config.read(metadata)
sdk = config["Application"]["sdk"]
sdk_name, _, sdk_branch = sdk.split("/")
obs_branch = os.environ.get("RFD_FLATPAK_OBS_REF", "stable").rsplit("/", 1)[-1]
manifest = {
    "id": "com.obsproject.Studio.Plugin.RecordingFolderDock",
    "branch": obs_branch,
    "runtime": "com.obsproject.Studio",
    "runtime-version": obs_branch,
    "sdk": f"{sdk_name}//{sdk_branch}",
    "build-extension": True,
    "separate-locales": False,
    "appstream-compose": False,
    "build-options": {"prefix": "/app/plugins/RecordingFolderDock",
                      # libobs startup needs a display for replay formatter tests.
                      # Test-only access leaves the installed extension unchanged.
                      "test-args": ["--socket=x11", "--share=ipc"],
                      "env": {"CTEST_OUTPUT_ON_FAILURE": "1"}},
    "modules": [{
        "name": "recording-folder-dock",
        "buildsystem": "cmake-ninja",
        "builddir": True,
        "config-opts": ["-DCMAKE_BUILD_TYPE=RelWithDebInfo", "-DCMAKE_INSTALL_LIBDIR=lib", "-DBUILD_TESTING=ON", "-DOBS_FLATPAK_LAYOUT=ON"],
        "run-tests": True,
        "sources": [{"type": "dir", "path": str(source.resolve())}]
    }]
}
for variable, key in (("RFD_FLATPAK_OBS_COMMIT", "runtime-commit"),
                      ("RFD_FLATPAK_SDK_COMMIT", "sdk-commit")):
    if os.environ.get(variable):
        manifest[key] = os.environ[variable]
output.write_text(json.dumps(manifest, indent=2) + "\n")
