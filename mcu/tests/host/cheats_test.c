#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "cheats.h"
#include "sd_card.h"
#include "nvs.h"
static uint8_t ROM[32768], Blob[272], Pending[272];
static size_t BlobSize, PendingSize;
static bool Stored, NvsFail, Mounted, UnmountFail, PendingErase;
static unsigned Writes;
static sdmmc_card_t Card;
static void Put(uint8_t *P,uint32_t V) { for(unsigned I=0;I<4;++I) P[I]=V>>(I*8); }
esp_err_t SDCard_Mount(sdmmc_card_t **Out) { assert(!Mounted); Mounted=true; *Out=&Card; return ESP_OK; }
esp_err_t SDCard_Unmount(sdmmc_card_t *C) { assert(Mounted && C==&Card); Mounted=false; return UnmountFail?ESP_FAIL:ESP_OK; }
esp_err_t nvs_open(const char *N,nvs_open_mode_t M,nvs_handle_t *H) { assert(!strcmp(N,"cheats")); *H=1; return ESP_OK; }
esp_err_t nvs_get_blob(nvs_handle_t H,const char *Key,void *B,size_t *Size) { assert(H==1 && Key[0]=='c' && *Size>=272); if(!Stored) return ESP_ERR_NVS_NOT_FOUND; memcpy(B,Blob,BlobSize); *Size=BlobSize; return ESP_OK; }
esp_err_t nvs_set_blob(nvs_handle_t H,const char *Key,const void *B,size_t Size) { assert(H==1 && Key[0]=='c' && Size>=17 && Size<=272 && !Mounted); memcpy(Pending,B,Size); PendingSize=Size; PendingErase=false; return ESP_OK; }
esp_err_t nvs_erase_key(nvs_handle_t H,const char *Key) { assert(H==1 && Key[0]=='c' && !Mounted); if(!Stored) return ESP_ERR_NVS_NOT_FOUND; PendingErase=true; return ESP_OK; }
esp_err_t nvs_commit(nvs_handle_t H) { assert(H==1); if(NvsFail) return ESP_FAIL; if(PendingErase) { Stored=false; PendingErase=false; } else { memcpy(Blob,Pending,PendingSize); BlobSize=PendingSize; Stored=true; } ++Writes; return ESP_OK; }
void nvs_close(nvs_handle_t H) { assert(H==1); }
static const char *Rom=CHEAT_ROM_ROOT "Game.gb", *Pack=CHEAT_PACK_ROOT "Game.gb.cmc";
static void Write(const char *Path,const void *Data,size_t N) { FILE *F=fopen(Path,"wb"); assert(F && fwrite(Data,1,N,F)==N && !fclose(F)); }
static bool GGPack, NesPack, RamMode;   /* RamMode: option 2 is a GameShark / Action Replay RAM code */
static void MakePack(void) {
    uint8_t B[32+3*104+3*8]={0}; memcpy(B,"CMCH",4); Put(B+4,NesPack?3:GGPack?2:1); Put(B+8,sizeof(ROM)); Put(B+12,Cheats_CRC32(0,ROM,sizeof(ROM))); Put(B+16,3); Put(B+20,3);
    const char *Names[]={"Infinite lives","Start with 99 lives","Infinite health"};
    for(unsigned I=0;I<3;++I) { uint8_t *E=B+32+104*I; strcpy((char *)E,Names[I]); Put(E+96,I); E[100]=1; uint8_t *P=B+32+3*104+8*I; Put(P,(I==2?0x2400:0x200)|(NesPack?0x8000:0)); P[4]=0; P[5]=I+1;P[6]=GGPack||NesPack?1:0;
        if(RamMode && I==1) { Put(P,GGPack?0xc538:0xc0a0); P[4]=0; P[5]=GGPack?9:0x63; P[6]=GGPack?0:2; } }
    Put(B+24,Cheats_CRC32(0,B+32,sizeof(B)-32)); Write(Pack,B,sizeof(B));
}
int main(void) {
    assert(Cheats_CRC32(0,"123456789",9)==0xcbf43926);
    assert(Cheats_CRC32(Cheats_CRC32(0,"1234",4),"56789",5)==0xcbf43926);
    mkdir("cheat-fixture",0700); mkdir(CHEAT_ROM_ROOT,0700); mkdir(CHEAT_PACK_ROOT,0700);
    Write(Rom,ROM,sizeof(ROM)); unlink(Pack);
    CheatPlan_t P; FILE *F=fopen(Rom,"rb"); assert(F);
    assert(Cheats_Prepare(Rom,F,&P)==ESP_OK && !P.Count); Cheats_Free(&P);
    CheatBadge_t Badge={true,true};
    assert(Cheats_Badge(Rom,&Badge)==ESP_OK && !Badge.Available && !Badge.Enabled);
    MakePack(); CheatView_t V;
    assert(Cheats_Badge(Rom,&Badge)==ESP_OK && Badge.Available && !Badge.Enabled && !Writes);
    assert(Cheats_Menu(kCheatOpen,Rom,0,&V)==ESP_OK && V.Count==4 && V.Enabled==0);
    assert(Cheats_Prepare(Rom,F,&P)==ESP_OK && !P.Count); Cheats_Free(&P);
    assert(Cheats_Menu(kCheatToggle,NULL,1,&V)==ESP_OK && V.Enabled==1 && Writes==1);
    assert(BlobSize==17 && !memcmp(Blob,"CMS2",4));   /* 3 options: one byte of bits, not 256 */
    assert(Cheats_Badge(Rom,&Badge)==ESP_OK && Badge.Available && Badge.Enabled && Writes==1);
    Cheats_Close(); assert(Cheats_Menu(kCheatOpen,Rom,0,&V)==ESP_OK && V.Enabled==1);
    assert(!fseek(F,123,SEEK_SET)); assert(Cheats_Prepare(Rom,F,&P)==ESP_OK && P.Count==1 && ftell(F)==123);
    uint8_t Data[1024]={0}; assert(Cheats_Apply(&P,0,Data,sizeof(Data))==ESP_OK && Data[0x200]==1);
    assert(Cheats_Apply(&P,0,Data,sizeof(Data))==ESP_ERR_INVALID_CRC); Cheats_Free(&P);
    assert(Cheats_Menu(kCheatToggle,NULL,2,&V)==ESP_ERR_INVALID_STATE && Writes==1);
    assert(Cheats_Menu(kCheatView,NULL,1,&V)==ESP_OK && V.Enabled==1);
    UnmountFail=true; assert(Cheats_Menu(kCheatToggle,NULL,3,&V)==ESP_FAIL && Writes==1); UnmountFail=false;
    assert(Cheats_Menu(kCheatView,NULL,1,&V)==ESP_OK && V.Enabled==1);
    NvsFail=true; assert(Cheats_Menu(kCheatToggle,NULL,3,&V)==ESP_FAIL); NvsFail=false;
    assert(Cheats_Menu(kCheatView,NULL,1,&V)==ESP_OK && V.Enabled==1);
    assert(Cheats_Menu(kCheatToggle,NULL,3,&V)==ESP_OK && V.Enabled==2);
    assert(Cheats_Prepare(Rom,F,&P)==ESP_OK && P.Count==2 && P.Patches[0].Offset==0x200 && P.Patches[1].Offset==0x2400); Cheats_Free(&P);
    assert(Cheats_Menu(kCheatDisableAll,NULL,0,&V)==ESP_OK && V.Enabled==0 && !Stored);   /* nothing on: no record */
    Cheats_Close(); assert(Cheats_Menu(kCheatOpen,Rom,0,&V)==ESP_OK && V.Enabled==0);
    unsigned Prior=Writes; assert(Cheats_Menu(kCheatDisableAll,NULL,0,&V)==ESP_OK && Writes==Prior);
    assert(Cheats_Menu(kCheatToggle,NULL,1,&V)==ESP_OK);
    Blob[BlobSize-2]^=1; assert(Cheats_Prepare(Rom,F,&P)==ESP_ERR_INVALID_CRC && !P.Count); Blob[BlobSize-2]^=1;
    /* A selection saved by older firmware (CMS1: 48 bytes, 256 bits) still applies. */
    { uint8_t Saved[272]; size_t SavedSize=BlobSize; memcpy(Saved,Blob,sizeof(Saved));
      uint8_t Old[48]={0}; memcpy(Old,"CMS1",4); memcpy(Old+4,Blob+4,8); memcpy(Old+12,Blob+12,BlobSize-16); Put(Old+44,Cheats_CRC32(0,Old,44));
      memcpy(Blob,Old,48); BlobSize=48;
      assert(Cheats_Prepare(Rom,F,&P)==ESP_OK && P.Count==1); Cheats_Free(&P);
      Old[44]^=1; memcpy(Blob,Old,48); assert(Cheats_Prepare(Rom,F,&P)==ESP_ERR_INVALID_CRC && !P.Count);
      memcpy(Blob,Saved,sizeof(Saved)); BlobSize=SavedSize; }
    assert(!fclose(F)); ROM[0x200]=99; Write(Rom,ROM,sizeof(ROM)); F=fopen(Rom,"rb"); assert(F);
    assert(Cheats_Prepare(Rom,F,&P)==ESP_ERR_INVALID_CRC && !P.Count); assert(!fclose(F));
    assert(Cheats_Menu(kCheatOpen,Rom,0,&V)==ESP_ERR_INVALID_CRC);
    ROM[0x200]=0; Write(Rom,ROM,sizeof(ROM));
    FILE *Bad=fopen(Pack,"r+b"); assert(Bad && !fseek(Bad,-1,SEEK_END) && fputc(1,Bad)!=EOF && !fclose(Bad));
    assert(Cheats_Menu(kCheatOpen,Rom,0,&V)==ESP_ERR_INVALID_CRC);
    MakePack(); Bad=fopen(Pack,"r+b"); assert(Bad); uint8_t Huge[4]={255,255,255,255}; assert(!fseek(Bad,16,SEEK_SET) && fwrite(Huge,1,4,Bad)==4 && !fclose(Bad));
    assert(Cheats_Menu(kCheatOpen,Rom,0,&V)==ESP_ERR_INVALID_SIZE);
    assert(Cheats_Badge(Rom,&Badge)==ESP_ERR_INVALID_SIZE && !Badge.Available);
    assert(!Mounted); unlink(Pack); unlink(Rom);
    Rom=CHEAT_ROM_ROOT "Game.gg";Pack=CHEAT_PACK_ROOT "Game.gg.cmc";GGPack=true;Stored=false;
    Write(Rom,ROM,sizeof(ROM));MakePack();
    assert(Cheats_Menu(kCheatOpen,Rom,0,&V)==ESP_OK);
    assert(Cheats_Menu(kCheatToggle,NULL,1,&V)==ESP_OK);
    F=fopen(Rom,"rb");assert(F);
    assert(Cheats_Prepare(Rom,F,&P)==ESP_OK && P.GameGear && P.Count==1 && P.Patches[0].Compare);
    memset(Data,0,sizeof(Data));assert(Cheats_Apply(&P,0,Data,sizeof(Data))==ESP_ERR_NOT_SUPPORTED && Data[0x200]==0);
    Cheats_Free(&P);fclose(F);
    GGPack=false;MakePack();assert(Cheats_Menu(kCheatOpen,Rom,0,&V)==ESP_ERR_INVALID_ARG);
    unlink(Pack);unlink(Rom);
    /* NES (CMCH v3): CPU-address codes $8000-$FFFF for the NES core's engine; a v3 pack only fits .nes. */
    Rom=CHEAT_ROM_ROOT "Game.nes";Pack=CHEAT_PACK_ROOT "Game.nes.cmc";NesPack=true;Stored=false;
    Write(Rom,ROM,sizeof(ROM));MakePack();
    assert(Cheats_Badge(Rom,&Badge)==ESP_OK && Badge.Available && !Badge.Enabled);
    assert(Cheats_Menu(kCheatOpen,Rom,0,&V)==ESP_OK && V.Count==4);
    assert(Cheats_Menu(kCheatToggle,NULL,1,&V)==ESP_OK && Cheats_Menu(kCheatToggle,NULL,3,&V)==ESP_OK && V.Enabled==2);
    F=fopen(Rom,"rb");assert(F);
    assert(Cheats_Prepare(Rom,F,&P)==ESP_OK && P.Nes && !P.GameGear && P.Count==2);
    assert(P.Patches[0].Offset==0x8200 && P.Patches[0].Value==1 && P.Patches[0].Compare && P.Patches[1].Offset==0xa400);
    memset(Data,0,sizeof(Data));assert(Cheats_Apply(&P,0,Data,sizeof(Data))==ESP_ERR_NOT_SUPPORTED);
    Cheats_Free(&P);fclose(F);
    NesPack=false;MakePack();assert(Cheats_Menu(kCheatOpen,Rom,0,&V)==ESP_ERR_INVALID_ARG);   /* GB pack on .nes */
    NesPack=true;MakePack();Rom=CHEAT_ROM_ROOT "Game.gb";Write(Rom,ROM,sizeof(ROM));
    rename(CHEAT_PACK_ROOT "Game.nes.cmc",CHEAT_PACK_ROOT "Game.gb.cmc");Pack=CHEAT_PACK_ROOT "Game.gb.cmc";
    assert(Cheats_Menu(kCheatOpen,Rom,0,&V)==ESP_ERR_INVALID_ARG);                           /* NES pack on .gb */
    unlink(Pack);unlink(Rom);unlink(CHEAT_ROM_ROOT "Game.nes");NesPack=false;
    /* Game Boy GameShark: flag-2 patches become RAM codes for the core, not ROM patches. */
    Rom=CHEAT_ROM_ROOT "Game.gb";Pack=CHEAT_PACK_ROOT "Game.gb.cmc";RamMode=true;Stored=false;
    Write(Rom,ROM,sizeof(ROM));MakePack();
    assert(Cheats_Menu(kCheatOpen,Rom,0,&V)==ESP_OK && Cheats_Menu(kCheatToggle,NULL,2,&V)==ESP_OK && Cheats_Menu(kCheatToggle,NULL,3,&V)==ESP_OK);
    F=fopen(Rom,"rb");assert(F);
    assert(Cheats_Prepare(Rom,F,&P)==ESP_OK && !P.GameGear && !P.Nes && P.Count==1 && P.Patches[0].Offset==0x2400);
    assert(P.RamCount==1 && P.Ram[0].Offset==0xc0a0 && P.Ram[0].Value==0x63 && !P.Ram[0].Compare);
    memset(Data,0,sizeof(Data));assert(Cheats_Apply(&P,0,Data,sizeof(Data))==ESP_OK);   /* RAM codes never touch the ROM */
    Cheats_Free(&P);fclose(F);unlink(Pack);unlink(Rom);
    /* Game Gear Action Replay: a RAM address without a compare byte, sent with the Game Genie codes. */
    Rom=CHEAT_ROM_ROOT "Game.gg";Pack=CHEAT_PACK_ROOT "Game.gg.cmc";GGPack=true;Stored=false;
    Write(Rom,ROM,sizeof(ROM));MakePack();
    assert(Cheats_Menu(kCheatOpen,Rom,0,&V)==ESP_OK && Cheats_Menu(kCheatToggle,NULL,2,&V)==ESP_OK);
    F=fopen(Rom,"rb");assert(F);
    assert(Cheats_Prepare(Rom,F,&P)==ESP_OK && P.GameGear && P.Count==1 && P.Patches[0].Offset==0xc538 && P.Patches[0].Value==9 && !P.Patches[0].Compare);
    Cheats_Free(&P);fclose(F);unlink(Pack);unlink(Rom);GGPack=false;RamMode=false;
    puts("PASS: exact ROM identity, grouped/conflicting patches, persistent toggles, disable all, failed commit, corrupt packs/settings, original ROM unchanged");
}
