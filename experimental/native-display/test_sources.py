"""Public, vendor-free checks. These are not physical-printer acceptance."""
import hashlib
import json
from pathlib import Path
import re
import struct
import unittest

import patch
from png_palette import decode, encode, grey_ramp_pixel, recolor

HERE = Path(__file__).resolve().parent
FAN_DETAIL_DRAWINGS = {f'ctrl_fan_illustration_fan_detail_{k}.png' for k in ('model', 'aux', 'out')}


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
        self.assertEqual(len(assets), 436)
        for entry in assets:
            name = entry["name"]
            self.assertEqual(Path(name).name, name)
            # Vendor illustrations stay original, except the three fan photographs
            # of the detail popups, which are replaced by authored line drawings.
            if name not in FAN_DETAIL_DRAWINGS:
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
        names = {'ctl_bg_fan_404x220.png', 'ctl_model_fan_bg_186x151.png',
                 'ctl_aux_fan_bg_186x200.png', 'ctl_box_fan_bg_186x39.png',
                 'ctl_top_fan_425x32.png'}
        entries = json.loads((HERE / 'recolor-plan.json').read_text())['assets']
        backgrounds = {e['name']: e for e in entries if e.get('operation') == 'background'}
        self.assertEqual(set(backgrounds), names)
        pins = {name: (old, new) for old, new, name in
                (line.split() for line in (HERE / 'baseline-pins.txt').read_text().splitlines())}
        upgrade = json.loads((HERE / 'upgrade-pins.json').read_text())
        for name, entry in backgrounds.items():
            self.assertEqual(pins['images/'+name][0], entry['baseline_sha256'])
            self.assertEqual(upgrade['images/'+name], entry['baseline_sha256'])
            self.assertGreater(entry['background_pixels'], 0)
            self.assertLessEqual(entry['background_pixels'], entry['width']*entry['height'])

    def test_grey_ramp_maps_the_four_stock_greys_and_keeps_everything_else(self):
        # The four greys of the .13 control set become the theme colours of the same role.
        self.assertEqual(grey_ramp_pixel(30, 30, 32), (14, 18, 26))
        self.assertEqual(grey_ramp_pixel(47, 48, 47), (23, 30, 41))
        self.assertEqual(grey_ramp_pixel(60, 62, 59), (32, 44, 60))
        self.assertEqual(grey_ramp_pixel(80, 80, 80), (42, 53, 69))
        # Light greys and white (icons, digits) and orange heat glyphs are untouched.
        for pixel in ((255, 255, 255), (211, 211, 211), (162, 162, 163), (255, 102, 0)):
            self.assertEqual(grey_ramp_pixel(*pixel), pixel)
        # Green accents become the theme cyan; the stock bright green is full cyan.
        self.assertEqual(grey_ramp_pixel(76, 175, 80), (126, 234, 216))
        r, g, b = grey_ramp_pixel(20, 60, 22)
        self.assertTrue(g > r and g > b and g < 234)

    def test_control_page_set_is_recoloured_and_pinned(self):
        entries = json.loads((HERE / 'recolor-plan.json').read_text())['assets']
        ramp = {e['name']: e for e in entries if e.get('operation') == 'grey_ramp'}
        self.assertEqual(len(ramp), 68)
        self.assertTrue(all(name.startswith('ctl_') for name in ramp))
        pins = {name: (old, new) for old, new, name in
                (line.split() for line in (HERE / 'baseline-pins.txt').read_text().splitlines())}
        upgrade = json.loads((HERE / 'upgrade-pins.json').read_text())
        for name, entry in ramp.items():
            self.assertEqual(pins['images/'+name][0], entry['baseline_sha256'])
            self.assertEqual(upgrade['images/'+name], entry['baseline_sha256'])
        manifest = {e['name']: e for e in json.loads((HERE / 'assets/manifest.json').read_text())['assets']}
        for name in FAN_DETAIL_DRAWINGS:
            self.assertEqual(pins['images/'+name][1], manifest[name]['sha256'])
            self.assertIn('images/'+name, upgrade)
            self.assertNotIn(name, {e['name'] for e in entries})

    def test_added_resource_is_authored_and_absent_in_stock(self):
        pins = {name: (old, new) for old, new, name in
                (line.split() for line in (HERE / 'baseline-pins.txt').read_text().splitlines())}
        added = {name for name, (old, _) in pins.items() if old == '0' * 64}
        self.assertEqual(added, {'images/ctl_box_temp_64x55.png'})
        manifest = {e['name']: e for e in json.loads((HERE / 'assets/manifest.json').read_text())['assets']}
        entry = manifest['ctl_box_temp_64x55.png']
        self.assertEqual(pins['images/ctl_box_temp_64x55.png'][1], entry['sha256'])
        self.assertEqual((entry['width'], entry['height']), (64, 55))
        upgrade = json.loads((HERE / 'upgrade-pins.json').read_text())
        self.assertEqual(upgrade['images/ctl_box_temp_64x55.png'], '0' * 64)


    def test_standard_chamber_backdrop_keeps_its_temperature_glyph(self):
        width, height, rgba = decode((HERE / 'assets/png/ctrl_prepare_bg_mid.png').read_bytes())
        self.assertEqual((width, height), (68, 234))
        light = sum(all(c > 200 for c in rgba[(y*width+x)*4:(y*width+x)*4+3])
                    and rgba[(y*width+x)*4+3] > 200
                    for y in range(120, 154) for x in range(18, 49))
        self.assertGreater(light, 90, 'The standard theme stores this glyph in its backdrop')

    def test_numeric_keypad_backdrops_are_dark_and_keep_the_native_pointers(self):
        for suffix, pointer in (('', 28), ('_bed', 87)):
            with self.subTest(suffix=suffix):
                name = 'ctrl_prepare_background_num_keyboard' + suffix + '.png'
                width, height, rgba = decode((HERE / 'assets/png' / name).read_bytes())
                self.assertEqual((width, height), (298, 234))
                pos = (120*width+140)*4
                self.assertEqual(rgba[pos:pos+4], bytes((23, 30, 41, 255)))
                self.assertGreater(rgba[(pointer*width+294)*4+3], 200)
                pins = {n: (old, new) for old, new, n in
                        (line.split() for line in (HERE / 'baseline-pins.txt').read_text().splitlines())}
                manifest = {entry['name']: entry for entry in json.loads((HERE / 'assets/manifest.json').read_text())['assets']}
                self.assertEqual(pins['images/'+name][1], manifest[name]['sha256'])



if __name__ == "__main__":
    unittest.main()
