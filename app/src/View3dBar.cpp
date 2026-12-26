#include "View3dBar.h"

#include <QButtonGroup>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "BoardView.h"
#include "Icons.h"

using ctrlboard::io::Opacity;
using ctrlboard::io::Section;

namespace {
constexpr int kSteps = 1000;
double low(const ctrlboard::core::Bounds3& b, int axis) { return axis == 0 ? b.min.x : axis == 1 ? b.min.y : b.min.z; }
double high(const ctrlboard::core::Bounds3& b, int axis) { return axis == 0 ? b.max.x : axis == 1 ? b.max.y : b.max.z; }
}  // namespace

const std::vector<View3dBar::Side>& View3dBar::sides() {
    static const std::vector<Side> all = {{QT_TR_NOOP("From the Corner"), -30, 50}, {QT_TR_NOOP("From Above"), 0, 90},
                                          {QT_TR_NOOP("From Below"), 0, -90},       {QT_TR_NOOP("From the Front"), 0, 0},
                                          {QT_TR_NOOP("From the Back"), 180, 0},    {QT_TR_NOOP("From the Left"), 90, 0},
                                          {QT_TR_NOOP("From the Right"), -90, 0}};
    return all;
}

void View3dBar::toggleSection(BoardView* view, bool on) {
    Section section = view->section();
    const ctrlboard::core::Bounds3 room = view->sceneBounds();
    // In the middle at first, and again when what is shown does not reach the old place.
    const double from = low(room, section.axis), to = high(room, section.axis);
    if (on && (section.at <= from || section.at >= to)) section.at = std::round((from + to) * 5) / 10;
    section.on = on;
    view->setSection(section);
}

View3dBar::View3dBar(BoardView* view) : QFrame(view), m_view(view) {
    setObjectName(QStringLiteral("view3dBar"));
    setAttribute(Qt::WA_StyledBackground);
    setCursor(Qt::ArrowCursor);
    auto* all = new QVBoxLayout(this);
    all->setContentsMargins(6, 5, 6, 5);
    all->setSpacing(5);

    auto* top = new QHBoxLayout;
    top->setSpacing(4);
    const auto button = [&](const char* name, const QString& text, const QString& icon, const QString& tip) {
        auto* made = new QToolButton(this);
        made->setObjectName(QLatin1String(name));
        made->setText(text);
        made->setIcon(Icons::get(icon));
        made->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        made->setToolTip(tip);
        top->addWidget(made);
        return made;
    };
    auto* look = button("view3dSides", tr("Look"), QStringLiteral("cube"), tr("The side the board is looked at from"));
    look->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(look);
    for (const Side& side : sides()) {
        menu->addAction(tr(side.name), this, [this, side] {
            m_view->setViewAngle(side.yaw, side.pitch);
            m_view->fit();
        });
    }
    look->setMenu(menu);
    m_cut = button("view3dSection", tr("Section"), QStringLiteral("section"), tr("Cuts the board and its enclosure by a plane"));
    m_cut->setCheckable(true);
    m_glass = button("view3dTransparency", tr("Transparency"), QStringLiteral("eye"), tr("How much of the enclosure, the components and the board is seen through"));
    m_glass->setCheckable(true);
    top->addStretch(1);
    all->addLayout(top);

    m_cutRow = new QWidget(this);
    auto* row = new QHBoxLayout(m_cutRow);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(4);
    m_axis = new QButtonGroup(this);
    const char* axes[] = {"X", "Y", "Z"};
    const QString tips[] = {tr("Across the width of the board"), tr("Across the height of the board"), tr("Level with the board, at a height above it")};
    for (int i = 0; i < 3; ++i) {
        auto* axis = new QToolButton(m_cutRow);
        axis->setObjectName(QStringLiteral("sectionAxis%1").arg(QLatin1String(axes[i])));
        axis->setText(QLatin1String(axes[i]));
        axis->setToolTip(tips[i]);
        axis->setCheckable(true);
        m_axis->addButton(axis, i);
        row->addWidget(axis);
    }
    m_flip = new QToolButton(m_cutRow);
    m_flip->setObjectName(QStringLiteral("sectionFlip"));
    m_flip->setIcon(Icons::get(QStringLiteral("flip-horizontal")));
    m_flip->setToolTip(tr("Take the other side away"));
    m_flip->setCheckable(true);
    row->addWidget(m_flip);
    m_place = new QSlider(Qt::Horizontal, m_cutRow);
    m_place->setObjectName(QStringLiteral("sectionPlace"));
    m_place->setRange(0, kSteps);
    m_place->setMinimumWidth(150);
    row->addWidget(m_place, 1);
    m_at = new QDoubleSpinBox(m_cutRow);
    m_at->setObjectName(QStringLiteral("sectionAt"));
    m_at->setDecimals(2);
    m_at->setSingleStep(0.1);
    m_at->setRange(-10000, 10000);
    m_at->setSuffix(QStringLiteral(" mm"));
    m_at->setKeyboardTracking(false);
    row->addWidget(m_at);
    all->addWidget(m_cutRow);

    m_glassRows = new QWidget(this);
    auto* grid = new QGridLayout(m_glassRows);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setVerticalSpacing(3);
    const QString kinds[] = {tr("Enclosure"), tr("Components"), tr("Board")};
    const char* names[] = {"throughEnclosure", "throughBodies", "throughBoard"};
    for (int i = 0; i < 3; ++i) {
        grid->addWidget(new QLabel(kinds[i], m_glassRows), i, 0);
        m_through[i] = new QSlider(Qt::Horizontal, m_glassRows);
        m_through[i]->setObjectName(QLatin1String(names[i]));
        m_through[i]->setRange(0, 100);
        m_through[i]->setMinimumWidth(150);
        m_through[i]->setToolTip(tr("0 % is solid, 100 % is not seen at all"));
        grid->addWidget(m_through[i], i, 1);
        m_percent[i] = new QLabel(m_glassRows);
        m_percent[i]->setMinimumWidth(m_percent[i]->fontMetrics().horizontalAdvance(QStringLiteral("100 %")) + 4);
        m_percent[i]->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(m_percent[i], i, 2);
        connect(m_through[i], &QSlider::valueChanged, this, [this, i](int value) {
            if (m_busy) return;
            Opacity opacity = m_view->opacity();
            (i == 0 ? opacity.enclosure : i == 1 ? opacity.bodies : opacity.board) = 1 - value / 100.0;
            m_view->setOpacity(opacity);
        });
    }
    grid->setColumnStretch(1, 1);
    all->addWidget(m_glassRows);
    m_glassRows->hide();
    m_cutRow->hide();

    connect(m_cut, &QToolButton::toggled, this, [this](bool on) {
        if (!m_busy) toggleSection(m_view, on);
    });
    connect(m_glass, &QToolButton::toggled, this, [this](bool on) {
        m_glassRows->setVisible(on);
        place();
    });
    connect(m_axis, &QButtonGroup::idClicked, this, [this](int axis) {
        Section section = m_view->section();
        if (section.axis == axis) return;
        const ctrlboard::core::Bounds3 room = m_view->sceneBounds();
        section.axis = axis;
        section.at = std::round((low(room, axis) + high(room, axis)) * 5) / 10;
        m_view->setSection(section);
    });
    connect(m_flip, &QToolButton::toggled, this, [this](bool on) {
        if (m_busy) return;
        Section section = m_view->section();
        section.flip = on;
        m_view->setSection(section);
    });
    connect(m_place, &QSlider::valueChanged, this, [this](int step) {
        if (m_busy) return;
        Section section = m_view->section();
        const ctrlboard::core::Bounds3 room = m_view->sceneBounds();
        const double from = low(room, section.axis), to = high(room, section.axis);
        section.at = std::round((from + (to - from) * step / kSteps) * 100) / 100;
        m_view->setSection(section);
    });
    connect(m_at, &QDoubleSpinBox::valueChanged, this, [this](double at) {
        if (m_busy) return;
        Section section = m_view->section();
        section.at = at;
        m_view->setSection(section);
    });
    connect(view, &BoardView::view3dChanged, this, &View3dBar::refresh);
    connect(view, &BoardView::sectionChanged, this, &View3dBar::refresh);
    connect(view, &BoardView::opacityChanged, this, &View3dBar::refresh);
    view->installEventFilter(this);
    refresh();
}

