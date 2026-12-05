#pragma once
#include "cheat_types.h"
#include "esp_err.h"
#include <stddef.h>
#include <stdio.h>
typedef struct { uint32_t Offset; uint8_t Original, Value; bool Compare; } CheatPatch_t;
enum { kCheatGGCodes = 32, kCheatNesCodes = 16, kCheatGBRamCodes = 8 };   /* FPGA CODES table sizes */
/* GameGear / Nes: live CPU-address codes for the core's cheat engine (Offset = CPU address,
 * Original = compare byte when Compare): Game Genie ROM codes and, on Game Gear, Action Replay RAM
 * codes ($C000 up, no compare). Game Boy: physical ROM byte patches in Patches (Game Genie), plus
 * GameShark / Action Replay RAM codes in Ram (CPU address, no compare) for the GB core's engine. */
typedef struct { CheatPatch_t *Patches; size_t Count; bool GameGear, Nes;
                 CheatPatch_t Ram[kCheatGBRamCodes]; size_t RamCount; } CheatPlan_t;
/* Pack patch flags (U16 at +6): 0 plain, 1 compare (Game Gear / NES), 2 Game Boy RAM code. */
enum { kCheatFlagCompare = 1, kCheatFlagRam = 2 };
/* RAM a GameShark / Action Replay code may target: cart RAM, work RAM (and echo), OAM, high RAM. */
static inline bool Cheats_GBRamAddress(uint32_t A) { return (A>=0xa000 && A<=0xfe9f) || (A>=0xff80 && A<=0xfffe); }
/* Menu functions run only on the serialized browser worker. */
esp_err_t Cheats_Menu(CheatAction_t Action, const char *RomPath, size_t Selected, CheatView_t *View);
void Cheats_Close(void);
/* Called with SD mounted, before disturbing the active game. Restores ROM seek. */
esp_err_t Cheats_Prepare(const char *RomPath, FILE *Rom, CheatPlan_t *Plan);
esp_err_t Cheats_Apply(const CheatPlan_t *Plan, uint32_t Offset, uint8_t *Data, size_t Size);
void Cheats_Free(CheatPlan_t *Plan);
uint32_t Cheats_CRC32(uint32_t CRC, const void *Data, size_t Size);

/* Lightweight badge lookup with SD already mounted; does not scan the ROM. */
esp_err_t Cheats_Badge(const char *RomPath, CheatBadge_t *Badge);
