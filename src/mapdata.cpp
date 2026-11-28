#include "mapdata.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QRandomGenerator>
#include <QSet>
#include <QQueue>
#include <QTextStream>
#include <algorithm>
#include <cstring>

// ---------------------------------------------------------------------------
// small Clausewitz tokenizer
// ---------------------------------------------------------------------------
static QStringList tokenize(const QString &text)
{
    QStringList t;
    const int n = text.size();
    int i = 0;
    while (i < n) {
        const QChar c = text[i];
        if (c == '#') {
            while (i < n && text[i] != '\n') ++i;
            continue;
        }
        if (c.isSpace()) {
            ++i;
            continue;
        }
        if (c == '"') {
            int j = text.indexOf('"', i + 1);
            if (j < 0) j = n;
            t << text.mid(i + 1, j - i - 1);
            i = j + 1;
            continue;
        }
        if (c == '{' || c == '}' || c == '=' || c == '<' || c == '>') {
            if ((c == '<' || c == '>') && i + 1 < n && text[i + 1] == '=') {
                t << QString(c) + "=";
                i += 2;
                continue;
            }
            t << QString(c);
            ++i;
            continue;
        }
        int j = i;
        while (j < n && !text[j].isSpace() &&
               !QStringLiteral("{}#\"=<>").contains(text[j]))
            ++j;
        t << text.mid(i, j - i);
        i = j;
    }
    return t;
}

static int toInt(const QString &s, int def = 0)
{
    bool ok = false;
    int v = s.toInt(&ok);
    return ok ? v : def;
}

// A recursive-descent reader over the flat token list.  Clausewitz files are
// mostly "key = value" and "key = { ... }" pairs.
struct Cw {
    QStringList t;
    int i = 0;
    bool eof() const { return i >= t.size(); }
    QString peek(int off = 0) const { return i + off < t.size() ? t[i + off] : QString(); }
    QString next() { return i < t.size() ? t[i++] : QString(); }
    bool eat(const QString &s)
    {
        if (peek() == s) {
            ++i;
            return true;
        }
        return false;
    }
    void skipBlock()
    {
        if (!eat("{")) return;
        int depth = 1;
        while (!eof() && depth > 0) {
            const QString s = next();
            if (s == "{") ++depth;
            else if (s == "}") --depth;
        }
    }
    // Reads the value that follows "=" into a list of scalar tokens.
    QStringList readValues()
    {
        QStringList v;
        if (peek() == "{") {
            next();
            int depth = 1;
            while (!eof() && depth > 0) {
                QString s = next();
                if (s == "{") ++depth;
                else if (s == "}") --depth;
                else if (depth == 1) v << s;
            }
        } else {
            if (!eof()) v << next();
        }
        return v;
    }
};

bool parseTerrainFile(const QString &path, QVector<TerrainEntry> &entries,
                      QHash<QString, TerrainCategory> &categories, QString *err)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (err) *err = QString("无法打开地形定义 %1").arg(path);
        return false;
    }
    QString text = QString::fromUtf8(f.readAll());
    if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);
    Cw cw{tokenize(text)};

    bool gotCats = false, gotTerrain = false;
    while (!cw.eof()) {
        const QString key = cw.next();
        if (cw.peek() != "=") continue;
        cw.next();
        if (key == "categories" && cw.peek() == "{") {
            cw.next();
            while (!cw.eof() && cw.peek() != "}") {
                const QString name = cw.next();
                if (!cw.eat("=")) { cw.skipBlock(); continue; }
                if (cw.peek() != "{") { cw.readValues(); continue; }
                cw.next();
                TerrainCategory cat;
                cat.name = name;
                while (!cw.eof() && cw.peek() != "}") {
                    const QString k = cw.next();
                    if (k == "}") break;
                    if (!cw.eat("=")) {
                        cw.skipBlock();
                        continue;
                    }
                    if (k == "color" && cw.peek() == "{") {
                        QStringList v = cw.readValues();
                        if (v.size() >= 3)
                            cat.color = MapData::rgb(toInt(v[0]), toInt(v[1]), toInt(v[2]));
                    } else if (k == "is_water") {
                        const QString v = cw.peek() == "{" ? QString() : cw.next();
                        cat.isWater = (v == "yes");
                    } else if (k == "movement_cost") {
                        const QString v = cw.next();
                        cat.movementCost = v.toDouble();
                    } else {
                        cw.readValues();
                    }
                }
                cw.eat("}");
                categories.insert(cat.name, cat);
                gotCats = true;
            }
            cw.eat("}");
        } else if (key == "terrain" && cw.peek() == "{") {
            cw.next();
            while (!cw.eof() && cw.peek() != "}") {
                const QString name = cw.next();
                if (!cw.eat("=")) { cw.skipBlock(); continue; }
                if (cw.peek() != "{") { cw.readValues(); continue; }
                cw.next();
                TerrainEntry e;
                e.name = name;
                while (!cw.eof() && cw.peek() != "}") {
                    const QString k = cw.next();
                    if (k == "}") break;
                    if (!cw.eat("=")) {
                        cw.skipBlock();
                        continue;
                    }
                    if (k == "type") {
                        e.type = cw.next();
                    } else if (k == "color") {
                        QStringList v = cw.readValues();
                        if (!v.isEmpty()) e.colorIndex = toInt(v[0]);
                    } else if (k == "spawn_city") {
                        const QString v = cw.next();
                        e.spawnCity = (v == "yes");
                    } else if (k == "perm_snow") {
                        const QString v = cw.next();
                        e.permSnow = (v == "yes");
                    } else {
                        cw.readValues();
                    }
                }
                cw.eat("}");
                entries << e;
                gotTerrain = true;
            }
            cw.eat("}");
        } else {
            cw.skipBlock();
        }
    }
    if (!gotCats || !gotTerrain) {
        if (err) *err = "地形定义文件结构无法识别";
        return false;
    }
    std::sort(entries.begin(), entries.end(), [](const TerrainEntry &a, const TerrainEntry &b) {
        return a.colorIndex < b.colorIndex;
    });
    return true;
}

// ---------------------------------------------------------------------------
// MapData
// ---------------------------------------------------------------------------
void MapData::clear()
{
    width = height = 0;
    idAt.clear();
    terrainBmp = Bmp8();
    heightBmp = Bmp8();
    riverBmp = Bmp8();
    defs.clear();
    colorToId.clear();
    maxId = 0;
    terrainEntries.clear();
    terrainByIndex.clear();
    categories.clear();
    continents.clear();
    regions.clear();
    provToRegion.clear();
    states.clear();
    stateIndex.clear();
    provState.clear();
    statesDir.clear();
    countries.clear();
    countryIndex.clear();
    countriesHistoryDir.clear();
    currentDate = QDate(1936, 1, 1);
    stateOwnerAt.clear();
    stateControllerAt.clear();
    stats.clear();
    sourceDir.clear();
    gameRoot.clear();
    defaultMapText.clear();
    loadWarnings.clear();
    dirty = false;
    loaded = false;
    m_undo.clear();
    m_undoPos = 0;
    m_undoBytes = 0;
    m_recording = false;
}

const ProvinceDef *MapData::def(int id) const
{
    auto it = defs.constFind(id);
    return it == defs.constEnd() ? nullptr : &it.value();
}

ProvinceDef *MapData::def(int id)
{
    auto it = defs.find(id);
    return it == defs.end() ? nullptr : &it.value();
}

uint32_t MapData::colorOf(int id) const
{
    const ProvinceDef *d = def(id);
    return d ? d->color : 0xFF00FF;
}

QString MapData::terrainNameAtIndex(int idx) const
{
    auto it = terrainByIndex.constFind(idx);
    return it != terrainByIndex.constEnd() ? it->type : QString("unknown");
}

QVector<int> MapData::ids() const
{
    QVector<int> v;
    v.reserve(defs.size());
    for (auto it = defs.constBegin(); it != defs.constEnd(); ++it) v << it.key();
    std::sort(v.begin(), v.end());
    return v;
}

int MapData::provinceAt(int x, int y) const
{
    if (x < 0 || y < 0 || x >= width || y >= height) return -1;
    return int(idAt[size_t(y) * width + x]);
}

QRect MapData::provinceBBox(int id) const
{
    auto it = stats.constFind(id);
    if (it == stats.constEnd() || !it->valid()) return QRect();
    return QRect(QPoint(it->minX, it->minY), QPoint(it->maxX, it->maxY));
}

QPoint MapData::provinceCenter(int id) const
{
    auto it = stats.constFind(id);
    return it == stats.constEnd() ? QPoint(width / 2, height / 2) : it->center();
}

int MapData::pixelCount(int id) const
{
    auto it = stats.constFind(id);
    return it == stats.constEnd() ? 0 : it->count;
}

QString MapData::provinceTitle(int id) const
{
    const ProvinceDef *d = def(id);
    if (!d) return QString("地块 %1（未定义）").arg(id);
    QString kind = d->lake ? "湖泊" : (d->sea ? "海洋" : "陆地");
    return QString("地块 %1 · %2 · %3").arg(id).arg(kind, d->terrain);
}

QString MapData::regionName(int regionId) const
{
    for (const StrategicRegion &r : regions)
        if (r.id == regionId) return r.name;
    return QString("战略区 %1").arg(regionId);
}

QVector<int> MapData::neighborProvinces(int id) const
{
    QSet<int> s;
    for (int y = 0; y < height; ++y) {
        const uint32_t *row = idAt.data() + size_t(y) * width;
        for (int x = 0; x < width; ++x) {
            if (int(row[x]) != id) continue;
            if (x > 0 && row[x - 1] != uint32_t(id)) s.insert(int(row[x - 1]));
            if (x + 1 < width && row[x + 1] != uint32_t(id)) s.insert(int(row[x + 1]));
            if (y > 0) {
                uint32_t up = idAt[size_t(y - 1) * width + x];
                if (up != uint32_t(id)) s.insert(int(up));
            }
            if (y + 1 < height) {
                uint32_t dn = idAt[size_t(y + 1) * width + x];
                if (dn != uint32_t(id)) s.insert(int(dn));
            }
        }
    }
    QVector<int> v(s.begin(), s.end());
    std::sort(v.begin(), v.end());
    return v;
}

int MapData::findUnusedColor() const
{
    // Deterministic pseudo-random walk over the 24-bit space, avoiding the
    // classic "reserved" colours (black and pure magenta used as error colour).
    uint32_t seed = 0x2F6E2B1u + uint32_t(defs.size() * 2654435761u);
    for (int attempt = 0; attempt < 200000; ++attempt) {
        seed = seed * 1664525u + 1013904223u;
        uint32_t c = seed & 0xFFFFFFu;
        if (c == 0 || c == 0xFF00FF) continue;
        const int r = red(c), g = green(c), b = blue(c);
        // Avoid colours that are hard to see or too close to water defaults.
        if (r < 8 && g < 8 && b < 8) continue;
        if (!colorToId.contains(c)) return int(c);
    }
    // Fallback: scan sequentially.
    for (uint32_t c = 1; c < 0xFFFFFF; ++c) {
        if (c == 0xFF00FF) continue;
        if (!colorToId.contains(c)) return int(c);
    }
    return 0x00FF00;
}

int MapData::createProvince(uint32_t color, const QString &terrain, bool sea, const QString &continent)
{
    if (color == 0) color = uint32_t(findUnusedColor());
    int id = maxId + 1;
    while (defs.contains(id)) ++id;
    ProvinceDef d;
    d.id = id;
    d.color = color;
    d.terrain = terrain;
    d.sea = sea;
    d.lake = false;
    d.continent = continent;
    d.coastal = false;
    defs.insert(id, d);
    colorToId.insert(color, id);
    maxId = qMax(maxId, id);
    dirty = true;
    return id;
}

bool MapData::deleteProvince(int id, int mergeInto)
{
    if (!defs.contains(id)) return false;
    beginStroke(EditLayer::Province, QString("删除地块 %1").arg(id));
    if (mergeInto >= 0 && defs.contains(mergeInto)) {
        for (size_t i = 0; i < idAt.size(); ++i)
            if (idAt[i] == uint32_t(id)) setProvincePixel(uint32_t(i), mergeInto);
    } else {
        for (size_t i = 0; i < idAt.size(); ++i)
            if (idAt[i] == uint32_t(id)) setProvincePixel(uint32_t(i), 0);
    }
    endStroke();
    defs.remove(id);
    rebuildColorIndex();
    dirty = true;
    return true;
}

void MapData::rebuildColorIndex()
{
    colorToId.clear();
    colorToId.reserve(defs.size());
    QVector<int> v = ids();
    for (int id : v) {
        const ProvinceDef &d = defs[id];
        if (!colorToId.contains(d.color)) colorToId.insert(d.color, id);
    }
}

void MapData::recomputeStats()
{
    stats.clear();
    if (width <= 0 || height <= 0) return;
    QVector<ProvinceStats> arr(maxId + 1);
    const size_t n = idAt.size();
    for (size_t i = 0; i < n; ++i) {
        const uint32_t id = idAt[i];
        if (id > uint32_t(maxId)) continue;
        ProvinceStats &s = arr[int(id)];
        if (s.count == 0) {
            s.minX = s.maxX = int(i % size_t(width));
            s.minY = s.maxY = int(i / size_t(width));
        } else {
            const int x = int(i % size_t(width));
            const int y = int(i / size_t(width));
            if (x < s.minX) s.minX = x;
            if (x > s.maxX) s.maxX = x;
            if (y < s.minY) s.minY = y;
            if (y > s.maxY) s.maxY = y;
        }
        ++s.count;
        s.sumX += qint64(i % size_t(width));
        s.sumY += qint64(i / size_t(width));
    }
    for (int id = 0; id <= maxId; ++id)
        if (arr[id].count > 0) stats.insert(id, arr[id]);
}

void MapData::refreshProvinceColor(int id)
{
    const ProvinceDef *d = def(id);
    if (!d) return;
    colorToId.insert(d->color, id);
    dirty = true;
}

// ---------------------------------------------------------------------------
// undo / redo
// ---------------------------------------------------------------------------
void MapData::beginStroke(EditLayer layer, const QString &text)
{
    if (m_recording) endStroke();
    if (m_undoPos < m_undo.size()) {
        for (int i = m_undoPos; i < m_undo.size(); ++i) m_undoBytes -= qint64(m_undo[i].px.size()) * 12;
        m_undo.resize(m_undoPos);
    }
    m_current = UndoEntry();
    m_current.layer = layer;
    m_current.text = text;
    m_curLayer = layer;
    m_recording = true;
}

void MapData::recordChange(EditLayer layer, uint32_t idx, uint32_t before, uint32_t after)
{
    if (!m_recording || layer != m_curLayer || before == after) return;
    m_current.px.append(PixelDelta{idx, before, after});
}

void MapData::endStroke()
{
    if (!m_recording) return;
    m_recording = false;
    if (m_current.px.isEmpty()) {
        m_current.px.clear();
        return;
    }
    m_undoBytes += qint64(m_current.px.size()) * 12;
    m_undo.append(m_current);
    m_undoPos = m_undo.size();
    m_current.px.clear();
    trimUndo();
    dirty = true;
    recomputeStats();
}

void MapData::trimUndo()
{
    const qint64 maxBytes = 320LL * 1024 * 1024;
    while (!m_undo.isEmpty() && (m_undoBytes > maxBytes || m_undo.size() > 80)) {
        m_undoBytes -= qint64(m_undo.first().px.size()) * 12;
        m_undo.removeFirst();
        if (m_undoPos > 0) --m_undoPos;
    }
    if (m_undoBytes < 0) m_undoBytes = 0;
}

void MapData::setProvincePixel(uint32_t idx, int newId)
{
    if (idx >= idAt.size()) return;
    const uint32_t old = idAt[idx];
    if (old == uint32_t(newId)) return;
    recordChange(EditLayer::Province, idx, old, uint32_t(newId));
    idAt[idx] = uint32_t(newId);
    dirty = true;
}

void MapData::setTerrainPixel(uint32_t idx, int newIdx)
{
    if (idx >= terrainBmp.idx.size()) return;
    const uint32_t old = terrainBmp.idx[idx];
    if (old == uint32_t(newIdx)) return;
    recordChange(EditLayer::Terrain, idx, old, uint32_t(newIdx));
    terrainBmp.idx[idx] = uint8_t(newIdx);
    dirty = true;
}

void MapData::setHeightPixel(uint32_t idx, int newH)
{
    if (idx >= heightBmp.idx.size()) return;
    newH = qBound(0, newH, 255);
    const uint32_t old = heightBmp.idx[idx];
    if (old == uint32_t(newH)) return;
    recordChange(EditLayer::Height, idx, old, uint32_t(newH));
    heightBmp.idx[idx] = uint8_t(newH);
    dirty = true;
}

void MapData::applyEntry(const UndoEntry &e, bool forward)
{
    for (int i = e.px.size() - 1; i >= 0; --i) {
        const PixelDelta &p = e.px[i];
        const uint32_t v = forward ? p.after : p.before;
        if (e.layer == EditLayer::Province) {
            if (p.idx < idAt.size()) idAt[p.idx] = v;
        } else if (e.layer == EditLayer::Terrain) {
            if (p.idx < terrainBmp.idx.size()) terrainBmp.idx[p.idx] = uint8_t(v);
        } else {
            if (p.idx < heightBmp.idx.size()) heightBmp.idx[p.idx] = uint8_t(v);
        }
    }
    dirty = true;
}

QString MapData::undoText() const
{
    if (!canUndo()) return QString();
    return m_undo[m_undoPos - 1].text;
}

QString MapData::redoText() const
{
    if (!canRedo()) return QString();
    return m_undo[m_undoPos].text;
}

