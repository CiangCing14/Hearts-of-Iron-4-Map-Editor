#include "buildingeditor.h"

#include <QApplication>
#include <QComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "mapdata.h"

BuildingEditor::BuildingEditor(MapData *map, QWidget *parent) : QWidget(parent), m_map(map)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(4, 4, 4, 4);
    v->setSpacing(4);

    auto *title = new QLabel("建筑 / 铁路 / 战略区域");
    QFont f = title->font();
    f.setBold(true);
    title->setFont(f);
    v->addWidget(title);
    m_info = new QLabel("未选择省份");
    m_info->setWordWrap(true);
    v->addWidget(m_info);

    auto *numBox = new QGroupBox("省份数值建筑（history/states 的 buildings = { ... }）");
    auto *grid = new QGridLayout(numBox);
    struct TypeLabel { const char *key; const char *label; };
    static const TypeLabel types[] = {
        {"infrastructure", "基础设施（沥青）"}, {"industrial_complex", "民用工厂"},
        {"arms_factory", "军用工厂"}, {"dockyard", "船坞"},
        {"anti_air_building", "防空炮"}, {"synthetic_refinery", "石油精炼厂"},
        {"air_base", "空军基地"}, {"naval_base", "海军基地"},
        {"radar_station", "雷达站"}, {"fuel_silo", "燃料仓"},
        {"nuclear_reactor", "核反应堆"}, {"missile_silo", "导弹发射井"}};
    int gr = 0, gc = 0;
    for (const auto &t : types) {
        auto *sp = new QSpinBox;
        sp->setRange(0, 100);
        grid->addWidget(new QLabel(t.label), gr, gc * 2);
        grid->addWidget(sp, gr, gc * 2 + 1);
        m_counts.insert(t.key, sp);
        ++gc;
        if (gc == 2) { gc = 0; ++gr; }
    }
    grid->addWidget(new QLabel("建筑最大等级系数"), gr, 0);
    m_maxFactor = new QDoubleSpinBox;
    m_maxFactor->setRange(0.0, 10.0);
    m_maxFactor->setDecimals(3);
    m_maxFactor->setSingleStep(0.05);
    m_maxFactor->setValue(1.0);
    grid->addWidget(m_maxFactor, gr, 1);
    m_slotsInfo = new QLabel("建筑位上限：—");
    m_slotsInfo->setWordWrap(true);
    grid->addWidget(m_slotsInfo, gr, 2, 1, 2);
    ++gr;

    m_applyCounts = new QPushButton("写入省份建筑数值");
    m_rebuild = new QPushButton("按数值重建 3D 模型（替换原有）");
    grid->addWidget(m_applyCounts, gr + 1, 0, 1, 2);
    grid->addWidget(m_rebuild, gr + 1, 2, 1, 2);
    v->addWidget(numBox);

    auto *tileBox = new QGroupBox("当前地块防御工事（按地块，非省份）");
    auto *tl = new QFormLayout(tileBox);
    m_tileInfo = new QLabel("未选择地块");
    tl->addRow(m_tileInfo);
    m_bunker = new QSpinBox;
    m_bunker->setRange(0, 100);
    m_coastal = new QSpinBox;
    m_coastal->setRange(0, 100);
    tl->addRow("bunker（陆地碉堡）", m_bunker);
    tl->addRow("coastal_bunker（海岸碉堡）", m_coastal);
    m_vp = new QSpinBox;
    m_vp->setRange(0, 1000);
    tl->addRow("胜利点（城市）", m_vp);

    m_applyTile = new QPushButton("写入当前地块工事");
    tl->addRow(m_applyTile);
    m_applyVp = new QPushButton("写入当前地块胜利点");
    tl->addRow(m_applyVp);
    v->addWidget(tileBox);

    auto *specialBox = new QGroupBox("补给中心（buildings.txt，按地块）");
    auto *spl = new QVBoxLayout(specialBox);
    m_specialInfo = new QLabel("未选择地块");
    m_specialInfo->setWordWrap(true);
    spl->addWidget(m_specialInfo);
    auto *spRow1 = new QHBoxLayout;
    m_addSupply = new QPushButton("放置补给中心");
    m_delSupply = new QPushButton("删除补给中心");
    spRow1->addWidget(m_addSupply);
    spRow1->addWidget(m_delSupply);
    spl->addLayout(spRow1);
    spl->addWidget(new QLabel("补给中心写入 map/buildings.txt；空军基地、核反应堆、导弹发射井在上方按省份数值编辑。"));
    v->addWidget(specialBox);

    auto *box = new QGroupBox("工厂与建筑（buildings.txt）");
    auto *bl = new QVBoxLayout(box);
    m_list = new QListWidget;
    m_list->setMaximumHeight(160);
    bl->addWidget(m_list);
    auto *form = new QFormLayout;
    m_type = new QComboBox;
    m_type->setEditable(true);
    m_type->addItems({"industrial_complex", "arms_factory", "dockyard", "air_base",
                      "anti_air_building", "radar_station", "synthetic_refinery",
                      "naval_base", "fuel_silo"});
    m_count = new QSpinBox;
    m_count->setRange(100, 1000);
    m_count->setValue(120);
    form->addRow("数量（≥100）", m_count);
    bl->addLayout(form);
    auto *h1 = new QHBoxLayout;
    m_generate = new QPushButton("一次性生成本省 3D 模型（≥100，替换）");
    m_delete = new QPushButton("删除选中");
    h1->addWidget(m_generate);
    h1->addWidget(m_delete);
    bl->addLayout(h1);
    auto *note = new QLabel("dockyard / naval_base 只会落在沿海地块；坐标写入 map/buildings.txt。");
    note->setWordWrap(true);
    bl->addWidget(note);
    v->addWidget(box);

    auto *rbox = new QGroupBox("铁路（railways.txt）");
    auto *rl = new QVBoxLayout(rbox);
    m_selInfo = new QLabel("已选地块：0");
    rl->addWidget(m_selInfo);
    auto *rf = new QFormLayout;
    m_level = new QSpinBox;
    m_level->setRange(1, 5);
    m_level->setValue(2);
    rf->addRow("等级", m_level);
    rl->addLayout(rf);
    m_railway = new QPushButton("用选中地块创建铁路");
    rl->addWidget(m_railway);
    m_railList = new QListWidget;
    m_railList->setMaximumHeight(110);
    rl->addWidget(m_railList);
    auto *rh = new QHBoxLayout;
    m_railDelete = new QPushButton("删除选中铁路");
    m_railReplace = new QPushButton("用选中地块替换路径");
    m_railLevel = new QPushButton("只改等级");
    rh->addWidget(m_railDelete);
    rh->addWidget(m_railReplace);
    rh->addWidget(m_railLevel);
    rl->addLayout(rh);
    rl->addWidget(new QLabel("按住 Ctrl 在地图上选择两个及以上地块。"));
    v->addWidget(rbox);

    auto *sbox = new QGroupBox("空域 / 海域（strategicregions/）");
    auto *sl = new QVBoxLayout(sbox);
    sl->addWidget(new QLabel("空域（本省全部陆地地块）"));
    m_region = new QComboBox;
    m_region->setEditable(true);
    sl->addWidget(m_region);
    m_assignRegion = new QPushButton("把本省全部地块加入该空域");
    sl->addWidget(m_assignRegion);
    sl->addWidget(new QLabel("海域（仅用于选中的海洋地块）"));
    m_seaRegion = new QComboBox;
    m_seaRegion->setEditable(true);
    sl->addWidget(m_seaRegion);
    m_assignSea = new QPushButton("把当前地块划入该海域");
    sl->addWidget(m_assignSea);
    v->addWidget(sbox);

    m_write = new QPushButton("保存说明（不会写入游戏）");
    v->addWidget(m_write);
    v->addStretch();

    connect(m_generate, &QPushButton::clicked, this, &BuildingEditor::rebuildModels);
    connect(m_delete, &QPushButton::clicked, this, &BuildingEditor::removeSelectedBuildings);
    connect(m_railway, &QPushButton::clicked, this, &BuildingEditor::createRailway);
    connect(m_railDelete, &QPushButton::clicked, this, &BuildingEditor::deleteRailway);
    connect(m_railReplace, &QPushButton::clicked, this, &BuildingEditor::replaceRailwayPath);
    connect(m_railLevel, &QPushButton::clicked, this, &BuildingEditor::editRailwayLevel);
    connect(m_assignRegion, &QPushButton::clicked, this, &BuildingEditor::assignRegion);
    connect(m_assignSea, &QPushButton::clicked, this, &BuildingEditor::assignSeaRegion);
    connect(m_write, &QPushButton::clicked, this, &BuildingEditor::writeNow);
    connect(m_applyCounts, &QPushButton::clicked, this, &BuildingEditor::applyCounts);
    connect(m_rebuild, &QPushButton::clicked, this, &BuildingEditor::rebuildModels);
    connect(m_applyTile, &QPushButton::clicked, this, &BuildingEditor::applyTileCounts);
    connect(m_applyVp, &QPushButton::clicked, this, &BuildingEditor::applyVictoryPoint);
    connect(m_addSupply, &QPushButton::clicked, this, &BuildingEditor::addSupplyHub);
    connect(m_delSupply, &QPushButton::clicked, this, &BuildingEditor::removeSupplyHub);

}

