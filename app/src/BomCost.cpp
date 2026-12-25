#include "Folders.h"
#include "Findings.h"
#include "BomCost.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <set>

#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/Outputs.h"
#include "ctrlboard/mcp/Session.h"

using namespace ctrlboard;

namespace {

// Where a supplier's API is: CTRLBOARD_SUPPLIER_<NAME>_URL in place of the real address, for tests.
QString supplierUrl(const char* name, const QString& real) {
    const QByteArray other = qgetenv((std::string("CTRLBOARD_SUPPLIER_") + name + "_URL").c_str());
    return other.isEmpty() ? real : QString::fromUtf8(other);
}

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

enum Column { References, Value, Package, Needed, Manufacturer, Mpn, Lcsc, SupplierPn, Supplier, Bought, PriceFrom, UnitPrice, LineTotal, Note, Columns };

// The field a column writes; nullptr where nothing is typed.
const char* fieldOf(int column) {
    switch (column) {
    case Manufacturer: return "manufacturer";
    case Mpn: return "mpn";
    case Lcsc: return "lcsc";
    case SupplierPn: return "supplier_pn";
    default: return nullptr;
    }
}

}  // namespace

BomCostDialog::BomCostDialog(mcp::Session& session, QWidget* parent) : QDialog(parent), m_session(session) {
    setObjectName(QStringLiteral("bomCost"));
    setWindowTitle(tr("Bill of Materials and Prices"));
    QSettings stored;
    auto* column = new QVBoxLayout(this);
    auto* top = new QHBoxLayout;
    column->addLayout(top);
    // What is set once: currencies and the accounts at the suppliers. Out of the way of the table until asked for.
    auto* accounts = new QWidget(this);
    accounts->setObjectName(QStringLiteral("accounts"));
    auto* form = new QFormLayout(accounts);
    form->setContentsMargins(0, 0, 0, 0);
    m_boards = new QSpinBox(this);
    m_boards->setObjectName(QStringLiteral("boards"));
    m_boards->setRange(1, 1000000);
    m_boards->setValue(stored.value(QStringLiteral("cost/boards"), 10).toInt());
    top->addWidget(new QLabel(tr("Boards"), this));
    top->addWidget(m_boards);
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
    top->addSpacing(12);
    top->addWidget(new QLabel(tr("Spares for the assembler, a line"), this));
    top->addWidget(m_sparePercent);
    top->addWidget(m_spareMinimum);
    if (!m_session.board.variants.empty()) {
        m_variant = new QComboBox(this);
        m_variant->setObjectName(QStringLiteral("bomVariant"));
        m_variant->addItem(tr("the board as it is"));
        for (const core::Board::Variant& variant : m_session.board.variants) m_variant->addItem(QString::fromStdString(variant.name), QString::fromStdString(variant.name));
        m_variant->setCurrentIndex(std::max(0, m_variant->findData(QString::fromStdString(m_session.board.shownVariant))));
        m_variant->setToolTip(tr("Part numbers are typed for the board as it is; those of a variant are set in Assembly Variants"));
        top->addSpacing(12);
        top->addWidget(new QLabel(tr("Variant"), this));
        top->addWidget(m_variant);
        connect(m_variant, &QComboBox::currentIndexChanged, this, &BomCostDialog::recompute);
    }
    top->addStretch(1);
    m_missing = new QCheckBox(tr("Only lines without a part number"), this);
    m_missing->setObjectName(QStringLiteral("missingOnly"));
    top->addWidget(m_missing);
    connect(m_missing, &QCheckBox::toggled, this, &BomCostDialog::filterLines);
    m_accounts = new QToolButton(this);
    m_accounts->setObjectName(QStringLiteral("showAccounts"));
    m_accounts->setText(tr("Suppliers and currencies"));
    m_accounts->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_accounts->setArrowType(Qt::RightArrow);
    m_accounts->setCheckable(true);
    top->addWidget(m_accounts);
    accounts->hide();
    connect(m_accounts, &QToolButton::toggled, this, [this, accounts](bool on) {
        accounts->setVisible(on);
        m_accounts->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
    });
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
    // The other suppliers' accounts: only what is filled in is asked.
    const auto secret = [&](const char* name, const QString& hint) {
        auto* line = new QLineEdit(stored.value(QStringLiteral("cost/") + QLatin1String(name)).toString(), this);
        line->setObjectName(QLatin1String(name));
        line->setEchoMode(QLineEdit::PasswordEchoOnEdit);
        line->setPlaceholderText(hint);
        return line;
    };
    m_farnellKey = secret("farnellKey", tr("the API key of your element14 partner account (partner.element14.com)"));
    m_farnellStore = new QLineEdit(stored.value(QStringLiteral("cost/farnellStore"), QStringLiteral("sk.farnell.com")).toString(), this);
    m_farnellStore->setObjectName(QStringLiteral("farnellStore"));
    m_farnellStore->setToolTip(tr("The store whose prices are asked: sk.farnell.com, cz.farnell.com, de.farnell.com, uk.farnell.com, www.newark.com..."));
    auto* farnell = new QHBoxLayout;
    farnell->addWidget(m_farnellKey, 2);
    farnell->addWidget(m_farnellStore, 1);
    form->addRow(tr("Farnell API key and store"), farnell);
    m_tmeToken = secret("tmeToken", tr("token of your TME API application (developers.tme.eu)"));
    m_tmeSecret = secret("tmeSecret", tr("its secret"));
    auto* tme = new QHBoxLayout;
    tme->addWidget(m_tmeToken, 2);
    tme->addWidget(m_tmeSecret, 1);
    form->addRow(tr("TME token and secret"), tme);
    m_digikeyId = secret("digikeyId", tr("client id of your DigiKey API application (developer.digikey.com)"));
    m_digikeySecret = secret("digikeySecret", tr("its client secret"));
    auto* digikey = new QHBoxLayout;
    digikey->addWidget(m_digikeyId, 2);
    digikey->addWidget(m_digikeySecret, 1);
    form->addRow(tr("DigiKey client id and secret"), digikey);
    m_country = new QLineEdit(stored.value(QStringLiteral("cost/country"), QStringLiteral("SK")).toString(), this);
    m_country->setObjectName(QStringLiteral("country"));
    m_country->setMaxLength(2);
    m_country->setToolTip(tr("Two letters: the country whose prices and stock TME and DigiKey give"));
    form->addRow(tr("Country of delivery"), m_country);
    column->addWidget(accounts);

    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("lines"));
    m_table->setColumnCount(Columns);
    m_table->setHorizontalHeaderLabels({tr("References"), tr("Value"), tr("Footprint"), tr("Needed"), tr("Manufacturer"), tr("MPN"), tr("LCSC"), tr("Supplier's number"),
                                        tr("Supplier"), tr("Bought"), tr("Price from"), tr("Unit price"), tr("Line total"), tr("Note")});
    for (int typedColumn : {Manufacturer, Mpn, Lcsc, SupplierPn}) {
        m_table->horizontalHeaderItem(typedColumn)->setToolTip(tr("Type here: it goes to every part of the line, on the board and in the schematic.\nCells can be copied from and pasted to a spreadsheet."));
    }
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
    connect(m_table, &QTableWidget::itemChanged, this, &BomCostDialog::typed);
    const auto key = [this](const QKeySequence& keys, const std::function<void()>& what) {
        auto* shortcut = new QShortcut(keys, m_table);
        shortcut->setContext(Qt::WidgetShortcut);
        connect(shortcut, &QShortcut::activated, this, what);
    };
    key(QKeySequence::Copy, [this] { copyCells(); });
    key(QKeySequence::Paste, [this] { pasteCells(); });
    key(QKeySequence::Undo, [this] { takeBack(true); });
    key(QKeySequence::Redo, [this] { takeBack(false); });
    key(QKeySequence::Delete, [this] {
        // The cells chosen are emptied, all in one step.
        std::vector<std::pair<int, const char*>> cells;
        for (const QTableWidgetItem* item : m_table->selectedItems()) {
            if (fieldOf(item->column()) && item->flags().testFlag(Qt::ItemIsEditable) && !item->text().isEmpty()) cells.push_back({item->row(), fieldOf(item->column())});
        }
        if (cells.empty()) return;
        m_session.checkpoint();
        for (const auto& [row, name] : cells) m_session.board.setPartField(m_references[static_cast<std::size_t>(row)], name, {});
        m_session.notify();
        recompute();
    });
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->hide();
    column->addWidget(m_table, 1);
    m_summary = new QLabel(this);
    m_summary->setObjectName(QStringLiteral("summary"));
    m_summary->setWordWrap(true);
    column->addWidget(m_summary);

    auto* buttons = new QHBoxLayout;
    auto* fetch = new QPushButton(tr("Prices from Suppliers"), this);
    fetch->setObjectName(QStringLiteral("fetchSuppliers"));
    fetch->setToolTip(tr("Asks Mouser, Farnell, TME and DigiKey, each whose account is filled in"));
    auto* import = new QPushButton(tr("Import Offers..."), this);
    import->setObjectName(QStringLiteral("importOffers"));
    auto* exportList = new QPushButton(tr("Export Offers..."), this);
    auto* save = new QPushButton(tr("Save"), this);
    save->setObjectName(QStringLiteral("saveBom"));
    auto* kinds = new QMenu(save);
    const std::pair<const char*, QString> files[] = {{"", tr("Bill of Materials...")}, {"jlcpcb", tr("Bill of Materials for JLCPCB...")},
                                                     {"pcbway", tr("Bill of Materials for PCBWay...")}, {"prices", tr("Table with Prices...")}};
    for (const auto& [kind, title] : files) kinds->addAction(title, this, [this, name = QString::fromLatin1(kind)] { saveTable(name); });
    save->setMenu(kinds);
    auto* close = new QPushButton(tr("Close"), this);
    buttons->addWidget(fetch);
    buttons->addWidget(import);
    buttons->addWidget(exportList);
    buttons->addStretch(1);
    buttons->addWidget(save);
    buttons->addWidget(close);
    column->addLayout(buttons);
    connect(fetch, &QPushButton::clicked, this, [this] { fetchFromSuppliers(); });
    connect(import, &QPushButton::clicked, this, &BomCostDialog::importOffers);
    connect(exportList, &QPushButton::clicked, this, &BomCostDialog::exportOffers);
    // Enter ends the typing of a number; it must not close the window or ask the suppliers.
    for (QPushButton* button : {fetch, import, exportList, save, close}) button->setAutoDefault(false);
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
        for (QLineEdit* line : {m_farnellKey, m_farnellStore, m_tmeToken, m_tmeSecret, m_digikeyId, m_digikeySecret, m_country}) {
            kept.setValue(QStringLiteral("cost/") + line->objectName(), line->text().trimmed());
        }
    });
    resize(1180, 680);
    recompute();
}