void View3dBar::refresh() {
    setVisible(m_view->is3d());
    if (!m_view->is3d()) return;
    m_busy = true;
    const Section& section = m_view->section();
    m_cut->setChecked(section.on);
    m_cutRow->setVisible(section.on);
    if (section.on) {
        m_axis->button(section.axis)->setChecked(true);
        m_flip->setChecked(section.flip);
        const ctrlboard::core::Bounds3 room = m_view->sceneBounds();
        const double from = low(room, section.axis), to = high(room, section.axis);
        m_place->setValue(static_cast<int>(std::lround(std::clamp((section.at - from) / std::max(to - from, 1e-6), 0.0, 1.0) * kSteps)));
        m_at->setValue(section.at);
    }
    const Opacity& opacity = m_view->opacity();
    const double seen[3] = {opacity.enclosure < 0 ? 0.28 : opacity.enclosure, opacity.bodies < 0 ? 1.0 : opacity.bodies, opacity.board < 0 ? 1.0 : opacity.board};
    for (int i = 0; i < 3; ++i) {
        const int through = static_cast<int>(std::lround((1 - seen[i]) * 100));
        m_through[i]->setValue(through);
        m_percent[i]->setText(QStringLiteral("%1 %").arg(through));
    }
    m_busy = false;
    place();
    raise();
}

bool View3dBar::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_view && (event->type() == QEvent::Resize || event->type() == QEvent::Show)) place();
    return QFrame::eventFilter(watched, event);
}

void View3dBar::place() {
    layout()->activate();
    const QSize size = sizeHint().boundedTo(QSize(std::max(100, m_view->width() - 16), std::max(30, m_view->height() - 16)));
    resize(size);
    move(8, 8);
}
