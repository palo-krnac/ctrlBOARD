#include "TransistorLoss.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>
#include <QCoreApplication>
#include <cmath>
#include <functional>
#include <map>

#include "ctrlboard/core/PowerLoss.h"

namespace {

using namespace ctrlboard::core;

QString tr(const char* text) { return QCoreApplication::translate("TransistorLoss", text); }

// How the junction warms up after the transistor starts: temperature over time, the time on a log scale.
class HeatingChart : public QWidget {
public:
    explicit HeatingChart(QWidget* parent) : QWidget(parent) {
        setObjectName(QStringLiteral("heatingChart"));
        setMinimumHeight(150);
    }
    void setCurve(std::vector<std::pair<double, double>> curve) {
        m_curve = std::move(curve);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF area = rect().adjusted(44, 8, -10, -22);
        p.setPen(palette().color(QPalette::Mid));
        p.drawRect(area);
        if (m_curve.size() < 2) return;
        double low = m_curve.front().second, high = low;
        for (const auto& [s, t] : m_curve) low = std::min(low, t), high = std::max(high, t);
        if (high - low < 1) high = low + 1;
        const double first = std::log10(m_curve.front().first), last = std::log10(m_curve.back().first);
        const auto at = [&](double s, double t) {
            return QPointF(area.left() + (std::log10(s) - first) / (last - first) * area.width(), area.bottom() - (t - low) / (high - low) * area.height());
        };
        p.setPen(palette().color(QPalette::Text));
        QFont small = font();
        small.setPointSizeF(small.pointSizeF() * 0.8);
        p.setFont(small);
        for (int decade = static_cast<int>(std::ceil(first)); decade <= static_cast<int>(std::floor(last)); decade += 2) {
            const QPointF x = at(std::pow(10.0, decade), low);
            const QString label = decade < -3 ? QStringLiteral("%1 µs").arg(std::pow(10.0, decade + 6)) : decade < 0 ? QStringLiteral("%1 ms").arg(std::pow(10.0, decade + 3)) : QStringLiteral("%1 s").arg(std::pow(10.0, decade));
            p.drawText(QRectF(x.x() - 30, area.bottom() + 2, 60, 18), Qt::AlignCenter, label);
        }
        p.drawText(QRectF(0, area.top() - 6, 42, 16), Qt::AlignRight, QStringLiteral("%1 °C").arg(high, 0, 'f', 0));
        p.drawText(QRectF(0, area.bottom() - 10, 42, 16), Qt::AlignRight, QStringLiteral("%1 °C").arg(low, 0, 'f', 0));
        QPainterPath path(at(m_curve.front().first, m_curve.front().second));
        for (const auto& [s, t] : m_curve) path.lineTo(at(s, t));
        p.setPen(QPen(QColor(0xd9, 0x5f, 0x0e), 2));
        p.drawPath(path);
    }

private:
    std::vector<std::pair<double, double>> m_curve;
};

void collect(const Schematic& sheet, std::map<std::string, std::map<std::string, std::string>>& parts) {
    for (const SchSymbol& symbol : sheet.symbols) {
        std::map<std::string, std::string> fields = symbol.symbol.fields;
        for (const auto& [key, value] : symbol.fields) fields[key] = value;
        if (fields.count("RDS(on) max")) parts[symbol.reference] = fields;
    }
    for (const Schematic& child : sheet.children) collect(child, parts);
}

}  // namespace

