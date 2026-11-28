#pragma once

#include <QAbstractTableModel>
#include <QDialog>
#include <QSortFilterProxyModel>
#include <QVector>

#include "mapdata.h"

class QComboBox;
class QCheckBox;
class QLabel;
class QLineEdit;
class QDateEdit;
class QSpinBox;
class QTableView;
class QListWidget;
class QTableWidget;

bool askIdAndName(QWidget *parent, const QString &title, const QString &idLabel, int defaultId,
                  const QString &nameLabel, const QString &defaultName, int *id, QString *name);

// ---------------------------------------------------------------------------
class ProvincePropertiesDialog : public QDialog
{
    Q_OBJECT
public:
    ProvincePropertiesDialog(MapData *map, int id, QWidget *parent = nullptr);
    void accept() override;
signals:
    void provinceChanged(int id);

private:
    void setColor(uint32_t c);
    uint32_t color() const;
    void pickColor();
    void useUnusedColor();
    void updateCount();

    MapData *m_map;
    int m_id;
    QSpinBox *m_r, *m_g, *m_b;
    QComboBox *m_kind, *m_terrain, *m_continent;
    QCheckBox *m_coastal;
    QLabel *m_count;
};

// ---------------------------------------------------------------------------
class ProvinceTableModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    explicit ProvinceTableModel(MapData *map, QObject *parent = nullptr);
    enum Column { ColId = 0, ColColor, ColKind, ColTerrain, ColContinent, ColCoastal, ColPixels, ColCount };
    void refresh();
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    int idAt(int row) const;
private:
    MapData *m_map;
    QVector<int> m_ids;
};

class ProvinceFilterProxy : public QSortFilterProxyModel
{
    Q_OBJECT
public:
    explicit ProvinceFilterProxy(QObject *parent = nullptr);
    void setUsedOnly(bool on);
protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;
    bool lessThan(const QModelIndex &a, const QModelIndex &b) const override;
private:
    bool m_usedOnly = false;
};

// ---------------------------------------------------------------------------
class ProvinceManagerDialog : public QDialog
{
    Q_OBJECT
public:
    ProvinceManagerDialog(MapData *map, int preselectId, QWidget *parent = nullptr);
    void reload();
signals:
    void locate(int id);
    void provinceChanged(int id);
    void selectionChanged(int id);
private:
    void editCurrent();
    void deleteCurrent();
    void newProvince();
    int currentId() const;

    MapData *m_map;
    ProvinceTableModel *m_model;
    ProvinceFilterProxy *m_proxy;
    QTableView *m_table;
    QLineEdit *m_filter;
    QCheckBox *m_usedOnly;
    QLabel *m_summary;
};

// ---------------------------------------------------------------------------
class ValidationDialog : public QDialog
{
    Q_OBJECT
public:
    ValidationDialog(MapData *map, QWidget *parent = nullptr);
signals:
    void locate(int id);
private:
    MapData *m_map;
    QVector<ValidationIssue> m_issues;
    QTableView *m_table;
    QLabel *m_summary;
};

// ---------------------------------------------------------------------------
class TerrainPaletteDialog : public QDialog
{
    Q_OBJECT
public:
    explicit TerrainPaletteDialog(MapData *map, QWidget *parent = nullptr);
    int selectedIndex() const;
    void accept() override;
private:
    MapData *m_map;
    QListWidget *m_list;
    int m_selected = -1;
};

// ---------------------------------------------------------------------------
class StateManagerDialog : public QDialog
{
    Q_OBJECT
public:
    StateManagerDialog(MapData *map, int currentTile, QWidget *parent = nullptr);
    void reload();
signals:
    void locate(int stateId);
    void locateTile(int tileId);
    void editRequested(int stateId);
    void stateChanged(int stateId);
private:
    int currentStateId() const;
    void editCurrent();
    void newState();
    void deleteCurrent();
    MapData *m_map;
    QTableWidget *m_table;
    QLineEdit *m_filter;
    QLabel *m_summary;
    QVector<int> m_ids;
    int m_currentTile = -1;
};

class StatePropertiesDialog : public QDialog
{
    Q_OBJECT
public:
    StatePropertiesDialog(MapData *map, int stateId, int currentTile, QWidget *parent = nullptr);
    void accept() override;
signals:
    void stateChanged(int stateId);
    void locateTile(int tileId);
private:
    void refreshTiles();
    MapData *m_map;
    int m_stateId;
    int m_currentTile;
    QLineEdit *m_name;
    QLineEdit *m_owner;
    QLineEdit *m_controller;
    QLineEdit *m_coresEdit;
    QComboBox *m_category;
    QSpinBox *m_manpower;
    QListWidget *m_tiles;
    QListWidget *m_events = nullptr;
    QDateEdit *m_evDate = nullptr;
    QLineEdit *m_evTag = nullptr;
    QLabel *m_info = nullptr;
    QLabel *m_cores;
    QVector<int> m_provList;
    QVector<StateOwnerEvent> m_evList;
    QStringList m_coreList;
    void refreshEvents();
};

// ---------------------------------------------------------------------------
class DeleteProvinceDialog : public QDialog
{
    Q_OBJECT
public:
    DeleteProvinceDialog(MapData *map, int id, QWidget *parent = nullptr);
    int mergeTarget() const;   // -1 = 像素归 0
private:
    QVector<int> m_targets;
    int m_target = -1;
};