core::CostOptions BomCostDialog::options() const {
    core::CostOptions options;
    options.boards = m_boards->value();
    options.sparePercent = m_sparePercent->value();
    options.spareMinimum = m_spareMinimum->value();
    options.currency = m_currency->text().trimmed().toUpper().toStdString();
    if (options.currency.empty()) options.currency = "EUR";
    options.rates = readRates(m_rates->text());
    return options;
}

core::Board BomCostDialog::listed() const {
    const std::string variant = m_variant ? m_variant->currentData().toString().toStdString() : std::string();
    core::Board board = m_session.board.withVariant(variant);
    if (!board.footprints.empty()) return board;
    // Nothing on the board yet: the parts of the schematic, the units of one part once.
    std::set<std::string> seen;
    const std::function<void(const core::Schematic&)> gather = [&](const core::Schematic& sheet) {
        for (const core::SchSymbol& symbol : sheet.symbols) {
            if (symbol.symbol.power || symbol.reference.empty() || symbol.reference.front() == '#' || !seen.insert(symbol.reference).second) continue;
            core::Footprint part;
            part.reference = symbol.reference;
            part.value = symbol.value;
            part.name = symbol.footprint;
            part.fields = symbol.fields;
            part.doNotPlace = symbol.doNotPlace;
            part.pads.emplace_back();   // a footprint without a pad counts as a drawing
            board.footprints.push_back(std::move(part));
        }
        for (const core::Schematic& child : sheet.children) gather(child);
    };
    gather(board.schematic);
    return board;
}

