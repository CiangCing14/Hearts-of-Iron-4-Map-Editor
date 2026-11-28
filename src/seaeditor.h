#pragma once

#include <QSet>
#include <QWidget>

class MapData;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

// Editor for naval strategic regions ("sea zones").  A sea zone is a
// strategic_region with naval_terrain; it has a localised name, sea provinces
// and a naval terrain type, so it is edited separately from land states.
class SeaEditor : public QWidget
{
    Q_OBJECT
public:
    explicit SeaEditor(MapData *map, QWidget *parent = nullptr);
    void setContext(int tile, const QSet<int> &selection);
    void refresh();
    int zoneId() const { return m_zone; }

signals:
    void mapEdited();
    void statusMessage(const QString &text);
    void locate(int tile);

private:
    void applyZone();
    void deleteZone();
    void addCurrent();
    void addSelected();
    void removeSelected();
    void fillAdjacent();
    void updateEnabled();
    int seaTileFromContext() const;
    bool isSeaTile(int tile) const;

    MapData *m_map;
    int m_tile = -1;
    int m_zone = -1;
    int m_anchorTile = -1;   // last non-empty sea tile selected
    int m_anchorZone = -1;
    int m_targetTile = -1;   // tile that the add-current button will move
    QSet<int> m_selection;

    QLabel *m_title;
    QLabel *m_info;
    QLineEdit *m_nameKey;
    QLineEdit *m_displayName;
    QComboBox *m_terrain;
    QPushButton *m_apply;
    QPushButton *m_deleteZone;
    QListWidget *m_tiles;
    QPushButton *m_addCurrent;
    QPushButton *m_addSelected;
    QPushButton *m_removeSelected;
    QPushButton *m_fill;
    QPushButton *m_locate;
    bool m_updating = false;
};
