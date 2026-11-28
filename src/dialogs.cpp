#include "dialogs.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSortFilterProxyModel>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTableWidget>
#include <QHeaderView>
#include <QTableView>
#include <QItemSelectionModel>
#include <QVBoxLayout>
#include <algorithm>

static QIcon swatch(uint32_t c, int size = 16)
{
    QPixmap pm(size, size);
    pm.fill(QColor(MapData::red(c), MapData::green(c), MapData::blue(c)));
    return QIcon(pm);
}

class IdNameDialog : public QDialog
{
public:
    IdNameDialog(QWidget *parent, const QString &title, const QString &idLabel, int defaultId,
                 const QString &nameLabel, const QString &defaultName)
        : QDialog(parent)
    {
        setWindowTitle(title);
        setMinimumWidth(340);
        auto *form = new QFormLayout;
        m_id = new QSpinBox;
        m_id->setRange(1, 999999);
        m_id->setValue(defaultId > 0 ? defaultId : 1);
        form->addRow(idLabel, m_id);
        m_name = new QLineEdit(defaultName);
        m_name->selectAll();
        form->addRow(nameLabel, m_name);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(buttons, &QDialogButtonBox::accepted, this, &IdNameDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        auto *v = new QVBoxLayout(this);
        v->addLayout(form);
        v->addWidget(buttons);
        m_name->setFocus();
    }
    int id() const { return m_id->value(); }
    QString name() const { return m_name->text().trimmed(); }
    void accept() override
    {
        if (name().isEmpty()) {
            QMessageBox::warning(this, "名称无效", "名称不能为空。");
            return;
        }
        QDialog::accept();
    }

private:
    QSpinBox *m_id = nullptr;
    QLineEdit *m_name = nullptr;
};

bool askIdAndName(QWidget *parent, const QString &title, const QString &idLabel, int defaultId,
                  const QString &nameLabel, const QString &defaultName, int *id, QString *name)
{
    IdNameDialog dlg(parent, title, idLabel, defaultId, nameLabel, defaultName);
    if (dlg.exec() != QDialog::Accepted) return false;
    if (id) *id = dlg.id();
    if (name) *name = dlg.name();
    return true;
}

// ===========================================================================
// ProvincePropertiesDialog
// ===========================================================================
ProvincePropertiesDialog::ProvincePropertiesDialog(MapData *map, int id, QWidget *parent)
    : QDialog(parent), m_map(map), m_id(id)
{
    const ProvinceDef *d = map->def(id);
    setWindowTitle(QString("地块属性 — %1").arg(id));
    setMinimumWidth(420);

    auto *form = new QFormLayout;
    auto *idLabel = new QLabel(QString("<b>%1</b>").arg(id));
    form->addRow("地块 ID", idLabel);

    m_r = new QSpinBox;
    m_g = new QSpinBox;
    m_b = new QSpinBox;
    for (QSpinBox *s : {m_r, m_g, m_b}) {
        s->setRange(0, 255);
        s->setFixedWidth(64);
    }
    auto *colorRow = new QHBoxLayout;
    colorRow->addWidget(new QLabel("R"));
    colorRow->addWidget(m_r);
    colorRow->addWidget(new QLabel("G"));
    colorRow->addWidget(m_g);
    colorRow->addWidget(new QLabel("B"));
    colorRow->addWidget(m_b);
    auto *pick = new QPushButton("调色板…");
    auto *unused = new QPushButton("选未占用颜色");
    colorRow->addWidget(pick);
    colorRow->addWidget(unused);
    colorRow->addStretch();
    auto *colorWidget = new QWidget;
    colorWidget->setLayout(colorRow);
    form->addRow("BMP 颜色", colorWidget);

    m_kind = new QComboBox;
    m_kind->addItem("陆地 (land)", "land");
    m_kind->addItem("海洋 (sea)", "sea");
    m_kind->addItem("湖泊 (lake)", "lake");
    form->addRow("类型", m_kind);

    m_coastal = new QCheckBox("沿海地块");
    form->addRow("", m_coastal);

    m_terrain = new QComboBox;
    QStringList terrains = map->categories.keys();
    std::sort(terrains.begin(), terrains.end());
    for (const QString &t : terrains) m_terrain->addItem(t);
    m_terrain->setEditable(true);
    form->addRow("地形", m_terrain);

    m_continent = new QComboBox;
    m_continent->setEditable(true);
    for (int i = 0; i < map->continents.size(); ++i)
        m_continent->addItem(QString("%1 · %2").arg(i).arg(map->continents[i]), i);
    form->addRow("大陆", m_continent);

    m_count = new QLabel;
    form->addRow("像素数", m_count);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(pick, &QPushButton::clicked, this, &ProvincePropertiesDialog::pickColor);
    connect(unused, &QPushButton::clicked, this, &ProvincePropertiesDialog::useUnusedColor);

    auto *lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(buttons);

    if (d) {
        setColor(d->color);
        m_kind->setCurrentIndex(d->lake ? 2 : (d->sea ? 1 : 0));
        m_coastal->setChecked(d->coastal);
        int ti = m_terrain->findText(d->terrain);
        if (ti < 0) m_terrain->addItem(d->terrain);
        m_terrain->setCurrentText(d->terrain);
        bool ok = false;
        int ci = d->continent.toInt(&ok);
        int idx = ok ? m_continent->findData(ci) : -1;
        if (idx >= 0) m_continent->setCurrentIndex(idx);
        else m_continent->setEditText(d->continent);
    }
    updateCount();
}

void ProvincePropertiesDialog::setColor(uint32_t c)
{
    m_r->setValue(MapData::red(c));
    m_g->setValue(MapData::green(c));
    m_b->setValue(MapData::blue(c));
}

uint32_t ProvincePropertiesDialog::color() const
{
    return MapData::rgb(m_r->value(), m_g->value(), m_b->value());
}

void ProvincePropertiesDialog::updateCount()
{
    m_count->setText(QString("%1 像素").arg(m_map->pixelCount(m_id)));
}

void ProvincePropertiesDialog::pickColor()
{
    QColor c(MapData::red(color()), MapData::green(color()), MapData::blue(color()));
    c = QColorDialog::getColor(c, this, "选择地块颜色");
    if (c.isValid()) setColor(MapData::rgb(c.red(), c.green(), c.blue()));
}

void ProvincePropertiesDialog::useUnusedColor()
{
    setColor(uint32_t(m_map->findUnusedColor()));
}

void ProvincePropertiesDialog::accept()
{
    const uint32_t c = color();
    for (auto it = m_map->defs.constBegin(); it != m_map->defs.constEnd(); ++it) {
        if (it.key() != m_id && it.value().color == c) {
            QMessageBox::warning(this, "颜色冲突",
                                 QString("颜色 #%1 已被地块 %2 使用。\n每个地块的颜色必须是唯一的。")
                                     .arg(c, 6, 16, QChar('0')).arg(it.key()));
            return;
        }
    }
    ProvinceDef *d = m_map->def(m_id);
    if (!d) return;
    d->color = c;
    const QString kind = m_kind->currentData().toString();
    d->sea = (kind == "sea");
    d->lake = (kind == "lake");
    d->coastal = m_coastal->isChecked();
    d->terrain = m_terrain->currentText().trimmed();
    if (d->terrain.isEmpty()) d->terrain = "plains";
    QString cont = m_continent->currentData().isValid()
                       ? QString::number(m_continent->currentData().toInt())
                       : m_continent->currentText().trimmed();
    if (cont.isEmpty()) cont = "0";
    d->continent = cont;
    m_map->rebuildColorIndex();
    m_map->dirty = true;
    emit provinceChanged(m_id);
    QDialog::accept();
}

// ===========================================================================
// ProvinceTableModel
// ===========================================================================
ProvinceTableModel::ProvinceTableModel(MapData *map, QObject *parent)
    : QAbstractTableModel(parent), m_map(map)
{
    refresh();
}

void ProvinceTableModel::refresh()
{
    beginResetModel();
    m_ids = m_map ? m_map->ids() : QVector<int>();
    endResetModel();
}

int ProvinceTableModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_ids.size();
}

int ProvinceTableModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColCount;
}

int ProvinceTableModel::idAt(int row) const
{
    return (row >= 0 && row < m_ids.size()) ? m_ids[row] : -1;
}

QVariant ProvinceTableModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_ids.size()) return QVariant();
    const int id = m_ids[index.row()];
    const ProvinceDef *d = m_map->def(id);
    if (!d) return QVariant();

    if (role == Qt::TextAlignmentRole && (index.column() == ColId || index.column() == ColPixels))
        return int(Qt::AlignRight | Qt::AlignVCenter);
    if (role == Qt::DecorationRole && index.column() == ColColor) return swatch(d->color);
    if (role == Qt::BackgroundRole && index.column() == ColColor)
        return QColor(MapData::red(d->color), MapData::green(d->color), MapData::blue(d->color));
    if (role != Qt::DisplayRole) return QVariant();

    switch (index.column()) {
    case ColId: return id;
    case ColColor: return QString("#%1").arg(d->color, 6, 16, QChar('0'));
    case ColKind: return d->lake ? "湖泊" : (d->sea ? "海洋" : "陆地");
    case ColTerrain: return d->terrain;
    case ColContinent: {
        bool ok = false;
        int ci = d->continent.toInt(&ok);
        if (ok && ci >= 0 && ci < m_map->continents.size())
            return QString("%1 (%2)").arg(ci).arg(m_map->continents[ci]);
        return d->continent;
    }
    case ColCoastal: return d->coastal ? "是" : "否";
    case ColPixels: return m_map->pixelCount(id);
    default: return QVariant();
    }
}

QVariant ProvinceTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return QVariant();
    switch (section) {
    case ColId: return "ID";
    case ColColor: return "颜色";
    case ColKind: return "类型";
    case ColTerrain: return "地形";
    case ColContinent: return "大陆";
    case ColCoastal: return "沿海";
    case ColPixels: return "像素";
    default: return QVariant();
    }
}

// ===========================================================================
// ProvinceFilterProxy
// ===========================================================================
ProvinceFilterProxy::ProvinceFilterProxy(QObject *parent) : QSortFilterProxyModel(parent)
{
    setFilterCaseSensitivity(Qt::CaseInsensitive);
    setFilterKeyColumn(-1);
    setSortCaseSensitivity(Qt::CaseInsensitive);
}

void ProvinceFilterProxy::setUsedOnly(bool on)
{
    m_usedOnly = on;
    invalidateFilter();
}

