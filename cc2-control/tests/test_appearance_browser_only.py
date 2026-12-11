#!/usr/bin/env python3
"""Keep the PR454 browser subset separate from native-display maintenance."""
from pathlib import Path
import json

ROOT = Path(__file__).resolve().parents[1]
main = (ROOT / 'src/main.c').read_text(encoding='utf-8')
backend = (ROOT / 'src/appearance.h').read_text(encoding='utf-8')
client = (ROOT / 'web-src/src/lib/appearance.ts').read_text(encoding='utf-8')
page = (ROOT / 'web-src/src/pages/appearance.tsx').read_text(encoding='utf-8')

assert '#include "appearance.h"' in main
assert '#include "display_theme.h"' not in main
assert '/api/display' not in main
assert 'disp_startup_recover' not in main
assert 'touchscreen_appearance' not in main
assert 'touchscreen' not in backend and 'touchscreen' not in client
assert '@/lib/display' not in page and 'Touchscreen' not in page
for forbidden in ('/opt/usr/images', 'fw_setenv', '/dev/mmcblk', '/dev/tty', 'reboot('):
    assert forbidden not in backend, forbidden

# Browser-only translations describe the same scope in all shipped catalogs.
catalogs = ROOT / 'web-src/public/locales'
en = json.loads((catalogs / 'en.json').read_bytes())
for path in catalogs.glob('*.json'):
    catalog = json.loads(path.read_bytes())
    assert set(catalog) == set(en), path.name
assert not any('touchscreen' in str(value).lower() for key, value in en.items()
               if key.startswith('appearance.') or key == 'settings.appearance_studio_hint')
print('PASS: browser appearance has no native display routes, schema or hardware actions; catalog keys match')
