#pragma once

#include <QDialog>
#include <QStringList>

class MapData;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QSpinBox;

// Nudge-style generator: scatters decorative building positions across land
// provinces and appends them to map/buildings.txt in the game's own format
//   province;building;x;height;z;rotation;0
// Core generator shared by the dialog and the self-test.
int generateBuildingLines(MapData *map, const QStringList &types, int perProvince, int minPixels,
                         bool onlyLand, quint32 seed, QStringList *lines, int *provincesOut);

class GenerateBuildingsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit GenerateBuildingsDialog(MapData *map, QWidget *parent = nullptr);
    void accept() override;

private:
    void updatePreview();
    QStringList activeTypes() const;
    int eligibleProvinces() const;

    MapData *m_map;
    QComboBox *m_typeCombo;
    QCheckBox *m_mixChk;
    QLineEdit *m_mixEdit;
    QSpinBox *m_countSpin;
    QSpinBox *m_minPixelsSpin;
    QSpinBox *m_seedSpin;
    QCheckBox *m_onlyLandChk;
    QLabel *m_preview;
    int m_written = 0;
};
