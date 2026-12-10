#pragma once

#include <QDoubleSpinBox>
#include <QString>

// A field for a length. Its value is always in millimetres; what is shown and typed is in the units
// chosen in View -> Units (mm, mil or in). So the code that reads it need not know the units.
class LengthBox : public QDoubleSpinBox {
public:
    explicit LengthBox(QWidget* parent = nullptr);

    // The units of all length fields: "mm", "mil" or "in". Fields made afterwards show them.
    static void setUnits(const QString& units);
    static QString units();
    // A length for a cell of a table, in the chosen units and without their name: exact to the
    // nanometre, with no zeros at its end. And back: the millimetres a cell says; a number followed
    // by mm, mil, in or " is taken in those units whatever is chosen. `fine` tells whether it was a number.
    static QString tableText(double millimetres);
    static double tableValue(QString text, bool* fine = nullptr);

    QString textFromValue(double millimetres) const override;
    double valueFromText(const QString& text) const override;
    QValidator::State validate(QString& text, int& pos) const override;

private:
    QString m_shown;  // the units this field was made with
    double perUnit() const;
    bool parse(QString text, double* shown) const;
};
