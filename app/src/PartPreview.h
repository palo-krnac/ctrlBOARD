#pragma once

#include <memory>

#include <QPixmap>
#include <QWidget>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Schematic.h"

class QSvgRenderer;
namespace ctrlboard::io {
struct Scene;
}

// Three pictures of a part side by side: its schematic symbol, its footprint
// as it lies on the board, and the footprint with its 3D model. Shown where
// a part is chosen, so that one sees what one is about to place.
class PartPreview : public QWidget {
    Q_OBJECT
public:
    explicit PartPreview(QWidget* parent = nullptr);

    // Null pointers leave the picture empty with a note in its place. `model` is the 3D model of a
    // footprint that only names its model (libraries keep the models in a file of their own).
    void show(const ctrlboard::core::SymbolDef* symbol, const ctrlboard::core::Footprint* footprint,
              std::shared_ptr<const ctrlboard::core::Mesh3> model = nullptr);

    bool hasSymbol() const { return m_hasSymbol; }
    bool hasFootprint() const { return m_hasFootprint; }
    bool has3d() const { return !m_solid.isNull(); }

    // The 3D picture is turned with the left button, moved with the right or the middle one and
    // brought nearer with the wheel; a double click shows it as at first.
    double viewYaw() const { return m_yaw; }
    double viewPitch() const { return m_pitch; }
    double viewZoom() const { return m_zoom; }
    QRectF solidPane() const { return pane(2); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    QSize sizeHint() const override { return {660, 220}; }

private:
    QRectF pane(int index) const;
    QRectF room(int index) const;
    void renderSolid(bool fine);
    void resetView();

    std::shared_ptr<ctrlboard::io::Scene> m_scene;   // the part on its piece of board; null without a model
    double m_yaw = -35, m_pitch = 40, m_zoom = 1;
    QPointF m_shift;        // the picture moved by so many points
    QPoint m_last;
    int m_dragging = 0;     // 1 = turning, 2 = moving
    std::string m_shownName;   // the footprint in the 3D picture: the same one again keeps the view
    QSvgRenderer* m_symbol = nullptr;
    QSvgRenderer* m_footprint = nullptr;
    QRectF m_symbolArea;   // the part of the symbol picture that holds the symbol
    QPixmap m_solid;
    bool m_hasSymbol = false, m_hasFootprint = false, m_noModel = false;
};
