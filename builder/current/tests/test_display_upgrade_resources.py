"""Keep display source identities and the image manifest in sync."""
import hashlib
import json
from pathlib import Path
import re
import unittest


BASE = Path(__file__).resolve().parents[1]
SCRIPT = (BASE / 'components/printer/runtime/migrating-printer.init').read_bytes()
PROFILE = json.loads((BASE / 'profiles/stock2203.json').read_bytes())


class RetainedDisplayResources(unittest.TestCase):
    def test_released_input_and_bound_destinations(self):
        text = SCRIPT.decode()
        files = PROFILE['expected_delta']
        self.assertEqual(files['etc/init.d/cc2-migrating-printer'],
                         [0o100755, hashlib.sha256(SCRIPT).hexdigest()])
        self.assertIn(files['etc/init.d/printer'][1], text)
        self.assertIn('legacy_gui=607dce1bae40f19a82f2318a71f769cf2394e2fc45d84090dcd308a0bc686c9e', text)
        self.assertIn('legacy_lib=d4e4ecaed628b97faacd81475f741656294d20f8a59c332b9607eb9c1d63f361', text)
        self.assertIn('"$legacy_gui.$legacy_lib") return 0', text)
        self.assertNotIn('b492eed34b900ad4a71d45df89d5ed0c410990c7c53c79424dfff656f892f926', text)
        names = re.search(r'^cc2_image_names="([^"]+)"$', text, re.M).group(1).split()
        rows = re.findall(r'(ctrl_prepare_\w+\.png)\) old_png=([0-9a-f]{64}); new_png=([0-9a-f]{64})', text)
        self.assertEqual([name for name, _, _ in rows], names)
        legacy = {
            'ctrl_prepare_bg_mid.png': '924a94a408c71c2264d8a550cc68f80c9b749b83d27e931cce60c51e3e698bd2',
            'ctrl_prepare_button_x_home.png': 'da6c47f2c5332a3ebe28122f950155d754e76cfcd702624ec7d58748ab246eb0',
            'ctrl_prepare_button_y_home.png': '38a19de55755077e1182482494befc933d86a104cf3588887d3a65bad0d42d48',
        }
        self.assertEqual({name: old for name, old, _ in rows}, legacy)
        for name, old, new in rows:
            self.assertNotEqual(old, new)
            self.assertEqual(files['opt/inst/images/theme_default/' + name][1], new)
        self.assertIn('for side in inst usr', text)
        self.assertIn('set -- "--exclude=/theme_default/$f"', text)
        self.assertIn('image_pass stage', text)
        self.assertIn('image_pass commit', text)


if __name__ == '__main__':
    unittest.main()