int BuildingEditor::stateId() const
{
    if (!m_map || m_tile < 0) return -1;
    return m_map->stateIdOf(m_tile);
}

void BuildingEditor::setContext(int tile, const QSet<int> &selection)
{
    m_tile = tile;
    m_selection = selection;
    refresh();
}

void BuildingEditor::refresh()
{
    if (!m_map) return;
    const int sid = stateId();
    StateDef *st = sid > 0 ? m_map->state(sid) : nullptr;
    m_selInfo->setText(QString("已选地块：%1").arg(m_selection.size()));
    m_list->clear();
    if (!st) {
        m_info->setText("未选择省份：先在地图上点选一个地块。");
        m_generate->setEnabled(false);
        m_delete->setEnabled(false);
        m_railway->setEnabled(false);
        m_assignRegion->setEnabled(false);
        m_seaRegion->clear();
        for (const StrategicRegion &r : m_map->regions)
            if (m_map->regionIsNaval(r.id))
                m_seaRegion->addItem(QString("%1 — %2").arg(r.id).arg(r.name), r.id);
        const ProvinceDef *td = m_map->def(m_tile);
        const bool seaTile = td && (td->sea || td->lake);
        m_assignSea->setEnabled(seaTile && m_seaRegion->count() > 0);
        if (seaTile) {
            const int si = m_seaRegion->findData(m_map->provToRegion.value(m_tile, 0));
            if (si >= 0) m_seaRegion->setCurrentIndex(si);
        }
        m_applyCounts->setEnabled(false);
        m_rebuild->setEnabled(false);
        m_applyTile->setEnabled(false);
        return;
    }
    QSet<int> tiles;
    for (int t : st->provinces) tiles.insert(t);
    int count = 0;
    for (int i = 0; i < m_map->buildings.size(); ++i) {
        const Building &b = m_map->buildings[i];
        if (!tiles.contains(b.province)) continue;
        auto *item = new QListWidgetItem(QString("%1  %2  #%3  (x %4, z %5)")
                                            .arg(b.type)
                                            .arg(b.province)
                                            .arg(count)
                                            .arg(b.x, 0, 'f', 1)
                                            .arg(b.z, 0, 'f', 1));
        item->setData(Qt::UserRole, i);
        m_list->addItem(item);
        ++count;
    }
    m_info->setText(QString("省份 %1 — %2\n地块 %3 个，建筑 %4 个")
                        .arg(st->id).arg(st->name).arg(st->provinces.size()).arg(count));
    const QMap<QString, int> counts = m_map->stateBuildingCounts(sid);
    for (auto it = m_counts.constBegin(); it != m_counts.constEnd(); ++it)
        it.value()->setValue(counts.value(it.key(), 0));
    m_maxFactor->setValue(st->buildingsMaxLevelFactor);
    const int baseSlots = m_map->stateCategorySlots.value(st->category, 2);
    const int maxSlots = m_map->stateBuildingSlotLimit(sid);
    static const QStringList slotTypes = {"industrial_complex", "arms_factory", "dockyard",
                                          "anti_air_building", "synthetic_refinery"};
    int used = 0;
    for (const QString &t : slotTypes) used += counts.value(t, 0);
    m_slotsInfo->setText(QString("建筑位上限：%1（%2 类 %3 位 × 系数 %4），已用 %5")
                             .arg(maxSlots).arg(st->category).arg(baseSlots)
                             .arg(st->buildingsMaxLevelFactor, 0, 'f', 3).arg(used));
    m_applyCounts->setEnabled(true);
    m_rebuild->setEnabled(true);
    if (m_tile > 0) {
        const QMap<QString, int> tb = m_map->tileBuildingCounts(sid, m_tile);
        m_tileInfo->setText(QString("地块 %1").arg(m_tile));
        m_bunker->setValue(tb.value("bunker", 0));
        m_coastal->setValue(tb.value("coastal_bunker", 0));
        m_vp->setValue(m_map->stateVictoryPoints(sid).value(m_tile, 0));
        m_applyTile->setEnabled(true);
        m_applyVp->setEnabled(true);
        const int lim = m_map->tileBuildingLimit(m_tile);
        m_specialInfo->setText(QString("地块 %1：建筑 %2 个%3，补给中心 %4 个")
                                   .arg(m_tile)
                                   .arg(m_map->buildingCountAt(m_tile))
                                   .arg(lim > 0 ? QString(" / 上限 %1").arg(lim) : QString())
                                   .arg(m_map->buildingsAt(m_tile, "supply_node")));
        m_addSupply->setEnabled(true);
        m_delSupply->setEnabled(true);
    } else {
        m_tileInfo->setText("未选择地块");
        m_applyTile->setEnabled(false);
        m_applyVp->setEnabled(false);
        m_specialInfo->setText("未选择地块");
        m_addSupply->setEnabled(false);
        m_delSupply->setEnabled(false);
    }
    m_generate->setEnabled(true);
    m_delete->setEnabled(true);
    m_railway->setEnabled(m_selection.size() >= 2);
    m_assignRegion->setEnabled(!m_map->regions.isEmpty());

    m_region->clear();
    for (const StrategicRegion &r : m_map->regions)
        if (!m_map->regionIsNaval(r.id))
            m_region->addItem(QString("%1 — %2").arg(r.id).arg(r.name), r.id);
    m_seaRegion->clear();
    for (const StrategicRegion &r : m_map->regions)
        if (m_map->regionIsNaval(r.id))
            m_seaRegion->addItem(QString("%1 — %2").arg(r.id).arg(r.name), r.id);
    int curRid = 0;
    if (!st->provinces.isEmpty()) curRid = m_map->provToRegion.value(st->provinces.first(), 0);
    const int idx = m_region->findData(curRid);
    if (idx >= 0) m_region->setCurrentIndex(idx);
    const ProvinceDef *curDef = m_map->def(m_tile);
    const bool seaTile = curDef && (curDef->sea || curDef->lake);
    m_assignSea->setEnabled(seaTile && m_seaRegion->count() > 0);
    if (seaTile) {
        const int si = m_seaRegion->findData(m_map->provToRegion.value(m_tile, 0));
        if (si >= 0) m_seaRegion->setCurrentIndex(si);
    }

    m_railList->clear();
    for (int i = 0; i < m_map->railways.size(); ++i) {
        const Railway &r = m_map->railways[i];
        QStringList ids;
        for (int k = 0; k < r.provinces.size() && k < 8; ++k) ids << QString::number(r.provinces[k]);
        if (r.provinces.size() > 8) ids << "…";
        auto *item = new QListWidgetItem(QString("等级 %1 · %2 地块 · %3")
                                             .arg(r.level)
                                             .arg(r.provinces.size())
                                             .arg(ids.join(" → ")));
        item->setData(Qt::UserRole, i);
        m_railList->addItem(item);
    }
    m_railDelete->setEnabled(m_railList->count() > 0);
}

