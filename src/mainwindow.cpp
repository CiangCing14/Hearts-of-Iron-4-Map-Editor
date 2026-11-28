#include "mainwindow.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateEdit>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QDir>
#include <QSlider>
#include <QCompleter>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QMenu>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QTimer>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QTextStream>
#include <QToolBar>
#include <QVBoxLayout>
#include <QSignalBlocker>

#include "buildingsgen.h"
#include "dialogs.h"
#include "mapview.h"
#include "stateeditor.h"
#include "buildingeditor.h"
#include "seaeditor.h"

static const char *kModeNames[] = {"地块颜色（原始）", "省份颜色（history/states）", "国家领土",
                                   "地形", "高度图", "陆地 / 海洋", "大陆", "战略区", "建筑物", "铁路",
                                   "补给区域", "空域", "海域"};

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    buildUi();
    buildMenus();
    buildToolBar();
    buildSidePanel();
    buildTimeline();

    m_map = MapData();
    m_view->setMap(nullptr);

    QSettings s("HOI4MapEditor", "MapEditor");
    m_lastDir = s.value("lastDir").toString();
    m_gameDir = s.value("gameDir").toString();
    restoreGeometry(s.value("geometry").toByteArray());

    setTool(MapView::Select);
    setMode(s.value("mode", 1).toInt());
    m_radiusSpin->setValue(s.value("radius", 8).toInt());
    m_view->setBrushRadius(m_radiusSpin->value());
    m_saveAct->setEnabled(false);
    m_saveAsAct->setEnabled(false);
    m_exportAct->setEnabled(false);
    updateUndoActions();
    updateProvincePanel();
    updateTitle();

    const bool needGameDir = m_gameDir.isEmpty() && !s.value("firstRunDone", false).toBool();
    QTimer::singleShot(0, this, [this, needGameDir] {
        if (needGameDir) chooseDefaultGameDir(true);
    });

    connect(m_view, &MapView::hoverChanged, this, [this](int id) {
        if (id < 0) {
            m_hoverInfo->setText("悬停：—");
            return;
        }
        const ProvinceDef *d = m_map.def(id);
        if (!d) {
            m_hoverInfo->setText(QString("悬停：地块 %1（未定义）").arg(id));
            return;
        }
        QString sn;
        const int sid = m_map.stateIdOf(id);
        if (sid > 0) sn = QString(" · 省份 %1").arg(m_map.stateName(sid));
        m_hoverInfo->setText(QString("悬停：地块 %1%2 · %3 · %4 · %5 像素")
                                 .arg(id).arg(sn)
                                 .arg(d->lake ? "湖泊" : (d->sea ? "海洋" : "陆地"))
                                 .arg(d->terrain)
                                 .arg(m_map.pixelCount(id)));
    });
    connect(m_view, &MapView::selectedChanged, this, [this](int) {
        updateProvincePanel();
        updateCountryPanel();
        if (m_buildingEditor && m_view)
            m_buildingEditor->setContext(m_view->selected(), m_view->selectedTiles());
    });
    connect(m_view, &MapView::selectedStateChanged, this, [this](int) { updateCountryPanel(); });
    connect(m_view, &MapView::multiSelectionChanged, this, [this](int n) {
        if (m_multiLabel)
            m_multiLabel->setText(n > 0 ? QString("多选：%1 个地块（Ctrl+点击增减）").arg(n)
                                        : QString("多选：Ctrl+点击地块（0 个）"));
        if (m_buildingEditor && m_view)
            m_buildingEditor->setContext(m_view->selected(), m_view->selectedTiles());
    });
    connect(m_view, &MapView::mapChanged, this, [this] {
        updateTitle();
        updateUndoActions();
        updateProvincePanel();
        updateCountryPanel();
        if (m_minimap) m_minimap->rebuild();
        commitEdit();
    });
    connect(m_view, &MapView::statusText, this, &MainWindow::showStatus);
    connect(m_view, &MapView::toolMessage, this, &MainWindow::showToolMessage);
    connect(m_view, &MapView::rightClicked, this, &MainWindow::showMapContextMenu);

    m_minimap->setView(m_view);
    updateMapInfo();
}

MainWindow::~MainWindow() = default;

void MainWindow::buildUi()
{
    setWindowTitle("HOI4 地图编辑器");
    resize(1440, 900);

    m_view = new MapView;
    setCentralWidget(m_view);

    statusBar();
    m_coords = new QLabel("就绪");
    m_hoverInfo = new QLabel("悬停：—");
    m_hoverInfo->setMinimumWidth(260);
    statusBar()->addWidget(m_coords, 1);
    statusBar()->addPermanentWidget(m_hoverInfo);
}

void MainWindow::buildMenus()
{
    QMenu *fileMenu = menuBar()->addMenu("文件(&F)");
    QAction *openAct = fileMenu->addAction("打开地图目录…", this, &MainWindow::openMapDialog);
    fileMenu->addAction("导入工作副本（复制游戏 / mod 文件）…", this, &MainWindow::importWorkingCopy);
    fileMenu->addAction("设置默认钢铁雄心 IV 游戏目录…", this, [this] { chooseDefaultGameDir(false); });
    openAct->setShortcut(QKeySequence::Open);
    m_saveAct = fileMenu->addAction("保存", this, &MainWindow::saveMap);
    m_saveAct->setShortcut(QKeySequence::Save);
    m_saveAsAct = fileMenu->addAction("另存为地图目录…", this, &MainWindow::saveMapAs);
    m_saveAsAct->setShortcut(QKeySequence("Ctrl+Shift+S"));
    m_exportAct = fileMenu->addAction("导出为 Mod…", this, &MainWindow::exportMod);
    m_exportAct->setShortcut(QKeySequence("Ctrl+E"));
    fileMenu->addSeparator();
    QAction *reloadAct = fileMenu->addAction("重新加载", this, [this] {
        if (m_map.loaded && !m_map.sourceDir.isEmpty()) openMapFolder(m_map.sourceDir);
    });
    reloadAct->setShortcut(QKeySequence("F5"));
    fileMenu->addSeparator();
    fileMenu->addAction("退出", this, [this] { close(); })->setShortcut(QKeySequence("Ctrl+Q"));

    QMenu *editMenu = menuBar()->addMenu("编辑(&E)");
    m_undoAct = editMenu->addAction("撤销", this, [this] {
        if (m_history.isEmpty()) return;
        m_restoring = true;
        m_future.append(m_map.snapshot());
        const MapSnapshot s = m_history.takeLast();
        m_map.restoreSnapshot(s);
        m_lastSnapshot = m_map.snapshot();
        m_restoring = false;
        refreshAll();
        updateUndoActions();
    });
    m_undoAct->setShortcut(QKeySequence::Undo);
    m_redoAct = editMenu->addAction("重做", this, [this] {
        if (m_future.isEmpty()) return;
        m_restoring = true;
        m_history.append(m_map.snapshot());
        const MapSnapshot s = m_future.takeLast();
        m_map.restoreSnapshot(s);
        m_lastSnapshot = m_map.snapshot();
        m_restoring = false;
        refreshAll();
        updateUndoActions();
    });
    m_redoAct->setShortcut(QKeySequence("Ctrl+Y"));
    editMenu->addSeparator();
    editMenu->addAction("按 ID 查找地块…", this, &MainWindow::findProvince)->setShortcut(QKeySequence("Ctrl+F"));

    QMenu *viewMenu = menuBar()->addMenu("视图(&V)");
    m_modeGroup = new QActionGroup(this);
    m_modeGroup->setExclusive(true);
    for (int i = 0; i < 13; ++i) {
        QAction *a = viewMenu->addAction(kModeNames[i]);
        a->setCheckable(true);
        a->setData(i);
        m_modeGroup->addAction(a);
        if (i == 0) a->setChecked(true);
        connect(a, &QAction::triggered, this, [this, i] { setMode(i); });
    }
    viewMenu->addSeparator();
    QAction *fitAct = viewMenu->addAction("适应窗口", this, [this] { m_view->fitToView(); });
    fitAct->setShortcut(QKeySequence("Ctrl+0"));
    viewMenu->addAction("放大", this, [this] { m_view->zoomIn(); })->setShortcut(QKeySequence::ZoomIn);
    viewMenu->addAction("缩小", this, [this] { m_view->zoomOut(); })->setShortcut(QKeySequence::ZoomOut);

    QMenu *provMenu = menuBar()->addMenu("地块(&T)");
    provMenu->addAction("地块管理…", this, &MainWindow::openManager)->setShortcut(QKeySequence("Ctrl+P"));
    provMenu->addSeparator();
    provMenu->addAction("校验地图", this, &MainWindow::openValidator)->setShortcut(QKeySequence("F7"));

    QMenu *stateMenu = menuBar()->addMenu("省份(&S)");
    stateMenu->addAction("省份管理（history/states）…", this, &MainWindow::openStateManager)
        ->setShortcut(QKeySequence("Ctrl+Shift+P"));
    stateMenu->addAction("编辑地块所属省份…", this, &MainWindow::editStateOfTile)
        ->setShortcut(QKeySequence("Ctrl+Shift+E"));
    stateMenu->addAction("新建省份（使用选中地块）", this, &MainWindow::newStateFromTile)->setShortcut(QKeySequence("Ctrl+Shift+N"));
    stateMenu->addAction("编辑当前省份源代码…", this, [this] {
        const int sid = m_view ? m_view->selectedState() : -1;
        if (sid > 0) editStateSource(sid);
    });
    stateMenu->addAction("删除当前省份…", this, [this] {
        const int sid = m_view ? m_view->selectedState() : -1;
        if (sid > 0) deleteStateById(sid);
    });
    stateMenu->addAction("将选中地块划入省份…", this, &MainWindow::assignSelectedTilesToState)
        ->setShortcut(QKeySequence("Ctrl+Shift+M"));
    stateMenu->addAction("从当前省份拆分为新省份", this, &MainWindow::splitSelectedTilesToState);
    stateMenu->addSeparator();
    stateMenu->addAction("地图模式：省份颜色", this, [this] { setMode(1); });

    QMenu *toolsMenu = menuBar()->addMenu("工具(&O)");
    toolsMenu->addAction("生成装饰建筑坐标（Nudge 风格）…", this, &MainWindow::generateBuildings)
        ->setShortcut(QKeySequence("Ctrl+G"));

    QMenu *helpMenu = menuBar()->addMenu("帮助(&H)");
    helpMenu->addAction("操作说明", this, [this] {
        QMessageBox box(this);
        box.setWindowTitle("操作说明");
        box.setTextFormat(Qt::RichText);
        box.setText(
            "<h3>HOI4 地图编辑器</h3>"
            "<p><b>鼠标</b>：左键 = 选择地块；右键 = 打开地块/省份菜单；中键拖动 = 平移；"
            "滚轮 = 以光标为中心缩放；空格 + 左键也可平移。</p>"
            "<p><b>移动</b>：WASD / 方向键平移（比拖动更快的连续滚动），南北方向被限制在地图内，"
            "东西方向可无限环绕滚动。</p>"
            "<p><b>快捷键</b>：1 选择，0 平移；Ctrl+Z / Ctrl+Y 撤销重做；F5 重新加载。</p>"
            "<p><b>术语</b>：<b>地块</b>是 provinces.bmp 里的像素块（只读，不可修改）；"
            "<b>省份</b>是 history/states 里的政治省份，包含若干地块。</p>"
            "<p><b>provinces.bmp 只读</b>：省界刷、吸收填充、地形刷、高度工具等对地图位图的编辑已全部关闭，"
            "只允许编辑 history/states 中的省份数据。</p>"
            "<p><b>右键菜单</b>：可将地块移出当前省份、在此地块新建省份、或把地块加入右侧栏当前选中的省份；"
            "还可设定拥有国 / 核心 / 控制者（日期默认当前日期），新建国家（TAG + RGB 实时预览），"
            "或为本省随机生成 3D 建筑坐标。按住 Q 再左键点击可快速把地块移出省份。</p>"
            "<p><b>工作副本</b>：文件 → 导入工作副本，把游戏或 Mod 的 map / history/states / common 复制到独立目录，"
            "之后保存不会改动游戏本体；导出 Mod 时会带上国家与战略区域数据。</p>"
            "<p><b>建筑物模式</b>：右侧“建筑”标签页可生成 / 删除工厂、用选中的两个以上地块创建铁路、"
            "把整省加入战略区域；地图上黄点为工厂，蓝点为港口，橙线为铁路。</p>"
            "<p><b>省份编辑</b>：右侧“省份”标签页可直接编辑名称、类别、人力、基础所有者/控制者、核心、"
            "地块列表与历史日期事件；Ctrl+点击可多选地块用于拆分。</p>"
            "<p><b>国家领土</b>：切换到“国家领土”模式，在底部时间条选择日期；默认按实际控制区（controller）着色，"
            "可在右侧取消勾选改为按所有者（owner）着色。选中省份后，可在右侧按钮在“当前日期”写入所有者/控制者事件，"
            "保存时写入 history/states 的对应日期块。</p>"
            "<p><b>保存</b>：所有修改（history/states、buildings.txt、railways.txt、本地化名称）"
            "只写入你选择的项目目录，绝不修改游戏本体；首次保存会要求选择目录。</p>");
        box.exec();
    });
    helpMenu->addAction("关于", this, [this] {
        QMessageBox::about(this, "关于",
                           "<b>HOI4 地图编辑器</b><br>"
                           "用于编辑 Hearts of Iron IV 地图目录的地块、地形、高度，"
                           "以及 history/states 中的省份定义。<br>"
                           "C++ / Qt5 实现，BMP 读写为内置实现，不依赖第三方图像库。");
    });
}

