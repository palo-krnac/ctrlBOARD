#include "PinDialog.h"
#include "Findings.h"

#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGuiApplication>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "Folders.h"
#include "ctrlboard/core/PinMap.h"
#include "ctrlboard/io/BoardFile.h"

using namespace ctrlboard::core;

namespace {
QString tr(const char* text) { return QCoreApplication::translate("PinDialog", text); }
}  // namespace

void showPinHeader(QWidget* parent, const Board& board) {
    const std::vector<Chip> chips = findChips(board.schematic);
    if (chips.empty()) {
        QMessageBox::information(parent, tr("Pins for the Firmware"), tr("The schematic has no microcontroller: no part with pins named GPIO4, IO4, PA5 or P0.13."));
        return;
    }
    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("pinHeader"));
    dialog.setWindowTitle(tr("Pins for the Firmware"));
    dialog.resize(820, 620);
    auto* form = new QFormLayout;
    auto* chip = new QComboBox(&dialog);
    chip->setObjectName(QStringLiteral("chip"));
    for (const Chip& one : chips) chip->addItem(QStringLiteral("%1   %2").arg(QString::fromStdString(one.reference), QString::fromStdString(one.part)));
    auto* format = new QComboBox(&dialog);
    format->setObjectName(QStringLiteral("format"));
    // In the order of PinFormat.
    format->addItems({QStringLiteral("Arduino"), QStringLiteral("ESP-IDF"), QStringLiteral("STM32 HAL"), QStringLiteral("Raspberry Pi Pico SDK"), QStringLiteral("AVR (PORT, DDR)"), tr("Table (JSON)")});
    form->addRow(tr("Microcontroller"), chip);
    form->addRow(tr("Written for"), format);
    auto* shown = new QPlainTextEdit(&dialog);
    shown->setObjectName(QStringLiteral("header"));
    shown->setReadOnly(true);
    shown->setLineWrapMode(QPlainTextEdit::NoWrap);
    shown->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    auto* note = new QLabel(tr("The pins have the names of their nets. Name a net in the schematic to give its pin a name here."), &dialog);
    note->setWordWrap(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    auto* save = buttons->addButton(tr("Save..."), QDialogButtonBox::ActionRole);
    auto* copy = buttons->addButton(tr("Copy"), QDialogButtonBox::ActionRole);
    copy->setObjectName(QStringLiteral("copy"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->addLayout(form);
    layout->addWidget(shown, 1);
    layout->addWidget(note);
    layout->addWidget(buttons);
    const auto refresh = [&] {
        shown->setPlainText(QString::fromStdString(pinHeader(chips[static_cast<std::size_t>(chip->currentIndex())], static_cast<PinFormat>(format->currentIndex()), board.name, board.schematic.sheet.revision)));
    };
    const auto choose = [&] { format->setCurrentIndex(static_cast<int>(usualFormat(chips[static_cast<std::size_t>(chip->currentIndex())].family))); };
    QObject::connect(chip, &QComboBox::currentIndexChanged, &dialog, [&] { choose(), refresh(); });
    QObject::connect(format, &QComboBox::currentIndexChanged, &dialog, refresh);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(copy, &QPushButton::clicked, &dialog, [&] { QGuiApplication::clipboard()->setText(shown->toPlainText()); });
    QObject::connect(save, &QPushButton::clicked, &dialog, [&] {
        const bool table = static_cast<PinFormat>(format->currentIndex()) == PinFormat::Json;
        const QString path = QFileDialog::getSaveFileName(&dialog, tr("Save the Pins"), inLastFolder(table ? QStringLiteral("board.json") : QStringLiteral("board.h")), table ? tr("Table (*.json)") : tr("Header (*.h)"));
        if (path.isEmpty()) return;
        try {
            ctrlboard::io::writeTextFile(path.toStdString(), shown->toPlainText().toStdString());
            QSettings().setValue(QStringLiteral("folders/last"), QFileInfo(path).absolutePath());
        } catch (const std::exception& error) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), findings::inLanguage(error.what()));
        }
    });
    choose();
    refresh();
    dialog.exec();
}
