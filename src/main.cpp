#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QPalette>
#include <QStyleFactory>
#include <QTimer>
#include <cmath>
#include <cstdio>

#include "buildingsgen.h"
#include "dialogs.h"
#include "mainwindow.h"
#include "mapdata.h"
#include "mapview.h"

static quint64 fnv1a(const void *data, size_t n, quint64 h = 1469598103934665603ULL)
{
    const unsigned char *p = static_cast<const unsigned char *>(data);
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static quint64 mapChecksum(MapData &m)
{
    quint64 h = fnv1a(m.idAt.data(), m.idAt.size() * sizeof(uint32_t));
    h = fnv1a(m.terrainBmp.idx.data(), m.terrainBmp.idx.size(), h);
    h = fnv1a(m.heightBmp.idx.data(), m.heightBmp.idx.size(), h);
    return h;
}

static void applyDarkTheme(QApplication &app)
{
    app.setStyle(QStyleFactory::create("Fusion"));
    QPalette p;
    p.setColor(QPalette::Window, QColor(45, 46, 50));
    p.setColor(QPalette::WindowText, QColor(230, 230, 235));
    p.setColor(QPalette::Base, QColor(30, 31, 35));
    p.setColor(QPalette::AlternateBase, QColor(40, 41, 46));
    p.setColor(QPalette::ToolTipBase, QColor(30, 31, 35));
    p.setColor(QPalette::ToolTipText, QColor(230, 230, 235));
    p.setColor(QPalette::Text, QColor(230, 230, 235));
    p.setColor(QPalette::Button, QColor(55, 56, 62));
    p.setColor(QPalette::ButtonText, QColor(230, 230, 235));
    p.setColor(QPalette::BrightText, Qt::red);
    p.setColor(QPalette::Link, QColor(90, 160, 240));
    p.setColor(QPalette::Highlight, QColor(70, 110, 170));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Disabled, QPalette::Text, QColor(130, 130, 138));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(130, 130, 138));
    p.setColor(QPalette::Disabled, QPalette::WindowText, QColor(130, 130, 138));
    app.setPalette(p);
}

