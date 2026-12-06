#!/usr/bin/env python3
"""Compile conservative Game Genie packs for exact, user-supplied GB/GBC/GG/NES ROMs.

No ROM bytes are distributed: packs contain descriptions and sparse byte patches.
Input: libretro-database/cht, output: CHROMAGIC/CHEATS mirroring BACKUPS.
Database attribution/license must accompany the output. Never uses fuzzy titles.
"""
import argparse
import hashlib
import json
import re
import struct
import unicodedata
import zlib
from pathlib import Path

HEADER = struct.Struct('<4s7I')
ENTRY = struct.Struct('<96sIHH')
PATCH = struct.Struct('<IBBH')
MAX_ENTRIES = 2048   # firmware CHEAT_MAX_ENTRIES (components/common/cheat_types.h)
MAX_PATCHES = 512
GAME_GENIE = re.compile(r'[0-9A-Fa-f]{3}[-+][0-9A-Fa-f]{3}(?:[-+][0-9A-Fa-f]{3})?')
LIVE_TOGGLE = re.compile(r'(?:turn|switch)(?:\s+\w+){0,3}\s+off|disable|(?:press|hold)\s+(?:select|start|button)', re.I)

def decode(code, gamegear=False):
    """GB Game Genie: value AB, address (FCDE xor F000), compare ror(GI,2)^BA."""
    if not GAME_GENIE.fullmatch(code):
        raise ValueError('unsupported code format')
    raw = re.sub('[-+]', '', code).upper()
    value = int(raw[:2], 16)
    address = int(raw[5] + raw[2:5], 16) ^ 0xF000
    if address >= (0xC000 if gamegear else 0x8000):
        raise ValueError('not a ROM code')
    compare = None
    if len(raw) == 9:
        encoded = int(raw[6] + raw[8], 16)
        compare = ((encoded >> 2) | (encoded << 6)) & 255
        compare ^= 0xBA
    return address, value, compare

def codes(text, gamegear=False):
    result = []
    end = 0
    for match in GAME_GENIE.finditer(text):
        if text[end:match.start()].strip(' +,;\t\r\n'):
            raise ValueError('mixed or unsupported code format')
        result.append(decode(match.group(), gamegear))
        end = match.end()
    if not result or text[end:].strip(' +,;\t\r\n'):
        raise ValueError('mixed or unsupported code format')
    if len(result) > 32:
        raise ValueError('too many codes in one option')
    return result

def patches(rom, text):
    """Resolve bank aliases conservatively. Reject any patch with a second CPU
    window alias, since load-time patching cannot reproduce a read interceptor.
    MBC1 multicarts/large MBC1 are deferred (different low-window mappings).
    """
    mapper = rom[0x147]
    banks = len(rom) // 16384
    if mapper not in (0, 8, 9, 1, 2, 3, 5, 6, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E):
        raise ValueError('unsupported mapper')
    if mapper in (1, 2, 3) and banks > 32:
        raise ValueError('large/multicart MBC1 mapping needs runtime support')
    # Repeated valid Nintendo logos identify possible MBC1 multicart images.
    if mapper in (1, 2, 3) and any(rom[b*16384+0x104:b*16384+0x134] == rom[0x104:0x134] for b in range(16, banks, 16)):
        raise ValueError('possible MBC1 multicart')
    result = {}
    for address, value, compare in codes(text):
        if mapper in (0, 8, 9):
            candidates = [address]
        elif address < 0x4000:
            candidates = [address]
        else:
            candidates = [bank*16384 + address-0x4000 for bank in range(1, banks)]
            if mapper >= 0x19:
                candidates.insert(0, address-0x4000)
        matched = False
        for offset in candidates:
            if offset >= len(rom):
                continue
            original = rom[offset]
            if compare is not None and original != compare:
                continue
            matched = True
            if original == value:
                continue
            if 0x100 <= offset <= 0x14F:
                raise ValueError('would modify cartridge boot/header bytes')
            if mapper >= 0x19 and offset < 0x4000:
                raise ValueError('MBC5 bank zero has two CPU window aliases')
            new = (original, value)
            if offset in result and result[offset] != new:
                raise ValueError('conflicting codes within one option')
            result[offset] = new
        if not matched:
            raise ValueError('compare byte does not match this ROM')
    if not result:
        raise ValueError('no changes for this ROM')
    if len(result) > MAX_PATCHES:
        raise ValueError('too many patches for one option')
    return [(offset, *values) for offset, values in sorted(result.items())]