MapSnapshot MapData::snapshot() const
{
    MapSnapshot s;
    s.states = states;
    s.countries = countries;
    s.buildings = buildings;
    s.railways = railways;
    s.regions = regions;
    s.supplyAreas = supplyAreas;
    s.localisation = localisation;
    s.locEdits = locEdits;
    s.stateSourceOverrides = stateSourceOverrides;
    s.deletedStateFiles = deletedStateFiles;
    s.deletedSeaZoneFiles = deletedSeaZoneFiles;
    s.tileBuildingLimits = tileBuildingLimits;
    return s;
}

void MapData::restoreSnapshot(const MapSnapshot &s)
{
    states = s.states;
    countries = s.countries;
    buildings = s.buildings;
    railways = s.railways;
    regions = s.regions;
    supplyAreas = s.supplyAreas;
    stateSupplyArea.clear();
    for (const SupplyArea &a : supplyAreas)
        for (int sid : a.states) stateSupplyArea.insert(sid, a.id);
    localisation = s.localisation;
    locEdits = s.locEdits;
    stateSourceOverrides = s.stateSourceOverrides;
    deletedStateFiles = s.deletedStateFiles;
    deletedSeaZoneFiles = s.deletedSeaZoneFiles;
    tileBuildingLimits = s.tileBuildingLimits;
    provToRegion.clear();
    for (const StrategicRegion &r : regions)
        for (int p : r.provinces) provToRegion.insert(p, r.id);
    rebuildStateIndex();
    countryIndex.clear();
    for (int i = 0; i < countries.size(); ++i) countryIndex.insert(countries[i].tag, i + 1);
    dirty = true;
    buildingsDirty = true;
    railwaysDirty = true;
    regionsDirty = true;
    supplyAreasDirty = true;
}

void MapData::undo()
{
    if (m_recording) endStroke();
    if (!canUndo()) return;
    --m_undoPos;
    applyEntry(m_undo[m_undoPos], false);
    recomputeStats();
}

void MapData::redo()
{
    if (m_recording) endStroke();
    if (!canRedo()) return;
    applyEntry(m_undo[m_undoPos], true);
    ++m_undoPos;
    recomputeStats();
}

void MapData::clearUndo()
{
    m_undo.clear();
    m_undoPos = 0;
    m_undoBytes = 0;
    m_recording = false;
}

// ---------------------------------------------------------------------------
// loading
// ---------------------------------------------------------------------------
static QString readTextFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    QString s = QString::fromUtf8(f.readAll());
    if (s.startsWith(QChar(0xFEFF))) s.remove(0, 1);
    return s;
}

static void installFallbackTerrain(QVector<TerrainEntry> &entries,
                                   QHash<QString, TerrainCategory> &cats)
{
    auto addCat = [&](const QString &n, uint32_t c, bool w) {
        TerrainCategory t;
        t.name = n;
        t.color = c;
        t.isWater = w;
        cats.insert(n, t);
    };
    addCat("unknown", MapData::rgb(255, 0, 0), false);
    addCat("ocean", MapData::rgb(40, 83, 176), true);
    addCat("lakes", MapData::rgb(58, 91, 255), true);
    addCat("forest", MapData::rgb(89, 199, 85), false);
    addCat("hills", MapData::rgb(248, 255, 153), false);
    addCat("mountain", MapData::rgb(150, 129, 100), false);
    addCat("plains", MapData::rgb(176, 205, 120), false);
    addCat("urban", MapData::rgb(160, 160, 160), false);
    addCat("jungle", MapData::rgb(30, 130, 60), false);
    addCat("marsh", MapData::rgb(80, 160, 140), false);
    addCat("desert", MapData::rgb(230, 210, 140), false);

    struct Pair { int idx; const char *type; };
    static const Pair map[] = {
        {0, "plains"}, {1, "forest"}, {2, "hills"}, {3, "desert"}, {4, "forest"},
        {5, "plains"}, {6, "mountain"}, {7, "desert"}, {8, "desert"}, {9, "marsh"},
        {10, "mountain"}, {11, "mountain"}, {12, "desert"}, {13, "urban"}, {14, "lakes"},
        {15, "ocean"}, {16, "mountain"}, {17, "hills"}, {19, "plains"}, {20, "mountain"},
        {21, "jungle"}, {22, "jungle"}, {27, "mountain"}, {31, "mountain"}};
    for (const Pair &p : map) {
        TerrainEntry e;
        e.name = QString("terrain_%1").arg(p.idx);
        e.type = p.type;
        e.colorIndex = p.idx;
        entries << e;
    }
}

bool MapData::load(const QString &mapFolder, QString *err)
{
    clear();
    QDir dir(mapFolder);
    if (!dir.exists()) {
        if (err) *err = QString("地图目录不存在: %1").arg(mapFolder);
        return false;
    }
    sourceDir = dir.absolutePath();
    defaultMapFile = QDir(sourceDir).filePath("default.map");
    defaultMapText = readTextFile(defaultMapFile);

    provFile = QDir(sourceDir).filePath("provinces.bmp");
    terrFile = QDir(sourceDir).filePath("terrain.bmp");
    heightFile = QDir(sourceDir).filePath("heightmap.bmp");
    riverFile = QDir(sourceDir).filePath("rivers.bmp");
    defFile = QDir(sourceDir).filePath("definition.csv");

    // honour default.map file names when present
    if (!defaultMapText.isEmpty()) {
        const QStringList toks = tokenize(defaultMapText);
        for (int i = 0; i + 2 < toks.size(); ++i) {
            if (toks[i + 1] != "=") continue;
            const QString key = toks[i];
            const QString val = toks[i + 2];
            if (key == "provinces") provFile = QDir(sourceDir).filePath(val);
            else if (key == "terrain") terrFile = QDir(sourceDir).filePath(val);
            else if (key == "heightmap") heightFile = QDir(sourceDir).filePath(val);
            else if (key == "rivers") riverFile = QDir(sourceDir).filePath(val);
            else if (key == "definitions") defFile = QDir(sourceDir).filePath(val);
        }
    }

    Bmp24 prov;
    if (!bmpLoad24(provFile, prov, err)) return false;
    width = prov.w;
    height = prov.h;
    if (width < 8 || height < 8) {
        if (err) *err = "provinces.bmp 尺寸过小";
        return false;
    }
    if (!bmpLoad8(heightFile, heightBmp, err)) return false;
    if (heightBmp.w != width || heightBmp.h != height) {
        if (err) *err = QString("heightmap.bmp 尺寸 %1x%2 与 provinces.bmp %3x%4 不一致")
                            .arg(heightBmp.w).arg(heightBmp.h).arg(width).arg(height);
        return false;
    }
    if (!bmpLoad8(terrFile, terrainBmp, err)) return false;
    if (terrainBmp.w != width || terrainBmp.h != height) {
        if (err) *err = QString("terrain.bmp 尺寸 %1x%2 与 provinces.bmp %3x%4 不一致")
                            .arg(terrainBmp.w).arg(terrainBmp.h).arg(width).arg(height);
        return false;
    }
    QString riverErr;
    if (!bmpLoad8(riverFile, riverBmp, &riverErr))
        loadWarnings << QString("未加载 rivers.bmp：%1").arg(riverErr);

    // ---- game root / terrain definitions ----
    gameRoot.clear();
    QStringList candidates;
    candidates << QDir(sourceDir).absoluteFilePath("../common/terrain/00_terrain.txt");
    candidates << QDir(sourceDir).absoluteFilePath("../../common/terrain/00_terrain.txt");
    if (!qEnvironmentVariableIsEmpty("HOI4_ROOT"))
        candidates << QDir(qEnvironmentVariable("HOI4_ROOT")).filePath("common/terrain/00_terrain.txt");
    candidates << "/home/a/.steam/debian-installation/steamapps/common/Hearts of Iron IV/common/terrain/00_terrain.txt";
    for (const QString &c : candidates) {
        if (QFileInfo::exists(c)) {
            gameRoot = QDir(QFileInfo(c).absolutePath()).absoluteFilePath("../..");
            break;
        }
    }
    QString terrErr;
    bool okTerrain = false;
    if (!gameRoot.isEmpty())
        okTerrain = parseTerrainFile(QDir(gameRoot).filePath("common/terrain/00_terrain.txt"),
                                     terrainEntries, categories, &terrErr);
    if (!okTerrain) {
        installFallbackTerrain(terrainEntries, categories);
        loadWarnings << "未能读取游戏地形定义，使用内置地形表";
    }
    for (const TerrainEntry &e : terrainEntries) terrainByIndex.insert(e.colorIndex, e);

    // ---- state category building slots (common/state_category/*.txt) ----
    stateCategorySlots.clear();
    if (!gameRoot.isEmpty()) {
        QDir catDir(QDir(gameRoot).filePath("common/state_category"));
        const QRegularExpression slotRe("\\blocal_building_slots\\s*=\\s*(\\d+)");
        for (const QFileInfo &fi : catDir.entryInfoList({"*.txt"}, QDir::Files)) {
            const QString txt = readTextFile(fi.absoluteFilePath());
            const auto m = slotRe.match(txt);
            if (m.hasMatch()) stateCategorySlots.insert(fi.completeBaseName(), m.captured(1).toInt());
        }
    }
    if (stateCategorySlots.isEmpty()) {
        stateCategorySlots = {{"rural", 2}, {"town", 4}, {"large_town", 5}, {"city", 6},
                              {"large_city", 8}, {"metropolis", 10}, {"megalopolis", 12}};
    }

    // ---- continents ----
    const QString contText = readTextFile(QDir(sourceDir).filePath("continent.txt"));
    if (!contText.isEmpty()) {
        Cw cw{tokenize(contText)};
        while (!cw.eof()) {
            const QString k = cw.next();
            if (k == "continents" && cw.peek() == "=") {
                cw.next();
                if (cw.peek() == "{") {
                    cw.next();
                    while (!cw.eof() && cw.peek() != "}") continents << cw.next();
                    cw.eat("}");
                }
            }
        }
    }

    // ---- definition.csv ----
    QFile df(defFile);
    if (!df.open(QIODevice::ReadOnly)) {
        if (err) *err = QString("无法打开定义文件: %1").arg(defFile);
        return false;
    }
    int lineNo = 0;
    while (!df.atEnd()) {
        QString line = QString::fromUtf8(df.readLine()).trimmed();
        ++lineNo;
        if (line.isEmpty() || line.startsWith('#')) continue;
        const QStringList p = line.split(';');
        if (p.size() < 5) continue;
        bool okId = false;
        const int id = p[0].trimmed().toInt(&okId);
        if (!okId) continue;   // header line
        ProvinceDef d;
        d.id = id;
        d.color = rgb(p[1].toInt(), p[2].toInt(), p[3].toInt());
        const QString kind = p[4].trimmed().toLower();
        d.sea = (kind == "sea");
        d.lake = (kind == "lake");
        d.coastal = (p.size() > 5 && p[5].trimmed().toLower() == "true");
        d.terrain = p.size() > 6 ? p[6].trimmed() : QString("plains");
        d.continent = p.size() > 7 ? p[7].trimmed() : QString("0");
        defs.insert(id, d);
        maxId = qMax(maxId, id);
    }
    if (defs.isEmpty()) {
        if (err) *err = "definition.csv 没有解析到任何地块";
        return false;
    }
    rebuildColorIndex();

    // ---- unify BMP colours with definitions ----
    // Province ids are what we edit; colours are only a serialisation detail.
    // Unknown colours in the BMP are imported as brand new provinces so that
    // loading + saving never loses pixels.
    std::vector<uint32_t> colors = prov.px;
    std::sort(colors.begin(), colors.end());
    colors.erase(std::unique(colors.begin(), colors.end()), colors.end());
    int imported = 0;
    for (uint32_t c : colors) {
        auto it = colorToId.constFind(c);
        if (it != colorToId.constEnd()) continue;
        ProvinceDef d;
        d.id = ++maxId;
        d.color = c;
        d.terrain = "plains";
        d.autoCreated = true;
        defs.insert(d.id, d);
        colorToId.insert(c, d.id);
        ++imported;
    }
    if (imported > 0)
        loadWarnings << QString("provinces.bmp 中有 %1 种颜色未在 definition.csv 中定义，已自动分配地块 ID（请在地图中检查并修正）").arg(imported);

    // build id raster and fix sea flag of imported provinces from heightmap
    idAt.resize(size_t(width) * height);
    QSet<int> fixed;
    for (size_t i = 0; i < size_t(width) * height; ++i) {
        const uint32_t c = prov.px[i];
        const int id = colorToId.value(c, 0);
        idAt[i] = uint32_t(id);
        if (id > 0) {
            auto it = defs.find(id);
            if (it != defs.end() && it->autoCreated && !fixed.contains(id)) {
                fixed.insert(id);
                const int h = heightBmp.idx[i];
                if (h < 96) {
                    it->sea = true;
                    it->terrain = "ocean";
                }
            }
        }
    }
    prov.px.clear();
    prov.px.shrink_to_fit();

    // ---- strategic regions ----
    const QString srDir = QDir(sourceDir).filePath("strategicregions");
    QDir sr(srDir);
    if (sr.exists()) {
        const QStringList files = sr.entryList(QStringList() << "*.txt", QDir::Files, QDir::Name);
        for (const QString &fn : files) {
            const QString text = readTextFile(sr.filePath(fn));
            if (text.isEmpty()) continue;
            Cw cw{tokenize(text)};
            while (!cw.eof()) {
                const QString k = cw.next();
                if (k != "strategic_region") continue;
                if (!cw.eat("=") || cw.peek() != "{") continue;
                cw.next();
                StrategicRegion r;
                while (!cw.eof() && cw.peek() != "}") {
                    const QString f = cw.next();
                    if (f == "}") break;
                    if (!cw.eat("=")) {
                        cw.skipBlock();
                        continue;
                    }
                    if (f == "id") {
                        r.id = toInt(cw.next());
                    } else if (f == "name") {
                        r.name = cw.next();
                    } else if (f == "provinces") {
                        const QStringList pv = cw.readValues();
                        for (const QString &v : pv) {
                            bool ok = false;
                            int p = v.toInt(&ok);
                            if (ok) r.provinces << p;
                        }
                    } else if (f == "naval_terrain") {
                        r.navalTerrain = cw.next();
                        r.naval = !r.navalTerrain.isEmpty();
                    } else {
                        cw.skipBlock();
                    }
                }
                cw.eat("}");
                if (r.id != 0) {
                    r.file = sr.filePath(fn);
                    regions << r;
                    for (int pv : r.provinces) provToRegion.insert(pv, r.id);
                }
            }
        }
    }

    // ---- supply areas (map/supplyareas/*.txt) ----
    supplyAreas.clear();
    stateSupplyArea.clear();
    const QDir saDir(QDir(sourceDir).filePath("supplyareas"));
    if (saDir.exists()) {
        const QStringList files = saDir.entryList(QStringList() << "*.txt", QDir::Files, QDir::Name);
        for (const QString &fn : files) {
            const QString text = readTextFile(saDir.filePath(fn));
            if (text.isEmpty()) continue;
            Cw cw{tokenize(text)};
            while (!cw.eof()) {
                const QString k = cw.next();
                if (k != "supply_area") continue;
                if (!cw.eat("=") || cw.peek() != "{") continue;
                cw.next();
                SupplyArea a;
                while (!cw.eof() && cw.peek() != "}") {
                    const QString f = cw.next();
                    if (f == "}") break;
                    if (!cw.eat("=")) { cw.skipBlock(); continue; }
                    if (f == "id") a.id = toInt(cw.next());
                    else if (f == "name") a.name = cw.next();
                    else if (f == "value") a.value = toInt(cw.next());
                    else if (f == "states") {
                        const QStringList sv = cw.readValues();
                        for (const QString &v : sv) {
                            bool ok = false;
                            const int sid = v.toInt(&ok);
                            if (ok) a.states << sid;
                        }
                    } else cw.skipBlock();
                }
                cw.eat("}");
                if (a.id != 0) {
                    a.file = saDir.filePath(fn);
                    supplyAreas << a;
                    for (int sid : a.states) stateSupplyArea.insert(sid, a.id);
                }
            }
        }
    }

    loadStates(nullptr);
    loadCountries(nullptr);
    loadLocalisation();
    setCurrentDate(QDate(1936, 1, 1));

    recomputeStats();
    loadBuildings();
    loadRailways();
    loaded = true;
    dirty = false;
    return true;
}

// ---------------------------------------------------------------------------
// saving
// ---------------------------------------------------------------------------
static bool copyTree(const QString &src, const QString &dst, QString *err)
{
    QDir s(src);
    if (!s.exists()) return true;
    QDir().mkpath(dst);
    QDirIterator it(src, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString p = it.next();
        const QString rel = s.relativeFilePath(p);
        const QString target = QDir(dst).filePath(rel);
        if (QFileInfo(p).isDir()) {
            QDir().mkpath(target);
        } else {
            QDir().mkpath(QFileInfo(target).absolutePath());
            QFile::remove(target);
            if (!QFile::copy(p, target)) {
                if (err) *err = QString("复制文件失败: %1 -> %2").arg(p, target);
                return false;
            }
        }
    }
    return true;
}

static void backupFile(const QString &path)
{
    if (!QFile::exists(path)) return;
    const QString bak = path + ".bak";
    QFile::remove(bak);
    QFile::copy(path, bak);
}

