import importlib.util
import struct
import tempfile
import unittest
import zlib
from pathlib import Path
spec=importlib.util.spec_from_file_location('prepare_cheats',Path(__file__).parents[2]/'tools/prepare_cheats.py')
m=importlib.util.module_from_spec(spec); spec.loader.exec_module(m)

class Cheats(unittest.TestCase):
    def rom(self,mapper=1,banks=4):
        r=bytearray(16384*banks); r[0x147]=mapper; r[0x104:0x134]=bytes(range(48)); return r
    def test_known_decode(self):
        self.assertEqual(m.decode('00A-17B-C49'),(0x4a17,0,0xc8))
        self.assertEqual(m.decode('99D-49C-E62'),(0x3d49,0x99,2))
        self.assertEqual(m.decode('1CF-35E'),(0x1f35,0x1c,None))
        self.assertEqual(m.decode('99D+49C+E62'),m.decode('99D-49C-E62'))
        self.assertEqual(len(m.codes('00A-17B-C49+99D-49C-E62')),2)
        for code in ['010238CD','00A-17B-C49 GARBAGE','xyz','001-000','123456']:
            with self.assertRaises(ValueError): m.codes(code)
    def test_banks_and_compare(self):
        r=self.rom(); r[0x4a17]=r[0xca17]=0xc8
        self.assertEqual(m.patches(r,'00A-17B-C49'),[(0x4a17,0xc8,0),(0xca17,0xc8,0)])
        r[0x4a17]=r[0xca17]=0
        with self.assertRaisesRegex(ValueError,'compare'): m.patches(r,'00A-17B-C49')
    def test_aliases_header_and_conflicts(self):
        r=self.rom(0x19); r[0xa17]=0xc8
        with self.assertRaisesRegex(ValueError,'aliases'): m.patches(r,'00A-17B-C49')
        r=self.rom(); r[0x3d49]=2
        with self.assertRaisesRegex(ValueError,'conflicting'): m.patches(r,'99D-49C-E62+FFD-49C-E62')
        # Encoded ROM address 0104 (Nintendo logo) must never be modified.
        with self.assertRaisesRegex(ValueError,'header'): m.patches(r,'011-04F')
        with self.assertRaisesRegex(ValueError,'large'): m.patches(self.rom(1,64),'00A-17B-C49')
    def test_matching_and_pack(self):
        self.assertNotEqual(m.identity('Game (USA)'),m.identity('Game (Europe)'))
        self.assertNotEqual(m.identity('Game (World) (Rev 1)'),m.identity('Game (World)'))
        self.assertNotEqual(m.identity('Game (USA) (Sample)'),m.identity('Game (USA)'))
        self.assertEqual(m.identity('Game (USA) (SGB Enhanced)'),m.identity('Game (USA)'))
        self.assertEqual(m.identity('Game (USA, Europe) (Game Genie)'),m.identity('Game (Europe, USA)'))
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp); roms=root/'roms'; db=root/'db'; out=root/'out'
            (roms/'GB/0-F').mkdir(parents=True); (db/'cht/Nintendo - Game Boy').mkdir(parents=True)
            r=self.rom(); r[0x3d49]=2
            (roms/'GB/0-F/Game (World).gb').write_bytes(r)
            (roms/'GB/0-F/Game (USA).gb').write_bytes(r)
            (db/'cht/Nintendo - Game Boy/Game (World) (Game Genie).cht').write_text('cheat0_desc = "99 lives"\ncheat0_code = "99D-49C-E62"\ncheat1_desc = "Infinite time - switch off at end"\ncheat1_code = "FFD-49C-E62"\n')
            report=m.prepare(roms,db,out)
            self.assertEqual(report['pack_count'],1); self.assertEqual(report['cheat_count'],1)
            self.assertEqual(len(report['unmatched_games']),1); self.assertEqual(len(report['rejected']),1)
            blob=(out/'GB/0-F/Game (World).gb.cmc').read_bytes()
            self.assertEqual(m.HEADER.unpack(blob[:32]),(b'CMCH',1,len(r),zlib.crc32(r),1,1,zlib.crc32(blob[32:]),0))
            self.assertEqual(m.PATCH.unpack(blob[-8:]),(0x3d49,2,0x99,0))
            self.assertEqual((roms/'GB/0-F/Game (World).gb').read_bytes(),r)

    def test_nes_runtime(self):
        # SXIOPO is Super Mario Bros.' well-known infinite lives code: $91D9 = $AD.
        self.assertEqual(m.nes_decode('SXIOPO'),(0x91d9,0xad,None))
        self.assertEqual(m.nes_decode('AZSLPIAK'),(0xb551,0x28,0x40))
        prg=bytearray([0xEA])*32768; prg[0x3551]=0x40              # $B551 in a 32 KiB NROM
        rom=b'NES\x1a'+bytes([2,1,0,0])+bytes(8)+bytes(prg)+bytes(8192)
        self.assertEqual(m.nes_codes(rom,'SXIOPO+AZSLPIAK'),[(0x91d9,0,0xad,0),(0xb551,0x40,0x28,1)])
        with self.assertRaisesRegex(ValueError,'compare'):m.nes_codes(rom,'AZSLPIAE')
        for text in ['SXIOP','SXIOPO1','00A-17B-C49','']:
            with self.assertRaises(ValueError):m.nes_codes(rom,text)
        with self.assertRaisesRegex(ValueError,'iNES'):m.nes_codes(b'XYZ'+rom[3:],'SXIOPO')
        blob=m.encode(rom,[('Lives',m.nes_codes(rom,'SXIOPO'))],nes=True)
        self.assertEqual(m.HEADER.unpack_from(blob)[1],3)

    def test_nes_sources_and_regions(self):
        # Language tags don't block an exact match; region lists may differ between database and dump.
        self.assertEqual(m.identity('1942 (Japan, USA) (En)'),m.identity('1942 (USA, Japan) (Game Genie)'))
        self.assertEqual(m.loose_identity('8 Eyes (USA)')[0],m.loose_identity('8 Eyes (USA, Japan) (Game Genie)')[0])
        self.assertNotEqual(m.loose_identity('Game (USA) (Rev 1)')[0],m.loose_identity('Game (USA)')[0])
        prg=bytearray([0xEA])*32768
        rom=b'NES\x1a'+bytes([2,1,0,0])+bytes(8)+bytes(prg)+bytes(8192)
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp); roms=root/'roms'; db=root/'db'; out=root/'out'
            (roms/'NES').mkdir(parents=True); d=db/'cht/Nintendo - Nintendo Entertainment System'; d.mkdir(parents=True)
            for n in ['Plain (USA).nes','Wide (USA).nes','Other (Europe).nes','Revised (USA) (Rev 1).nes']: (roms/'NES'/n).write_bytes(rom)
            # Plain file (no "(Game Genie)"): Game Genie options kept, RAM codes rejected.
            (d/'Plain (USA).cht').write_text('cheat0_desc = "Lives"\ncheat0_code = "SXIOPO"\ncheat1_desc = "Score"\ncheat1_code = "0025:63"\n')
            (d/'Plain (USA) (Action Replay).cht').write_text('cheat0_desc = "AR"\ncheat0_code = "SXIOPE"\n')
            (d/'Wide (USA, Japan) (Game Genie).cht').write_text('cheat0_desc = "Lives"\ncheat0_code = "SXIOPO"\n')
            (d/'Other (USA).cht').write_text('cheat0_desc = "Lives"\ncheat0_code = "SXIOPO"\n')
            (d/'Revised (USA).cht').write_text('cheat0_desc = "Lives"\ncheat0_code = "SXIOPO"\n')
            report=m.prepare(roms,db,out)
            self.assertEqual(sorted(g['game'] for g in report['matched_games']),['NES/Plain (USA).nes','NES/Wide (USA).nes'])
            self.assertEqual(report['cheat_count'],2)
            self.assertEqual(sorted(report['unmatched_games']),['NES/Other (Europe).nes','NES/Revised (USA) (Rev 1).nes'])

    def test_gamegear_runtime(self):
        rom=bytearray(65536);rom[0x7ff0:0x7ff8]=b'TMR SEGA';rom[0x7fff]=0x60
        rom[0xa17]=0xc8
        # Unlike load-time patches, runtime codes retain the CPU window.
        self.assertEqual(m.gg_codes(rom,'00A-17B-C49'),[(0x4a17,0xc8,0,1)])
        self.assertEqual(m.decode('00A-177-C49',gamegear=True),(0x8a17,0,0xc8))
        blob=m.encode(rom,[('Example',m.gg_codes(rom,'00A-177-C49'))],gamegear=True)
        self.assertEqual(m.HEADER.unpack(blob[:32])[1],2)
        self.assertEqual(m.PATCH.unpack(blob[-8:]),(0x8a17,0xc8,0,1))
        for text in ['00A-173-C49','00A-177','FFA-177-C49+00A-177-C49']:
            with self.assertRaises(ValueError):m.gg_codes(rom,text)
        rom[0xa17]=0
        with self.assertRaisesRegex(ValueError,'compare'):m.gg_codes(rom,'00A-177-C49')

    def test_gameshark(self):
        # TT VV LL HH: 916412CB = keep 0x64 at $CB12 (GBC work RAM bank 1); flag 2 = Game Boy RAM code.
        self.assertEqual(m.gs_codes('916412CB'),[(0xcb12,0,0x64,2)])
        self.assertEqual(m.gs_codes('010A62D1+01FF80FF'),[(0xd162,0,0x0a,2),(0xff80,0,0xff,2)])
        self.assertTrue(m.is_gameshark('010A62D1 + 01FF80FF'))
        self.assertFalse(m.is_gameshark('00A-17B-C49'))
        with self.assertRaisesRegex(ValueError,'not a RAM code'): m.gs_codes('01FF0040')   # $4000 is ROM
        with self.assertRaisesRegex(ValueError,'not a RAM code'): m.gs_codes('010140FF')   # $FF40 is I/O
        with self.assertRaisesRegex(ValueError,'bank 3'): m.gs_codes('930512D1')           # banked $D000-$DFFF
        self.assertEqual(m.gs_codes('931212CB'),[(0xcb12,0,0x12,2)])                      # bank 0 area: fine
        with self.assertRaisesRegex(ValueError,'type'): m.gs_codes('A10512CB')
        with self.assertRaisesRegex(ValueError,'conflicting'): m.gs_codes('010512CB+010612CB')
        with self.assertRaisesRegex(ValueError,'more than 8'): m.gs_codes('+'.join('01%02X%02XC0' % (i,i) for i in range(9)))
        blob=m.encode(self.rom(),[('Infinite Health',m.gs_codes('916412CB')),('ROM patch',[(0x4a17,0xc8,0)])])
        self.assertEqual(m.HEADER.unpack(blob[:32])[1],1)
        self.assertEqual(m.PATCH.unpack(blob[-16:-8]),(0xcb12,0,0x64,2))
        self.assertEqual(m.PATCH.unpack(blob[-8:]),(0x4a17,0xc8,0,0))
        self.assertEqual(m.identity('Game (USA) (GameShark)'),m.identity('Game (USA)'))
        self.assertEqual(m.identity('Game (World) (Action Replay)'),m.identity('Game (World)'))
    def test_gamegear_action_replay(self):
        # 00AA-AAVV: 00C5-3809 = keep 0x09 at $C538, no compare byte (flag 0).
        self.assertEqual(m.gg_ar_codes('00C5-3809'),[(0xc538,0,9,0)])
        self.assertTrue(m.is_gg_action_replay('00C5-3809'))
        self.assertFalse(m.is_gg_action_replay('00A-177-C49'))
        self.assertFalse(m.is_gg_action_replay('00C4-C1XX'))                               # user-chosen value
        with self.assertRaisesRegex(ValueError,'not a RAM code'): m.gg_ar_codes('0012-3409')
        rom=bytearray(65536);rom[0x7ff0:0x7ff8]=b'TMR SEGA';rom[0x7fff]=0x60
        blob=m.encode(rom,[('Infinite Lives',m.gg_ar_codes('00C5-3809'))],gamegear=True)
        self.assertEqual(m.PATCH.unpack(blob[-8:]),(0xc538,0,9,0))

if __name__=='__main__': unittest.main()
