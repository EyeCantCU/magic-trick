#include "custom_palettes.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { kPathSize = 96 };   /* file names longer than this are skipped */

static struct {
    char Name[kCustomPal_NameSize];
    uint64_t Colors[3];
} Loaded[kCustomPal_Max];
static unsigned LoadedCount;

static uint16_t Bgr555(const uint8_t *pRgb)
{
    return (uint16_t)((pRgb[0] >> 3) | ((pRgb[1] >> 3) << 5) | ((pRgb[2] >> 3) << 10));
}

bool CustomPal_Parse(const uint8_t *pData, size_t Size, uint64_t Out[3])
{
    static const uint8_t kFooter[5] = {0x81, 'A', 'P', 'G', 'B'};
    if (pData == NULL || Out == NULL || Size != kCustomPal_FileSize ||
        memcmp(pData + kCustomPal_FileSize - sizeof(kFooter), kFooter, sizeof(kFooter)))
        return false;
    for (unsigned Palette = 0; Palette < 3; ++Palette)
    {
        /* File colour 0 is the darkest; the core wants the darkest in bits 63-48 (see palette.c). */
        const uint8_t *pColors = pData + Palette * 12;
        Out[Palette] = ((uint64_t)Bgr555(pColors + 0) << 48) | ((uint64_t)Bgr555(pColors + 3) << 32) |
                       ((uint64_t)Bgr555(pColors + 6) << 16) | (uint64_t)Bgr555(pColors + 9);
    }
    return true;
}

void CustomPal_MakeName(const char *pFileName, char Out[kCustomPal_NameSize])
{
    size_t Length = 0;
    const char *pDot = strrchr(pFileName, '.');
    for (const char *p = pFileName; *p && p != pDot && Length + 1 < kCustomPal_NameSize; ++p)
    {
        const unsigned char Ch = (unsigned char)*p;
        Out[Length++] = Ch == '_' ? ' ' : (Ch < 0x20 || Ch > 0x7e) ? '?' : (char)toupper(Ch);
    }
    while (Length && Out[Length - 1] == ' ') --Length;
    Out[Length] = '\0';
    if (!Length) strcpy(Out, "CUSTOM");
}

static bool IsPaletteFile(const char *pName)
{
    const size_t Length = strlen(pName);
    /* "._name" files are macOS metadata twins on FAT cards. */
    return pName[0] != '.' && Length > 4 && Length < kPathSize && !strcasecmp(pName + Length - 4, ".pal");
}

unsigned CustomPal_LoadDir(const char *pDir)
{
    LoadedCount = 0;
    DIR *pFolder = pDir ? opendir(pDir) : NULL;
    if (pFolder == NULL) return 0;
    /* Keep the first kCustomPal_Max names in sort order (insertion into a short list). */
    char (*Names)[kPathSize] = calloc(kCustomPal_Max, kPathSize);
    unsigned Count = 0;
    if (Names != NULL)
    {
        struct dirent *pEntry;
        while ((pEntry = readdir(pFolder)) != NULL)
        {
            if (pEntry->d_type == DT_DIR || !IsPaletteFile(pEntry->d_name)) continue;
            unsigned At = Count;
            while (At > 0 && strcasecmp(pEntry->d_name, Names[At - 1]) < 0) --At;
            if (At >= kCustomPal_Max) continue;
            const unsigned Last = Count < kCustomPal_Max ? Count : kCustomPal_Max - 1;
            memmove(Names[At + 1], Names[At], (size_t)(Last - At) * kPathSize);
            strcpy(Names[At], pEntry->d_name);
            if (Count < kCustomPal_Max) ++Count;
        }
    }
    closedir(pFolder);
    for (unsigned I = 0; I < Count; ++I)
    {
        char Path[kPathSize + 64];
        uint8_t Data[kCustomPal_FileSize + 1];
        if (snprintf(Path, sizeof(Path), "%s/%s", pDir, Names[I]) >= (int)sizeof(Path)) continue;
        FILE *pFile = fopen(Path, "rb");
        if (pFile == NULL) continue;
        const size_t Size = fread(Data, 1, sizeof(Data), pFile);   /* one extra byte detects longer files */
        fclose(pFile);
        if (!CustomPal_Parse(Data, Size, Loaded[LoadedCount].Colors)) continue;
        CustomPal_MakeName(Names[I], Loaded[LoadedCount].Name);
        ++LoadedCount;
    }
    free(Names);
    return LoadedCount;
}

unsigned CustomPal_Count(void)
{
    return LoadedCount;
}

const char *CustomPal_Name(unsigned Index)
{
    return Index < LoadedCount ? Loaded[Index].Name : "";
}

uint64_t CustomPal_Color(unsigned Index, unsigned Type)
{
    return Index < LoadedCount && Type < 3 ? Loaded[Index].Colors[Type] : 0;
}