bool MapData::saveTo(const QString &targetDir, bool copySource, QString *err)
{
    if (!loaded) {
        if (err) *err = "尚未加载地图";
        return false;
    }
    QDir td(targetDir);
    if (!td.exists() && !QDir().mkpath(targetDir)) {
        if (err) *err = QString("无法创建目录: %1").arg(targetDir);
        return false;
    }
    const QString target = td.absolutePath();
    if (target == sourceDir) {
        if (err) *err = "禁止写入源目录（游戏或只读素材）；请保存到项目目录。";
        return false;
    }
    const bool same = false;
    if (copySource && !same) {
        if (!copyTree(sourceDir, target, err)) return false;
    }

    // definition.csv
    QStringList lines;
    const QVector<int> all = ids();
    for (int id : all) {
        const ProvinceDef &d = defs[id];
        const QString kind = d.lake ? "lake" : (d.sea ? "sea" : "land");
        lines << QString("%1;%2;%3;%4;%5;%6;%7;%8")
                     .arg(id)
                     .arg(red(d.color))
                     .arg(green(d.color))
                     .arg(blue(d.color))
                     .arg(kind)
                     .arg(d.coastal ? "true" : "false")
                     .arg(d.terrain.isEmpty() ? QString("plains") : d.terrain)
                     .arg(d.continent.isEmpty() ? QString("0") : d.continent);
    }
    const QString defPath = QDir(target).filePath("definition.csv");
    backupFile(defPath);
    {
        QSaveFile f(defPath);
        if (!f.open(QIODevice::WriteOnly)) {
            if (err) *err = QString("无法写入 %1: %2").arg(defPath, f.errorString());
            return false;
        }
        QByteArray data = lines.join('\n').toUtf8();
        data.append('\n');
        f.write(data);
        if (!f.commit()) {
            if (err) *err = QString("保存 definition.csv 失败: %1").arg(f.errorString());
            return false;
        }
    }

    // provinces.bmp
    Bmp24 out;
    out.w = width;
    out.h = height;
    out.px.resize(size_t(width) * height);
    QHash<int, uint32_t> palette;
    for (int id : all) palette.insert(id, defs[id].color);
    for (size_t i = 0; i < idAt.size(); ++i) {
        const int id = int(idAt[i]);
        auto it = palette.constFind(id);
        out.px[i] = (it == palette.constEnd()) ? 0xFF00FF : it.value();
    }
    const QString provPath = QDir(target).filePath("provinces.bmp");
    backupFile(provPath);
    if (!bmpSave24(provPath, out, err)) return false;

    const QString terrPath = QDir(target).filePath("terrain.bmp");
    backupFile(terrPath);
    if (!bmpSave8(terrPath, terrainBmp, err)) return false;

    const QString hPath = QDir(target).filePath("heightmap.bmp");
    backupFile(hPath);
    if (!bmpSave8(hPath, heightBmp, err)) return false;

    if (!riverBmp.idx.empty()) {
        const QString rPath = QDir(target).filePath("rivers.bmp");
        backupFile(rPath);
        if (!bmpSave8(rPath, riverBmp, err)) return false;
    }

    if (!defaultMapText.isEmpty() && !QFileInfo::exists(QDir(target).filePath("default.map"))) {
        QFile f(QDir(target).filePath("default.map"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(defaultMapText.toUtf8());
    }

    writeBaseDir = target;
    const bool wroteB = !buildingsDirty || writeBuildings(err);
    const bool wroteR = wroteB && (!railwaysDirty || writeRailways(err));
    const bool wroteS = wroteR && (!regionsDirty || saveStrategicRegions(err));
    const bool wroteSA = wroteS && (!supplyAreasDirty || saveSupplyAreas(err));
    writeBaseDir.clear();
    if (!wroteB || !wroteR || !wroteS || !wroteSA) return false;

    if (target != sourceDir) {
        for (const QString &fn : {"buildings.txt", "railways.txt"}) {
            const QString s = QDir(sourceDir).filePath(fn);
            if (QFileInfo::exists(s)) {
                const QString d = QDir(target).filePath(fn);
                QFile::remove(d);
                QFile::copy(s, d);
            }
        }
        if (QFileInfo::exists(QDir(sourceDir).filePath("strategicregions"))) {
            copyTree(QDir(sourceDir).filePath("strategicregions"),
                     QDir(target).filePath("strategicregions"), nullptr);
        }
        if (QFileInfo::exists(QDir(sourceDir).filePath("supplyareas")) &&
            !QFileInfo::exists(QDir(target).filePath("supplyareas"))) {
            copyTree(QDir(sourceDir).filePath("supplyareas"),
                     QDir(target).filePath("supplyareas"), nullptr);
        }
    }

    dirty = false;
    return true;
}


// ---------------------------------------------------------------------------
// states (history/states)
// ---------------------------------------------------------------------------
static int blockEndPos(const QString &s, int openBrace)
{
    if (openBrace < 0 || openBrace >= s.size() || s[openBrace] != '{') return -1;
    int depth = 0;
    bool inStr = false;
    for (int i = openBrace; i < s.size(); ++i) {
        const QChar c = s[i];
        if (inStr) {
            if (c == '"') inStr = false;
            continue;
        }
        if (c == '"') { inStr = true; continue; }
        if (c == '#') {
            while (i < s.size() && s[i] != '\n') ++i;
            continue;
        }
        if (c == '{') ++depth;
        else if (c == '}') {
            --depth;
            if (depth == 0) return i;
        }
    }
    return -1;
}

static QString safeFilePart(QString s)
{
    s.replace(QRegularExpression("[^A-Za-z0-9_-]"), "_");
    if (s.isEmpty()) s = "state";
    return s.left(40);
}

static QVector<QPair<QString, QString>> directFields(const QString &blockText)
{
    QVector<QPair<QString, QString>> out;
    const QStringList t = tokenize(blockText);
    int depth = 0;
    int i = 0;
    while (i < t.size()) {
        const QString s = t[i];
        if (s == "{") { ++depth; ++i; continue; }
        if (s == "}") { --depth; ++i; continue; }
        if (depth == 1 && i + 1 < t.size() && t[i + 1] == "=") {
            const QString key = s;
            const QString val = (i + 2 < t.size()) ? t[i + 2] : QString();
            if (val == "{" || val.isEmpty()) {
                // skip nested block
                int d = 0;
                i += 2;
                while (i < t.size()) {
                    if (t[i] == "{") ++d;
                    else if (t[i] == "}") {
                        --d;
                        if (d == 0) { ++i; break; }
                    }
                    ++i;
                }
                continue;
            }
            out.append(qMakePair(key, val));
            i += 3;
            continue;
        }
        ++i;
    }
    return out;
}

static bool namedBlockSpan(const QString &text, const QString &key, int *blockStart, int *blockEnd)
{
    const QRegularExpression re("\\b" + QRegularExpression::escape(key) + "\\s*=\\s*\\{");
    const auto m = re.match(text);
    if (!m.hasMatch()) return false;
    const int open = text.indexOf('{', m.capturedStart());
    if (open < 0) return false;
    int depth = 0;
    for (int i = open; i < text.size(); ++i) {
        if (text.at(i) == '{') ++depth;
        else if (text.at(i) == '}') {
            --depth;
            if (depth == 0) {
                *blockStart = open;
                *blockEnd = i;
                return true;
            }
        }
    }
    return false;
}

static QMap<QString, int> parseBuildingCounts(const QString &text)
{
    QMap<QString, int> out;
    int s = 0, e = 0;
    if (!namedBlockSpan(text, "buildings", &s, &e)) return out;
    const QString block = text.mid(s, e - s + 1);
    for (const auto &f : directFields(block)) {
        bool ok = false;
        const int v = f.second.toInt(&ok);
        if (ok) out.insert(f.first, v);
    }
    return out;
}

static void parseBuildingsFull(const QString &text, QMap<QString, int> *direct,
                               QMap<int, QMap<QString, int>> *nested)
{
    int s = 0, e = 0;
    if (!namedBlockSpan(text, "buildings", &s, &e)) return;
    const QString block = text.mid(s, e - s + 1);
    const QStringList t = tokenize(block);
    int i = 0;
    while (i < t.size()) {
        if (t.at(i) == "{" || t.at(i) == "}") { ++i; continue; }
        const QString key = t.at(i);
        if (i + 2 < t.size() && t.at(i + 1) == "=") {
            const QString val = t.at(i + 2);
            if (val == "{") {
                int j = i + 2;
                int depth = 0;
                QStringList inner;
                for (; j < t.size(); ++j) {
                    if (t.at(j) == "{") {
                        ++depth;
                        if (depth == 1) continue;
                    }
                    if (t.at(j) == "}") {
                        --depth;
                        if (depth == 0) { ++j; break; }
                    }
                    if (depth == 1) inner << t.at(j);
                }
                bool okId = false;
                const int pid = key.toInt(&okId);
                if (okId) {
                    QMap<QString, int> m;
                    for (int k = 0; k + 2 < inner.size(); k += 3) {
                        if (inner.at(k + 1) != "=") continue;
                        bool ok = false;
                        const int v = inner.at(k + 2).toInt(&ok);
                        if (ok) m.insert(inner.at(k), v);
                    }
                    if (!m.isEmpty()) nested->insert(pid, m);
                }
                i = j;
                continue;
            }
            bool ok = false;
            const int v = val.toInt(&ok);
            if (ok) direct->insert(key, v);
            i += 3;
            continue;
        }
        ++i;
    }
}


static QMap<int, int> parseVictoryPoints(const QString &text)
{
    QMap<int, int> out;
    int pos = 0;
    while (true) {
        const int keyAt = text.indexOf("victory_points", pos);
        if (keyAt < 0) break;
        const int eq = text.indexOf('=', keyAt);
        if (eq < 0) break;
        const int open = text.indexOf('{', eq);
        if (open < 0) break;
        const int close = blockEndPos(text, open);
        if (close <= open) break;
        const QStringList t = tokenize(text.mid(open, close - open + 1));
        QVector<int> nums;
        for (int i = 0; i < t.size(); ++i) {
            bool ok = false;
            const int v = t.at(i).toInt(&ok);
            if (ok) nums << v;
        }
        for (int i = 0; i + 1 < nums.size(); i += 2)
            if (nums[i] > 0 && nums[i + 1] > 0) out.insert(nums[i], nums[i + 1]);
        pos = close + 1;
    }
    return out;
}

static QString renderVictoryPoints(const QMap<int, int> &vp)
{
    QString s = "{";
    for (auto it = vp.constBegin(); it != vp.constEnd(); ++it)
        s += QString(" %1 %2").arg(it.key()).arg(it.value());
    s += " }";
    return s;
}

static QString renderBuildingsBlockBody(const StateDef &st)
{
    QString s = "{";
    for (auto it = st.buildings.constBegin(); it != st.buildings.constEnd(); ++it)
        s += QString("\n\t\t\t%1 = %2").arg(it.key()).arg(it.value());
    for (auto pit = st.provinceBuildings.constBegin(); pit != st.provinceBuildings.constEnd(); ++pit) {
        s += QString("\n\t\t\t%1 = {").arg(pit.key());
        for (auto it = pit.value().constBegin(); it != pit.value().constEnd(); ++it)
            s += QString("\n\t\t\t\t%1 = %2").arg(it.key()).arg(it.value());
        s += "\n\t\t\t}";
    }
    s += "\n\t\t}";
    return s;
}

static void patchBuildingBlock(QString &block, const QMap<QString, int> &counts)
{
    QVector<QPair<int, int>> valueSpans;
    QVector<QPair<int, QString>> replacements;
    QSet<QString> seen;
    int depth = 0;
    int i = 0;
    while (i < block.size()) {
        const QChar ch = block.at(i);
        if (ch == '#') {
            while (i < block.size() && block.at(i) != '\n') ++i;
            continue;
        }
        if (ch == '{') { ++depth; ++i; continue; }
        if (ch == '}') { --depth; ++i; continue; }
        if (depth == 1 && (ch.isLetter() || ch == '_')) {
            const int ks = i;
            while (i < block.size() && (block.at(i).isLetterOrNumber() || block.at(i) == '_')) ++i;
            const QString key = block.mid(ks, i - ks);
            int j = i;
            while (j < block.size() && block.at(j).isSpace()) ++j;
            if (j < block.size() && block.at(j) == '=') {
                ++j;
                while (j < block.size() && block.at(j).isSpace()) ++j;
                const int vs = j;
                while (j < block.size() && !block.at(j).isSpace() && block.at(j) != '}' && block.at(j) != '{')
                    ++j;
                const QString val = block.mid(vs, j - vs);
                if (counts.contains(key)) {
                    bool ok = false;
                    val.toInt(&ok);
                    if (ok) valueSpans << qMakePair(vs, j);
                    seen.insert(key);
                }
                i = j;
                continue;
            }
            continue;
        }
        ++i;
    }
    for (int k = valueSpans.size() - 1; k >= 0; --k) {
        // Find the key for this value span by rescanning is overkill; patch by order below.
    }
    // Re-scan simpler: replace values in order of occurrence, matching keys in counts.
    QVector<QPair<QString, QPair<int, int>>> keyed;
    depth = 0;
    i = 0;
    while (i < block.size()) {
        const QChar ch = block.at(i);
        if (ch == '#') { while (i < block.size() && block.at(i) != '\n') ++i; continue; }
        if (ch == '{') { ++depth; ++i; continue; }
        if (ch == '}') { --depth; ++i; continue; }
        if (depth == 1 && (ch.isLetter() || ch == '_')) {
            const int ks = i;
            while (i < block.size() && (block.at(i).isLetterOrNumber() || block.at(i) == '_')) ++i;
            const QString key = block.mid(ks, i - ks);
            int j = i;
            while (j < block.size() && block.at(j).isSpace()) ++j;
            if (j < block.size() && block.at(j) == '=') {
                ++j;
                while (j < block.size() && block.at(j).isSpace()) ++j;
                const int vs = j;
                while (j < block.size() && !block.at(j).isSpace() && block.at(j) != '}' && block.at(j) != '{')
                    ++j;
                if (counts.contains(key)) keyed << qMakePair(key, qMakePair(vs, j));
                i = j;
                continue;
            }
            continue;
        }
        ++i;
    }
    for (int k = keyed.size() - 1; k >= 0; --k) {
        const QString &key = keyed[k].first;
        block.replace(keyed[k].second.first, keyed[k].second.second - keyed[k].second.first,
                      QString::number(counts.value(key)));
    }
    QString add;
    for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) {
        if (!seen.contains(it.key()))
            add += QString("\n\t\t\t%1 = %2").arg(it.key()).arg(it.value());
    }
    if (!add.isEmpty()) block.insert(1, add);
}



// ---------------------------------------------------------------------------
// localisation (province / victory point names)
// ---------------------------------------------------------------------------
QString MapData::locEditorPathFor(const QString &root) const
{
    return QDir(root).filePath("localisation/simp_chinese/zzz_editor_names.yml");
}

QString MapData::locEditorPath() const
{
    return locEditorPathFor(QDir(sourceDir).absoluteFilePath(".."));
}

void MapData::loadLocalisation()
{
    localisation.clear();
    QDir root(QDir(sourceDir).absoluteFilePath(".."));
    auto loadDir = [this](const QString &path) {
        QDir dir(path);
        if (!dir.exists()) return;
        const QStringList files = dir.entryList(QStringList() << "*.yml", QDir::Files, QDir::Name);
        const QRegularExpression re(QStringLiteral("^\\s*([A-Za-z0-9_.\\-]+):(?:\\d+)?\\s*\"(.*)\"\\s*$"));
        for (const QString &fn : files) {
            const QString text = readTextFile(dir.filePath(fn));
            const QStringList lines = text.split('\n');
            for (const QString &line : lines) {
                const auto m = re.match(line);
                if (m.hasMatch()) localisation.insert(m.captured(1), m.captured(2));
            }
        }
    };
    loadDir(root.filePath("localisation/english"));
    loadDir(root.filePath("localisation/simp_chinese"));
    // Editor overrides must win regardless of file ordering.
    const QString editor = locEditorPath();
    if (QFile::exists(editor)) {
        const QRegularExpression re(QStringLiteral("^\\s*([A-Za-z0-9_.\\-]+):(?:\\d+)?\\s*\"(.*)\"\\s*$"));
        const QStringList lines = readTextFile(editor).split('\n');
        for (const QString &line : lines) {
            const auto m = re.match(line);
            if (m.hasMatch()) {
                localisation.insert(m.captured(1), m.captured(2));
                locEdits.insert(m.captured(1), m.captured(2));
            }
        }
    }
}

QString MapData::localised(const QString &key, const QString &fallback) const
{
    return localisation.value(key, fallback.isEmpty() ? key : fallback);
}

QString MapData::stateDisplayName(int stateId) const
{
    const StateDef *st = state(stateId);
    const QString key = (st && !st->name.isEmpty()) ? st->name : QString("STATE_%1").arg(stateId);
    return localised(key, key);
}

QString MapData::tileVictoryPointName(int tileId) const
{
    if (tileId <= 0) return QString();
    return localised(QString("VICTORY_POINTS_%1").arg(tileId), QString());
}

bool MapData::setLocalisation(const QString &key, const QString &value, QString *err)
{
    if (key.trimmed().isEmpty()) {
        if (err) *err = "本地化键为空";
        return false;
    }
    localisation.insert(key, value);
    locEdits.insert(key, value);
    locDirty = true;
    dirty = true;
    return true;
}

bool MapData::loadStates(QString *err)
{
    states.clear();
    stateIndex.clear();
    provState.clear();
    statesDir.clear();

    QStringList cands;
    if (!sourceDir.isEmpty())
        cands << QDir(sourceDir).absoluteFilePath("../history/states");
    if (!gameRoot.isEmpty())
        cands << QDir(gameRoot).filePath("history/states");
    for (const QString &c : cands) {
        QDir d(c);
        if (d.exists() && !d.entryList(QStringList() << "*.txt", QDir::Files).isEmpty()) {
            statesDir = d.absolutePath();
            break;
        }
    }
    if (statesDir.isEmpty()) {
        if (err) *err = "未找到 history/states 目录（省份数据不可用）";
        return false;
    }

    const QRegularExpression stateRe("\\bstate\\s*=\\s*\\{");
    const QRegularExpression idRe("\\bid\\s*=\\s*(\\d+)");
    const QRegularExpression nameRe("\\bname\\s*=\\s*\"([^\"]*)\"");
    const QRegularExpression namePlainRe("\\bname\\s*=\\s*([A-Za-z0-9_.-]+)");
    const QRegularExpression manpowerRe("\\bmanpower\\s*=\\s*(\\d+)");
    const QRegularExpression catRe("\\bstate_category\\s*=\\s*([A-Za-z0-9_]+)");
    const QRegularExpression supplyRe("\\blocal_supplies\\s*=\\s*([0-9]+(?:\\.[0-9]+)?)");
    const QRegularExpression maxLevelRe("\\bbuildings_max_level_factor\\s*=\\s*([0-9]+(?:\\.[0-9]+)?)");
    const QRegularExpression provRe("\\bprovinces\\s*=\\s*\\{([^}]*)\\}");
    const QRegularExpression histRe("\\bhistory\\s*=\\s*\\{");
    const QRegularExpression ownerRe("\\bowner\\s*=\\s*([A-Za-z0-9_]+)");
    const QRegularExpression coreRe("\\badd_core_of\\s*=\\s*([A-Za-z0-9_]+)");
    const QRegularExpression dateRe("(\\d{4})\\.(\\d{1,2})\\.(\\d{1,2})\\s*=\\s*\\{");

    const QStringList files = QDir(statesDir).entryList(QStringList() << "*.txt", QDir::Files, QDir::Name);
    int broken = 0;
    for (const QString &fn : files) {
        const QString path = QDir(statesDir).filePath(fn);
        const QString text = readTextFile(path);
        if (text.isEmpty()) continue;
        auto it = stateRe.globalMatch(text);
        while (it.hasNext()) {
            const auto m = it.next();
            const int open = m.capturedEnd() - 1;
            const int end = blockEndPos(text, open);
            if (end < 0) { ++broken; continue; }
            const QString block = text.mid(open, end - open + 1);

            StateDef st;
            st.file = path;
            st.blockStart = m.capturedStart();
            st.blockEnd = end + 1;
            st.rawBlock = block;

            auto mid = idRe.match(block);
            if (!mid.hasMatch()) continue;
            st.id = mid.captured(1).toInt();
            if (st.id <= 0) continue;

            auto mn = nameRe.match(block);
            if (mn.hasMatch()) st.name = mn.captured(1);
            else {
                auto mp = namePlainRe.match(block);
                if (mp.hasMatch()) st.name = mp.captured(1);
            }
            if (st.name.isEmpty()) st.name = QString("STATE_%1").arg(st.id);

            auto mm = manpowerRe.match(block);
            if (mm.hasMatch()) st.manpower = mm.captured(1).toInt();
            auto mc = catRe.match(block);
            if (mc.hasMatch()) st.category = mc.captured(1);
            else st.category = "rural";
            auto ms = supplyRe.match(block);
            if (ms.hasMatch()) st.localSupplies = ms.captured(1).toDouble();
            auto ml = maxLevelRe.match(block);
            if (ml.hasMatch()) st.buildingsMaxLevelFactor = ml.captured(1).toDouble();
            {
                int rs = 0, re = 0;
                if (namedBlockSpan(block, "resources", &rs, &re)) {
                    const QString rb = block.mid(rs, re - rs + 1);
                    for (const auto &f : directFields(rb)) {
                        bool ok = false;
                        const double v = f.second.toDouble(&ok);
                        if (ok) st.resources.insert(f.first, qRound(v));
                    }
                }
            }

            auto mp = provRe.match(block);
            if (mp.hasMatch()) {
                const QStringList nums = mp.captured(1).split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                for (const QString &n : nums) {
                    bool ok = false;
                    int v = n.toInt(&ok);
                    if (ok && v > 0) st.provinces << v;
                }
            }
            std::sort(st.provinces.begin(), st.provinces.end());
            st.provinces.erase(std::unique(st.provinces.begin(), st.provinces.end()), st.provinces.end());

            auto mh = histRe.match(block);
            if (mh.hasMatch()) {
                const int ho = mh.capturedEnd() - 1;
                const int he = blockEndPos(block, ho);
                if (he > ho) {
                    const QString hb = block.mid(ho, he - ho + 1);
                    const auto fields = directFields(hb);
                    for (const auto &f : fields) {
                        if (f.first == "owner" && st.owner.isEmpty()) st.owner = f.second;
                        else if (f.first == "controller" && st.controller.isEmpty()) st.controller = f.second;
                        else if (f.first == "add_core_of") {
                            if (!st.cores.contains(f.second)) st.cores << f.second;
                        }
                    }
                    st.buildings.clear();
                    st.provinceBuildings.clear();
                    parseBuildingsFull(hb, &st.buildings, &st.provinceBuildings);
                    st.victoryPoints = parseVictoryPoints(hb);
                    auto ci = coreRe.globalMatch(hb);
                    while (ci.hasNext()) {
                        const QString tag = ci.next().captured(1);
                        if (!st.cores.contains(tag)) st.cores << tag;
                    }
                    // dated blocks inside history: 1936.1.1 = { owner = ... }
                    auto di = dateRe.globalMatch(hb);
                    while (di.hasNext()) {
                        const auto dm = di.next();
                        const int dob = dm.capturedEnd() - 1;
                        const int de = blockEndPos(hb, dob);
                        if (de < 0) continue;
                        const QString db = hb.mid(dob, de - dob + 1);
                        const auto df = directFields(db);
                        StateOwnerEvent ev;
                        ev.date = QDate(dm.captured(1).toInt(), dm.captured(2).toInt(), dm.captured(3).toInt());
                        for (const auto &f : df) {
                            if (f.first == "owner") ev.owner = f.second;
                            else if (f.first == "controller") ev.controller = f.second;
                            else if (f.first == "transfer_state_to") ev.owner = f.second;
                            else if (f.first == "transfer_state" && f.second != "PREV") ev.owner = f.second;
                            else if (f.first == "add_core_of") ev.addCores << f.second;
                        }
                        if (!ev.date.isValid()) continue;
                        if (ev.owner.isEmpty() && ev.controller.isEmpty() && ev.addCores.isEmpty()) continue;
                        st.events << ev;
                    }
                }
            }
            std::sort(st.events.begin(), st.events.end(), [](const StateOwnerEvent &a, const StateOwnerEvent &b) {
                return a.date < b.date;
            });
            states << st;
        }
    }
    std::sort(states.begin(), states.end(), [](const StateDef &a, const StateDef &b) { return a.id < b.id; });
    rebuildStateIndex();
    if (broken > 0) loadWarnings << QString("有 %1 个州/省份定义无法解析大括号").arg(broken);
    return true;
}

void MapData::rebuildStateIndex()
{
    stateIndex.clear();
    provState = QVector<int>(maxId + 1, 0);
    for (int i = 0; i < states.size(); ++i) {
        stateIndex.insert(states[i].id, i);
        for (int p : states[i].provinces)
            if (p >= 0 && p <= maxId) provState[size_t(p)] = states[i].id;
    }
}

const StateDef *MapData::state(int stateId) const
{
    auto it = stateIndex.constFind(stateId);
    return it == stateIndex.constEnd() ? nullptr : &states[it.value()];
}

StateDef *MapData::state(int stateId)
{
    auto it = stateIndex.find(stateId);
    return it == stateIndex.end() ? nullptr : &states[it.value()];
}

int MapData::stateIdOf(int tileId) const
{
    if (tileId < 0 || size_t(tileId) >= provState.size()) return 0;
    return provState[size_t(tileId)];
}

QString MapData::stateName(int stateId) const
{
    const StateDef *s = state(stateId);
    return s ? s->name : QString("省份 %1").arg(stateId);
}

QVector<int> MapData::stateTiles(int stateId) const
{
    const StateDef *s = state(stateId);
    return s ? s->provinces : QVector<int>();
}

int MapData::stateTileCount(int stateId) const
{
    int n = 0;
    for (int p : stateTiles(stateId))
        if (pixelCount(p) > 0) ++n;
    return n;
}


bool MapData::loadCountries(QString *err)
{
    countries.clear();
    countryIndex.clear();
    countriesHistoryDir.clear();
    if (gameRoot.isEmpty()) {
        if (err) *err = "未知游戏根目录，无法读取国家数据";
        return false;
    }
    QDir tagsDir(QDir(gameRoot).filePath("common/country_tags"));
    if (!tagsDir.exists()) {
        if (err) *err = "未找到 common/country_tags";
        return false;
    }
    countriesHistoryDir = QDir(gameRoot).filePath("history/countries");

    QHash<QString, QString> histByTag;
    QDir hd(countriesHistoryDir);
    const QStringList hfiles = hd.entryList(QStringList() << "*.txt", QDir::Files);
    for (const QString &fn : hfiles) {
        const QString tag = fn.left(3).toUpper();
        if (!histByTag.contains(tag)) histByTag.insert(tag, hd.filePath(fn));
    }

    QMap<QString, QString> tagFiles;   // tag -> relative country definition path
    const QStringList tagFilesList = tagsDir.entryList(QStringList() << "*.txt", QDir::Files, QDir::Name);
    for (const QString &fn : tagFilesList) {
        const QString text = readTextFile(tagsDir.filePath(fn));
        const QStringList t = tokenize(text);
        for (int i = 0; i + 2 < t.size(); ++i) {
            const QString tag = t[i];
            if (tag.size() != 3) continue;
            if (!tag.at(0).isLetter() || !tag.at(1).isLetter() || !tag.at(2).isLetter()) continue;
            if (t[i + 1] != "=") continue;
            const QString path = t[i + 2];
            if (!path.contains('/')) continue;
            tagFiles.insert(tag.toUpper(), path);
        }
    }

    QRegularExpression colorRe("\\bcolor\\s*=\\s*\\{\\s*([0-9.]+)\\s+([0-9.]+)\\s+([0-9.]+)");
    for (auto it = tagFiles.constBegin(); it != tagFiles.constEnd(); ++it) {
        CountryDef c;
        c.tag = it.key();
        c.defFile = QDir(QDir(gameRoot).filePath("common")).filePath(it.value());
        c.name = QFileInfo(c.defFile).completeBaseName();
        c.historyFile = histByTag.value(c.tag);
        const QString text = readTextFile(c.defFile);
        auto m = colorRe.match(text);
        if (m.hasMatch()) {
            double r = m.captured(1).toDouble();
            double g = m.captured(2).toDouble();
            double b = m.captured(3).toDouble();
            if (r <= 1.001 && g <= 1.001 && b <= 1.001 && (r < 1.0 || g < 1.0 || b < 1.0)) {
                r *= 255; g *= 255; b *= 255;
            }
            c.color = rgb(int(r), int(g), int(b));
        } else {
            const uint32_t h = qHash(c.tag);
            c.color = rgb(70 + int(h & 0x7F), 70 + int((h >> 8) & 0x7F), 70 + int((h >> 16) & 0x7F));
        }
        countries << c;
        countryIndex.insert(c.tag, countries.size());
    }
    if (countries.isEmpty()) {
        if (err) *err = "国家定义为空";
        return false;
    }
    return true;
}

const CountryDef *MapData::country(const QString &tag) const
{
    const int idx = countryIndex.value(tag, 0);
    return idx > 0 ? &countries[idx - 1] : nullptr;
}

uint32_t MapData::countryColor(const QString &tag) const
{
    const CountryDef *c = country(tag);
    if (c) return c->color;
    const uint32_t h = qHash(tag);
    return rgb(90 + int(h & 0x5F), 90 + int((h >> 8) & 0x5F), 90 + int((h >> 16) & 0x5F));
}

QString MapData::countryLabel(const QString &tag) const
{
    const CountryDef *c = country(tag);
    if (!c) return tag.isEmpty() ? QString("（无）") : tag;
    return QString("%1 — %2").arg(c->tag, c->name);
}

int MapData::countryIdOfTag(const QString &tag) const
{
    return countryIndex.value(tag, 0);
}

QString MapData::stateOwner(int stateId) const
{
    return stateOwnerAt.value(stateId);
}

QString MapData::stateController(int stateId) const
{
    const QString c = stateControllerAt.value(stateId);
    return c.isEmpty() ? stateOwnerAt.value(stateId) : c;
}

QHash<int, QString> MapData::ownersAt(const QDate &date) const
{
    QHash<int, QString> out;
    out.reserve(states.size());
    for (const StateDef &st : states) {
        QString o = st.owner;
        for (const StateOwnerEvent &ev : st.events)
            if (ev.date <= date && !ev.owner.isEmpty()) o = ev.owner;
        if (!o.isEmpty()) out.insert(st.id, o);
    }
    return out;
}

QHash<int, QString> MapData::controllersAt(const QDate &date) const
{
    QHash<int, QString> out;
    out.reserve(states.size());
    for (const StateDef &st : states) {
        QString o = st.owner;
        QString c = st.controller;
        for (const StateOwnerEvent &ev : st.events) {
            if (ev.date > date) continue;
            if (!ev.owner.isEmpty()) o = ev.owner;
            if (!ev.controller.isEmpty()) c = ev.controller;
        }
        if (!c.isEmpty()) out.insert(st.id, c);
        else if (!o.isEmpty()) out.insert(st.id, o);
    }
    return out;
}

void MapData::setCurrentDate(const QDate &date)
{
    if (!date.isValid()) return;
    currentDate = date;
    stateOwnerAt = ownersAt(date);
    stateControllerAt = controllersAt(date);
}

QDate MapData::earliestEventDate() const
{
    QDate d(1936, 1, 1);
    for (const StateDef &st : states)
        for (const StateOwnerEvent &ev : st.events)
            if (ev.date.isValid() && ev.date < d) d = ev.date;
    return d;
}

QDate MapData::latestEventDate() const
{
    QDate d(1948, 12, 31);
    for (const StateDef &st : states)
        for (const StateOwnerEvent &ev : st.events)
            if (ev.date.isValid() && ev.date > d) d = ev.date;
    return d;
}

void MapData::setStateOwnerAt(int stateId, const QString &tag, const QDate &date)
{
    StateDef *st = state(stateId);
    if (!st || !date.isValid()) return;
    bool found = false;
    for (StateOwnerEvent &ev : st->events) {
        if (ev.date == date) {
            ev.owner = tag;
            found = true;
            break;
        }
    }
    if (!found) {
        StateOwnerEvent ev;
        ev.date = date;
        ev.owner = tag;
        st->events << ev;
    }
    std::sort(st->events.begin(), st->events.end(), [](const StateOwnerEvent &a, const StateOwnerEvent &b) {
        return a.date < b.date;
    });
    st->eventsDirty = true;
    st->dirty = true;
    dirty = true;
    setCurrentDate(currentDate);
}

void MapData::removeStateEventAt(int stateId, const QDate &date)
{
    StateDef *st = state(stateId);
    if (!st) return;
    for (int i = st->events.size() - 1; i >= 0; --i)
        if (st->events[i].date == date) st->events.remove(i);
    st->eventsDirty = true;
    st->dirty = true;
    dirty = true;
    setCurrentDate(currentDate);
}

void MapData::setStateControllerAt(int stateId, const QString &tag, const QDate &date)
{
    StateDef *st = state(stateId);
    if (!st || !date.isValid()) return;
    bool found = false;
    for (StateOwnerEvent &ev : st->events) {
        if (ev.date == date) {
            ev.controller = tag;
            found = true;
            break;
        }
    }
    if (!found) {
        StateOwnerEvent ev;
        ev.date = date;
        ev.controller = tag;
        st->events << ev;
    }
    std::sort(st->events.begin(), st->events.end(), [](const StateOwnerEvent &a, const StateOwnerEvent &b) {
        return a.date < b.date;
    });
    st->eventsDirty = true;
    st->dirty = true;
    dirty = true;
    setCurrentDate(currentDate);
}

void MapData::setStateCoreAt(int stateId, const QString &tag, const QDate &date)
{
    StateDef *st = state(stateId);
    if (!st || tag.trimmed().isEmpty() || !date.isValid()) return;
    const QString t = tag.trimmed().toUpper();
    if (date <= QDate(1936, 1, 1)) {
        if (!st->cores.contains(t)) {
            st->cores << t;
            st->cores.sort();
            st->coresDirty = true;
        }
    } else {
        StateOwnerEvent *ev = nullptr;
        for (StateOwnerEvent &e : st->events) {
            if (e.date == date) { ev = &e; break; }
        }
        if (!ev) {
            StateOwnerEvent e;
            e.date = date;
            st->events << e;
            ev = &st->events.last();
        }
        if (!ev->addCores.contains(t)) ev->addCores << t;
        std::sort(st->events.begin(), st->events.end(), [](const StateOwnerEvent &a, const StateOwnerEvent &b) {
            return a.date < b.date;
        });
        st->eventsDirty = true;
    }
    st->dirty = true;
    dirty = true;
    setCurrentDate(currentDate);
}

int MapData::fillAdjacentEmptyTiles(int stateId)
{
    StateDef *st = state(stateId);
    if (!st || width <= 0 || height <= 0) return 0;
    const int maxId = provState.size();
    QVector<char> land(maxId, 0);
    for (int i = 0; i < maxId; ++i) {
        const ProvinceDef *d = def(i);
        if (d && !d->sea && !d->lake) land[i] = 1;
    }
    const size_t n = size_t(width) * size_t(height);
    std::vector<unsigned char> seen(n, 0);
    std::vector<uint32_t> queue;
    queue.reserve(1 << 20);

    auto sidAt = [&](uint32_t id) -> int {
        return int(id) < maxId ? provState[int(id)] : 0;
    };
    auto pushIfEmpty = [&](size_t p) {
        const uint32_t id = idAt[p];
        if (!land.value(int(id), 0) || sidAt(id) != 0 || seen[p]) return;
        seen[p] = 1;
        queue.push_back(uint32_t(p));
    };

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const size_t p = size_t(y) * size_t(width) + size_t(x);
            const uint32_t id = idAt[p];
            if (!land.value(int(id), 0) || sidAt(id) != 0) continue;
            const int xl = (x + width - 1) % width, xr = (x + 1) % width;
            bool adj = sidAt(idAt[size_t(y) * width + xl]) == stateId ||
                       sidAt(idAt[size_t(y) * width + xr]) == stateId;
            if (!adj && y > 0) adj = sidAt(idAt[size_t(y - 1) * width + x]) == stateId;
            if (!adj && y + 1 < height) adj = sidAt(idAt[size_t(y + 1) * width + x]) == stateId;
            if (adj) pushIfEmpty(p);
        }
    }

    QSet<int> added;
    size_t head = 0;
    while (head < queue.size()) {
        const uint32_t p = queue[head++];
        const int x = int(p % uint32_t(width));
        const int y = int(p / uint32_t(width));
        added.insert(int(idAt[p]));
        const int xl = (x + width - 1) % width, xr = (x + 1) % width;
        pushIfEmpty(size_t(y) * width + xl);
        pushIfEmpty(size_t(y) * width + xr);
        if (y > 0) pushIfEmpty(size_t(y - 1) * width + x);
        if (y + 1 < height) pushIfEmpty(size_t(y + 1) * width + x);
    }
    if (added.isEmpty()) return 0;
    QVector<int> tiles;
    tiles.reserve(added.size());
    for (int t : added) tiles << t;
    std::sort(tiles.begin(), tiles.end());
    assignTilesToState(tiles, stateId);
    return tiles.size();
}