bool ProvinceFilterProxy::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    if (m_usedOnly) {
        const QModelIndex idx = sourceModel()->index(row, ProvinceTableModel::ColPixels, parent);
        if (idx.data().toInt() == 0) return false;
    }
    return QSortFilterProxyModel::filterAcceptsRow(row, parent);
}

bool ProvinceFilterProxy::lessThan(const QModelIndex &a, const QModelIndex &b) const
{
    if (a.column() == ProvinceTableModel::ColId || a.column() == ProvinceTableModel::ColPixels) {
        return a.data().toInt() < b.data().toInt();
    }
    return QSortFilterProxyModel::lessThan(a, b);
}

// ===========================================================================
// ProvinceManagerDialog
// ===========================================================================
ProvinceManagerDialog::ProvinceManagerDialog(MapData *map, int preselectId, QWidget *parent)
    : QDialog(parent), m_map(map)
{
    setWindowTitle("地块管理");
    resize(820, 600);

    m_model = new ProvinceTableModel(map, this);
    m_proxy = new ProvinceFilterProxy(this);
    m_proxy->setSourceModel(m_model);

    m_table = new QTableView;
    m_table->setModel(m_proxy);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(ProvinceTableModel::ColId, Qt::AscendingOrder);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(ProvinceTableModel::ColId, 60);
    m_table->setColumnWidth(ProvinceTableModel::ColColor, 90);
    m_table->setColumnWidth(ProvinceTableModel::ColKind, 60);
    m_table->setColumnWidth(ProvinceTableModel::ColTerrain, 110);
    m_table->setColumnWidth(ProvinceTableModel::ColContinent, 140);
    m_table->setColumnWidth(ProvinceTableModel::ColCoastal, 50);
    m_table->setColumnWidth(ProvinceTableModel::ColPixels, 80);

    m_filter = new QLineEdit;
    m_filter->setPlaceholderText("筛选：输入 ID、地形或大陆…");
    m_usedOnly = new QCheckBox("只显示已使用");
    m_summary = new QLabel;

    auto *top = new QHBoxLayout;
    top->addWidget(new QLabel("搜索"));
    top->addWidget(m_filter, 1);
    top->addWidget(m_usedOnly);

    auto *locateBtn = new QPushButton("在地图上定位");
    auto *editBtn = new QPushButton("编辑属性…");
    auto *newBtn = new QPushButton("新建地块");
    auto *delBtn = new QPushButton("删除/合并…");
    auto *closeBtn = new QPushButton("关闭");
    // provinces.bmp is read-only in this editor: hide tile editing actions.
    editBtn->setEnabled(false);
    newBtn->setEnabled(false);
    delBtn->setEnabled(false);
    editBtn->setToolTip("provinces.bmp 为只读");
    newBtn->setToolTip("provinces.bmp 为只读");
    delBtn->setToolTip("provinces.bmp 为只读");

    auto *btns = new QHBoxLayout;
    btns->addWidget(locateBtn);
    btns->addWidget(editBtn);
    btns->addWidget(newBtn);
    btns->addWidget(delBtn);
    btns->addStretch();
    btns->addWidget(closeBtn);

    auto *lay = new QVBoxLayout(this);
    lay->addLayout(top);
    lay->addWidget(m_table, 1);
    lay->addWidget(m_summary);
    lay->addLayout(btns);

    connect(m_filter, &QLineEdit::textChanged, this, [this](const QString &s) {
        m_proxy->setFilterFixedString(s);
    });
    connect(m_usedOnly, &QCheckBox::toggled, this, [this](bool on) { m_proxy->setUsedOnly(on); });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(locateBtn, &QPushButton::clicked, this, [this] {
        const int id = currentId();
        if (id >= 0) emit locate(id);
    });
    connect(editBtn, &QPushButton::clicked, this, &ProvinceManagerDialog::editCurrent);
    connect(newBtn, &QPushButton::clicked, this, &ProvinceManagerDialog::newProvince);
    connect(delBtn, &QPushButton::clicked, this, &ProvinceManagerDialog::deleteCurrent);
    connect(m_table->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex &cur, const QModelIndex &) {
                if (cur.isValid()) {
                    const int id = m_proxy->mapToSource(cur).data().toInt();
                    emit selectionChanged(id);
                }
            });

    reload();
    if (preselectId >= 0) {
        for (int r = 0; r < m_proxy->rowCount(); ++r) {
            if (m_proxy->index(r, 0).data().toInt() == preselectId) {
                m_table->selectRow(r);
                m_table->scrollTo(m_proxy->index(r, 0));
                break;
            }
        }
    }
}

void ProvinceManagerDialog::reload()
{
    m_model->refresh();
    int used = 0;
    for (int id : m_map->ids())
        if (m_map->pixelCount(id) > 0) ++used;
    m_summary->setText(QString("共 %1 个地块定义，其中 %2 个在地图上占像素，总计 %3 像素。")
                           .arg(m_map->defs.size())
                           .arg(used)
                           .arg(m_map->width * m_map->height));
}

int ProvinceManagerDialog::currentId() const
{
    const QModelIndex idx = m_table->currentIndex();
    if (!idx.isValid()) return -1;
    return m_proxy->mapToSource(idx).data().toInt();
}

