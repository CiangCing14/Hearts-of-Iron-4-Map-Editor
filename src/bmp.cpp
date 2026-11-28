#include "bmp.h"

#include <QFile>
#include <QByteArray>
#include <cstring>
#include <cstdlib>

static inline uint16_t rd16(const uchar *p) { return uint16_t(p[0] | (p[1] << 8)); }
static inline uint32_t rd32(const uchar *p)
{
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
static inline int32_t rd32s(const uchar *p) { return int32_t(rd32(p)); }

static inline void wr16(QByteArray &b, uint16_t v)
{
    b.append(char(v & 0xff));
    b.append(char((v >> 8) & 0xff));
}
static inline void wr32(QByteArray &b, uint32_t v)
{
    b.append(char(v & 0xff));
    b.append(char((v >> 8) & 0xff));
    b.append(char((v >> 16) & 0xff));
    b.append(char((v >> 24) & 0xff));
}

struct Header {
    uint32_t dataOff = 0;
    int w = 0, h = 0;
    int bpp = 0;
    uint32_t compression = 0;
    uint32_t clrUsed = 0;
    uint32_t hdrSize = 0;
};

static bool readHeader(const QByteArray &d, Header &h, QString *err)
{
    auto fail = [err](const QString &s) {
        if (err) *err = s;
        return false;
    };
    if (d.size() < 54) return fail("文件太小，不是有效的 BMP");
    if (d[0] != 'B' || d[1] != 'M') return fail("文件头不是 BM，不是 BMP 文件");
    h.dataOff = rd32((const uchar *)d.constData() + 10);
    h.hdrSize = rd32((const uchar *)d.constData() + 14);
    if (h.hdrSize < 40) return fail("不支持的 BMP 信息头");
    h.w = rd32s((const uchar *)d.constData() + 18);
    int rawH = rd32s((const uchar *)d.constData() + 22);
    h.h = rawH < 0 ? -rawH : rawH;
    h.bpp = rd16((const uchar *)d.constData() + 28);
    h.compression = rd32((const uchar *)d.constData() + 30);
    h.clrUsed = rd32((const uchar *)d.constData() + 46);
    if (h.w <= 0 || h.h <= 0) return fail("BMP 尺寸无效");
    if (h.compression != 0) return fail("不支持压缩的 BMP（仅支持 BI_RGB）");
    if (h.bpp != 8 && h.bpp != 24) return fail(QString("不支持的位深 %1（仅支持 8/24 位）").arg(h.bpp));
    if (h.w > 100000 || h.h > 100000) return fail("BMP 尺寸异常");
    return true;
}

bool bmpLoad24(const QString &path, Bmp24 &out, QString *err)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (err) *err = QString("无法打开 %1: %2").arg(path, f.errorString());
        return false;
    }
    const QByteArray d = f.readAll();
    Header hd;
    if (!readHeader(d, hd, err)) return false;
    if (hd.bpp != 24) {
        if (err) *err = QString("期望 24 位 BMP，实际为 %1 位").arg(hd.bpp);
        return false;
    }
    const int stride = ((hd.w * 24 + 31) / 32) * 4;
    if (int64_t(hd.dataOff) + int64_t(stride) * hd.h > d.size()) {
        if (err) *err = "BMP 数据被截断";
        return false;
    }
    out.w = hd.w;
    out.h = hd.h;
    out.px.resize(size_t(hd.w) * hd.h);
    const uchar *base = (const uchar *)d.constData();
    const int rawH = rd32s(base + 22);
    for (int y = 0; y < hd.h; ++y) {
        int srcRow = (rawH > 0) ? (hd.h - 1 - y) : y;   // positive height = bottom-up
        const uchar *sp = base + hd.dataOff + size_t(srcRow) * stride;
        uint32_t *dp = out.px.data() + size_t(y) * hd.w;
        for (int x = 0; x < hd.w; ++x) {
            dp[x] = (uint32_t(sp[x * 3 + 2]) << 16) | (uint32_t(sp[x * 3 + 1]) << 8) | sp[x * 3];
        }
    }
    return true;
}

bool bmpLoad8(const QString &path, Bmp8 &out, QString *err)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (err) *err = QString("无法打开 %1: %2").arg(path, f.errorString());
        return false;
    }
    const QByteArray d = f.readAll();
    Header hd;
    if (!readHeader(d, hd, err)) return false;
    if (hd.bpp != 8) {
        if (err) *err = QString("期望 8 位 BMP，实际为 %1 位").arg(hd.bpp);
        return false;
    }
    uint32_t ncol = hd.clrUsed ? hd.clrUsed : 256;
    if (ncol > 256) ncol = 256;
    const uchar *base = (const uchar *)d.constData();
    uint32_t palOff = 14 + hd.hdrSize;
    if (int64_t(palOff) + int64_t(ncol) * 4 > d.size()) {
        if (err) *err = "BMP 调色板被截断";
        return false;
    }
    out.pal.assign(256, 0);
    out.palCount = int(ncol);
    for (uint32_t i = 0; i < ncol; ++i) {
        const uchar *p = base + palOff + i * 4;
        out.pal[i] = (uint32_t(p[2]) << 16) | (uint32_t(p[1]) << 8) | p[0];
    }
    const int stride = ((hd.w * 8 + 31) / 32) * 4;
    if (int64_t(hd.dataOff) + int64_t(stride) * hd.h > d.size()) {
        if (err) *err = "BMP 数据被截断";
        return false;
    }
    out.w = hd.w;
    out.h = hd.h;
    out.idx.resize(size_t(hd.w) * hd.h);
    const int rawH = rd32s(base + 22);
    for (int y = 0; y < hd.h; ++y) {
        int srcRow = (rawH > 0) ? (hd.h - 1 - y) : y;
        const uchar *sp = base + hd.dataOff + size_t(srcRow) * stride;
        memcpy(out.idx.data() + size_t(y) * hd.w, sp, hd.w);
    }
    return true;
}

