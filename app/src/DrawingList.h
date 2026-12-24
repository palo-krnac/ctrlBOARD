#pragma once

#include <QBrush>
#include <QImage>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QRectF>

#include <functional>
#include <vector>

// What was painted, written down once as shapes in the coordinates it was painted in, and drawn from there as often
// as the view changes: only what the window shows, by as many threads as there are processors. A QPicture plays all
// of itself every time, in one thread.
class DrawingList {
public:
    // Everything `paint` draws, with antialiasing. Texts become their outlines.
    static DrawingList record(const std::function<void(QPainter&)>& paint);

    // Draws what touches `seen` (the list's coordinates; null: all). Things much smaller than a pixel are left out:
    // `pixel` is the size of one in those coordinates.
    void play(QPainter& painter, const QRectF& seen, double pixel, bool crisp = false) const;

    QRectF bounds() const { return m_bounds; }
    bool isEmpty() const { return m_items.empty(); }

    // The picture `paint` draws into an image, in level bands side by side in several threads. `paint` gets a painter
    // whose coordinates are those of the whole image (in pixels of the widget) and the band it is to fill.
    static void inBands(QImage& image, const std::function<void(QPainter&, const QRectF& band)>& paint);

    // Runs `work`, the drawing of one picture, beside the window.
    static void inBackground(std::function<void()> work);

private:
    friend class RecordingEngine;
    struct Item {
        enum class Kind { Polygon, Convex, Line, Dot, Path, Picture } kind = Kind::Polygon;
        QRectF box;
        QPolygonF points;
        QPainterPath path;
        QImage picture;
        QPen pen;
        QBrush brush;
        double opacity = 1;
        bool straight = false;   // a path of many points without a curve
        Qt::FillRule rule = Qt::OddEvenFill;
    };
    std::vector<Item> m_items;
    QRectF m_bounds;
};