void BomCostDialog::recompute() {
    const core::Board board = listed();
    const core::BomCost cost = io::costBom(board, m_session.board.offers, options());
    // A variant has part numbers of its own (Assembly Variants): here those of the board are typed.
    const bool editable = !m_variant || m_variant->currentIndex() == 0;
    std::map<std::string, const core::Footprint*> parts;
    int left = 0;
    for (const core::Footprint& footprint : board.footprints) {
        parts[footprint.reference] = &footprint;
        left += footprint.doNotPlace;
    }
    m_filling = true;
    m_references.clear();
    m_table->setRowCount(static_cast<int>(cost.lines.size()));
    for (int row = 0; row < static_cast<int>(cost.lines.size()); ++row) {
        const core::CostLine& line = cost.lines[static_cast<std::size_t>(row)];
        m_references.push_back(line.references);
        QStringList references;
        for (const std::string& reference : line.references) references << QString::fromStdString(reference);
        const auto put = [&](int column, const QString& text, bool right = false) {
            auto* item = new QTableWidgetItem(text);
            if (right) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            if (!editable || !fieldOf(column)) item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            m_table->setItem(row, column, item);
        };
        put(References, references.join(QStringLiteral(" ")));
        put(Value, QString::fromStdString(line.value));
        put(Package, QString::fromStdString(line.footprint));
        put(Manufacturer, QString::fromStdString(line.manufacturer));
        put(Mpn, QString::fromStdString(line.mpn));
        // The lines are not parted by the LCSC number: where the parts of one differ, all of them are shown.
        QStringList lcsc;
        for (const std::string& reference : line.references) {
            const auto part = parts.find(reference);
            if (part == parts.end()) continue;
            const auto number = part->second->fields.find("lcsc");
            if (number != part->second->fields.end() && !number->second.empty() && !lcsc.contains(QString::fromStdString(number->second))) lcsc << QString::fromStdString(number->second);
        }
        put(Lcsc, lcsc.join(QLatin1Char(' ')));
        put(SupplierPn, QString::fromStdString(line.supplierPn));
        put(Needed, QString::number(line.needed), true);
        if (line.purchase && line.offer) {
            QStringList notes;
            if (line.purchase->moreForLess) notes << tr("more pieces bought: they cost less in all");
            if (line.purchase->shortOfStock) notes << tr("short of stock (%1 in stock)").arg(line.offer->stock);
            if (!line.offer->fetched.empty()) notes << tr("prices of %1").arg(QString::fromStdString(line.offer->fetched));
            put(Supplier, QString::fromStdString(line.offer->supplier + (line.offer->sku.empty() ? "" : " " + line.offer->sku)));
            put(Bought, QString::number(line.purchase->quantity), true);
            put(PriceFrom, QString::number(line.purchase->priceFrom), true);
            put(UnitPrice, money(line.purchase->unitPrice) + QStringLiteral(" ") + QString::fromStdString(line.offer->currency), true);
            put(LineTotal, money(line.total), true);
            put(Note, notes.join(QStringLiteral("; ")));
        } else {
            for (int column = Supplier; column < Note; ++column) put(column, QString());
            put(Note, tr(line.note.c_str()));
        }
    }
    m_filling = false;
    // Without a single offer the columns of the prices only take room.
    for (int column = Supplier; column < Note; ++column) m_table->setColumnHidden(column, m_session.board.offers.empty());
    m_table->resizeColumnsToContents();
    // A long list of references leaves room for the rest; the whole of it is in the tip of its cell.
    for (const auto& [column, widest] : {std::pair{int(References), 220}, std::pair{int(Value), 220}, std::pair{int(Package), 200}}) {
        m_table->setColumnWidth(column, std::min(m_table->columnWidth(column), widest));
        for (int row = 0; row < m_table->rowCount(); ++row) {
            if (QTableWidgetItem* item = m_table->item(row, column)) item->setToolTip(item->text());
        }
    }
    // Room to type into.
    for (int column : {int(Manufacturer), int(Mpn), int(Lcsc), int(SupplierPn)}) m_table->setColumnWidth(column, std::max(m_table->columnWidth(column), column == Lcsc ? 90 : 130));
    filterLines();
    const QString currency = QString::fromStdString(cost.currency);
    int pieces = 0;
    for (const core::CostLine& line : cost.lines) pieces += line.perBoard;
    QString summary = tr("%1 lines, %2 parts on a board.").arg(cost.lines.size()).arg(pieces);
    if (left > 0) summary += QStringLiteral(" ") + tr("Not placed and left out: %1.").arg(left);
    if (cost.unpriced < static_cast<int>(cost.lines.size())) {
        summary += QStringLiteral(" ") + tr("%1 boards: %2 %3, one board %4 %3.").arg(cost.boards).arg(money(cost.total), currency, money(cost.perBoard));
    }
    if (cost.unpriced > 0) summary += QStringLiteral(" ") + tr("%1 lines have no price and are not counted.").arg(cost.unpriced);
    if (cost.shortOfStock > 0) summary += QStringLiteral(" ") + tr("%1 lines are short of stock at the cheapest supplier.").arg(cost.shortOfStock);
    m_summary->setText(summary);
}