def gg_codes(rom, text):
    """Runtime CPU-address/compare codes: bank mappings remain untouched.
    Layout matches the existing SMS_MiSTer CODES engine. Decode agrees with
    Genesis Plus GX's 8-bit Game Genie format; no source code copied.
    """
    size=len(rom)
    if size<8192 or size>4*1024*1024 or size&(size-1):
        raise ValueError('unsupported GG extent')
    header=0x7ff0 if size>=32768 else 0x3ff0 if size>=16384 else 0x1ff0
    if rom[header:header+8]!=b'TMR SEGA' or rom[header+15]>>4 not in (5,6,7):
        raise ValueError('not a Game Gear ROM')
    result={}
    for address,value,compare in codes(text,gamegear=True):
        if compare is None:
            raise ValueError('GG requires nine-digit Game Genie codes')
        offsets=[address%size] if address<0x400 or size<16384 else range(address%16384,size,16384)
        if not any(rom[offset]==compare for offset in offsets):
            raise ValueError('compare byte does not match this ROM')
        item=(compare,value,1)
        if address in result and result[address]!=item:
            raise ValueError('conflicting codes within one option')
        result[address]=item
    if not result or len(result)>32:
        raise ValueError('GG code limit')
    return [(address,*item) for address,item in sorted(result.items())]

GB_RAM_CODES = 8   # GameShark / Action Replay codes the Game Boy core holds (esp32t/src/rtl/EMU/CORE/cheatcodes.sv)
GAMESHARK = re.compile(r'[0-9A-Fa-f]{8}')
GG_ACTION_REPLAY = re.compile(r'00([0-9A-Fa-f]{2})-?([0-9A-Fa-f]{2})([0-9A-Fa-f]{2})')

def code_tokens(text):
    return [t for t in re.split(r'[+,;\s]+', text.strip()) if t]

def is_gameshark(text):
    tokens = code_tokens(text)
    return bool(tokens) and all(GAMESHARK.fullmatch(t) for t in tokens)

def gs_codes(text):
    """Game Boy GameShark / Action Replay (same Datel format): TT VV LL HH = write VV to $HHLL, held by
    the Game Boy core's cheat engine. TT 01 = plain, 9x = Game Boy Color work RAM bank x. The engine
    matches the address only, so $D000-$DFFF codes for banks 2-7 would hit every bank: rejected."""
    tokens = code_tokens(text)
    if not tokens or not all(GAMESHARK.fullmatch(t) for t in tokens):
        raise ValueError('unsupported code format')
    result = {}
    for token in tokens:
        kind, value, low, high = bytes.fromhex(token)
        address = high << 8 | low
        if kind != 0x01 and kind >> 4 != 9:
            raise ValueError('unsupported GameShark code type %02X' % kind)
        if not (0xA000 <= address <= 0xFE9F or 0xFF80 <= address <= 0xFFFE):
            raise ValueError('not a RAM code')
        if kind >> 4 == 9 and 0xD000 <= address <= 0xDFFF and kind & 15 > 1:
            raise ValueError('Game Boy Color work RAM bank %d code' % (kind & 15))
        if address in result and result[address] != value:
            raise ValueError('conflicting codes within one option')
        result[address] = value
    if len(result) > GB_RAM_CODES:
        raise ValueError('more than %d GameShark codes in one option' % GB_RAM_CODES)
    return [(address, 0, value, 2) for address, value in sorted(result.items())]

def is_gg_action_replay(text):
    tokens = code_tokens(text)
    return bool(tokens) and all(GG_ACTION_REPLAY.fullmatch(t) for t in tokens)

def gg_ar_codes(text):
    """Game Gear Action Replay: 00AA-AAVV = keep VV at $AAAA (RAM, $C000 up), no compare byte. Held by
    the Game Gear core's cheat engine with the Game Genie codes. Values written as XX are skipped."""
    tokens = code_tokens(text)
    if not tokens:
        raise ValueError('unsupported code format')
    result = {}
    for token in tokens:
        m = GG_ACTION_REPLAY.fullmatch(token)
        if not m:
            raise ValueError('unsupported code format')
        address, value = int(m[1] + m[2], 16), int(m[3], 16)
        if address < 0xC000:
            raise ValueError('not a RAM code')
        if address in result and result[address] != value:
            raise ValueError('conflicting codes within one option')
        result[address] = value
    if len(result) > 32:
        raise ValueError('GG code limit')
    return [(address, 0, value, 0) for address, value in sorted(result.items())]

