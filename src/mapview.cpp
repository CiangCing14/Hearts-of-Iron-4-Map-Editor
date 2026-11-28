#include "mapview.h"

#include <QApplication>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QPainter>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QKeyEvent>
#include <QTimer>
#include <QtMath>
#include <QVector>
#include <algorithm>
#include <cmath>

static const int SEA_LEVEL = 96;

static inline QRgb mixRgb(QRgb a, QRgb b, double t)
{
    t = qBound(0.0, t, 1.0);
    return qRgb(int(qRed(a) * (1 - t) + qRed(b) * t),
                int(qGreen(a) * (1 - t) + qGreen(b) * t),
                int(qBlue(a) * (1 - t) + qBlue(b) * t));
}

static inline QRgb shade(QRgb c, double f)
{
    return qRgb(qBound(0, int(qRed(c) * f), 255),
                qBound(0, int(qGreen(c) * f), 255),
                qBound(0, int(qBlue(c) * f), 255));
}

static QRgb hashColor(int key, double sat = 0.52, double val = 0.92)
{
    const double h = std::fmod(std::abs(key) * 0.618033988749895, 1.0);
    return QColor::fromHsvF(h, sat, val).rgb();
}

static QRgb heightColor(int h)
{
    if (h < SEA_LEVEL) {
        const double t = h / double(SEA_LEVEL);
        return mixRgb(qRgb(8, 22, 58), qRgb(48, 100, 175), t);
    }
    const double t = qMin(1.0, (h - SEA_LEVEL) / 159.0);
    if (t < 0.55) return mixRgb(qRgb(72, 112, 66), qRgb(166, 152, 100), t / 0.55);
    if (t < 0.85) return mixRgb(qRgb(166, 152, 100), qRgb(214, 208, 190), (t - 0.55) / 0.30);
    return mixRgb(qRgb(214, 208, 190), qRgb(255, 255, 255), (t - 0.85) / 0.15);
}

MapView::MapView(QWidget *parent) : QWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::CrossCursor);
    setMinimumSize(320, 240);
    setAttribute(Qt::WA_OpaquePaintEvent, true);

    m_panTimer = new QTimer(this);
    m_panTimer->setInterval(16);
    qApp->installEventFilter(this);
    connect(m_panTimer, &QTimer::timeout, this, [this] {
        int dx = 0, dy = 0;
        if (m_keysDown.contains(Qt::Key_W) || m_keysDown.contains(Qt::Key_Up)) dy -= 1;
        if (m_keysDown.contains(Qt::Key_S) || m_keysDown.contains(Qt::Key_Down)) dy += 1;
        if (m_keysDown.contains(Qt::Key_A) || m_keysDown.contains(Qt::Key_Left)) dx -= 1;
        if (m_keysDown.contains(Qt::Key_D) || m_keysDown.contains(Qt::Key_Right)) dx += 1;
        if (!dx && !dy) return;
        const double speed = 44.0;
        m_origin += QPointF(dx * speed / m_zoom, dy * speed / m_zoom);
        clampOrigin();
        refresh();
    });
}

void MapView::setMap(MapData *m)
{
    m_map = m;
    m_selected = -1;
    m_selectedState = -1;
    m_multiTiles.clear();
    m_hover = -1;
    m_screenIds.clear();
    m_idColor.clear();
    m_mini = QImage();
    if (m_map) {
        m_map->recomputeStats();
        buildIdColors();
        m_fitPending = true;
        fitToView(false);
    }
    refresh();
}

void MapView::setTool(Tool t)
{
    m_tool = t;
    setCursor(t == Pan ? Qt::OpenHandCursor : Qt::CrossCursor);
    update();
}

void MapView::setSelected(int id)
{
    if (m_selected == id) return;
    m_selected = id;
    refresh();
    emit selectedChanged(id);
}

void MapView::setSelectedState(int id)
{
    if (m_selectedState == id) return;
    m_selectedState = id;
    refresh();
    emit selectedStateChanged(id);
}

void MapView::clearMultiSelection()
{
    if (m_multiTiles.isEmpty()) return;
    m_multiTiles.clear();
    emit multiSelectionChanged(0);
    refresh();
}

void MapView::setBrushRadius(int r)
{
    m_radius = qBound(1, r, 400);
    update();
}

void MapView::setMapMode(MapMode m)
{
    if (m_mode == m) return;
    m_mode = m;
    buildIdColors();
    refresh();
}

