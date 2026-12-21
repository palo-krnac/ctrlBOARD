#include "Folders.h"
#include "GerberViewer.h"
#include "ctrlboard/io/Outputs.h"
#include <QDir>
#include <QRegularExpression>

#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineF>
#include <QKeyEvent>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

using ctrlboard::io::GerberImage;

GerberCanvas::GerberCanvas(QWidget* parent) : QWidget(parent) {
    setMinimumSize(480, 360);
}

void GerberCanvas::setLayers(std::vector<Layer> layers) {
    m_layers = std::move(layers);
    m_fitted = true;
    fit();
}

void GerberCanvas::fit() {
    bool any = false;
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    for (const Layer& layer : m_layers) {
        if (layer.image.empty()) continue;
        const double lx0 = static_cast<double>(layer.image.min.x) / 1e6, ly0 = static_cast<double>(layer.image.min.y) / 1e6;
        const double lx1 = static_cast<double>(layer.image.max.x) / 1e6, ly1 = static_cast<double>(layer.image.max.y) / 1e6;
        x0 = any ? std::min(x0, lx0) : lx0, y0 = any ? std::min(y0, ly0) : ly0;
        x1 = any ? std::max(x1, lx1) : lx1, y1 = any ? std::max(y1, ly1) : ly1;
        any = true;
    }
    if (any && x1 > x0 && y1 > y0) {
        m_scale = std::min((width() - 40) / (x1 - x0), (height() - 40) / (y1 - y0));
        m_centreX = (x0 + x1) / 2;
        m_centreY = (y0 + y1) / 2;
    }
    update();
}

void GerberCanvas::resizeEvent(QResizeEvent*) {
    if (m_fitted) fit();
}