void BuildingEditor::generateBuildings()
{
    const int sid = stateId();
    if (sid <= 0) return;
    const QStringList types = {m_type->currentText()};
    QStringList mix;
    if (m_type->currentText().contains(',')) mix = m_type->currentText().split(',', Qt::SkipEmptyParts);
    const int n = m_map->generateBuildingsForState(sid, m_count->value(),
                                                   mix.isEmpty() ? types : mix);
    emit statusMessage(QString("为本省生成 %1 个建筑坐标").arg(n));
    emit mapEdited();
    refresh();
}

void BuildingEditor::removeSelectedBuildings()
{
    QVector<int> idx;
    for (auto *item : m_list->selectedItems()) idx << item->data(Qt::UserRole).toInt();
    std::sort(idx.begin(), idx.end(), std::greater<int>());
    for (int i : idx) {
        if (i >= 0 && i < m_map->buildings.size()) {
            m_map->buildings.remove(i);
            m_map->buildingsDirty = true;
        }
    }
    emit mapEdited();
    refresh();
}

void BuildingEditor::createRailway()
{
    if (m_selection.size() < 2) {
        QMessageBox::information(this, "铁路", "请按 Ctrl 在地图上选择至少两个地块。");
        return;
    }
    QVector<int> sel;
    for (int t : m_selection) sel << t;
    const QVector<int> path = m_map->buildRailwayPath(sel);
    if (path.size() < 2) {
        QMessageBox::warning(this, "铁路", "选中地块之间没有陆地相邻路径（需要经过相邻地块）。");
        return;
    }
    m_map->addRailway(m_level->value(), path);
    emit statusMessage(QString("已按相邻地块逐格铺设铁路：%1 个地块").arg(path.size()));
    emit mapEdited();
}

