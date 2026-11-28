#pragma once

#include <QMap>
#include <QSet>
#include <QWidget>

class MapData;
class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QSpinBox;
class QDoubleSpinBox;
class QGridLayout;

// Sidebar editor for map/buildings.txt, map/railways.txt and strategic regions.
class BuildingEditor : public QWidget
{
    Q_OBJECT
public:
    explicit BuildingEditor(MapData *map, QWidget *parent = nullptr);
    void setContext(int tile, const QSet<int> &selection);
    void refresh();

signals:
    void mapEdited();
    void statusMessage(const QString &msg);

private:
    int stateId() const;
    void generateBuildings();
    void removeSelectedBuildings();
    void createRailway();
    void deleteRailway();
    void replaceRailwayPath();
    void editRailwayLevel();
    void assignRegion();
    void assignSeaRegion();
    void writeNow();
    void applyCounts();
    void applyTileCounts();
    void applyVictoryPoint();

    void addSupplyHub();
    void removeSupplyHub();

    void rebuildModels();

    MapData *m_map;
    int m_tile = -1;
    QSet<int> m_selection;

    QLabel *m_info;
    QListWidget *m_list;
    QComboBox *m_type;
    QSpinBox *m_count;
    QPushButton *m_generate;
    QPushButton *m_delete;
    QSpinBox *m_level;
    QLabel *m_selInfo;
    QPushButton *m_railway;
    QListWidget *m_railList;
    QPushButton *m_railDelete;
    QPushButton *m_railReplace;
    QPushButton *m_railLevel;
    QComboBox *m_region;
    QPushButton *m_assignRegion;
    QComboBox *m_seaRegion;
    QPushButton *m_assignSea;
    QPushButton *m_write;
    QMap<QString, QSpinBox *> m_counts;
    QPushButton *m_applyCounts;
    QPushButton *m_rebuild;
    QLabel *m_tileInfo;
    QLabel *m_specialInfo;
    QPushButton *m_addSupply = nullptr;
    QPushButton *m_delSupply = nullptr;

    QSpinBox *m_bunker;
    QSpinBox *m_coastal;
    QSpinBox *m_vp;
    QDoubleSpinBox *m_maxFactor = nullptr;
    QLabel *m_slotsInfo = nullptr;
    QPushButton *m_applyTile;
    QPushButton *m_applyVp;
};
