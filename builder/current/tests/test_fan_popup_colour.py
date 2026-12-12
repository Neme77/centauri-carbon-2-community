"""The .13 fan detail popup colour step changes exactly one known instruction sequence."""
from pathlib import Path
import importlib.util
import sys
import unittest

CORE = Path(__file__).resolve().parents[1] / 'core'
sys.path.insert(0, str(CORE))
spec = importlib.util.spec_from_file_location('stage_stock13_popup', CORE / 'stage_stock13.py')
stage = importlib.util.module_from_spec(spec)
spec.loader.exec_module(stage)


class FanPopupColourTests(unittest.TestCase):
    def test_one_sequence_becomes_the_theme_card_colour(self):
        gui = b'\x7fELF' + b'\0' * 60 + stage.FAN_POPUP_GREY + b'\1' * 32
        out = stage.set_fan_popup_colour(gui)
        self.assertEqual(len(out), len(gui))
        self.assertEqual(out.count(stage.FAN_POPUP_CARD), 1)
        self.assertNotIn(stage.FAN_POPUP_GREY, out)
        # Only the 32 bytes of the sequence change.
        self.assertEqual(sum(a != b for a, b in zip(gui, out)) <= 32, True)
        # movw r1,#0x1e29 ; movt r1,#0xff17 -> 0xff171e29, the theme card colour.
        words = [int.from_bytes(stage.FAN_POPUP_CARD[i:i + 4], 'little') for i in range(0, 8, 4)]
        low = ((words[0] >> 4) & 0xf000) | (words[0] & 0xfff)
        high = ((words[1] >> 4) & 0xf000) | (words[1] & 0xfff)
        self.assertEqual((high << 16) | low, 0xff171e29)
        self.assertEqual(len(stage.FAN_POPUP_GREY), len(stage.FAN_POPUP_CARD))

    def test_missing_repeated_or_already_patched_sequence_refused(self):
        for gui in (b'\0' * 64,
                    stage.FAN_POPUP_GREY * 2,
                    stage.FAN_POPUP_GREY + stage.FAN_POPUP_CARD):
            with self.subTest(size=len(gui)), self.assertRaises(RuntimeError):
                stage.set_fan_popup_colour(gui)


if __name__ == '__main__':
    unittest.main()
