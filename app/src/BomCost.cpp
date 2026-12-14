#include "BomCost.h"

#include <QApplication>
#include <QDate>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <set>

#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/Outputs.h"
#include "ctrlboard/mcp/Session.h"

using namespace ctrlboard;

namespace {

QString money(double value) { return QLocale().toString(value, 'f', value < 1 ? 4 : 2); }

// "USD=0.92; PLN=0.235" as rates; what cannot be read is left out.
std::map<std::string, double> readRates(const QString& text) {
    std::map<std::string, double> rates;
    for (const QString& part : text.split(QRegularExpression(QStringLiteral("[;,\\s]+")), Qt::SkipEmptyParts)) {
        const QStringList pair = part.split(QLatin1Char('='));
        if (pair.size() != 2) continue;
        const double value = io::readPrice(pair[1].toStdString());
        if (value > 0) rates[pair[0].trimmed().toUpper().toStdString()] = value;
    }
    return rates;
}

}  // namespace

BomCostDialog::BomCostDialog(mcp::Session& session, QWidget* parent) : QDialog(parent), m_session(session) {
    setObjectName(QStringLiteral("bomCost"));
    setWindowTitle(tr("Cost of the Parts"));
    QSettings stored;
    auto* column = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    m_boards = new QSpinBox(this);
    m_boards->setObjectName(QStringLiteral("boards"));
    m_boards->setRange(1, 1000000);
    m_boards->setValue(stored.value(QStringLiteral("cost/boards"), 10).toInt());
    form->addRow(tr("Boards"), m_boards);
    auto* spares = new QHBoxLayout;
    m_sparePercent = new QDoubleSpinBox(this);
    m_sparePercent->setObjectName(QStringLiteral("sparePercent"));
    m_sparePercent->setRange(0, 100);
    m_sparePercent->setSuffix(QStringLiteral(" %"));
    m_sparePercent->setValue(stored.value(QStringLiteral("cost/sparePercent"), 0.0).toDouble());
    m_spareMinimum = new QSpinBox(this);
    m_spareMinimum->setObjectName(QStringLiteral("spareMinimum"));
    m_spareMinimum->setRange(0, 100000);
    m_spareMinimum->setPrefix(tr("at least "));
    m_spareMinimum->setSuffix(tr(" pieces"));
    m_spareMinimum->setValue(stored.value(QStringLiteral("cost/spareMinimum"), 0).toInt());
    spares->addWidget(m_sparePercent);
    spares->addWidget(m_spareMinimum);
    form->addRow(tr("Spares for the assembler, a line"), spares);
    m_currency = new QLineEdit(stored.value(QStringLiteral("cost/currency"), QStringLiteral("EUR")).toString(), this);
    m_currency->setObjectName(QStringLiteral("currency"));
    m_currency->setMaxLength(3);
    form->addRow(tr("Currency"), m_currency);
    m_rates = new QLineEdit(stored.value(QStringLiteral("cost/rates")).toString(), this);
    m_rates->setObjectName(QStringLiteral("rates"));
    m_rates->setPlaceholderText(tr("USD=0.92; PLN=0.235 – offers in a currency without a rate are not used"));
    form->addRow(tr("Rates of other currencies"), m_rates);
    m_mouserKey = new QLineEdit(stored.value(QStringLiteral("cost/mouserKey")).toString(), this);
    m_mouserKey->setObjectName(QStringLiteral("mouserKey"));
    m_mouserKey->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    m_mouserKey->setPlaceholderText(tr("the search API key of your Mouser account (My Account → APIs)"));
    form->addRow(tr("Mouser API key"), m_mouserKey);
    column->addLayout(form);

    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("lines"));
    m_table->setColumnCount(10);
    m_table->setHorizontalHeaderLabels({tr("References"), tr("Value"), tr("MPN"), tr("Needed"), tr("Supplier"), tr("Bought"),
                                        tr("Price from"), tr("Unit price"), tr("Line total"), tr("Note")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->hide();
    column->addWidget(m_table, 1);
    m_summary = new QLabel(this);
    m_summary->setObjectName(QStringLiteral("summary"));
    m_summary->setWordWrap(true);
    column->addWidget(m_summary);

    auto* buttons = new QHBoxLayout;
    auto* fetch = new QPushButton(tr("Prices from Mouser"), this);
    fetch->setObjectName(QStringLiteral("fetchMouser"));
    auto* import = new QPushButton(tr("Import Offers..."), this);
    import->setObjectName(QStringLiteral("importOffers"));
    auto* exportList = new QPushButton(tr("Export Offers..."), this);
    auto* save = new QPushButton(tr("Save Table..."), this);
    auto* close = new QPushButton(tr("Close"), this);
    buttons->addWidget(fetch);
    buttons->addWidget(import);
    buttons->addWidget(exportList);
    buttons->addStretch(1);
    buttons->addWidget(save);
    buttons->addWidget(close);
    column->addLayout(buttons);
    connect(fetch, &QPushButton::clicked, this, [this] { fetchFromMouser(); });
    connect(import, &QPushButton::clicked, this, &BomCostDialog::importOffers);
    connect(exportList, &QPushButton::clicked, this, &BomCostDialog::exportOffers);
    connect(save, &QPushButton::clicked, this, &BomCostDialog::saveTable);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    for (QSpinBox* box : {m_boards, m_spareMinimum}) connect(box, &QSpinBox::valueChanged, this, &BomCostDialog::recompute);
    connect(m_sparePercent, &QDoubleSpinBox::valueChanged, this, &BomCostDialog::recompute);
    for (QLineEdit* line : {m_currency, m_rates}) connect(line, &QLineEdit::editingFinished, this, &BomCostDialog::recompute);
    connect(this, &QDialog::finished, this, [this] {
        QSettings kept;
        kept.setValue(QStringLiteral("cost/boards"), m_boards->value());
        kept.setValue(QStringLiteral("cost/sparePercent"), m_sparePercent->value());
        kept.setValue(QStringLiteral("cost/spareMinimum"), m_spareMinimum->value());
        kept.setValue(QStringLiteral("cost/currency"), m_currency->text().trimmed().toUpper());
        kept.setValue(QStringLiteral("cost/rates"), m_rates->text());
        kept.setValue(QStringLiteral("cost/mouserKey"), m_mouserKey->text().trimmed());
    });
    resize(1100, 600);
    recompute();
}

void BomCostDialog::recompute() {
    core::CostOptions options;
    options.boards = m_boards->value();
    options.sparePercent = m_sparePercent->value();
    options.spareMinimum = m_spareMinimum->value();
    options.currency = m_currency->text().trimmed().toUpper().toStdString();
    if (options.currency.empty()) options.currency = "EUR";
    options.rates = readRates(m_rates->text());
    const core::BomCost cost = io::costBom(m_session.board, m_session.board.offers, options);
    m_table->setRowCount(static_cast<int>(cost.lines.size()));
    for (int row = 0; row < static_cast<int>(cost.lines.size()); ++row) {
        const core::CostLine& line = cost.lines[static_cast<std::size_t>(row)];
        QStringList references;
        for (const std::string& reference : line.references) references << QString::fromStdString(reference);
        const auto put = [&](int column, const QString& text, bool right = false) {
            auto* item = new QTableWidgetItem(text);
            if (right) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(row, column, item);
        };
        put(0, references.join(QStringLiteral(" ")));
        put(1, QString::fromStdString(line.value));
        put(2, QString::fromStdString(line.mpn.empty() ? line.supplierPn : line.mpn));
        put(3, QString::number(line.needed), true);
        if (line.purchase && line.offer) {
            QStringList notes;
            if (line.purchase->moreForLess) notes << tr("more pieces bought: they cost less in all");
            if (line.purchase->shortOfStock) notes << tr("short of stock (%1 in stock)").arg(line.offer->stock);
            if (!line.offer->fetched.empty()) notes << tr("prices of %1").arg(QString::fromStdString(line.offer->fetched));
            put(4, QString::fromStdString(line.offer->supplier + (line.offer->sku.empty() ? "" : " " + line.offer->sku)));
            put(5, QString::number(line.purchase->quantity), true);
            put(6, QString::number(line.purchase->priceFrom), true);
            put(7, money(line.purchase->unitPrice) + QStringLiteral(" ") + QString::fromStdString(line.offer->currency), true);
            put(8, money(line.total), true);
            put(9, notes.join(QStringLiteral("; ")));
        } else {
            for (int column = 4; column < 9; ++column) put(column, QString());
            put(9, tr(line.note.c_str()));
        }
    }
    m_table->resizeColumnsToContents();
    const QString currency = QString::fromStdString(cost.currency);
    QString summary = tr("%1 boards: %2 %3, one board %4 %3.").arg(cost.boards).arg(money(cost.total), currency, money(cost.perBoard));
    if (cost.unpriced > 0) summary += QStringLiteral(" ") + tr("%1 lines have no price and are not counted.").arg(cost.unpriced);
    if (cost.shortOfStock > 0) summary += QStringLiteral(" ") + tr("%1 lines are short of stock at the cheapest supplier.").arg(cost.shortOfStock);
    m_summary->setText(summary);
}

int BomCostDialog::fetchFromMouser() {
    const QString key = m_mouserKey->text().trimmed();
    if (key.isEmpty()) {
        QMessageBox::information(this, tr("Prices from Mouser"), tr("Type the search API key of your Mouser account first (My Account → APIs)."));
        return 0;
    }
    // The part numbers of the board, ten to a question (Mouser takes them separated by |).
    std::set<std::string> numbers;
    for (const core::Footprint& footprint : m_session.board.footprints) {
        const auto found = footprint.fields.find("mpn");
        if (found != footprint.fields.end() && !found->second.empty() && !footprint.doNotPlace) numbers.insert(found->second);
    }
    if (numbers.empty()) {
        QMessageBox::information(this, tr("Prices from Mouser"), tr("No part of the board has a part number (field mpn)."));
        return 0;
    }
    if (!m_network) m_network = new QNetworkAccessManager(this);
    const std::vector<std::string> all(numbers.begin(), numbers.end());
    QProgressDialog progress(tr("Asking Mouser..."), tr("Stop"), 0, static_cast<int>(all.size()), this);
    progress.setWindowModality(Qt::WindowModal);
    std::vector<core::Offer> found;
    QStringList problems;
    const std::string today = QDate::currentDate().toString(Qt::ISODate).toStdString();
    for (std::size_t first = 0; first < all.size() && !progress.wasCanceled(); first += 10) {
        QStringList batch;
        for (std::size_t i = first; i < std::min(all.size(), first + 10); ++i) batch << QString::fromStdString(all[i]);
        QUrl url(QStringLiteral("https://api.mouser.com/api/v1/search/partnumber"));
        url.setQuery(QStringLiteral("apiKey=") + QString::fromUtf8(QUrl::toPercentEncoding(key)));
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        request.setTransferTimeout(30000);
        const QJsonObject body{{QStringLiteral("SearchByPartRequest"),
                                QJsonObject{{QStringLiteral("mouserPartNumber"), batch.join(QLatin1Char('|'))}, {QStringLiteral("partSearchOptions"), QStringLiteral("Exact")}}}};
        QNetworkReply* reply = m_network->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
        QEventLoop wait;
        connect(reply, &QNetworkReply::finished, &wait, &QEventLoop::quit);
        wait.exec();
        const QByteArray answer = reply->readAll();
        if (reply->error() != QNetworkReply::NoError) {
            problems << reply->errorString();
        } else {
            // Mouser's own errors (a wrong key, too many questions) come in the answer.
            const QJsonArray errors = QJsonDocument::fromJson(answer).object().value(QStringLiteral("Errors")).toArray();
            for (const QJsonValue& error : errors) problems << error.toObject().value(QStringLiteral("Message")).toString();
            for (core::Offer& offer : io::offersFromMouser(answer.toStdString(), today)) {
                // Only the part asked for, not the like-named ones the search also finds.
                const bool asked = std::any_of(batch.begin(), batch.end(), [&](const QString& number) {
                    return number.compare(QString::fromStdString(offer.mpn), Qt::CaseInsensitive) == 0;
                });
                if (asked) found.push_back(std::move(offer));
            }
        }
        reply->deleteLater();
        progress.setValue(static_cast<int>(std::min(all.size(), first + 10)));
    }
    if (!found.empty()) {
        m_session.checkpoint();
        std::vector<core::Offer>& kept = m_session.board.offers;
        for (const core::Offer& offer : found) {
            const auto same = std::find_if(kept.begin(), kept.end(), [&](const core::Offer& old) { return old.supplier == offer.supplier && old.sku == offer.sku && old.mpn == offer.mpn; });
            if (same != kept.end()) {
                *same = offer;
            } else {
                kept.push_back(offer);
            }
        }
        m_session.notify();
    }
    recompute();
    problems.removeDuplicates();
    if (!problems.isEmpty()) QMessageBox::warning(this, tr("Prices from Mouser"), problems.join(QStringLiteral("\n")));
    return static_cast<int>(found.size());
}

void BomCostDialog::importOffers() {
    const QString path = QFileDialog::getOpenFileName(this, tr("Import Offers"), {}, tr("Tables (*.csv *.txt)"));
    if (path.isEmpty()) return;
    std::vector<int> skipped;
    std::vector<core::Offer> read;
    try {
        read = io::offersFromCsv(io::readTextFile(path.toStdString()), &skipped);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Import Offers"), QString::fromUtf8(error.what()));
        return;
    }
    if (!read.empty()) {
        m_session.checkpoint();
        std::vector<core::Offer>& kept = m_session.board.offers;
        for (const core::Offer& offer : read) {
            const auto same = std::find_if(kept.begin(), kept.end(), [&](const core::Offer& old) { return old.supplier == offer.supplier && old.sku == offer.sku && old.mpn == offer.mpn; });
            if (same != kept.end()) {
                *same = offer;
            } else {
                kept.push_back(offer);
            }
        }
        m_session.notify();
    }
    recompute();
    QStringList rows;
    for (int row : skipped) rows << QString::number(row);
    QMessageBox::information(this, tr("Import Offers"), tr("%1 offers read.").arg(read.size()) +
                                                         (rows.isEmpty() ? QString() : QStringLiteral(" ") + tr("Rows without a part number or a price: %1.").arg(rows.join(QStringLiteral(", ")))));
}

void BomCostDialog::exportOffers() {
    const QString path = QFileDialog::getSaveFileName(this, tr("Export Offers"), QStringLiteral("offers.csv"), tr("Tables (*.csv)"));
    if (path.isEmpty()) return;
    // With no offers yet: a row for every part number, to fill in by hand.
    std::vector<core::Offer> offers = m_session.board.offers;
    if (offers.empty()) {
        std::set<std::string> numbers;
        for (const core::Footprint& footprint : m_session.board.footprints) {
            const auto found = footprint.fields.find("mpn");
            if (found != footprint.fields.end() && !found->second.empty()) numbers.insert(found->second);
        }
        for (const std::string& number : numbers) {
            core::Offer empty;
            empty.mpn = number;
            offers.push_back(empty);
        }
    }
    try {
        io::writeTextFile(path.toStdString(), io::offersCsv(offers));
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Export Offers"), QString::fromUtf8(error.what()));
    }
}

void BomCostDialog::saveTable() {
    const QString path = QFileDialog::getSaveFileName(this, tr("Save Table"), QStringLiteral("cost.xlsx"), tr("Workbooks (*.xlsx);;Tables (*.csv)"));
    if (path.isEmpty()) return;
    core::CostOptions options;
    options.boards = m_boards->value();
    options.sparePercent = m_sparePercent->value();
    options.spareMinimum = m_spareMinimum->value();
    options.currency = m_currency->text().trimmed().toUpper().toStdString();
    if (options.currency.empty()) options.currency = "EUR";
    options.rates = readRates(m_rates->text());
    const std::string table = io::bomCostCsv(io::costBom(m_session.board, m_session.board.offers, options));
    try {
        io::writeTextFile(path.toStdString(), path.endsWith(QStringLiteral(".xlsx"), Qt::CaseInsensitive) ? io::xlsxFromCsv(table, "Cost") : table);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Save Table"), QString::fromUtf8(error.what()));
    }
}