int MapData::fillAdjacentEmptySeaTiles(int zoneId)
{
    StrategicRegion *target = region(zoneId);
    if (!target || !regionIsNaval(zoneId) || width <= 0 || height <= 0) return 0;
    int maxId = 0;
    for (auto it = defs.constBegin(); it != defs.constEnd(); ++it)
        maxId = std::max(maxId, it.key());
    if (maxId <= 0) return 0;
    QVector<char> sea(maxId + 1, 0);
    QVector<int> zoneAt(maxId + 1, 0);
    for (auto it = defs.constBegin(); it != defs.constEnd(); ++it) {
        if (it.value().sea) sea[it.key()] = 1;
        zoneAt[it.key()] = provToRegion.value(it.key(), 0);
    }
    for (int p : target->provinces)
        if (p >= 0 && p <= maxId) zoneAt[p] = zoneId;

    const size_t n = size_t(width) * size_t(height);
    std::vector<unsigned char> seen(n, 0);
    std::vector<uint32_t> queue;
    queue.reserve(1 << 20);
    auto pushIfEmpty = [&](size_t p) {
        const uint32_t id = idAt[p];
        const int i = int(id);
        if (i <= 0 || i > maxId || !sea[i] || zoneAt[i] != 0 || seen[p]) return;
        seen[p] = 1;
        queue.push_back(uint32_t(p));
    };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const size_t p = size_t(y) * size_t(width) + size_t(x);
            const int id = int(idAt[p]);
            if (id <= 0 || id > maxId || !sea[id] || zoneAt[id] != zoneId) continue;
            const int xl = (x + width - 1) % width, xr = (x + 1) % width;
            pushIfEmpty(size_t(y) * width + xl);
            pushIfEmpty(size_t(y) * width + xr);
            if (y > 0) pushIfEmpty(size_t(y - 1) * width + x);
            if (y + 1 < height) pushIfEmpty(size_t(y + 1) * width + x);
        }
    }

    QSet<int> added;
    size_t head = 0;
    while (head < queue.size()) {
        const uint32_t p = queue[head++];
        const int x = int(p % uint32_t(width));
        const int y = int(p / uint32_t(width));
        const int id = int(idAt[p]);
        if (id <= 0 || id > maxId || !sea[id] || zoneAt[id] != 0) continue;
        added.insert(id);
        const int xl = (x + width - 1) % width, xr = (x + 1) % width;
        pushIfEmpty(size_t(y) * width + xl);
        pushIfEmpty(size_t(y) * width + xr);
        if (y > 0) pushIfEmpty(size_t(y - 1) * width + x);
        if (y + 1 < height) pushIfEmpty(size_t(y + 1) * width + x);
    }
    if (added.isEmpty()) return 0;
    QVector<int> tiles;
    for (int t : added) tiles << t;
    std::sort(tiles.begin(), tiles.end());
    for (int t : tiles) {
        if (!target->provinces.contains(t)) target->provinces << t;
        provToRegion[t] = zoneId;
    }
    regionsDirty = true;
    dirty = true;
    return tiles.size();
}

