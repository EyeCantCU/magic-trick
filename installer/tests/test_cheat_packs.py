import json, shutil, struct, tempfile, unittest, unittest.mock, zlib
from pathlib import Path
from urllib.parse import unquote
import library, cheat_packs, prepare_cheats

PACKER = cheat_packs.Packer

GB_DIR, GG_DIR, NES_DIR = (prepare_cheats.DIRECTORIES[s] for s in ('GB', 'GG', 'NES'))
GENIE = 'cheat0_desc = "99 lives"\ncheat0_code = "99D-49C-E62"\ncheat1_desc = "Time - switch off at end"\ncheat1_code = "FFD-49C-E62"\n'
SHARK = 'cheat0_desc = "Max coins"\ncheat0_code = "0199C5C0"\n'
GG_AR = 'cheat0_desc = "Lives"\ncheat0_code = "00C5-3809"\n'


def gb_rom(seed=0):
    r = bytearray(16384 * 4); r[0x147] = 1; r[0x104:0x134] = bytes(range(48)); r[0x3d49] = 2; r[0x7000] = seed
    return bytes(r)


class Packs(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp()); self.addCleanup(shutil.rmtree, self.tmp)
        self.card = self.tmp / 'card'
        index = self.tmp / 'cheat_files.json'
        index.write_text(json.dumps({'revision': cheat_packs.REVISION, 'files': {
            'GB': ['Game (World) (Game Genie).cht', 'Game (World) (GameShark).cht', 'Game (World) (Rumbles).cht',
                   'Broken (USA) (Game Genie).cht'],
            'GG': ['Sonic (World) (Action Replay).cht'],
            'NES': ['Nope (USA) (Action Replay).cht']}}))
        self.matcher = cheat_packs.load_index(index)
        self.files = {'cht/%s/Game (World) (Game Genie).cht' % GB_DIR: GENIE,
                      'cht/%s/Game (World) (GameShark).cht' % GB_DIR: SHARK,
                      'cht/%s/Broken (USA) (Game Genie).cht' % GB_DIR: GENIE,
                      'cht/%s/Sonic (World) (Action Replay).cht' % GG_DIR: GG_AR,
                      'LICENSE': 'CC BY-SA 4.0'}
        self.fetched = []
        self.games = {'GB/0-F/Game (World).gb': gb_rom(), 'GB/0-F/Broken (USA).gb': b'\0' * 1000,
                      'GB/0-F/Unknown (USA).gb': gb_rom(1), 'GG/Sonic (World).gg': bytes(32768),
                      'SMS/Sonic (World).sms': bytes(32768), 'NES/Nope (USA).nes': b'NES\x1a' + bytes(40000)}
        for rel, data in self.games.items():
            path = self.card / library.GAMES / rel; path.parent.mkdir(parents=True, exist_ok=True); path.write_bytes(data)

    def download(self, url):
        ref = unquote(url[len(cheat_packs.RAW):])
        self.fetched.append(ref)
        if ref not in self.files:
            raise OSError('404 ' + ref)
        return self.files[ref].encode()

    def packer(self):
        return PACKER(self.matcher, self.download, log=lambda *a: None)

    def pack(self, rel):
        return self.card / cheat_packs.CHEATS / (rel + '.cmc')

    def test_packs_match_the_converter_and_skip_what_has_none(self):
        target = library.FolderTarget(self.card)
        result = cheat_packs.get_cheats(target, log=lambda *a: None, packer=self.packer())
        rom = self.games['GB/0-F/Game (World).gb']
        expected, count, _ = prepare_cheats.build_pack('GB', rom, [GENIE, SHARK])
        self.assertEqual(self.pack('GB/0-F/Game (World).gb').read_bytes(), expected)
        self.assertEqual(count, 2)   # the live-toggle "switch off" code is left out
        header = prepare_cheats.HEADER.unpack(self.pack('GG/Sonic (World).gg').read_bytes()[:32])
        self.assertEqual(header[:4], (b'CMCH', 2, 32768, zlib.crc32(bytes(32768))))
        for rel in ('GB/0-F/Broken (USA).gb', 'GB/0-F/Unknown (USA).gb', 'SMS/Sonic (World).sms', 'NES/Nope (USA).nes'):
            self.assertFalse(self.pack(rel).exists(), rel)
        self.assertEqual((self.card / 'CHROMAGIC/CHEATS/LICENSE.txt').read_text(), 'CC BY-SA 4.0')
        self.assertIn('libretro-database', (self.card / 'CHROMAGIC/CHEATS/ATTRIBUTION.txt').read_text())
        self.assertNotIn('cht/%s/Game (World) (Rumbles).cht' % GB_DIR, self.fetched)
        self.assertEqual(self.fetched.count('cht/%s/Game (World) (Game Genie).cht' % GB_DIR), 1)
        self.assertTrue(result.startswith('Added cheats for 2 games (3 cheats in all).'), result)
        self.assertIn('1 game has cheats listed, but none work with your version of it.', result)

    def test_existing_packs_are_kept_unless_replacing(self):
        target = library.FolderTarget(self.card)
        self.pack('GB/0-F/Game (World).gb').parent.mkdir(parents=True)
        self.pack('GB/0-F/Game (World).gb').write_bytes(b'mine')
        cheat_packs.get_cheats(target, log=lambda *a: None, packer=self.packer())
        self.assertEqual(self.pack('GB/0-F/Game (World).gb').read_bytes(), b'mine')
        cheat_packs.get_cheats(library.FolderTarget(self.card), replace=True, log=lambda *a: None, packer=self.packer())
        self.assertTrue(self.pack('GB/0-F/Game (World).gb').read_bytes().startswith(b'CMCH'))
        (self.card / library.GAMES / 'GB/0-F/Broken (USA).gb').unlink()
        self.assertEqual(cheat_packs.get_cheats(library.FolderTarget(self.card), log=lambda *a: None, packer=self.packer()),
                         'Every game with cheats already has them. Nothing to add.')

    def test_failed_download_is_reported_and_retried_next_time(self):
        del self.files['cht/%s/Game (World) (GameShark).cht' % GB_DIR]
        result = cheat_packs.get_cheats(library.FolderTarget(self.card), log=lambda *a: None, packer=self.packer())
        self.assertFalse(self.pack('GB/0-F/Game (World).gb').exists())   # never a pack missing half its cheats
        self.assertIn("1 game couldn't be done; try again.", result)

    def test_no_games_that_take_cheats(self):
        shutil.rmtree(self.card / library.GAMES / 'GB'); shutil.rmtree(self.card / library.GAMES / 'GG')
        shutil.rmtree(self.card / library.GAMES / 'NES')
        with self.assertRaisesRegex(ValueError, 'Add some games first'):
            cheat_packs.get_cheats(library.FolderTarget(self.card), log=lambda *a: None, packer=self.packer())

    def test_add_games_makes_packs_from_the_copied_bytes(self):
        src = self.tmp / 'in'; src.mkdir()
        (src / 'Game (World).gb').write_bytes(gb_rom(5))
        (src / 'Other (USA).gb').write_bytes(gb_rom(6))
        shutil.rmtree(self.card / library.GAMES)
        target = library.FolderTarget(self.card)
        with unittest.mock.patch.object(cheat_packs, 'Packer', lambda log: self.packer()), \
                unittest.mock.patch.object(target, 'read', side_effect=AssertionError('read back')):
            result = library.add_games(target, [src], log=lambda *a: None)
        self.assertIn('1 game has cheats ready on the CHEATS screen', result)
        expected, _, _ = prepare_cheats.build_pack('GB', gb_rom(5), [GENIE, SHARK])
        self.assertEqual(self.pack('GB/Game (World).gb').read_bytes(), expected)
        library.remove_games(library.FolderTarget(self.card), [library.GAMES + '/GB/Game (World).gb'], log=lambda *a: None)
        self.assertFalse(self.pack('GB/Game (World).gb').exists())

    def test_add_games_carries_on_when_cheats_fail(self):
        src = self.tmp / 'in'; src.mkdir(); (src / 'Game (World).gb').write_bytes(gb_rom(5))
        shutil.rmtree(self.card / library.GAMES)
        self.files.clear()
        with unittest.mock.patch.object(cheat_packs, 'Packer', lambda log: self.packer()):
            result = library.add_games(library.FolderTarget(self.card), [src], log=lambda *a: None)
        self.assertEqual(result, 'Added 1 game. (1 Game Boy)')

    def test_bundled_list(self):
        matcher = cheat_packs.load_index()
        self.assertEqual(len(matcher.sources('GB', 'Tetris (World)')), 2)
        self.assertTrue(matcher.sources('GG', 'Sonic The Hedgehog (World)') or matcher.index)
        self.assertEqual(cheat_packs.url('cht/%s/A & B (USA).cht' % GB_DIR),
                         cheat_packs.RAW + 'cht/Nintendo%20-%20Game%20Boy/A%20%26%20B%20%28USA%29.cht')


if __name__ == '__main__':
    unittest.main()