NES_LETTERS = 'APZLGITYEOXUKSVN'
NES_CODE = re.compile(r'[APZLGITYEOXUKSVN]{6}(?:[APZLGITYEOXUKSVN]{2})?')
NES_MAX_CODES = 16   # FPGA CODES table in the NES core (rtl/gen/cheatcodes.sv)

def nes_decode(code):
    """NES Game Genie letters -> (CPU address $8000-$FFFF, value, compare or None).
    The standard letter-to-nibble layout (6 letters: no compare; 8 letters: compare)."""
    if not NES_CODE.fullmatch(code):
        raise ValueError('unsupported code format')
    n = [NES_LETTERS.index(c) for c in code]
    address = 0x8000 | ((n[3] & 7) << 12) | ((n[5] & 7) << 8) | ((n[4] & 8) << 8) | \
        ((n[2] & 7) << 4) | ((n[1] & 8) << 4) | (n[4] & 7) | (n[3] & 8)
    if len(n) == 6:
        return address, ((n[1] & 7) << 4) | ((n[0] & 8) << 4) | (n[0] & 7) | (n[5] & 8), None
    value = ((n[1] & 7) << 4) | ((n[0] & 8) << 4) | (n[0] & 7) | (n[7] & 8)
    compare = ((n[7] & 7) << 4) | ((n[6] & 8) << 4) | (n[6] & 7) | (n[5] & 8)
    return address, value, compare

def nes_prg(rom):
    """PRG ROM of an iNES / NES 2.0 file (the bytes the CPU reads at $8000-$FFFF)."""
    if len(rom) < 16 + 16384 or rom[:4] != b'NES\x1a':
        raise ValueError('not an iNES file')
    nes20 = (rom[7] & 0x0C) == 0x08
    banks = rom[4] | ((rom[9] & 0x0F) << 8 if nes20 else 0)
    start = 16 + (512 if rom[6] & 4 else 0)
    prg = rom[start:start + banks * 16384]
    if not banks or len(prg) != banks * 16384:
        raise ValueError('unsupported PRG ROM size')
    return prg

def nes_codes(rom, text):
    """Runtime CPU-address codes for the NES core's CODES engine (live, like a real Game Genie:
    every read of the address is replaced, in any bank). A compare byte must occur in this ROM's
    PRG at that address within some 8 KiB bank (the smallest PRG bank of the supported mappers)."""
    prg = nes_prg(rom)
    parts = [x for x in re.split(r'[+\s,;]+', text.strip().upper()) if x]
    if not parts:
        raise ValueError('mixed or unsupported code format')
    result = {}
    for part in parts:
        address, value, compare = nes_decode(part)
        if compare is not None and not any(prg[o] == compare for o in range(address & 0x1FFF, len(prg), 0x2000)):
            raise ValueError('compare byte does not match this ROM')
        item = (compare or 0, value, 1 if compare is not None else 0)
        if address in result and result[address] != item:
            raise ValueError('conflicting codes within one option')
        result[address] = item
    if len(result) > NES_MAX_CODES:
        raise ValueError('NES code limit')
    return [(address, *item) for address, item in sorted(result.items())]

def parse_cht(path):
    return parse_cht_text(path.read_text(encoding='utf-8-sig', errors='replace'))

def parse_cht_text(text):
    entries = {}
    for line in text.splitlines():
        m = re.match(r'\s*cheat(\d+)_(desc|code)\s*=\s*"(.*)"\s*$', line)
        if m:
            entries.setdefault(int(m[1]), {})[m[2]] = m[3].replace('\\"', '"')
    return [e for _, e in sorted(entries.items()) if 'desc' in e and 'code' in e]

LANGUAGES = re.compile(r'[A-Z][a-z](?:[,+]\s*[A-Z][a-z])*')   # No-Intro language tags: (En), (En,Fr,De)
REGIONS = {'usa', 'japan', 'europe', 'world', 'korea', 'asia', 'australia', 'brazil', 'canada', 'china', 'france',
           'germany', 'italy', 'spain', 'sweden', 'netherlands', 'uk', 'hong kong', 'taiwan', 'scandinavia'}

def tag_groups(name):
    name = re.sub(r'\s*\((?:Game Genie|GameShark|Action Replay)\)$', '', name, flags=re.I)
    return [g for g in re.findall(r'\(([^)]*)\)', name)
            if g.casefold() not in ('sgb enhanced', 'gb compatible', 'rumble version') and not LANGUAGES.fullmatch(g.strip())]

