#include "seaeditor.h"

#include "mapdata.h"

#include <QComboBox>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

SeaEditor::SeaEditor(MapData *map, QWidget *parent) : QWidget(parent), m_map(map)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(4, 4, 4, 4);
    v->setSpacing(4);

    m_title = new QLabel("海域：未选择");
    QFont f = m_title->font();
    f.setBold(true);
    m_title->setFont(f);
    m_title->setWordWrap(true);
    v->addWidget(m_title);

    m_info = new QLabel;
    m_info->setWordWrap(true);
    v->addWidget(m_info);

    auto *form = new QFormLayout;
    form->setContentsMargins(0, 0, 0, 0);
    form->setVerticalSpacing(2);
    m_nameKey = new QLineEdit;
    form->addRow("名称（本地化键）", m_nameKey);
    m_displayName = new QLineEdit;
    m_displayName->setPlaceholderText("显示名称，例如 黄海");
    form->addRow("海域名称", m_displayName);
    m_terrain = new QComboBox;
    m_terrain->setEditable(true);
    for (const QString &t : {"water_shallow_sea", "water_deep_ocean", "water_fjords",
                             "water_arctic", "water_mediterranean", "water_tropical"})
        m_terrain->addItem(t);
    form->addRow("海域类型", m_terrain);
    v->addLayout(form);

    m_apply = new QPushButton("应用海域属性");
    v->addWidget(m_apply);
    m_deleteZone = new QPushButton("删除此海域");
    v->addWidget(m_deleteZone);

    auto *tileBox = new QGroupBox("海域包含的地块");
    auto *tileLay = new QVBoxLayout(tileBox);
    m_tiles = new QListWidget;
    m_tiles->setMinimumHeight(130);
    tileLay->addWidget(m_tiles);
    auto *row = new QHBoxLayout;
    m_addCurrent = new QPushButton("加入当前地块");
    m_addSelected = new QPushButton("加入选中海域地块");
    m_removeSelected = new QPushButton("移出选中");
    m_fill = new QPushButton("自动填充相邻空海域");
    row->addWidget(m_addCurrent);
    row->addWidget(m_addSelected);
    row->addWidget(m_removeSelected);
    row->addWidget(m_fill);
    tileLay->addLayout(row);
    m_locate = new QPushButton("定位选中地块");
    tileLay->addWidget(m_locate);
    v->addWidget(tileBox);
    v->addStretch();

    connect(m_apply, &QPushButton::clicked, this, &SeaEditor::applyZone);
    connect(m_deleteZone, &QPushButton::clicked, this, &SeaEditor::deleteZone);
    connect(m_addCurrent, &QPushButton::clicked, this, &SeaEditor::addCurrent);
    connect(m_addSelected, &QPushButton::clicked, this, &SeaEditor::addSelected);
    connect(m_removeSelected, &QPushButton::clicked, this, &SeaEditor::removeSelected);
    connect(m_fill, &QPushButton::clicked, this, &SeaEditor::fillAdjacent);
    connect(m_locate, &QPushButton::clicked, this, [this] {
        if (auto *it = m_tiles->currentItem()) emit locate(it->data(Qt::UserRole).toInt());
    });
}

bool SeaEditor::isSeaTile(int tile) const
{
    if (!m_map || tile <= 0) return false;
    const ProvinceDef *d = m_map->def(tile);
    return d && (d->sea || d->lake);
}

int SeaEditor::seaTileFromContext() const
{
    if (isSeaTile(m_tile)) return m_tile;
    for (int t : m_selection)
        if (isSeaTile(t)) return t;
    return -1;
}

void SeaEditor::setContext(int tile, const QSet<int> &selection)
{
    m_tile = tile;
    m_selection = selection;
    refresh();
}