void MainWindow::buildToolBar()
{
    QToolBar *tb = addToolBar("主工具栏");
    tb->setMovable(false);
    tb->setToolButtonStyle(Qt::ToolButtonTextOnly);

    tb->addAction("打开", this, &MainWindow::openMapDialog);
    tb->addAction(m_saveAct);
    tb->addSeparator();
    tb->addAction(m_undoAct);
    tb->addAction(m_redoAct);
    tb->addSeparator();

    m_toolGroup = new QActionGroup(this);
    m_toolGroup->setExclusive(true);
    struct ToolDef { const char *name; int tool; const char *key; };
    static const ToolDef defs[] = {
        {"选择", MapView::Select, "1"},
        {"平移", MapView::Pan, "0"},
    };
    for (const ToolDef &d : defs) {
        QAction *a = tb->addAction(d.name);
        a->setCheckable(true);
        a->setData(d.tool);
        a->setShortcut(QKeySequence(d.key));
        a->setToolTip(QString("%1（%2）").arg(d.name, d.key));
        m_toolGroup->addAction(a);
        m_toolActions << a;
        connect(a, &QAction::triggered, this, [this, tool = d.tool] { setTool(tool); });
        if (d.tool == MapView::Select) a->setChecked(true);
    }
    tb->addSeparator();
    tb->addWidget(new QLabel(" 视图 "));
    m_modeCombo = new QComboBox;
    for (int i = 0; i < 13; ++i) m_modeCombo->addItem(kModeNames[i]);
    m_modeCombo->setMinimumWidth(150);
    tb->addWidget(m_modeCombo);
    connect(m_modeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int i) { setMode(i); });
}