QWidget* transistorLossPage(const Schematic& schematic, QWidget* parent) {
    auto* page = new QWidget(parent);
    page->setObjectName(QStringLiteral("transistorLossPage"));
    auto* layout = new QVBoxLayout(page);
    auto* form = new QFormLayout;
    layout->addLayout(form);

    std::map<std::string, std::map<std::string, std::string>> parts;
    collect(schematic, parts);
    auto* part = new QComboBox(page);
    part->setObjectName(QStringLiteral("lossPart"));
    part->addItem(tr("Values typed in"));
    for (const auto& [reference, fields] : parts) {
        const auto mpn = fields.find("mpn");
        part->addItem(QString::fromStdString(reference + (mpn != fields.end() ? "  " + mpn->second : std::string())), QString::fromStdString(reference));
    }
    form->addRow(tr("Transistor"), part);

    // The datasheet values, as the fields write them: filled from the part, and can be changed.
    const char* names[] = {"RDS(on) max", "QG", "QGS", "QGD", "QOSS", "QRR", "RthJC", "Thermal Foster JC", "Voltage"};
    std::map<std::string, QLineEdit*> values;
    auto* dataRow = new QWidget(page);
    auto* dataForm = new QFormLayout(dataRow);
    dataForm->setContentsMargins(0, 0, 0, 0);
    for (const char* name : names) {
        auto* edit = new QLineEdit(dataRow);
        edit->setObjectName(QStringLiteral("loss:") + QString::fromLatin1(name));
        edit->setPlaceholderText(name == std::string("Thermal Foster JC") ? QStringLiteral("R,tau; R,tau") : QString());
        values[name] = edit;
        dataForm->addRow(QString::fromLatin1(name), edit);
    }
    values["RDS(on) max"]->setText(QStringLiteral("7 mOhm"));
    values["QG"]->setText(QStringLiteral("6 nC"));
    values["QGS"]->setText(QStringLiteral("1.9 nC"));
    values["QGD"]->setText(QStringLiteral("0.8 nC"));
    values["QOSS"]->setText(QStringLiteral("25 nC"));
    values["RthJC"]->setText(QStringLiteral("1.4 K/W"));
    form->addRow(dataRow);

    const auto box = [page](const char* name, double low, double high, double value, int decimals, const QString& suffix) {
        auto* spin = new QDoubleSpinBox(page);
        spin->setObjectName(QStringLiteral("loss:") + QString::fromLatin1(name));
        spin->setRange(low, high);
        spin->setDecimals(decimals);
        spin->setValue(value);
        spin->setSuffix(suffix);
        return spin;
    };
    auto* bus = box("bus", 0, 2000, 48, 1, tr(" V"));
    auto* amps = box("current", 0, 1000, 10, 2, tr(" A"));
    auto* duty = box("duty", 0, 100, 50, 1, tr(" %"));
    auto* khz = box("frequency", 0.1, 10000, 500, 1, tr(" kHz"));
    auto* drive = box("gate", 0, 30, 5, 2, tr(" V"));
    auto* plateau = box("plateau", 0, 15, 2.5, 2, tr(" V"));
    auto* rg = box("rg", 0.01, 100, 2, 2, tr(" Ω"));
    auto* dead = box("dead", 0, 10000, 10, 1, tr(" ns"));
    auto* ambient = box("ambient", -55, 150, 25, 1, tr(" °C"));
    auto* rth = box("rthca", 0, 500, 20, 2, tr(" K/W"));
    auto* hard = new QCheckBox(tr("Switches on against the bus (the control switch); off: at no voltage (the synchronous switch)"), page);
    hard->setObjectName(QStringLiteral("loss:hard"));
    hard->setChecked(true);
    form->addRow(tr("Bus voltage"), bus);
    form->addRow(tr("Current while it conducts"), amps);
    form->addRow(tr("Duty"), duty);
    form->addRow(tr("Switching frequency"), khz);
    form->addRow(tr("Gate drive"), drive);
    form->addRow(tr("Miller plateau"), plateau);
    form->addRow(tr("Resistance of the gate loop"), rg);
    form->addRow(tr("Dead time"), dead);
    form->addRow(tr("Air around"), ambient);
    form->addRow(tr("Case or board to the air"), rth);
    form->addRow(hard);

    auto* result = new QLabel(page);
    result->setObjectName(QStringLiteral("lossResult"));
    result->setTextInteractionFlags(Qt::TextSelectableByMouse);
    result->setWordWrap(true);
    layout->addWidget(result);
    auto* chart = new HeatingChart(page);
    layout->addWidget(chart);

    const auto compute = [=] {
        std::map<std::string, std::string> fields;
        for (const auto& [name, edit] : values) fields[name] = edit->text().toStdString();
        std::vector<std::string> missing;
        const loss::Transistor transistor = loss::transistorFrom(fields, &missing);
        loss::Operation op;
        op.busVoltage = bus->value();
        op.current = amps->value();
        op.duty = duty->value() / 100;
        op.frequency = khz->value() * 1000;
        op.gateVoltage = drive->value();
        op.plateau = plateau->value();
        op.gateResistance = rg->value();
        op.deadTime = dead->value() * 1e-9;
        op.ambient = ambient->value();
        op.rthCaseAmbient = rth->value();
        op.hardSwitched = hard->isChecked();
        const loss::Losses l = loss::losses(transistor, op);
        QString text = tr("Conduction %1 W, turn-on %2 W, turn-off %3 W, output charge %4 W, dead time %5 W\n"
                          "In the transistor: %6 W; the driver spends %7 W on the gate\n"
                          "Switching: %8 ns on, %9 ns off; RDS(on) when warm: %10 mΩ\n")
                           .arg(l.conduction, 0, 'f', 3).arg(l.turnOn, 0, 'f', 3).arg(l.turnOff, 0, 'f', 3).arg(l.outputCharge, 0, 'f', 3)
                           .arg(l.deadTime, 0, 'f', 3).arg(l.total, 0, 'f', 3).arg(l.gateDrive, 0, 'f', 3)
                           .arg(l.riseTime * 1e9, 0, 'f', 2).arg(l.fallTime * 1e9, 0, 'f', 2).arg(l.rdsHot * 1000, 0, 'f', 2);
        if (l.reverseRecovery > 0) text += tr("Recovery of the opposite body diode: %1 W\n").arg(l.reverseRecovery, 0, 'f', 3);
        text += l.converged ? tr("Junction %1 °C, case %2 °C (steady)").arg(l.junction, 0, 'f', 1).arg(l.caseTemperature, 0, 'f', 1)
                            : tr("The losses grow faster than the cooling takes them away: the transistor overheats");
        if (!missing.empty()) {
            QStringList list;
            for (const std::string& name : missing) list << QString::fromStdString(name);
            text += QStringLiteral("\n") + tr("Missing values (taken as 0): %1").arg(list.join(QStringLiteral(", ")));
        }
        if (transistor.voltage > 0 && op.busVoltage > 0.8 * transistor.voltage) text += QStringLiteral("\n") + tr("The bus is above 80 % of the voltage rating");
        result->setText(text);
        chart->setCurve(l.converged ? l.heating : std::vector<std::pair<double, double>>{});
    };
    QObject::connect(part, &QComboBox::currentIndexChanged, page, [=](int index) {
        const std::string reference = part->itemData(index).toString().toStdString();
        const auto found = parts.find(reference);
        if (found == parts.end()) return;
        for (const auto& [name, edit] : values) {
            const auto field = found->second.find(name);
            edit->setText(field == found->second.end() ? QString() : QString::fromStdString(field->second));
        }
        compute();
    });
    for (const auto& [name, edit] : values) QObject::connect(edit, &QLineEdit::textChanged, page, compute);
    for (QDoubleSpinBox* spin : {bus, amps, duty, khz, drive, plateau, rg, dead, ambient, rth}) QObject::connect(spin, &QDoubleSpinBox::valueChanged, page, compute);
    QObject::connect(hard, &QCheckBox::toggled, page, compute);
    compute();
    return page;
}

