#pragma once

// The bill of materials of a board, with the part numbers typed right into it, and its costing: what its parts cost for a batch of boards, from the offers of suppliers kept with
// the board (prices by quantity, stock, minimum and step), each line bought where it costs least in all.
// Offers come from a table (any supplier, by hand) or from Mouser's search API with the user's key.

#include <QDialog>
#include <QByteArray>

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Pricing.h"

namespace ctrlboard::mcp {
class Session;
}

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QNetworkAccessManager;
class QNetworkRequest;
class QSpinBox;
class QTableWidget;
class QTableWidgetItem;
class QToolButton;

class BomCostDialog : public QDialog {
    Q_OBJECT
public:
    BomCostDialog(ctrlboard::mcp::Session& session, QWidget* parent = nullptr);

    // The costing again, from the boards, spares, currency and rates of the window.
    void recompute();
    // Offers of Mouser for every part number of the board, asked ten at a time; returns how many offers came.
    int fetchFromMouser();
    // The same from Farnell (element14 key and store), TME (token and secret of a TME API application) and
    // DigiKey (client id and secret of a DigiKey API application): returns how many offers came.
    int fetchFromFarnell();
    int fetchFromTme();
    int fetchFromDigikey();
    // From every supplier whose account is filled in; returns how many offers came in all.
    int fetchFromSuppliers();

private:
    // The part numbers (field mpn) of the parts that are placed, each once.
    std::vector<std::string> partNumbers() const;
    // Waits for an answer: its body, or empty with `error` set.
    QByteArray ask(const QNetworkRequest& request, const QByteArray& verb, const QByteArray& body, QString* error);
    // Offers found are kept with the board: an offer of the same supplier and numbers is replaced.
    void keep(const std::vector<ctrlboard::core::Offer>& found);
    void importOffers();
    void exportOffers();
    // Writes the bill of materials ("" ours, "jlcpcb", "pcbway") or, with "prices", the costing.
    void saveTable(const QString& kind);
    // The board the table is of: the chosen variant, or the schematic alone while nothing is on the board.
    ctrlboard::core::Board listed() const;
    ctrlboard::core::CostOptions options() const;
    // A field typed into a line goes to all its parts, on the board and in the schematic.
    void typed(QTableWidgetItem* item);
    void copyCells();
    void pasteCells();
    void takeBack(bool undo);
    void filterLines();
    ctrlboard::mcp::Session& m_session;
    QSpinBox* m_boards = nullptr;
    QDoubleSpinBox* m_sparePercent = nullptr;
    QSpinBox* m_spareMinimum = nullptr;
    QLineEdit* m_currency = nullptr;
    QLineEdit* m_rates = nullptr;
    QLineEdit* m_mouserKey = nullptr;
    QLineEdit* m_farnellKey = nullptr;
    QLineEdit* m_farnellStore = nullptr;
    QLineEdit* m_tmeToken = nullptr;
    QLineEdit* m_tmeSecret = nullptr;
    QLineEdit* m_digikeyId = nullptr;
    QLineEdit* m_digikeySecret = nullptr;
    QLineEdit* m_country = nullptr;
    QTableWidget* m_table = nullptr;
    QComboBox* m_variant = nullptr;
    QCheckBox* m_missing = nullptr;   // only the lines without a part number
    QToolButton* m_accounts = nullptr;
    bool m_filling = false;
    std::vector<std::vector<std::string>> m_references;   // of each row
    QLabel* m_summary = nullptr;
    QNetworkAccessManager* m_network = nullptr;
};