bool MapData::removeTilesFromStates(const QVector<int> &tiles)
{
    bool any = false;
    for (StateDef &s : states) {
        bool changed = false;
        for (int t : tiles)
            if (s.provinces.removeAll(t) > 0) changed = true;
        if (changed) {
            s.dirty = true;
            any = true;
        }
    }
    if (any) {
        dirty = true;
        rebuildStateIndex();
    }
    return any;
}

bool MapData::assignTilesToState(const QVector<int> &tiles, int stateId)
{
    StateDef *target = state(stateId);
    if (!target) return false;
    for (int t : tiles) {
        const ProvinceDef *d = def(t);
        if (!d || d->sea || d->lake) return false;   // states are land-only
    }
    for (StateDef &s : states) {
        bool changed = false;
        for (int t : tiles) {
            const int n = s.provinces.removeAll(t);
            if (n > 0) changed = true;
        }
        if (changed) {
            s.dirty = true;
            dirty = true;
        }
    }
    target = state(stateId);
    for (int t : tiles)
        if (!target->provinces.contains(t)) target->provinces << t;
    std::sort(target->provinces.begin(), target->provinces.end());
    target->dirty = true;
    dirty = true;
    rebuildStateIndex();
    return true;
}

bool MapData::loadBuildings()
{
    buildings.clear();
    QFile f(QDir(sourceDir).filePath("buildings.txt"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        const QStringList p = line.split(';');
        if (p.size() < 6) continue;
        bool okId = false, okX = false, okY = false, okZ = false;
        Building b;
        b.province = p[0].trimmed().toInt(&okId);
        b.type = p[1].trimmed();
        b.x = p[2].trimmed().toDouble(&okX);
        b.y = p[3].trimmed().toDouble(&okY);
        b.z = p[4].trimmed().toDouble(&okZ);
        b.rot = p[5].trimmed().toDouble();
        if (!okId || b.province <= 0 || b.type.isEmpty() || !okX || !okY || !okZ) continue;
        buildings << b;
    }
    return true;
}

bool MapData::loadRailways()
{
    railways.clear();
    QFile f(QDir(sourceDir).filePath("railways.txt"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        const QStringList p = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        if (p.size() < 3) continue;
        Railway r;
        r.level = p[0].toInt();
        const int count = p[1].toInt();
        for (int i = 0; i < count && 2 + i < p.size(); ++i) r.provinces << p[2 + i].toInt();
        if (r.provinces.size() >= 2) railways << r;
    }
    return true;
}

bool MapData::writeBuildings(QString *err)
{
    const QString base = writeBaseDir.isEmpty() ? sourceDir : writeBaseDir;
    if (buildingsDirty && base.isEmpty()) {
        if (err) *err = "没有地图目录";
        return false;
    }
    const QString path = QDir(base).filePath("buildings.txt");
    backupFile(path);
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (err) *err = f.errorString();
        return false;
    }
    QByteArray out;
    for (const Building &b : buildings) {
        out += QString("%1;%2;%3;%4;%5;%6;0\n")
                   .arg(b.province)
                   .arg(b.type)
                   .arg(QString::number(b.x, 'f', 2))
                   .arg(QString::number(b.y, 'f', 2))
                   .arg(QString::number(b.z, 'f', 2))
                   .arg(QString::number(b.rot, 'f', 2))
                   .toUtf8();
    }
    f.write(out);
    if (!f.commit()) {
        if (err) *err = f.errorString();
        return false;
    }
    buildingsDirty = false;
    return true;
}

bool MapData::writeRailways(QString *err)
{
    const QString base = writeBaseDir.isEmpty() ? sourceDir : writeBaseDir;
    const QString path = QDir(base).filePath("railways.txt");
    backupFile(path);
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (err) *err = f.errorString();
        return false;
    }
    QByteArray out;
    for (const Railway &r : railways) {
        out += QString("%1 %2 ").arg(r.level).arg(r.provinces.size()).toUtf8();
        for (int p : r.provinces) out += QString("%1 ").arg(p).toUtf8();
        out += '\n';
    }
    f.write(out);
    if (!f.commit()) {
        if (err) *err = f.errorString();
        return false;
    }
    railwaysDirty = false;
    return true;
}

int MapData::buildingsAt(int tile, const QString &type) const
{
    int n = 0;
    for (const Building &b : buildings)
        if (b.province == tile && b.type == type) ++n;
    return n;
}

int MapData::buildingCountAt(int tile) const
{
    int n = 0;
    for (const Building &b : buildings)
        if (b.province == tile) ++n;
    return n;
}

int MapData::tileBuildingLimit(int tile) const
{
    return tileBuildingLimits.value(tile, 0);
}

int MapData::stateBuildingSlotLimit(int stateId) const
{
    const StateDef *st = state(stateId);
    if (!st) return 0;
    const int base = stateCategorySlots.value(st->category, 2);
    return qMax(0, int(std::floor(base * st->buildingsMaxLevelFactor)));
}

void MapData::setTileBuildingLimit(int tile, int maxBuildings)
{
    if (tile <= 0) return;
    if (maxBuildings > 0) tileBuildingLimits.insert(tile, maxBuildings);
    else tileBuildingLimits.remove(tile);
    dirty = true;
}

bool MapData::addBuildingAt(int tile, const QString &type, QString *err)
{
    const ProvinceDef *d = def(tile);
    if (!d || d->sea || d->lake) {
        if (err) *err = "该地块是海洋或湖泊，不能放置建筑。";
        return false;
    }
    const QRect bb = provinceBBox(tile);
    if (!bb.isValid()) {
        if (err) *err = "该地块没有有效像素。";
        return false;
    }
    int px = -1, py = -1;
    const QPoint c = provinceCenter(tile);
    if (c.x() >= 0 && c.y() >= 0 && int(idAt[size_t(c.y()) * width + c.x()]) == tile) {
        px = c.x(); py = c.y();
    } else {
        for (int y = bb.top(); y <= bb.bottom() && px < 0; ++y)
            for (int x = bb.left(); x <= bb.right(); ++x)
                if (int(idAt[size_t(y) * width + x]) == tile) { px = x; py = y; break; }
    }
    if (px < 0) {
        if (err) *err = "该地块没有有效陆地像素。";
        return false;
    }
    Building b;
    b.province = tile;
    b.type = type;
    b.x = px;
    b.y = (heightBmp.idx.size() > size_t(py) * width + px) ? heightBmp.idx[size_t(py) * width + px] * 0.1 : 0.0;
    b.z = height - 1 - py;
    b.rot = 0.0;
    buildings << b;
    buildingsDirty = true;
    return true;
}

int MapData::removeBuildingsAt(int tile, const QString &type)
{
    int removed = 0;
    for (int i = buildings.size() - 1; i >= 0; --i) {
        if (buildings[i].province == tile && buildings[i].type == type) {
            buildings.remove(i);
            ++removed;
        }
    }
    if (removed) buildingsDirty = true;
    return removed;
}

int MapData::generateBuildingsForState(int stateId, int count, const QStringList &types)
{
    StateDef *st = state(stateId);
    if (!st || count <= 0 || types.isEmpty()) return 0;
    QVector<int> tiles;
    QVector<int> coastal;
    for (int t : st->provinces) {
        const ProvinceDef *d = def(t);
        if (!d || d->sea || d->lake || pixelCount(t) <= 0) continue;
        tiles << t;
        bool isCoast = d->coastal;
        if (!isCoast) {
            const QRect bb = provinceBBox(t);
            if (bb.isValid()) {
                for (int y = bb.top(); y <= bb.bottom() && !isCoast; ++y) {
                    for (int x = bb.left(); x <= bb.right(); ++x) {
                        if (int(idAt[size_t(y) * width + x]) != t) continue;
                        const int nx = (x + width - 1) % width, px2 = (x + 1) % width;
                        for (int dy = -1; dy <= 1 && !isCoast; ++dy) {
                            const int ny = y + dy;
                            if (ny < 0 || ny >= height) continue;
                            for (int dx : {nx, px2, x}) {
                                const ProvinceDef *nd = def(int(idAt[size_t(ny) * width + dx]));
                                if (nd && nd->sea) { isCoast = true; break; }
                            }
                        }
                        if (isCoast) break;
                    }
                }
            }
        }
        if (isCoast) coastal << t;
    }
    if (tiles.isEmpty()) return 0;
    QRandomGenerator rng(QRandomGenerator::global()->generate());
    int added = 0;
    for (int k = 0; k < count; ++k) {
        const QString type = types.at(int(rng.bounded(types.size())));
        const bool needsCoast = (type == "dockyard" || type == "naval_base");
        const QVector<int> &pool = (needsCoast && !coastal.isEmpty()) ? coastal : tiles;
        if (needsCoast && coastal.isEmpty()) continue;
        const int tile = pool.at(int(rng.bounded(pool.size())));
        const QRect bb = provinceBBox(tile);
        if (!bb.isValid()) continue;
        int px = -1, py = -1;
        for (int attempt = 0; attempt < 200; ++attempt) {
            const int x = bb.left() + int(rng.bounded(bb.width()));
            const int y = bb.top() + int(rng.bounded(bb.height()));
            if (int(idAt[size_t(y) * width + x]) != tile) continue;
            // avoid literally standing in water next to the coast
            px = x; py = y; break;
        }
        if (px < 0) continue;
        Building b;
        b.province = tile;
        b.type = type;
        b.x = px;
        b.y = (heightBmp.idx.size() > size_t(py) * width + px)
                  ? heightBmp.idx[size_t(py) * width + px] * 0.1
                  : 0.0;
        b.z = height - 1 - py;
        b.rot = rng.generateDouble() * 6.2831853;
        buildings << b;
        ++added;
    }
    if (added) buildingsDirty = true;
    return added;
}

void MapData::ensureTileAdjacency() const
{
    if (tileAdjacencyBuilt) return;
    tileAdjacencyBuilt = true;
    tileAdjacency.clear();
    if (width <= 0 || height <= 0) return;
    auto land = [&](uint32_t id) {
        const ProvinceDef *d = def(int(id));
        return d && !d->sea && !d->lake;
    };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const size_t p = size_t(y) * size_t(width) + size_t(x);
            const uint32_t a = idAt[p];
            if (!land(a)) continue;
            const uint32_t right = idAt[size_t(y) * width + size_t((x + 1) % width)];
            if (right != a && land(right)) {
                tileAdjacency[int(a)].insert(int(right));
                tileAdjacency[int(right)].insert(int(a));
            }
            if (y + 1 < height) {
                const uint32_t down = idAt[size_t(y + 1) * width + size_t(x)];
                if (down != a && land(down)) {
                    tileAdjacency[int(a)].insert(int(down));
                    tileAdjacency[int(down)].insert(int(a));
                }
            }
        }
    }
}

QVector<int> MapData::shortestProvincePath(int from, int to) const
{
    if (from == to) return QVector<int>() << from;
    ensureTileAdjacency();
    QHash<int, int> prev;
    QQueue<int> q;
    prev.insert(from, -1);
    q.enqueue(from);
    while (!q.isEmpty()) {
        const int cur = q.dequeue();
        if (cur == to) break;
        const auto it = tileAdjacency.constFind(cur);
        if (it == tileAdjacency.constEnd()) continue;
        for (int n : it.value()) {
            if (prev.contains(n)) continue;
            prev.insert(n, cur);
            q.enqueue(n);
        }
    }
    if (!prev.contains(to)) return {};
    QVector<int> rev;
    int cur = to;
    while (cur != -1) {
        rev << cur;
        cur = prev.value(cur, -1);
    }
    std::reverse(rev.begin(), rev.end());
    return rev;
}

QVector<int> MapData::buildRailwayPath(const QVector<int> &waypoints) const
{
    QVector<int> pts;
    for (int t : waypoints)
        if (t > 0 && !pts.contains(t)) pts << t;
    if (pts.size() < 2) return {};
    std::sort(pts.begin(), pts.end());
    QVector<int> path;
    int current = pts.takeFirst();
    path << current;
    while (!pts.isEmpty()) {
        int bestIdx = -1;
        QVector<int> bestPath;
        for (int i = 0; i < pts.size(); ++i) {
            const QVector<int> p = shortestProvincePath(current, pts[i]);
            if (p.size() < 2) continue;
            if (bestIdx < 0 || p.size() < bestPath.size()) {
                bestIdx = i;
                bestPath = p;
            }
        }
        if (bestIdx < 0) break;
        for (int k = 1; k < bestPath.size(); ++k) path << bestPath[k];
        current = pts.takeAt(bestIdx);
    }
    return path.size() >= 2 ? path : QVector<int>();
}

bool MapData::addRailway(int level, const QVector<int> &provinces)
{
    if (provinces.size() < 2) return false;
    Railway r;
    r.level = qBound(1, level, 5);
    r.provinces = provinces;
    railways << r;
    railwaysDirty = true;
    return true;
}

