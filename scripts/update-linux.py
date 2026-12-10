#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""External helper: verified package, bounded normal-exit wait, installer, restart."""
import hashlib
from pathlib import Path, PurePosixPath
import subprocess
import sys
import tarfile
import time

def extract_package(package, destination):
    with tarfile.open(package) as archive:
        entries = archive.getmembers()
        if len(entries) > 10000 or sum(entry.size for entry in entries) > 524288000:
            raise ValueError('Archive is too large')
        for entry in entries:
            path = PurePosixPath(entry.name)
            if '\\' in entry.name or ':' in entry.name or path.is_absolute() or '..' in path.parts or not (entry.isfile() or entry.isdir()):
                raise ValueError('Unsafe archive entry')
        archive.extractall(destination, filter='data')

def main():
    process_id, executable, reopen, digest, portable = sys.argv[1:]
    stage = Path(__file__).resolve().parent
    error = None
    try:
        if hashlib.sha256((stage / 'package').read_bytes()).hexdigest() != digest:
            raise ValueError('Package checksum mismatch')
        deadline = time.monotonic() + 180
        while Path('/proc', process_id).exists():
            if time.monotonic() > deadline:
                raise TimeoutError('OBS did not close; update canceled')
            time.sleep(1)
        extracted = stage / 'extracted'
        extract_package(stage / 'package', extracted)
        installers = list(extracted.rglob('install-linux.sh'))
        if len(installers) != 1:
            raise ValueError('Expected one installer')
        subprocess.run(['bash', str(installers[0])], check=True)
        (stage / 'update.log').write_text('Update installed successfully\n')
    except Exception as exc:
        error = str(exc)
        (stage / 'update.log').write_text(error + '\n')
        notifier = __import__('shutil').which('notify-send')
        if notifier:
            subprocess.run([notifier, 'Recording Folder Dock update failed', str(stage / 'update.log')])
    finally:
        if reopen == '1' and not Path('/proc', process_id).exists():
            subprocess.Popen([executable] + (['--portable'] if portable == '1' else []), cwd=str(Path(executable).parent), start_new_session=True)
    return 1 if error else 0

if __name__ == '__main__':
    raise SystemExit(main())