void MapView::buildIdColors()
{
    m_idColor.clear();
    m_idState.clear();
    m_idKind.clear();
    m_idCountry.clear();
    if (!m_map) return;
    const int n = m_map->maxId + 1;
    m_idColor.resize(n);
    m_idState.resize(n);
    m_idKind.resize(n);
    m_idCountry.resize(n);
    QSet<int> navalRegionIds;
    for (const StrategicRegion &r : m_map->regions)
        if (m_map->regionIsNaval(r.id)) navalRegionIds.insert(r.id);
    for (int i = 0; i < n; ++i) {
        m_idColor[i] = qRgb(255, 0, 255);
        m_idState[i] = 0;
        m_idKind[i] = 0;
        m_idCountry[i] = 0;
    }
    for (auto it = m_map->defs.constBegin(); it != m_map->defs.constEnd(); ++it) {
        const ProvinceDef &d = it.value();
        if (d.id < 0 || d.id >= n) continue;
        m_idState[d.id] = m_map->stateIdOf(d.id);
        m_idKind[d.id] = d.lake ? 2 : (d.sea ? 1 : 0);
        const QString ownerTag = m_idState[d.id] > 0
                                     ? (m_countryControllers ? m_map->stateController(m_idState[d.id])
                                                             : m_map->stateOwner(m_idState[d.id]))
                                     : QString();
        m_idCountry[d.id] = m_map->countryIdOfTag(ownerTag);
        QRgb c;
        switch (m_mode) {
        case MapMode::Tile:
            c = qRgb(MapData::red(d.color), MapData::green(d.color), MapData::blue(d.color));
            break;
        case MapMode::State: {
            const int sid = m_idState[d.id];
            if (sid > 0) {
                c = hashColor(sid * 131 + 17, 0.50, 0.94);
            } else if (d.lake) {
                c = qRgb(66, 118, 186);
            } else if (d.sea) {
                c = qRgb(34 + (d.id * 7) % 16, 56 + (d.id * 11) % 18, 104 + (d.id * 13) % 26);
            } else {
                c = qRgb(108, 106, 102);   // land that belongs to no state
            }
            break;
        }
        case MapMode::Country: {
            const int cid = m_idCountry[d.id];
            if (cid > 0 && cid <= m_map->countries.size()) {
                const uint32_t col = m_map->countries[cid - 1].color;
                c = qRgb(MapData::red(col), MapData::green(col), MapData::blue(col));
            } else if (d.lake) {
                c = qRgb(66, 118, 186);
            } else if (d.sea) {
                c = qRgb(32 + (d.id * 7) % 14, 54 + (d.id * 11) % 16, 100 + (d.id * 13) % 24);
            } else {
                c = qRgb(104, 102, 98);
            }
            break;
        }
        case MapMode::Terrain: {
            TerrainCategory cat = m_map->categories.value(d.terrain);
            if (cat.name.isEmpty()) c = qRgb(120, 120, 120);
            else c = qRgb(MapData::red(cat.color), MapData::green(cat.color), MapData::blue(cat.color));
            break;
        }
        case MapMode::LandSea:
            c = d.lake ? qRgb(80, 150, 220) : (d.sea ? qRgb(34, 58, 110) : qRgb(176, 190, 128));
            break;
        case MapMode::Continent:
            if (d.sea || d.lake) c = qRgb(38, 62, 110);
            else c = hashColor(d.continent.toInt() * 37 + 11, 0.45, 0.95);
            break;
        case MapMode::Railways: {
            if (d.sea || d.lake) c = qRgb(20, 30, 44);
            else {
                const QColor hc = hashColor(d.id * 17 + 3, 0.25, 0.45);
                c = qRgb(hc.red() / 2 + 25, hc.green() / 2 + 30, hc.blue() / 2 + 22);
            }
            break;
        }
        case MapMode::Strategic:
        case MapMode::Buildings: {
            const int rid = m_map->provToRegion.value(d.id, 0);
            c = rid == 0 ? qRgb(105, 105, 105) : hashColor(rid * 131 + 7, 0.5, 0.95);
            break;
        }
        case MapMode::SupplyArea: {
            if (d.sea || d.lake) c = qRgb(28, 44, 72);
            else {
                const int sid = m_idState[d.id];
                const int aid = sid > 0 ? m_map->supplyAreaOfState(sid) : 0;
                c = aid == 0 ? qRgb(105, 105, 105) : hashColor(aid * 197 + 23, 0.52, 0.95);
            }
            break;
        }
        case MapMode::AirZone: {
            if (d.sea || d.lake) c = qRgb(25, 38, 62);
            else {
                const int rid = m_map->provToRegion.value(d.id, 0);
                c = (rid == 0 || navalRegionIds.contains(rid))
                        ? qRgb(105, 105, 105) : hashColor(rid * 173 + 31, 0.48, 0.95);
            }
            break;
        }
        case MapMode::NavalZone: {
            if (!d.sea && !d.lake) c = qRgb(35, 38, 42);
            else {
                const int rid = m_map->provToRegion.value(d.id, 0);
                c = (rid == 0 || !navalRegionIds.contains(rid))
                        ? qRgb(28, 44, 72) : hashColor(rid * 211 + 43, 0.52, 0.95);
            }
            break;
        }
        case MapMode::Height:
        default:
            c = qRgb(128, 128, 128);
            break;
        }
        m_idColor[d.id] = c;
    }
}

void MapView::fitToView(bool userAction)
{
    if (!m_map || m_map->width <= 0 || width() <= 0) return;
    const double zx = double(width()) / m_map->width;
    const double zy = double(height()) / m_map->height;
    m_zoom = qBound(minZoom(), qMin(zx, zy) * 0.99, 16.0);
    m_origin = QPointF((m_map->width - width() / m_zoom) / 2.0,
                       (m_map->height - height() / m_zoom) / 2.0);
    clampOrigin();
    if (userAction) m_fitPending = false;
    refresh();
}

double MapView::minZoom() const
{
    if (!m_map || m_map->width <= 0 || m_map->height <= 0) return 0.02;
    // Never zoom out past "whole map fits": that keeps the horizontal wrap
    // seamless instead of showing the world twice.
    return qMax(0.005, qMin(double(width()) / m_map->width, double(height()) / m_map->height));
}

void MapView::clampOrigin()
{
    if (!m_map || m_map->width <= 0) return;
    const double w = m_map->width;
    double x = std::fmod(m_origin.x(), w);
    if (x < 0) x += w;
    m_origin.setX(x);
    const double vh = height() / m_zoom;
    if (vh >= m_map->height)
        m_origin.setY((m_map->height - vh) / 2.0);
    else
        m_origin.setY(qBound(0.0, m_origin.y(), double(m_map->height) - vh));
}

int MapView::wrapX(int x) const
{
    if (!m_map || m_map->width <= 0) return x;
    const int w = m_map->width;
    x %= w;
    if (x < 0) x += w;
    return x;
}

void MapView::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    if (m_map && m_fitPending && width() > 10 && height() > 10) fitToView(false);
    else clampOrigin();
}

void MapView::refresh()
{
    m_valid = false;
    update();
}

QPointF MapView::screenToWorld(const QPointF &p) const
{
    return QPointF(m_origin.x() + p.x() / m_zoom, m_origin.y() + p.y() / m_zoom);
}

QPointF MapView::worldToScreen(const QPointF &p) const
{
    return QPointF((p.x() - m_origin.x()) * m_zoom, (p.y() - m_origin.y()) * m_zoom);
}

int MapView::provinceAtScreen(int sx, int sy) const
{
    if (!m_map) return -1;
    const QPointF w = screenToWorld(QPointF(sx, sy));
    return m_map->provinceAt(wrapX(int(std::floor(w.x()))), int(std::floor(w.y())));
}

void MapView::centerOnWorld(double wx, double wy)
{
    m_fitPending = false;
    m_origin = QPointF(wx - width() / (2.0 * m_zoom), wy - height() / (2.0 * m_zoom));
    clampOrigin();
    refresh();
}