void ProvinceManagerDialog::editCurrent()
{
    const int id = currentId();
    if (id < 0) return;
    ProvincePropertiesDialog dlg(m_map, id, this);
    connect(&dlg, &ProvincePropertiesDialog::provinceChanged, this, [this](int pid) {
        reload();
        emit provinceChanged(pid);
    });
    dlg.exec();
}

void ProvinceManagerDialog::newProvince()
{
    const int id = m_map->createProvince();
    reload();
    emit provinceChanged(id);
    ProvincePropertiesDialog dlg(m_map, id, this);
    connect(&dlg, &ProvincePropertiesDialog::provinceChanged, this, [this](int pid) {
        reload();
        emit provinceChanged(pid);
    });
    if (dlg.exec() == QDialog::Accepted) {
        emit locate(id);
        emit selectionChanged(id);
    }
}

void ProvinceManagerDialog::deleteCurrent()
{
    const int id = currentId();
    if (id < 0) return;
    DeleteProvinceDialog dlg(m_map, id, this);
    if (dlg.exec() != QDialog::Accepted) return;
    m_map->deleteProvince(id, dlg.mergeTarget());
    reload();
    emit provinceChanged(-1);
}

// ===========================================================================
// ValidationDialog
// ===========================================================================
ValidationDialog::ValidationDialog(MapData *map, QWidget *parent)
    : QDialog(parent), m_map(map)
{
    setWindowTitle("地图校验");
    resize(760, 520);
    m_issues = map->validate();

    m_table = new QTableView;
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->verticalHeader()->setVisible(false);
    m_table->setAlternatingRowColors(true);

    auto *model = new QStandardItemModel(m_issues.size(), 3, this);
    model->setHorizontalHeaderLabels({"级别", "地块", "说明"});
    for (int i = 0; i < m_issues.size(); ++i) {
        const ValidationIssue &is = m_issues[i];
        auto *sev = new QStandardItem(is.severity);
        if (is.severity == "错误") sev->setForeground(QBrush(QColor(200, 40, 40)));
        else if (is.severity == "警告") sev->setForeground(QBrush(QColor(190, 120, 0)));
        auto *prov = new QStandardItem(is.province >= 0 ? QString::number(is.province) : QString("-"));
        auto *txt = new QStandardItem(is.text);
        txt->setToolTip(is.text);
        model->setItem(i, 0, sev);
        model->setItem(i, 1, prov);
        model->setItem(i, 2, txt);
    }
    m_table->setModel(model);
    m_table->setColumnWidth(0, 70);
    m_table->setColumnWidth(1, 70);
    m_table->horizontalHeader()->setStretchLastSection(true);

    int errs = 0, warns = 0;
    for (const ValidationIssue &i : m_issues) {
        if (i.severity == "错误") ++errs;
        else if (i.severity == "警告") ++warns;
    }
    m_summary = new QLabel(QString("校验完成：%1 个错误，%2 个警告，%3 条记录。")
                               .arg(errs).arg(warns).arg(m_issues.size()));

    auto *locateBtn = new QPushButton("在视图中定位");
    auto *closeBtn = new QPushButton("关闭");
    auto *btns = new QHBoxLayout;
    btns->addStretch();
    btns->addWidget(locateBtn);
    btns->addWidget(closeBtn);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(m_summary);
    lay->addWidget(m_table, 1);
    lay->addLayout(btns);

    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(locateBtn, &QPushButton::clicked, this, [this] {
        const QModelIndex cur = m_table->currentIndex();
        if (!cur.isValid()) return;
        const int prov = m_issues[cur.row()].province;
        if (prov >= 0) emit locate(prov);
    });
    connect(m_table, &QTableView::doubleClicked, this, [this](const QModelIndex &idx) {
        const int prov = m_issues[idx.row()].province;
        if (prov >= 0) emit locate(prov);
    });
}

// ===========================================================================
// TerrainPaletteDialog
// ===========================================================================
TerrainPaletteDialog::TerrainPaletteDialog(MapData *map, QWidget *parent)
    : QDialog(parent), m_map(map)
{
    setWindowTitle("地形调色板");
    resize(460, 520);
    m_list = new QListWidget;
    for (const TerrainEntry &e : map->terrainEntries) {
        const TerrainCategory cat = map->categories.value(e.type);
        const uint32_t c = cat.name.isEmpty() ? 0x808080 : cat.color;
        auto *item = new QListWidgetItem(swatch(c, 18),
                                         QString("%1  →  %2    (索引 %3)").arg(e.name, e.type).arg(e.colorIndex));
        item->setData(Qt::UserRole, e.colorIndex);
        if (e.permSnow) item->setText(item->text() + "  ❄");
        if (e.spawnCity) item->setText(item->text() + "  🏙");
        m_list->addItem(item);
    }
    if (m_list->count() > 0) m_list->setCurrentRow(0);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *hint = new QLabel("地形 BMP 使用索引写入；索引含义来自游戏 common/terrain/00_terrain.txt。");
    hint->setWordWrap(true);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(hint);
    lay->addWidget(m_list, 1);
    lay->addWidget(buttons);
}

int TerrainPaletteDialog::selectedIndex() const
{
    return m_selected;
}

void TerrainPaletteDialog::accept()
{
    auto *item = m_list->currentItem();
    if (!item) return;
    m_selected = item->data(Qt::UserRole).toInt();
    QDialog::accept();
}