void BuildingEditor::deleteRailway()
{
    auto *item = m_railList->currentItem();
    if (!item) return;
    const int idx = item->data(Qt::UserRole).toInt();
    if (idx < 0 || idx >= m_map->railways.size()) return;
    m_map->railways.removeAt(idx);
    m_map->railwaysDirty = true;
    emit statusMessage("已删除选中铁路");
    emit mapEdited();
    refresh();
}

void BuildingEditor::replaceRailwayPath()
{
    auto *item = m_railList->currentItem();
    if (!item) {
        QMessageBox::information(this, "铁路", "请先在列表中选择要编辑的铁路。");
        return;
    }
    if (m_selection.size() < 2) {
        QMessageBox::information(this, "铁路", "请按 Ctrl 在地图上选择至少两个地块作为新路径。");
        return;
    }
    const int idx = item->data(Qt::UserRole).toInt();
    if (idx < 0 || idx >= m_map->railways.size()) return;
    QVector<int> sel;
    for (int t : m_selection) sel << t;
    const QVector<int> path = m_map->buildRailwayPath(sel);
    if (path.size() < 2) {
        QMessageBox::warning(this, "铁路", "选中地块之间没有陆地相邻路径。");
        return;
    }
    m_map->railways[idx].provinces = path;
    m_map->railways[idx].level = m_level->value();
    m_map->railwaysDirty = true;
    emit statusMessage(QString("已按相邻地块替换铁路路径：%1 个地块").arg(path.size()));
    emit mapEdited();
    refresh();
}