static bool writeAll(QFile &f, const QByteArray &b, QString *err)
{
    if (f.write(b) != b.size()) {
        if (err) *err = QString("写入失败: %1").arg(f.errorString());
        return false;
    }
    return true;
}

bool bmpSave24(const QString &path, const Bmp24 &in, QString *err)
{
    if (in.w <= 0 || in.h <= 0 || in.px.size() < size_t(in.w) * in.h) {
        if (err) *err = "内部图像数据无效";
        return false;
    }
    const int stride = ((in.w * 24 + 31) / 32) * 4;
    const uint32_t dataSize = uint32_t(stride) * uint32_t(in.h);
    QByteArray hdr;
    hdr.append('B');
    hdr.append('M');
    wr32(hdr, 54 + dataSize);
    wr16(hdr, 0);
    wr16(hdr, 0);
    wr32(hdr, 54);
    wr32(hdr, 40);
    wr32(hdr, uint32_t(in.w));
    wr32(hdr, uint32_t(in.h));
    wr16(hdr, 1);
    wr16(hdr, 24);
    wr32(hdr, 0);
    wr32(hdr, dataSize);
    wr32(hdr, 2835);
    wr32(hdr, 2835);
    wr32(hdr, 0);
    wr32(hdr, 0);

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (err) *err = QString("无法写入 %1: %2").arg(path, f.errorString());
        return false;
    }
    if (!writeAll(f, hdr, err)) return false;
    QByteArray row(stride, '\0');
    for (int y = in.h - 1; y >= 0; --y) {           // bottom-up
        const uint32_t *sp = in.px.data() + size_t(y) * in.w;
        uchar *dp = (uchar *)row.data();
        for (int x = 0; x < in.w; ++x) {
            uint32_t c = sp[x];
            dp[x * 3 + 0] = uchar(c & 0xff);
            dp[x * 3 + 1] = uchar((c >> 8) & 0xff);
            dp[x * 3 + 2] = uchar((c >> 16) & 0xff);
        }
        if (!writeAll(f, row, err)) return false;
    }
    f.close();
    return true;
}

bool bmpSave8(const QString &path, const Bmp8 &in, QString *err)
{
    if (in.w <= 0 || in.h <= 0 || in.idx.size() < size_t(in.w) * in.h) {
        if (err) *err = "内部图像数据无效";
        return false;
    }
    int ncol = in.palCount > 0 ? in.palCount : 256;
    if (ncol < 2) ncol = 2;
    if (ncol > 256) ncol = 256;
    const int stride = ((in.w * 8 + 31) / 32) * 4;
    const uint32_t dataSize = uint32_t(stride) * uint32_t(in.h);
    const uint32_t palBytes = uint32_t(ncol) * 4;
    const uint32_t off = 54 + palBytes;

    QByteArray hdr;
    hdr.append('B');
    hdr.append('M');
    wr32(hdr, off + dataSize);
    wr16(hdr, 0);
    wr16(hdr, 0);
    wr32(hdr, off);
    wr32(hdr, 40);
    wr32(hdr, uint32_t(in.w));
    wr32(hdr, uint32_t(in.h));
    wr16(hdr, 1);
    wr16(hdr, 8);
    wr32(hdr, 0);
    wr32(hdr, dataSize);
    wr32(hdr, 2835);
    wr32(hdr, 2835);
    wr32(hdr, uint32_t(ncol));
    wr32(hdr, uint32_t(ncol));
    for (int i = 0; i < ncol; ++i) {
        uint32_t c = (i < int(in.pal.size())) ? in.pal[i] : 0;
        hdr.append(char(c & 0xff));
        hdr.append(char((c >> 8) & 0xff));
        hdr.append(char((c >> 16) & 0xff));
        hdr.append(char(0));
    }

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (err) *err = QString("无法写入 %1: %2").arg(path, f.errorString());
        return false;
    }
    if (!writeAll(f, hdr, err)) return false;
    QByteArray row(stride, '\0');
    for (int y = in.h - 1; y >= 0; --y) {
        memcpy(row.data(), in.idx.data() + size_t(y) * in.w, in.w);
        if (!writeAll(f, row, err)) return false;
    }
    f.close();
    return true;
}