void GerberCanvas::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(rect(), QColor(0x10, 0x14, 0x1b));
    painter.setRenderHint(QPainter::Antialiasing);
    // Millimetres, Y up, the centre of the picture in the middle of the window.
    painter.translate(width() / 2.0, height() / 2.0);
    painter.scale(m_scale, -m_scale);
    painter.translate(-m_centreX, -m_centreY);
    const auto mm = [](ctrlboard::core::Point p) { return QPointF(static_cast<double>(p.x) / 1e6, static_cast<double>(p.y) / 1e6); };
    const QColor ground(0x10, 0x14, 0x1b);
    for (const Layer& layer : m_layers) {
        if (!layer.shown) continue;
        QColor colour = layer.colour;
        colour.setAlpha(190);
        for (const GerberImage::Region& region : layer.image.regions) {
            QPolygonF area;
            for (ctrlboard::core::Point p : region.corners) area << mm(p);
            painter.setPen(Qt::NoPen);
            painter.setBrush(region.clear ? ground : colour);
            painter.drawPolygon(area);
        }
        painter.setBrush(Qt::NoBrush);
        for (const GerberImage::Stroke& stroke : layer.image.strokes) {
            // A stroke thinner than a pixel is still seen.
            const double width = std::max(static_cast<double>(stroke.width) / 1e6, 1.0 / m_scale);
            painter.setPen(QPen(stroke.clear ? ground : colour, width, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(mm(stroke.a), mm(stroke.b));
        }
        painter.setPen(Qt::NoPen);
        for (const GerberImage::Flash& flash : layer.image.flashes) {
            painter.setBrush(flash.clear ? ground : colour);
            const double w = std::max(static_cast<double>(flash.width) / 1e6, 2.0 / m_scale), h = std::max(static_cast<double>(flash.height) / 1e6, 2.0 / m_scale);
            const QRectF box(mm(flash.at) - QPointF(w / 2, h / 2), QSizeF(w, h));
            if (flash.kind == GerberImage::Flash::Kind::Rect) {
                painter.drawRect(box);
            } else {
                const double round = std::min(w, h) / 2;
                painter.drawRoundedRect(box, round, round);
            }
        }
    }
    if (m_measuring && m_measurePoints > 0) {
        // The length that is measured: drawn in pixels over the picture.
        painter.resetTransform();
        const QColor mark(0xff, 0xd5, 0x4a);
        painter.setPen(QPen(mark, 1.5));
        painter.setBrush(Qt::NoBrush);
        const QPointF a = toScreen(m_measureA);
        painter.drawLine(a - QPointF(6, 0), a + QPointF(6, 0));
        painter.drawLine(a - QPointF(0, 6), a + QPointF(0, 6));
        if (m_measurePoints > 1) {
            const QPointF b = toScreen(m_measureB);
            painter.drawLine(b - QPointF(6, 0), b + QPointF(6, 0));
            painter.drawLine(b - QPointF(0, 6), b + QPointF(0, 6));
            painter.drawLine(a, b);
            painter.drawText((a + b) / 2 + QPointF(8, -8), QStringLiteral("%1 mm").arg(measuredMm(), 0, 'f', 3));
        }
    }
}

QPointF GerberCanvas::toScreen(ctrlboard::core::Point point) const {
    return {width() / 2.0 + (static_cast<double>(point.x) / 1e6 - m_centreX) * m_scale,
            height() / 2.0 - (static_cast<double>(point.y) / 1e6 - m_centreY) * m_scale};
}

ctrlboard::core::Point GerberCanvas::toPicture(QPointF screen) const {
    return {static_cast<ctrlboard::core::Coord>(std::llround((m_centreX + (screen.x() - width() / 2.0) / m_scale) * 1e6)),
            static_cast<ctrlboard::core::Coord>(std::llround((m_centreY - (screen.y() - height() / 2.0) / m_scale) * 1e6))};
}

// The middle of a pad or a drill, an end of a stroke or a corner of a filled area of a shown file within
// eight pixels; failing that the nearest place on the edge of a pad, a stroke or a filled area within
// six; else the place itself.
ctrlboard::core::Point GerberCanvas::snapped(QPointF screen) const {
    using ctrlboard::core::Coord;
    using ctrlboard::core::Point;
    const Point here = toPicture(screen);
    Point best = here;
    double nearest = 8.0;
    const auto offer = [&](Point p) {
        const double far = QLineF(toScreen(p), screen).length();
        if (far <= nearest) {
            nearest = far;
            best = p;
        }
    };
    for (const Layer& layer : m_layers) {
        if (!layer.shown) continue;
        for (const GerberImage::Flash& flash : layer.image.flashes) offer(flash.at);
        for (const GerberImage::Stroke& stroke : layer.image.strokes) {
            offer(stroke.a);
            offer(stroke.b);
        }
        for (const GerberImage::Region& region : layer.image.regions) {
            for (Point corner : region.corners) offer(corner);
        }
    }
    if (!(best == here)) return best;

    // Edges. Each shape says the place on its edge nearest to the cursor.
    nearest = 6.0;
    const double hx = static_cast<double>(here.x), hy = static_cast<double>(here.y);
    const auto place = [](double x, double y) { return Point{static_cast<Coord>(std::llround(x)), static_cast<Coord>(std::llround(y))}; };
    // On the outline of a line drawn `half` wide from a to b (a circle when a and b are one point).
    const auto onCapsule = [&](Point a, Point b, double half) {
        const double dx = static_cast<double>(b.x - a.x), dy = static_cast<double>(b.y - a.y), length2 = dx * dx + dy * dy;
        double t = length2 > 0 ? ((hx - static_cast<double>(a.x)) * dx + (hy - static_cast<double>(a.y)) * dy) / length2 : 0;
        t = std::clamp(t, 0.0, 1.0);
        const double px = static_cast<double>(a.x) + dx * t, py = static_cast<double>(a.y) + dy * t;
        const double away = std::hypot(hx - px, hy - py);
        if (away <= 0 || half <= 0) return;
        offer(place(px + (hx - px) / away * half, py + (hy - py) / away * half));
    };
    const auto onSegment = [&](Point a, Point b) {
        const double dx = static_cast<double>(b.x - a.x), dy = static_cast<double>(b.y - a.y), length2 = dx * dx + dy * dy;
        if (length2 <= 0) return;
        const double t = std::clamp(((hx - static_cast<double>(a.x)) * dx + (hy - static_cast<double>(a.y)) * dy) / length2, 0.0, 1.0);
        offer(place(static_cast<double>(a.x) + dx * t, static_cast<double>(a.y) + dy * t));
    };
    for (const Layer& layer : m_layers) {
        if (!layer.shown) continue;
        for (const GerberImage::Flash& flash : layer.image.flashes) {
            const Coord w = flash.width / 2, h = flash.height / 2;
            if (flash.kind == GerberImage::Flash::Kind::Circle) {
                onCapsule(flash.at, flash.at, static_cast<double>(w));
            } else if (flash.kind == GerberImage::Flash::Kind::Obround) {
                // A line between the middles of its two round ends, as wide as its narrow side.
                const Coord reach = std::abs(w - h);
                const Point a = w >= h ? Point{flash.at.x - reach, flash.at.y} : Point{flash.at.x, flash.at.y - reach};
                const Point b = w >= h ? Point{flash.at.x + reach, flash.at.y} : Point{flash.at.x, flash.at.y + reach};
                onCapsule(a, b, static_cast<double>(std::min(w, h)));
            } else {
                const Point corners[4] = {{flash.at.x - w, flash.at.y - h}, {flash.at.x + w, flash.at.y - h}, {flash.at.x + w, flash.at.y + h}, {flash.at.x - w, flash.at.y + h}};
                for (const Point& corner : corners) offer(corner);
                for (int side = 0; side < 4; ++side) onSegment(corners[side], corners[(side + 1) % 4]);
            }
        }
        for (const GerberImage::Stroke& stroke : layer.image.strokes) onCapsule(stroke.a, stroke.b, static_cast<double>(stroke.width) / 2);
        for (const GerberImage::Region& region : layer.image.regions) {
            for (std::size_t corner = 0; corner < region.corners.size(); ++corner) onSegment(region.corners[corner], region.corners[(corner + 1) % region.corners.size()]);
        }
    }
    return best;
}

double GerberCanvas::measuredMm() const {
    if (m_measurePoints < 2) return 0;
    return std::hypot(static_cast<double>(m_measureB.x - m_measureA.x), static_cast<double>(m_measureB.y - m_measureA.y)) / 1e6;
}

void GerberCanvas::setMeasuring(bool on) {
    m_measuring = on;
    m_measurePoints = 0;
    setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
    if (on) setFocus();
    tellMeasure();
    update();
}

void GerberCanvas::tellMeasure() {
    if (!m_measuring) {
        emit measured(QString());
    } else if (m_measurePoints == 0) {
        emit measured(tr("Click the first point."));
    } else if (m_measurePoints == 1) {
        emit measured(tr("X %1  Y %2 mm. Click the second point.").arg(static_cast<double>(m_measureA.x) / 1e6, 0, 'f', 3).arg(static_cast<double>(m_measureA.y) / 1e6, 0, 'f', 3));
    } else {
        emit measured(tr("Length %1 mm (along X %2, along Y %3)")
                          .arg(measuredMm(), 0, 'f', 3)
                          .arg(std::abs(static_cast<double>(m_measureB.x - m_measureA.x)) / 1e6, 0, 'f', 3)
                          .arg(std::abs(static_cast<double>(m_measureB.y - m_measureA.y)) / 1e6, 0, 'f', 3));
    }
}

void GerberCanvas::mouseReleaseEvent(QMouseEvent* event) {
    // A click, not the end of dragging the picture.
    if (!m_measuring || event->button() != Qt::LeftButton || (event->pos() - m_pressedAt).manhattanLength() > 3) return;
    const ctrlboard::core::Point at = snapped(event->position());
    if (m_measurePoints == 1) {
        m_measureB = at;
        m_measurePoints = 2;
    } else {
        m_measureA = at;
        m_measurePoints = 1;
    }
    tellMeasure();
    update();
}

void GerberCanvas::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && m_measuring && m_measurePoints > 0) {
        m_measurePoints = 0;
        tellMeasure();
        update();
        return;
    }
    QWidget::keyPressEvent(event);
}