void BomCostDialog::filterLines() {
    for (int row = 0; row < m_table->rowCount(); ++row) {
        bool numbered = false;
        for (int column : {int(Mpn), int(Lcsc), int(SupplierPn)}) numbered = numbered || !m_table->item(row, column)->text().isEmpty();
        m_table->setRowHidden(row, m_missing->isChecked() && numbered);
    }
}

void BomCostDialog::typed(QTableWidgetItem* item) {
    const char* name = item ? fieldOf(item->column()) : nullptr;
    if (m_filling || !name || item->row() >= static_cast<int>(m_references.size())) return;
    const int column = item->column();
    const std::vector<std::string> references = m_references[static_cast<std::size_t>(item->row())];
    const std::string text = item->text().trimmed().toStdString();
    m_session.checkpoint();
    if (m_session.board.setPartField(references, name, text) == 0) {
        m_session.forgetCheckpoint();
        return;
    }
    m_session.notify();
    // The table is made anew once the cell has finished its editing; the line may join another one then.
    QTimer::singleShot(0, this, [this, column, reference = references.front()] {
        recompute();
        for (std::size_t row = 0; row < m_references.size(); ++row) {
            const auto& own = m_references[row];
            if (std::find(own.begin(), own.end(), reference) != own.end()) m_table->setCurrentCell(static_cast<int>(row), column);
        }
    });
}

