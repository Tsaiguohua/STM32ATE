"""Check the published source and firmware hashes without touching hardware."""
from pathlib import Path
import hashlib
import json
import sys
import xml.etree.ElementTree as ET

root = Path(__file__).resolve().parents[1]

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

errors = []
sources = json.loads((root / 'docs/validation/source-manifest.json').read_text('utf-8'))
for item in sources['files']:
    path = root / item['path']
    if not path.is_file() or sha(path) != item['sha256']:
        errors.append('Source mismatch: ' + item['path'])

firmware = json.loads((root / 'firmware/manifest.json').read_text('utf-8'))
for item in firmware['files']:
    path = root / 'firmware' / item['file']
    if not path.is_file() or path.stat().st_size != item['bytes'] or sha(path) != item['sha256']:
        errors.append('Firmware mismatch: ' + item['file'])

for project in (root / 'MDK-ARM').glob('*.uvprojx'):
    for entry in ET.parse(project).findall('.//File'):
        source = entry.findtext('FilePath', '').replace('\\', '/')
        path = (project.parent / source).resolve()
        if not path.is_relative_to(root) or not path.is_file():
            errors.append('Project reference: ' + project.name + ': ' + source)

if errors:
    print('\n'.join(errors))
    sys.exit(1)
print(f"PASS: {len(sources['files'])} source files, {len(firmware['files'])} firmware files, all Keil file references.")
print('Hashes verify this package, not physical board behavior.')