QWidget* inverterLossPage(const Schematic& schematic, QWidget* parent) {
    auto* page = new QWidget(parent);
    page->setObjectName(QStringLiteral("inverterLossPage"));
    auto* layout = new QVBoxLayout(page);
    auto* form = new QFormLayout;
    layout->addLayout(form);

    // The parts of the schematic with IGBT values, else every part that says it is an IGBT or an IPM.
    std::map<std::string, std::map<std::string, std::string>> parts;
    std::function<void(const Schematic&)> look = [&](const Schematic& sheet) {
        for (const SchSymbol& symbol : sheet.symbols) {
            std::map<std::string, std::string> fields = symbol.symbol.fields;
            for (const auto& [key, value] : symbol.fields) fields[key] = value;
            const auto description = fields.find("description");
            const bool named = description != fields.end() && (description->second.find("IPM") != std::string::npos ||
                                                               description->second.find("IGBT") != std::string::npos);
            if (fields.count("VCE(sat)") || named) parts[symbol.reference] = fields;
        }
        for (const Schematic& child : sheet.children) look(child);
    };
    look(schematic);
    auto* part = new QComboBox(page);
    part->setObjectName(QStringLiteral("inverterPart"));
    part->addItem(tr("Values typed in"));
    for (const auto& [reference, fields] : parts) {
        const auto mpn = fields.find("mpn");
        part->addItem(QString::fromStdString(reference + (mpn != fields.end() ? "  " + mpn->second : std::string())), QString::fromStdString(reference));
    }
    form->addRow(tr("IGBT or IPM"), part);

    const char* names[] = {"VCE(sat)", "VCE0", "VF", "VF0", "Eon", "Eoff", "Err", "RthJC", "RthJC diode", "Voltage", "Current"};
    std::map<std::string, QLineEdit*> values;
    auto* dataRow = new QWidget(page);
    auto* dataForm = new QFormLayout(dataRow);
    dataForm->setContentsMargins(0, 0, 0, 0);
    for (const char* name : names) {
        auto* edit = new QLineEdit(dataRow);
        edit->setObjectName(QStringLiteral("inverter:") + QString::fromLatin1(name));
        values[name] = edit;
        dataForm->addRow(QString::fromLatin1(name), edit);
    }
    // A 600 V 15 A small IPM as an example, values of the kind its datasheet gives.
    const std::pair<const char*, const char*> example[] = {{"VCE(sat)", "1.65 V at 15 A"}, {"VCE0", "0.8 V"}, {"VF", "1.7 V at 15 A"}, {"VF0", "0.9 V"},
                                                           {"Eon", "0.4 mJ at 300 V, 15 A"}, {"Eoff", "0.5 mJ at 300 V, 15 A"}, {"Err", "0.2 mJ at 300 V, 15 A"},
                                                           {"RthJC", "2 K/W"}, {"RthJC diode", "3 K/W"}, {"Voltage", "600 V"}, {"Current", "15 A"}};
    for (const auto& [name, value] : example) values[name]->setText(QString::fromUtf8(value));
    form->addRow(dataRow);

    const auto box = [page](const char* name, double low, double high, double value, int decimals, const QString& suffix) {
        auto* spin = new QDoubleSpinBox(page);
        spin->setObjectName(QStringLiteral("inverter:") + QString::fromLatin1(name));
        spin->setRange(low, high);
        spin->setDecimals(decimals);
        spin->setValue(value);
        spin->setSuffix(suffix);
        return spin;
    };
    auto* bus = box("bus", 0, 3000, 300, 1, tr(" V"));
    auto* amps = box("current", 0, 3000, 10, 2, tr(" A"));
    auto* khz = box("frequency", 0.1, 200, 10, 1, tr(" kHz"));
    auto* modulation = box("modulation", 0, 1.15, 0.9, 2, QString());
    auto* pf = box("pf", -1, 1, 0.85, 2, QString());
    auto* ambient = box("ambient", -55, 150, 40, 1, tr(" °C"));
    auto* rth = box("rthca", 0, 100, 0.5, 3, tr(" K/W"));
    auto* shared = new QCheckBox(tr("The six switches warm one case (an IPM, a six-pack)"), page);
    shared->setObjectName(QStringLiteral("inverter:shared"));
    shared->setChecked(true);
    form->addRow(tr("Bus voltage"), bus);
    form->addRow(tr("Phase current (RMS)"), amps);
    form->addRow(tr("Switching frequency"), khz);
    form->addRow(tr("Modulation index"), modulation);
    form->addRow(tr("Power factor (cos φ)"), pf);
    form->addRow(tr("Air around"), ambient);
    form->addRow(tr("Case to the air (heat sink)"), rth);
    form->addRow(shared);

    auto* result = new QLabel(page);
    result->setObjectName(QStringLiteral("inverterResult"));
    result->setTextInteractionFlags(Qt::TextSelectableByMouse);
    result->setWordWrap(true);
    layout->addWidget(result);
    layout->addStretch();

    const auto compute = [=] {
        std::map<std::string, std::string> fields;
        for (const auto& [name, edit] : values) fields[name] = edit->text().toStdString();
        std::vector<std::string> missing;
        const loss::Igbt igbt = loss::igbtFrom(fields, &missing);
        loss::Inverter op;
        op.busVoltage = bus->value();
        op.current = amps->value();
        op.frequency = khz->value() * 1000;
        op.modulation = modulation->value();
        op.powerFactor = pf->value();
        op.ambient = ambient->value();
        op.rthCaseAmbient = rth->value();
        op.caseShared = shared->isChecked();
        const loss::InverterLosses l = loss::inverterLosses(igbt, op);
        QString text = tr("Per switch: IGBT conduction %1 W, switching %2 W; diode conduction %3 W, recovery %4 W\n"
                          "One switch %5 W, all six %6 W; peak current %7 A; efficiency %8 %\n")
                           .arg(l.igbtConduction, 0, 'f', 2).arg(l.igbtSwitching, 0, 'f', 2).arg(l.diodeConduction, 0, 'f', 2)
                           .arg(l.diodeRecovery, 0, 'f', 2).arg(l.perSwitch, 0, 'f', 2).arg(l.total, 0, 'f', 1).arg(l.peak, 0, 'f', 1)
                           .arg(l.efficiency * 100, 0, 'f', 2);
        text += l.converged ? tr("Case %1 °C, IGBT junction %2 °C, diode junction %3 °C (steady)")
                                  .arg(l.caseTemperature, 0, 'f', 1).arg(l.igbtJunction, 0, 'f', 1).arg(l.diodeJunction, 0, 'f', 1)
                            : tr("The losses grow faster than the cooling takes them away: the module overheats");
        if (!missing.empty()) {
            QStringList list;
            for (const std::string& name : missing) list << QString::fromStdString(name);
            text += QStringLiteral("\n") + tr("Missing values (taken as 0): %1").arg(list.join(QStringLiteral(", ")));
        }
        if (igbt.voltage > 0 && op.busVoltage > 0.8 * igbt.voltage) text += QStringLiteral("\n") + tr("The bus is above 80 % of the voltage rating");
        if (igbt.current > 0 && l.peak > igbt.current) text += QStringLiteral("\n") + tr("The peak current is above the current rating");
        result->setText(text);
    };
    QObject::connect(part, &QComboBox::currentIndexChanged, page, [=](int index) {
        const std::string reference = part->itemData(index).toString().toStdString();
        const auto found = parts.find(reference);
        if (found == parts.end()) return;
        for (const auto& [name, edit] : values) {
            const auto field = found->second.find(name);
            edit->setText(field == found->second.end() ? QString() : QString::fromStdString(field->second));
        }
        compute();
    });
    for (const auto& [name, edit] : values) QObject::connect(edit, &QLineEdit::textChanged, page, compute);
    for (QDoubleSpinBox* spin : {bus, amps, khz, modulation, pf, ambient, rth}) QObject::connect(spin, &QDoubleSpinBox::valueChanged, page, compute);
    QObject::connect(shared, &QCheckBox::toggled, page, compute);
    compute();
    return page;
}