// ===========================================================================
// StateManagerDialog  (省份 = history/states)
// ===========================================================================
StateManagerDialog::StateManagerDialog(MapData *map, int currentTile, QWidget *parent)
    : QDialog(parent), m_map(map), m_currentTile(currentTile)
{
    setWindowTitle("省份管理（history/states）");
    resize(880, 600);

    m_table = new QTableWidget;
    m_table->setColumnCount(7);
    m_table->setHorizontalHeaderLabels({"ID", "名称", "类别", "人力", "当前所有者", "基础所有者", "地块数"});
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSortingEnabled(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(0, 70);
    m_table->setColumnWidth(1, 220);
    m_table->setColumnWidth(2, 110);
    m_table->setColumnWidth(3, 110);
    m_table->setColumnWidth(4, 90);
    m_table->setColumnWidth(5, 90);

    m_filter = new QLineEdit;
    m_filter->setPlaceholderText("筛选：名称 / ID / 所有者 / 类别…");
    m_summary = new QLabel;

    auto *top = new QHBoxLayout;
    top->addWidget(new QLabel("搜索"));
    top->addWidget(m_filter, 1);

    auto *locateBtn = new QPushButton("定位");
    auto *editBtn = new QPushButton("编辑省份…");
    auto *newBtn = new QPushButton("新建省份");
    auto *delBtn = new QPushButton("删除省份…");
    auto *closeBtn = new QPushButton("关闭");
    auto *btns = new QHBoxLayout;
    btns->addWidget(locateBtn);
    btns->addWidget(editBtn);
    btns->addWidget(newBtn);
    btns->addWidget(delBtn);
    btns->addStretch();
    btns->addWidget(closeBtn);

    auto *lay = new QVBoxLayout(this);
    lay->addLayout(top);
    lay->addWidget(m_table, 1);
    lay->addWidget(m_summary);
    lay->addLayout(btns);

    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(locateBtn, &QPushButton::clicked, this, [this] {
        const int id = currentStateId();
        if (id > 0) emit locate(id);
    });
    connect(editBtn, &QPushButton::clicked, this, &StateManagerDialog::editCurrent);
    connect(newBtn, &QPushButton::clicked, this, &StateManagerDialog::newState);
    connect(delBtn, &QPushButton::clicked, this, &StateManagerDialog::deleteCurrent);
    connect(m_table, &QTableWidget::doubleClicked, this, [this](const QModelIndex &) { editCurrent(); });
    connect(m_filter, &QLineEdit::textChanged, this, [this](const QString &s) {
        for (int r = 0; r < m_table->rowCount(); ++r) {
            bool show = s.isEmpty();
            for (int c = 0; c < m_table->columnCount() && !show; ++c)
                if (m_table->item(r, c) && m_table->item(r, c)->text().contains(s, Qt::CaseInsensitive))
                    show = true;
            m_table->setRowHidden(r, !show);
        }
    });

    reload();
}

void StateManagerDialog::reload()
{
    m_table->setRowCount(0);
    m_table->setRowCount(m_map->states.size());
    int used = 0;
    for (int i = 0; i < m_map->states.size(); ++i) {
        const StateDef &st = m_map->states[i];
        const int n = m_map->stateTileCount(st.id);
        if (n > 0) ++used;
        auto *idItem = new QTableWidgetItem;
        idItem->setData(Qt::DisplayRole, st.id);
        idItem->setData(Qt::UserRole, st.id);
        m_table->setItem(i, 0, idItem);
        m_table->setItem(i, 1, new QTableWidgetItem(st.name));
        m_table->setItem(i, 2, new QTableWidgetItem(st.category));
        auto *mp = new QTableWidgetItem;
        mp->setData(Qt::DisplayRole, st.manpower);
        m_table->setItem(i, 3, mp);
        m_table->setItem(i, 4, new QTableWidgetItem(m_map->stateOwner(st.id)));
        m_table->setItem(i, 5, new QTableWidgetItem(st.owner));
        auto *pc = new QTableWidgetItem;
        pc->setData(Qt::DisplayRole, st.provinces.size());
        m_table->setItem(i, 6, pc);
    }
    m_summary->setText(QString("共 %1 个省份，%2 个拥有地块。日期 %3。省份数据来自 %4")
                           .arg(m_map->states.size()).arg(used)
                           .arg(m_map->currentDate.toString("yyyy-MM-dd"))
                           .arg(m_map->statesDir.isEmpty() ? QString("（未找到）") : m_map->statesDir));
}

int StateManagerDialog::currentStateId() const
{
    const int r = m_table->currentRow();
    if (r < 0) return -1;
    auto *it = m_table->item(r, 0);
    return it ? it->data(Qt::UserRole).toInt() : -1;
}

void StateManagerDialog::editCurrent()
{
    const int id = currentStateId();
    if (id <= 0) return;
    emit editRequested(id);
    accept();
}

void StateManagerDialog::newState()
{
    QVector<int> tiles;
    if (m_currentTile > 0) tiles << m_currentTile;
    if (tiles.isEmpty()) {
        QMessageBox::information(this, "无法新建", "请先选择一个陆地地块。");
        return;
    }
    int id = m_map->nextStateId();
    QString name = "新省份";
    if (!askIdAndName(this, "新建省份", "省份 ID：", id, "省份名称：", name, &id, &name))
        return;
    if (m_map->state(id)) {
        QMessageBox::warning(this, "省份已存在", QString("省份 ID %1 已存在。").arg(id));
        return;
    }
    const QString key = QString("STATE_%1").arg(id);
    const int created = m_map->createState(tiles, key, id);
    if (created <= 0) {
        QMessageBox::information(this, "无法新建", "请先选择一个陆地地块；海洋地块不能新建省份。");
        return;
    }
    m_map->setLocalisation(key, name);
    id = created;
    reload();
    for (int r = 0; r < m_table->rowCount(); ++r)
        if (m_table->item(r, 0)->data(Qt::UserRole).toInt() == id) {
            m_table->selectRow(r);
            m_table->scrollToItem(m_table->item(r, 0));
            break;
        }
    emit stateChanged(id);
    emit editRequested(id);
    accept();
}

void StateManagerDialog::deleteCurrent()
{
    const int id = currentStateId();
    if (id <= 0) return;
    const StateDef *st = m_map->state(id);
    const auto ret = QMessageBox::question(this, "删除省份",
                                          QString("确定删除省份 %1（%2）吗？\n它包含的 %3 个地块会被释放（不会删除地块本身）。")
                                              .arg(id)
                                              .arg(st ? st->name : QString())
                                              .arg(st ? st->provinces.size() : 0));
    if (ret != QMessageBox::Yes) return;
    QString err;
    if (!m_map->deleteState(id, &err)) {
        QMessageBox::critical(this, "删除失败", err);
        return;
    }
    reload();
    emit stateChanged(-1);
}

// ===========================================================================
// StatePropertiesDialog
// ===========================================================================
StatePropertiesDialog::StatePropertiesDialog(MapData *map, int stateId, int currentTile, QWidget *parent)
    : QDialog(parent), m_map(map), m_stateId(stateId), m_currentTile(currentTile)
{
    const StateDef *st = map->state(stateId);
    setWindowTitle(QString("省份属性 — %1").arg(stateId));
    setMinimumWidth(560);

    auto *form = new QFormLayout;
    form->addRow("省份 ID", new QLabel(QString("<b>%1</b>").arg(stateId)));
    m_name = new QLineEdit(st ? st->name : QString());
    form->addRow("名称（本地化键）", m_name);
    m_category = new QComboBox;
    m_category->setEditable(true);
    const QStringList cats = {"wasteland", "enclave", "tiny_island", "pastoral", "small_island",
                              "rural", "town", "large_town", "city", "large_city", "metropolis",
                              "megalopolis"};
    for (const QString &c : cats) m_category->addItem(c);
    if (st && !st->category.isEmpty() && m_category->findText(st->category) < 0)
        m_category->addItem(st->category);
    m_category->setCurrentText(st ? st->category : QString("rural"));
    form->addRow("类别", m_category);
    m_manpower = new QSpinBox;
    m_manpower->setRange(0, 100000000);
    m_manpower->setSingleStep(10000);
    m_manpower->setValue(st ? st->manpower : 1000000);
    form->addRow("人力", m_manpower);
    m_owner = new QLineEdit(st ? st->owner : QString());
    m_owner->setPlaceholderText("例如 GER（基础所有者，留空表示无主）");
    form->addRow("基础所有者 TAG", m_owner);
    m_controller = new QLineEdit(st ? st->controller : QString());
    m_controller->setPlaceholderText("留空表示由所有者控制");
    form->addRow("基础控制者 TAG", m_controller);
    m_coresEdit = new QLineEdit(st ? st->cores.join(", ") : QString());
    m_coresEdit->setPlaceholderText("逗号分隔，例如 GER, POL");
    form->addRow("核心 TAG", m_coresEdit);
    m_coreList = st ? st->cores : QStringList();

    m_tiles = new QListWidget;
    m_tiles->setMinimumHeight(200);
    m_tiles->setSelectionMode(QAbstractItemView::ExtendedSelection);
    if (st) m_provList = st->provinces;

    auto *addBtn = new QPushButton("加入当前地块");
    auto *rmBtn = new QPushButton("移除选中地块");
    auto *gotoBtn = new QPushButton("定位选中地块");
    auto *splitBtn = new QPushButton("拆分选中地块为新省份");
    auto *tileBtns = new QHBoxLayout;
    tileBtns->addWidget(addBtn);
    tileBtns->addWidget(rmBtn);
    tileBtns->addWidget(gotoBtn);
    tileBtns->addWidget(splitBtn);
    tileBtns->addStretch();

    m_info = new QLabel;
    m_info->setWordWrap(true);
    m_info->setText(QString("文件：%1").arg(st ? st->file : QString()));
    refreshTiles();

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(addBtn, &QPushButton::clicked, this, [this] {
        if (m_currentTile <= 0) {
            QMessageBox::information(this, "没有选中地块", "请先在主视图中用“选择”工具点选一个地块。");
            return;
        }
        if (!m_provList.contains(m_currentTile)) {
            m_provList << m_currentTile;
            std::sort(m_provList.begin(), m_provList.end());
        }
        refreshTiles();
    });
    connect(rmBtn, &QPushButton::clicked, this, [this] {
        auto *item = m_tiles->currentItem();
        if (!item) return;
        const int t = item->data(Qt::UserRole).toInt();
        m_provList.removeAll(t);
        refreshTiles();
    });
    connect(gotoBtn, &QPushButton::clicked, this, [this] {
        auto *item = m_tiles->currentItem();
        if (item) emit locateTile(item->data(Qt::UserRole).toInt());
    });
    connect(splitBtn, &QPushButton::clicked, this, [this] {
        QVector<int> tiles;
        for (auto *item : m_tiles->selectedItems()) tiles << item->data(Qt::UserRole).toInt();
        std::sort(tiles.begin(), tiles.end());
        tiles.erase(std::unique(tiles.begin(), tiles.end()), tiles.end());
        if (tiles.isEmpty()) {
            QMessageBox::information(this, "未选择地块", "请在列表中选中要拆出的地块（可按住 Ctrl 多选）。");
            return;
        }
        if (QMessageBox::question(this, "拆分省份",
                                 QString("把选中的 %1 个地块从本省份拆出，建立新省份？").arg(tiles.size()))
            != QMessageBox::Yes)
            return;
        int newId = m_map->nextStateId();
        QString newName = "新省份";
        if (!askIdAndName(this, "拆分省份", "新省份 ID：", newId, "省份名称：", newName,
                          &newId, &newName))
            return;
        if (m_map->state(newId)) {
            QMessageBox::warning(this, "省份已存在", QString("省份 ID %1 已存在。").arg(newId));
            return;
        }
        const QString key = QString("STATE_%1").arg(newId);
        const int created = m_map->createState(tiles, key, newId);
        if (created <= 0) {
            QMessageBox::information(this, "拆分失败", "选中的地块包含海洋或无效地块。");
            return;
        }
        m_map->setLocalisation(key, newName);
        newId = created;
        for (int t : tiles) m_provList.removeAll(t);
        refreshTiles();
        emit stateChanged(newId);
        QMessageBox::information(this, "已拆分",
                                 QString("已创建新省份 %1，包含 %2 个地块。\n请关闭本对话框后在“省份”菜单中编辑它。")
                                     .arg(newId).arg(tiles.size()));
    });

    auto *tileBox = new QGroupBox(QString("包含的地块（%1）").arg(m_provList.size()));
    auto *tileLay = new QVBoxLayout(tileBox);
    tileLay->addWidget(m_tiles);
    tileLay->addLayout(tileBtns);

    auto *evBox = new QGroupBox("历史事件（history 内的日期块）");
    auto *evLay = new QVBoxLayout(evBox);
    m_events = new QListWidget;
    m_events->setMinimumHeight(110);
    m_evList = st ? st->events : QVector<StateOwnerEvent>();
    refreshEvents();
    evLay->addWidget(m_events);
    auto *evRow = new QHBoxLayout;
    m_evDate = new QDateEdit(m_map->currentDate);
    m_evDate->setCalendarPopup(true);
    m_evDate->setDisplayFormat("yyyy-MM-dd");
    m_evDate->setDateRange(QDate(1936, 1, 1), QDate(1948, 12, 31));
    m_evTag = new QLineEdit;
    m_evTag->setPlaceholderText("TAG");
    m_evTag->setMaximumWidth(70);
    evRow->addWidget(m_evDate);
    evRow->addWidget(m_evTag);
    evLay->addLayout(evRow);
    auto *evBtnRow = new QHBoxLayout;
    auto *addOwnerBtn = new QPushButton("添加/更新所有者");
    auto *addCtrlBtn = new QPushButton("添加/更新控制者");
    auto *rmEvBtn = new QPushButton("删除选中事件");
    evBtnRow->addWidget(addOwnerBtn);
    evBtnRow->addWidget(addCtrlBtn);
    evBtnRow->addWidget(rmEvBtn);
    evBtnRow->addStretch();
    evLay->addLayout(evBtnRow);

    auto addEvent = [this](bool controller) {
        const QString tag = m_evTag->text().trimmed().toUpper();
        if (tag.isEmpty()) {
            QMessageBox::information(this, "缺少 TAG", "请填写国家 TAG（例如 GER）。");
            return;
        }
        const QDate d = m_evDate->date();
        bool found = false;
        for (StateOwnerEvent &ev : m_evList) {
            if (ev.date != d) continue;
            if (controller) ev.controller = tag;
            else ev.owner = tag;
            found = true;
            break;
        }
        if (!found) {
            StateOwnerEvent ev;
            ev.date = d;
            if (controller) ev.controller = tag;
            else ev.owner = tag;
            m_evList << ev;
        }
        std::sort(m_evList.begin(), m_evList.end(), [](const StateOwnerEvent &a, const StateOwnerEvent &b) {
            return a.date < b.date;
        });
        refreshEvents();
    };
    connect(addOwnerBtn, &QPushButton::clicked, this, [addEvent] { addEvent(false); });
    connect(addCtrlBtn, &QPushButton::clicked, this, [addEvent] { addEvent(true); });
    connect(rmEvBtn, &QPushButton::clicked, this, [this] {
        auto *item = m_events->currentItem();
        if (!item) return;
        const int idx = item->data(Qt::UserRole).toInt();
        if (idx >= 0 && idx < m_evList.size()) m_evList.remove(idx);
        refreshEvents();
    });

    auto *lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(tileBox, 1);
    lay->addWidget(evBox);
    lay->addWidget(m_info);
    lay->addWidget(buttons);
}

void StatePropertiesDialog::refreshTiles()
{
    m_tiles->clear();
    int totalPixels = 0;
    for (int t : m_provList) {
        const ProvinceDef *d = m_map->def(t);
        const int px = m_map->pixelCount(t);
        totalPixels += px;
        QString txt = QString("%1 — %2（%3 像素）").arg(t).arg(d ? d->terrain : "?").arg(px);
        if (d && (d->sea || d->lake)) txt += "  [水域]";
        if (m_map->stateIdOf(t) != 0 && m_map->stateIdOf(t) != m_stateId) {
            const StateDef *other = m_map->state(m_map->stateIdOf(t));
            txt += QString("  [当前属于 %1]").arg(other ? other->name : QString::number(m_map->stateIdOf(t)));
        }
        auto *item = new QListWidgetItem(txt);
        item->setData(Qt::UserRole, t);
        m_tiles->addItem(item);
    }
    if (!m_info) return;
    m_info->setText(QString("%1 个地块，约 %2 像素。文件：%3")
                        .arg(m_provList.size())
                        .arg(totalPixels)
                        .arg(m_map->state(m_stateId) ? m_map->state(m_stateId)->file : QString("（新建）")));
}

void StatePropertiesDialog::refreshEvents()
{
    if (!m_events) return;
    m_events->clear();
    for (int i = 0; i < m_evList.size(); ++i) {
        const StateOwnerEvent &ev = m_evList[i];
        QString t = ev.date.toString("yyyy-MM-dd");
        t += QString("  →  %1").arg(ev.owner.isEmpty() ? QString("（所有者不变）") : ev.owner);
        if (!ev.controller.isEmpty()) t += QString("   控制：%1").arg(ev.controller);
        auto *item = new QListWidgetItem(t);
        item->setData(Qt::UserRole, i);
        m_events->addItem(item);
    }
}

void StatePropertiesDialog::accept()
{
    StateDef *st = m_map->state(m_stateId);
    if (!st) return;
    const QString name = m_name->text().trimmed();
    if (name.isEmpty()) {
        QMessageBox::warning(this, "名称无效", "名称（本地化键）不能为空。");
        return;
    }
    if (m_manpower->value() <= 0)
        if (QMessageBox::question(this, "人力为 0", "省份人力为 0，继续吗？") != QMessageBox::Yes) return;

    st->name = name;
    st->category = m_category->currentText().trimmed();
    st->manpower = m_manpower->value();
    st->owner = m_owner->text().trimmed().toUpper();
    st->controller = m_controller->text().trimmed().toUpper();
    st->provinces = m_provList;
    std::sort(st->provinces.begin(), st->provinces.end());

    QStringList cores;
    for (const QString &c : m_coresEdit->text().split(',', Qt::SkipEmptyParts)) {
        const QString t = c.trimmed().toUpper();
        if (!t.isEmpty() && !cores.contains(t)) cores << t;
    }
    cores.sort();
    QStringList oldCores = st->cores;
    oldCores.sort();
    if (cores != oldCores) {
        st->cores = cores;
        st->coresDirty = true;
    }

    bool evChanged = (m_evList.size() != st->events.size());
    if (!evChanged) {
        for (int i = 0; i < m_evList.size(); ++i) {
            const StateOwnerEvent &a = m_evList[i];
            const StateOwnerEvent &b = st->events[i];
            if (a.date != b.date || a.owner != b.owner || a.controller != b.controller) {
                evChanged = true;
                break;
            }
        }
    }
    if (evChanged) {
        st->events = m_evList;
        st->eventsDirty = true;
        m_map->setCurrentDate(m_map->currentDate);
    }

    st->dirty = true;
    m_map->rebuildStateIndex();
    m_map->dirty = true;
    emit stateChanged(m_stateId);
    QDialog::accept();
}

// ===========================================================================
// DeleteProvinceDialog
// ===========================================================================
DeleteProvinceDialog::DeleteProvinceDialog(MapData *map, int id, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QString("删除地块 %1").arg(id));
    setMinimumWidth(420);
    m_targets = map->neighborProvinces(id);

    auto *info = new QLabel(QString("地块 %1 占地 %2 像素。删除前请选择像素归属：")
                                .arg(id).arg(map->pixelCount(id)));
    auto *keepZero = new QRadioButton("像素归属地块 0（相当于删除该区域）");
    auto *merge = new QRadioButton("合并到相邻地块：");
    auto *combo = new QComboBox;
    for (int n : m_targets) {
        const ProvinceDef *d = map->def(n);
        combo->addItem(QString("%1 — %2（%3 像素）")
                           .arg(n)
                           .arg(d ? d->terrain : "?")
                           .arg(map->pixelCount(n)),
                       n);
    }
    if (m_targets.isEmpty()) {
        merge->setEnabled(false);
        combo->setEnabled(false);
        keepZero->setChecked(true);
    } else {
        combo->setCurrentIndex(0);
        merge->setChecked(true);
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, [this, combo, merge] {
        if (merge->isChecked() && combo->currentIndex() >= 0)
            m_target = combo->currentData().toInt();
        else
            m_target = -1;
        accept();
    });

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(info);
    lay->addWidget(keepZero);
    lay->addWidget(merge);
    lay->addWidget(combo);
    lay->addWidget(buttons);
}

int DeleteProvinceDialog::mergeTarget() const
{
    return m_target;
}
