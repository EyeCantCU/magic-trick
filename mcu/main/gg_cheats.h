#pragma once
#include "cheats.h"
/* Game Genie codes for the Game Gear or NES core's CODES engine (gg_cheat_loader.sv).
 * Core must be stopped/prepared. Clears old codes even when the plan is empty. */
esp_err_t GGCheats_Install(const CheatPlan_t *Plan);
/* Game Boy core: replace its GameShark / Action Replay list with Plan->Ram (NULL or none: clear it). */
esp_err_t GBCheats_Install(const CheatPlan_t *Plan);
