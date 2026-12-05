#pragma once
/* NES game files (.nes): iNES and NES 2.0 headers.
 * https://www.nesdev.org/wiki/INES and https://www.nesdev.org/wiki/NES_2.0
 * The MCU parses the header; the core (nes_board_core.sv) reads the results
 * from the 16-byte info block at the start of the PSRAM ROM window:
 *   0-3   'N','E','S','1'
 *   4-5   mapper number (little endian)
 *   6     submapper (NES 2.0, else 0)
 *   7     bit 0 vertical mirroring, bit 1 four-screen, bit 2 battery,
 *         bit 3 CHR RAM (no CHR ROM), bit 4 NES 2.0 header,
 *         bit 5 PAL timing (312 lines, 50 Hz; see NesRom_PalRegion)
 *   8-9   PRG ROM size in KiB
 *   10-11 CHR ROM size in KiB (0: CHR RAM)
 *   12-13 NES 2.0 header bytes 10 and 11 (RAM sizes); for iNES 1.0 files
 *         0x07 and 0 (8 KiB PRG RAM, as MiSTer assumes: without it the core
 *         maps no $6000 RAM on NROM/UxROM/CNROM/AxROM boards)
 * PRG ROM follows at window offset 0x1000, CHR ROM right after it. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "esp_err.h"

enum {
    kNesHeaderSize = 16,
    kNesTrainerSize = 512,
    kNesInfoSize = 16,
    kNesFileAddress = 0x1000,
    /* PRG + CHR must end below the save-state staging area (0x3F0000). */
    kNesMaxRomBytes = 0x3F0000 - 0x1000,
    kNesFlagNes2 = 0x10,
    kNesFlagPal = 0x20,
};

typedef struct {
    uint16_t Mapper;
    uint8_t Submapper;
    uint8_t Flags;        /* info block byte 7 */
    uint32_t PrgBytes, ChrBytes;
    uint32_t DataOffset;  /* PRG ROM's offset in the file (header + trainer) */
    uint8_t RamShifts, ChrRamShifts;
    uint32_t ChrRamBytes; /* CHR RAM a NES 2.0 header asks for (0 = not stated) */
    bool Battery;
} NesRomInfo_t;

/* The core has 8 KiB of CHR RAM (block RAM is nearly full). Boards that bank CHR RAM in
 * homebrew (Action 53 / mapper 28, UNROM 512 / mapper 30) are refused when their NES 2.0
 * header asks for more, instead of starting with broken graphics. */
enum { kNesChrRamLimit = 8192 };
static inline bool NesRom_ChrRamTooBig(uint16_t Mapper, uint32_t ChrRamBytes)
{
    return (Mapper == 28 || Mapper == 30) && ChrRamBytes > kNesChrRamLimit;
}

/* Mappers the core implements (FEASIBILITY.md / nes-work README). */
static inline bool NesRom_MapperSupported(uint16_t Mapper)
{
    static const uint16_t Supported[] = {0, 1, 2, 3, 4, 7, 9, 10, 11, 21, 22, 23, 25, 28, 30, 66, 69, 71};
    for (size_t i = 0; i < sizeof(Supported) / sizeof(Supported[0]); ++i)
        if (Supported[i] == Mapper) return true;
    return false;
}

static inline esp_err_t NesRom_Parse(const uint8_t Header[kNesHeaderSize], long FileSize, NesRomInfo_t *pInfo)
{
    if (!Header || !pInfo) return ESP_ERR_INVALID_ARG;
    memset(pInfo, 0, sizeof(*pInfo));
    if (memcmp(Header, "NES\x1a", 4)) return ESP_ERR_INVALID_RESPONSE;
    const uint8_t F6 = Header[6], F7 = Header[7];
    const bool Nes2 = (F7 & 0x0c) == 0x08;
    uint32_t PrgUnits = Header[4], ChrUnits = Header[5];
    uint16_t Mapper = (uint16_t)(F6 >> 4);
    if (Nes2) {
        Mapper |= (uint16_t)(F7 & 0xf0) | (uint16_t)((Header[8] & 0x0f) << 8);
        pInfo->Submapper = Header[8] >> 4;
        /* Exponent-multiplier sizes (MSB nibble 0xF) are not used by real games. */
        if ((Header[9] & 0x0f) == 0x0f || (Header[9] >> 4) == 0x0f) return ESP_ERR_NOT_SUPPORTED;
        PrgUnits |= (uint32_t)(Header[9] & 0x0f) << 8;
        ChrUnits |= (uint32_t)(Header[9] >> 4) << 8;
        pInfo->RamShifts = Header[10];
        pInfo->ChrRamShifts = Header[11];
        if (Header[11] & 0x0f) pInfo->ChrRamBytes = 64u << (Header[11] & 0x0f);
    } else {
        pInfo->RamShifts = 0x07;
        /* Old dumps carry text ("DiskDude!") in bytes 7-15: use the upper
         * mapper nibble only when the tail of the header is clean. */
        if (!Header[12] && !Header[13] && !Header[14] && !Header[15]) Mapper |= (uint16_t)(F7 & 0xf0);
    }
    pInfo->Mapper = Mapper;
    pInfo->PrgBytes = PrgUnits * 16384u;
    pInfo->ChrBytes = ChrUnits * 8192u;
    pInfo->DataOffset = kNesHeaderSize + ((F6 & 0x04) ? kNesTrainerSize : 0);
    pInfo->Battery = (F6 & 0x02) != 0;
    pInfo->Flags = (uint8_t)((F6 & 0x01) | ((F6 & 0x08) ? 0x02 : 0) | (pInfo->Battery ? 0x04 : 0) |
                             (ChrUnits == 0 ? 0x08 : 0) | (Nes2 ? 0x10 : 0));
    /* TV system. NES 2.0 byte 12: 0 NTSC, 1 PAL, 2 both, 3 Dendy (NTSC-like CPU: run as NTSC).
     * iNES 1.0 byte 9 bit 0 is PAL, but junk is common there: trusted only in a clean header.
     * Most iNES 1.0 files say nothing; the caller then goes by the file name (NesRom_PalRegion). */
    if (Nes2 ? (Header[12] & 0x03) == 1
             : Header[9] == 0x01 && !Header[10] && !Header[11] && !Header[12] && !Header[13] && !Header[14] && !Header[15])
        pInfo->Flags |= kNesFlagPal;
    if (pInfo->PrgBytes == 0) return ESP_ERR_INVALID_SIZE;
    if (pInfo->PrgBytes + pInfo->ChrBytes > kNesMaxRomBytes) return ESP_ERR_INVALID_SIZE;
    if (FileSize >= 0 && (uint32_t)FileSize < pInfo->DataOffset + pInfo->PrgBytes + pInfo->ChrBytes)
        return ESP_ERR_INVALID_SIZE;
    if (!NesRom_MapperSupported(Mapper)) return ESP_ERR_NOT_SUPPORTED;
    if (ChrUnits == 0 && NesRom_ChrRamTooBig(Mapper, pInfo->ChrRamBytes)) return ESP_ERR_NOT_SUPPORTED;
    return ESP_OK;
}