void BomCostDialog::copyCells() {
    // As a spreadsheet takes it: tabs between the cells, a line for each row, from corner to corner of what is chosen.
    int left = Columns, right = -1, top = m_table->rowCount(), bottom = -1;
    for (const QTableWidgetItem* item : m_table->selectedItems()) {
        left = std::min(left, item->column()), right = std::max(right, item->column());
        top = std::min(top, item->row()), bottom = std::max(bottom, item->row());
    }
    QStringList lines;
    for (int row = top; row <= bottom; ++row) {
        if (m_table->isRowHidden(row)) continue;
        QStringList cells;
        for (int column = left; column <= right; ++column) {
            if (!m_table->isColumnHidden(column)) cells << (m_table->item(row, column)->isSelected() ? m_table->item(row, column)->text() : QString());
        }
        lines << cells.join(QLatin1Char('\t'));
    }
    if (!lines.isEmpty()) QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
}

void BomCostDialog::pasteCells() {
    QString text = QApplication::clipboard()->text();
    text.remove(QLatin1Char('\r'));
    while (text.endsWith(QLatin1Char('\n'))) text.chop(1);
    if (text.isEmpty() || m_table->currentRow() < 0 || (m_variant && m_variant->currentIndex() > 0)) return;
    const QStringList lines = text.split(QLatin1Char('\n'));
    const auto cell = [](const QString& line, int column) { return line.split(QLatin1Char('\t')).value(column).trimmed(); };
    std::vector<std::tuple<int, const char*, std::string>> cells;
    if (lines.size() == 1 && !text.contains(QLatin1Char('\t'))) {
        // One text for all the cells chosen.
        for (const QTableWidgetItem* item : m_table->selectedItems()) {
            if (fieldOf(item->column())) cells.push_back({item->row(), fieldOf(item->column()), text.trimmed().toStdString()});
        }
    } else {
        int row = m_table->currentRow(), first = m_table->currentColumn();
        for (const QTableWidgetItem* item : m_table->selectedItems()) row = std::min(row, item->row()), first = std::min(first, item->column());
        for (const QString& line : lines) {
            while (row < m_table->rowCount() && m_table->isRowHidden(row)) ++row;
            if (row >= m_table->rowCount()) break;
            for (int k = 0; k <= line.count(QLatin1Char('\t')); ++k) {
                if (fieldOf(first + k)) cells.push_back({row, fieldOf(first + k), cell(line, k).toStdString()});
            }
            ++row;
        }
    }
    if (cells.empty()) return;
    m_session.checkpoint();
    int changed = 0;
    for (const auto& [row, name, value] : cells) changed += m_session.board.setPartField(m_references[static_cast<std::size_t>(row)], name, value);
    if (changed == 0) {
        m_session.forgetCheckpoint();
        return;
    }
    m_session.notify();
    recompute();
}

void BomCostDialog::takeBack(bool undo) {
    if (undo ? m_session.undo() : m_session.redo()) {
        m_session.notify();
        recompute();
    }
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
        QUrl url(supplierUrl("MOUSER", QStringLiteral("https://api.mouser.com")) + QStringLiteral("/api/v1/search/partnumber"));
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
    keep(found);
    recompute();
    problems.removeDuplicates();
    if (!problems.isEmpty()) QMessageBox::warning(this, tr("Prices from Mouser"), problems.join(QStringLiteral("\n")));
    return static_cast<int>(found.size());
}

std::vector<std::string> BomCostDialog::partNumbers() const {
    std::set<std::string> numbers;
    for (const core::Footprint& footprint : m_session.board.footprints) {
        const auto found = footprint.fields.find("mpn");
        if (found != footprint.fields.end() && !found->second.empty() && !footprint.doNotPlace) numbers.insert(found->second);
    }
    return {numbers.begin(), numbers.end()};
}

QByteArray BomCostDialog::ask(const QNetworkRequest& request, const QByteArray& verb, const QByteArray& body, QString* error) {
    if (!m_network) m_network = new QNetworkAccessManager(this);
    QNetworkRequest timed = request;
    timed.setTransferTimeout(30000);
    QNetworkReply* reply = m_network->sendCustomRequest(timed, verb, body);
    QEventLoop wait;
    connect(reply, &QNetworkReply::finished, &wait, &QEventLoop::quit);
    wait.exec();
    QByteArray answer = reply->readAll();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError || status >= 400) {
        if (error) {
            // The supplier's own words, when it sends some.
            const QJsonObject object = QJsonDocument::fromJson(answer).object();
            QString said;
            for (const char* key : {"error_description", "message", "Message", "ErrorMessage", "detail", "error"}) {
                const QJsonValue value = object.value(QLatin1String(key));
                if (value.isString() && !value.toString().isEmpty()) {
                    said = value.toString();
                    break;
                }
            }
            *error = said.isEmpty() ? reply->errorString() : said;
        }
        answer.clear();
    }
    reply->deleteLater();
    return answer;
}

