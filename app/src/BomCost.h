#pragma once

// The costing of a board: what its parts cost for a batch of boards, from the offers of suppliers kept with
// the board (prices by quantity, stock, minimum and step), each line bought where it costs least in all.
// Offers come from a table (any supplier, by hand) or from Mouser's search API with the user's key.

#include <QDialog>

namespace ctrlboard::mcp {
class Session;
}

class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QNetworkAccessManager;
class QSpinBox;
class QTableWidget;

class BomCostDialog : public QDialog {
    Q_OBJECT
public:
    BomCostDialog(ctrlboard::mcp::Session& session, QWidget* parent = nullptr);

    // The costing again, from the boards, spares, currency and rates of the window.
    void recompute();
    // Offers of Mouser for every part number of the board, asked ten at a time; returns how many offers came.
    int fetchFromMouser();

private:
    void importOffers();
    void exportOffers();
    void saveTable();
    ctrlboard::mcp::Session& m_session;
    QSpinBox* m_boards = nullptr;
    QDoubleSpinBox* m_sparePercent = nullptr;
    QSpinBox* m_spareMinimum = nullptr;
    QLineEdit* m_currency = nullptr;
    QLineEdit* m_rates = nullptr;
    QLineEdit* m_mouserKey = nullptr;
    QTableWidget* m_table = nullptr;
    QLabel* m_summary = nullptr;
    QNetworkAccessManager* m_network = nullptr;
};
