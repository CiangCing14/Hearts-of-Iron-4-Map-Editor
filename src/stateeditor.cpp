#include "stateeditor.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QFont>
#include <QDateEdit>
#include <QFormLayout>
#include <QGridLayout>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>

#include "mapdata.h"

StateEditor::StateEditor(MapData *map, QWidget *parent) : QWidget(parent), m_map(map)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(4, 4, 4, 4);
    v->setSpacing(4);

    m_title = new QLabel("省份：未选择");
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
    m_name = new QLineEdit;
    form->addRow("名称（本地化键）", m_name);
    m_displayName = new QLineEdit;
    m_displayName->setPlaceholderText("显示名称，例如 山东");
    form->addRow("省份名称", m_displayName);
    m_vpName = new QLineEdit;
    m_vpName->setPlaceholderText("该地块没有胜利点时不可编辑");
    form->addRow("胜利点名称", m_vpName);
    m_category = new QComboBox;
    m_category->setEditable(true);
    for (const QString &c : {"wasteland", "enclave", "tiny_island", "pastoral", "small_island",
                             "rural", "town", "large_town", "city", "large_city", "metropolis",
                             "megalopolis"})
        m_category->addItem(c);
    form->addRow("类别", m_category);
    m_manpower = new QSpinBox;
    m_manpower->setRange(0, 100000000);
    m_manpower->setSingleStep(10000);
    form->addRow("人力", m_manpower);
    m_supplies = new QDoubleSpinBox;
    m_supplies->setRange(0.0, 1000.0);
    m_supplies->setDecimals(2);
    form->addRow("本地补给", m_supplies);
    m_owner = new QLineEdit;
    m_owner->setPlaceholderText("TAG，基础所有者");
    form->addRow("基础所有者", m_owner);
    m_controller = new QLineEdit;
    m_controller->setPlaceholderText("留空=由所有者控制");
    form->addRow("基础控制者", m_controller);
    m_cores = new QLineEdit;
    m_cores->setPlaceholderText("核心 TAG，逗号分隔");
    form->addRow("核心", m_cores);
    v->addLayout(form);

    auto *resBox = new QGroupBox("省份资源");
    auto *resGrid = new QGridLayout(resBox);
    const QVector<QPair<QString, QString>> resTypes = {
        {"oil", "石油"}, {"steel", "钢铁"}, {"aluminium", "铝"},
        {"rubber", "橡胶"}, {"tungsten", "钨"}, {"chromium", "铬"}};
    int row = 0, col = 0;
    for (const auto &rt : resTypes) {
        auto *sp = new QSpinBox;
        sp->setRange(0, 999);
        m_resources.insert(rt.first, sp);
        resGrid->addWidget(new QLabel(rt.second), row, col * 2);
        resGrid->addWidget(sp, row, col * 2 + 1);
        if (++col == 2) { col = 0; ++row; }
    }
    v->addWidget(resBox);

    m_apply = new QPushButton("应用省份属性");
    v->addWidget(m_apply);

    auto *dateBox = new QGroupBox("当前日期归属");
    auto *dateLay = new QVBoxLayout(dateBox);
    m_country = new QComboBox;
    m_country->setEditable(true);
    m_country->setInsertPolicy(QComboBox::NoInsert);
    dateLay->addWidget(m_country);
    auto *row1 = new QHBoxLayout;
    m_assignOwner = new QPushButton("设为所有者");
    m_assignCtrl = new QPushButton("设为控制者");
    row1->addWidget(m_assignOwner);
    row1->addWidget(m_assignCtrl);
    dateLay->addLayout(row1);
    m_clearEvent = new QPushButton("撤销该日期事件");
    dateLay->addWidget(m_clearEvent);
    v->addWidget(dateBox);

    auto *tileBox = new QGroupBox("地块");
    auto *tileLay = new QVBoxLayout(tileBox);
    m_tiles = new QListWidget;
    m_tiles->setMaximumHeight(110);
    m_tiles->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tileLay->addWidget(m_tiles);
    auto *trow = new QHBoxLayout;
    m_addTile = new QPushButton("加入当前地块");
    m_removeTile = new QPushButton("移出选中");
    m_splitTiles = new QPushButton("拆分为新省份");
    trow->addWidget(m_addTile);
    trow->addWidget(m_removeTile);
    trow->addWidget(m_splitTiles);
    tileLay->addLayout(trow);
    v->addWidget(tileBox);

    auto *evBox = new QGroupBox("历史事件");
    auto *evLay = new QVBoxLayout(evBox);
    m_events = new QListWidget;
    m_events->setMaximumHeight(90);
    evLay->addWidget(m_events);
    auto *erow = new QHBoxLayout;
    m_evDate = new QDateEdit(map->currentDate);
    m_evDate->setCalendarPopup(true);
    m_evDate->setDisplayFormat("yyyy-MM-dd");
    m_evDate->setDateRange(QDate(1936, 1, 1), QDate(1948, 12, 31));
    m_evTag = new QLineEdit;
    m_evTag->setPlaceholderText("TAG");
    m_evTag->setMaximumWidth(64);
    erow->addWidget(m_evDate);
    erow->addWidget(m_evTag);
    evLay->addLayout(erow);
    auto *erow2 = new QHBoxLayout;
    m_addEvOwner = new QPushButton("+所有者");
    m_addEvCtrl = new QPushButton("+控制者");
    m_removeEv = new QPushButton("删除事件");
    erow2->addWidget(m_addEvOwner);
    erow2->addWidget(m_addEvCtrl);
    erow2->addWidget(m_removeEv);
    evLay->addLayout(erow2);
    v->addWidget(evBox);

    m_newState = new QPushButton("新建省份（含当前地块）");
    v->addWidget(m_newState);
    v->addStretch();

    // populate countries once
    for (const CountryDef &c : map->countries)
        m_country->addItem(QString("%1 — %2").arg(c.tag, c.name), c.tag);

    connect(m_apply, &QPushButton::clicked, this, &StateEditor::applyBase);
    connect(m_addTile, &QPushButton::clicked, this, &StateEditor::addCurrentTile);
    connect(m_removeTile, &QPushButton::clicked, this, &StateEditor::removeSelectedTiles);
    connect(m_splitTiles, &QPushButton::clicked, this, &StateEditor::splitSelectedTiles);
    connect(m_addEvOwner, &QPushButton::clicked, this, [this] { addEvent(false); });
    connect(m_addEvCtrl, &QPushButton::clicked, this, [this] { addEvent(true); });
    connect(m_removeEv, &QPushButton::clicked, this, &StateEditor::removeSelectedEvent);
    connect(m_newState, &QPushButton::clicked, this, &StateEditor::createNewState);
    connect(m_assignOwner, &QPushButton::clicked, this, [this] {
        const QString tag = m_country->currentData().toString().isEmpty()
                                ? m_country->currentText().left(3).toUpper()
                                : m_country->currentData().toString();
        if (tag.isEmpty() || m_stateId <= 0) return;
        m_map->setStateOwnerAt(m_stateId, tag, m_map->currentDate);
        emit mapEdited();
        refresh();
    });
    connect(m_assignCtrl, &QPushButton::clicked, this, [this] {
        const QString tag = m_country->currentData().toString().isEmpty()
                                ? m_country->currentText().left(3).toUpper()
                                : m_country->currentData().toString();
        if (tag.isEmpty() || m_stateId <= 0) return;
        m_map->setStateControllerAt(m_stateId, tag, m_map->currentDate);
        emit mapEdited();
        refresh();
    });
    connect(m_clearEvent, &QPushButton::clicked, this, [this] {
        if (m_stateId <= 0) return;
        m_map->removeStateEventAt(m_stateId, m_map->currentDate);
        emit mapEdited();
        refresh();
    });

    updateEnabled();
}