void MapView::centerOnProvince(int id)
{
    if (!m_map || !m_map->defs.contains(id)) return;
    const QPoint c = m_map->provinceCenter(id);
    if (m_zoom < 0.6) m_zoom = 0.6;
    centerOnWorld(c.x(), c.y());
}

void MapView::centerOnRegion(int regionId)
{
    if (!m_map) return;
    qint64 sx = 0, sy = 0;
    int n = 0;
    for (const StrategicRegion &r : m_map->regions) {
        if (r.id != regionId) continue;
        for (int p : r.provinces) {
            QPoint c = m_map->provinceCenter(p);
            if (m_map->pixelCount(p) > 0) {
                sx += c.x();
                sy += c.y();
                ++n;
            }
        }
        break;
    }
    if (n == 0) return;
    if (m_zoom < 0.3) m_zoom = 0.4;
    centerOnWorld(double(sx) / n, double(sy) / n);
}

void MapView::zoomAt(double factor, const QPoint &anchor)
{
    if (!m_map) return;
    m_fitPending = false;
    const QPointF before = screenToWorld(anchor);
    m_zoom = qBound(minZoom(), m_zoom * factor, 16.0);
    m_origin = QPointF(before.x() - anchor.x() / m_zoom, before.y() - anchor.y() / m_zoom);
    clampOrigin();
    refresh();
}

void MapView::ensureRender()
{
    const int W = width();
    const int H = height();
    if (!m_map || W <= 0 || H <= 0) return;
    if (m_valid && m_buf.width() == W && m_buf.height() == H) return;

    if (m_idColor.size() != m_map->maxId + 1) buildIdColors();
    m_buf = QImage(W, H, QImage::Format_RGB32);
    m_screenIds.resize(size_t(W) * H);

    const double z = m_zoom;
    const double ox = m_origin.x();
    const double oy = m_origin.y();
    const int mw = m_map->width, mh = m_map->height;

    // ---- pass 1: province id per screen pixel ----
    for (int sy = 0; sy < H; ++sy) {
        double wy = oy + (sy + 0.5) / z;
        int iy = int(std::floor(wy));
        uint32_t *idRow = m_screenIds.data() + size_t(sy) * W;
        if (iy < 0 || iy >= mh) {
            std::fill(idRow, idRow + W, 0xFFFFFFFFu);
            continue;
        }
        const uint32_t *src = m_map->idAt.data() + size_t(iy) * mw;
        for (int sx = 0; sx < W; ++sx) {
            const int ix = wrapX(int(std::floor(ox + (sx + 0.5) / z)));
            idRow[sx] = src[ix];
        }
    }

    // ---- pass 2: shading / colours / borders ----
    const bool heightMode = (m_mode == MapMode::Height);
    for (int sy = 0; sy < H; ++sy) {
        const uint32_t *idRow = m_screenIds.data() + size_t(sy) * W;
        const uint32_t *idNext = (sy + 1 < H) ? idRow + W : nullptr;
        QRgb *dst = reinterpret_cast<QRgb *>(m_buf.scanLine(sy));
        const double wy = oy + (sy + 0.5) / z;
        const int iy = qBound(0, int(wy), mh - 1);
        for (int sx = 0; sx < W; ++sx) {
            const double wx = ox + (sx + 0.5) / z;
            const int ix = wrapX(int(std::floor(wx)));
            const uint32_t id = idRow[sx];
            const size_t pi = size_t(iy) * mw + ix;
            QRgb c;
            if (heightMode) {
                const int h = m_map->heightBmp.idx[pi];
                c = heightColor(h);
                if (ix + 1 < mw && iy + 1 < mh) {
                    const int hr = m_map->heightBmp.idx[pi + 1];
                    const int hd = m_map->heightBmp.idx[pi + mw];
                    double f = 1.0 + (h - hr) * 0.045 + (h - hd) * 0.03;
                    c = shade(c, qBound(0.65, f, 1.35));
                }
            } else if (id == 0xFFFFFFFFu) {
                c = qRgb(24, 24, 28);
            } else {
                c = (int(id) < m_idColor.size()) ? m_idColor[int(id)] : qRgb(255, 0, 255);
                if (m_shade) {
                    const int h = m_map->heightBmp.idx[pi];
                    const double f = qBound(0.45, 0.55 + 0.75 * (h / 255.0), 1.25);
                    c = shade(c, f);
                }
            }

            if (m_rivers && !m_map->riverBmp.idx.empty()) {
                const uint8_t rv = m_map->riverBmp.idx[pi];
                if (rv > 0 && rv < 254) c = mixRgb(c, qRgb(70, 150, 255), 0.75);
            }

            if (m_selectedState > 0 && int(id) < m_idState.size() &&
                m_idState[int(id)] == m_selectedState)
                c = mixRgb(c, qRgb(255, 226, 90), 0.28);
            if (m_multiTiles.contains(int(id)))
                c = mixRgb(c, qRgb(80, 220, 255), 0.38);
            if (m_selected >= 0 && id == uint32_t(m_selected))
                c = mixRgb(c, qRgb(255, 235, 120), 0.35);
            else if (m_hover >= 0 && id == uint32_t(m_hover))
                c = mixRgb(c, qRgb(255, 255, 255), 0.22);

            if (m_borders) {
                bool border = false;
                bool stateBorder = false;
                if (m_mode == MapMode::State) {
                    auto sidOf = [this](uint32_t v) -> int {
                        return (v == 0xFFFFFFFFu || int(v) >= m_idState.size()) ? -1 : m_idState[int(v)];
                    };
                    auto waterOf = [this](uint32_t v) -> int {
                        return (v == 0xFFFFFFFFu || int(v) >= m_idKind.size()) ? -1 : (m_idKind[int(v)] != 0 ? 1 : 0);
                    };
                    auto differs = [&](uint32_t a, uint32_t b) {
                        return sidOf(a) != sidOf(b) || waterOf(a) != waterOf(b);
                    };
                    if (sx + 1 < W && differs(id, idRow[sx + 1])) border = true;
                    else if (idNext && differs(id, idNext[sx])) border = true;
                } else if (m_mode == MapMode::Country) {
                    auto cidOf = [this](uint32_t v) -> int {
                        return (v == 0xFFFFFFFFu || int(v) >= m_idCountry.size()) ? -1 : m_idCountry[int(v)];
                    };
                    auto sidOf = [this](uint32_t v) -> int {
                        return (v == 0xFFFFFFFFu || int(v) >= m_idState.size()) ? -1 : m_idState[int(v)];
                    };
                    auto waterOf = [this](uint32_t v) -> int {
                        return (v == 0xFFFFFFFFu || int(v) >= m_idKind.size()) ? -1 : (m_idKind[int(v)] != 0 ? 1 : 0);
                    };
                    auto strong = [&](uint32_t other) {
                        return cidOf(id) != cidOf(other) || waterOf(id) != waterOf(other);
                    };
                    if (sx + 1 < W && strong(idRow[sx + 1])) border = true;
                    if (!border && idNext && strong(idNext[sx])) border = true;
                } else if (m_mode == MapMode::SupplyArea || m_mode == MapMode::AirZone ||
                           m_mode == MapMode::NavalZone) {
                    auto colOf = [this](uint32_t v) -> QRgb {
                        return (v == 0xFFFFFFFFu || int(v) >= m_idColor.size()) ? qRgb(0, 0, 0)
                                                                                : m_idColor[int(v)];
                    };
                    if (sx + 1 < W && colOf(idRow[sx + 1]) != colOf(id)) border = true;
                    else if (idNext && colOf(idNext[sx]) != colOf(id)) border = true;
                } else {
                    if (sx + 1 < W && idRow[sx + 1] != id) border = true;
                    else if (idNext && idNext[sx] != id) border = true;
                }
                if (border) {
                    const int lum = (qRed(c) * 30 + qGreen(c) * 59 + qBlue(c) * 11) / 100;
                    c = (lum > 110) ? mixRgb(c, qRgb(15, 15, 18), 0.62)
                                    : mixRgb(c, qRgb(235, 235, 240), 0.45);
                } else if (stateBorder) {
                    c = mixRgb(c, qRgb(24, 24, 26), 0.18);
                }
            }

            if (z >= 6.0 && sx % int(std::ceil(z)) == 0) c = shade(c, 0.94);
            dst[sx] = c;
        }
    }
    m_valid = true;
}

