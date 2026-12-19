"""Vendor-free checks of the actual fan colour functions and stage composition."""
import ast
from pathlib import Path
import unittest

SOURCE = Path(__file__).resolve().parents[1] / 'core/stage_stock13.py'
TREE = ast.parse(SOURCE.read_text())
NAMES = {'FAN_POPUP_GREY', 'FAN_POPUP_CARD', 'FAN_CONTROL_BAR_COLOURS',
         'set_fan_popup_colour', 'set_fan_control_colours'}
NODES = [node for node in TREE.body
         if isinstance(node, ast.FunctionDef) and node.name in NAMES
         or isinstance(node, ast.Assign) and any(isinstance(t, ast.Name) and t.id in NAMES for t in node.targets)]
NAMESPACE = {}
exec(compile(ast.Module(body=NODES, type_ignores=[]), str(SOURCE), 'exec'), NAMESPACE)
COLOURS = NAMESPACE['FAN_CONTROL_BAR_COLOURS']
APPLY = NAMESPACE['set_fan_control_colours']


def fixture():
    # Distinct surrounding bytes stand in for the unchanged calls and handlers.
    return b'\x7fELF' + b''.join(bytes([80+i])*12 + old + bytes([90+i])*12
                                for i, (old, _) in enumerate(COLOURS))


class FanControlColours(unittest.TestCase):
    def test_only_three_colour_spans_change_with_original_registers_and_length(self):
        raw = fixture()
        result = APPLY(raw)
        self.assertEqual(len(result), len(raw))
        expected = bytearray(raw)
        for i, (before, after) in enumerate(COLOURS):
            start = raw.index(before)
            expected[start:start+len(before)] = after
            words = [int.from_bytes(after[n:n+4], 'little') for n in range(0, len(after), 4)]
            immediate = lambda word: ((word >> 4) & 0xf000) | (word & 0xfff)
            self.assertEqual(immediate(words[0]) | (immediate(words[1]) << 16), 0xff202c3c)
            self.assertEqual(words[2], 0xe1a00005 if i == 0 else 0xe1a00004)
            self.assertEqual(words[3], 0xe3a02000)
        self.assertEqual(result, bytes(expected))

    def test_every_missing_or_repeated_span_is_refused(self):
        raw = fixture()
        for before, _ in COLOURS:
            for value in (raw.replace(before, b'\0'*len(before)), raw + before):
                with self.subTest(length=len(before), size=len(value)), self.assertRaises(RuntimeError):
                    APPLY(value)

    def test_partially_or_already_modified_bars_are_refused(self):
        raw = fixture()
        for before, after in COLOURS:
            with self.subTest(length=len(before)), self.assertRaises(RuntimeError):
                APPLY(raw.replace(before, after))
        with self.assertRaises(RuntimeError):
            APPLY(APPLY(raw))

    def test_actual_stage_expression_applies_container_and_separate_bars(self):
        stage = next(node for node in TREE.body if isinstance(node, ast.FunctionDef) and node.name == 'stage')
        entries = [node for node in ast.walk(stage)
                   if isinstance(node, ast.Expr) and isinstance(node.value, ast.Call)
                   and isinstance(node.value.func, ast.Attribute) and node.value.func.attr == 'write_bytes'
                   and any(isinstance(part, ast.Name) and part.id == 'set_fan_control_colours'
                           for part in ast.walk(node))]
        self.assertEqual(len(entries), 1)
        raw = fixture() + b'CONTAINER' + NAMESPACE['FAN_POPUP_GREY']
        class File:
            def read_bytes(self): return raw
            def write_bytes(self, data): self.data = data
        gui = File()
        namespace = dict(NAMESPACE, gui=gui, set_boot_animation_timings=lambda data: data)
        exec(compile(ast.Module(body=entries, type_ignores=[]), str(SOURCE), 'exec'), namespace)
        expected = APPLY(raw.replace(NAMESPACE['FAN_POPUP_GREY'], NAMESPACE['FAN_POPUP_CARD']))
        self.assertEqual(gui.data, expected)


if __name__ == '__main__':
    unittest.main()
