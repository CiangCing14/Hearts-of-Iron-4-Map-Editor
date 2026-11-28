#pragma once
// Data model of a Hearts of Iron IV map folder: province raster, definitions,
// terrain/height rasters, continents and strategic regions.  Also owns the
// pixel-level undo stack.

#include <QDate>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVector>
#include <cstdint>
#include <vector>

#include "bmp.h"

struct ProvinceDef {
    int id = 0;
    uint32_t color = 0x000000;   // 0xRRGGBB
    bool sea = false;
    bool lake = false;
    bool coastal = false;
    QString terrain = "plains";
    QString continent = "0";
    bool autoCreated = false;    // imported from an undefined BMP colour
};

struct TerrainCategory {
    QString name;
    uint32_t color = 0x808080;
    bool isWater = false;
    double movementCost = 1.0;
};

struct TerrainEntry {
    QString name;
    QString type;       // terrain category name
    int colorIndex = 0; // index stored in terrain.bmp
    bool permSnow = false;
    bool spawnCity = false;
};

struct StrategicRegion {
    int id = 0;
    QString name;
    QString file;
    QString navalTerrain;
    bool naval = false;
    bool isNew = false;                  // created in the editor, no source file yet
    QVector<int> provinces;
};

struct SupplyArea {
    int id = 0;
    QString name;
    int value = 0;
    QVector<int> states;
    QString file;
};

struct Building {
    int province = 0;
    QString type;
    double x = 0, y = 0, z = 0, rot = 0;
};

struct Railway {
    int level = 1;
    QVector<int> provinces;
};

// A "state" from history/states.  In the game's own vocabulary these are the
// political provinces (France, Bavaria...); the small bmp patches are only
// their building blocks.  The editor keeps both concepts strictly apart.
struct StateOwnerEvent {
    QDate date;
    QString owner;         // empty = leave unchanged
    QString controller;    // empty = leave unchanged
    QStringList addCores;  // add_core_of entries inside this dated block
};

struct CountryDef {
    QString tag;
    QString name;          // from countries/<file>.txt basename
    uint32_t color = 0x808080;
    QString defFile;
    QString historyFile;
};

struct StateDef {
    int id = 0;
    QString name;          // localisation key, e.g. STATE_1
    QString category;      // rural / town / city ...
    int manpower = 0;
    QString owner;         // base owner from history block, may be empty
    QString controller;    // base controller from history block
    QStringList cores;
    QMap<QString, int> buildings;      // buildings = { infrastructure = 3 ... }
    QMap<int, QMap<QString, int>> provinceBuildings;  // nested <tile> = { bunker = ... }
    QMap<int, int> victoryPoints;      // victory_points = { <tile> <points> ... }
    bool victoryPointsDirty = false;
    QMap<QString, int> resources;      // resources = { oil = 10 steel = 5 ... }
    double localSupplies = 0.0;        // local_supplies = 4.0
    double buildingsMaxLevelFactor = 1.0;  // buildings_max_level_factor = 1.000
    bool resourcesDirty = false;
    bool suppliesDirty = false;
    bool maxLevelFactorDirty = false;
    QVector<StateOwnerEvent> events;   // dated history blocks inside history { }
    bool coresDirty = false;
    bool buildingsDirty = false;
    bool eventsDirty = false;
    QVector<int> provinces;
    QString file;          // absolute path of the defining file
    int blockStart = 0;    // position of "state = {" in the file text
    int blockEnd = 0;      // one past the matching '}'
    QString rawBlock;      // original block text
    bool dirty = false;
    bool isNew = false;
};

struct MapSnapshot {
    QVector<StateDef> states;
    QVector<CountryDef> countries;
    QVector<Building> buildings;
    QVector<Railway> railways;
    QVector<StrategicRegion> regions;
    QVector<SupplyArea> supplyAreas;
    QHash<QString, QString> localisation;
    QMap<QString, QString> locEdits;
    QMap<int, QString> stateSourceOverrides;
    QSet<QString> deletedStateFiles;
    QMap<int, QString> deletedSeaZoneFiles;
    QMap<int, int> tileBuildingLimits;
};