void MainWindow::buildSidePanel()
{
    m_tabs = new QTabWidget;
    m_tabs->setMinimumWidth(330);

    // ---- page 1: state editor (history/states) ----
    m_stateEditor = new StateEditor(&m_map, this);
    auto *editorScroll = new QScrollArea;
    editorScroll->setWidgetResizable(true);
    editorScroll->setFrameShape(QFrame::NoFrame);
    editorScroll->setWidget(m_stateEditor);
    m_tabs->addTab(editorScroll, "省份");
    connect(m_stateEditor, &StateEditor::mapEdited, this, [this] {
        m_view->rebuildColors();
        if (m_minimap) m_minimap->rebuild();
        updateProvincePanel();
        updateTitle();
        commitEdit();
    });
    connect(m_stateEditor, &StateEditor::stateSelected, this, [this](int sid) {
        m_view->setSelectedState(sid);
    });

    // ---- page 2: sea zones (strategic regions with naval terrain) ----
    m_seaEditor = new SeaEditor(&m_map, this);
    auto *seaScroll = new QScrollArea;
    seaScroll->setWidgetResizable(true);
    seaScroll->setFrameShape(QFrame::NoFrame);
    seaScroll->setWidget(m_seaEditor);
    m_tabs->addTab(seaScroll, "海域");
    connect(m_seaEditor, &SeaEditor::mapEdited, this, [this] {
        m_view->rebuildColors();
        if (m_minimap) m_minimap->rebuild();
        updateProvincePanel();
        updateTitle();
        commitEdit();
    });
    connect(m_seaEditor, &SeaEditor::statusMessage, this, [this](const QString &s) {
        statusBar()->showMessage(s, 6000);
    });
    connect(m_seaEditor, &SeaEditor::locate, this, [this](int tile) {
        if (!m_view || tile <= 0) return;
        m_view->setSelected(tile);
        m_view->centerOnProvince(tile);
    });

    // ---- page 3: buildings / railways / strategic regions ----
    m_buildingEditor = new BuildingEditor(&m_map, this);
    auto *bScroll = new QScrollArea;
    bScroll->setWidgetResizable(true);
    bScroll->setFrameShape(QFrame::NoFrame);
    bScroll->setWidget(m_buildingEditor);
    m_tabs->addTab(bScroll, "建筑");
    connect(m_buildingEditor, &BuildingEditor::mapEdited, this, [this] {
        m_view->rebuildColors();
        if (m_minimap) m_minimap->rebuild();
        updateTitle();
        commitEdit();
    });
    connect(m_buildingEditor, &BuildingEditor::statusMessage, this, [this](const QString &s) {
        statusBar()->showMessage(s, 6000);
    });

    // ---- page 3: display / brush / minimap ----
    QWidget *mapPanel = new QWidget;
    auto *v = new QVBoxLayout(mapPanel);
    v->setContentsMargins(6, 6, 6, 6);

    auto *modeBox = new QGroupBox("显示");
    auto *modeLay = new QVBoxLayout(modeBox);
    m_modeCombo2 = new QComboBox;
    for (int i = 0; i < 13; ++i) m_modeCombo2->addItem(kModeNames[i]);
    modeLay->addWidget(m_modeCombo2);
    m_bordersChk = new QCheckBox("边界线");
    m_bordersChk->setChecked(true);
    m_riversChk = new QCheckBox("河流叠加");
    m_riversChk->setChecked(true);
    m_shadeChk = new QCheckBox("高度阴影");
    m_shadeChk->setChecked(true);
    m_ctrlColorChk = new QCheckBox("国家模式按实际控制区着色");
    m_ctrlColorChk->setChecked(true);
    modeLay->addWidget(m_bordersChk);
    modeLay->addWidget(m_riversChk);
    modeLay->addWidget(m_shadeChk);
    modeLay->addWidget(m_ctrlColorChk);
    v->addWidget(modeBox);
    connect(m_ctrlColorChk, &QCheckBox::toggled, this, [this](bool on) {
        m_view->setCountryByController(on);
    });

    auto *brushBox = new QGroupBox("画笔");
    auto *brushLay = new QFormLayout(brushBox);
    m_radiusSpin = new QSpinBox;
    m_radiusSpin->setRange(1, 300);
    m_radiusSpin->setValue(8);
    m_radiusSpin->setSuffix(" 像素");
    brushLay->addRow("半径", m_radiusSpin);
    m_strengthSpin = new QSpinBox;
    m_strengthSpin->setRange(1, 40);
    m_strengthSpin->setValue(4);
    brushLay->addRow("高度强度", m_strengthSpin);
    m_terrainBtn = new QPushButton("选择地形…");
    m_terrainLabel = new QLabel("未加载");
    m_terrainLabel->setWordWrap(true);
    brushLay->addRow(m_terrainBtn);
    brushLay->addRow(m_terrainLabel);
    brushBox->hide();

    v->addWidget(new QLabel("小地图"));
    m_minimap = new MiniMap;
    m_minimap->setMinimumHeight(110);
    m_minimap->setMaximumHeight(140);
    v->addWidget(m_minimap);

    auto *infoBox = new QGroupBox("地图");
    auto *infoLay = new QVBoxLayout(infoBox);
    m_mapInfo = new QLabel("未加载");
    m_mapInfo->setWordWrap(true);
    infoLay->addWidget(m_mapInfo);
    v->addWidget(infoBox);
    v->addStretch();

    auto *mapScroll = new QScrollArea;
    mapScroll->setWidgetResizable(true);
    mapScroll->setFrameShape(QFrame::NoFrame);
    mapScroll->setWidget(mapPanel);
    m_tabs->addTab(mapScroll, "显示 / 画笔");

    // ---- page 3: tile info ----
    QWidget *tilePanel = new QWidget;
    auto *tv = new QVBoxLayout(tilePanel);
    tv->setContentsMargins(6, 6, 6, 6);
    auto *provBox = new QGroupBox("当前地块");
    auto *provLay = new QVBoxLayout(provBox);
    m_provTitle = new QLabel("未选择地块");
    QFont f = m_provTitle->font();
    f.setBold(true);
    m_provTitle->setFont(f);
    m_provColor = new QLabel;
    m_provColor->setFixedHeight(18);
    m_provColor->setStyleSheet("background:#303030; border:1px solid #666;");
    m_provDetails = new QLabel("使用“选择”工具点击地图上的地块。");
    m_provDetails->setWordWrap(true);
    provLay->addWidget(m_provTitle);
    provLay->addWidget(m_provColor);
    provLay->addWidget(m_provDetails);
    auto *stateBtn = new QPushButton("编辑所属省份（右侧栏）");
    provLay->addWidget(stateBtn);
    provLay->addWidget(new QLabel("provinces.bmp 为只读：地块 ID/颜色/地形不可修改。"));
    tv->addWidget(provBox);
    tv->addStretch();
    connect(stateBtn, &QPushButton::clicked, this, &MainWindow::editStateOfTile);
    m_tabs->addTab(tilePanel, "地块");

    addDockWidget(Qt::RightDockWidgetArea, [&] {
        auto *dock = new QDockWidget("工具与信息", this);
        dock->setWidget(m_tabs);
        dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
        dock->setMinimumWidth(360);
        return dock;
    }());

    connect(m_bordersChk, &QCheckBox::toggled, this, [this](bool on) { m_view->setShowBorders(on); });
    connect(m_riversChk, &QCheckBox::toggled, this, [this](bool on) { m_view->setShowRivers(on); });
    connect(m_shadeChk, &QCheckBox::toggled, this, [this](bool on) { m_view->setShadeHeight(on); });
    connect(m_radiusSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, [this](int v) { m_view->setBrushRadius(v); });
    connect(m_strengthSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, [this](int v) { m_view->setHeightStrength(v); });
    connect(m_modeCombo2, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int i) { setMode(i); });
    connect(m_terrainBtn, &QPushButton::clicked, this, [this] {
        if (!m_map.loaded) return;
        TerrainPaletteDialog dlg(&m_map, this);
        if (dlg.exec() == QDialog::Accepted) {
            m_terrainIndex = dlg.selectedIndex();
            m_view->setTerrainIndex(m_terrainIndex);
            const TerrainEntry e = m_map.terrainByIndex.value(m_terrainIndex);
            m_terrainLabel->setText(QString("%1 → %2（索引 %3）").arg(e.name, e.type).arg(m_terrainIndex));
        }
    });
}

void MainWindow::buildTimeline()
{
    auto *tb = new QToolBar("时间", this);
    tb->setMovable(false);
    addToolBar(Qt::BottomToolBarArea, tb);
    tb->addWidget(new QLabel(" 时间 "));
    m_timeSlider = new QSlider(Qt::Horizontal);
    const QDate base(1936, 1, 1), last(1948, 12, 31);
    m_timeSlider->setRange(0, int(base.daysTo(last)));
    m_timeSlider->setMinimumWidth(320);
    m_timeSlider->setMaximumWidth(620);
    m_timeSlider->setToolTip("拖动选择日期，国家领土会按 history/states 中该日期的历史状态显示");
    tb->addWidget(m_timeSlider);
    m_dateEdit = new QDateEdit(base);
    m_dateEdit->setCalendarPopup(true);
    m_dateEdit->setDisplayFormat("yyyy-MM-dd");
    m_dateEdit->setDateRange(base, last);
    tb->addWidget(m_dateEdit);
    m_dateLabel = new QLabel(" 1936-01-01 ");
    QFont f = m_dateLabel->font();
    f.setBold(true);
    m_dateLabel->setFont(f);
    tb->addWidget(m_dateLabel);
    tb->addWidget(new QLabel("（国家领土按日期变化） "));

    connect(m_timeSlider, &QSlider::valueChanged, this, [this, base](int v) {
        if (m_syncingTime) return;
        setDate(base.addDays(v));
    });
    connect(m_dateEdit, &QDateEdit::dateChanged, this, [this](const QDate &d) {
        if (m_syncingTime) return;
        setDate(d);
    });
}

void MainWindow::setDate(const QDate &date)
{
    if (!date.isValid()) return;
    m_map.setCurrentDate(date);
    m_syncingTime = true;
    if (m_timeSlider) {
        const QDate base(1936, 1, 1);
        m_timeSlider->setValue(int(base.daysTo(date)));
    }
    if (m_dateEdit && m_dateEdit->date() != date) m_dateEdit->setDate(date);
    if (m_dateLabel) m_dateLabel->setText(QString(" %1 ").arg(date.toString("yyyy-MM-dd")));
    m_syncingTime = false;

    if (m_view && m_map.loaded) m_view->rebuildColors();
    if (m_minimap) m_minimap->rebuild();
    updateCountryPanel();
    updateProvincePanel();
    statusBar()->showMessage(QString("时间：%1").arg(date.toString("yyyy-MM-dd")), 3000);
}

void MainWindow::updateCountryPanel()
{
    if (m_stateEditor) {
        if (m_view && m_view->selected() >= 0) m_stateEditor->setTile(m_view->selected());
        else m_stateEditor->refresh();
    }
    if (m_buildingEditor && m_view)
        m_buildingEditor->setContext(m_view->selected(), m_view->selectedTiles());
    if (m_seaEditor && m_view)
        m_seaEditor->setContext(m_view->selected(), m_view->selectedTiles());
}

static QString guessHoi4Root();

static bool copyDirRecursive(const QString &src, const QString &dst)
{
    QDir s(src);
    if (!s.exists()) return false;
    QDir().mkpath(dst);
    const QFileInfoList entries = s.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &fi : entries) {
        const QString to = QDir(dst).filePath(fi.fileName());
        if (fi.isDir()) {
            if (!copyDirRecursive(fi.absoluteFilePath(), to)) return false;
        } else {
            QFile::remove(to);
            if (!QFile::copy(fi.absoluteFilePath(), to)) return false;
        }
    }
    return true;
}

void MainWindow::importWorkingCopy()
{
    const QString start = !m_lastDir.isEmpty()
        ? QFileInfo(m_lastDir).absolutePath()
        : (m_gameDir.isEmpty() ? guessHoi4Root() : m_gameDir);
    const QString src = QFileDialog::getExistingDirectory(this, "选择游戏根目录或 Mod 根目录（含 map/provinces.bmp）", start);
    if (src.isEmpty()) return;
    if (!QFileInfo::exists(QDir(src).filePath("map/provinces.bmp"))) {
        QMessageBox::warning(this, "目录无效", "该目录下没有 map/provinces.bmp。请选择游戏根目录或 Mod 根目录。");
        return;
    }
    const QString parent = QFileDialog::getExistingDirectory(this, "选择工作副本存放目录",
                                                            QDir::homePath() + "/Software/MapEditor/projects");
    if (parent.isEmpty()) return;
    QString name = QFileInfo(src).fileName();
    if (name.isEmpty()) name = "project";
    QString dest = QDir(parent).filePath(name);
    if (QFileInfo::exists(dest)) {
        dest = QDir(parent).filePath(name + "-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"));
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QDir().mkpath(dest);
    bool ok = true;
    for (const QString &rel : {"map", "history/states", "common/country_tags",
                               "common/countries", "common/terrain",
                               "localisation/simp_chinese"}) {
        const QString s = QDir(src).filePath(rel);
        if (!QFileInfo::exists(s)) continue;
        if (!copyDirRecursive(s, QDir(dest).filePath(rel))) { ok = false; break; }
    }
    if (ok && QFileInfo::exists(QDir(src).filePath("descriptor.mod")))
        QFile::copy(QDir(src).filePath("descriptor.mod"), QDir(dest).filePath("descriptor.mod"));
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::critical(this, "导入失败", "复制文件时出错（磁盘空间不足或权限问题）。");
        return;
    }
    if (!openMapFolder(dest)) return;
    QMessageBox::information(this, "工作副本已就绪",
                             QString("已复制到：\n%1\n\n现在所有编辑只写入这个工作副本，不再改动游戏本体。").arg(dest));
}

