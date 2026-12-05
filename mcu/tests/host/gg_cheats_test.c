#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "gg_cheats.h"
#include "cart_link.h"
#include "freertos/task.h"
static uint8_t Sequence=255,Count;static bool Busy,Drop,BadMagic,BadCount,SendFail,NoEngine;
static unsigned Limit=2;
static unsigned Sends,Delays;
static const CheatPatch_t GGPatches[]={{0x9234,0x3a,0x99,true},{0xc538,0,0x09,false}};   /* Game Genie ROM code, Action Replay RAM code */
static const CheatPatch_t NesPatches[]={{0x91d9,0,0xad,false},{0xb551,0x40,0x28,true}};
static const CheatPatch_t *Patches=GGPatches;
esp_err_t CartLink_VirtualCommand(uint8_t C,uint16_t Config,uint8_t High,CartLinkResponse_t *R) {
 assert(C==0x30 && !Config && !High);
 if(NoEngine) return ESP_ERR_INVALID_RESPONSE;
 *R=(CartLinkResponse_t){.Count=4,.Data={Busy,BadCount?99:Count,Sequence,BadMagic?0:0xc7}};return ESP_OK;
}
esp_err_t FPGA_Tx_GGCheat(const uint8_t Payload[6]) {
 ++Sends;if(SendFail)return ESP_FAIL;
 if(!Payload[0]) { for(unsigned i=0;i<6;++i)assert(Payload[i]==0);if(!Drop)Count=0; }
 else { assert(Payload[0]==1 && Count<Limit);const CheatPatch_t *P=&Patches[Count];
  assert(((unsigned)Payload[1]<<8|Payload[2])==P->Offset && Payload[3]==P->Original && Payload[4]==P->Value && Payload[5]==P->Compare);
  if(!Drop)++Count;
 }
 if(!Drop)++Sequence;return ESP_OK;
}
void vTaskDelay(TickType_t T) { assert(T==5);++Delays; }
int main(void) {
 CheatPlan_t P={.Patches=(CheatPatch_t*)Patches,.Count=2,.GameGear=true};
 assert(GGCheats_Install(&P)==ESP_OK && Sends==3 && Sequence==2 && Count==2);
 P.Count=0;assert(GGCheats_Install(&P)==ESP_OK && Count==0 && Sends==4);
 BadMagic=true;assert(GGCheats_Install(&P)==ESP_ERR_NOT_SUPPORTED && Sends==4);BadMagic=false;
 Busy=true;assert(GGCheats_Install(&P)==ESP_ERR_INVALID_STATE && Sends==4);Busy=false;
 Drop=true;assert(GGCheats_Install(&P)==ESP_ERR_TIMEOUT && Delays==20);Drop=false;
 BadCount=true;assert(GGCheats_Install(&P)==ESP_ERR_INVALID_RESPONSE);BadCount=false;
 SendFail=true;assert(GGCheats_Install(&P)==ESP_FAIL);SendFail=false;
 P.Count=33;assert(GGCheats_Install(&P)==ESP_ERR_INVALID_ARG);
 P.Count=1;P.GameGear=false;assert(GGCheats_Install(&P)==ESP_ERR_INVALID_ARG);
 /* NES: $8000-$FFFF, at most 16 codes (the NES core's CODES table). */
 Patches=NesPatches;P=(CheatPlan_t){.Patches=(CheatPatch_t*)NesPatches,.Count=2,.Nes=true};Sends=0;
 assert(GGCheats_Install(&P)==ESP_OK && Sends==3 && Count==2);
 P.Count=17;assert(GGCheats_Install(&P)==ESP_ERR_INVALID_ARG && Sends==3);
 static const CheatPatch_t LowPatch[]={{0x4567,0,0x42,false}};   /* below $8000: not an NES code */
 P=(CheatPlan_t){.Patches=(CheatPatch_t*)LowPatch,.Count=1,.Nes=true};assert(GGCheats_Install(&P)==ESP_ERR_INVALID_ARG && Sends==3);
 /* Game Boy: GameShark / Action Replay RAM codes, no compare, at most 8; NULL clears the list. */
 static CheatPatch_t GBRam[8];
 for(unsigned I=0;I<8;++I) GBRam[I]=(CheatPatch_t){0xc000+I*3,0,(uint8_t)(0x10+I),false};
 Patches=GBRam;Limit=8;P=(CheatPlan_t){0};memcpy(P.Ram,GBRam,sizeof(GBRam));P.RamCount=8;Sends=0;
 assert(GBCheats_Install(&P)==ESP_OK && Sends==9 && Count==8);
 assert(GBCheats_Install(NULL)==ESP_OK && Sends==10 && Count==0);
 P.RamCount=9;assert(GBCheats_Install(&P)==ESP_ERR_INVALID_ARG && Sends==10);
 P.RamCount=1;P.Ram[0].Offset=0x4000;assert(GBCheats_Install(&P)==ESP_ERR_INVALID_ARG && Sends==10);   /* ROM is the Game Genie's job */
 P.Ram[0].Offset=0xff40;assert(GBCheats_Install(&P)==ESP_ERR_INVALID_ARG);                              /* I/O registers */
 NoEngine=true;assert(GBCheats_Install(NULL)==ESP_ERR_INVALID_RESPONSE && Sends==10);NoEngine=false;   /* older GB core */
 puts("PASS: NES codes $8000-$FFFF, 16-code limit; GG clear/append acknowledgement, sequence rollover, wrong core, busy, dropped UART, bad count and bounds");
}
