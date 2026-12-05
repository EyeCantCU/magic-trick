/* Custom Game Boy palettes: Analogue Pocket APGB .pal parsing and the CHROMAGIC/PALETTES folder. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "custom_palettes.h"

/* A palette file: BG, OBJ0, OBJ1, Window (colour 0 darkest), LCD-off colour, footer. */
static void Make(uint8_t F[56], uint8_t Shift)
{
    static const uint8_t Shades[4][3] = {{0x00, 0x00, 0x00}, {0xff, 0x00, 0x00}, {0x00, 0xff, 0x00}, {0xff, 0xff, 0xff}};
    for (unsigned P = 0; P < 4; ++P)
        for (unsigned C = 0; C < 4; ++C)
            for (unsigned B = 0; B < 3; ++B) F[P * 12 + C * 3 + B] = Shades[C][B] >> (P == 1 ? Shift : 0);
    F[48] = F[49] = F[50] = 0xff;
    memcpy(F + 51, "\x81" "APGB", 5);
}

static void Write(const char *Path, const void *Data, size_t Size)
{
    FILE *File = fopen(Path, "wb"); assert(File && fwrite(Data, 1, Size, File) == Size && !fclose(File));
}

int main(void)
{
    uint8_t F[57]; uint64_t P[3];
    Make(F, 0);
    assert(CustomPal_Parse(F, 56, P));
    /* Darkest (black) in bits 63-48, then red (BGR555 0x001F), green (0x03E0), white (0x7FFF). */
    assert(P[0] == 0x0000001F03E07FFFull && P[2] == P[0]);
    Make(F, 1);   /* OBJ0 at half brightness */
    assert(CustomPal_Parse(F, 56, P) && P[1] == 0x0000000F01E03DEFull && P[0] == 0x0000001F03E07FFFull);
    assert(!CustomPal_Parse(F, 55, P) && !CustomPal_Parse(F, 57, P));
    F[52] = 'X'; assert(!CustomPal_Parse(F, 56, P)); F[52] = 'A';
    assert(!CustomPal_Parse(NULL, 56, P));

    char Name[kCustomPal_NameSize];
    CustomPal_MakeName("Kirby_Dream Land.pal", Name); assert(!strcmp(Name, "KIRBY DREAM LA"));
    CustomPal_MakeName("gold.PAL", Name); assert(!strcmp(Name, "GOLD"));
    CustomPal_MakeName(".pal", Name); assert(!strcmp(Name, "CUSTOM"));

    /* Folder: sorted by name, at most 16, bad and hidden files skipped. */
    const char *Dir = "palette-fixture";
    mkdir(Dir, 0700);
    char Path[128];
    Make(F, 0);
    for (unsigned I = 0; I < 18; ++I) { snprintf(Path, sizeof(Path), "%s/p%02u.pal", Dir, 17 - I); Write(Path, F, 56); }
    snprintf(Path, sizeof(Path), "%s/a short.pal", Dir); Write(Path, F, 55);      /* too short */
    snprintf(Path, sizeof(Path), "%s/._p00.pal", Dir); Write(Path, F, 56);         /* macOS twin */
    snprintf(Path, sizeof(Path), "%s/notes.txt", Dir); Write(Path, F, 56);
    assert(CustomPal_LoadDir(Dir) == 15);   /* the first 16 names include "a short.pal", which is skipped */
    assert(CustomPal_Count() == 15 && !strcmp(CustomPal_Name(0), "P00") && !strcmp(CustomPal_Name(14), "P14"));
    assert(CustomPal_Color(0, 0) == 0x0000001F03E07FFFull && CustomPal_Color(99, 0) == 0 && !strcmp(CustomPal_Name(99), ""));
    assert(CustomPal_LoadDir("no-such-folder") == 0 && CustomPal_Count() == 0);
    for (unsigned I = 0; I < 18; ++I) { snprintf(Path, sizeof(Path), "%s/p%02u.pal", Dir, I); unlink(Path); }
    snprintf(Path, sizeof(Path), "%s/a short.pal", Dir); unlink(Path);
    snprintf(Path, sizeof(Path), "%s/._p00.pal", Dir); unlink(Path);
    snprintf(Path, sizeof(Path), "%s/notes.txt", Dir); unlink(Path);
    rmdir(Dir);
    return 0;
}