void BuildingEditor::editRailwayLevel()
{
    auto *item = m_railList->currentItem();
    if (!item) return;
    const int idx = item->data(Qt::UserRole).toInt();
    if (idx < 0 || idx >= m_map->railways.size()) return;
    m_map->railways[idx].level = m_level->value();
    m_map->railwaysDirty = true;
    emit statusMessage("已修改铁路等级");
    emit mapEdited();
    refresh();
}

void BuildingEditor::assignRegion()
{
    const int sid = stateId();
    if (sid <= 0 || m_region->currentData().toInt() <= 0) return;
    if (m_map->assignStateToStrategicRegion(sid, m_region->currentData().toInt())) {
        emit statusMessage("已把本省加入战略区域");
        emit mapEdited();
        refresh();
    }
}

void BuildingEditor::assignSeaRegion()
{
    const ProvinceDef *d = m_map ? m_map->def(m_tile) : nullptr;
    if (!d || (!d->sea && !d->lake)) {
        QMessageBox::information(this, "海域", "请先在海洋地块上点击，再选择海域。");
        return;
    }
    const int rid = m_seaRegion->currentData().toInt();
    if (rid <= 0) return;
    if (m_map->assignTileToStrategicRegion(m_tile, rid)) {
        emit statusMessage(QString("已把地块 %1 划入海域 %2").arg(m_tile).arg(rid));
        emit mapEdited();
        refresh();
    }
}

