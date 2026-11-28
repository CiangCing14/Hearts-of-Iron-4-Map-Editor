#include "buildingsgen.h"

#include <QCheckBox>
#include <QDir>
#include <QPushButton>
#include <QRegularExpression>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSet>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "mapdata.h"

GenerateBuildingsDialog::GenerateBuildingsDialog(MapData *map, QWidget *parent)
    : QDialog(parent), m_map(map)
{
    setWindowTitle("生成装饰建筑坐标（buildings.txt）");
    setMinimumWidth(520);

    // collect building types already present in the map folder
    QStringList existing;
    QFile f(QDir(map->sourceDir).filePath("buildings.txt"));
    if (f.open(QIODevice::ReadOnly)) {
        QSet<QString> seen;
        int lines = 0;
        while (!f.atEnd() && lines < 200000) {
            const QString line = QString::fromUtf8(f.readLine());
            ++lines;
            const QStringList p = line.split(';');
            if (p.size() >= 2) {
                const QString t = p[1].trimmed();
                if (!t.isEmpty() && !seen.contains(t)) {
                    seen.insert(t);
                    existing << t;
                }
            }
        }
        existing.sort();
    }

    auto *form = new QFormLayout;
    m_typeCombo = new QComboBox;
    m_typeCombo->setEditable(true);
    const QStringList defaults = {"industrial_complex", "arms_factory", "anti_air_building",
                                  "radar_station", "air_base", "naval_base",
                                  "synthetic_refinery", "fuel_silo"};
    QStringList all = existing;
    for (const QString &d : defaults)
        if (!all.contains(d)) all << d;
    all.sort();
    m_typeCombo->addItems(all);
    m_typeCombo->setCurrentText("industrial_complex");
    form->addRow("建筑类型", m_typeCombo);

    m_mixChk = new QCheckBox("多种类型随机混合");
    m_mixChk->setChecked(true);
    m_mixEdit = new QLineEdit("industrial_complex,arms_factory,anti_air_building,radar_station,air_base");
    m_mixEdit->setToolTip("逗号分隔；勾选混合时每个建筑随机取其中一种");
    form->addRow(m_mixChk);
    form->addRow("类型列表", m_mixEdit);

    m_countSpin = new QSpinBox;
    m_countSpin->setRange(0, 50);
    m_countSpin->setValue(2);
    form->addRow("每个省份数量", m_countSpin);

    m_minPixelsSpin = new QSpinBox;
    m_minPixelsSpin->setRange(1, 50000);
    m_minPixelsSpin->setValue(20);
    m_minPixelsSpin->setSuffix(" 像素");
    form->addRow("最小省份尺寸", m_minPixelsSpin);

    m_onlyLandChk = new QCheckBox("只生成在陆地省份");
    m_onlyLandChk->setChecked(true);
    form->addRow(m_onlyLandChk);

    auto *seedRow = new QHBoxLayout;
    m_seedSpin = new QSpinBox;
    m_seedSpin->setRange(0, 9999999);
    m_seedSpin->setValue(12345);
    seedRow->addWidget(m_seedSpin);
    auto *randBtn = new QPushButton("随机种子");
    seedRow->addWidget(randBtn);
    seedRow->addStretch();
    form->addRow("随机种子", seedRow);

    m_preview = new QLabel;
    m_preview->setWordWrap(true);

    auto *hint = new QLabel(
        "坐标格式与 Nudge 相同：x = 地图像素 X，z = 地图像素 Y（自下而上），"
        "高度 = heightmap 值 × 0.1，旋转随机。生成结果会追加写入 map/buildings.txt（覆盖前生成 .bak 备份）。");
    hint->setWordWrap(true);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText("生成并追加");
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(m_preview);
    lay->addWidget(hint);
    lay->addWidget(buttons);

    connect(randBtn, &QPushButton::clicked, this, [this] {
        m_seedSpin->setValue(int(QRandomGenerator::global()->bounded(1000000)));
    });
    connect(m_countSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int) { updatePreview(); });
    connect(m_minPixelsSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int) { updatePreview(); });
    connect(m_onlyLandChk, &QCheckBox::toggled, this, [this](bool) { updatePreview(); });
    connect(m_mixChk, &QCheckBox::toggled, this, [this](bool on) {
        m_mixEdit->setEnabled(on);
        m_typeCombo->setEnabled(!on);
    });
    m_mixEdit->setEnabled(true);
    m_typeCombo->setEnabled(false);
    updatePreview();
}

QStringList GenerateBuildingsDialog::activeTypes() const
{
    if (!m_mixChk->isChecked()) return QStringList{m_typeCombo->currentText().trimmed()};
    QStringList out;
    for (const QString &t : m_mixEdit->text().split(',', Qt::SkipEmptyParts)) {
        const QString s = t.trimmed();
        if (!s.isEmpty() && !out.contains(s)) out << s;
    }
    if (out.isEmpty()) out << m_typeCombo->currentText().trimmed();
    return out;
}