void BomCostDialog::keep(const std::vector<core::Offer>& found) {
    if (found.empty()) return;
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

namespace {
bool sameNumber(const std::string& a, const QString& b) { return QString::fromStdString(a).compare(b, Qt::CaseInsensitive) == 0; }
QString today() { return QDate::currentDate().toString(Qt::ISODate); }
// The currency an element14 store sells in.
QString storeCurrency(const QString& store) {
    static const std::pair<const char*, const char*> known[] = {{"uk.", "GBP"}, {"newark", "USD"}, {"cz.", "CZK"}, {"pl.", "PLN"}, {"hu.", "HUF"},
                                                               {"se.", "SEK"}, {"dk.", "DKK"}, {"no.", "NOK"}, {"ch.", "CHF"}, {"ro.", "RON"}, {"bg.", "BGN"}};
    for (const auto& [prefix, currency] : known) {
        if (store.contains(QLatin1String(prefix))) return QLatin1String(currency);
    }
    return QStringLiteral("EUR");
}
}  // namespace

int BomCostDialog::fetchFromFarnell() {
    const QString key = m_farnellKey->text().trimmed(), store = m_farnellStore->text().trimmed();
    if (key.isEmpty() || store.isEmpty()) {
        QMessageBox::information(this, tr("Prices from Farnell"), tr("Type the API key of your element14 partner account and the store first."));
        return 0;
    }
    const std::vector<std::string> all = partNumbers();
    if (all.empty()) return 0;
    QProgressDialog progress(tr("Asking Farnell..."), tr("Stop"), 0, static_cast<int>(all.size()), this);
    progress.setWindowModality(Qt::WindowModal);
    std::vector<core::Offer> found;
    QStringList problems;
    for (std::size_t i = 0; i < all.size() && !progress.wasCanceled(); ++i) {
        const QString number = QString::fromStdString(all[i]);
        QUrl url(supplierUrl("FARNELL", QStringLiteral("https://api.element14.com")) + QStringLiteral("/catalog/products"));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("term"), QStringLiteral("manuPartNum:") + QString::fromUtf8(QUrl::toPercentEncoding(number)));
        query.addQueryItem(QStringLiteral("storeInfo.id"), store);
        query.addQueryItem(QStringLiteral("resultsSettings.offset"), QStringLiteral("0"));
        query.addQueryItem(QStringLiteral("resultsSettings.numberOfResults"), QStringLiteral("10"));
        query.addQueryItem(QStringLiteral("resultsSettings.responseGroup"), QStringLiteral("large"));
        query.addQueryItem(QStringLiteral("callInfo.responseDataFormat"), QStringLiteral("JSON"));
        query.addQueryItem(QStringLiteral("callInfo.apiKey"), key);
        url.setQuery(query);
        QString error;
        const QByteArray answer = ask(QNetworkRequest(url), "GET", {}, &error);
        if (!error.isEmpty()) problems << error;
        for (core::Offer& offer : io::offersFromFarnell(answer.toStdString(), today().toStdString(), storeCurrency(store).toStdString())) {
            if (sameNumber(offer.mpn, number)) found.push_back(std::move(offer));
        }
        progress.setValue(static_cast<int>(i + 1));
    }
    keep(found);
    recompute();
    problems.removeDuplicates();
    if (!problems.isEmpty()) QMessageBox::warning(this, tr("Prices from Farnell"), problems.join(QStringLiteral("\n")));
    return static_cast<int>(found.size());
}