void MapView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    if (!m_map || m_map->width <= 0) {
        p.fillRect(rect(), QColor(30, 32, 38));
        p.setPen(QColor(180, 180, 190));
        p.drawText(rect(), Qt::AlignCenter, "尚未加载地图\n文件 → 打开地图目录（选择包含 provinces.bmp 的 map 文件夹）");
        return;
    }
    ensureRender();
    p.drawImage(0, 0, m_buf);

    // ----- dedicated railway view: rails + sleepers -----
    if (m_mode == MapMode::Railways) {
        p.setRenderHint(QPainter::Antialiasing, true);
        for (const Railway &r : m_map->railways) {
            QPolygonF poly;
            for (int t : r.provinces) {
                const QPoint c = m_map->provinceCenter(t);
                if (c.x() < 0) continue;
                poly << worldToScreen(QPointF(c.x() + 0.5, c.y() + 0.5));
            }
            if (poly.size() < 2) continue;
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(10, 10, 10, 255), 10.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(poly);
            p.setPen(QPen(QColor(255, 110, 0, 255), 5.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(poly);
            if (m_zoom > 0.5) {
                p.setPen(QPen(QColor(255, 210, 120, 230), 1.6));
                for (int i = 0; i + 1 < poly.size(); ++i) {
                    const QPointF d = poly[i + 1] - poly[i];
                    const double len = std::hypot(d.x(), d.y());
                    if (len < 1) continue;
                    const QPointF perp(-d.y() / len, d.x() / len);
                    for (double s = 0; s < len; s += 8.0) {
                        const QPointF q = poly[i] + d * (s / len);
                        p.drawLine(q - perp * 4.0, q + perp * 4.0);
                    }
                }
            }
        }
        p.setBrush(QColor(255, 220, 70));
        p.setPen(QPen(QColor(25, 25, 25), 1.5));
        for (const Railway &r : m_map->railways) {
            if (r.provinces.isEmpty()) continue;
            for (int t : {r.provinces.first(), r.provinces.last()}) {
                const QPoint c = m_map->provinceCenter(t);
                if (c.x() < 0) continue;
                p.drawEllipse(worldToScreen(QPointF(c.x() + 0.5, c.y() + 0.5)), 3.5, 3.5);
            }
        }

        // Supply hubs as crate icons: one icon per tile that actually has a
        // supply_node (buildings.txt repeats several model entries per hub).
        const double crate = qBound(7.0, 10.0 * m_zoom, 18.0);
        // One linear pass: count supply_node entries per province id, then
        // recover the real tile from the coordinates for the first entry.
        QHash<int, int> supplyCountByProvince;
        for (const Building &b : m_map->buildings)
            if (b.type == "supply_node") ++supplyCountByProvince[b.province];
        QHash<int, Building> supplyHubs;
        for (const Building &b : m_map->buildings) {
            if (b.type != "supply_node") continue;
            const int ty = m_map->height - 1 - int(std::floor(b.z));
            const int tile = m_map->provinceAt(int(std::floor(b.x)), ty);
            if (tile <= 0 || supplyCountByProvince.value(tile, 0) <= 0) continue;
            if (!supplyHubs.contains(tile)) supplyHubs.insert(tile, b);
        }
        for (auto hit = supplyHubs.constBegin(); hit != supplyHubs.constEnd(); ++hit) {
            const Building &b = hit.value();
            const QPointF baseSc = worldToScreen(
                QPointF(b.x + 0.5, m_map->height - 1 - b.z + 0.5));
            if (baseSc.y() < -crate || baseSc.y() > height() + crate) continue;
            const double period = m_map->width * m_zoom;
            const int k0 = int(std::floor((0.0 - baseSc.x()) / period)) - 1;
            const int k1 = int(std::ceil((width() - baseSc.x()) / period)) + 1;
            for (int k = k0; k <= k1; ++k) {
                const double x = baseSc.x() + k * period;
                if (x < -crate || x > width() + crate) continue;
                const QRectF r(x - crate / 2, baseSc.y() - crate / 2, crate, crate);
                p.setBrush(QColor(170, 118, 62, 245));
                p.setPen(QPen(QColor(55, 34, 14, 245), qMax(1.0, crate * 0.12)));
                p.drawRect(r);
                p.setPen(QPen(QColor(232, 190, 120, 235), qMax(1.0, crate * 0.09)));
                p.drawLine(QPointF(r.left(), r.top() + crate * 0.28),
                           QPointF(r.right(), r.top() + crate * 0.28));
                p.drawLine(QPointF(r.center().x(), r.top() + crate * 0.28),
                           QPointF(r.center().x(), r.bottom()));
                p.drawLine(QPointF(r.left() + crate * 0.16, r.bottom() - crate * 0.16),
                           QPointF(r.right() - crate * 0.16, r.top() + crate * 0.28));
            }
        }
    }

    // ----- building / railway overlay -----
    if (m_mode == MapMode::Buildings) {
        p.setRenderHint(QPainter::Antialiasing, true);
        for (const Railway &r : m_map->railways) {
            QPolygonF poly;
            for (int t : r.provinces) {
                const QPoint c = m_map->provinceCenter(t);
                if (c.x() < 0) continue;
                poly << worldToScreen(QPointF(c.x() + 0.5, c.y() + 0.5));
            }
            if (poly.size() >= 2) {
                p.setPen(QPen(QColor(255, 140, 0, 230), qMax(2.0, 2.0 * m_zoom), Qt::SolidLine, Qt::RoundCap));
                p.drawPolyline(poly);
            }
        }
        for (const Building &b : m_map->buildings) {
            const QPoint c = m_map->provinceCenter(b.province);
            if (c.x() < 0) continue;
            const QPointF s = worldToScreen(QPointF(c.x() + 0.5, c.y() + 0.5));
            if (!rect().contains(s.toPoint())) continue;
            const bool coastal = (b.type == "dockyard" || b.type == "naval_base");
            p.setPen(Qt::NoPen);
            p.setBrush(coastal ? QColor(80, 180, 255) : QColor(255, 215, 80));
            p.drawEllipse(s, 3.0, 3.0);
        }
    }

    // ----- victory points (country view) -----
    if (m_mode == MapMode::Country) {
        p.setRenderHint(QPainter::Antialiasing, true);
        for (const StateDef &st : m_map->states) {
            for (auto it = st.victoryPoints.constBegin(); it != st.victoryPoints.constEnd(); ++it) {
                const QPoint c = m_map->provinceCenter(it.key());
                if (c.x() < 0 || c.y() < 0) continue;
                const double r = 6.0 + qMin(6.0, it.value() * 0.35);
                const QPointF baseSc = worldToScreen(QPointF(c.x() + 0.5, c.y() + 0.5));
                if (baseSc.y() < -20 || baseSc.y() > height() + 20) continue;
                const double period = m_map->width * m_zoom;
                const int k0 = int(std::floor((0.0 - baseSc.x()) / period)) - 1;
                const int k1 = int(std::ceil((width() - baseSc.x()) / period)) + 1;
                for (int k = k0; k <= k1; ++k) {
                    QPointF sc = baseSc;
                    sc.setX(baseSc.x() + k * period);
                    if (sc.x() < -20 || sc.x() > width() + 20) continue;
                    QPolygonF star;
                    for (int k = 0; k < 10; ++k) {
                        const double ang = -M_PI / 2.0 + k * M_PI / 5.0;
                        const double rad = (k % 2 == 0) ? r : r * 0.45;
                        star << sc + QPointF(std::cos(ang) * rad, std::sin(ang) * rad);
                    }
                    p.setBrush(QColor(255, 212, 64, 245));
                    p.setPen(QPen(QColor(70, 45, 0, 235), 1.5));
                    p.drawPolygon(star);
                    if (m_zoom > 0.9) {
                        p.setPen(QColor(40, 30, 10));
                        QFont f = p.font();
                        f.setPointSizeF(7.5);
                        f.setBold(true);
                        p.setFont(f);
                        p.drawText(QRectF(sc.x() - 18, sc.y() + 4, 36, 14),
                                   Qt::AlignHCenter | Qt::AlignTop, QString::number(it.value()));
                    }
                }
            }
        }
    }

    // ----- brush cursor -----
    const bool paintTool = (m_tool == PaintProvince || m_tool == PaintTerrain ||
                            m_tool == HeightRaise || m_tool == HeightLower ||
                            m_tool == HeightSmooth || m_tool == HeightFlatten);
    if (paintTool && m_mouse.x() >= 0 && rect().contains(m_mouse)) {
        const double r = m_radius * m_zoom;
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(0, 0, 0, 180), 3));
        p.drawEllipse(QPointF(m_mouse), r, r);
        p.setPen(QPen(QColor(255, 255, 255, 230), 1, Qt::DashLine));
        p.drawEllipse(QPointF(m_mouse), r, r);
    }
}