int GenerateBuildingsDialog::eligibleProvinces() const
{
    if (!m_map || !m_map->loaded) return 0;
    int n = 0;
    for (auto it = m_map->defs.constBegin(); it != m_map->defs.constEnd(); ++it) {
        const ProvinceDef &d = it.value();
        if (d.id <= 0) continue;
        if (m_onlyLandChk->isChecked() && (d.sea || d.lake)) continue;
        if (m_map->pixelCount(d.id) < m_minPixelsSpin->value()) continue;
        ++n;
    }
    return n;
}

void GenerateBuildingsDialog::updatePreview()
{
    const int n = eligibleProvinces();
    m_preview->setText(QString("将向 %1 个省份各生成 %2 个建筑，约 %3 条记录。")
                           .arg(n)
                           .arg(m_countSpin->value())
                           .arg(n * m_countSpin->value()));
}

void GenerateBuildingsDialog::accept()
{
    if (!m_map || !m_map->loaded) return;
    const QStringList types = activeTypes();
    if (types.isEmpty() || types.first().isEmpty()) {
        QMessageBox::warning(this, "类型无效", "请填写至少一种建筑类型。");
        return;
    }
    for (const QString &t : types) {
        if (!QRegularExpression("^[A-Za-z0-9_]+$").match(t).hasMatch()) {
            QMessageBox::warning(this, "类型无效", QString("建筑类型名不合法：%1").arg(t));
            return;
        }
    }
    QStringList out;
    int provinces = 0;
    const int written = generateBuildingLines(m_map, types, m_countSpin->value(),
                                              m_minPixelsSpin->value(), m_onlyLandChk->isChecked(),
                                              quint32(m_seedSpin->value()), &out, &provinces);
    if (written == 0) {
        QMessageBox::information(this, "没有生成", "没有符合条件的省份或无法采样到像素。");
        return;
    }
    const QString path = QDir(m_map->sourceDir).filePath("buildings.txt");
    QFile existing(path);
    QString text;
    if (existing.open(QIODevice::ReadOnly)) text = QString::fromUtf8(existing.readAll());
    existing.close();
    if (QFileInfo::exists(path)) {
        QFile::remove(path + ".bak");
        QFile::copy(path, path + ".bak");
    }
    if (!text.isEmpty() && !text.endsWith('\n')) text += '\n';
    text += out.join('\n');
    text += '\n';
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::critical(this, "写入失败", QString("无法写入 %1").arg(path));
        return;
    }
    f.write(text.toUtf8());
    if (!f.commit()) {
        QMessageBox::critical(this, "写入失败", f.errorString());
        return;
    }
    m_written = written;
    QMessageBox::information(this, "生成完成",
                             QString("已在 %1 个省份生成 %2 条建筑坐标，追加到：\n%3\n（原文件备份为 buildings.txt.bak）")
                                 .arg(provinces).arg(written).arg(path));
    QDialog::accept();
}

int generateBuildingLines(MapData *map, const QStringList &types, int perProvince, int minPixels,
                         bool onlyLand, quint32 seed, QStringList *lines, int *provincesOut)
{
    if (!map || !map->loaded || types.isEmpty() || perProvince <= 0) return 0;
    QRandomGenerator rng(seed);
    const int w = map->width, h = map->height;
    int provinces = 0, written = 0;
    for (auto it = map->defs.constBegin(); it != map->defs.constEnd(); ++it) {
        const ProvinceDef &d = it.value();
        if (d.id <= 0) continue;
        if (onlyLand && (d.sea || d.lake)) continue;
        if (map->pixelCount(d.id) < minPixels) continue;
        const QRect bb = map->provinceBBox(d.id);
        if (!bb.isValid()) continue;
        bool any = false;
        for (int k = 0; k < perProvince; ++k) {
            int px = -1, py = -1;
            bool found = false;
            for (int attempt = 0; attempt < 300; ++attempt) {
                const int x = bb.left() + int(rng.bounded(bb.width()));
                const int y = bb.top() + int(rng.bounded(bb.height()));
                if (x < 0 || y < 0 || x >= w || y >= h) continue;
                if (int(map->idAt[size_t(y) * w + x]) == d.id) {
                    px = x;
                    py = y;
                    found = true;
                    break;
                }
            }
            if (!found) {
                const QPoint c = map->provinceCenter(d.id);
                if (c.x() >= 0 && c.y() >= 0 && c.x() < w && c.y() < h &&
                    int(map->idAt[size_t(c.y()) * w + c.x()]) == d.id) {
                    px = c.x();
                    py = c.y();
                    found = true;
                }
            }
            if (!found) break;
            const size_t idx = size_t(py) * w + px;
            const double height = map->heightBmp.idx[idx] * 0.1;
            const double z = double(h - 1 - py);
            const double rotation = rng.generateDouble() * 6.2831853;
            const QString type = types.at(int(rng.bounded(types.size())));
            if (lines)
                *lines << QString("%1;%2;%3;%4;%5;%6;0")
                              .arg(d.id)
                              .arg(type)
                              .arg(QString::number(px, 'f', 2))
                              .arg(QString::number(height, 'f', 2))
                              .arg(QString::number(z, 'f', 2))
                              .arg(QString::number(rotation, 'f', 2));
            ++written;
            any = true;
        }
        if (any) ++provinces;
    }
    if (provincesOut) *provincesOut = provinces;
    return written;
}