void StateEditor::setTile(int tileId)
{
    m_tile = tileId;
    if (m_map && m_tile >= 0) {
        const int sid = m_map->stateIdOf(m_tile);
        if (sid > 0) m_stateId = sid;
    }
    refresh();
}

void StateEditor::setStateId(int stateId)
{
    if (stateId > 0) m_stateId = stateId;
    refresh();
}

void StateEditor::updateEnabled()
{
    const bool has = (m_stateId > 0 && m_map->state(m_stateId));
    for (QWidget *w : {static_cast<QWidget *>(m_name), static_cast<QWidget *>(m_displayName),
                       static_cast<QWidget *>(m_category),
                       static_cast<QWidget *>(m_manpower), static_cast<QWidget *>(m_owner),
                       static_cast<QWidget *>(m_controller), static_cast<QWidget *>(m_cores),
                       static_cast<QWidget *>(m_supplies),
                       static_cast<QWidget *>(m_apply), static_cast<QWidget *>(m_country),
                       static_cast<QWidget *>(m_assignOwner), static_cast<QWidget *>(m_assignCtrl),
                       static_cast<QWidget *>(m_clearEvent), static_cast<QWidget *>(m_tiles),
                       static_cast<QWidget *>(m_addTile), static_cast<QWidget *>(m_removeTile),
                       static_cast<QWidget *>(m_splitTiles), static_cast<QWidget *>(m_events),
                       static_cast<QWidget *>(m_evDate), static_cast<QWidget *>(m_evTag),
                       static_cast<QWidget *>(m_addEvOwner), static_cast<QWidget *>(m_addEvCtrl),
                       static_cast<QWidget *>(m_removeEv)})
        w->setEnabled(has);
    for (QSpinBox *sp : m_resources)
        sp->setEnabled(has);
}