/* Region from a No-Intro or GoodNES file name: true when a region tag names only PAL
 * countries, e.g. "Mr. Gimmick (Europe).nes", "(Germany)", "(E)". European releases are PAL
 * builds that time raster effects to 312-line frames. A tag with any NTSC region ("(USA,
 * Europe)", "(World)", "(UE)") keeps NTSC: those files run on both. */
static inline bool NesRom_PalRegion(const char *pPath)
{
    static const char *const Pal[] = {"Europe", "Australia", "Germany", "France", "Spain", "Italy", "Sweden",
        "Netherlands", "UK", "Scandinavia", "Denmark", "Norway", "Finland", "Portugal", "Greece", "Austria",
        "Switzerland", "Belgium", "E", "A", "G", "F", "S", "I", "Sw", "Ger", "Fra", "Spa", "Ita", "Swe", "Nl", "PAL"};
    static const char *const Ntsc[] = {"USA", "Japan", "World", "Korea", "Asia", "Canada", "Brazil", "Taiwan",
        "Hong Kong", "China", "U", "J", "W", "JU", "UE", "JUE", "JE", "K", "NTSC"};
    if (!pPath) return false;
    const char *pName = strrchr(pPath, '/');
    pName = pName ? pName + 1 : pPath;
    bool Found = false;
    for (const char *p = strchr(pName, '('); p; p = strchr(p, '(')) {
        const char *pEnd = strchr(++p, ')');
        if (!pEnd) break;
        bool AnyPal = false, AnyNtsc = false, Other = false;
        for (const char *t = p; t < pEnd;) {
            while (t < pEnd && (*t == ' ' || *t == ',')) ++t;
            const char *e = t;
            while (e < pEnd && *e != ',') ++e;
            size_t n = (size_t)(e - t);
            while (n && t[n - 1] == ' ') --n;
            bool Known = false;
            for (size_t i = 0; !Known && i < sizeof(Pal) / sizeof(Pal[0]); ++i)
                if (strlen(Pal[i]) == n && !strncasecmp(t, Pal[i], n)) AnyPal = Known = true;
            for (size_t i = 0; !Known && i < sizeof(Ntsc) / sizeof(Ntsc[0]); ++i)
                if (strlen(Ntsc[i]) == n && !strncasecmp(t, Ntsc[i], n)) AnyNtsc = Known = true;
            if (n && !Known) Other = true;
            t = e;
        }
        /* Only a group made entirely of region names is a region tag ("(Rev 1)", "(En,Fr,De)" are not). */
        if (Other || !(AnyPal || AnyNtsc)) { p = pEnd; continue; }
        if (AnyNtsc) return false;
        Found = true;
        p = pEnd;
    }
    return Found;
}

static inline void NesRom_InfoBlock(const NesRomInfo_t *pInfo, uint8_t Out[kNesInfoSize])
{
    memset(Out, 0, kNesInfoSize);
    memcpy(Out, "NES1", 4);
    Out[4] = (uint8_t)pInfo->Mapper; Out[5] = (uint8_t)(pInfo->Mapper >> 8);
    Out[6] = pInfo->Submapper;
    Out[7] = pInfo->Flags;
    const uint32_t PrgKiB = pInfo->PrgBytes / 1024u, ChrKiB = pInfo->ChrBytes / 1024u;
    Out[8] = (uint8_t)PrgKiB; Out[9] = (uint8_t)(PrgKiB >> 8);
    Out[10] = (uint8_t)ChrKiB; Out[11] = (uint8_t)(ChrKiB >> 8);
    Out[12] = pInfo->RamShifts; Out[13] = pInfo->ChrRamShifts;
}

static inline esp_err_t NesRom_Inspect(FILE *pRom, NesRomInfo_t *pInfo)
{
    uint8_t Header[kNesHeaderSize];
    if (!pRom || fseek(pRom, 0, SEEK_END)) return ESP_FAIL;
    const long Size = ftell(pRom);
    if (fseek(pRom, 0, SEEK_SET) || fread(Header, 1, sizeof(Header), pRom) != sizeof(Header)) return ESP_ERR_INVALID_SIZE;
    return NesRom_Parse(Header, Size, pInfo);
}
