#pragma once

#include <memory>

#include <QPixmap>
#include <QWidget>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Schematic.h"

class QSvgRenderer;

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

protected:
    void paintEvent(QPaintEvent* event) override;
    QSize sizeHint() const override { return {660, 220}; }

private:
    QSvgRenderer* m_symbol = nullptr;
    QSvgRenderer* m_footprint = nullptr;
    QRectF m_symbolArea;   // the part of the symbol picture that holds the symbol
    QPixmap m_solid;
    bool m_hasSymbol = false, m_hasFootprint = false, m_noModel = false;
};