void SeaEditor::refresh()
{
    if (!m_map) return;
    const bool currentSea = isSeaTile(m_tile);
    const int currentZone = currentSea ? m_map->provToRegion.value(m_tile, 0) : 0;

    // A newly clicked empty sea tile must not clear the zone context: keep the
    // last non-empty sea tile so that its zone can adopt the new tile.
    if (currentSea && currentZone > 0) {
        m_anchorTile = m_tile;
        m_anchorZone = currentZone;
    } else if (m_anchorZone > 0 &&
               m_map->provToRegion.value(m_anchorTile, 0) != m_anchorZone) {
        m_anchorTile = -1;
        m_anchorZone = -1;
    }

    m_zone = currentZone > 0 ? currentZone : (currentSea ? m_anchorZone : 0);
    m_targetTile = currentSea ? m_tile : -1;

    m_updating = true;
    m_tiles->clear();
    StrategicRegion *r = m_zone > 0 ? m_map->region(m_zone) : nullptr;
    if (!r) {
        m_title->setText("海域：未选择海洋地块");
        m_info->setText("在海洋地块上点击，或按住 Ctrl 多选海洋地块，然后编辑所属海域。");
        m_nameKey->clear();
        m_displayName->clear();
        m_updating = false;
        updateEnabled();
        return;
    }

    const QString display = m_map->localised(r->name, QString("海域 %1").arg(r->id));
    if (currentZone > 0)
        m_title->setText(QString("海域 %1 — %2").arg(r->id).arg(display));
    else if (currentSea)
        m_title->setText(QString("海域 %1 — %2（当前地块 %3 尚未属于海域）")
                             .arg(r->id).arg(display).arg(m_tile));
    else
        m_title->setText(QString("海域 %1 — %2").arg(r->id).arg(display));
    int seaCount = 0;
    for (int p : r->provinces) {
        const ProvinceDef *d = m_map->def(p);
        if (d && (d->sea || d->lake)) ++seaCount;
    }
    QString info = QString("海域 ID：%1\n海洋地块：%2 个\n类型：%3\n文件：%4")
                       .arg(r->id).arg(seaCount)
                       .arg(r->navalTerrain.isEmpty() ? "（未设置）" : r->navalTerrain)
                       .arg(r->file.isEmpty() ? "（编辑器新建，保存时写入项目）" : r->file);
    if (currentSea && currentZone == 0 && m_anchorZone == m_zone)
        info += QString("\n当前地块：%1（加入后即归入此海域）").arg(m_tile);
    m_info->setText(info);
    {
        QSignalBlocker b1(m_nameKey), b2(m_displayName), b3(m_terrain);
        m_nameKey->setText(r->name);
        m_displayName->setText(display);
        if (!r->navalTerrain.isEmpty() && m_terrain->findText(r->navalTerrain) < 0)
            m_terrain->addItem(r->navalTerrain);
        m_terrain->setCurrentText(r->navalTerrain);
    }

    for (int p : r->provinces) {
        const ProvinceDef *d = m_map->def(p);
        if (!d || (!d->sea && !d->lake)) continue;
        auto *item = new QListWidgetItem(QString("%1 — %2（%3 px）")
                                             .arg(p).arg(d->terrain).arg(m_map->pixelCount(p)));
        item->setData(Qt::UserRole, p);
        m_tiles->addItem(item);
        if (p == m_tile || (currentSea && currentZone == 0 && p == m_anchorTile))
            m_tiles->setCurrentItem(item);
    }
    m_updating = false;
    updateEnabled();
}

void SeaEditor::updateEnabled()
{
    const bool has = m_zone > 0 && m_map->region(m_zone) != nullptr;
    for (QWidget *w : {static_cast<QWidget *>(m_nameKey), static_cast<QWidget *>(m_displayName),
                       static_cast<QWidget *>(m_terrain),                       static_cast<QWidget *>(m_apply), static_cast<QWidget *>(m_deleteZone),
                       static_cast<QWidget *>(m_addCurrent), static_cast<QWidget *>(m_addSelected),
                       static_cast<QWidget *>(m_removeSelected), static_cast<QWidget *>(m_fill)})
        w->setEnabled(has);
    m_tiles->setEnabled(has);
    m_addCurrent->setEnabled(has && m_targetTile > 0);
    m_locate->setEnabled(m_tiles->count() > 0);
}