bool MapData::assignStateToStrategicRegion(int stateId, int regionId)
{
    StateDef *st = state(stateId);
    if (!st) return false;
    StrategicRegion *target = nullptr;
    for (StrategicRegion &r : regions) if (r.id == regionId) { target = &r; break; }
    if (!target) return false;
    for (StrategicRegion &r : regions) {
        for (int p : st->provinces) r.provinces.removeAll(p);
    }
    for (int p : st->provinces) {
        if (!target->provinces.contains(p)) target->provinces << p;
        provToRegion[p] = regionId;
    }
    regionsDirty = true;
    return true;
}

StrategicRegion *MapData::region(int regionId)
{
    for (StrategicRegion &r : regions) if (r.id == regionId) return &r;
    return nullptr;
}

const StrategicRegion *MapData::region(int regionId) const
{
    for (const StrategicRegion &r : regions) if (r.id == regionId) return &r;
    return nullptr;
}

int MapData::createSeaZone(int tileId, int requestedId, const QString &displayName, QString *err)
{
    const ProvinceDef *d = def(tileId);
    if (!d || (!d->sea && !d->lake)) {
        if (err) *err = "只能在海洋地块上创建海域。";
        return 0;
    }
    int id = requestedId > 0 ? requestedId : nextStrategicRegionId();
    if (region(id)) {
        if (err) *err = QString("海域 ID %1 已存在。").arg(id);
        return 0;
    }
    StrategicRegion r;
    r.id = id;
    r.name = QString("STRATEGICREGION_%1").arg(id);
    r.navalTerrain = "water_shallow_sea";
    r.naval = true;
    r.isNew = true;
    r.provinces << tileId;
    regions << r;
    if (!assignTileToStrategicRegion(tileId, id)) {
        regions.removeLast();
        if (err) *err = "无法把地块加入新海域。";
        return 0;
    }
    QString key = r.name;
    QString locErr;
    setLocalisation(key, displayName.trimmed().isEmpty()
                            ? QString("新海域 %1").arg(id) : displayName.trimmed(), &locErr);
    regionsDirty = true;
    dirty = true;
    return id;
}

bool MapData::deleteSeaZone(int zoneId, QString *err)
{
    int idx = -1;
    for (int i = 0; i < regions.size(); ++i)
        if (regions[i].id == zoneId) { idx = i; break; }
    if (idx < 0) {
        if (err) *err = QString("找不到海域 %1").arg(zoneId);
        return false;
    }
    const StrategicRegion &r = regions[idx];
    if (!r.naval && !regionIsNaval(zoneId)) {
        if (err) *err = QString("%1 不是海域").arg(zoneId);
        return false;
    }
    deletedSeaZoneFiles.insert(zoneId, r.file.isEmpty()
        ? QString("strategicregions/%1-New%2Zone.txt")
              .arg(r.id).arg(r.navalTerrain.isEmpty() ? "Air" : "Sea")
        : r.file);
    for (int p : r.provinces) provToRegion.remove(p);
    regions.removeAt(idx);
    regionsDirty = true;
    dirty = true;
    return true;
}

bool MapData::deleteAirZone(int zoneId, QString *err)
{
    int idx = -1;
    for (int i = 0; i < regions.size(); ++i)
        if (regions[i].id == zoneId) { idx = i; break; }
    if (idx < 0) {
        if (err) *err = QString("找不到空域 %1").arg(zoneId);
        return false;
    }
    const StrategicRegion &r = regions[idx];
    if (r.naval || regionIsNaval(zoneId)) {
        if (err) *err = QString("%1 是海域，不是空域").arg(zoneId);
        return false;
    }
    deletedSeaZoneFiles.insert(zoneId, r.file.isEmpty()
        ? QString("strategicregions/%1-New%2Zone.txt")
              .arg(r.id).arg(r.navalTerrain.isEmpty() ? "Air" : "Sea")
        : r.file);
    for (int p : r.provinces) provToRegion.remove(p);
    regions.removeAt(idx);
    regionsDirty = true;
    dirty = true;
    return true;
}

int MapData::createAirZone(int tileId, int requestedId, const QString &displayName, QString *err)
{
    const ProvinceDef *d = def(tileId);
    if (!d || d->sea || d->lake) {
        if (err) *err = "只能在陆地地块上创建空域。";
        return 0;
    }
    int id = requestedId > 0 ? requestedId : nextStrategicRegionId();
    if (region(id)) {
        if (err) *err = QString("空域 ID %1 已存在。").arg(id);
        return 0;
    }
    StrategicRegion r;
    r.id = id;
    r.name = QString("STRATEGICREGION_%1").arg(id);
    r.naval = false;
    r.isNew = true;
    r.provinces << tileId;
    regions << r;
    if (!assignTileToStrategicRegion(tileId, id)) {
        regions.removeLast();
        if (err) *err = "无法把地块加入新空域。";
        return 0;
    }
    QString locErr;
    setLocalisation(r.name, displayName.trimmed().isEmpty()
                               ? QString("新空域 %1").arg(id) : displayName.trimmed(), &locErr);
    regionsDirty = true;
    dirty = true;
    return id;
}

bool MapData::removeTileFromStrategicRegions(int tileId)
{
    bool found = false;
    for (StrategicRegion &r : regions) {
        if (r.provinces.removeAll(tileId) > 0) found = true;
    }
    provToRegion.remove(tileId);
    if (found) {
        regionsDirty = true;
        dirty = true;
    }
    return found;
}

bool MapData::assignTileToStrategicRegion(int tileId, int regionId)
{
    if (tileId <= 0) return false;
    StrategicRegion *target = nullptr;
    for (StrategicRegion &r : regions) if (r.id == regionId) { target = &r; break; }
    if (!target) return false;
    for (StrategicRegion &r : regions) r.provinces.removeAll(tileId);
    if (!target->provinces.contains(tileId)) target->provinces << tileId;
    provToRegion[tileId] = regionId;
    regionsDirty = true;
    dirty = true;
    return true;
}

bool MapData::regionIsNaval(int regionId) const
{
    for (const StrategicRegion &r : regions) {
        if (r.id != regionId) continue;
        if (r.naval) return true;
        if (r.provinces.isEmpty()) return false;
        int sea = 0, land = 0;
        for (int p : r.provinces) {
            const ProvinceDef *d = def(p);
            if (!d) continue;
            if (d->sea || d->lake) ++sea;
            else ++land;
        }
        return sea > land;
    }
    return false;
}

int MapData::supplyAreaOfState(int stateId) const
{
    const int assigned = stateSupplyArea.value(stateId, 0);
    if (assigned > 0) return assigned;
    // Vanilla after 1.11 ships only a single legacy supply area.  Treat states
    // without an explicit entry as belonging to it so the editor shows a real
    // area instead of an empty combo box.
    if (supplyAreas.size() == 1) return supplyAreas.first().id;
    return 0;
}

bool MapData::assignStateToSupplyArea(int stateId, int areaId)
{
    if (stateId <= 0) return false;
    if (areaId != 0) {
        bool found = false;
        for (const SupplyArea &a : supplyAreas) if (a.id == areaId) { found = true; break; }
        if (!found) return false;
    }
    for (SupplyArea &a : supplyAreas) a.states.removeAll(stateId);
    for (SupplyArea &a : supplyAreas) {
        if (a.id == areaId) {
            a.states << stateId;
            std::sort(a.states.begin(), a.states.end());
            break;
        }
    }
    stateSupplyArea.clear();
    for (const SupplyArea &a : supplyAreas)
        for (int sid : a.states) stateSupplyArea.insert(sid, a.id);
    supplyAreasDirty = true;
    dirty = true;
    return true;
}

bool MapData::saveSupplyAreas(QString *err)
{
    for (const SupplyArea &a : supplyAreas) {
        if (a.file.isEmpty() || !QFileInfo::exists(a.file)) continue;
        QString targetFile = a.file;
        if (!writeBaseDir.isEmpty()) {
            const QString rel = QDir(sourceDir).relativeFilePath(a.file);
            targetFile = QDir(writeBaseDir).filePath(rel);
            QDir().mkpath(QFileInfo(targetFile).absolutePath());
            if (!QFileInfo::exists(targetFile) && !QFile::copy(a.file, targetFile)) continue;
        }
        QFile f(targetFile);
        if (!f.open(QIODevice::ReadOnly)) {
            if (err) *err = f.errorString();
            return false;
        }
        QString text = QString::fromUtf8(f.readAll());
        f.close();
        QStringList ids;
        for (int sid : a.states) ids << QString::number(sid);
        const QString repl = "states={\n\t\t" + ids.join(' ') + " \n\t}";
        QRegularExpression re("states\\s*=\\s*\\{[^}]*\\}");
        const auto m = re.match(text);
        if (!m.hasMatch()) continue;
        text.replace(m.capturedStart(), m.capturedLength(), repl);
        backupFile(targetFile);
        QSaveFile out(targetFile);
        if (!out.open(QIODevice::WriteOnly)) {
            if (err) *err = QString("无法写入 %1").arg(targetFile);
            return false;
        }
        out.write(text.toUtf8());
        if (!out.commit()) {
            if (err) *err = QString("保存失败: %1").arg(targetFile);
            return false;
        }
    }
    supplyAreasDirty = false;
    return true;
}

bool MapData::saveStrategicRegions(QString *err)
{
    for (const StrategicRegion &r : regions) {
        if (r.isNew) {
            if (writeBaseDir.isEmpty()) {
                if (err) *err = "新建海域需要保存到项目目录";
                return false;
            }
            const QString dir = QDir(writeBaseDir).filePath("strategicregions");
            QDir().mkpath(dir);
            QStringList ids;
            for (int p : r.provinces) ids << QString::number(p);
            QString text = QString("strategic_region={\n\tid=%1\n\tname=\"%2\"\n")
                               .arg(r.id).arg(r.name);
            if (!r.navalTerrain.isEmpty())
                text += QString("\tnaval_terrain=%1\n").arg(r.navalTerrain);
            text += QString("\tprovinces={\n\t\t%3 \n\t}\n}\n").arg(ids.join(' '));
            const QString targetFile = QDir(dir).filePath(
                QString("%1-New%2Zone.txt").arg(r.id).arg(r.navalTerrain.isEmpty() ? "Air" : "Sea"));
            backupFile(targetFile);
            QSaveFile out(targetFile);
            if (!out.open(QIODevice::WriteOnly)) {
                if (err) *err = out.errorString();
                return false;
            }
            out.write(text.toUtf8());
            if (!out.commit()) {
                if (err) *err = out.errorString();
                return false;
            }
            continue;
        }
        if (r.file.isEmpty() || !QFileInfo::exists(r.file)) continue;
        QString targetFile = r.file;
        if (!writeBaseDir.isEmpty()) {
            const QString rel = QDir(sourceDir).relativeFilePath(r.file);
            targetFile = QDir(writeBaseDir).filePath(rel);
            QDir().mkpath(QFileInfo(targetFile).absolutePath());
            if (!QFileInfo::exists(targetFile) && !QFile::copy(r.file, targetFile)) continue;
        }
        QFile f(targetFile);
        if (!f.open(QIODevice::ReadOnly)) {
            if (err) *err = f.errorString();
            return false;
        }
        QString text = QString::fromUtf8(f.readAll());
        f.close();
        QStringList ids;
        for (int p : r.provinces) ids << QString::number(p);
        if (!r.name.isEmpty()) {
            QRegularExpression nre("\\bname\\s*=\\s*(?:\"[^\"]*\"|[A-Za-z0-9_.-]+)");
            text.replace(nre, "name=\"" + r.name + "\"");
        }
        if (!r.navalTerrain.isEmpty()) {
            QRegularExpression tre("\\bnaval_terrain\\s*=\\s*[A-Za-z0-9_]+");
            if (text.contains(tre))
                text.replace(tre, "naval_terrain=" + r.navalTerrain);
            else {
                const int close = text.lastIndexOf('}');
                if (close >= 0)
                    text.insert(close, QString("\tnaval_terrain=%1\n").arg(r.navalTerrain));
            }
        }
        const QString repl = "provinces={\n\t\t" + ids.join(' ') + " \n\t}";
        QRegularExpression re("provinces\\s*=\\s*\\{[^}]*\\}");
        const auto m = re.match(text);
        if (!m.hasMatch()) continue;
        text.replace(m.capturedStart(), m.capturedLength(), repl);
        backupFile(targetFile);
        QSaveFile out(targetFile);
        if (!out.open(QIODevice::WriteOnly)) {
            if (err) *err = out.errorString();
            return false;
        }
        out.write(text.toUtf8());
        if (!out.commit()) {
            if (err) *err = out.errorString();
            return false;
        }
    }
    if (!deletedSeaZoneFiles.isEmpty()) {
        if (writeBaseDir.isEmpty()) {
            if (err) *err = "删除海域需要保存到项目目录";
            return false;
        }
        for (auto it = deletedSeaZoneFiles.constBegin(); it != deletedSeaZoneFiles.constEnd(); ++it) {
            QString targetFile;
            if (QFileInfo(it.value()).isAbsolute()) {
                const QString rel = QDir(sourceDir).relativeFilePath(it.value());
                targetFile = QDir(writeBaseDir).filePath(rel);
            } else {
                targetFile = QDir(writeBaseDir).filePath(it.value());
            }
            if (QFileInfo(targetFile).absolutePath() == QDir(sourceDir).absolutePath())
                continue;
            QFile::remove(targetFile);
        }
        deletedSeaZoneFiles.clear();
    }
    regionsDirty = false;
    return true;
}

bool MapData::countryExists(const QString &tag) const
{
    const QString t = tag.trimmed().toUpper();
    for (const CountryDef &c : countries)
        if (c.tag.compare(t, Qt::CaseInsensitive) == 0) return true;
    return false;
}

bool MapData::createCountry(const QString &tag, uint32_t color, QString *err)
{
    const QString t = tag.trimmed().toUpper();
    if (t.size() != 3 || gameRoot.isEmpty()) {
        if (err) *err = "TAG 必须是 3 位，或尚未确定游戏/mod 根目录";
        return false;
    }
    if (countryExists(t)) {
        if (err) *err = "TAG 已存在";
        return false;
    }
    CountryDef c;
    c.tag = t;
    c.name = t;
    c.color = color;
    countries << c;
    countryIndex.insert(t, countries.size());
    newCountryTags.insert(t);
    dirty = true;
    return true;
}


QMap<QString, int> MapData::stateBuildingCounts(int stateId) const
{
    const StateDef *st = state(stateId);
    return st ? st->buildings : QMap<QString, int>();
}

QMap<QString, int> MapData::tileBuildingCounts(int stateId, int tileId) const
{
    const StateDef *st = state(stateId);
    return st ? st->provinceBuildings.value(tileId) : QMap<QString, int>();
}

QMap<int, int> MapData::stateVictoryPoints(int stateId) const
{
    const StateDef *st = state(stateId);
    return st ? st->victoryPoints : QMap<int, int>();
}

void MapData::setTileVictoryPoint(int stateId, int tileId, int points)
{
    StateDef *st = state(stateId);
    if (!st || tileId <= 0) return;
    if (points > 0) st->victoryPoints.insert(tileId, points);
    else st->victoryPoints.remove(tileId);
    st->victoryPointsDirty = true;
    st->dirty = true;
    dirty = true;
}

void MapData::setTileBuildingCounts(int stateId, int tileId, const QMap<QString, int> &counts)
{
    StateDef *st = state(stateId);
    if (!st || tileId <= 0) return;
    if (counts.isEmpty()) st->provinceBuildings.remove(tileId);
    else st->provinceBuildings.insert(tileId, counts);
    st->buildingsDirty = true;
    st->dirty = true;
    dirty = true;
}

void MapData::setStateBuildingCounts(int stateId, const QMap<QString, int> &counts)
{
    StateDef *st = state(stateId);
    if (!st) return;
    st->buildings = counts;
    st->buildingsDirty = true;
    st->dirty = true;
    dirty = true;
}