void GerberCanvas::wheelEvent(QWheelEvent* event) {
    m_fitted = false;
    // The point under the cursor stays where it is.
    const QPointF at = event->position() - QPointF(width() / 2.0, height() / 2.0);
    const double wx = m_centreX + at.x() / m_scale, wy = m_centreY - at.y() / m_scale;
    m_scale = std::clamp(m_scale * std::pow(1.0015, event->angleDelta().y()), 0.5, 5000.0);
    m_centreX = wx - at.x() / m_scale;
    m_centreY = wy + at.y() / m_scale;
    update();
}

void GerberCanvas::mousePressEvent(QMouseEvent* event) {
    m_from = event->pos();
    m_pressedAt = event->pos();
}

void GerberCanvas::mouseMoveEvent(QMouseEvent* event) {
    if (!(event->buttons() & (Qt::LeftButton | Qt::MiddleButton))) return;
    const QPoint delta = event->pos() - m_from;
    m_from = event->pos();
    m_fitted = false;
    m_centreX -= delta.x() / m_scale;
    m_centreY += delta.y() / m_scale;
    update();
}

GerberViewer::GerberViewer(QWidget* parent) : QDialog(parent) {
    setObjectName(QStringLiteral("gerberViewer"));
    setWindowTitle(tr("Gerber Viewer"));
    resize(1000, 680);
    auto* outer = new QHBoxLayout(this);
    auto* side = new QVBoxLayout;
    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("layers"));
    m_list->setMaximumWidth(280);
    side->addWidget(m_list, 1);
    m_note = new QLabel(this);
    m_note->setObjectName(QStringLiteral("note"));
    m_note->setWordWrap(true);
    m_note->setMaximumWidth(280);
    side->addWidget(m_note);
    auto* open = new QPushButton(tr("Open Files..."), this);
    auto* whole = new QPushButton(tr("Show All"), this);
    auto* measure = new QPushButton(tr("Measure"), this);
    measure->setObjectName(QStringLiteral("measure"));
    measure->setCheckable(true);
    m_length = new QLabel(this);
    m_length->setObjectName(QStringLiteral("length"));
    m_length->setWordWrap(true);
    m_length->setMaximumWidth(280);
    m_length->setTextInteractionFlags(Qt::TextSelectableByMouse);
    side->addWidget(measure);
    side->addWidget(m_length);
    side->addWidget(open);
    side->addWidget(whole);
    outer->addLayout(side);
    m_canvas = new GerberCanvas(this);
    outer->addWidget(m_canvas, 1);
    connect(open, &QPushButton::clicked, this, [this] { openFiles(); });
    connect(whole, &QPushButton::clicked, this, [this] { m_canvas->fit(); });
    connect(measure, &QPushButton::toggled, this, [this](bool on) { m_canvas->setMeasuring(on); });
    connect(m_canvas, &GerberCanvas::measured, m_length, &QLabel::setText);
    connect(m_list, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        const int row = m_list->row(item);
        if (row >= 0 && row < static_cast<int>(m_canvas->layers().size())) {
            m_canvas->layers()[static_cast<std::size_t>(row)].shown = item->checkState() == Qt::Checked;
            m_canvas->update();
        }
    });
}

