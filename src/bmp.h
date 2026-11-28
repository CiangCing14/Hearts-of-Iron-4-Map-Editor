#pragma once
// Minimal BMP reader/writer for the formats used by Hearts of Iron IV:
//   24-bit RGB (provinces) and 8-bit indexed (terrain, heightmap, rivers).
// All images are kept in top-down order internally.  The writer emits
// bottom-up BI_RGB files exactly like the ones shipped with the game.

#include <cstdint>
#include <vector>
#include <QString>

struct Bmp24 {
    int w = 0, h = 0;
    std::vector<uint32_t> px;   // 0x00RRGGBB, row major, top-down
};

struct Bmp8 {
    int w = 0, h = 0;
    std::vector<uint8_t> idx;   // row major, top-down
    std::vector<uint32_t> pal;  // 0x00RRGGBB entries
    int palCount = 0;           // palette entries actually stored in the file
};

bool bmpLoad24(const QString &path, Bmp24 &out, QString *err);
bool bmpLoad8(const QString &path, Bmp8 &out, QString *err);
bool bmpSave24(const QString &path, const Bmp24 &in, QString *err);
bool bmpSave8(const QString &path, const Bmp8 &in, QString *err);
