/* .nes header parsing and the info block the NES core reads (main/nes_rom.h). */
#include <assert.h>
#include "nes_rom.h"

static void Header(uint8_t h[16], uint8_t prg, uint8_t chr, uint8_t f6, uint8_t f7)
{
    memset(h, 0, 16); memcpy(h, "NES\x1a", 4); h[4] = prg; h[5] = chr; h[6] = f6; h[7] = f7;
}

int main(void)
{
    uint8_t h[16], info[16]; NesRomInfo_t i;
    /* iNES 1.0 NROM-256, vertical mirroring: 8 KiB PRG RAM assumed (byte 12 = 7). */
    Header(h, 2, 1, 0x01, 0x00);
    assert(NesRom_Parse(h, 16 + 32768 + 8192, &i) == ESP_OK);
    assert(i.Mapper == 0 && i.PrgBytes == 32768 && i.ChrBytes == 8192 && i.DataOffset == 16);
    NesRom_InfoBlock(&i, info);
    assert(!memcmp(info, "NES1", 4) && info[4] == 0 && info[7] == 0x01 && info[8] == 32 && info[10] == 8);
    assert(info[12] == 0x07 && info[13] == 0);
    /* Short file. */
    assert(NesRom_Parse(h, 16 + 32768, &i) == ESP_ERR_INVALID_SIZE);
    /* MMC3 with battery, trainer and CHR RAM. */
    Header(h, 8, 0, 0x46, 0x00);
    assert(NesRom_Parse(h, 16 + 512 + 131072, &i) == ESP_OK);
    assert(i.Mapper == 4 && i.Battery && i.DataOffset == 16 + 512 && i.Flags == (0x04 | 0x08));
    /* DiskDude! tail: upper mapper nibble ignored, mapper 1 (not 65). */
    Header(h, 8, 0, 0x10, 0x40); memcpy(h + 7, "DiskDude!", 9);
    assert(NesRom_Parse(h, -1, &i) == ESP_OK && i.Mapper == 1);
    /* NES 2.0: mapper 69 with 8 KiB PRG NVRAM (0x70); RAM byte passed through. */
    Header(h, 16, 32, 0x52, 0x48); h[10] = 0x70;
    assert(NesRom_Parse(h, -1, &i) == ESP_OK && i.Mapper == 69 && (i.Flags & 0x10));
    NesRom_InfoBlock(&i, info);
    assert(info[4] == 69 && info[12] == 0x70);
    /* TV system: NES 2.0 byte 12 (1 = PAL; 2 multi and 3 Dendy run as NTSC). */
    Header(h, 16, 16, 0x90, 0x08); h[12] = 0x01;
    assert(NesRom_Parse(h, -1, &i) == ESP_OK && (i.Flags & kNesFlagPal));
    h[12] = 0x02; assert(NesRom_Parse(h, -1, &i) == ESP_OK && !(i.Flags & kNesFlagPal));
    h[12] = 0x03; assert(NesRom_Parse(h, -1, &i) == ESP_OK && !(i.Flags & kNesFlagPal));
    /* iNES 1.0 byte 9 bit 0: only in a clean header. Mr. Gimmick (Europe)'s real header: no flag. */
    Header(h, 16, 16, 0x51, 0x40);
    assert(NesRom_Parse(h, -1, &i) == ESP_OK && i.Mapper == 69 && !(i.Flags & kNesFlagPal));
    NesRom_InfoBlock(&i, info); assert(!(info[7] & 0x20));
    h[9] = 0x01; assert(NesRom_Parse(h, -1, &i) == ESP_OK && (i.Flags & kNesFlagPal));
    NesRom_InfoBlock(&i, info); assert(info[7] & 0x20);
    Header(h, 16, 16, 0x10, 0x00); h[9] = 0x01; h[13] = 'D'; assert(NesRom_Parse(h, -1, &i) == ESP_OK && !(i.Flags & kNesFlagPal));
    /* File names. */
    assert(NesRom_PalRegion("/sdcard/CHROMAGIC/NES/Mr. Gimmick (Europe).nes"));
    assert(NesRom_PalRegion("Kirby's Adventure (Europe) (Rev 1).nes"));
    assert(NesRom_PalRegion("Super Mario Bros. 3 (Germany).nes"));
    assert(NesRom_PalRegion("Probotector (Europe) (Proto).nes"));
    assert(NesRom_PalRegion("Zelda (France, Spain).nes"));
    assert(NesRom_PalRegion("Gimmick (E) [!].nes"));
    assert(NesRom_PalRegion("Some Game (Europe) (En,Fr,De).nes"));
    assert(!NesRom_PalRegion("Gimmick! (Japan).nes"));
    assert(!NesRom_PalRegion("Tetris (USA, Europe).nes"));
    assert(!NesRom_PalRegion("Bomberman (World).nes"));
    assert(!NesRom_PalRegion("Mega Man (UE).nes"));
    assert(!NesRom_PalRegion("Blade Buster (Japan) (Unl).nes"));
    assert(!NesRom_PalRegion("homebrew.nes"));
    assert(!NesRom_PalRegion("Game (Rev A).nes"));
    assert(!NesRom_PalRegion("/sdcard/Europe (USA)/x.nes"));
    assert(!NesRom_PalRegion(NULL));
    /* Unsupported mapper (5, MMC5) and bad magic. */
    Header(h, 16, 16, 0x50, 0x00);
    assert(NesRom_Parse(h, -1, &i) == ESP_ERR_NOT_SUPPORTED);
    h[0] = 'X';
    assert(NesRom_Parse(h, -1, &i) == ESP_ERR_INVALID_RESPONSE);
    /* UNROM 512 (30) and Action 53 (28): iNES 1.0 says nothing about CHR RAM, so they load. */
    Header(h, 32, 0, 0xe2, 0x10);
    assert(NesRom_Parse(h, -1, &i) == ESP_OK && i.Mapper == 30 && i.Battery && i.ChrRamBytes == 0);
    Header(h, 32, 0, 0xc0, 0x10);
    assert(NesRom_Parse(h, -1, &i) == ESP_OK && i.Mapper == 28);
    /* NES 2.0 CHR RAM: 8 KiB (shift 7) loads, 32 KiB (shift 9) is more than the core has. */
    Header(h, 32, 0, 0xe0, 0x18); h[11] = 0x07;
    assert(NesRom_Parse(h, -1, &i) == ESP_OK && i.ChrRamBytes == 8192);
    h[11] = 0x09;
    assert(NesRom_Parse(h, -1, &i) == ESP_ERR_NOT_SUPPORTED && i.Mapper == 30 && i.ChrRamBytes == 32768);
    assert(NesRom_MapperSupported(i.Mapper) && NesRom_ChrRamTooBig(i.Mapper, i.ChrRamBytes));
    /* The guard is only for the boards that bank CHR RAM; a 32 KiB UxROM header still loads. */
    Header(h, 8, 0, 0x20, 0x08); h[11] = 0x09;
    assert(NesRom_Parse(h, -1, &i) == ESP_OK && i.Mapper == 2);
    /* BNROM (34) is not in the core: the error screen names the mapper. */
    Header(h, 8, 0, 0x20, 0x20);
    assert(NesRom_Parse(h, -1, &i) == ESP_ERR_NOT_SUPPORTED && i.Mapper == 34 && !NesRom_MapperSupported(34));
    return 0;
}