void StateEditor::refresh()
{
    if (!m_map) return;
    if (m_tile >= 0) {
        const int sid = m_map->stateIdOf(m_tile);
        if (sid > 0) m_stateId = sid;
    }
    StateDef *st = m_stateId > 0 ? m_map->state(m_stateId) : nullptr;
    if (m_country->count() != m_map->countries.size()) {
        QSignalBlocker b(m_country);
        m_country->clear();
        for (const CountryDef &c : m_map->countries)
            m_country->addItem(QString("%1 — %2").arg(c.tag, c.name), c.tag);
    }
    m_updating = true;

    if (!st) {
        m_title->setText("省份：未选择（在国家领土模式点击地块，或按“新建省份”）");
        m_info->setText(QString("日期：%1").arg(m_map->currentDate.toString("yyyy-MM-dd")));
        m_tiles->clear();
        m_events->clear();
        m_vpName->clear();
        m_vpName->setEnabled(false);
        m_updating = false;
        updateEnabled();
        return;
    }

    const QString owner = m_map->stateOwner(st->id);
    const QString ctrl = m_map->stateController(st->id);
    m_title->setText(QString("省份 %1 — %2").arg(st->id).arg(st->name));
    m_info->setText(QString("日期 %1\n所有者：%2\n控制者：%3\n基础：%4 / %5\n%6 个地块")
                        .arg(m_map->currentDate.toString("yyyy-MM-dd"))
                        .arg(owner.isEmpty() ? "（无）" : m_map->countryLabel(owner))
                        .arg(ctrl.isEmpty() ? "（无）" : m_map->countryLabel(ctrl))
                        .arg(st->owner.isEmpty() ? "（无）" : st->owner)
                        .arg(st->controller.isEmpty() ? "（无）" : st->controller)
                        .arg(st->provinces.size()));

    {
        QSignalBlocker b1(m_name), b2(m_displayName), b3(m_vpName), b4(m_category), b5(m_manpower),
            b6(m_supplies), b7(m_owner), b8(m_controller), b9(m_cores);
        m_name->setText(st->name);
        m_displayName->setText(m_map->stateDisplayName(m_stateId));
        const bool hasVp = st->victoryPoints.contains(m_tile);
        m_vpName->setEnabled(hasVp);
        m_vpName->setText(hasVp ? m_map->tileVictoryPointName(m_tile) : QString());
        if (m_category->findText(st->category) < 0) m_category->addItem(st->category);
        m_category->setCurrentText(st->category);
        m_manpower->setValue(st->manpower);
        m_supplies->setValue(st->localSupplies);
        for (auto it = m_resources.constBegin(); it != m_resources.constEnd(); ++it)
            it.value()->setValue(st->resources.value(it.key(), 0));
        m_owner->setText(st->owner);
        m_controller->setText(st->controller);
        m_cores->setText(st->cores.join(", "));
    }

    m_tiles->clear();
    for (int t : st->provinces) {
        const ProvinceDef *d = m_map->def(t);
        QString txt = QString("%1 — %2（%3 px）").arg(t).arg(d ? d->terrain : "?").arg(m_map->pixelCount(t));
        if (m_map->stateIdOf(t) != st->id) txt += " [他省]";
        auto *item = new QListWidgetItem(txt);
        item->setData(Qt::UserRole, t);
        m_tiles->addItem(item);
    }

    m_events->clear();
    for (int i = 0; i < st->events.size(); ++i) {
        const StateOwnerEvent &ev = st->events[i];
        QString txt = ev.date.toString("yyyy-MM-dd");
        if (!ev.owner.isEmpty()) txt += " → " + ev.owner;
        if (!ev.controller.isEmpty()) txt += "  控制:" + ev.controller;
        auto *item = new QListWidgetItem(txt);
        item->setData(Qt::UserRole, i);
        m_events->addItem(item);
    }

    if (!owner.isEmpty()) {
        const int idx = m_country->findData(owner);
        if (idx >= 0) m_country->setCurrentIndex(idx);
        else m_country->setEditText(owner);
    }

    m_updating = false;
    updateEnabled();
}

QVector<int> StateEditor::selectedTileIds() const
{
    QVector<int> v;
    for (auto *item : m_tiles->selectedItems()) v << item->data(Qt::UserRole).toInt();
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}