def loose_identity(name):
    """Title + non-region tags, and the set of regions: a cheat file named for (USA, Japan) also
    fits the (USA) dump of the same game (older and newer No-Intro names differ in region lists)."""
    title = re.sub(r'\([^)]*\)', '', name).strip()
    title = ''.join(c for c in unicodedata.normalize('NFKD', title).casefold() if c.isalnum())
    regions, other = set(), []
    for g in tag_groups(name):
        parts = [x.strip().casefold() for x in g.split(',')]
        if all(x in REGIONS for x in parts): regions.update(parts)
        else: other.append(''.join(sorted(parts)))
    return (title, tuple(sorted(other))), regions

def identity(name):
    """Punctuation-insensitive exact title + exact region/revision tags only.
    Device and language labels are removed; revision/beta/sample distinctions are preserved.
    """
    groups = tag_groups(name)
    title = re.sub(r'\([^)]*\)', '', name).strip()
    title = ''.join(c for c in unicodedata.normalize('NFKD', title).casefold() if c.isalnum())
    tags = tuple(sorted(''.join(sorted(x.strip().casefold() for x in g.split(','))) for g in groups))
    return title, tags

def encode(rom, entries, gamegear=False, nes=False):
    names, body = bytearray(), bytearray()
    for name, values in entries:
        ascii_name = unicodedata.normalize('NFKD', name).encode('ascii', 'ignore').decode()
        ascii_name = re.sub(r'\s+', ' ', ascii_name).strip()
        ascii_name = ''.join(c for c in ascii_name if 32 <= ord(c) < 127)[:95]
        if not ascii_name:
            raise ValueError('empty description')
        names += ENTRY.pack(ascii_name.encode(), len(body)//PATCH.size, len(values), 0)
        for item in values:
            offset, original, value = item[:3]
            body += PATCH.pack(offset, original, value, item[3] if len(item) > 3 else 0)   # flags: 1 compare, 2 GB RAM code
    payload = names + body
    return HEADER.pack(b'CMCH', 3 if nes else 2 if gamegear else 1, len(rom), zlib.crc32(rom), len(entries), len(body)//PATCH.size, zlib.crc32(payload), 0) + payload

# libretro-database cht folders for each system folder under CHROMAGIC/BACKUPS.
DIRECTORIES = {'GB': 'Nintendo - Game Boy', 'GBC': 'Nintendo - Game Boy Color', 'GG': 'Sega - Game Gear',
               'NES': 'Nintendo - Nintendo Entertainment System'}
ROM_EXTENSIONS = {'GB': '.gb', 'GBC': '.gbc', 'GG': '.gg', 'NES': '.nes'}
ATTRIBUTION = ('Cheat descriptions and codes adapted from libretro/libretro-database.\nhttps://github.com/libretro/libretro-database\n'
               'License: Creative Commons Attribution-ShareAlike 4.0 International.\nChanges: exact-title/region matching, code decoding, '
               'unsupported-code filtering,\nROM-specific physical patch compilation, and binary CMCH format conversion.\n'
               'All options default off. Changes require relaunching the game.\nCommunity-sourced codes are not all hardware-tested.\n')

def usable_file(system, name):
    """Whether a cht file in DIRECTORIES[system] holds codes the cores can use.
    NES: most Game Genie codes are in the plain "<game> (<region>).cht" files, mixed with RAM codes
    (rejected per option); NES Action Replay files are RAM codes the NES core can't hold. Game Boy:
    Game Genie (ROM patches) and GameShark / Action Replay (RAM codes) files. Game Gear: Game Genie
    and Action Replay (RAM) files."""
    if not name.endswith('.cht') or re.search(r'\(Rumbles\)', name, re.I):
        return False
    if system == 'NES':
        return not re.search(r'\(Action Replay\)', name, re.I)
    return re.search(r' \((?:Game Genie|GameShark|Action Replay)\)\.cht$', name) is not None

class Matcher:
    """Exact title/region matching of game file names to cht files: files are (system, cht name, ref)."""
    def __init__(self, files):
        self.index, self.loose = {}, {}
        for system, name, ref in sorted(files, key=lambda f: (f[0], f[1])):
            if system not in DIRECTORIES or not usable_file(system, name):
                continue
            stem = name[:-4]
            self.index.setdefault((system, identity(stem)), []).append(ref)
            if system == 'NES':
                key, regions = loose_identity(stem)
                self.loose.setdefault((system, key), []).append((regions, ref))

    def sources(self, system, stem):
        found = self.index.get((system, identity(stem)), [])
        if not found and system == 'NES':
            key, regions = loose_identity(stem)
            found = [ref for r, ref in self.loose.get(('NES', key), []) if r & regions]
        return found

def check_rom(system, rom):
    """Raise ValueError if the cores' cheat engines can't patch this ROM."""
    if system == 'NES':
        nes_prg(rom)
    elif len(rom) < (8192 if system == 'GG' else 32768) or len(rom) % (8192 if system == 'GG' else 16384) or len(rom) > 4*1024*1024:
        raise ValueError('unsupported ROM extent')

def compile_options(system, rom, cheat_texts):
    """Options [(description, values)] and rejections [(description, reason)] from cht file texts."""
    gamegear, nes = system == 'GG', system == 'NES'
    options, rejected, seen = [], [], set()
    for text in cheat_texts:
        for e in parse_cht_text(text):
            try:
                if LIVE_TOGGLE.search(e['desc']):
                    raise ValueError('requires live toggling/input; restart-only unsupported')
                code = e['code']
                if nes: values = nes_codes(rom, code)
                elif gamegear: values = gg_ar_codes(code) if is_gg_action_replay(code) else gg_codes(rom, code)
                else: values = gs_codes(code) if is_gameshark(code) else patches(rom, code)
                key = tuple(values)
                if key in seen:
                    continue
                if len(options) == MAX_ENTRIES:
                    raise ValueError('entry limit reached')
                seen.add(key); options.append((e['desc'], values))
            except ValueError as exc:
                rejected.append((e['desc'], str(exc)))
    return options, rejected

def build_pack(system, rom, cheat_texts):
    """(pack bytes or None when no option is usable, option count, rejections) for one ROM."""
    check_rom(system, rom)
    options, rejected = compile_options(system, rom, cheat_texts)
    data = encode(rom, options, gamegear=system == 'GG', nes=system == 'NES') if options else None
    return data, len(options), rejected

def prepare(rom_root, database, output):
    matcher = Matcher((system, path.name, path) for system, directory in DIRECTORIES.items()
                      for path in (database/'cht'/directory).glob('*.cht'))
    report = {'matched_games': [], 'unmatched_games': [], 'rejected': [], 'pack_count': 0, 'cheat_count': 0}
    for path in sorted(rom_root.rglob('*')):
        if not path.is_file() or path.suffix.lower() not in ('.gb', '.gbc', '.gg', '.nes') or path.name.startswith('.'):
            continue
        relative = path.relative_to(rom_root)
        if relative.parts[0] not in DIRECTORIES or path.name.startswith('[BIOS]'):
            continue
        system = relative.parts[0]
        sources = matcher.sources(system, path.stem)
        if not sources:
            report['unmatched_games'].append(str(relative)); continue
        rom = path.read_bytes()
        try:
            data, count, rejected = build_pack(system, rom, [p.read_text(encoding='utf-8-sig', errors='replace') for p in sources])
        except ValueError as exc:
            report['rejected'].append({'game':str(relative), 'reason':str(exc)}); continue
        report['rejected'] += [{'game':str(relative),'description':d,'reason':r} for d, r in rejected]
        if data:
            target = output/relative.parent/(relative.name+'.cmc')
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
            report['pack_count'] += 1; report['cheat_count'] += count
            report['matched_games'].append({'game':str(relative), 'rom_sha256':hashlib.sha256(rom).hexdigest(), 'pack_sha256':hashlib.sha256(data).hexdigest(), 'options':count, 'sources':[str(p.relative_to(database)) for p in sources]})
    return report

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--rom-root', type=Path, required=True)
    p.add_argument('--database', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--report', type=Path, required=True)
    a = p.parse_args()
    report = prepare(a.rom_root, a.database, a.output)
    a.report.parent.mkdir(parents=True, exist_ok=True)
    a.report.write_text(json.dumps(report, indent=2)+'\n')
    (a.output/'LICENSE.txt').write_bytes((a.database/'LICENSE').read_bytes())
    (a.output/'ATTRIBUTION.txt').write_text(ATTRIBUTION)
    print(json.dumps({k:report[k] for k in ['pack_count','cheat_count']}))

if __name__ == '__main__':
    main()
