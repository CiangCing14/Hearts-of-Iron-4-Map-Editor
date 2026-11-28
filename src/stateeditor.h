#pragma once

#include <QWidget>
#include <QMap>

class MapData;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QDoubleSpinBox;

// Inline state (history/states) editor that lives in the right dock.  Editing
// happens immediately in memory; File -> Save writes the state files.
class StateEditor : public QWidget
{
    Q_OBJECT
public:
    explicit StateEditor(MapData *map, QWidget *parent = nullptr);
    void setTile(int tileId);
    void setStateId(int stateId);
    int stateId() const { return m_stateId; }
    void refresh();

signals:
    void mapEdited();
    void stateSelected(int stateId);

private:
    void applyBase();
    void deleteAirZone();
    void newAirZone();
    void renameAirZone();
    void applyCores();
    void addCurrentTile();
    void removeSelectedTiles();
    void splitSelectedTiles();
    void addEvent(bool controller);
    void removeSelectedEvent();
    void createNewState();
    QVector<int> selectedTileIds() const;
    void updateEnabled();

    MapData *m_map;
    int m_tile = -1;
    int m_stateId = -1;

    QLabel *m_title;
    QLabel *m_info;
    QLineEdit *m_name;
    QLineEdit *m_displayName;
    QLineEdit *m_vpName;
    QLineEdit *m_airName;
    QComboBox *m_category;
    QComboBox *m_supplyArea;
    QSpinBox *m_airRegionId;
    QPushButton *m_deleteAir;
    QPushButton *m_newAir;
    QPushButton *m_renameAir;
    QSpinBox *m_manpower;
    QDoubleSpinBox *m_supplies;
    QMap<QString, QSpinBox *> m_resources;
    QLineEdit *m_owner;
    QLineEdit *m_controller;
    QLineEdit *m_cores;
    QPushButton *m_apply;
    QComboBox *m_country;
    QPushButton *m_assignOwner;
    QPushButton *m_assignCtrl;
    QPushButton *m_clearEvent;
    QListWidget *m_tiles;
    QPushButton *m_addTile;
    QPushButton *m_removeTile;
    QPushButton *m_splitTiles;
    QListWidget *m_events;
    QDateEdit *m_evDate;
    QLineEdit *m_evTag;
    QPushButton *m_addEvOwner;
    QPushButton *m_addEvCtrl;
    QPushButton *m_removeEv;
    QPushButton *m_newState;
    bool m_updating = false;
};