void GerberViewer::setFiles(const std::map<std::string, std::string>& files) {
    static const QColor colours[] = {QColor(0xe0, 0x7b, 0x39), QColor(0x2a, 0xa1, 0x98), QColor(0x9b, 0x6b, 0xdf), QColor(0x4c, 0xaf, 0x50), QColor(0xf1, 0xf1, 0xea),
                                     QColor(0xd6, 0x45, 0x45), QColor(0x4c, 0xc2, 0xff), QColor(0xe5, 0xc0, 0x4b), QColor(0xc0, 0x6c, 0xa8), QColor(0x8d, 0x99, 0xa8)};
    std::vector<GerberCanvas::Layer> layers;
    int unknown = 0;
    for (const auto& [name, text] : files) {
        GerberCanvas::Layer layer;
        if (ctrlboard::io::looksLikeDrill(text)) {
            layer.image = ctrlboard::io::readDrill(text);
        } else if (text.find("%FS") != std::string::npos) {
            layer.image = ctrlboard::io::readGerber(text);
        } else {
            continue;  // a table, a report: no picture
        }
        layer.name = QString::fromStdString(name);
        layer.colour = colours[layers.size() % std::size(colours)];
        unknown += layer.image.notUnderstood;
        layers.push_back(std::move(layer));
    }
    m_list->blockSignals(true);
    m_list->clear();
    for (const GerberCanvas::Layer& layer : layers) {
        auto* item = new QListWidgetItem(layer.name, m_list);
        item->setToolTip(layer.name);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
        QPixmap swatch(14, 14);
        swatch.fill(layer.colour);
        item->setIcon(QIcon(swatch));
    }
    m_list->blockSignals(false);
    m_note->setText(unknown > 0 ? tr("%1 commands of these files are not understood by this viewer (aperture macros and the like); what they draw is missing or shown as dots.").arg(unknown)
                                : tr("Untick a file to hide it. The wheel zooms, dragging moves."));
    m_note->setProperty("notUnderstood", unknown);
    m_canvas->setLayers(std::move(layers));
}