void MapView::mousePressEvent(QMouseEvent *e)
{
    if (!m_map) return;
    setFocus();
    if (e->button() == Qt::RightButton) {
        const QPointF w = screenToWorld(e->pos());
        const int x = wrapX(int(std::floor(w.x())));
        const int y = int(std::floor(w.y()));
        if (y >= 0 && y < m_map->height) {
            const int id = m_map->provinceAt(x, y);
            emit rightClicked(id, mapToGlobal(e->pos()));
        }
        return;
    }
    if (e->button() == Qt::LeftButton && m_eDown && m_tool == Select) {
        const QPointF w = screenToWorld(e->pos());
        const int x = wrapX(int(std::floor(w.x())));
        const int y = int(std::floor(w.y()));
        if (y >= 0 && y < m_map->height) {
            const int id = m_map->provinceAt(x, y);
            const ProvinceDef *d = m_map->def(id);
            if (d && (d->sea || d->lake) && m_map->provToRegion.value(id, 0) > 0) {
                setSelected(id);
                m_map->removeTileFromStrategicRegions(id);
                rebuildColors();
                emit mapChanged();
                emit toolMessage(QString("地块 %1 已移出海域（E+左键）").arg(id));
            }
        }
        return;
    }
    if (e->button() == Qt::LeftButton && m_qDown && m_tool == Select) {
        const QPointF w = screenToWorld(e->pos());
        const int x = wrapX(int(std::floor(w.x())));
        const int y = int(std::floor(w.y()));
        if (y >= 0 && y < m_map->height) {
            const int id = m_map->provinceAt(x, y);
            if (id > 0 && m_map->stateIdOf(id) > 0) {
                setSelected(id);
                m_map->removeTilesFromStates(QVector<int>() << id);
                rebuildColors();
                emit mapChanged();
                emit toolMessage(QString("地块 %1 已移出省份（Q+左键）").arg(id));
            }
        }
        return;
    }
    if (e->button() == Qt::MiddleButton ||
        (e->button() == Qt::LeftButton && (m_spaceDown || m_tool == Pan))) {
        m_panning = true;
        m_panStart = e->pos();
        m_panOrigin = m_origin;
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (e->button() != Qt::LeftButton) return;

    if (m_mode == MapMode::Country) {
        for (const StateDef &st : m_map->states) {
            for (auto it = st.victoryPoints.constBegin(); it != st.victoryPoints.constEnd(); ++it) {
                const QPoint c = m_map->provinceCenter(it.key());
                if (c.x() < 0) continue;
                const QPointF baseSc = worldToScreen(QPointF(c.x() + 0.5, c.y() + 0.5));
                const double period = m_map->width * m_zoom;
                const int k0 = int(std::floor((0.0 - baseSc.x()) / period)) - 1;
                const int k1 = int(std::ceil((width() - baseSc.x()) / period)) + 1;
                for (int k = k0; k <= k1; ++k) {
                    QPointF sc = baseSc;
                    sc.setX(baseSc.x() + k * period);
                    if (QLineF(sc, e->pos()).length() <= 10.0) {
                        setSelected(it.key());
                        return;
                    }
                }
            }
        }
    }

    const QPointF w = screenToWorld(e->pos());
    const int x = wrapX(int(std::floor(w.x())));
    const int y = int(std::floor(w.y()));
    if (y < 0 || y >= m_map->height) return;

    switch (m_tool) {
    case Select:
    case Pick: {
        const int id = m_map->provinceAt(x, y);
        if (id >= 0) setSelected(id);
        if (e->modifiers() & Qt::ControlModifier) {
            if (id >= 0) {
                if (m_multiTiles.contains(id)) m_multiTiles.remove(id);
                else m_multiTiles.insert(id);
            }
        } else if (!m_multiTiles.isEmpty()) {
            m_multiTiles.clear();
        }
        emit multiSelectionChanged(m_multiTiles.size());
        if (m_mode == MapMode::Country) {
            const int sid = m_map->stateIdOf(id);
            setSelectedState(sid > 0 ? sid : -1);
        }
        refresh();
        break;
    }
    case PaintProvince: {
        if (m_selected < 0 || !m_map->defs.contains(m_selected)) {
            emit toolMessage("请先选择一个地块，再使用地块刷。");
            break;
        }
        m_map->beginStroke(EditLayer::Province, QString("绘制地块 %1").arg(m_selected));
        m_painting = true;
        m_lastPaint = w;
        paintProvinceAt(w);
        break;
    }
    case FillProvince: {
        if (m_selected < 0 || !m_map->defs.contains(m_selected)) {
            emit toolMessage("请先选择一个地块，再使用填充工具。");
            break;
        }
        const int target = m_map->provinceAt(x, y);
        if (target == m_selected) break;
        m_map->beginStroke(EditLayer::Province, QString("填充为地块 %1").arg(m_selected));
        floodFill(x, y);
        m_map->endStroke();
        emit mapChanged();
        break;
    }
    case PaintTerrain: {
        m_map->beginStroke(EditLayer::Terrain, "绘制地形");
        m_painting = true;
        m_lastPaint = w;
        paintTerrainAt(w);
        break;
    }
    case HeightRaise:
    case HeightLower:
    case HeightSmooth:
    case HeightFlatten: {
        m_flattenTarget = m_map->heightBmp.idx[size_t(y) * m_map->width + x];
        m_map->beginStroke(EditLayer::Height, "编辑高度图");
        m_painting = true;
        m_lastPaint = w;
        paintHeightAt(w);
        break;
    }
    default:
        break;
    }
}

void MapView::mouseMoveEvent(QMouseEvent *e)
{
    m_mouse = e->pos();
    if (m_panning) {
        const QPoint d = e->pos() - m_panStart;
        m_origin = QPointF(m_panOrigin.x() - d.x() / m_zoom, m_panOrigin.y() - d.y() / m_zoom);
        clampOrigin();
        refresh();
        return;
    }
    if (!m_map) return;

    const QPointF w = screenToWorld(e->pos());
    if (m_painting) {
        const double dist = std::hypot(w.x() - m_lastPaint.x(), w.y() - m_lastPaint.y());
        const int steps = qMax(1, int(dist / qMax(1.0, m_radius * 0.35)));
        for (int i = 1; i <= steps; ++i) {
            const double t = double(i) / steps;
            const QPointF p(m_lastPaint.x() + (w.x() - m_lastPaint.x()) * t,
                            m_lastPaint.y() + (w.y() - m_lastPaint.y()) * t);
            if (m_tool == PaintProvince) paintProvinceAt(p);
            else if (m_tool == PaintTerrain) paintTerrainAt(p);
            else paintHeightAt(p);
        }
        m_lastPaint = w;
    }

    const int id = m_map->provinceAt(wrapX(int(std::floor(w.x()))), int(std::floor(w.y())));
    if (id != m_hover) {
        m_hover = id;
        refresh();
        emit hoverChanged(id);
    }
    emitStatusAt(e->pos());
    update();
}

void MapView::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_panning && (e->button() == Qt::MiddleButton ||
                      e->button() == Qt::LeftButton)) {
        m_panning = false;
        setCursor(m_tool == Pan ? Qt::OpenHandCursor : Qt::CrossCursor);
        return;
    }
    if (m_painting && e->button() == Qt::LeftButton) {
        m_painting = false;
        m_map->endStroke();
        emit mapChanged();
    }
}