struct ProvinceStats {
    int count = 0;
    int minX = 0, minY = 0, maxX = -1, maxY = -1;
    qint64 sumX = 0, sumY = 0;
    bool valid() const { return count > 0 && maxX >= minX; }
    QPoint center() const
    {
        if (count <= 0) return QPoint(0, 0);
        return QPoint(int(sumX / count), int(sumY / count));
    }
};

enum class MapMode {
    Tile = 0,       // raw definition.csv colours (the small bmp patches)
    State,          // colours per state from history/states
    Country,        // country colours at the selected date
    Terrain,        // terrain categories
    Height,         // heightmap with hill shading
    LandSea,        // land / sea / lake
    Continent,      // continent colouring
    Strategic,      // strategic region colouring
    Buildings,      // strategic regions + building/railway overlay
    Railways,       // dedicated railway view
    SupplyArea,     // supply area colouring (states)
    AirZone,        // land strategic regions (air zones)
    NavalZone       // sea strategic regions (naval zones)
};

enum class EditLayer { Province = 0, Terrain, Height };

struct ValidationIssue {
    QString severity;   // "错误" / "警告" / "提示"
    int province = -1;
    QString text;
};

class MapData
{
public:
    int width = 0, height = 0;
    std::vector<uint32_t> idAt;      // province id per pixel
    Bmp8 terrainBmp;                 // terrain.bmp (palette = terrain variants)
    Bmp8 heightBmp;                  // heightmap.bmp (0..255)
    Bmp8 riverBmp;                   // rivers.bmp

    QHash<int, ProvinceDef> defs;
    int maxId = 0;
    QHash<uint32_t, int> colorToId;

    QVector<TerrainEntry> terrainEntries;        // from common/terrain/00_terrain.txt
    QHash<int, TerrainEntry> terrainByIndex;     // palette index -> variant
    QHash<QString, TerrainCategory> categories;  // category name -> info
    QStringList continents;
    QVector<StrategicRegion> regions;
    QHash<int, int> provToRegion;                // tile -> strategic region id
    QVector<SupplyArea> supplyAreas;             // map/supplyareas/*.txt
    QHash<int, int> stateSupplyArea;             // state id -> supply area id
    bool supplyAreasDirty = false;
    QVector<Building> buildings;
    QMap<int, int> tileBuildingLimits;      // 旧版地块上限（保留兼容读取）
    QMap<QString, int> stateCategorySlots;  // 类别 -> local_building_slots
    QVector<Railway> railways;
    bool buildingsDirty = false;
    bool railwaysDirty = false;
    bool regionsDirty = false;
    mutable QHash<int, QSet<int>> tileAdjacency;
    mutable    bool tileAdjacencyBuilt = false;
    QHash<QString, QString> localisation;
    QMap<QString, QString> locEdits;
    QMap<int, QString> stateSourceOverrides;
    bool locDirty = false;
    void ensureTileAdjacency() const;

    QVector<StateDef> states;                   // history/states
    QHash<int, int> stateIndex;                 // state id -> index in states
    QVector<int> provState;                     // tile id -> state id (0 = none)
    QString statesDir;

    QVector<CountryDef> countries;              // from common/country_tags + common/countries
    QHash<QString, int> countryIndex;           // tag -> position in countries (>=1)
    QString countriesHistoryDir;
    QDate currentDate = QDate(1936, 1, 1);
    QHash<int, QString> stateOwnerAt;           // state id -> owner tag at currentDate
    QHash<int, QString> stateControllerAt;      // state id -> controller tag at currentDate

    QHash<int, ProvinceStats> stats;

    QString sourceDir;      // folder containing provinces.bmp
    QString gameRoot;
    QString defaultMapText;
    QString defFile, provFile, terrFile, heightFile, riverFile, defaultMapFile;
    QStringList loadWarnings;
    bool dirty = false;
    bool loaded = false;

    // ---------- loading / saving ----------
    bool load(const QString &mapFolder, QString *err = nullptr);
    void clear();
    // targetDir = map folder to write. copySource=true copies every other file
    // of the original map folder first (used for "save as" / mod export).
    bool saveTo(const QString &targetDir, bool copySource, QString *err = nullptr);