int GerberViewer::layerCount() const { return static_cast<int>(m_canvas->layers().size()); }

int GerberViewer::notUnderstood() const { return m_note->property("notUnderstood").toInt(); }

void GerberViewer::openFiles() {
    const QStringList paths = QFileDialog::getOpenFileNames(this, tr("Open Gerber and Drill Files"), lastFolder(),
                                                            tr("Manufacturing files (*.gbr *.ger *.gtl *.gbl *.gto *.gbo *.gts *.gbs *.gtp *.gbp *.gko *.gm1 *.gml *.g1 *.g2 *.g3 *.g4 *.gp1 *.gp2 *.cmp *.sol *.drl *.xln *.exc *.drd *.txt *.zip);;All files (*)"));
    if (paths.isEmpty()) return;
    openPaths(paths);
}

bool GerberViewer::isManufacturingFile(const QString& name) {
    static const QRegularExpression known(QStringLiteral("^(gbr|ger|pho|art|g[tb][losp]|g[tb]s|gko|gml|gm\\d+|g\\d+|gp\\d+|gd\\d+|gg\\d+|"
                                                         "cmp|sol|stc|sts|plc|pls|crc|crs|drl|drd|xln|exc|dri)$"),
                                          QRegularExpression::CaseInsensitiveOption);
    return known.match(QFileInfo(name).suffix()).hasMatch();
}

bool GerberViewer::isManufacturingArchive(const QString& path) {
    if (QFileInfo(path).suffix().compare(QStringLiteral("zip"), Qt::CaseInsensitive) != 0) return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 512LL * 1024 * 1024) return false;
    try {
        for (const auto& [name, text] : ctrlboard::io::readZipArchive(file.readAll().toStdString())) {
            if (isManufacturingFile(QString::fromStdString(name))) return true;
        }
    } catch (const std::exception&) {
    }
    return false;
}

bool GerberViewer::openPaths(const QStringList& paths) {
    std::map<std::string, std::string> files;
    for (const QString& path : paths) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) continue;
        const QString name = QFileInfo(path).fileName();
        if (name.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive)) {
            try {
                // One archive alone: its files by their own names, the archive is in the title.
                const std::string prefix = paths.size() == 1 ? std::string() : name.toStdString() + "/";
                for (auto& [inside, text] : ctrlboard::io::readZipArchive(file.readAll().toStdString())) files[prefix + inside] = std::move(text);
            } catch (const std::exception&) {
            }
        } else {
            files[name.toStdString()] = file.readAll().toStdString();
        }
    }
    setFiles(files);
    setWindowTitle(paths.size() == 1 ? tr("Gerber Viewer - %1").arg(QFileInfo(paths.front()).fileName())
                                     : tr("Gerber Viewer - %1").arg(QFileInfo(paths.front()).absoluteDir().dirName()));
    return layerCount() > 0;
}