void MapView::wheelEvent(QWheelEvent *e)
{
    if (!m_map) return;
    const int dy = e->angleDelta().y();
    if (dy == 0) return;
    zoomAt(dy > 0 ? 1.25 : 1 / 1.25, e->pos());
    e->accept();
}

void MapView::leaveEvent(QEvent *)
{
    m_mouse = QPoint(-1, -1);
    if (m_hover != -1) {
        m_hover = -1;
        refresh();
        emit hoverChanged(-1);
    }
}

bool MapView::eventFilter(QObject *obj, QEvent *ev)
{
    Q_UNUSED(obj);
    if (!m_map || !isVisible()) return false;
    if (ev->type() != QEvent::KeyPress && ev->type() != QEvent::KeyRelease)
        return false;
    auto *ke = static_cast<QKeyEvent *>(ev);
    const int k = ke->key();
    if (k != Qt::Key_W && k != Qt::Key_A && k != Qt::Key_S && k != Qt::Key_D)
        return false;
    if (ke->modifiers() != Qt::NoModifier) return false;
    if (QApplication::activeModalWidget()) return false;
    QWidget *fw = QApplication::focusWidget();
    if (fw && (qobject_cast<QLineEdit *>(fw) || qobject_cast<QTextEdit *>(fw) ||
               qobject_cast<QPlainTextEdit *>(fw) || qobject_cast<QAbstractSpinBox *>(fw)))
        return false;
    if (QComboBox *cb = qobject_cast<QComboBox *>(fw))
        if (cb->isEditable()) return false;
    if (ev->type() == QEvent::KeyPress) {
        m_keysDown.insert(k);
        if (!m_panTimer->isActive()) m_panTimer->start();
    } else {
        m_keysDown.remove(k);
        if (m_keysDown.isEmpty() && m_panTimer) m_panTimer->stop();
    }
    return true;
}

