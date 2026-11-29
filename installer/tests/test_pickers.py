import ast, sys, unittest
from pathlib import Path
from unittest.mock import patch
import app

APP = Path(__file__).resolve().parent.parent / 'app.py'


def literal_patterns():
    """Every pattern in a filetypes=[...] list written out in app.py."""
    for node in ast.walk(ast.parse(APP.read_text(encoding='utf-8'))):
        if isinstance(node, ast.keyword) and node.arg == 'filetypes' and isinstance(node.value, ast.List):
            for item in node.value.elts:
                yield from ast.literal_eval(item)[1].split()


def mac_ok(pattern):
    ext = pattern.lstrip('*.')
    return pattern == '*' or (pattern.startswith('*.') and ext and '.' not in ext and '*' not in ext)


class MacPickerTest(unittest.TestCase):
    """Issue #13: the bundled Tk 8.6.16 aborts the Mac app on a pattern macOS has no file type for."""

    def test_written_patterns_are_safe_on_mac(self):
        patterns = list(literal_patterns())
        self.assertIn('*.bin', patterns)
        for p in patterns:
            self.assertTrue(mac_ok(p), p)

    def test_unsafe_patterns_are_rewritten(self):
        for given, safe in [('mcu-backup.bin', '*.bin'), ('*.tar.gz', '*.gz'), ('*', '*'), ('*.*', '*'),
                            ('.*', '*'), ('*.gb', '*.gb'), ('backup', '*'), ('*.b*n', '*')]:
            self.assertEqual(app.mac_safe_pattern(given), safe, given)
            self.assertTrue(mac_ok(app.mac_safe_pattern(given)), given)

    def test_picker_options_on_mac(self):
        with patch.object(sys, 'platform', 'darwin'):
            options = app._picker_text({'title': 'Choose', 'filetypes': [('MCU backup', 'mcu-backup.bin'),
                                                                          ('All files', '*')]})
        self.assertEqual(options, {'message': 'Choose', 'filetypes': [('MCU backup', '*.bin'), ('All files', '*')]})

    def test_picker_options_elsewhere_unchanged(self):
        with patch.object(sys, 'platform', 'win32'):
            options = app._picker_text({'title': 'Choose', 'filetypes': [('MCU backup', 'mcu-backup.bin')]})
        self.assertEqual(options, {'title': 'Choose', 'filetypes': [('MCU backup', 'mcu-backup.bin')]})


if __name__ == '__main__':
    unittest.main()
