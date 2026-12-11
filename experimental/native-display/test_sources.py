"""Public, vendor-free checks. These are not physical-printer acceptance."""
import hashlib
import json
from pathlib import Path
import re
import struct
import unittest

import patch
from png_palette import decode, encode, recolor

HERE = Path(__file__).resolve().parent


class Sources(unittest.TestCase):
    def test_refuses_foreign_executable(self):
        for data in (b"", b"ELF", b"x" * 2655456):
            with self.assertRaises(ValueError):
                patch.apply(data)

    def test_bounded_patch_and_authored_payload(self):
        plan = json.loads((HERE / "patch-plan.json").read_text())
        previous = total = 0
        for span in plan["changes"]:
            self.assertGreaterEqual(span["offset"], previous)
            self.assertEqual(len(bytes.fromhex(span["data"])), span["length"])
            previous = span["offset"] + span["length"]
            self.assertLessEqual(previous, plan["output_size"])
            total += span["length"]
        self.assertLess(total, 24000)
        words = re.findall(r"\.word 0x([0-9a-f]{8}) /\* address 0x([0-9a-f]{8})", (HERE / "display_payload.S").read_text())
        self.assertGreater(len(words), 3000)
        # The payload uses the original RX virtual-address/file offset delta.
        for word, address in words:
            offset = int(address, 16) - 0x10000
            value = struct.pack("<I", int(word, 16))
            matched = False
            for span in plan["changes"]:
                delta = offset - span["offset"]
                if 0 <= delta <= span["length"] - 4:
                    self.assertEqual(bytes.fromhex(span["data"])[delta:delta+4], value)
                    matched = True
                    break
            if not matched:
                self.assertEqual(value, b"\0" * 4)

    def test_authored_artwork_integrity(self):
        assets = json.loads((HERE / "assets/manifest.json").read_text())["assets"]
        self.assertEqual(len(assets), 432)
        for entry in assets:
            name = entry["name"]
            self.assertEqual(Path(name).name, name)
            self.assertNotIn("illustration", name)
            data = (HERE / "assets/png" / name).read_bytes()
            self.assertEqual(hashlib.sha256(data).hexdigest(), entry["sha256"])
            width, height, _ = decode(data)
            self.assertEqual((width, height), (entry["width"], entry["height"]))
            self.assertNotIn("<image", (HERE / "assets/svg" / Path(name).with_suffix(".svg").name).read_text().lower())

    def test_palette_preserves_alpha_and_other_colours(self):
        rgba = bytes((0, 220, 0, 128, 255, 0, 0, 255, 30, 40, 90, 0))
        data = encode(3, 1, rgba)
        expected = bytes((126, 234, 216, 128)) + rgba[4:]
        entry = dict(name="fixture.png", baseline_sha256=patch.sha(data), width=3,
                     height=1, expected_rgba_sha256=patch.sha(expected))
        self.assertEqual(decode(recolor(data, entry)), (3, 1, expected))
        with self.assertRaises(ValueError):
            recolor(data + b"foreign", entry)

    def background_fixture(self):
        background = bytes((47, 48, 47, 255))
        rgba = bytearray(background * 25)
        rgba[:4] = bytes((47, 48, 47, 0))
        rgba[4:8] = bytes((48, 49, 48, 89))  # Rounded, partially transparent edge.
        for pos in (6, 7, 8, 11, 13, 16, 17, 18):
            rgba[pos*4:pos*4+4] = bytes((240, 240, 240, 255))
        expected = bytearray(rgba)
        # The matching centre pixel is enclosed by artwork, not background.
        for pos in range(25):
            if pos not in (0, 6, 7, 8, 11, 12, 13, 16, 17, 18):
                expected[pos*4:pos*4+3] = bytes((23, 30, 41))
        data = encode(5, 5, rgba)
        entry = dict(name='fixture.png', baseline_sha256=patch.sha(data),
                     width=5, height=5, operation='background', seed=[2, 0],
                     source_rgb=[47, 48, 47], target_rgb=[23, 30, 41],
                     background_pixels=15, expected_rgba_sha256=patch.sha(expected))
        return data, entry, bytes(expected)

    def test_background_preserves_artwork_transparency_and_disconnected_greys(self):
        data, entry, expected = self.background_fixture()
        result = decode(recolor(data, entry))
        self.assertEqual(result, (5, 5, expected))
        self.assertEqual(result[2][3::4], decode(data)[2][3::4])

    def test_background_rejects_changed_recipe_or_input(self):
        data, entry, _ = self.background_fixture()
        for change in (dict(seed=[2, 2], background_pixels=15), dict(seed=[5, 0]),
                       dict(background_pixels=16), dict(width=6),
                       dict(expected_rgba_sha256='0'*64), dict(operation='unknown')):
            with self.subTest(change=change), self.assertRaises(ValueError):
                recolor(data, {**entry, **change})
        with self.assertRaises(ValueError):
            recolor(data + b'foreign', entry)

    def test_fan_backgrounds_are_in_every_supported_installation_set(self):
        recolored = {'ctl_bg_fan_404x220.png', 'ctl_box_fan_bg_186x39.png',
                     'ctl_top_fan_425x32.png'}
        # The two popup cards held a vendor photograph of the fan: they are
        # authored replacements, never a recolour of the photograph.
        authored = {'ctl_model_fan_bg_186x151.png', 'ctl_aux_fan_bg_186x200.png'}
        entries = json.loads((HERE / 'recolor-plan.json').read_text())['assets']
        backgrounds = {e['name']: e for e in entries if e.get('operation') == 'background'}
        self.assertEqual(set(backgrounds), recolored)
        self.assertFalse(authored & {e['name'] for e in entries})
        pins = {name: (old, new) for old, new, name in
                (line.split() for line in (HERE / 'baseline-pins.txt').read_text().splitlines())}
        upgrade = json.loads((HERE / 'upgrade-pins.json').read_text())
        for name, entry in backgrounds.items():
            self.assertEqual(pins['images/'+name][0], entry['baseline_sha256'])
            self.assertEqual(upgrade['images/'+name], entry['baseline_sha256'])
            self.assertGreater(entry['background_pixels'], 0)
            self.assertLessEqual(entry['background_pixels'], entry['width']*entry['height'])
        manifest = {e['name']: e for e in json.loads(
            (HERE / 'assets/manifest.json').read_text())['assets']}
        for name in authored:
            data = (HERE / 'assets/png' / name).read_bytes()
            self.assertEqual(pins['images/'+name][1], hashlib.sha256(data).hexdigest())
            self.assertEqual(manifest[name]['sha256'], pins['images/'+name][1])
            self.assertIn('images/'+name, upgrade)
            width, height, rgba = decode(data)
            self.assertEqual(f'{width}x{height}', name.rsplit('_', 1)[1][:-4])
            # Opaque card with the theme colour at its centre (no photograph).
            centre = (height // 2 * width + width // 2) * 4
            self.assertEqual(rgba[centre+3], 255)


if __name__ == "__main__":
    unittest.main()