    // ---------- accessors ----------
    const ProvinceDef *def(int id) const;
    ProvinceDef *def(int id);
    uint32_t colorOf(int id) const;
    QString terrainNameAtIndex(int idx) const;
    QVector<int> ids() const;                     // sorted
    int provinceAt(int x, int y) const;
    int provinceAt(const QPoint &p) const { return provinceAt(p.x(), p.y()); }
    QRect provinceBBox(int id) const;
    QPoint provinceCenter(int id) const;
    int pixelCount(int id) const;
    QVector<int> neighborProvinces(int id) const;
    QString provinceTitle(int id) const;
    QString regionName(int regionId) const;
    const StateDef *state(int stateId) const;
    StateDef *state(int stateId);
    int stateIdOf(int tileId) const;
    QString stateName(int stateId) const;
    QVector<int> stateTiles(int stateId) const;
    int stateTileCount(int stateId) const;
    int stateIdAtTile(int tileId) const { return stateIdOf(tileId); }

    // ---------- countries / dated ownership ----------
    const CountryDef *country(const QString &tag) const;
    uint32_t countryColor(const QString &tag) const;
    QString countryLabel(const QString &tag) const;
    int countryIdOfTag(const QString &tag) const;
    QString stateOwner(int stateId) const;
    QString stateController(int stateId) const;
    QHash<int, QString> ownersAt(const QDate &date) const;
    QHash<int, QString> controllersAt(const QDate &date) const;
    void setCurrentDate(const QDate &date);
    QDate earliestEventDate() const;
    QDate latestEventDate() const;
    void setStateOwnerAt(int stateId, const QString &tag, const QDate &date);
    void setStateControllerAt(int stateId, const QString &tag, const QDate &date);
    void setStateCoreAt(int stateId, const QString &tag, const QDate &date);
    int fillAdjacentEmptyTiles(int stateId);
    int fillAdjacentEmptySeaTiles(int zoneId);
    bool loadBuildings();
    bool loadRailways();
    bool writeBuildings(QString *err = nullptr);
    bool writeRailways(QString *err = nullptr);
    bool saveStrategicRegions(QString *err = nullptr);
    int generateBuildingsForState(int stateId, int count, const QStringList &types);
    int buildingsAt(int tile, const QString &type) const;
    int buildingCountAt(int tile) const;
    int tileBuildingLimit(int tile) const;
    int stateBuildingSlotLimit(int stateId) const;
    void setTileBuildingLimit(int tile, int maxBuildings);
    bool addBuildingAt(int tile, const QString &type, QString *err = nullptr);
    int removeBuildingsAt(int tile, const QString &type);
    bool addRailway(int level, const QVector<int> &provinces);
    QVector<int> buildRailwayPath(const QVector<int> &waypoints) const;
    QVector<int> shortestProvincePath(int from, int to) const;
    StrategicRegion *region(int regionId);
    const StrategicRegion *region(int regionId) const;
    bool assignStateToStrategicRegion(int stateId, int regionId);
    bool assignTileToStrategicRegion(int tileId, int regionId);
    bool removeTileFromStrategicRegions(int tileId);
    int createSeaZone(int tileId, int requestedId, const QString &displayName,
                      QString *err = nullptr);
    bool deleteSeaZone(int zoneId, QString *err = nullptr);
    bool deleteAirZone(int zoneId, QString *err = nullptr);
    int createAirZone(int tileId, int requestedId, const QString &displayName,
                      QString *err = nullptr);
    bool regionIsNaval(int regionId) const;
    int supplyAreaOfState(int stateId) const;
    bool assignStateToSupplyArea(int stateId, int areaId);
    bool saveSupplyAreas(QString *err = nullptr);
    bool countryExists(const QString &tag) const;
    bool createCountry(const QString &tag, uint32_t color, QString *err = nullptr);
    QMap<QString, int> stateBuildingCounts(int stateId) const;
    void setStateBuildingCounts(int stateId, const QMap<QString, int> &counts);
    QMap<QString, int> tileBuildingCounts(int stateId, int tileId) const;
    void setTileBuildingCounts(int stateId, int tileId, const QMap<QString, int> &counts);
    QMap<int, int> stateVictoryPoints(int stateId) const;
    void setTileVictoryPoint(int stateId, int tileId, int points);
    void loadLocalisation();
    QString localised(const QString &key, const QString &fallback = QString()) const;
    QString stateDisplayName(int stateId) const;
    QString tileVictoryPointName(int tileId) const;
    bool setLocalisation(const QString &key, const QString &value, QString *err = nullptr);
    QString locEditorPath() const;
    QString locEditorPathFor(const QString &root) const;
    bool saveProject(const QString &rootDir, QString *err = nullptr);
    bool saveStatesTo(const QString &dir, QString *err = nullptr);
    QString projectDir;                 // 保存目标根目录（永不指向游戏本体）
    QString writeBaseDir;               // 临时：saveTo 的目标目录
    QSet<QString> newCountryTags;       // 待保存的新国家 TAG
    QSet<QString> deletedStateFiles;    // 待从项目目录删除的 state 文件名
    QMap<int, QString> deletedSeaZoneFiles; // id -> original strategic region file (empty for new)
    int regenerateBuildingsForState(int stateId, QString *err = nullptr, int minCount = 120);
    void removeStateEventAt(int stateId, const QDate &date);