int BomCostDialog::fetchFromTme() {
    const QString token = m_tmeToken->text().trimmed(), secret = m_tmeSecret->text().trimmed();
    if (token.isEmpty() || secret.isEmpty()) {
        QMessageBox::information(this, tr("Prices from TME"), tr("Type the token and the secret of your TME API application first."));
        return 0;
    }
    const std::vector<std::string> all = partNumbers();
    if (all.empty()) return 0;
    const QString base = supplierUrl("TME", QStringLiteral("https://api.tme.eu"));
    // A short-lived access token for the application (OAuth 2, client credentials).
    QNetworkRequest login{QUrl(base + QStringLiteral("/auth/token"))};
    login.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    login.setRawHeader("Authorization", "Basic " + (token + QLatin1Char(':') + secret).toUtf8().toBase64());
    QString error;
    const QByteArray granted = ask(login, "POST", "grant_type=client_credentials", &error);
    const QString access = QJsonDocument::fromJson(granted).object().value(QStringLiteral("access_token")).toString();
    if (access.isEmpty()) {
        QMessageBox::warning(this, tr("Prices from TME"), tr("TME did not let the application in: %1").arg(error.isEmpty() ? QString::fromUtf8(granted.left(200)) : error));
        return 0;
    }
    QProgressDialog progress(tr("Asking TME..."), tr("Stop"), 0, static_cast<int>(all.size()), this);
    progress.setWindowModality(Qt::WindowModal);
    std::vector<core::Offer> found;
    QStringList problems;
    const QString currency = m_currency->text().trimmed().toUpper().isEmpty() ? QStringLiteral("EUR") : m_currency->text().trimmed().toUpper();
    // Fifty symbols to a question. TME's symbol is often the maker's number; parts TME names otherwise are not found.
    for (std::size_t first = 0; first < all.size() && !progress.wasCanceled(); first += 50) {
        QUrl url(base + QStringLiteral("/products/data"));
        QUrlQuery query;
        std::vector<QString> asked;
        for (std::size_t i = first; i < std::min(all.size(), first + 50); ++i) {
            asked.push_back(QString::fromStdString(all[i]));
            query.addQueryItem(QStringLiteral("symbols[]"), QString::fromUtf8(QUrl::toPercentEncoding(asked.back())));
        }
        query.addQueryItem(QStringLiteral("scope[]"), QStringLiteral("prices"));
        query.addQueryItem(QStringLiteral("scope[]"), QStringLiteral("stock"));
        query.addQueryItem(QStringLiteral("currency"), currency);
        if (!m_country->text().trimmed().isEmpty()) query.addQueryItem(QStringLiteral("country"), m_country->text().trimmed().toUpper());
        url.setQuery(query);
        QNetworkRequest request(url);
        request.setRawHeader("Authorization", "Bearer " + access.toUtf8());
        QString problem;
        const QByteArray answer = ask(request, "GET", {}, &problem);
        if (!problem.isEmpty()) problems << problem;
        for (core::Offer& offer : io::offersFromTme(answer.toStdString(), today().toStdString())) {
            // The answer names TME's symbol only: the maker's number is the one asked under that symbol.
            for (const QString& number : asked) {
                if (sameNumber(offer.sku, number)) offer.mpn = number.toStdString();
            }
            found.push_back(std::move(offer));
        }
        progress.setValue(static_cast<int>(std::min(all.size(), first + 50)));
    }
    keep(found);
    recompute();
    problems.removeDuplicates();
    if (!problems.isEmpty()) QMessageBox::warning(this, tr("Prices from TME"), problems.join(QStringLiteral("\n")));
    return static_cast<int>(found.size());
}

int BomCostDialog::fetchFromDigikey() {
    const QString id = m_digikeyId->text().trimmed(), secret = m_digikeySecret->text().trimmed();
    if (id.isEmpty() || secret.isEmpty()) {
        QMessageBox::information(this, tr("Prices from DigiKey"), tr("Type the client id and the client secret of your DigiKey API application first."));
        return 0;
    }
    const std::vector<std::string> all = partNumbers();
    if (all.empty()) return 0;
    const QString base = supplierUrl("DIGIKEY", QStringLiteral("https://api.digikey.com"));
    QNetworkRequest login{QUrl(base + QStringLiteral("/v1/oauth2/token"))};
    login.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("client_id"), QString::fromUtf8(QUrl::toPercentEncoding(id)));
    form.addQueryItem(QStringLiteral("client_secret"), QString::fromUtf8(QUrl::toPercentEncoding(secret)));
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("client_credentials"));
    QString error;
    const QByteArray granted = ask(login, "POST", form.toString(QUrl::FullyEncoded).toUtf8(), &error);
    const QString access = QJsonDocument::fromJson(granted).object().value(QStringLiteral("access_token")).toString();
    if (access.isEmpty()) {
        QMessageBox::warning(this, tr("Prices from DigiKey"), tr("DigiKey did not let the application in: %1").arg(error.isEmpty() ? QString::fromUtf8(granted.left(200)) : error));
        return 0;
    }
    const QString currency = m_currency->text().trimmed().toUpper().isEmpty() ? QStringLiteral("EUR") : m_currency->text().trimmed().toUpper();
    QProgressDialog progress(tr("Asking DigiKey..."), tr("Stop"), 0, static_cast<int>(all.size()), this);
    progress.setWindowModality(Qt::WindowModal);
    std::vector<core::Offer> found;
    QStringList problems;
    for (std::size_t i = 0; i < all.size() && !progress.wasCanceled(); ++i) {
        const QString number = QString::fromStdString(all[i]);
        QUrl url(base + QStringLiteral("/products/v4/search/") + QString::fromUtf8(QUrl::toPercentEncoding(number)) + QStringLiteral("/productdetails"), QUrl::StrictMode);
        QNetworkRequest request(url);
        request.setRawHeader("Authorization", "Bearer " + access.toUtf8());
        request.setRawHeader("X-DIGIKEY-Client-Id", id.toUtf8());
        request.setRawHeader("X-DIGIKEY-Locale-Currency", currency.toUtf8());
        if (!m_country->text().trimmed().isEmpty()) request.setRawHeader("X-DIGIKEY-Locale-Site", m_country->text().trimmed().toUpper().toUtf8());
        request.setRawHeader("X-DIGIKEY-Locale-Language", "en");
        QString problem;
        const QByteArray answer = ask(request, "GET", {}, &problem);
        // A part DigiKey does not have answers 404: not a problem to report.
        if (!problem.isEmpty() && !problem.contains(QStringLiteral("not found"), Qt::CaseInsensitive)) problems << number + QStringLiteral(": ") + problem;
        for (core::Offer& offer : io::offersFromDigikey(answer.toStdString(), today().toStdString(), currency.toStdString())) {
            if (sameNumber(offer.mpn, number)) found.push_back(std::move(offer));
        }
        progress.setValue(static_cast<int>(i + 1));
    }
    keep(found);
    recompute();
    problems.removeDuplicates();
    if (!problems.isEmpty()) QMessageBox::warning(this, tr("Prices from DigiKey"), problems.join(QStringLiteral("\n")));
    return static_cast<int>(found.size());
}