static bool isGameMapPath(const QString &path)
{
    return path.contains("/steamapps/common/Hearts of Iron IV", Qt::CaseInsensitive);
}

static QString guessHoi4Root()
{
    const QString home = QDir::homePath();
    const QStringList candidates = {
        home + "/.steam/debian-installation/steamapps/common/Hearts of Iron IV",
        home + "/.steam/steam/steamapps/common/Hearts of Iron IV",
        home + "/.local/share/Steam/steamapps/common/Hearts of Iron IV",
        home + "/.var/app/com.valvesoftware.Steam/.local/share/Steam/steamapps/common/Hearts of Iron IV",
        "/usr/local/steamapps/common/Hearts of Iron IV"
    };
    for (const QString &c : candidates)
        if (QFileInfo::exists(QDir(c).filePath("map/provinces.bmp"))) return c;
    return home;
}

void MainWindow::chooseDefaultGameDir(bool firstRun)
{
    QString start = m_gameDir.isEmpty() ? guessHoi4Root() : m_gameDir;
    QString dir;
    while (true) {
        dir = QFileDialog::getExistingDirectory(
            this,
            firstRun ? "首次运行：选择钢铁雄心 IV 游戏根目录（含 map/provinces.bmp）"
                     : "选择钢铁雄心 IV 游戏根目录（含 map/provinces.bmp）",
            start, QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
        if (dir.isEmpty()) {
            if (firstRun) {
                QSettings s("HOI4MapEditor", "MapEditor");
                s.setValue("firstRunDone", true);
                statusBar()->showMessage("尚未设置默认游戏目录；可稍后在“文件”菜单中设置。", 8000);
            }
            return;
        }
        if (QFileInfo::exists(QDir(dir).filePath("map/provinces.bmp"))) break;
        QMessageBox::warning(this, "目录无效",
                             QString("该目录下没有 map/provinces.bmp：\n%1\n\n"
                                     "请选择《钢铁雄心 IV》的游戏根目录。").arg(dir));
        start = dir;
    }
    m_gameDir = QDir(dir).absolutePath();
    QSettings s("HOI4MapEditor", "MapEditor");
    s.setValue("gameDir", m_gameDir);
    if (firstRun) s.setValue("firstRunDone", true);
    statusBar()->showMessage("默认游戏目录已设置：" + m_gameDir, 8000);
    if (firstRun && !m_map.loaded)
        openMapFolder(QDir(m_gameDir).filePath("map"), true);
}

void MainWindow::openMapDialog()
{
    const QString start = !m_lastDir.isEmpty()
        ? m_lastDir
        : (m_gameDir.isEmpty() ? guessHoi4Root() : m_gameDir);
    const QString dir = QFileDialog::getExistingDirectory(
        this, "选择项目目录（包含 map/ 与 history/states/）或游戏根目录", start,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (dir.isEmpty()) return;
    openMapFolder(dir);
}

bool MainWindow::openMapFolder(const QString &folder, bool quiet)
{
    QString path = folder;
    if (!QFileInfo(QDir(path).filePath("provinces.bmp")).exists()) {
        if (QFileInfo(QDir(path).filePath("map/provinces.bmp")).exists())
            path = QDir(path).filePath("map");
        else {
            if (!quiet)
                QMessageBox::warning(this, "无法打开",
                                     QString("目录中没有 provinces.bmp：\n%1\n\n请选择 map 文件夹或游戏根目录。").arg(folder));
            return false;
        }
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString err;
    const bool ok = m_map.load(path, &err);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        if (!quiet) QMessageBox::critical(this, "加载失败", err);
        return false;
    }

    m_view->setMap(&m_map);
    if (m_minimap) m_minimap->rebuild();
    m_lastDir = path;
    const QString root = QDir(path).absoluteFilePath("..");
    if (!isGameMapPath(path) && QFileInfo::exists(QDir(root).filePath("history/states")))
        m_map.projectDir = QDir(root).absolutePath();
    else
        m_map.projectDir.clear();
    QSettings s("HOI4MapEditor", "MapEditor");
    s.setValue("lastDir", m_lastDir);
    m_history.clear();
    m_future.clear();
    m_lastSnapshot = m_map.snapshot();

    if (!m_map.terrainEntries.isEmpty()) {
        m_terrainIndex = m_map.terrainEntries.first().colorIndex;
        m_view->setTerrainIndex(m_terrainIndex);
        const TerrainEntry e = m_map.terrainByIndex.value(m_terrainIndex);
        m_terrainLabel->setText(QString("%1 → %2（索引 %3）").arg(e.name, e.type).arg(m_terrainIndex));
    }

    updateTitle();
    updateMapInfo();
    updateProvincePanel();
    updateUndoActions();
    setDate(QDate(1936, 1, 1));
    setMode(2);
    updateCountryPanel();
    m_saveAct->setEnabled(true);
    m_saveAsAct->setEnabled(true);
    m_exportAct->setEnabled(true);

    if (!quiet && !m_map.loadWarnings.isEmpty()) {
        QStringList w = m_map.loadWarnings;
        QMessageBox box(this);
        box.setWindowTitle("加载提示");
        box.setText(QString("地图已加载：%1 × %2 像素，%3 个地块，%4 个省份（history/states）。")
                        .arg(m_map.width).arg(m_map.height).arg(m_map.defs.size()).arg(m_map.states.size()));
        box.setDetailedText(w.join("\n\n"));
        box.setIcon(QMessageBox::Information);
        box.exec();
    }
    return true;
}

void MainWindow::refreshAll()
{
    m_view->rebuildColors();
    m_view->refresh();
    if (m_minimap) m_minimap->rebuild();
    if (m_stateEditor) m_stateEditor->refresh();
    if (m_buildingEditor) m_buildingEditor->refresh();
    if (m_seaEditor && m_view)
        m_seaEditor->setContext(m_view->selected(), m_view->selectedTiles());
    updateProvincePanel();
    updateCountryPanel();
    updateTitle();
    commitEdit();
}

void MainWindow::updateTitle()
{
    QString name = m_map.loaded ? QDir(m_map.sourceDir).absolutePath() : QString("未加载地图");
    setWindowTitle(QString("HOI4 地图编辑器 — %1%2").arg(name, m_map.dirty ? " *" : ""));
}

void MainWindow::commitEdit()
{
    if (m_restoring || !m_map.loaded) return;
    m_history.append(m_lastSnapshot);
    if (m_history.size() > 50) m_history.removeFirst();
    m_lastSnapshot = m_map.snapshot();
    m_future.clear();
    updateUndoActions();
}

void MainWindow::updateUndoActions()
{
    if (!m_undoAct) return;
    m_undoAct->setEnabled(m_map.loaded && !m_history.isEmpty());
    m_redoAct->setEnabled(m_map.loaded && !m_future.isEmpty());
    m_undoAct->setText(m_history.isEmpty() ? "撤销" : "撤销");
    m_redoAct->setText(m_future.isEmpty() ? "重做" : "重做");
}

void MainWindow::updateMapInfo()
{
    if (!m_map.loaded) {
        m_mapInfo->setText("未加载。使用“文件 → 打开地图目录”载入 provinces.bmp。");
        return;
    }
    m_mapInfo->setText(QString("%1 × %2\n%3 个地块\n%4 个省份（states）\n地形变体 %5 种\n战略区 %6 个\n%7")
                           .arg(m_map.width)
                           .arg(m_map.height)
                           .arg(m_map.defs.size())
                           .arg(m_map.states.size())
                           .arg(m_map.terrainEntries.size())
                           .arg(m_map.regions.size())
                           .arg(m_map.sourceDir));
}

void MainWindow::updateProvincePanel()
{
    if (!m_view) return;
    const int id = m_view->selected();
    const ProvinceDef *d = m_map.def(id);
    if (!m_map.loaded || !d) {
        m_provTitle->setText("未选择地块");
        m_provColor->setStyleSheet("background:#303030; border:1px solid #666;");
        m_provDetails->setText("使用“选择”工具点击地图上的地块。");
        return;
    }
    m_provTitle->setText(QString("地块 %1").arg(id));
    m_provColor->setStyleSheet(QString("background: rgb(%1,%2,%3); border:1px solid #888;")
                                   .arg(MapData::red(d->color))
                                   .arg(MapData::green(d->color))
                                   .arg(MapData::blue(d->color)));
    QString extra;
    if (m_map.provToRegion.contains(id))
        extra = QString("\n战略区：%1").arg(m_map.regionName(m_map.provToRegion.value(id)));
    const int sid = m_map.stateIdOf(id);
    QString stateLine = "\n所属省份：—";
    if (sid > 0) {
        const StateDef *st = m_map.state(sid);
        const QString owner = m_map.stateOwner(sid);
        stateLine = QString("\n所属省份：%1（ID %2）").arg(st ? st->name : QString(), QString::number(sid));
        stateLine += QString("\n省份所有者：%1").arg(owner.isEmpty() ? QString("（无）") : owner);
    }
    m_provDetails->setText(QString("类型：%1\n地形：%2\n沿海：%3\n大陆：%4\n颜色：#%5\n像素：%6%7%8")
                               .arg(d->lake ? "湖泊" : (d->sea ? "海洋" : "陆地"))
                               .arg(d->terrain)
                               .arg(d->coastal ? "是" : "否")
                               .arg(d->continent)
                               .arg(d->color, 6, 16, QChar('0'))
                               .arg(m_map.pixelCount(id))
                               .arg(extra)
                               .arg(stateLine));
}

void MainWindow::setTool(int tool)
{
    if (!m_view) return;
    m_view->setTool(MapView::Tool(tool));
    for (QAction *a : m_toolActions)
        if (a->data().toInt() == tool) a->setChecked(true);
    QString hint;
    switch (tool) {
    case MapView::Select: hint = "选择：点击地块查看属性"; break;
    case MapView::PaintProvince: hint = "地块刷：把像素涂成当前选中的地块"; break;
    case MapView::FillProvince: hint = "吸收填充：把连通区域并入当前地块"; break;
    case MapView::Pick: hint = "吸管：点击选择地块"; break;
    case MapView::PaintTerrain: hint = "地形刷：写入地形索引"; break;
    case MapView::HeightRaise: hint = "高度：升高"; break;
    case MapView::HeightLower: hint = "高度：降低"; break;
    case MapView::HeightSmooth: hint = "高度：平滑"; break;
    case MapView::HeightFlatten: hint = "高度：压平到点击处高度"; break;
    case MapView::Pan: hint = "平移：拖动地图"; break;
    default: break;
    }
    statusBar()->showMessage(hint, 4000);
}

void MainWindow::setMode(int mode)
{
    if (mode < 0 || mode > 12) return;
    m_view->setMapMode(MapMode(mode));
    if (m_minimap) m_minimap->rebuild();
    if (m_modeCombo) {
        QSignalBlocker b(m_modeCombo);
        m_modeCombo->setCurrentIndex(mode);
    }
    if (m_modeCombo2) {
        QSignalBlocker b(m_modeCombo2);
        m_modeCombo2->setCurrentIndex(mode);
    }
    QSettings s("HOI4MapEditor", "MapEditor");
    s.setValue("mode", mode);
    if (m_view) m_view->setFocus();
}

void MainWindow::showStatus(const QString &s)
{
    m_coords->setText(s);
}

void MainWindow::showToolMessage(const QString &s)
{
    statusBar()->showMessage(s, 5000);
}

void MainWindow::saveMap()
{
    if (!m_map.loaded) return;
    QString root = m_map.projectDir;
    if (root.isEmpty() || isGameMapPath(root)) {
        const QString base = QDir::home().filePath("HOI4MapEditorProjects/" +
                                                   QFileInfo(m_map.sourceDir).dir().dirName());
        const QString dir = QFileDialog::getExistingDirectory(
            this, "选择保存目录（只显示目录；写入 map/、history/states/、localisation/）", base,
            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
        if (dir.isEmpty()) return;
        if (isGameMapPath(dir)) {
            QMessageBox::warning(this, "禁止写入游戏目录", "请选择游戏目录之外的项目目录。");
            return;
        }
        root = dir;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString err;
    const bool ok = m_map.saveProject(root, &err);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::critical(this, "保存失败", err);
        return;
    }
    m_lastDir = QDir(root).filePath("map");
    m_view->rebuildColors();
    updateTitle();
    updateUndoActions();
    updateProvincePanel();
    if (m_minimap) m_minimap->rebuild();
    statusBar()->showMessage("已保存到 " + m_map.projectDir + "（游戏目录未被修改）", 8000);
}

void MainWindow::saveMapAs()
{
    if (!m_map.loaded) return;
    const QString dir = QFileDialog::getExistingDirectory(
        this, "选择另存目录（只显示目录）", m_lastDir,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (dir.isEmpty()) return;
    if (isGameMapPath(dir)) {
        QMessageBox::warning(this, "禁止写入游戏目录", "请选择游戏目录之外的项目目录。");
        return;
    }
    if (QDir(dir).entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot).size() > 0) {
        const auto ret = QMessageBox::question(this, "目录非空",
                                              "目标目录非空。\n将写入/覆盖同名项目文件，继续吗？");
        if (ret != QMessageBox::Yes) return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString err;
    const bool ok = m_map.saveProject(dir, &err);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::critical(this, "保存失败", err);
        return;
    }
    m_lastDir = QDir(dir).filePath("map");
    m_view->rebuildColors();
    updateTitle();
    updateMapInfo();
    updateUndoActions();
    statusBar()->showMessage("项目已保存到 " + m_map.projectDir, 6000);
}

void MainWindow::exportMod()
{
    if (!m_map.loaded) return;
    const QString dir = QFileDialog::getExistingDirectory(
        this, "选择 Mod 输出目录（只显示目录）", m_lastDir,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (dir.isEmpty()) return;
    if (isGameMapPath(dir)) {
        QMessageBox::warning(this, "禁止写入游戏目录", "请选择游戏目录之外的项目目录。");
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString err;
    const bool ok = m_map.saveProject(dir, &err);
    if (ok) {
        QFile desc(QDir(dir).filePath("descriptor.mod"));
        if (desc.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            QTextStream ts(&desc);
            ts << "name=\"Map Editor Project\"\n";
            ts << "version=\"1.0\"\n";
            ts << "tags={ \"Alternative History\" }\n";
            ts << "supported_version=\"*\"\n";
            ts << "path=\"" << QDir(dir).absolutePath() << "\"\n";
        }
    }
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::critical(this, "导出失败", err);
        return;
    }
    QMessageBox::information(this, "导出完成",
                             QString("已导出 Mod 到：\n%1\n\n游戏目录未被修改。").arg(dir));
}

void MainWindow::newProvince()
{
    if (!m_map.loaded) return;
    const int id = m_map.createProvince();
    m_view->setSelected(id);
    updateProvincePanel();
    updateUndoActions();
    updateTitle();
    ProvincePropertiesDialog dlg(&m_map, id, this);
    connect(&dlg, &ProvincePropertiesDialog::provinceChanged, this, [this](int) {
        m_view->refresh();
        if (m_minimap) m_minimap->rebuild();
        updateProvincePanel();
        updateTitle();
    });
    dlg.exec();
}

void MainWindow::editProvince()
{
    if (!m_map.loaded) return;
    const int id = m_view->selected();
    if (id < 0) {
        showToolMessage("请先选择一个地块。");
        return;
    }
    ProvincePropertiesDialog dlg(&m_map, id, this);
    connect(&dlg, &ProvincePropertiesDialog::provinceChanged, this, [this](int) {
        m_view->refresh();
        if (m_minimap) m_minimap->rebuild();
        updateProvincePanel();
        updateTitle();
    });
    dlg.exec();
}

void MainWindow::deleteProvince()
{
    if (!m_map.loaded) return;
    const int id = m_view->selected();
    if (id < 0) {
        showToolMessage("请先选择一个地块。");
        return;
    }
    DeleteProvinceDialog dlg(&m_map, id, this);
    if (dlg.exec() != QDialog::Accepted) return;
    m_map.deleteProvince(id, dlg.mergeTarget());
    m_view->setSelected(-1);
    m_view->refresh();
    if (m_minimap) m_minimap->rebuild();
    updateProvincePanel();
    updateUndoActions();
    updateTitle();
    statusBar()->showMessage(QString("已删除地块 %1").arg(id), 5000);
}

void MainWindow::findProvince()
{
    if (!m_map.loaded) return;
    bool ok = false;
    const int id = QInputDialog::getInt(this, "查找地块", "地块 ID：", qMax(0, m_view->selected()), 0,
                                        m_map.maxId, 1, &ok);
    if (!ok) return;
    if (!m_map.defs.contains(id)) {
        QMessageBox::information(this, "未找到", QString("没有 ID 为 %1 的地块。").arg(id));
        return;
    }
    m_view->setSelected(id);
    m_view->centerOnProvince(id);
    updateProvincePanel();
}

void MainWindow::openManager()
{
    if (!m_map.loaded) return;
    ProvinceManagerDialog dlg(&m_map, m_view->selected(), this);
    connect(&dlg, &ProvinceManagerDialog::locate, this, [this](int id) {
        m_view->setSelected(id);
        m_view->centerOnProvince(id);
        updateProvincePanel();
    });
    connect(&dlg, &ProvinceManagerDialog::selectionChanged, this, [this](int id) {
        m_view->setSelected(id);
        updateProvincePanel();
    });
    connect(&dlg, &ProvinceManagerDialog::provinceChanged, this, [this](int) {
        m_view->refresh();
        if (m_minimap) m_minimap->rebuild();
        updateProvincePanel();
        updateUndoActions();
        updateTitle();
    });
    dlg.exec();
    m_view->refresh();
    if (m_minimap) m_minimap->rebuild();
    updateProvincePanel();
    updateUndoActions();
    updateTitle();
}

void MainWindow::openValidator()
{
    if (!m_map.loaded) return;
    ValidationDialog dlg(&m_map, this);
    connect(&dlg, &ValidationDialog::locate, this, [this](int id) {
        m_view->setSelected(id);
        m_view->centerOnProvince(id);
        updateProvincePanel();
    });
    dlg.exec();
}

void MainWindow::deleteStateById(int stateId)
{
    const StateDef *st = m_map.state(stateId);
    if (!st) return;
    const auto ret = QMessageBox::question(
        this, "删除省份",
        QString("确定删除省份 %1（%2）吗？\n它包含的 %3 个地块会被释放，不会删除地块本身。")
            .arg(st->id).arg(st->name).arg(st->provinces.size()));
    if (ret != QMessageBox::Yes) return;
    QString err;
    if (!m_map.deleteState(stateId, &err)) {
        QMessageBox::critical(this, "删除失败", err);
        return;
    }
    if (m_view->selectedState() == stateId) m_view->setSelectedState(-1);
    refreshAll();
    statusBar()->showMessage(QString("已删除省份 %1").arg(stateId), 6000);
}

void MainWindow::editStateSource(int stateId)
{
    const StateDef *st = m_map.state(stateId);
    if (!st) return;
    QDialog dlg(this);
    dlg.setWindowTitle(QString("编辑省份源代码 — %1（%2）").arg(stateId).arg(st->name));
    dlg.resize(900, 700);
    auto *v = new QVBoxLayout(&dlg);
    auto *edit = new QPlainTextEdit;
    QFont mono("Monospace");
    mono.setStyleHint(QFont::TypeWriter);
    edit->setFont(mono);
    edit->setPlainText(m_map.stateSource(stateId));
    v->addWidget(edit, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    v->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    while (dlg.exec() == QDialog::Accepted) {
        QString err;
        if (m_map.setStateSource(stateId, edit->toPlainText(), &err)) {
            refreshAll();
            statusBar()->showMessage("省份源代码已载入内存；保存项目时写入 history/states。", 7000);
            return;
        }
        QMessageBox::warning(this, "源代码无效", err);
    }
}

void MainWindow::openStateManager()
{
    if (!m_map.loaded) return;
    if (m_map.statesDir.isEmpty()) {
        QMessageBox::warning(this, "没有省份数据",
                             "未找到 history/states 目录。\n请确认游戏目录完整，或地图来自包含 history/states 的 Mod。");
        return;
    }
    StateManagerDialog dlg(&m_map, m_view->selected(), this);
    connect(&dlg, &StateManagerDialog::locate, this, [this](int sid) {
        const StateDef *st = m_map.state(sid);
        if (!st) return;
        qint64 sx = 0, sy = 0;
        int n = 0;
        for (int p : st->provinces) {
            if (m_map.pixelCount(p) <= 0) continue;
            const QPoint c = m_map.provinceCenter(p);
            sx += c.x();
            sy += c.y();
            ++n;
        }
        if (n == 0) return;
        m_view->centerOnWorld(double(sx) / n, double(sy) / n);
        statusBar()->showMessage(QString("省份 %1 — %2（%3 个地块）").arg(sid).arg(st->name).arg(n), 6000);
    });
    connect(&dlg, &StateManagerDialog::locateTile, this, [this](int tid) {
        if (!m_map.defs.contains(tid)) return;
        m_view->setSelected(tid);
        m_view->centerOnProvince(tid);
        updateProvincePanel();
    });
    connect(&dlg, &StateManagerDialog::stateChanged, this, [this](int) {
        m_view->rebuildColors();
        if (m_minimap) m_minimap->rebuild();
        updateProvincePanel();
        updateTitle();
    });
    connect(&dlg, &StateManagerDialog::editRequested, this, [this](int sid) {
        const StateDef *st = m_map.state(sid);
        if (!st) return;
        int tile = -1;
        for (int t : st->provinces) {
            if (m_map.pixelCount(t) > 0) { tile = t; break; }
        }
        if (tile < 0 && !st->provinces.isEmpty()) tile = st->provinces.first();
        if (tile > 0) {
            m_view->setSelected(tile);
            m_view->centerOnProvince(tile);
        }
        if (m_stateEditor) {
            m_stateEditor->setStateId(sid);
            m_stateEditor->setTile(tile);
            m_stateEditor->refresh();
            if (m_tabs) m_tabs->setCurrentIndex(0);
        }
        updateProvincePanel();
    });
    dlg.exec();
    m_view->rebuildColors();
    if (m_minimap) m_minimap->rebuild();
    updateProvincePanel();
    updateTitle();
}

void MainWindow::editStateOfTile()
{
    if (!m_map.loaded) return;
    const int tile = m_view->selected();
    if (tile < 0) {
        showToolMessage("请先选择一个地块。");
        return;
    }
    const ProvinceDef *selDef = m_map.def(tile);
    if (!selDef || selDef->sea || selDef->lake) {
        showToolMessage("海洋地块不能新建或编辑省份。");
        return;
    }
    int sid = m_map.stateIdOf(tile);
    if (sid <= 0) {
        const auto ret = QMessageBox::question(this, "地块不属于省份",
                                              QString("地块 %1 当前不属于任何省份。\n是否新建一个省份并包含它？").arg(tile));
        if (ret != QMessageBox::Yes) return;
        sid = createStateInteractive(QVector<int>() << tile);
        if (sid <= 0) return;
        m_view->rebuildColors();
        if (m_minimap) m_minimap->rebuild();
        updateTitle();
    }
    if (m_stateEditor) {
        m_stateEditor->setStateId(sid);
        m_stateEditor->setTile(tile);
        m_stateEditor->refresh();
        m_stateEditor->setFocus();
        if (m_tabs) m_tabs->setCurrentIndex(0);
    }
    statusBar()->showMessage(QString("在右侧编辑省份 %1").arg(sid), 4000);
}

int MainWindow::createStateInteractive(const QVector<int> &tiles)
{
    if (tiles.isEmpty()) {
        QMessageBox::warning(this, "新建省份失败", "请先选择陆地地块。");
        return 0;
    }
    for (int t : tiles) {
        const ProvinceDef *d = m_map.def(t);
        if (!d || d->sea || d->lake) {
            QMessageBox::warning(this, "新建省份失败", "选中的地块包含海洋地块。");
            return 0;
        }
    }
    int id = m_map.nextStateId();
    QString name = "新省份";
    if (!askIdAndName(this, "新建省份", "省份 ID：", id, "省份名称：", name, &id, &name))
        return 0;
    if (m_map.state(id)) {
        QMessageBox::warning(this, "省份已存在", QString("省份 ID %1 已存在。").arg(id));
        return 0;
    }
    const QString key = QString("STATE_%1").arg(id);
    const int sid = m_map.createState(tiles, key, id);
    if (sid <= 0) {
        QMessageBox::warning(this, "新建省份失败", "无法创建省份，请检查地块是否有效。");
        return 0;
    }
    if (!name.isEmpty()) m_map.setLocalisation(key, name);
    return sid;
}

void MainWindow::newStateFromTile()
{
    if (!m_map.loaded) return;
    if (m_map.statesDir.isEmpty()) {
        QMessageBox::warning(this, "没有省份数据", "未找到 history/states 目录，无法新建省份。");
        return;
    }
    const QVector<int> tiles = selectedTilesForStateEdit();
    if (tiles.isEmpty()) {
        QMessageBox::warning(this, "新建省份失败", "请先选择陆地地块。");
        return;
    }
    for (int t : tiles) {
        const ProvinceDef *d = m_map.def(t);
        if (!d || d->sea || d->lake) {
            QMessageBox::warning(this, "新建省份失败", "选中的地块包含海洋地块，不能在海洋上新建省份。");
            return;
        }
    }
    const int sid = createStateInteractive(tiles);
    if (sid <= 0) return;
    m_view->clearMultiSelection();
    m_view->rebuildColors();
    if (m_minimap) m_minimap->rebuild();
    if (m_stateEditor) {
        m_stateEditor->setStateId(sid);
        m_stateEditor->setTile(m_view->selected());
        m_stateEditor->refresh();
        if (m_tabs) m_tabs->setCurrentIndex(0);
    }
    updateProvincePanel();
    updateTitle();
    statusBar()->showMessage(QString("已新建省份 %1，请在右侧栏编辑属性").arg(sid), 6000);
}

QVector<int> MainWindow::selectedTilesForStateEdit() const
{
    QVector<int> tiles;
    if (m_view) {
        QSet<int> ms = m_view->selectedTiles();
        for (int t : ms) tiles << t;
        std::sort(tiles.begin(), tiles.end());
        if (tiles.isEmpty() && m_view->selected() >= 0) tiles << m_view->selected();
    }
    return tiles;
}

void MainWindow::assignSelectedTilesToState()
{
    if (!m_map.loaded) return;
    const QVector<int> tiles = selectedTilesForStateEdit();
    if (tiles.isEmpty()) {
        showToolMessage("请先选择一个或多个地块（Ctrl+点击可多选）。");
        return;
    }
    QStringList items;
    for (const StateDef &st : m_map.states) {
        const QString owner = m_map.stateOwner(st.id);
        items << QString("%1 — %2（%3 地块%4）")
                     .arg(st.id)
                     .arg(st.name)
                     .arg(st.provinces.size())
                     .arg(owner.isEmpty() ? QString() : QString("，%1").arg(owner));
    }
    bool ok = false;
    const QString sel = QInputDialog::getItem(this, "划入省份",
                                             QString("把 %1 个地块划入哪个省份？").arg(tiles.size()),
                                             items, 0, true, &ok);
    if (!ok || sel.isEmpty()) return;
    const int sid = sel.split(" — ").first().toInt();
    if (!m_map.state(sid)) {
        QMessageBox::warning(this, "无效省份", "请从列表中选择一个省份（保留“ID — 名称”格式）。");
        return;
    }
    m_map.assignTilesToState(tiles, sid);
    m_view->clearMultiSelection();
    m_view->setSelectedState(sid);
    m_view->rebuildColors();
    if (m_minimap) m_minimap->rebuild();
    if (m_stateEditor) {
        m_stateEditor->setTile(tiles.first());
        m_stateEditor->setStateId(sid);
        m_stateEditor->refresh();
        if (m_tabs) m_tabs->setCurrentIndex(0);
    }
    updateProvincePanel();
    updateTitle();
    statusBar()->showMessage(QString("%1 个地块已划入省份 %2").arg(tiles.size()).arg(sid), 6000);
}

void MainWindow::splitSelectedTilesToState()
{
    if (!m_map.loaded) return;
    const QVector<int> tiles = selectedTilesForStateEdit();
    if (tiles.isEmpty()) {
        showToolMessage("请先选择要拆出的地块（Ctrl+点击可多选）。");
        return;
    }
    const int oldId = m_map.stateIdOf(tiles.first());
    if (oldId <= 0) {
        showToolMessage("选中的地块不属于任何省份，请直接用“新建省份”。");
        return;
    }
    for (int t : tiles) {
        if (m_map.stateIdOf(t) != oldId) {
            QMessageBox::warning(this, "跨省份选择",
                                 "选中的地块属于多个省份。请只选择同一个省份内的地块。");
            return;
        }
    }
    for (int t : tiles) {
        const ProvinceDef *d = m_map.def(t);
        if (!d || d->sea || d->lake) {
            QMessageBox::warning(this, "拆分省份失败", "选中的地块包含海洋地块。");
            return;
        }
    }
    const int sid = createStateInteractive(tiles);
    if (sid <= 0) return;
    m_view->clearMultiSelection();
    m_view->setSelectedState(sid);
    m_view->rebuildColors();
    if (m_minimap) m_minimap->rebuild();
    if (m_stateEditor) {
        m_stateEditor->setTile(tiles.first());
        m_stateEditor->setStateId(sid);
        m_stateEditor->refresh();
        if (m_tabs) m_tabs->setCurrentIndex(0);
    }
    updateProvincePanel();
    updateTitle();
    statusBar()->showMessage(QString("已从省份 %1 拆出新省份 %2（%3 个地块）")
                                 .arg(oldId).arg(sid).arg(tiles.size()), 6000);
}

static bool askHistoryTag(QWidget *parent, const QString &title, const QString &what,
                          const QDate &current, QDate *outDate, QString *outTag)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    auto *lay = new QVBoxLayout(&dlg);
    auto *head = new QLabel(what);
    head->setWordWrap(true);
    lay->addWidget(head);

    auto *form = new QFormLayout;
    auto *useNow = new QCheckBox("使用当前日期（默认，无需输入日期）");
    useNow->setChecked(true);
    auto *dateEdit = new QDateEdit(current);
    dateEdit->setCalendarPopup(true);
    dateEdit->setDisplayFormat("yyyy-MM-dd");
    dateEdit->setDateRange(QDate(1936, 1, 1), QDate(1948, 12, 31));
    dateEdit->setEnabled(false);
    auto *tagEdit = new QLineEdit;
    tagEdit->setPlaceholderText("国家 TAG，例如 GER / CHI / JAP");
    tagEdit->setMaxLength(3);
    form->addRow("日期", dateEdit);
    form->addRow(QString(), useNow);
    form->addRow("国家 TAG", tagEdit);
    lay->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    lay->addWidget(buttons);
    QObject::connect(useNow, &QCheckBox::toggled, dateEdit, [dateEdit](bool on) { dateEdit->setEnabled(!on); });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    while (dlg.exec() == QDialog::Accepted) {
        const QString t = tagEdit->text().trimmed().toUpper();
        bool ok = t.size() == 3;
        for (QChar c : t) if (!c.isLetterOrNumber()) ok = false;
        if (!ok) {
            QMessageBox::warning(&dlg, "TAG 无效", "请输入 3 位国家 TAG，例如 GER、CHI、JAP。");
            continue;
        }
        *outTag = t;
        *outDate = useNow->isChecked() ? current : dateEdit->date();
        return true;
    }
    return false;
}

static bool askNewCountry(QWidget *parent, MapData *map, QString *outTag, uint32_t *outColor)
{
    QDialog dlg(parent);
    dlg.setWindowTitle("新建国家");
    auto *v = new QVBoxLayout(&dlg);
    auto *form = new QFormLayout;
    auto *tagEdit = new QLineEdit;
    tagEdit->setMaxLength(3);
    tagEdit->setPlaceholderText("3 位 TAG，例如 ZZZ");
    form->addRow("国家 TAG", tagEdit);
    auto *r = new QSpinBox; r->setRange(0, 255); r->setValue(120);
    auto *g = new QSpinBox; g->setRange(0, 255); g->setValue(160);
    auto *b = new QSpinBox; b->setRange(0, 255); b->setValue(90);
    form->addRow("红", r);
    form->addRow("绿", g);
    form->addRow("蓝", b);
    auto *swatch = new QLabel;
    swatch->setFixedHeight(34);
    swatch->setStyleSheet(QString("background:rgb(%1,%2,%3); border:1px solid #888;").arg(r->value()).arg(g->value()).arg(b->value()));
    form->addRow("颜色预览", swatch);
    v->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    v->addWidget(buttons);
    auto update = [=] {
        swatch->setStyleSheet(QString("background:rgb(%1,%2,%3); border:1px solid #888;")
                                  .arg(r->value()).arg(g->value()).arg(b->value()));
    };
    QObject::connect(r, QOverload<int>::of(&QSpinBox::valueChanged), &dlg, [update](int) { update(); });
    QObject::connect(g, QOverload<int>::of(&QSpinBox::valueChanged), &dlg, [update](int) { update(); });
    QObject::connect(b, QOverload<int>::of(&QSpinBox::valueChanged), &dlg, [update](int) { update(); });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    while (dlg.exec() == QDialog::Accepted) {
        const QString t = tagEdit->text().trimmed().toUpper();
        bool ok = t.size() == 3;
        for (QChar c : t) if (!c.isLetterOrNumber()) ok = false;
        if (!ok) {
            QMessageBox::warning(&dlg, "TAG 无效", "请输入 3 位国家 TAG。");
            continue;
        }
        if (map->countryExists(t)) {
            QMessageBox::warning(&dlg, "TAG 冲突", QString("国家 %1 已存在，请换一个 TAG。").arg(t));
            continue;
        }
        *outTag = t;
        *outColor = qRgb(r->value(), g->value(), b->value());
        return true;
    }
    return false;
}

void MainWindow::showMapContextMenu(int tile, const QPoint &globalPos)
{
    if (!m_map.loaded || tile < 0) return;
    QVector<int> tiles;
    const QSet<int> ms = m_view->selectedTiles();
    if (ms.contains(tile)) {
        for (int t : ms) tiles << t;
        std::sort(tiles.begin(), tiles.end());
    } else {
        tiles << tile;
    }
    const int sid = m_map.stateIdOf(tile);
    int target = m_stateEditor ? m_stateEditor->stateId() : -1;
    if (target <= 0) target = sid;
    const ProvinceDef *ctxDef = m_map.def(tile);
    const bool contextSea = ctxDef && (ctxDef->sea || ctxDef->lake);
    int seaFillZone = contextSea ? m_map.provToRegion.value(tile, 0) : 0;
    if (contextSea && seaFillZone <= 0 && m_seaEditor) seaFillZone = m_seaEditor->zoneId();

    QMenu menu(this);
    QAction *fillAct = menu.addAction(target > 0
                                          ? QString("自动填充相邻的所有空省份（并入省份 %1 — %2）")
                                                .arg(target)
                                                .arg(m_map.stateName(target))
                                          : QString("自动填充相邻的所有空省份（需先选中省份）"));
    fillAct->setEnabled(target > 0 && !contextSea);
    menu.addSeparator();
    QAction *newCountryAct = menu.addAction("新建国家…");
    newCountryAct->setEnabled(!contextSea);
    QAction *randBuildAct = menu.addAction("为此省份生成随机的 3D 建筑物模型座标");
    randBuildAct->setEnabled(sid > 0);
    menu.addSeparator();
    QAction *ownerAct = menu.addAction("设定省份拥有国…");
    QAction *coreAct = menu.addAction("设定省份核心…");
    QAction *ctrlAct = menu.addAction("设定省份控制者…");
    ownerAct->setEnabled(sid > 0);
    coreAct->setEnabled(sid > 0);
    ctrlAct->setEnabled(sid > 0);
    menu.addSeparator();
    QAction *setSeaAct = menu.addAction("根据海域ID设定此地块所属海域…");
    setSeaAct->setEnabled(contextSea);
    QAction *newSeaAct = menu.addAction("新建海域（使用此海洋地块）…");
    newSeaAct->setEnabled(contextSea);
    QAction *fillSeaAct = menu.addAction(seaFillZone > 0
                                             ? QString("自动填充相邻空海域（并入海域 %1）").arg(seaFillZone)
                                             : QString("自动填充相邻空海域（需先选定海域）"));
    fillSeaAct->setEnabled(contextSea && seaFillZone > 0);
    menu.addSeparator();
    QAction *removeAct = menu.addAction(sid > 0 ? QString("将地块移出此省份（%1）").arg(sid)
                                                : QString("将地块移出此省份"));
    removeAct->setEnabled(sid > 0);
    QAction *assignStateAct = menu.addAction("规定此地块归某省份…");
    assignStateAct->setEnabled(!contextSea);
    QAction *sourceAct = menu.addAction("编辑此省份源代码…");
    QAction *deleteStateAct = menu.addAction("删除此省份…");
    sourceAct->setEnabled(sid > 0);
    deleteStateAct->setEnabled(sid > 0);
    QAction *newAct = menu.addAction(tiles.size() > 1 ? QString("在此地块新建省份（含 %1 个选中地块）").arg(tiles.size())
                                                      : QString("在此地块新建省份"));
    newAct->setEnabled(!contextSea);
    QAction *addAct = menu.addAction(target > 0
                                         ? QString("将地块加入选中的省份（%1 — %2）")
                                               .arg(target)
                                               .arg(m_map.stateName(target))
                                         : QString("将地块加入选中的省份"));
    addAct->setEnabled(!contextSea && target > 0 && target != sid);

    QAction *chosen = menu.exec(globalPos);
    if (!chosen) return;

    auto refreshAll = [this, tile] {
        m_view->rebuildColors();
        if (m_minimap) m_minimap->rebuild();
        if (m_stateEditor) {
            m_stateEditor->setTile(tile);
            m_stateEditor->refresh();
        }
        if (m_seaEditor && m_view)
            m_seaEditor->setContext(tile, m_view->selectedTiles());
        updateProvincePanel();
        updateTitle();
    };

    if (chosen == fillSeaAct) {
        if (!contextSea || seaFillZone <= 0) return;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const int n = m_map.fillAdjacentEmptySeaTiles(seaFillZone);
        QApplication::restoreOverrideCursor();
        refreshAll();
        if (m_tabs) m_tabs->setCurrentIndex(1);
        statusBar()->showMessage(n > 0
                                     ? QString("已把 %1 个相邻空海洋地块并入海域 %2").arg(n).arg(seaFillZone)
                                     : QString("没有可并入海域 %1 的相邻空海洋地块").arg(seaFillZone), 6000);
        return;
    }

    if (chosen == fillAct) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const int n = m_map.fillAdjacentEmptyTiles(target);
        QApplication::restoreOverrideCursor();
        refreshAll();
        if (m_tabs) m_tabs->setCurrentIndex(0);
        statusBar()->showMessage(n > 0 ? QString("已把 %1 个相邻空地块并入省份 %2").arg(n).arg(target)
                                       : QString("没有可并入的空地块"), 6000);
        return;
    }

    if (chosen == sourceAct) {
        if (sid > 0) editStateSource(sid);
        return;
    }
    if (chosen == deleteStateAct) {
        if (sid > 0) deleteStateById(sid);
        return;
    }

    if (chosen == setSeaAct) {
        if (!contextSea) return;
        bool ok = false;
        const int id = QInputDialog::getInt(this, "设定地块所属海域", "海域 ID：",
                                            m_map.provToRegion.value(tile, 1),
                                            1, 99999, 1, &ok);
        if (!ok) return;
        const StrategicRegion *r = m_map.region(id);
        if (!r || (!r->naval && !m_map.regionIsNaval(id))) {
            QMessageBox::warning(this, "海域不存在", QString("找不到海域 %1，或该 ID 不是海域。").arg(id));
            return;
        }
        if (!m_map.assignTileToStrategicRegion(tile, id)) {
            QMessageBox::warning(this, "设定失败", "无法把该地块加入指定海域。");
            return;
        }
        refreshAll();
        if (m_tabs) m_tabs->setCurrentIndex(1);
        if (m_seaEditor) m_seaEditor->setContext(tile, m_view->selectedTiles());
        statusBar()->showMessage(QString("已把地块 %1 设定为海域 %2").arg(tile).arg(id), 6000);
        return;
    }

    if (chosen == newSeaAct) {
        if (!contextSea) return;
        int id = m_map.nextStrategicRegionId();
        QString name = "新海域";
        if (!askIdAndName(this, "新建海域", "海域 ID：", id, "海域名称：", name, &id, &name))
            return;
        if (m_map.region(id)) {
            QMessageBox::warning(this, "海域已存在", QString("海域 ID %1 已存在。").arg(id));
            return;
        }
        QString err;
        const int created = m_map.createSeaZone(tile, id, name, &err);
        if (created <= 0) {
            QMessageBox::critical(this, "新建海域失败", err);
            return;
        }
        refreshAll();
        if (m_tabs) m_tabs->setCurrentIndex(1);
        if (m_seaEditor) m_seaEditor->setContext(tile, m_view->selectedTiles());
        statusBar()->showMessage(QString("已新建海域 %1，并加入地块 %2").arg(id).arg(tile), 6000);
        return;
    }

    if (chosen == assignStateAct) {
        if (contextSea) return;
        bool ok = false;
        const int targetId = QInputDialog::getInt(this, "规定此地块归某省份",
                                                  "省份 ID：", target > 0 ? target : sid,
                                                  1, 99999, 1, &ok);
        if (!ok) return;
        if (!m_map.state(targetId)) {
            QMessageBox::warning(this, "省份不存在", QString("找不到省份 %1。").arg(targetId));
            return;
        }
        if (!m_map.assignTilesToState(tiles, targetId)) {
            QMessageBox::warning(this, "划归失败", "无法把地块划归该省份。");
            return;
        }
        refreshAll();
        statusBar()->showMessage(QString("已把 %1 个地块划归省份 %2").arg(tiles.size()).arg(targetId), 6000);
        return;
    }

    if (chosen == newCountryAct) {
        if (contextSea) {
            QMessageBox::warning(this, "不能新建国家", "海洋地块不能作为新建国家的依据。");
            return;
        }
        QString tag;
        uint32_t color = 0;
        if (!askNewCountry(this, &m_map, &tag, &color)) return;
        QString err;
        if (!m_map.createCountry(tag, color, &err)) {
            QMessageBox::critical(this, "新建国家失败", err);
            return;
        }
        QSet<int> sids;
        if (sid > 0) sids.insert(sid);
        for (int t : tiles) {
            const int s = m_map.stateIdOf(t);
            if (s > 0) sids.insert(s);
        }
        for (int s : sids) {
            m_map.setStateOwnerAt(s, tag, m_map.currentDate);
            m_map.setStateControllerAt(s, tag, m_map.currentDate);
            m_map.setStateCoreAt(s, tag, QDate(1936, 1, 1));
        }
        refreshAll();
        if (m_tabs) m_tabs->setCurrentIndex(0);
        statusBar()->showMessage(QString("已新建国家 %1，并把 %2 个省份划入其版图").arg(tag).arg(sids.size()), 6000);
        return;
    }

    if (chosen == randBuildAct) {
        if (sid <= 0) return;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        QString err;
        const int n = m_map.regenerateBuildingsForState(sid, &err);
        const bool ok = err.isEmpty();
        QApplication::restoreOverrideCursor();
        if (m_buildingEditor) m_buildingEditor->refresh();
        refreshAll();
        if (!ok) QMessageBox::warning(this, "写入 buildings.txt 失败", err);
        statusBar()->showMessage(QString("为省份 %1 生成 %2 个随机 3D 建筑坐标（沿海类型只落在沿海地块）")
                                     .arg(sid).arg(n), 6000);
        return;
    }

    if (chosen == ownerAct || chosen == ctrlAct || chosen == coreAct) {
        const QString what = chosen == ownerAct
                                 ? QString("给省份 %1（%2）设定拥有国。").arg(sid).arg(m_map.stateName(sid))
                                 : chosen == ctrlAct
                                       ? QString("给省份 %1（%2）设定实际控制国。").arg(sid).arg(m_map.stateName(sid))
                                       : QString("给省份 %1（%2）设定核心国。").arg(sid).arg(m_map.stateName(sid));
        QDate d;
        QString tag;
        if (!askHistoryTag(this, chosen == ownerAct ? "设定拥有国"
                                                   : chosen == ctrlAct ? "设定控制者" : "设定核心",
                           what, m_map.currentDate, &d, &tag))
            return;
        if (chosen == ownerAct) m_map.setStateOwnerAt(sid, tag, d);
        else if (chosen == ctrlAct) m_map.setStateControllerAt(sid, tag, d);
        else m_map.setStateCoreAt(sid, tag, d);
        refreshAll();
        if (m_tabs) m_tabs->setCurrentIndex(0);
        statusBar()->showMessage(QString("省份 %1：%2 = %3（%4）")
                                     .arg(sid)
                                     .arg(chosen == ownerAct ? "拥有国" : chosen == ctrlAct ? "控制者" : "核心")
                                     .arg(tag)
                                     .arg(d.toString("yyyy-MM-dd")), 6000);
        return;
    }

    if (chosen == removeAct) {
        m_map.removeTilesFromStates(tiles);
        statusBar()->showMessage(QString("已从省份中移出 %1 个地块").arg(tiles.size()), 5000);
    } else if (chosen == newAct) {
        if (contextSea) return;
        const int id = createStateInteractive(tiles);
        if (id <= 0) return;
        m_view->setSelectedState(id);
        if (m_stateEditor) {
            m_stateEditor->setTile(tile);
            m_stateEditor->setStateId(id);
            m_stateEditor->refresh();
            if (m_tabs) m_tabs->setCurrentIndex(0);
        }
        statusBar()->showMessage(QString("已新建省份 %1").arg(id), 5000);
    } else if (chosen == addAct) {
        m_map.assignTilesToState(tiles, target);
        if (m_stateEditor) {
            m_stateEditor->setTile(tile);
            m_stateEditor->setStateId(target);
            m_stateEditor->refresh();
        }
        statusBar()->showMessage(QString("已把 %1 个地块划入省份 %2").arg(tiles.size()).arg(target), 5000);
    }

    refreshAll();
}

void MainWindow::generateBuildings()
{
    if (!m_map.loaded) return;
    GenerateBuildingsDialog dlg(&m_map, this);
    dlg.exec();
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (m_map.dirty) {
        const auto ret = QMessageBox::question(this, "未保存的修改",
                                              "地图有未保存的修改，关闭前保存吗？",
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                                              QMessageBox::Cancel);
        if (ret == QMessageBox::Cancel) {
            e->ignore();
            return;
        }
        if (ret == QMessageBox::Save) saveMap();
    }
    QSettings s("HOI4MapEditor", "MapEditor");
    s.setValue("geometry", saveGeometry());
    s.setValue("lastDir", m_lastDir);
    e->accept();
}