int MapData::regenerateBuildingsForState(int stateId, QString *err, int minCount)
{
    StateDef *st = state(stateId);
    if (!st) return 0;

    // Replace every existing 3D coordinate that belongs to this state.
    QSet<int> stateTiles;
    for (int t : st->provinces) stateTiles.insert(t);
    for (int i = buildings.size() - 1; i >= 0; --i)
        if (stateTiles.contains(buildings[i].province)) buildings.remove(i);
    buildingsDirty = true;

    QVector<int> landTiles;
    QVector<int> coastTiles;
    for (int t : st->provinces) {
        const ProvinceDef *d = def(t);
        if (!d || d->sea || d->lake || width <= 0 || height <= 0) continue;
        landTiles << t;
        if (d->coastal) coastTiles << t;
    }
    if (landTiles.isEmpty()) return 0;

    static const QSet<QString> noModel = {"infrastructure", "railway", "supply_hub",
                                          "bunker", "coastal_bunker"};
    QStringList landTypes;
    QStringList coastTypes;
    static const QStringList coastalNames = {"dockyard", "naval_base"};
    static const QStringList fallback = {"industrial_complex", "arms_factory", "anti_air_building",
                                         "synthetic_refinery", "air_base", "radar_station",
                                         "fuel_silo"};
    auto addType = [&](const QString &type) {
        if (noModel.contains(type)) return;
        if (coastalNames.contains(type)) coastTypes << type;
        else landTypes << type;
    };
    if (!st->buildings.isEmpty()) {
        for (auto it = st->buildings.constBegin(); it != st->buildings.constEnd(); ++it)
            for (int i = 0; i < it.value(); ++i) addType(it.key());
    }
    if (landTypes.isEmpty()) landTypes = fallback;
    if (coastTiles.isEmpty()) coastTypes.clear();
    else if (coastTypes.isEmpty()) coastTypes = coastalNames;

    QRandomGenerator rng(QRandomGenerator::global()->generate());
    auto placeOnTile = [&](int tile, const QString &type) -> bool {
        const QRect bb = provinceBBox(tile);
        if (!bb.isValid()) return false;
        int px = -1, py = -1;
        for (int attempt = 0; attempt < 160; ++attempt) {
            const int x = bb.left() + int(rng.bounded(qMax(1, bb.width())));
            const int y = bb.top() + int(rng.bounded(qMax(1, bb.height())));
            if (int(idAt[size_t(y) * width + x]) != tile) continue;
            px = x; py = y; break;
        }
        if (px < 0) {
            const QPoint c = provinceCenter(tile);
            if (c.x() < 0 || c.x() >= width || c.y() < 0 || c.y() >= height) return false;
            if (int(idAt[size_t(c.y()) * width + c.x()]) != tile) return false;
            px = c.x(); py = c.y();
        }
        Building b;
        b.province = tile;
        b.type = type;
        b.x = px;
        b.y = (heightBmp.idx.size() > size_t(py) * width + px)
                  ? heightBmp.idx[size_t(py) * width + px] * 0.1
                  : 0.0;
        b.z = height - 1 - py;
        b.rot = rng.generateDouble() * 6.2831853;
        buildings << b;
        return true;
    };

    int added = 0;
    // Per-tile defensive works (Maginot bunkers, coastal bunkers...) first.
    for (auto pit = st->provinceBuildings.constBegin(); pit != st->provinceBuildings.constEnd(); ++pit) {
        const int tile = pit.key();
        if (!stateTiles.contains(tile)) continue;
        for (auto it = pit.value().constBegin(); it != pit.value().constEnd(); ++it) {
            if (it.value() <= 0) continue;
            for (int k = 0; k < it.value(); ++k)
                if (placeOnTile(tile, it.key())) ++added;
        }
    }
    // Every land province of the state gets at least one coordinate.
    for (int tile : landTiles) {
        const QString type = landTypes.at(int(rng.bounded(landTypes.size())));
        if (placeOnTile(tile, type)) ++added;
    }
    // Then fill up to >= minCount (default 120) with random extra models.
    int guard = minCount + landTiles.size() * 2 + 50;
    while (added < minCount && guard-- > 0) {
        const bool useCoast = !coastTypes.isEmpty() && rng.bounded(100) < 18;
        if (useCoast) {
            const int tile = coastTiles.isEmpty() ? landTiles.at(int(rng.bounded(landTiles.size())))
                                                  : coastTiles.at(int(rng.bounded(coastTiles.size())));
            const QString type = coastTypes.at(int(rng.bounded(coastTypes.size())));
            if (placeOnTile(tile, type)) ++added;
        } else {
            const int tile = landTiles.at(int(rng.bounded(landTiles.size())));
            const QString type = landTypes.at(int(rng.bounded(landTypes.size())));
            if (placeOnTile(tile, type)) ++added;
        }
    }
    buildingsDirty = true;
    return added;
}

bool MapData::statesDirty() const
{
    for (const StateDef &s : states)
        if (s.dirty) return true;
    return false;
}

int MapData::nextStateId() const
{
    int id = 1;
    for (const StateDef &s : states) id = std::max(id, s.id + 1);
    return id;
}

int MapData::nextStrategicRegionId() const
{
    int id = 1;
    for (const StrategicRegion &r : regions) id = std::max(id, r.id + 1);
    return id;
}

int MapData::createState(const QVector<int> &tiles, const QString &nameKey, int requestedId)
{
    if (tiles.isEmpty()) return 0;
    for (int t : tiles) {
        const ProvinceDef *d = def(t);
        if (!d || d->sea || d->lake) return 0;   // never create states on water
    }
    if (requestedId > 0 && state(requestedId)) return 0;
    // A tile can only belong to one state: take it away from its old owner.
    for (StateDef &s : states) {
        bool changed = false;
        for (int t : tiles) {
            if (s.provinces.removeAll(t) > 0) changed = true;
        }
        if (changed) {
            s.dirty = true;
            dirty = true;
        }
    }
    int id = requestedId > 0 ? requestedId : nextStateId();
    StateDef st;
    st.id = id;
    st.name = nameKey.isEmpty() ? QString("STATE_%1").arg(id) : nameKey;
    st.category = "rural";
    st.manpower = 1000000;
    st.provinces = tiles;
    std::sort(st.provinces.begin(), st.provinces.end());
    st.dirty = true;
    st.isNew = true;
    st.file = QDir(statesDir).filePath(QString("%1-%2.txt").arg(id).arg(safeFilePart(st.name)));
    states << st;
    rebuildStateIndex();
    return id;
}

QString MapData::stateSource(int stateId) const
{
    if (stateSourceOverrides.contains(stateId)) return stateSourceOverrides.value(stateId);
    const StateDef *st = state(stateId);
    if (!st) return QString();
    return st->file.isEmpty() ? st->rawBlock : readTextFile(st->file);
}

bool MapData::setStateSource(int stateId, const QString &text, QString *err)
{
    StateDef *st = state(stateId);
    if (!st) {
        if (err) *err = "省份不存在。";
        return false;
    }
    if (!QRegularExpression("\\bstate\\s*=\\s*\\{").match(text).hasMatch()) {
        if (err) *err = "源代码中缺少 state = { ... } 块。";
        return false;
    }
    stateSourceOverrides.insert(stateId, text);
    st->rawBlock = text;
    st->dirty = true;
    dirty = true;
    return true;
}

bool MapData::deleteState(int stateId, QString *err)
{
    auto it = stateIndex.find(stateId);
    if (it == stateIndex.end()) return false;
    StateDef st = states[it.value()];
    if (!st.isNew && !st.file.isEmpty())
        deletedStateFiles.insert(QFileInfo(st.file).fileName());
    stateSourceOverrides.remove(stateId);
    states.remove(it.value());
    rebuildStateIndex();
    dirty = true;
    return true;
}

static QString patchStateBlock(QString block, const StateDef &st)
{
    QRegularExpression re;
    re = QRegularExpression("\\bname\\s*=\\s*(?:\"[^\"]*\"|[A-Za-z0-9_.-]+)");
    if (block.contains(re)) block.replace(re, "name=\"" + st.name + "\"");

    re = QRegularExpression("\\bmanpower\\s*=\\s*\\d+");
    if (block.contains(re)) block.replace(re, QString("manpower = %1").arg(st.manpower));

    re = QRegularExpression("\\bstate_category\\s*=\\s*[A-Za-z0-9_]+");
    if (block.contains(re)) block.replace(re, "state_category = " + st.category);

    if (st.resourcesDirty) {
        QString rb = "{";
        for (auto it = st.resources.constBegin(); it != st.resources.constEnd(); ++it)
            rb += QString("\n\t\t%1 = %2").arg(it.key()).arg(it.value());
        rb += "\n\t}";
        int rs = 0, re2 = 0;
        if (namedBlockSpan(block, "resources", &rs, &re2))
            block.replace(rs, re2 - rs + 1, rb);
        else {
            const int close = block.lastIndexOf('}');
            if (close >= 0) block.insert(close, QString("\n\tresources = %1\n").arg(rb));
        }
    }

    if (st.maxLevelFactorDirty) {
        re = QRegularExpression("\\bbuildings_max_level_factor\\s*=\\s*[0-9]+(?:\\.[0-9]+)?");
        const QString val = QString::number(st.buildingsMaxLevelFactor, 'f', 3);
        if (block.contains(re)) block.replace(re, "buildings_max_level_factor = " + val);
        else {
            const int close = block.lastIndexOf('}');
            if (close >= 0) block.insert(close, QString("\n\tbuildings_max_level_factor = %1\n").arg(val));
        }
    }

    if (st.suppliesDirty) {
        re = QRegularExpression("\\blocal_supplies\\s*=\\s*[0-9]+(?:\\.[0-9]+)?");
        const QString val = QString::number(st.localSupplies, 'f', 2);
        if (block.contains(re)) block.replace(re, "local_supplies = " + val);
        else {
            const int close = block.lastIndexOf('}');
            if (close >= 0) block.insert(close, QString("\n\tlocal_supplies = %1\n").arg(val));
        }
    }

    re = QRegularExpression("\\bprovinces\\s*=\\s*\\{");
    auto m = re.match(block);
    if (m.hasMatch()) {
        const int open = m.capturedEnd() - 1;
        const int end = blockEndPos(block, open);
        if (end > open) {
            QString list;
            for (int p : st.provinces) list += QString(" %1").arg(p);
            const QString nb = "{\n\t\t" + list.trimmed() + " \n\t}";
            block.replace(open, end - open + 1, nb);
        }
    }

    re = QRegularExpression("\\bhistory\\s*=\\s*\\{");
    auto mh = re.match(block);
    if (mh.hasMatch()) {
        const int ho = mh.capturedEnd() - 1;
        const int he = blockEndPos(block, ho);
        if (he > ho) {
            QString hb = block.mid(ho, he - ho + 1);

            auto setDirect = [&hb](const QString &key, const QString &val) {
                if (val.isEmpty()) return;
                const QRegularExpression re("\\b" + key + "\\s*=\\s*[A-Za-z0-9_]+");
                if (hb.contains(re)) {
                    hb.replace(re, key + " = " + val);
                } else {
                    const int brace = hb.indexOf('{');
                    if (brace >= 0) hb.insert(brace + 1, "\n\t\t" + key + " = " + val);
                }
            };
            setDirect("owner", st.owner);
            setDirect("controller", st.controller);

            if (st.coresDirty) {
                const QRegularExpression coreLine("\\n[ \\t]*add_core_of\\s*=\\s*[A-Za-z0-9_]+[ \\t]*");
                hb.remove(coreLine);
                const int brace = hb.indexOf('{');
                if (brace >= 0) {
                    QString add;
                    for (const QString &c : st.cores) add += "\n\t\tadd_core_of = " + c;
                    hb.insert(brace + 1, add);
                }
            }

            if (st.buildingsDirty) {
                int bs = 0, be = 0;
                if (namedBlockSpan(hb, "buildings", &bs, &be)) {
                    hb.replace(bs, be - bs + 1, renderBuildingsBlockBody(st));
                } else {
                    const int brace = hb.indexOf('{');
                    if (brace >= 0)
                        hb.insert(brace + 1, "\n\t\tbuildings = " + renderBuildingsBlockBody(st));
                }
            }

            if (st.victoryPointsDirty) {
                QVector<QPair<int, int>> spans;
                const QRegularExpression vre(QStringLiteral("\\bvictory_points\\s*=\\s*\\{"));
                auto it = vre.globalMatch(hb);
                while (it.hasNext()) {
                    const auto m = it.next();
                    const int open = int(m.capturedEnd()) - 1;
                    const int close = blockEndPos(hb, open);
                    if (close > open) spans << qMakePair(open, close);
                }
                auto dropLine = [&hb](int open, int close) {
                    int lineStart = hb.lastIndexOf('\n', open);
                    if (lineStart < 0) lineStart = 0; else ++lineStart;
                    int lineEnd = hb.indexOf('\n', close);
                    if (lineEnd < 0) lineEnd = hb.size(); else ++lineEnd;
                    hb.remove(lineStart, lineEnd - lineStart);
                };
                if (st.victoryPoints.isEmpty()) {
                    for (int i = spans.size() - 1; i >= 0; --i)
                        dropLine(spans[i].first, spans[i].second);
                } else if (!spans.isEmpty()) {
                    for (int i = spans.size() - 1; i >= 1; --i)
                        dropLine(spans[i].first, spans[i].second);
                    hb.replace(spans[0].first, spans[0].second - spans[0].first + 1,
                               renderVictoryPoints(st.victoryPoints));
                } else {
                    const int brace = hb.indexOf('{');
                    if (brace >= 0)
                        hb.insert(brace + 1, "\n\t\tvictory_points = " + renderVictoryPoints(st.victoryPoints));
                }
            }

            if (st.eventsDirty && !st.events.isEmpty()) {
                struct DateBlock { int start; int end; QDate date; QString text; };
                QVector<DateBlock> blocks;
                auto di = QRegularExpression("(\\d{4})\\.(\\d{1,2})\\.(\\d{1,2})\\s*=\\s*\\{").globalMatch(hb);
                while (di.hasNext()) {
                    const auto dm = di.next();
                    const int ob = dm.capturedEnd() - 1;
                    const int en = blockEndPos(hb, ob);
                    if (en < 0) continue;
                    DateBlock db;
                    db.start = dm.capturedStart();
                    db.end = en + 1;
                    db.date = QDate(dm.captured(1).toInt(), dm.captured(2).toInt(), dm.captured(3).toInt());
                    db.text = hb.mid(db.start, db.end - db.start);
                    blocks << db;
                }
                QString newBlocks;
                auto setField = [](QString &dbText, const QString &key, const QString &val) {
                    if (val.isEmpty()) return;
                    const QRegularExpression re("\\b" + key + "\\s*=\\s*[A-Za-z0-9_]+");
                    if (dbText.contains(re)) {
                        dbText.replace(re, key + " = " + val);
                    } else {
                        const int brace = dbText.indexOf('{');
                        if (brace >= 0) dbText.insert(brace + 1, "\n\t\t\t" + key + " = " + val);
                    }
                };
                for (const StateOwnerEvent &ev : st.events) {
                    bool matched = false;
                    for (DateBlock &db : blocks) {
                        if (db.date != ev.date) continue;
                        setField(db.text, "owner", ev.owner);
                        setField(db.text, "controller", ev.controller);
                        for (const QString &core : ev.addCores) {
                            const QRegularExpression existing("\\badd_core_of\\s*=\\s*" + QRegularExpression::escape(core) + "\\b");
                            if (!existing.match(db.text).hasMatch()) {
                                const int brace = db.text.indexOf('{');
                                if (brace >= 0) db.text.insert(brace + 1, "\n\t\t\tadd_core_of = " + core);
                            }
                        }
                        matched = true;
                        break;
                    }
                    if (matched) continue;
                    const QString ds = QString("%1.%2.%3").arg(ev.date.year()).arg(ev.date.month()).arg(ev.date.day());
                    newBlocks += QString("\n\t\t%1 = {\n").arg(ds);
                    if (!ev.owner.isEmpty()) newBlocks += QString("\t\t\towner = %1\n").arg(ev.owner);
                    if (!ev.controller.isEmpty()) newBlocks += QString("\t\t\tcontroller = %1\n").arg(ev.controller);
                    for (const QString &core : ev.addCores)
                        newBlocks += QString("\t\t\tadd_core_of = %1\n").arg(core);
                    newBlocks += "\t\t}";
                }
                std::sort(blocks.begin(), blocks.end(), [](const DateBlock &a, const DateBlock &b) {
                    return a.start > b.start;
                });
                for (const DateBlock &db : blocks)
                    hb.replace(db.start, db.end - db.start, db.text);
                if (!newBlocks.isEmpty()) {
                    const int close = hb.lastIndexOf('}');
                    if (close >= 0) {
                        int insertAt = hb.lastIndexOf('\n', close);
                        if (insertAt < 0) insertAt = close;
                        hb.insert(insertAt, newBlocks);
                    }
                }
            }
            block.replace(ho, he - ho + 1, hb);
        }
    }
    return block;
}

bool MapData::saveStates(QString *err)
{
    if (!statesDirty()) return true;
    if (statesDir.isEmpty()) {
        if (err) *err = "没有可写的 history/states 目录";
        return false;
    }
    QDir().mkpath(statesDir);

    QHash<QString, QVector<int>> byFile;
    for (int i = 0; i < states.size(); ++i) {
        StateDef &st = states[i];
        if (!st.dirty || st.isNew || st.file.isEmpty()) continue;
        QString target = st.file;
        if (QFileInfo(st.file).absolutePath() != QDir(statesDir).absolutePath()) {
            target = QDir(statesDir).filePath(QFileInfo(st.file).fileName());
            if (!QFileInfo::exists(target) && !QFile::copy(st.file, target)) continue;
        }
        byFile[target] << i;
    }

    for (auto it = byFile.begin(); it != byFile.end(); ++it) {
        QString text = readTextFile(it.key());
        if (text.isEmpty()) continue;
        QVector<int> idxs = it.value();
        std::sort(idxs.begin(), idxs.end(), [&](int a, int b) {
            return states[a].blockStart > states[b].blockStart;
        });
        for (int i : idxs) {
            StateDef &st = states[i];
            if (st.blockStart < 0 || st.blockEnd > text.size()) continue;
            const QString oldBlock = text.mid(st.blockStart, st.blockEnd - st.blockStart);
            const QString newBlock = patchStateBlock(oldBlock, st);
            text.replace(st.blockStart, st.blockEnd - st.blockStart, newBlock);
        }
        backupFile(it.key());
        QSaveFile f(it.key());
        if (!f.open(QIODevice::WriteOnly)) {
            if (err) *err = QString("无法写入 %1").arg(it.key());
            return false;
        }
        f.write(text.toUtf8());
        if (!f.commit()) {
            if (err) *err = QString("保存失败: %1").arg(it.key());
            return false;
        }
    }

    for (StateDef &st : states) {
        if (!st.dirty || !st.isNew) continue;
        QString path = st.file;
        if (path.isEmpty())
            path = QDir(statesDir).filePath(QString("%1-%2.txt").arg(st.id).arg(safeFilePart(st.name)));
        QString block;
        block += "state={\n";
        block += QString("\tid=%1\n").arg(st.id);
        block += QString("\tname=\"%1\"\n").arg(st.name);
        block += QString("\tmanpower=%1\n").arg(st.manpower);
        block += QString("\tstate_category = %1\n").arg(st.category);
        block += QString("\tlocal_supplies = %1\n").arg(st.localSupplies, 0, 'f', 2);
        block += QString("\tbuildings_max_level_factor = %1\n").arg(st.buildingsMaxLevelFactor, 0, 'f', 3);
        if (!st.resources.isEmpty()) {
            block += "\tresources = {\n";
            for (auto it = st.resources.constBegin(); it != st.resources.constEnd(); ++it)
                block += QString("\t\t%1 = %2\n").arg(it.key()).arg(it.value());
            block += "\t}\n";
        }
        block += "\n\tprovinces={\n\t\t";
        for (int p : st.provinces) block += QString("%1 ").arg(p);
        block += "\n\t}\n";
        if (!st.owner.isEmpty()) block += QString("\n\thistory={\n\t\towner = %1\n\t}\n").arg(st.owner);
        block += "}\n";
        backupFile(path);
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly)) {
            if (err) *err = QString("无法创建 %1").arg(path);
            return false;
        }
        f.write(block.toUtf8());
        if (!f.commit()) {
            if (err) *err = QString("保存失败: %1").arg(path);
            return false;
        }
    }

    // refresh offsets / flags from disk
    loadStates(nullptr);
    dirty = true;
    return true;
}