void BuildingEditor::applyCounts()
{
    const int sid = stateId();
    if (sid <= 0) return;
    StateDef *st = m_map->state(sid);
    if (!st) return;
    QMap<QString, int> counts;
    for (auto it = m_counts.constBegin(); it != m_counts.constEnd(); ++it)
        counts.insert(it.key(), it.value()->value());
    static const QStringList slotTypes = {"industrial_complex", "arms_factory", "dockyard",
                                          "anti_air_building", "synthetic_refinery"};
    int used = 0;
    for (const QString &t : slotTypes) used += counts.value(t, 0);
    const double factor = m_maxFactor->value();
    const int baseSlots = m_map->stateCategorySlots.value(st->category, 2);
    const int maxSlots = qMax(0, int(std::floor(baseSlots * factor)));
    if (used > maxSlots) {
        QMessageBox::warning(this, "超过建筑位上限",
                             QString("本省建筑位上限为 %1（%2 × %3），当前军用/民用工厂、船坞、防空、炼油厂合计 %4。\n"
                                     "请先减少数量，或调高建筑最大等级系数。")
                                 .arg(maxSlots).arg(baseSlots).arg(factor, 0, 'f', 3).arg(used));
        return;
    }
    st->buildingsMaxLevelFactor = factor;
    st->maxLevelFactorDirty = true;
    st->dirty = true;
    m_map->dirty = true;
    m_map->setStateBuildingCounts(sid, counts);
    emit statusMessage("已写入省份建筑数值（保存时写入 history/states）");
    emit mapEdited();
}

void BuildingEditor::applyTileCounts()
{
    const int sid = stateId();
    if (sid <= 0 || m_tile <= 0) return;
    QMap<QString, int> counts = m_map->tileBuildingCounts(sid, m_tile);
    if (m_bunker->value() > 0) counts.insert("bunker", m_bunker->value());
    else counts.remove("bunker");
    if (m_coastal->value() > 0) counts.insert("coastal_bunker", m_coastal->value());
    else counts.remove("coastal_bunker");
    m_map->setTileBuildingCounts(sid, m_tile, counts);
    emit statusMessage(QString("地块 %1 的碉堡数值已更新").arg(m_tile));
    emit mapEdited();
}

void BuildingEditor::applyVictoryPoint()
{
    const int sid = stateId();
    if (sid <= 0 || m_tile <= 0) return;
    m_map->setTileVictoryPoint(sid, m_tile, m_vp->value());
    emit statusMessage(QString("地块 %1 的胜利点已设为 %2").arg(m_tile).arg(m_vp->value()));
    emit mapEdited();
}

void BuildingEditor::addSupplyHub()
{
    if (m_tile <= 0) return;
    QString err;
    if (!m_map->addBuildingAt(m_tile, "supply_node", &err)) {
        QMessageBox::warning(this, "补给中心", err);
        return;
    }
    emit statusMessage(QString("已在地块 %1 放置补给中心").arg(m_tile));
    emit mapEdited();
    refresh();
}

void BuildingEditor::removeSupplyHub()
{
    if (m_tile <= 0) return;
    const int n = m_map->removeBuildingsAt(m_tile, "supply_node");
    emit statusMessage(QString("已从地块 %1 删除 %2 个补给中心").arg(m_tile).arg(n));
    emit mapEdited();
    refresh();
}

void BuildingEditor::rebuildModels()
{
    const int sid = stateId();
    if (sid <= 0) return;
    QString err;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const int n = m_map->regenerateBuildingsForState(sid, &err, m_count->value());
    QApplication::restoreOverrideCursor();
    if (!err.isEmpty()) QMessageBox::warning(this, "重建 3D 模型", err);
    emit statusMessage(QString("已替换本省原有建筑列表，生成 %1 个 3D 模型坐标").arg(n));
    emit mapEdited();
    refresh();
}

void BuildingEditor::writeNow()
{
    QMessageBox::information(this, "保存说明",
                             "建筑、铁路、战略区域、省份与本地化名称的修改都在内存中。\n\n"
                             "请使用 文件 → 保存 / 另存为，选择项目目录后统一写入；\n"
                             "游戏本体文件永远不会被修改。");
}
