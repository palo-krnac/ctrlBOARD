#include "DrawingList.h"

#include <QCoreApplication>
#include <QPaintDevice>
#include <QPaintEngine>
#include <QPolygon>
#include <QPainter>
#include <QSemaphore>
#include <QThreadPool>
#include <QtMath>

#include <algorithm>
#include <cmath>

// Takes what a painter does and writes it into the list, moved to where its transform puts it.
class RecordingEngine : public QPaintEngine {
public:
    explicit RecordingEngine(DrawingList& list) : QPaintEngine(QPaintEngine::PaintEngineFeatures(QPaintEngine::AllFeatures)), m_list(list) {}
    bool begin(QPaintDevice*) override { return true; }
    bool end() override { return true; }
    Type type() const override { return QPaintEngine::User; }

    void updateState(const QPaintEngineState& state) override {
        const DirtyFlags dirty = state.state();
        if (dirty & DirtyPen) m_pen = state.pen();
        if (dirty & DirtyBrush) m_brush = state.brush();
        if (dirty & DirtyTransform) m_transform = state.transform();
        if (dirty & DirtyOpacity) m_opacity = state.opacity();
    }

    void drawPath(const QPainterPath& path) override {
        DrawingList::Item item = begun(DrawingList::Item::Kind::Path);
        item.path = m_transform.map(path);
        item.box = item.path.controlPointRect();
        item.straight = path.elementCount() > 8;
        for (int i = 0; item.straight && i < path.elementCount(); ++i) item.straight = !path.elementAt(i).isCurveTo() && path.elementAt(i).type != QPainterPath::CurveToDataElement;
        add(std::move(item));
    }

    void drawPolygon(const QPointF* points, int count, PolygonDrawMode mode) override {
        if (count < 1) return;
        DrawingList::Item item = begun(mode == PolylineMode ? DrawingList::Item::Kind::Line : mode == ConvexMode ? DrawingList::Item::Kind::Convex : DrawingList::Item::Kind::Polygon);
        item.points.reserve(count);
        for (int i = 0; i < count; ++i) item.points << m_transform.map(points[i]);
        item.rule = mode == WindingMode ? Qt::WindingFill : Qt::OddEvenFill;
        item.box = item.points.boundingRect();
        add(std::move(item));
    }
    void drawPolygon(const QPoint* points, int count, PolygonDrawMode mode) override {
        QPolygonF polygon;
        for (int i = 0; i < count; ++i) polygon << points[i];
        drawPolygon(polygon.constData(), count, mode);
    }

    void drawLines(const QLineF* lines, int count) override {
        for (int i = 0; i < count; ++i) {
            const QPointF ends[2] = {lines[i].p1(), lines[i].p2()};
            drawPolygon(ends, 2, PolylineMode);
        }
    }
    void drawLines(const QLine* lines, int count) override {
        for (int i = 0; i < count; ++i) {
            const QPointF ends[2] = {lines[i].p1(), lines[i].p2()};
            drawPolygon(ends, 2, PolylineMode);
        }
    }
    void drawPoints(const QPointF* points, int count) override {
        for (int i = 0; i < count; ++i) {
            // Not a line without a length: Qt draws nothing for such a one.
            DrawingList::Item item = begun(DrawingList::Item::Kind::Dot);
            item.points << m_transform.map(points[i]);
            item.box = QRectF(item.points[0], QSizeF(0, 0));
            add(std::move(item));
        }
    }
    void drawPoints(const QPoint* points, int count) override {
        for (int i = 0; i < count; ++i) {
            const QPointF at(points[i]);
            drawPoints(&at, 1);
        }
    }
    void drawRects(const QRectF* rects, int count) override {
        for (int i = 0; i < count; ++i) {
            const QPointF corners[4] = {rects[i].topLeft(), rects[i].topRight(), rects[i].bottomRight(), rects[i].bottomLeft()};
            drawPolygon(corners, 4, ConvexMode);
        }
    }
    void drawRects(const QRect* rects, int count) override {
        for (int i = 0; i < count; ++i) {
            const QRectF rect(rects[i]);
            drawRects(&rect, 1);
        }
    }
    void drawEllipse(const QRectF& rect) override {
        QPainterPath path;
        path.addEllipse(rect);
        drawPath(path);
    }
    void drawEllipse(const QRect& rect) override { drawEllipse(QRectF(rect)); }

