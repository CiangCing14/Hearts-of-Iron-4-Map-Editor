#pragma once

#include <QMainWindow>

#include "mapdata.h"

class MapView;
class MiniMap;
class StateEditor;
class BuildingEditor;
class SeaEditor;
class QAction;
class QActionGroup;
class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QTabWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    bool openMapFolder(const QString &folder, bool quiet = false);
    void openMapDialog();
    void importWorkingCopy();
    void setMapModeIndex(int mode) { setMode(mode); }
    void applyDate(const QDate &d) { setDate(d); }
    MapView *mapView() const { return m_view; }

protected:
    void closeEvent(QCloseEvent *e) override;

private:
    void buildUi();
    void buildMenus();
    void buildToolBar();
    void buildSidePanel();
    void buildTimeline();
    void applyStyle();

    void saveMap();
    void saveMapAs();
    void exportMod();
    void refreshAll();
    void updateTitle();
    void updateUndoActions();
    void commitEdit();
    void updateProvincePanel();
    void updateMapInfo();
    void setTool(int tool);
    void setMode(int mode);
    void showStatus(const QString &s);
    void showToolMessage(const QString &s);
    void newProvince();
    void editProvince();
    void deleteProvince();
    void findProvince();
    void openManager();
    void openValidator();
    void openStateManager();
    void chooseDefaultGameDir(bool firstRun);
    void deleteStateById(int stateId);
    void editStateSource(int stateId);
    void editStateOfTile();
    void newStateFromTile();
    int createStateInteractive(const QVector<int> &tiles);
    void setDate(const QDate &date);
    void updateCountryPanel();
    void assignOwner(bool controller);
    void assignSelectedTilesToState();
    void splitSelectedTilesToState();
    void generateBuildings();
    void showMapContextMenu(int tile, const QPoint &globalPos);
    QVector<int> selectedTilesForStateEdit() const;

    MapData m_map;
    MapView *m_view = nullptr;
    MiniMap *m_minimap = nullptr;
    StateEditor *m_stateEditor = nullptr;
    BuildingEditor *m_buildingEditor = nullptr;
    SeaEditor *m_seaEditor = nullptr;

    QLabel *m_coords = nullptr;
    QLabel *m_hoverInfo = nullptr;
    QLabel *m_provTitle = nullptr;
    QLabel *m_provColor = nullptr;
    QLabel *m_provDetails = nullptr;
    QLabel *m_mapInfo = nullptr;
    QLabel *m_terrainLabel = nullptr;
    QLabel *m_stateLabel = nullptr;
    QLabel *m_stateOwnerLabel = nullptr;
    QLabel *m_multiLabel = nullptr;
    QCheckBox *m_ctrlColorChk = nullptr;
    QTabWidget *m_tabs = nullptr;
    QComboBox *m_countryCombo = nullptr;
    QDateEdit *m_dateEdit = nullptr;
    QSlider *m_timeSlider = nullptr;
    QLabel *m_dateLabel = nullptr;
    bool m_syncingTime = false;

    QComboBox *m_modeCombo = nullptr;
    QComboBox *m_modeCombo2 = nullptr;
    QSpinBox *m_radiusSpin = nullptr;
    QSpinBox *m_strengthSpin = nullptr;
    QPushButton *m_terrainBtn = nullptr;
    QCheckBox *m_bordersChk = nullptr;
    QCheckBox *m_riversChk = nullptr;
    QCheckBox *m_shadeChk = nullptr;

    QAction *m_undoAct = nullptr;
    QAction *m_redoAct = nullptr;
    QAction *m_saveAct = nullptr;
    QAction *m_saveAsAct = nullptr;
    QAction *m_exportAct = nullptr;
    QActionGroup *m_toolGroup = nullptr;
    QActionGroup *m_modeGroup = nullptr;
    QVector<QAction *> m_toolActions;

    QString m_lastDir;
    QString m_gameDir;
    int m_terrainIndex = 0;
    QVector<MapSnapshot> m_history;
    QVector<MapSnapshot> m_future;
    MapSnapshot m_lastSnapshot;
    bool m_restoring = false;
};