void MapView::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Q) {
        m_qDown = true;
        return;
    }
    if (e->key() == Qt::Key_E) {
        m_eDown = true;
        return;
    }
    if (e->key() == Qt::Key_Space) {
        m_spaceDown = true;
        setCursor(Qt::OpenHandCursor);
        return;
    }
    const int k = e->key();
    if (e->modifiers() == Qt::NoModifier &&
        (k == Qt::Key_W || k == Qt::Key_A || k == Qt::Key_S || k == Qt::Key_D ||
         k == Qt::Key_Up || k == Qt::Key_Down || k == Qt::Key_Left || k == Qt::Key_Right)) {
        m_keysDown.insert(k);
        if (!m_panTimer->isActive()) m_panTimer->start();
        e->accept();
        return;
    }
    QWidget::keyPressEvent(e);
}

void MapView::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Q) {
        m_qDown = false;
        return;
    }
    if (e->key() == Qt::Key_E) {
        m_eDown = false;
        return;
    }
    if (e->key() == Qt::Key_Space) {
        m_spaceDown = false;
        setCursor(m_tool == Pan ? Qt::OpenHandCursor : Qt::CrossCursor);
        return;
    }
    m_keysDown.remove(e->key());
    if (m_keysDown.isEmpty() && m_panTimer) m_panTimer->stop();
    QWidget::keyReleaseEvent(e);
}

void MapView::focusOutEvent(QFocusEvent *e)
{
    m_keysDown.clear();
    if (m_panTimer) m_panTimer->stop();
    QWidget::focusOutEvent(e);
}

void MapView::paintCircle(int cx, int cy, int radius, const std::function<void(int, int)> &fn)
{
    if (!m_map) return;
    const int r = qMax(0, radius);
    const int y0 = qMax(0, cy - r), y1 = qMin(m_map->height - 1, cy + r);
    const int x0 = qMax(0, cx - r), x1 = qMin(m_map->width - 1, cx + r);
    const int r2 = r * r;
    for (int y = y0; y <= y1; ++y) {
        const int dy = y - cy;
        const int span = int(std::sqrt(double(qMax(0, r2 - dy * dy))));
        const int xs = qMax(x0, cx - span), xe = qMin(x1, cx + span);
        for (int x = xs; x <= xe; ++x) fn(wrapX(x), y);
    }
}

void MapView::paintProvinceAt(const QPointF &world)
{
    if (!m_map || m_selected < 0) return;
    paintCircle(wrapX(int(std::floor(world.x()))), int(std::floor(world.y())), m_radius,
                [&](int x, int y) {
                    m_map->setProvincePixel(uint32_t(y) * m_map->width + x, m_selected);
                });
    refresh();
}

void MapView::paintTerrainAt(const QPointF &world)
{
    if (!m_map) return;
    paintCircle(wrapX(int(std::floor(world.x()))), int(std::floor(world.y())), m_radius,
                [&](int x, int y) {
                    m_map->setTerrainPixel(uint32_t(y) * m_map->width + x, m_terrainIndex);
                });
    refresh();
}

void MapView::paintHeightAt(const QPointF &world)
{
    if (!m_map) return;
    const int cx = wrapX(int(std::floor(world.x())));
    const int cy = int(std::floor(world.y()));
    const int r = qMax(1, m_radius);
    const double strength = qBound(1, m_heightStrength, 40);
    const int mode = m_tool;
    paintCircle(cx, cy, r, [&](int x, int y) {
        const size_t i = size_t(y) * m_map->width + x;
        int h = m_map->heightBmp.idx[i];
        const double d = std::hypot(double(x - cx), double(y - cy));
        const double falloff = qBound(0.0, 1.0 - d / r, 1.0);
        if (mode == HeightRaise) {
            m_map->setHeightPixel(uint32_t(i), h + int(strength * falloff + 0.5));
        } else if (mode == HeightLower) {
            m_map->setHeightPixel(uint32_t(i), h - int(strength * falloff + 0.5));
        } else if (mode == HeightSmooth) {
            int sum = 0, n = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = qBound(0, x + dx, m_map->width - 1);
                    const int ny = qBound(0, y + dy, m_map->height - 1);
                    sum += m_map->heightBmp.idx[size_t(ny) * m_map->width + nx];
                    ++n;
                }
            const double avg = double(sum) / n;
            const double k = 0.55 * falloff;
            m_map->setHeightPixel(uint32_t(i), int(h * (1 - k) + avg * k));
        } else if (mode == HeightFlatten) {
            const double k = 0.45 * falloff;
            m_map->setHeightPixel(uint32_t(i), int(h * (1 - k) + m_flattenTarget * k));
        }
    });
    refresh();
}