    void drawPixmap(const QRectF& where, const QPixmap& pixmap, const QRectF& from) override { drawImage(where, pixmap.toImage(), from, Qt::AutoColor); }
    void drawImage(const QRectF& where, const QImage& image, const QRectF& from, Qt::ImageConversionFlags) override {
        DrawingList::Item item = begun(DrawingList::Item::Kind::Picture);
        item.picture = image.copy(from.toAlignedRect());
        // Its corners: where it lies, turned perhaps.
        item.points << m_transform.map(where.topLeft()) << m_transform.map(where.topRight()) << m_transform.map(where.bottomRight()) << m_transform.map(where.bottomLeft());
        item.box = item.points.boundingRect();
        add(std::move(item));
    }

private:
    DrawingList::Item begun(DrawingList::Item::Kind kind) const {
        DrawingList::Item item;
        item.kind = kind;
        item.pen = m_pen;
        item.brush = m_brush;
        item.opacity = m_opacity;
        // The width of the pen grows with the drawing, unless it is one of a fixed width on the screen.
        if (item.pen.style() != Qt::NoPen && !item.pen.isCosmetic() && item.pen.widthF() > 0) {
            item.pen.setWidthF(item.pen.widthF() * std::sqrt(std::abs(m_transform.determinant())));
        }
        return item;
    }
    void add(DrawingList::Item item) {
        if (item.pen.style() == Qt::NoPen && item.brush.style() == Qt::NoBrush && item.kind != DrawingList::Item::Kind::Picture) return;
        const double grow = item.pen.style() == Qt::NoPen ? 0 : item.pen.widthF() * (item.pen.joinStyle() == Qt::MiterJoin ? 1.5 : 0.75);
        // A level or upright line has a box without a surface; it is given one, or nothing would ever meet it.
        item.box = item.box.normalized().adjusted(-grow - 1e-6, -grow - 1e-6, grow + 1e-6, grow + 1e-6);
        m_list.m_bounds = m_list.m_items.empty() ? item.box : m_list.m_bounds.united(item.box);
        m_list.m_items.push_back(std::move(item));
    }

    DrawingList& m_list;
    QPen m_pen{Qt::black};
    QBrush m_brush;
    QTransform m_transform;
    double m_opacity = 1;
};

namespace {

class RecordingDevice : public QPaintDevice {
public:
    explicit RecordingDevice(DrawingList& list) : m_engine(list) {}
    QPaintEngine* paintEngine() const override { return &m_engine; }

protected:
    int metric(PaintDeviceMetric metric) const override {
        switch (metric) {
            case PdmWidth:
            case PdmHeight: return 1 << 20;
            case PdmWidthMM:
            case PdmHeightMM: return 277453;   // at 96 dots per inch
            case PdmNumColors: return 0;
            case PdmDepth: return 32;
            case PdmDpiX:
            case PdmDpiY:
            case PdmPhysicalDpiX:
            case PdmPhysicalDpiY: return 96;
            case PdmDevicePixelRatio: return 1;
            case PdmDevicePixelRatioScaled: return static_cast<int>(QPaintDevice::devicePixelRatioFScale());
            default: return 0;
        }
    }

private:
    mutable RecordingEngine m_engine;
};

// Two sets of threads, neither of them the one Qt shares: Qt fills large areas with that one, also for the window, so
// a long drawing there would hold up the window; and a thread that waits for the bands must not take the place of one
// that draws them.
struct Threads {
    QThreadPool pictures;   // each draws one picture: hands out its bands and waits for them
    QThreadPool bands;
    Threads() {
        pictures.setMaxThreadCount(3);   // the view of the board, the whole board, the sheet
        // Nothing may be drawing any more when the application takes its fonts away.
        qAddPostRoutine([] {
            threads().pictures.waitForDone();
            threads().bands.waitForDone();
        });
    }
    static Threads& threads() {
        static Threads all;
        return all;
    }
};

// A path of straight lines without the points that lie within `reach` of the one before; the ends stay.
QPainterPath thinned(const QPainterPath& path, double reach) {
    QPainterPath result;
    result.setFillRule(path.fillRule());
    const int count = path.elementCount();
    result.reserve(count);
    QPointF last;
    for (int i = 0; i < count; ++i) {
        const QPainterPath::Element at = path.elementAt(i);
        const QPointF point(at.x, at.y);
        if (at.isMoveTo()) {
            result.moveTo(point);
            last = point;
            continue;
        }
        const bool end = i + 1 == count || path.elementAt(i + 1).isMoveTo();
        if (!end && std::abs(point.x() - last.x()) < reach && std::abs(point.y() - last.y()) < reach) continue;
        result.lineTo(point);
        last = point;
    }
    return result;
}

}  // namespace

DrawingList DrawingList::record(const std::function<void(QPainter&)>& paint) {
    DrawingList list;
    {
        RecordingDevice device(list);
        QPainter painter(&device);
        painter.setRenderHint(QPainter::Antialiasing);
        paint(painter);
    }
    return list;
}

namespace {
// Whether the item is made of level and upright lines only: a wire, a pin, a box.
bool square(const QPolygonF& points, bool closed) {
    const qsizetype count = points.size();
    if (count < 2 || count > 5) return false;
    for (qsizetype i = closed ? 0 : 1; i < count; ++i) {
        const QPointF a = points[i == 0 ? count - 1 : i - 1], b = points[i];
        if (std::abs(a.x() - b.x()) > 1e-6 && std::abs(a.y() - b.y()) > 1e-6) return false;
    }
    return true;
}
}  // namespace

