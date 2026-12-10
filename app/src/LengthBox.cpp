#include "LengthBox.h"

#include <QLocale>

#include <utility>

namespace {
QString& chosen() {
    static QString units = QStringLiteral("mm");
    return units;
}
}  // namespace

void LengthBox::setUnits(const QString& units) {
    chosen() = units == QLatin1String("mil") || units == QLatin1String("in") ? units : QStringLiteral("mm");
}

QString LengthBox::units() { return chosen(); }

LengthBox::LengthBox(QWidget* parent) : QDoubleSpinBox(parent), m_shown(chosen()) {
    setDecimals(6);  // kept to the nanometre; shown with as many places as the units need
    setSuffix(QLatin1Char(' ') + m_shown);
}

// How many millimetres one of the shown units is.
double LengthBox::perUnit() const { return m_shown == QLatin1String("mil") ? 0.0254 : m_shown == QLatin1String("in") ? 25.4 : 1.0; }

QString LengthBox::textFromValue(double millimetres) const {
    const int places = m_shown == QLatin1String("mil") ? 2 : m_shown == QLatin1String("in") ? 5 : 3;
    QLocale plain = locale();
    plain.setNumberOptions(QLocale::OmitGroupSeparator);
    return plain.toString(millimetres / perUnit(), 'f', places);
}

bool LengthBox::parse(QString text, double* shown) const {
    if (text.endsWith(suffix())) text.chop(suffix().size());
    text = text.trimmed();
    bool fine = false;
    double value = locale().toDouble(text, &fine);
    if (!fine) value = QString(text).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&fine);  // a comma or a point, whatever the system says
    if (fine && shown) *shown = value;
    return fine;
}

double LengthBox::valueFromText(const QString& text) const {
    double shown = 0;
    return parse(text, &shown) ? shown * perUnit() : value();
}

QValidator::State LengthBox::validate(QString& text, int&) const {
    QString body = text;
    if (body.endsWith(suffix())) body.chop(suffix().size());
    body = body.trimmed();
    if (body.isEmpty() || body == QLatin1String("-") || body == QLatin1String(".") || body == QLatin1String(",") || body == QLatin1String("-.") || body == QLatin1String("-,")) {
        return QValidator::Intermediate;
    }
    double shown = 0;
    if (!parse(text, &shown)) return QValidator::Invalid;
    const double millimetres = shown * perUnit();
    return millimetres < minimum() - 1e-9 || millimetres > maximum() + 1e-9 ? QValidator::Intermediate : QValidator::Acceptable;
}

namespace {
double unitSize(const QString& units) { return units == QLatin1String("mil") ? 0.0254 : units == QLatin1String("in") ? 25.4 : 1.0; }
}  // namespace

QString LengthBox::tableText(double millimetres) {
    const QString units = chosen();
    // Places enough for a nanometre in each of the units.
    QString text = QString::number(millimetres / unitSize(units), 'f', units == QLatin1String("mil") ? 5 : units == QLatin1String("in") ? 8 : 6);
    while (text.contains(QLatin1Char('.')) && (text.endsWith(QLatin1Char('0')) || text.endsWith(QLatin1Char('.')))) {
        const bool dot = text.endsWith(QLatin1Char('.'));
        text.chop(1);
        if (dot) break;
    }
    return text == QLatin1String("-0") ? QStringLiteral("0") : text;
}

double LengthBox::tableValue(QString text, bool* fine) {
    text = text.trimmed().toLower().replace(QLatin1Char(','), QLatin1Char('.'));
    QString units = chosen();
    for (const auto& [ending, named] : {std::pair{QStringLiteral("mm"), QStringLiteral("mm")}, std::pair{QStringLiteral("mil"), QStringLiteral("mil")},
                                        std::pair{QStringLiteral("in"), QStringLiteral("in")}, std::pair{QStringLiteral("\""), QStringLiteral("in")}}) {
        if (text.endsWith(ending)) {
            text.chop(ending.size());
            text = text.trimmed();
            units = named;
            break;
        }
    }
    bool number = false;
    const double shown = text.toDouble(&number);
    if (fine) *fine = number;
    return number ? shown * unitSize(units) : 0.0;
}