    // ---------- editing ----------
    int findUnusedColor() const;
    int createProvince(uint32_t color = 0, const QString &terrain = "plains",
                       bool sea = false, const QString &continent = "0");
    bool deleteProvince(int id, int mergeInto = -1);   // mergeInto<0 -> pixels to 0
    void rebuildColorIndex();
    void recomputeStats();

    // undo / redo (pixel layers only)
    void beginStroke(EditLayer layer, const QString &text);
    void endStroke();
    bool isRecording() const { return m_recording; }
    void recordChange(EditLayer layer, uint32_t idx, uint32_t before, uint32_t after);
    void setProvincePixel(uint32_t idx, int newId);
    void setTerrainPixel(uint32_t idx, int newIdx);
    void setHeightPixel(uint32_t idx, int newH);
    bool canUndo() const { return m_undoPos > 0; }
    bool canRedo() const { return m_undoPos < m_undo.size(); }
    QString undoText() const;
    QString redoText() const;
    MapSnapshot snapshot() const;
    void restoreSnapshot(const MapSnapshot &s);
    void undo();
    void redo();
    void clearUndo();

    // ---------- states (history/states) ----------
    bool loadStates(QString *err = nullptr);
    bool loadCountries(QString *err = nullptr);
    void rebuildStateIndex();
    bool statesDirty() const;
    int nextStateId() const;
    int nextStrategicRegionId() const;
    int createState(const QVector<int> &tiles, const QString &nameKey = QString(),
                    int requestedId = -1);
    bool assignTilesToState(const QVector<int> &tiles, int stateId);
    bool removeTilesFromStates(const QVector<int> &tiles);
    bool deleteState(int stateId, QString *err = nullptr);
    QString stateSource(int stateId) const;
    bool setStateSource(int stateId, const QString &text, QString *err = nullptr);
    bool saveStates(QString *err = nullptr);
    bool exportStatesTo(const QString &dir, QString *err = nullptr);

    // ---------- checks ----------
    QVector<ValidationIssue> validate();

    // ---------- helpers ----------
    static uint32_t rgb(int r, int g, int b) { return (uint32_t(r & 255) << 16) | (uint32_t(g & 255) << 8) | uint32_t(b & 255); }
    static int red(uint32_t c) { return int((c >> 16) & 255); }
    static int green(uint32_t c) { return int((c >> 8) & 255); }
    static int blue(uint32_t c) { return int(c & 255); }

private:
    struct PixelDelta {
        uint32_t idx;
        uint32_t before;
        uint32_t after;
    };
    struct UndoEntry {
        EditLayer layer = EditLayer::Province;
        QString text;
        QVector<PixelDelta> px;
    };
    QVector<UndoEntry> m_undo;
    int m_undoPos = 0;
    UndoEntry m_current;
    EditLayer m_curLayer = EditLayer::Province;
    bool m_recording = false;
    qint64 m_undoBytes = 0;

    void trimUndo();
    void applyEntry(const UndoEntry &e, bool forward);
    void refreshProvinceColor(int id);
};

// Parse game terrain definitions (00_terrain.txt).  Returns false when the file
// cannot be read; fallback tables are installed by MapData::load().
bool parseTerrainFile(const QString &path, QVector<TerrainEntry> &entries,
                      QHash<QString, TerrainCategory> &categories, QString *err);