bool MapData::exportStatesTo(const QString &dir, QString *err)
{
    if (statesDir.isEmpty()) return true;
    if (!QDir().mkpath(dir)) {
        if (err) *err = QString("无法创建 %1").arg(dir);
        return false;
    }
    const QStringList files = QDir(statesDir).entryList(QStringList() << "*.txt", QDir::Files);
    for (const QString &f : files) {
        const QString target = QDir(dir).filePath(f);
        QFile::remove(target);
        if (!QFile::copy(QDir(statesDir).filePath(f), target)) {
            if (err) *err = QString("复制省份文件失败: %1").arg(f);
            return false;
        }
    }
    return true;
}


bool MapData::saveStatesTo(const QString &dir, QString *err)
{
    if (statesDir.isEmpty()) return true;
    if (QDir(dir).absolutePath().contains("steamapps/common/Hearts of Iron IV")) {
        if (err) *err = "拒绝写入游戏目录";
        return false;
    }
    if (!QDir().mkpath(dir)) {
        if (err) *err = QString("无法创建 %1").arg(dir);
        return false;
    }
    const QStringList files = QDir(statesDir).entryList(QStringList() << "*.txt", QDir::Files);
    if (QDir(dir).absolutePath() != QDir(statesDir).absolutePath()) {
        for (const QString &f : files) {
            const QString target = QDir(dir).filePath(f);
            QFile::remove(target);
            if (!QFile::copy(QDir(statesDir).filePath(f), target)) {
                if (err) *err = QString("复制省份文件失败: %1").arg(f);
                return false;
            }
        }
    }
    for (StateDef &st : states) {
        if (!st.dirty) continue;
        if (stateSourceOverrides.contains(st.id)) {
            const QString name = st.file.isEmpty()
                ? QString("%1-%2.txt").arg(st.id).arg(safeFilePart(st.name))
                : QFileInfo(st.file).fileName();
            const QString path = QDir(dir).filePath(name);
            QSaveFile f(path);
            if (!f.open(QIODevice::WriteOnly)) {
                if (err) *err = QString("无法写入 %1").arg(path);
                return false;
            }
            f.write(stateSourceOverrides.value(st.id).toUtf8());
            if (!f.commit()) {
                if (err) *err = QString("保存失败: %1").arg(path);
                return false;
            }
            continue;
        }
        if (st.isNew) {
            const QString path = QDir(dir).filePath(QString("%1-%2.txt").arg(st.id).arg(safeFilePart(st.name)));
            QString block;
            block += "state={\n";
            block += QString("\tid=%1\n").arg(st.id);
            block += QString("\tname=\"%1\"\n").arg(st.name);
            block += QString("\tmanpower=%1\n").arg(st.manpower);
            block += QString("\tstate_category = %1\n").arg(st.category);
        block += QString("\tlocal_supplies = %1\n").arg(st.localSupplies, 0, 'f', 2);
        block += QString("\tbuildings_max_level_factor = %1\n").arg(st.buildingsMaxLevelFactor, 0, 'f', 3);
        if (!st.resources.isEmpty()) {
            block += "\tresources = {\n";
            for (auto it = st.resources.constBegin(); it != st.resources.constEnd(); ++it)
                block += QString("\t\t%1 = %2\n").arg(it.key()).arg(it.value());
            block += "\t}\n";
        }
            block += "\n\tprovinces={\n\t\t";
            for (int p : st.provinces) block += QString("%1 ").arg(p);
            block += "\n\t}\n";
            if (!st.owner.isEmpty()) block += QString("\n\thistory={\n\t\towner = %1\n\t}\n").arg(st.owner);
            block += "}\n";
            QSaveFile f(path);
            if (!f.open(QIODevice::WriteOnly)) {
                if (err) *err = QString("无法创建 %1").arg(path);
                return false;
            }
            f.write(block.toUtf8());
            if (!f.commit()) {
                if (err) *err = QString("保存失败: %1").arg(path);
                return false;
            }
            continue;
        }
        if (st.file.isEmpty()) continue;
        const QString target = QDir(dir).filePath(QFileInfo(st.file).fileName());
        QString text = readTextFile(target);
        if (text.isEmpty()) continue;
        if (st.blockStart >= 0 && st.blockEnd <= text.size()) {
            const QString oldBlock = text.mid(st.blockStart, st.blockEnd - st.blockStart);
            text.replace(st.blockStart, st.blockEnd - st.blockStart, patchStateBlock(oldBlock, st));
            QSaveFile f(target);
            if (!f.open(QIODevice::WriteOnly)) {
                if (err) *err = QString("无法写入 %1").arg(target);
                return false;
            }
            f.write(text.toUtf8());
            if (!f.commit()) {
                if (err) *err = QString("保存失败: %1").arg(target);
                return false;
            }
        }
    }
    return true;
}

bool MapData::saveProject(const QString &rootDir, QString *err)
{
    if (QDir(rootDir).absolutePath().contains("steamapps/common/Hearts of Iron IV")) {
        if (err) *err = "拒绝写入游戏目录；请选择独立项目目录。";
        return false;
    }
    if (!loaded) {
        if (err) *err = "尚未加载地图";
        return false;
    }
    QDir root(rootDir);
    if (!QDir().mkpath(root.absolutePath())) {
        if (err) *err = QString("无法创建目录 %1").arg(rootDir);
        return false;
    }
    const QString mapOut = root.filePath("map");
    QDir().mkpath(mapOut);
    if (!QFileInfo::exists(QDir(mapOut).filePath("provinces.bmp"))) {
        if (!copyTree(sourceDir, mapOut, err)) return false;
    }
    if (!gameRoot.isEmpty() && !QFileInfo::exists(root.filePath("localisation/simp_chinese"))) {
        const QString srcLoc = QDir(gameRoot).filePath("localisation/simp_chinese");
        if (QFileInfo::exists(srcLoc))
            copyTree(srcLoc, root.filePath("localisation/simp_chinese"), nullptr);
    }
    if (QFileInfo::exists(QDir(sourceDir).filePath("strategicregions")) &&
               !QFileInfo::exists(QDir(mapOut).filePath("strategicregions"))) {
        if (!copyTree(QDir(sourceDir).filePath("strategicregions"),
                      QDir(mapOut).filePath("strategicregions"), err)) return false;
    }
    if (QFileInfo::exists(QDir(sourceDir).filePath("supplyareas")) &&
               !QFileInfo::exists(QDir(mapOut).filePath("supplyareas"))) {
        if (!copyTree(QDir(sourceDir).filePath("supplyareas"),
                      QDir(mapOut).filePath("supplyareas"), err)) return false;
    }

    QSaveFile bf(QDir(mapOut).filePath("buildings.txt"));
    if (bf.open(QIODevice::WriteOnly)) {
        QByteArray out;
        for (const Building &b : buildings)
            out += QString("%1;%2;%3;%4;%5;%6;0\n").arg(b.province).arg(b.type)
                       .arg(b.x, 0, 'f', 2).arg(b.y, 0, 'f', 2).arg(b.z, 0, 'f', 2)
                       .arg(static_cast<double>(b.rot), 0, 'f', 2).toUtf8();
        bf.write(out);
        if (!bf.commit()) {
            if (err) *err = "无法写入 map/buildings.txt";
            return false;
        }
    }
    QSaveFile rf(QDir(mapOut).filePath("railways.txt"));
    if (rf.open(QIODevice::WriteOnly)) {
        QByteArray out;
        for (const Railway &r : railways) {
            out += QString("%1 %2 ").arg(r.level).arg(r.provinces.size()).toUtf8();
            for (int p : r.provinces) out += QString("%1 ").arg(p).toUtf8();
            out += '\n';
        }
        rf.write(out);
        if (!rf.commit()) {
            if (err) *err = "无法写入 map/railways.txt";
            return false;
        }
    }

    writeBaseDir = mapOut;
    const bool regionsOk = !regionsDirty || saveStrategicRegions(err);
    const bool supplyOk = regionsOk && (!supplyAreasDirty || saveSupplyAreas(err));
    writeBaseDir.clear();
    if (!regionsOk || !supplyOk) return false;

    if (!saveStatesTo(root.filePath("history/states"), err)) return false;
    for (const QString &fn : deletedStateFiles)
        QFile::remove(QDir(root.filePath("history/states")).filePath(fn));

    if (!newCountryTags.isEmpty()) {
        const QString countriesDir = root.filePath("common/countries");
        const QString tagsDir = root.filePath("common/country_tags");
        QDir().mkpath(countriesDir);
        QDir().mkpath(tagsDir);
        if (gameRoot.isEmpty()) {
            if (err) *err = "新增国家需要游戏 common 目录";
            return false;
        }
        for (const QString &rel : {"common/countries", "common/country_tags"}) {
            const QString src = QDir(gameRoot).filePath(rel);
            const QString dst = root.filePath(rel);
            if (QFileInfo::exists(src) && !QFileInfo::exists(dst)) copyTree(src, dst, nullptr);
        }
        const QString tagsPath = QDir(tagsDir).filePath("00_countries.txt");
        QString tagsText = readTextFile(tagsPath);
        for (const QString &tag : newCountryTags) {
            const CountryDef *cd = nullptr;
            for (const CountryDef &cc : countries) if (cc.tag == tag) { cd = &cc; break; }
            if (!cd) continue;
            QSaveFile f(QDir(countriesDir).filePath(tag + ".txt"));
            if (f.open(QIODevice::WriteOnly)) {
                f.write(QString("color = { %1 %2 %3 }\ngraphical_culture = western_european_2d\n")
                            .arg(red(cd->color)).arg(green(cd->color)).arg(blue(cd->color)).toUtf8());
                f.commit();
            }
            if (!tagsText.contains(QString("\n%1 =").arg(tag)))
                tagsText += QString("\n%1 = \"countries/%1.txt\"\n").arg(tag);
        }
        QSaveFile tf(tagsPath);
        if (tf.open(QIODevice::WriteOnly)) {
            tf.write(tagsText.toUtf8());
            tf.commit();
        }
        newCountryTags.clear();
    }

    if (!locEdits.isEmpty()) {
        const QString locPath = locEditorPathFor(root.absolutePath());
        QDir().mkpath(QFileInfo(locPath).absolutePath());
        QStringList lines;
        lines << "l_simp_chinese:";
        for (auto it = locEdits.constBegin(); it != locEdits.constEnd(); ++it) {
            const QString escaped = QString(it.value()).replace("\\", "\\\\").replace("\"", "\\\"");
            lines << QString(" %1:0 \"%2\"").arg(it.key(), escaped);
        }
        QSaveFile lf(locPath);
        if (lf.open(QIODevice::WriteOnly)) {
            lf.write("\xEF\xBB\xBF");
            lf.write((lines.join('\n') + '\n').toUtf8());
            if (!lf.commit()) {
                if (err) *err = "无法写入本地化文件";
                return false;
            }
        }
    }

    if (!gameRoot.isEmpty()) {
        for (const QString &rel : {"common/countries", "common/country_tags", "common/terrain"}) {
            const QString s = QDir(gameRoot).filePath(rel);
            if (QFileInfo::exists(s) && !QFileInfo::exists(root.filePath(rel)))
                copyTree(s, root.filePath(rel), nullptr);
        }
    }

    projectDir = root.absolutePath();
    for (StateDef &st : states) st.dirty = false;
    buildingsDirty = false;
    railwaysDirty = false;
    regionsDirty = false;
    locDirty = false;
    dirty = false;
    return true;
}

// ---------------------------------------------------------------------------
// validation
// ---------------------------------------------------------------------------
QVector<ValidationIssue> MapData::validate()
{
    QVector<ValidationIssue> issues;
    recomputeStats();

    auto add = [&](const QString &sev, int prov, const QString &text) {
        issues << ValidationIssue{sev, prov, text};
    };

    // duplicate definition colours
    QHash<uint32_t, int> seen;
    for (int id : ids()) {
        const ProvinceDef &d = defs[id];
        auto it = seen.constFind(d.color);
        if (it != seen.constEnd())
            add("错误", id, QString("地块 %1 的颜色 %2 与地块 %3 重复（definition.csv 中颜色必须唯一）")
                                   .arg(id)
                                   .arg(QString::number(d.color, 16).rightJustified(6, '0'))
                                   .arg(it.value()));
        else
            seen.insert(d.color, id);
    }

    // unused definitions
    int unused = 0;
    QStringList unusedIds;
    for (int id : ids()) {
        if (pixelCount(id) == 0) {
            ++unused;
            if (unusedIds.size() < 12) unusedIds << QString::number(id);
        }
    }
    if (unused > 0)
        add("警告", -1, QString("%1 个地块在 provinces.bmp 中没有任何像素（例如 %2）— 通常是废弃定义")
                            .arg(unused).arg(unusedIds.join(", ")));

    // auto-imported provinces
    int autos = 0;
    for (int id : ids())
        if (defs[id].autoCreated) ++autos;
    if (autos > 0)
        add("警告", -1, QString("%1 个地块是从未定义颜色自动导入的，建议补齐地形/大陆/海岸属性").arg(autos));

    // pixels with no definition (cannot happen after load, but after delete it can)
    QSet<int> missing;
    for (size_t i = 0; i < idAt.size(); ++i) {
        const int id = int(idAt[i]);
        if (id != 0 && !defs.contains(id)) missing.insert(id);
    }
    if (!missing.isEmpty()) {
        QStringList l;
        for (int id : missing) l << QString::number(id);
        add("错误", -1, QString("像素引用了未定义的地块 ID: %1").arg(l.join(", ")));
    }

    // terrain indices used but not present in the terrain definition table
    std::vector<int> used(256, 0);
    for (size_t i = 0; i < terrainBmp.idx.size(); ++i) ++used[terrainBmp.idx[i]];
    for (int i = 0; i < 256; ++i) {
        if (used[i] == 0) continue;
        if (!terrainByIndex.contains(i) && i != 255)
            add("警告", -1, QString("terrain.bmp 使用了未定义的地形索引 %1（%2 像素）").arg(i).arg(used[i]));
    }

    // classic water/land sanity checks
    for (int id : ids()) {
        const ProvinceDef &d = defs[id];
        if (d.sea && !categories.value(d.terrain).isWater && d.terrain != "ocean" && d.terrain != "lakes")
            add("提示", id, QString("地块 %1 标记为海洋，但地形为 %2").arg(id).arg(d.terrain));
        if (!d.sea && d.terrain == "ocean")
            add("提示", id, QString("地块 %1 是陆地，但地形写成了 ocean").arg(id));
    }

    // pixels of province 0
    if (pixelCount(0) > 0)
        add("提示", 0, QString("地块 0 占用了 %1 像素（黑色区域）。HOI4 通常将其视作空白").arg(pixelCount(0)));

    // ---- history/states ----
    if (states.isEmpty()) {
        add("提示", -1, "未加载 history/states 省份数据（省份颜色视图将显示为灰色）。");
    } else {
        QSet<int> seenStateIds;
        QHash<int, int> tileOwnerState;
        int dupState = 0, badTile = 0, dupTile = 0;
        QStringList badTileList;
        for (const StateDef &st : states) {
            if (seenStateIds.contains(st.id)) {
                ++dupState;
                add("错误", -1, QString("省份 ID %1 重复定义").arg(st.id));
            } else {
                seenStateIds.insert(st.id);
            }
            for (int p : st.provinces) {
                if (!defs.contains(p)) {
                    ++badTile;
                    if (badTileList.size() < 8) badTileList << QString::number(p);
                }
                auto it = tileOwnerState.constFind(p);
                if (it != tileOwnerState.constEnd() && it.value() != st.id) {
                    ++dupTile;
                    add("警告", p, QString("地块 %1 同时属于省份 %2 与 %3").arg(p).arg(it.value()).arg(st.id));
                } else {
                    tileOwnerState.insert(p, st.id);
                }
            }
        }
        if (badTile > 0)
            add("错误", -1, QString("省份引用了 %1 个不存在的地块 ID（例如 %2）").arg(badTile).arg(badTileList.join(", ")));
        if (dupTile > 0)
            add("警告", -1, QString("%1 个地块同时被多个省份引用").arg(dupTile));
        int noState = 0;
        for (int id : ids()) {
            const ProvinceDef &d = defs[id];
            if (id == 0 || d.sea || d.lake) continue;
            if (stateIdOf(id) == 0) ++noState;
        }
        if (noState > 0)
            add("提示", -1, QString("%1 个陆地地块不属于任何省份（history/states）").arg(noState));
    }

    if (issues.isEmpty()) add("提示", -1, "没有发现问题，地图看起来是完好的。");
    return issues;
}