int BomCostDialog::fetchFromSuppliers() {
    if (partNumbers().empty()) {
        QMessageBox::information(this, tr("Prices from Suppliers"), tr("No part of the board has a part number (field mpn)."));
        return 0;
    }
    int found = 0;
    bool any = false;
    if (!m_mouserKey->text().trimmed().isEmpty()) any = true, found += fetchFromMouser();
    if (!m_farnellKey->text().trimmed().isEmpty()) any = true, found += fetchFromFarnell();
    if (!m_tmeToken->text().trimmed().isEmpty() && !m_tmeSecret->text().trimmed().isEmpty()) any = true, found += fetchFromTme();
    if (!m_digikeyId->text().trimmed().isEmpty() && !m_digikeySecret->text().trimmed().isEmpty()) any = true, found += fetchFromDigikey();
    if (!any) {
        m_accounts->setChecked(true);
        QMessageBox::information(this, tr("Prices from Suppliers"), tr("Fill in the account of at least one supplier: Mouser, Farnell, TME or DigiKey."));
    }
    return found;
}

void BomCostDialog::importOffers() {
    const QString path = QFileDialog::getOpenFileName(this, tr("Import Offers"), lastFolder(), tr("Tables (*.csv *.txt)"));
    if (path.isEmpty()) return;
    std::vector<int> skipped;
    std::vector<core::Offer> read;
    try {
        read = io::offersFromCsv(io::readTextFile(path.toStdString()), &skipped);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Import Offers"), findings::inLanguage(error.what()));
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
    const QString path = QFileDialog::getSaveFileName(this, tr("Export Offers"), inLastFolder(QStringLiteral("offers.csv")), tr("Tables (*.csv)"));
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
        QMessageBox::warning(this, tr("Export Offers"), findings::inLanguage(error.what()));
    }
}

void BomCostDialog::saveTable(const QString& kind) {
    const bool prices = kind == QStringLiteral("prices");
    const bool ours = prices || kind.isEmpty();   // a maker takes the table as it is told, as CSV
    QString name = QString::fromStdString(m_session.board.name);
    if (m_variant && m_variant->currentIndex() > 0) name += QLatin1Char('-') + m_variant->currentText();
    name += prices ? QStringLiteral("-cost") : QStringLiteral("-bom") + (kind.isEmpty() ? QString() : QLatin1Char('-') + kind);
    name.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]+")), QStringLiteral("_"));
    QString chosen;
    QString path = QFileDialog::getSaveFileName(this, tr("Save"), inLastFolder(name + (ours ? QStringLiteral(".xlsx") : QStringLiteral(".csv"))),
                                                ours ? tr("Workbooks (*.xlsx);;Tables (*.csv)") : tr("Tables (*.csv)"), &chosen);
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += chosen.contains(QStringLiteral("csv")) || !ours ? QStringLiteral(".csv") : QStringLiteral(".xlsx");
    const core::Board board = listed();
    const std::string table = prices ? io::bomCostCsv(io::costBom(board, m_session.board.offers, options())) : io::bomCsv(board, kind.toStdString());
    try {
        io::writeTextFile(path.toStdString(), path.endsWith(QStringLiteral(".xlsx"), Qt::CaseInsensitive) ? io::xlsxFromCsv(table, prices ? "Cost" : "BOM") : table);
        m_summary->setText(tr("Written: %1").arg(QDir::toNativeSeparators(path)));
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Save"), findings::inLanguage(error.what()));
    }
}
