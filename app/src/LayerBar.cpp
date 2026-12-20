#include "LayerBar.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QToolButton>

LayerBar::LayerBar(QWidget* over) : QFrame(over) {
    setObjectName(QStringLiteral("layerBar"));
    setAttribute(Qt::WA_StyledBackground);
    m_row = new QHBoxLayout(this);
    m_row->setContentsMargins(4, 3, 4, 3);
    m_row->setSpacing(2);
    over->installEventFilter(this);
}

void LayerBar::setLayers(const std::vector<Layer>& layers, int active) {
    for (QToolButton* button : m_buttons) delete button;
    m_buttons.clear();
    auto* all = new QToolButton(this);
    all->setObjectName(QStringLiteral("layerAll"));
    all->setText(tr("All"));
    all->setToolTip(tr("Show every layer"));
    connect(all, &QToolButton::clicked, this, &LayerBar::allShown);
    m_row->addWidget(all);
    all->show();
    m_buttons.push_back(all);
    for (std::size_t i = 0; i < layers.size(); ++i) {
        const Layer& layer = layers[i];
        auto* button = new QToolButton(this);
        button->setObjectName(QStringLiteral("layerChip"));
        button->setText(layer.name);
        button->setCheckable(true);
        button->setChecked(static_cast<int>(i) == active);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        // The colour of the layer, hollow when it is hidden.
        QPixmap swatch(10, 10);
        swatch.fill(Qt::transparent);
        QPainter painter(&swatch);
        if (layer.visible) {
            painter.fillRect(swatch.rect(), layer.colour);
            painter.setPen(QColor(0, 0, 0, 140));   // an edge: it shows on the blue of the chosen one too
            painter.drawRect(QRectF(0.5, 0.5, 9, 9));
        } else {
            painter.setPen(QPen(layer.colour, 2));
            painter.drawRect(QRectF(1, 1, 8, 8));
        }
        painter.end();
        button->setIcon(QIcon(swatch));
        button->setIconSize(QSize(10, 10));
        button->setToolTip(tr("%1: a click puts tracks on it, the right button shows or hides it").arg(layer.name));
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        const int index = static_cast<int>(i);
        connect(button, &QToolButton::clicked, this, [this, button, index] {
            button->setChecked(true);
            emit activeChosen(index);
        });
        connect(button, &QToolButton::customContextMenuRequested, this, [this, index] { emit visibilityToggled(index); });
        m_row->addWidget(button);
        button->show();
        m_buttons.push_back(button);
    }
    m_row->activate();
    adjustSize();
    place();
    raise();
}

bool LayerBar::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parent() && (event->type() == QEvent::Resize || event->type() == QEvent::Show)) place();
    return QFrame::eventFilter(watched, event);
}

void LayerBar::place() {
    auto* over = parentWidget();
    if (!over) return;
    const QSize size = sizeHint().boundedTo(QSize(over->width() - 16, 60));
    resize(size);
    move((over->width() - size.width()) / 2, over->height() - size.height() - 8);
}