void MapView::floodFill(int x, int y)
{
    if (!m_map) return;
    const int w = m_map->width, h = m_map->height;
    const uint32_t target = m_map->idAt[size_t(y) * w + x];
    const int newId = m_selected;
    if (target == uint32_t(newId)) return;
    std::vector<int> stack;
    stack.reserve(4096);
    stack.push_back(y * w + x);
    while (!stack.empty()) {
        const int idx = stack.back();
        stack.pop_back();
        if (m_map->idAt[size_t(idx)] != target) continue;
        m_map->setProvincePixel(uint32_t(idx), newId);
        const int py = idx / w;
        const int px = idx % w;
        const int left = (px == 0) ? w - 1 : px - 1;
        const int right = (px == w - 1) ? 0 : px + 1;
        const int cand[4] = {py * w + left, py * w + right,
                             py > 0 ? (py - 1) * w + px : -1,
                             py + 1 < h ? (py + 1) * w + px : -1};
        for (int k = 0; k < 4; ++k) {
            if (cand[k] < 0) continue;
            if (m_map->idAt[size_t(cand[k])] == target) stack.push_back(cand[k]);
        }
    }
    refresh();
}

void MapView::emitStatusAt(const QPoint &pos)
{
    if (!m_map) return;
    const QPointF w = screenToWorld(pos);
    const int x = wrapX(int(std::floor(w.x())));
    const int y = int(std::floor(w.y()));
    if (y < 0 || y >= m_map->height) {
        emit statusText(QString("x=%1 y=%2  （地图外）").arg(x).arg(y));
        return;
    }
    const size_t i = size_t(y) * m_map->width + x;
    const int id = int(m_map->idAt[i]);
    const int ti = m_map->terrainBmp.idx[i];
    const int hh = m_map->heightBmp.idx[i];
    QString reg, st;
    if (m_map->provToRegion.contains(id)) reg = " · 战略区 " + m_map->regionName(m_map->provToRegion.value(id));
    const int sid = m_map->stateIdOf(id);
    if (sid > 0) st = " · 省份 " + m_map->stateName(sid);
    emit statusText(QString("x=%1 y=%2 · 地块 %3%4 · 地形 %5（索引 %6） · 高度 %7%8")
                        .arg(x).arg(y).arg(id).arg(st)
                        .arg(m_map->terrainNameAtIndex(ti)).arg(ti).arg(hh).arg(reg));
}

QImage MapView::minimapImage()
{
    if (!m_map) return QImage();
    if (m_idColor.isEmpty()) buildIdColors();
    const int s = 8;
    const int mw = (m_map->width + s - 1) / s;
    const int mh = (m_map->height + s - 1) / s;
    QImage img(mw, mh, QImage::Format_RGB32);
    for (int y = 0; y < mh; ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(img.scanLine(y));
        const int sy = qMin(m_map->height - 1, y * s + s / 2);
        for (int x = 0; x < mw; ++x) {
            const int sx = qMin(m_map->width - 1, x * s + s / 2);
            const int id = int(m_map->idAt[size_t(sy) * m_map->width + sx]);
            row[x] = (id >= 0 && id < m_idColor.size()) ? m_idColor[id] : qRgb(255, 0, 255);
        }
    }
    return img;
}

// ---------------------------------------------------------------------------
// MiniMap
// ---------------------------------------------------------------------------
MiniMap::MiniMap(QWidget *parent) : QWidget(parent)
{
    setMinimumHeight(70);
    setCursor(Qt::CrossCursor);
    setToolTip("小地图：点击或拖动跳转");
}

void MiniMap::setView(MapView *v)
{
    m_view = v;
    if (v) {
        connect(v, &MapView::mapChanged, this, &MiniMap::rebuild);
        connect(v, &MapView::selectedChanged, this, [this](int) { update(); });
    }
    rebuild();
}

void MiniMap::rebuild()
{
    if (!m_view || !m_view->map()) {
        m_img = QImage();
        update();
        return;
    }
    m_img = m_view->minimapImage();
    update();
}

void MiniMap::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(20, 22, 26));
    if (m_img.isNull() || !m_view || !m_view->map()) {
        p.setPen(QColor(140, 140, 150));
        p.drawText(rect(), Qt::AlignCenter, "小地图");
        return;
    }
    const QRect r = rect().adjusted(0, 0, -1, -1);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.drawImage(r, m_img);

    MapData *m = m_view->map();
    const double z = m_view->zoom();
    if (z <= 0) return;
    const QPointF tl = m_view->mapToWorld(QPointF(0, 0));
    const QPointF br = m_view->mapToWorld(QPointF(m_view->width(), m_view->height()));
    const double spanX = br.x() - tl.x();
    const double ry = tl.y() / m->height * r.height();
    const double rh = (br.y() - tl.y()) / m->height * r.height();
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 220, 80), 1.5));
    if (spanX >= m->width) {
        p.drawRect(QRectF(0, ry, r.width(), rh));
    } else {
        const double rx = tl.x() / m->width * r.width();
        const double rw = spanX / m->width * r.width();
        p.drawRect(QRectF(rx, ry, rw, rh));
        if (rx + rw > r.width() + 0.5)
            p.drawRect(QRectF(0, ry, rx + rw - r.width(), rh));
    }
}

void MiniMap::jumpTo(const QPoint &pos)
{
    if (!m_view || !m_view->map() || width() <= 0 || height() <= 0) return;
    const double fx = double(pos.x()) / width();
    const double fy = double(pos.y()) / height();
    m_view->centerOnWorld(fx * m_view->map()->width, fy * m_view->map()->height);
}

void MiniMap::mousePressEvent(QMouseEvent *e)
{
    jumpTo(e->pos());
}

void MiniMap::mouseMoveEvent(QMouseEvent *e)
{
    if (e->buttons() & Qt::LeftButton) jumpTo(e->pos());
}
