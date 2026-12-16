# SPDX-License-Identifier: GPL-2.0-or-later
"""Refresh the English OBS catalog from complete Qt source strings; no Qt tools needed."""
import ast
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LITERAL = r'"(?:\\.|[^"\\])*"'
UI_TEXT = re.compile(r'\buiText\(\s*((?:' + LITERAL + r'\s*)+)')
MESSAGE = re.compile(r'\bmessage\(\s*((?:' + LITERAL + r'\s*)+)')
TR = re.compile(r'\btr\(\s*((?:' + LITERAL + r'\s*)+)')
EXPLICIT = re.compile(r'QCoreApplication::translate\(\s*("(?:FolderDock|AboutUpdates|PresetInspector|FolderHealth)")\s*,\s*((?:' + LITERAL + r'\s*)+)')


def decode(expression):
    return ''.join(ast.literal_eval(token) for token in re.findall(LITERAL, expression))


def escape(text):
    return ''.join(chr(b) if (65 <= b <= 90 or 97 <= b <= 122 or 48 <= b <= 57 or b in (95, 45)) else f'%{b:02X}' for b in text.encode('utf-8'))


def quote(text):
    return '"' + text.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n').replace('\r', '\\r').replace('\t', '\\t') + '"'


entries = {}
contexts = {'folder-dock.cpp': 'FolderDock', 'folder-locations.cpp': 'FolderDock',
            'recording-filenames.cpp': 'FolderDock', 'about-updates.cpp': 'AboutUpdates',
            'preset-inspector.cpp': 'PresetInspector', 'filename-workspace.cpp': 'FolderDock',
            'filename-templates.cpp': 'FolderDock'}
for path in sorted([*(ROOT / 'src').glob('*.cpp'), *(ROOT / 'src').glob('*.hpp')]):
    text = path.read_text(encoding='utf-8-sig')
    pairs = [(contexts[path.name], decode(m[1])) for m in TR.finditer(text)] if path.name in contexts else []
    pairs += [(decode(m[1]), decode(m[2])) for m in EXPLICIT.finditer(text)]
    # This project-local wrapper has a fixed, explicit FolderHealth context.
    if path.name == 'filename-workspace.cpp':
        pairs += [('FolderDock', decode(m[1])) for m in UI_TEXT.finditer(text)]
    if path.name == 'filesystem-probe.cpp':
        pairs += [('FolderHealth', decode(m[1])) for m in MESSAGE.finditer(text)]
    for context, source in pairs:
        entries[f'Qt.{escape(context)}.{escape(source)}.'] = source
header = '# SPDX-License-Identifier: GPL-2.0-or-later\n# Generated English fallback; run python data/locale/update-catalog.py after changing UI text.\n'
(ROOT / 'data/locale/en-US.ini').write_text(header + '\n'.join(key + '=' + quote(value) for key, value in sorted(entries.items())) + '\n', encoding='utf-8')
print(f'Wrote {len(entries)} complete source strings')