void DrawingList::play(QPainter& painter, const QRectF& seen, double pixel, bool crisp) const {
    const bool all = seen.isNull();
    crisp = crisp && pixel > 0;
    const Item* before = nullptr;
    for (const Item& item : m_items) {
        if (!all && !seen.intersects(item.box)) continue;
        if (item.box.width() < 0.3 * pixel && item.box.height() < 0.3 * pixel) continue;
        if (!before || before->opacity != item.opacity) painter.setOpacity(item.opacity);
        // Thin lines: never thinner than a pixel, and level or upright ones laid on whole pixels, not over two halves.
        const bool shape = item.kind == Item::Kind::Line || item.kind == Item::Kind::Convex || item.kind == Item::Kind::Polygon;
        const double wide = shape && crisp && item.pen.style() != Qt::NoPen && !item.pen.isCosmetic() ? item.pen.widthF() / pixel : 0;
        if (wide > 0 && wide < 3.5) {
            const bool onPixels = square(item.points, item.kind != Item::Kind::Line);
            QPen pen = item.pen;
            pen.setWidthF((onPixels ? std::max(1.0, std::round(wide)) : std::max(1.1, wide)) * pixel);
            if (pen.style() == Qt::CustomDashLine) {   // dashes are told in widths of the pen
                QList<qreal> dashes = pen.dashPattern();
                for (qreal& dash : dashes) dash *= item.pen.widthF() / pen.widthF();
                pen.setDashPattern(dashes);
            }
            painter.setPen(pen);
            painter.setBrush(item.brush);
            painter.setRenderHint(QPainter::Antialiasing, !onPixels);
            painter.setOpacity(item.opacity);
            if (item.kind == Item::Kind::Polygon) painter.drawPolygon(item.points, item.rule);
            else if (item.kind == Item::Kind::Convex) painter.drawConvexPolygon(item.points);
            else painter.drawPolyline(item.points);
            painter.setRenderHint(QPainter::Antialiasing, true);
            before = nullptr;
            continue;
        }
        if (item.kind != Item::Kind::Picture) {
            if (!before || before->kind == Item::Kind::Picture || before->pen != item.pen) painter.setPen(item.pen);
            if (!before || before->kind == Item::Kind::Picture || before->brush != item.brush) painter.setBrush(item.brush);
        }
        switch (item.kind) {
            case Item::Kind::Polygon: painter.drawPolygon(item.points, item.rule); break;
            case Item::Kind::Convex: painter.drawConvexPolygon(item.points); break;
            case Item::Kind::Line: painter.drawPolyline(item.points); break;
            case Item::Kind::Dot: painter.drawPoint(item.points[0]); break;
            case Item::Kind::Path:
                // The letters are lines through many points; from far away most of them fall into one pixel.
                painter.drawPath(item.straight ? thinned(item.path, (item.pen.style() == Qt::NoPen ? 0.3 : 0.5) * pixel) : item.path);
                break;
            case Item::Kind::Picture: {
                QTransform place;
                const QPolygonF from(QRectF(QPointF(0, 0), QSizeF(item.picture.size())));
                if (!QTransform::quadToQuad(QPolygonF(from.mid(0, 4)), item.points, place)) break;
                painter.save();
                painter.setTransform(place, true);
                painter.setRenderHint(QPainter::SmoothPixmapTransform);
                painter.drawImage(QPointF(0, 0), item.picture);
                painter.restore();
                break;
            }
        }
        before = &item;
    }
    painter.setOpacity(1);
}

void DrawingList::inBackground(std::function<void()> work) { Threads::threads().pictures.start(std::move(work)); }

void DrawingList::inBands(QImage& image, const std::function<void(QPainter&, const QRectF& band)>& paint) {
    const qreal ratio = image.devicePixelRatio();
    // A few more bands than threads: one is often fuller than another.
    const int threads = std::max(1, Threads::threads().bands.maxThreadCount());
    const int bands = threads == 1 ? 1 : std::clamp(image.height() / 64, 1, threads * 3);
    uchar* bits = image.bits();   // taken once, here: the threads write into it without asking the image
    const qsizetype line = image.bytesPerLine();
    const auto draw = [&, bits, line](int band) {
        const int top = image.height() * band / bands, bottom = image.height() * (band + 1) / bands;
        if (bottom <= top) return;
        QImage part(bits + line * top, image.width(), bottom - top, line, image.format());
        part.setDevicePixelRatio(ratio);
        QPainter painter(&part);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(0, -top / ratio);
        paint(painter, QRectF(0, top / ratio, image.width() / ratio, (bottom - top) / ratio));
    };
    QSemaphore done;
    for (int band = 1; band < bands; ++band) {
        Threads::threads().bands.start([&draw, &done, band] {
            draw(band);
            done.release();
        });
    }
    draw(0);
    done.acquire(bands - 1);
}