void StateEditor::applyBase()
{
    StateDef *st = m_stateId > 0 ? m_map->state(m_stateId) : nullptr;
    if (!st) return;
    const QString name = m_name->text().trimmed();
    if (name.isEmpty()) {
        QMessageBox::warning(this, "名称无效", "省份名称（本地化键）不能为空。");
        return;
    }
    const QString oldKey = st->name.isEmpty() ? QString("STATE_%1").arg(st->id) : st->name;
    st->name = name;
    const QString display = m_displayName->text().trimmed();
    QString locErr;
    if (!display.isEmpty() && display != m_map->localised(oldKey, oldKey))
        if (!m_map->setLocalisation(oldKey, display, &locErr))
            QMessageBox::warning(this, "名称写入失败", locErr);
    if (m_vpName->isEnabled() && m_tile > 0) {
        const QString vp = m_vpName->text().trimmed();
        const QString vpKey = QString("VICTORY_POINTS_%1").arg(m_tile);
        if (!vp.isEmpty() && vp != m_map->localised(vpKey, QString()))
            if (!m_map->setLocalisation(vpKey, vp, &locErr))
                QMessageBox::warning(this, "胜利点名称写入失败", locErr);
    }
    st->category = m_category->currentText().trimmed();
    st->manpower = m_manpower->value();
    if (!qFuzzyCompare(st->localSupplies + 1.0, m_supplies->value() + 1.0)) {
        st->localSupplies = m_supplies->value();
        st->suppliesDirty = true;
    }
    for (auto it = m_resources.constBegin(); it != m_resources.constEnd(); ++it) {
        const int v = it.value()->value();
        if (st->resources.value(it.key(), 0) != v) {
            if (v > 0) st->resources.insert(it.key(), v);
            else st->resources.remove(it.key());
            st->resourcesDirty = true;
        }
    }
    st->owner = m_owner->text().trimmed().toUpper();
    st->controller = m_controller->text().trimmed().toUpper();

    QStringList cores;
    for (const QString &c : m_cores->text().split(',', Qt::SkipEmptyParts)) {
        const QString t = c.trimmed().toUpper();
        if (!t.isEmpty() && !cores.contains(t)) cores << t;
    }
    cores.sort();
    QStringList old = st->cores;
    old.sort();
    if (cores != old) {
        st->cores = cores;
        st->coresDirty = true;
    }
    st->dirty = true;
    m_map->dirty = true;
    m_map->rebuildStateIndex();
    m_map->setCurrentDate(m_map->currentDate);
    emit mapEdited();
    refresh();
}

void StateEditor::addCurrentTile()
{
    if (m_stateId <= 0 || m_tile < 0) {
        QMessageBox::information(this, "没有地块", "请先在地图上选择地块。");
        return;
    }
    m_map->assignTilesToState(QVector<int>() << m_tile, m_stateId);
    emit mapEdited();
    refresh();
}

void StateEditor::removeSelectedTiles()
{
    StateDef *st = m_stateId > 0 ? m_map->state(m_stateId) : nullptr;
    if (!st) return;
    const QVector<int> tiles = selectedTileIds();
    if (tiles.isEmpty()) return;
    for (int t : tiles) st->provinces.removeAll(t);
    st->dirty = true;
    m_map->dirty = true;
    m_map->rebuildStateIndex();
    emit mapEdited();
    refresh();
}

void StateEditor::splitSelectedTiles()
{
    const QVector<int> tiles = selectedTileIds();
    if (m_stateId <= 0 || tiles.isEmpty()) {
        QMessageBox::information(this, "未选择地块", "请在上面的地块列表中选中要拆出的地块（可多选）。");
        return;
    }
    if (QMessageBox::question(this, "拆分省份",
                              QString("把选中的 %1 个地块拆分为新省份？").arg(tiles.size()))
        != QMessageBox::Yes)
        return;
    const int newId = m_map->createState(tiles);
    m_stateId = newId;
    emit mapEdited();
    emit stateSelected(newId);
    refresh();
}

void StateEditor::addEvent(bool controller)
{
    if (m_stateId <= 0) return;
    const QString tag = m_evTag->text().trimmed().toUpper();
    if (tag.isEmpty()) {
        QMessageBox::information(this, "缺少 TAG", "请填写国家 TAG（例如 GER）。");
        return;
    }
    const QDate d = m_evDate->date();
    if (controller) m_map->setStateControllerAt(m_stateId, tag, d);
    else m_map->setStateOwnerAt(m_stateId, tag, d);
    emit mapEdited();
    refresh();
}

void StateEditor::removeSelectedEvent()
{
    if (m_stateId <= 0) return;
    auto *item = m_events->currentItem();
    if (!item) return;
    StateDef *st = m_map->state(m_stateId);
    if (!st) return;
    const int idx = item->data(Qt::UserRole).toInt();
    if (idx < 0 || idx >= st->events.size()) return;
    m_map->removeStateEventAt(m_stateId, st->events[idx].date);
    emit mapEdited();
    refresh();
}

void StateEditor::createNewState()
{
    QVector<int> tiles;
    if (m_tile > 0) tiles << m_tile;
    const int id = m_map->createState(tiles);
    m_stateId = id;
    emit mapEdited();
    emit stateSelected(id);
    refresh();
}