static int runSelfTest(const QString &mapDir, const QString &outDir)
{
    int failures = 0;
    auto check = [&](bool ok, const QString &what) {
        std::printf("[%s] %s\n", ok ? " OK " : "FAIL", qPrintable(what));
        if (!ok) ++failures;
    };

    MapData map;
    QElapsedTimer t;
    t.start();
    QString err;
    if (!map.load(mapDir, &err)) {
        std::printf("load failed: %s\n", qPrintable(err));
        return 1;
    }
    std::printf("load: %lld ms\n", (long long)t.elapsed());
    std::printf("map %dx%d, %d defs, %d terrain variants, %d regions, %d continents\n",
                map.width, map.height, int(map.defs.size()), map.terrainEntries.size(),
                map.regions.size(), map.continents.size());
    for (const QString &w : map.loadWarnings) std::printf("warning: %s\n", qPrintable(w));

    check(map.width > 0 && map.height > 0, "尺寸有效");
    check(!map.defs.isEmpty(), QString("解析到 %1 个省份定义").arg(map.defs.size()));
    check(!map.terrainEntries.isEmpty(), QString("解析到 %1 种地形变体").arg(map.terrainEntries.size()));
    check(!map.regions.isEmpty(), QString("解析到 %1 个战略区").arg(map.regions.size()));
    int eventCount = 0;
    for (const StateDef &st : map.states) eventCount += st.events.size();
    std::printf("states: %d, countries: %d, dated owner events: %d, date: %s\n",
                map.states.size(), map.countries.size(), eventCount,
                qPrintable(map.currentDate.toString("yyyy-MM-dd")));
    check(!map.states.isEmpty(), QString("解析到 %1 个省份（history/states）").arg(map.states.size()));
    check(!map.countries.isEmpty(), QString("解析到 %1 个国家及颜色").arg(map.countries.size()));

    auto owners1936 = map.ownersAt(QDate(1936, 1, 1));
    auto owners1939 = map.ownersAt(QDate(1939, 12, 31));
    int changedOwners = 0;
    for (auto it = owners1936.constBegin(); it != owners1936.constEnd(); ++it)
        if (owners1939.value(it.key()) != it.value()) ++changedOwners;
    for (auto it = owners1939.constBegin(); it != owners1939.constEnd(); ++it)
        if (!owners1936.contains(it.key())) ++changedOwners;
    auto ctrl1938 = map.controllersAt(QDate(1938, 12, 31));
    auto own1938 = map.ownersAt(QDate(1938, 12, 31));
    std::printf("1938-12-31 Shandong 597: owner=%s controller=%s\n",
                qPrintable(own1938.value(597)), qPrintable(ctrl1938.value(597)));
    check(own1938.value(597) == "CHI" && ctrl1938.value(597) == "JAP",
          "1938 年山东：所有 CHI / 实际控制 JAP（中日战争局势）");
    std::printf("ownership 1936 -> 1939 changed states: %d\n", changedOwners);
    check(changedOwners > 0, QString("按日期重放国家领土（%1 个省份发生变化）").arg(changedOwners));

    // history/states editing test on a temporary copy (never touches the game files)
    const QString tempStates = QDir::homePath() + "/.hermes/cache/scratch/states_selftest";
    QDir(tempStates).removeRecursively();
    QDir().mkpath(tempStates);
    int testState = map.states.isEmpty() ? -1 : map.states.first().id;
    const StateDef *tst = map.state(testState);
    if (tst && !tst->file.isEmpty()) {
        const QString fn = QFileInfo(tst->file).fileName();
        QFile::copy(tst->file, QDir(tempStates).filePath(fn));
        map.statesDir = tempStates;
        map.setStateOwnerAt(testState, "GER", QDate(1940, 6, 1));
        map.setStateControllerAt(testState, "POL", QDate(1940, 6, 1));
        map.setStateCoreAt(testState, "POL", QDate(1940, 6, 1));
        QString serr;
        const bool saved = map.saveStates(&serr);
        check(saved, QString("写入临时 history/states（%1）").arg(serr));
        QFile pf(QDir(tempStates).filePath(fn));
        QString text;
        if (pf.open(QIODevice::ReadOnly)) text = QString::fromUtf8(pf.readAll());
        check(text.contains("1940.6.1") && text.contains("owner = GER") && text.contains("controller = POL")
                  && text.contains("add_core_of = POL"),
              "日期块写入 state history（1940.6.1 owner/controller/core）");

    }

    const quint64 original = mapChecksum(map);

    // choose a land province with a reasonable amount of pixels
    int pid = -1;
    for (int id : map.ids()) {
        const ProvinceDef *d = map.def(id);
        if (d && !d->sea && !d->lake && map.pixelCount(id) > 500) {
            pid = id;
            break;
        }
    }
    check(pid >= 0, QString("找到测试省份 %1").arg(pid));

    const int newId = map.createProvince();
    check(newId > map.maxId - 1 && map.defs.contains(newId), QString("新建省份 %1 成功").arg(newId));

    const QPoint c = map.provinceCenter(pid);
    map.beginStroke(EditLayer::Province, "selftest paint");
    int painted = 0;
    for (int dy = -8; dy <= 8; ++dy)
        for (int dx = -8; dx <= 8; ++dx) {
            const int x = c.x() + dx, y = c.y() + dy;
            if (x < 0 || y < 0 || x >= map.width || y >= map.height) continue;
            const size_t i = size_t(y) * map.width + x;
            if (int(map.idAt[i]) != pid) continue;
            map.setProvincePixel(uint32_t(i), newId);
            ++painted;
        }
    map.endStroke();
    check(painted > 0, QString("绘制了 %1 个像素").arg(painted));
    check(map.pixelCount(newId) == painted, "统计随绘制更新");
    const quint64 edited = mapChecksum(map);
    check(edited != original, "编辑后校验和改变");

    map.undo();
    check(mapChecksum(map) == original, "撤销恢复原始数据");
    map.redo();
    check(mapChecksum(map) == edited, "重做恢复编辑结果");
    map.undo();

    // validation
    const auto issues = map.validate();
    int errs = 0, warns = 0;
    for (const auto &i : issues) {
        if (i.severity == "错误") ++errs;
        else if (i.severity == "警告") ++warns;
    }
    std::printf("validate: %d issues (%d errors, %d warnings)\n", issues.size(), errs, warns);
    for (int i = 0; i < qMin(issues.size(), 8); ++i)
        std::printf("  %s [%d] %s\n", qPrintable(issues[i].severity), issues[i].province,
                    qPrintable(issues[i].text));
    check(errs == 0, "校验没有错误");

    // decorative building coordinate generator (buildings.txt format)
    {
        QStringList blines;
        int bprov = 0;
        const int bn = generateBuildingLines(&map, QStringList{"industrial_complex", "air_base"}, 2,
                                             20, true, 42, &blines, &bprov);
        std::printf("buildings generated: %d lines in %d provinces\n", bn, bprov);
        check(bn > 0 && bprov > 0, QString("生成装饰建筑坐标（%1 条）").arg(bn));
        bool fmtOk = (blines.size() == bn);
        for (const QString &ln : blines) {
            const QStringList p = ln.split(';');
            if (p.size() != 7) { fmtOk = false; break; }
            bool ok1 = false, ok2 = false, ok3 = false;
            const int pid = p[0].toInt(&ok1);
            const double x = p[2].toDouble(&ok2);
            const double hgt = p[3].toDouble(&ok3);
            const double z = p[4].toDouble();
            if (!ok1 || !ok2 || !ok3 || !map.defs.contains(pid)) { fmtOk = false; break; }
            const int ix = int(x), iz = int(z);
            if (ix < 0 || ix >= map.width || iz < 0 || iz >= map.height) { fmtOk = false; break; }
            const size_t idx = size_t(map.height - 1 - iz) * map.width + ix;
            if (int(map.idAt[idx]) != pid) { fmtOk = false; break; }
            const double expect = map.heightBmp.idx[idx] * 0.1;
            if (std::abs(expect - hgt) > 0.011) { fmtOk = false; break; }
        }
        check(fmtOk, "建筑坐标字段、省份归属与高度换算正确");
    }

    // save + reload round trip
    QDir(outDir).removeRecursively();
    QDir().mkpath(outDir);
    t.restart();
    QString saveErr;
    if (!map.saveTo(outDir, false, &saveErr)) {
        std::printf("save failed: %s\n", qPrintable(saveErr));
        return 1;
    }
    std::printf("save: %lld ms to %s\n", (long long)t.elapsed(), qPrintable(outDir));

    MapData round;
    t.restart();
    if (!round.load(outDir, &err)) {
        std::printf("reload failed: %s\n", qPrintable(err));
        return 1;
    }
    std::printf("reload: %lld ms\n", (long long)t.elapsed());
    check(round.width == map.width && round.height == map.height, "尺寸往返一致");
    check(round.idAt == map.idAt, "省份栅格往返一致");
    check(round.terrainBmp.idx == map.terrainBmp.idx, "地形栅格往返一致");
    check(round.heightBmp.idx == map.heightBmp.idx, "高度栅格往返一致");
    check(round.defs.size() == map.defs.size(), QString("定义数量一致 (%1)").arg(round.defs.size()));
    int mismatched = 0;
    for (auto it = map.defs.constBegin(); it != map.defs.constEnd(); ++it) {
        const ProvinceDef *r = round.def(it.key());
        if (!r || r->color != it->color || r->sea != it->sea || r->lake != it->lake ||
            r->terrain != it->terrain || r->continent != it->continent)
            ++mismatched;
    }
    check(mismatched == 0, QString("definition.csv 往返一致（%1 个不一致）").arg(mismatched));

    for (const char *f : {"provinces.bmp", "definition.csv", "terrain.bmp", "heightmap.bmp", "rivers.bmp"}) {
        const QString p = QDir(outDir).filePath(f);
        check(QFileInfo::exists(p), QString("输出 %1 存在（%2 字节）").arg(f).arg(QFileInfo(p).size()));
    }

    std::printf("\n%s (%d failures)\n", failures == 0 ? "SELFTEST PASSED" : "SELFTEST FAILED", failures);
    return failures == 0 ? 0 : 2;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("HOI4 Map Editor");
    app.setOrganizationName("HOI4MapEditor");
    applyDarkTheme(app);

    QString mapDir, shotPath, outDir;
    int initialMode = -1;
    int centerProv = -1;
    QDate initialDate;
    int stateDialogId = -1;
    int fillTestState = -1;
    bool selftest = false;
    const QStringList args = app.arguments();
    for (int i = 1; i < args.size(); ++i) {
        const QString &a = args[i];
        if (a == "--map" && i + 1 < args.size()) mapDir = args[++i];
        else if (a == "--shot" && i + 1 < args.size()) shotPath = args[++i];
        else if (a == "--out" && i + 1 < args.size()) outDir = args[++i];
        else if (a == "--mode" && i + 1 < args.size()) initialMode = args[++i].toInt();
        else if (a == "--province" && i + 1 < args.size()) centerProv = args[++i].toInt();
        else if (a == "--date" && i + 1 < args.size()) initialDate = QDate::fromString(args[++i], "yyyy-MM-dd");
        else if (a == "--selftest") selftest = true;
        else if (a == "--statedialog" && i + 1 < args.size()) stateDialogId = args[++i].toInt();
        else if (a == "--filltest" && i + 1 < args.size()) fillTestState = args[++i].toInt();
        else if (!a.startsWith("-") && mapDir.isEmpty()) mapDir = a;
    }
    if (mapDir.isEmpty())
        mapDir = "/home/a/.steam/debian-installation/steamapps/common/Hearts of Iron IV/map";
    if (outDir.isEmpty())
        outDir = QDir::homePath() + "/.hermes/cache/scratch/hoi4_map_selftest";

    if (selftest) return runSelfTest(mapDir, outDir);

    if (fillTestState > 0) {
        MapData m;
        QString e;
        if (!m.load(mapDir, &e)) { std::fprintf(stderr, "%s\n", qPrintable(e)); return 1; }
        qint64 empties = 0;
        for (int y = 0; y < m.height; ++y)
            for (int x = 0; x < m.width; ++x) {
                const int id = m.provinceAt(x, y);
                const ProvinceDef *d = m.def(id);
                if (d && !d->sea && !d->lake && m.stateIdOf(id) == 0) ++empties;
            }
        std::printf("empty land pixels: %lld\n", (long long)empties);
        int unowned = 0;
        QStringList sample;
        for (const StateDef &st : m.states) {
            if (m.stateOwner(st.id).isEmpty()) {
                ++unowned;
                if (sample.size() < 12) sample << QString("%1:%2").arg(st.id).arg(st.name);
            }
        }
        std::printf("unowned states: %d  %s\n", unowned, qPrintable(sample.join(", ")));
        QElapsedTimer t; t.start();
        const int n = m.fillAdjacentEmptyTiles(fillTestState);
        std::printf("fill state %d -> %d tiles in %lld ms\n", fillTestState, n, (long long)t.elapsed());
        return 0;
    }

    if (stateDialogId > 0) {
        MapData m;
        QString e;
        if (!m.load(mapDir, &e)) return 1;
        StatePropertiesDialog dlg(&m, stateDialogId, 597, nullptr);
        QTimer::singleShot(300, &dlg, [&dlg] { dlg.accept(); });
        dlg.exec();
        std::printf("state dialog ok, states=%d\n", int(m.states.size()));
        return 0;
    }

    MainWindow w;
    w.resize(1500, 950);
    if (QFileInfo::exists(QDir(mapDir).filePath("provinces.bmp")) ||
        QFileInfo::exists(QDir(mapDir).filePath("map/provinces.bmp"))) {
        w.openMapFolder(mapDir, true);
    }
    if (initialMode >= 0 && initialMode <= 12) w.setMapModeIndex(initialMode);
    if (initialDate.isValid()) w.applyDate(initialDate);
    w.show();

    if (!shotPath.isEmpty()) {
        QTimer::singleShot(1200, &app, [&] {
            if (centerProv >= 0 && w.mapView()) {
                w.mapView()->setSelected(centerProv);
                w.mapView()->centerOnProvince(centerProv);
            }
            const QPixmap pm = w.grab();
            const bool ok = pm.save(shotPath);
            std::printf("%s %s\n", ok ? "screenshot saved:" : "screenshot FAILED:",
                        qPrintable(shotPath));
            app.quit();
        });
    }
    return app.exec();
}
