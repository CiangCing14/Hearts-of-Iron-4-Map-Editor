#pragma once

#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QSet>
#include <QWidget>
#include <functional>

#include "mapdata.h"

class MapView : public QWidget
{
    Q_OBJECT
public:
    enum Tool {
        Select = 0,
        PaintProvince,
        FillProvince,
        Pick,
        PaintTerrain,
        HeightRaise,
        HeightLower,
        HeightSmooth,
        HeightFlatten,
        Pan
    };

    explicit MapView(QWidget *parent = nullptr);

    void setMap(MapData *m);
    MapData *map() const { return m_map; }

    void setTool(Tool t);
    Tool tool() const { return m_tool; }
    void setSelected(int id);
    int selected() const { return m_selected; }
    void setSelectedState(int id);
    int selectedState() const { return m_selectedState; }
    QSet<int> selectedTiles() const { return m_multiTiles; }
    void clearMultiSelection();
    void setBrushRadius(int r);
    int brushRadius() const { return m_radius; }
    void setTerrainIndex(int idx) { m_terrainIndex = idx; }
    int terrainIndex() const { return m_terrainIndex; }
    void setHeightStrength(int s) { m_heightStrength = s; }
    void setMapMode(MapMode m);
    MapMode mapMode() const { return m_mode; }
    void setShowBorders(bool on) { m_borders = on; refresh(); }
    void setShowRivers(bool on) { m_rivers = on; refresh(); }
    void setShadeHeight(bool on) { m_shade = on; refresh(); }
    void setCountryByController(bool on) { m_countryControllers = on; buildIdColors(); refresh(); }
    bool countryByController() const { return m_countryControllers; }

    void fitToView(bool userAction = true);
    void zoomIn() { zoomAt(1.25, rect().center()); }
    void zoomOut() { zoomAt(1 / 1.25, rect().center()); }
    void centerOnProvince(int id);
    void centerOnRegion(int regionId);
    void centerOnWorld(double wx, double wy);
    double zoom() const { return m_zoom; }
    void refresh();
    void rebuildColors() { buildIdColors(); refresh(); }

    QImage minimapImage();          // 1/8 scale snapshot of the province layer
    bool isDirtyRender() const { return !m_valid; }

signals:
    void hoverChanged(int provinceId);
    void selectedChanged(int provinceId);
    void selectedStateChanged(int stateId);
    void multiSelectionChanged(int count);
    void rightClicked(int tileId, const QPoint &globalPos);
    void mapChanged();              // a stroke finished, undo/redo happened...
    void statusText(const QString &text);
    void toolMessage(const QString &text);

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void leaveEvent(QEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void keyReleaseEvent(QKeyEvent *) override;
    void focusOutEvent(QFocusEvent *) override;

private:
    void ensureRender();
    void buildIdColors();
    void clampOrigin();
    double minZoom() const;
    int wrapX(int x) const;
    void invalidate() { m_valid = false; }
    void zoomAt(double factor, const QPoint &anchor);
    QPointF screenToWorld(const QPointF &p) const;
    QPointF worldToScreen(const QPointF &p) const;
public:
    QPointF mapToWorld(const QPointF &p) const { return screenToWorld(p); }
private:
    int provinceAtScreen(int sx, int sy) const;
    void emitStatusAt(const QPoint &pos);

    void paintProvinceAt(const QPointF &world);
    void paintTerrainAt(const QPointF &world);
    void paintHeightAt(const QPointF &world);
    void floodFill(int x, int y);
    void paintCircle(int cx, int cy, int radius, const std::function<void(int, int)> &fn);

    MapData *m_map = nullptr;
    Tool m_tool = Select;
    MapMode m_mode = MapMode::Country;
    int m_selected = -1;
    int m_selectedState = -1;
    QSet<int> m_multiTiles;
    int m_hover = -1;
    int m_radius = 8;
    int m_terrainIndex = 0;
    int m_heightStrength = 4;
    int m_flattenTarget = 96;

    bool m_borders = true;
    bool m_rivers = true;
    bool m_shade = true;
    bool m_countryControllers = true;

    double m_zoom = 0.2;
    QPointF m_origin;               // world coordinate shown at widget (0,0)
    QImage m_buf;
    bool m_valid = false;
    QVector<QRgb> m_idColor;        // per tile id
    QVector<int> m_idState;         // per tile id -> state id (0 = none)
    QVector<int> m_idCountry;       // per tile id -> country index (0 = none)
    QVector<uint8_t> m_idKind;      // per tile id -> 0 land, 1 sea, 2 lake
    std::vector<uint32_t> m_screenIds;  // tile id per screen pixel (render scratch)
    QPoint m_mouse = QPoint(-1, -1);

    bool m_panning = false;
    QPoint m_panStart;
    QPointF m_panOrigin;

    bool m_painting = false;
    bool m_fitPending = false;
    QPointF m_lastPaint;
    bool m_spaceDown = false;
    bool m_qDown = false;
    bool m_eDown = false;
    QSet<int> m_keysDown;
    class QTimer *m_panTimer = nullptr;

    QImage m_mini;
};

class MiniMap : public QWidget
{
    Q_OBJECT
public:
    explicit MiniMap(QWidget *parent = nullptr);
    void setView(MapView *v);
    void rebuild();

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;

private:
    void jumpTo(const QPoint &pos);
    MapView *m_view = nullptr;
    QImage m_img;
};
