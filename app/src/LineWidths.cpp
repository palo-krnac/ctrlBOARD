#include "LineWidths.h"

#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

using ctrlboard::io::DrawingStyle;

LineWidthsDialog::LineWidthsDialog(const DrawingStyle& style, const DrawingStyle& base, QWidget* parent) : QDialog(parent), m_style(style), m_base(base) {
    setObjectName(QStringLiteral("lineWidths"));
    setWindowTitle(tr("Line Widths of the Schematic"));
    auto* column = new QVBoxLayout(this);
    auto* sets = new QHBoxLayout;
    // Three sets for one click; the middle one is what the colours come with.
    const auto set = [&](const QString& name, const char* id, double wire, double bus, double part, double dot) {
        auto* button = new QPushButton(name, this);
        button->setObjectName(QString::fromLatin1(id));
        button->setAutoDefault(false);
        sets->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, wire, bus, part, dot] {
            DrawingStyle next = m_style;
            next.wireWidth = wire > 0 ? wire : m_base.wireWidth;
            next.busWidth = bus > 0 ? bus : m_base.busWidth;
            next.symbolWidth = part > 0 ? part : m_base.symbolWidth;
            next.junctionSize = dot > 0 ? dot : m_base.junctionSize;
            next.pinWidth = m_base.pinWidth;
            next.powerWidth = m_base.powerWidth;
            fill(next);
            emit changed(changes());
        });
    };
    set(tr("Thin"), "thin", 0.15, 0.5, 0.15, 0.9);
    set(tr("Usual"), "usual", 0, 0, 0, 0);
    set(tr("Thick"), "thick", 0.4, 1.1, 0.4, 1.4);
    column->addLayout(sets);
    auto* form = new QFormLayout;
    const auto row = [&](const char* key, const QString& name, double low, double high, const QString& zero = {}) {
        auto* box = new QDoubleSpinBox(this);
        box->setObjectName(QStringLiteral("width:") + QString::fromLatin1(key));
        box->setRange(low, high);
        box->setDecimals(3);
        box->setSingleStep(0.05);
        box->setSuffix(QStringLiteral(" mm"));
        if (!zero.isEmpty()) box->setSpecialValueText(zero);
        form->addRow(name, box);
        m_boxes[key] = box;
        connect(box, &QDoubleSpinBox::valueChanged, this, [this, key = std::string(key)](double value) {
            if (m_filling) return;
            for (const ctrlboard::io::StyleSetting& setting : ctrlboard::io::styleSettings()) {
                if (key == setting.key && setting.number) m_style.*setting.number = value;
            }
            emit changed(changes());
        });
    };
    row("wireWidth", tr("Wires"), 0.05, 3);
    row("busWidth", tr("Buses"), 0.05, 5);
    row("symbolWidth", tr("Outlines of the parts"), 0.05, 3);
    row("pinWidth", tr("Pins"), 0, 3, tr("as the outlines"));
    row("powerWidth", tr("Power symbols"), 0, 3, tr("as the wires"));
    row("junctionSize", tr("Dot where wires join"), 0.2, 5);
    column->addLayout(form);
    auto* hint = new QLabel(tr("These hold for every sheet, also in print and PDF. To draw one wire otherwise, select it and press E."), this);
    hint->setObjectName(QStringLiteral("settingsHint"));
    hint->setWordWrap(true);
    column->addWidget(hint);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    column->addWidget(buttons);
    fill(style);
}

QString LineWidthsDialog::changes() const { return QString::fromStdString(ctrlboard::io::styleChanges(m_style, m_base)); }

void LineWidthsDialog::fill(const DrawingStyle& style) {
    m_style = style;
    m_filling = true;
    for (const ctrlboard::io::StyleSetting& setting : ctrlboard::io::styleSettings()) {
        if (const auto box = m_boxes.find(setting.key); box != m_boxes.end()) box->second->setValue(style.*setting.number);
    }
    m_filling = false;
}
