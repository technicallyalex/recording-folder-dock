"""Check first-party C/C++ with the project's pinned clang-format version."""
import argparse
from pathlib import Path
import re
import subprocess
import sys

VERSION = "19.1.5"
ROOT = Path(__file__).resolve().parents[1]
EXTENSIONS = {".c", ".h", ".cc", ".cpp", ".cxx", ".hh", ".hpp", ".hxx", ".inl"}


def source_files(root=ROOT):
    """Only first-party roots; never recurse into vendored/build dependency trees."""
    return sorted(
        path for name in ("src", "tests", "scripts")
        for path in (root / name).rglob("*")
        if path.is_file() and not path.is_symlink()
        and path.suffix.lower() in EXTENSIONS
        and not any(part in {".deps", "lookout", "build", "vendor", "third_party"}
                    for part in path.relative_to(root).parts)
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--clang-format", default="clang-format")
    parser.add_argument("--fix", action="store_true", help="Format the same first-party files in place")
    args = parser.parse_args()
    version = subprocess.check_output([args.clang_format, "--version"], text=True)
    match = re.search(r"version (\d+\.\d+\.\d+)", version)
    if not match or match.group(1) != VERSION:
        parser.error(f"clang-format {VERSION} is required; found {version.strip()}")
    paths = source_files()
    flags = ["-i"] if args.fix else ["--dry-run", "--Werror"]
    # One file per invocation keeps command lengths bounded on Windows.
    failed = False
    for path in paths:
        result = subprocess.run([args.clang_format, "--style=file", *flags, str(path)], cwd=ROOT)
        failed |= result.returncode != 0
    print(f"{'Formatted' if args.fix else 'Checked'} {len(paths)} first-party C/C++ files.")
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
