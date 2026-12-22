#pragma once

#include <QDialog>
#include <QColor>
#include <QString>
#include <map>
#include <string>
#include <vector>

#include "ctrlboard/io/GerberView.h"

class QListWidget;

// A look at manufacturing files as the board maker's machines read them: each Gerber or drill file a
// layer in a colour of its own, laid over the others. Wheel zooms, dragging moves.
class GerberCanvas : public QWidget {
    Q_OBJECT
public:
    struct Layer {
        QString name;
        ctrlboard::io::GerberImage image;
        QColor colour;
        bool shown = true;
    };
    explicit GerberCanvas(QWidget* parent = nullptr);
    void setLayers(std::vector<Layer> layers);
    std::vector<Layer>& layers() { return m_layers; }
    void fit();
    // Measuring: two clicks are the ends of a length; a click near the middle of a pad, a drill or the
    // end of a stroke of a shown file lands on it. A third click starts anew.
    void setMeasuring(bool on);
    bool measuring() const { return m_measuring; }
    int measurePoints() const { return m_measurePoints; }
    double measuredMm() const;  // the length between the two points; 0 until both are set
    QPointF toScreen(ctrlboard::core::Point point) const;
    ctrlboard::core::Point toPicture(QPointF screen) const;
    ctrlboard::core::Point snapped(QPointF screen) const;

signals:
    void measured(const QString& text);

protected:
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    std::vector<Layer> m_layers;
    double m_scale = 10;  // pixels per millimetre
    double m_centreX = 0, m_centreY = 0;
    bool m_fitted = true;
    QPoint m_from;
    QPoint m_pressedAt;
    bool m_measuring = false;
    int m_measurePoints = 0;
    ctrlboard::core::Point m_measureA, m_measureB;
    void tellMeasure();
};

class GerberViewer : public QDialog {
    Q_OBJECT
public:
    explicit GerberViewer(QWidget* parent = nullptr);
    // The files by name; what is neither a Gerber nor a drill file is left out.
    void setFiles(const std::map<std::string, std::string>& files);
    // Gerber and drill files and ZIP archives read from disk; what a ZIP holds counts as files of its own
    // ("board.zip/board.gtl"). False when none of them could be read.
    bool openPaths(const QStringList& paths);
    // A Gerber or drill file by its name as CAD programs write them (.gbr, .gtl, .g2, .gm1, .drl, .xln...).
    static bool isManufacturingFile(const QString& name);
    // A ZIP archive with at least one Gerber or drill file in it.
    static bool isManufacturingArchive(const QString& path);
    int layerCount() const;
    int notUnderstood() const;
    GerberCanvas* canvas() const { return m_canvas; }
    // On a tab Esc closes nothing.
    void reject() override { if (isWindow()) QDialog::reject(); }

private:
    void openFiles();
    GerberCanvas* m_canvas = nullptr;
    QListWidget* m_list = nullptr;
    class QLabel* m_note = nullptr;
    class QLabel* m_length = nullptr;
};
