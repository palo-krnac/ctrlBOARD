#pragma once

// The project on paper: the sheets of the schematic, the board as a whole, assembly drawings of its sides and
// every layer as it is made (drawn from the files the maker gets), into a PDF or on a printer. And the window that
// chooses among them, with a picture of each page.

#include <QDialog>
#include <QSizeF>
#include <QString>
#include <QStringList>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/io/GerberView.h"
#include "ctrlboard/io/Style.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPainter;
class QPrinter;
class QPushButton;
class QToolButton;

struct PaperOptions {
    enum class Colours { White, Black, Screen };   // in colour on white, black on white, as on the screen
    enum class Page { Drawn, A4, A3, Letter };     // Drawn: a sheet of the schematic on its own size, the board on A4

    bool sheets = true;                            // the sheets of the schematic...
    std::optional<std::vector<int>> onlySheet;     // ...or this one alone
    // Of the board: "all", "assembly-front", "assembly-back" and names of layers as their files have them ("F_Cu").
    QStringList board = {QStringLiteral("all"), QStringLiteral("assembly-front"), QStringLiteral("assembly-back")};
    Colours colours = Colours::White;
    Page page = Page::Drawn;
    double scale = 0;                              // of the board: 1 = its true size, 0 = as large as the page allows
    bool mirrorBack = true;                        // the back as it is seen from the back
};

class Paper {
public:
    Paper(const ctrlboard::core::Board& board, const PaperOptions& options);

    // What can be drawn of the board: the key for PaperOptions::board and its name for people.
    static std::vector<std::pair<QString, QString>> boardPages(const ctrlboard::core::Board& board);

    int count() const { return static_cast<int>(m_pages.size()); }
    QString title(int page) const { return m_pages[static_cast<std::size_t>(page)].title; }
    // The size of the page in millimetres.
    QSizeF size(int page) const;
    // How many times larger than it is the board is drawn on a page of this size; 0 for a sheet of the schematic.
    double scaleOf(int page, QSizeF room) const;
    // Draws a page into a room of `room` millimetres; the painter's unit is a millimetre.
    void paint(QPainter& painter, int page, QSizeF room, double margin) const;

    bool writePdf(const QString& path, QString* error = nullptr) const;
    // Each page as large as the paper in the printer allows (the board in its scale). Returns the pages printed.
    int print(QPrinter& printer) const;

private:
    struct Page {
        QString title;
        QString key;                 // of the board; empty for a sheet
        std::string svg;             // of a sheet
        QSizeF natural;              // millimetres
    };
    const ctrlboard::io::GerberImage& made(const QString& layer) const;
    void paintBoard(QPainter& painter, const Page& page) const;
    ctrlboard::core::Board m_board;
    PaperOptions m_options;
    std::vector<Page> m_pages;
    ctrlboard::io::DrawingStyle m_style;
    double m_left = 0, m_right = 0, m_bottom = 0, m_top = 0;   // the room of the board, millimetres
    QSizeF m_size;                                             // of the board itself
    mutable std::map<std::string, std::string> m_files;
    mutable std::map<QString, ctrlboard::io::GerberImage> m_images;
};

class PaperDialog : public QDialog {
    Q_OBJECT
public:
    // `sheet`: the sheet of the schematic that is open, by the indices of its boxes. `path`: the file proposed.
    PaperDialog(const ctrlboard::core::Board& board, std::vector<int> sheet, QString path, QWidget* parent = nullptr);
    PaperOptions options() const;
    int pages() const;
    QString written() const { return m_written; }

private:
    void again();
    void turnTo(int page);
    void savePdf();
    void printIt();
    const ctrlboard::core::Board& m_board;
    std::vector<int> m_sheet;
    QString m_path, m_written;
    std::unique_ptr<Paper> m_paper;
    int m_page = 0;
    QComboBox* m_sheets = nullptr;
    QListWidget* m_layers = nullptr;
    QComboBox* m_colours = nullptr;
    QComboBox* m_size = nullptr;
    QComboBox* m_scale = nullptr;
    QCheckBox* m_mirror = nullptr;
    class PaperPicture* m_picture = nullptr;
    QLabel* m_title = nullptr;
    QToolButton* m_previous = nullptr;
    QToolButton* m_next = nullptr;
    QPushButton* m_save = nullptr;
    QPushButton* m_print = nullptr;
};