void SeaEditor::applyZone()
{
    StrategicRegion *r = m_zone > 0 ? m_map->region(m_zone) : nullptr;
    if (!r) return;
    const QString key = m_nameKey->text().trimmed();
    if (key.isEmpty()) {
        QMessageBox::warning(this, "名称无效", "海域名称（本地化键）不能为空。");
        return;
    }
    r->name = key;
    r->navalTerrain = m_terrain->currentText().trimmed();
    r->naval = true;
    const QString display = m_displayName->text().trimmed();
    if (!display.isEmpty()) {
        QString err;
        if (!m_map->setLocalisation(key, display, &err))
            QMessageBox::warning(this, "名称写入失败", err);
    }
    m_map->regionsDirty = true;
    m_map->dirty = true;
    emit statusMessage(QString("已修改海域 %1").arg(r->id));
    emit mapEdited();
    refresh();
}

void SeaEditor::deleteZone()
{
    StrategicRegion *r = m_zone > 0 ? m_map->region(m_zone) : nullptr;
    if (!r) return;
    const QString display = m_map->localised(r->name, QString("海域 %1").arg(r->id));
    if (QMessageBox::question(this, "删除海域",
                              QString("确定删除海域 %1（%2）吗？\n"
                                      "它包含的海洋地块会变为无海域，不会删除地块本身。")
                                  .arg(r->id).arg(display))
        != QMessageBox::Yes)
        return;
    QString err;
    const int old = r->id;
    if (!m_map->deleteSeaZone(old, &err)) {
        QMessageBox::warning(this, "删除海域失败", err);
        return;
    }
    m_anchorTile = -1;
    m_anchorZone = -1;
    m_zone = -1;
    m_targetTile = -1;
    emit statusMessage(QString("已删除海域 %1").arg(old));
    emit mapEdited();
    refresh();
}

void SeaEditor::addCurrent()
{
    const int t = m_targetTile;
    if (t <= 0 || m_zone <= 0) return;
    if (m_map->assignTileToStrategicRegion(t, m_zone)) {
        emit statusMessage(QString("已把地块 %1 加入海域 %2").arg(t).arg(m_zone));
        emit mapEdited();
        refresh();
    }
}

void SeaEditor::addSelected()
{
    if (m_zone <= 0) return;
    int n = 0;
    for (int t : m_selection) {
        const ProvinceDef *d = m_map->def(t);
        if (!d || (!d->sea && !d->lake)) continue;
        if (m_map->assignTileToStrategicRegion(t, m_zone)) ++n;
    }
    if (n > 0) {
        emit statusMessage(QString("已把 %1 个海洋地块加入海域 %2").arg(n).arg(m_zone));
        emit mapEdited();
        refresh();
    }
}

void SeaEditor::fillAdjacent()
{
    if (m_zone <= 0) return;
    const int n = m_map->fillAdjacentEmptySeaTiles(m_zone);
    if (n > 0) {
        emit statusMessage(QString("已把 %1 个相邻空海洋地块并入海域 %2").arg(n).arg(m_zone));
        emit mapEdited();
    } else {
        emit statusMessage(QString("没有可并入海域 %1 的相邻空海洋地块").arg(m_zone));
    }
    refresh();
}

void SeaEditor::removeSelected()
{
    int n = 0;
    for (auto *item : m_tiles->selectedItems()) {
        const int t = item->data(Qt::UserRole).toInt();
        if (m_map->removeTileFromStrategicRegions(t)) ++n;
    }
    if (n > 0) {
        emit statusMessage(QString("已把 %1 个地块移出海域").arg(n));
        emit mapEdited();
        refresh();
    }
}
