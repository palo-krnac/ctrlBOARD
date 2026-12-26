#include "DocumentPage.h"
#include "Findings.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <stdexcept>

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGraphicsPixmapItem>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QStringDecoder>
#include <QFontDatabase>
#include <QSvgRenderer>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QXmlStreamReader>
#ifdef CTRLBOARD_PDF
#include <QPdfDocument>
#include <QPdfView>
#endif

#include "GerberViewer.h"
#include "Icons.h"
#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Mechanical.h"
#include "ctrlboard/io/Outputs.h"
#include "ctrlboard/io/Stl.h"
#include "ctrlboard/io/View3d.h"
#include "ctrlboard/step/Step.h"

namespace core = ctrlboard::core;
namespace io = ctrlboard::io;

namespace {

constexpr qint64 kMostText = 8 * 1024 * 1024;   // of a text file: more is cut off, and said so

QByteArray readAll(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error(file.errorString().toStdString());
    return file.readAll();
}

// UTF-8, else the Latin letters of an old file: something readable in any case.
QString asText(const QByteArray& bytes) {
    if (bytes.startsWith("\xff\xfe") || bytes.startsWith("\xfe\xff")) {
        QStringDecoder decode(QStringDecoder::Utf16);
        return decode(bytes);
    }
    QStringDecoder decode(QStringDecoder::Utf8);
    const QString text = decode(bytes);
    return decode.hasError() ? QString::fromLatin1(bytes) : text;
}

// A picture that can be zoomed with the wheel and moved with the mouse.
class PictureView : public QGraphicsView {
public:
    PictureView(const QPixmap& picture, QWidget* parent) : QGraphicsView(parent) {
        setObjectName(QStringLiteral("documentPicture"));
        auto* scene = new QGraphicsScene(this);
        m_item = scene->addPixmap(picture);
        m_item->setTransformationMode(Qt::SmoothTransformation);
        setScene(scene);
        setDragMode(QGraphicsView::ScrollHandDrag);
        setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
        setRenderHint(QPainter::SmoothPixmapTransform);
        setFrameShape(QFrame::NoFrame);
    }
    void whole() {
        // A small picture is shown as large as it is, a large one as the window has room.
        resetTransform();
        const QSizeF size = m_item->boundingRect().size();
        if (size.width() > viewport()->width() || size.height() > viewport()->height()) fitInView(m_item, Qt::KeepAspectRatio);
        m_touched = false;
    }
    void nearer(double by) {
        const double now = transform().m11();
        if (now * by < 0.02 || now * by > 60) return;
        scale(by, by);
        m_touched = true;
    }

protected:
    void wheelEvent(QWheelEvent* event) override { nearer(std::pow(1.2, event->angleDelta().y() / 120.0)); }
    void resizeEvent(QResizeEvent* event) override {
        QGraphicsView::resizeEvent(event);
        if (!m_touched) whole();
    }
    void mouseDoubleClickEvent(QMouseEvent*) override { whole(); }

private:
    QGraphicsPixmapItem* m_item = nullptr;
    bool m_touched = false;
};

QTableWidget* tableOf(const std::vector<QStringList>& rows, QWidget* parent) {
    qsizetype columns = 0;
    for (const QStringList& row : rows) columns = std::max(columns, row.size());
    auto* table = new QTableWidget(static_cast<int>(rows.size()), static_cast<int>(columns), parent);
    table->setObjectName(QStringLiteral("documentTable"));
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    for (std::size_t r = 0; r < rows.size(); ++r) {
        for (qsizetype c = 0; c < rows[r].size(); ++c) {
            if (!rows[r][c].isEmpty()) table->setItem(static_cast<int>(r), static_cast<int>(c), new QTableWidgetItem(rows[r][c]));
        }
    }
    table->resizeColumnsToContents();
    for (int c = 0; c < table->columnCount(); ++c) table->setColumnWidth(c, std::min(table->columnWidth(c), 420));
    return table;
}

}  // namespace

// ---- what a file is ---------------------------------------------------------------

DocumentPage::Kind DocumentPage::kindOf(const QString& path) {
    const QString ending = QFileInfo(path).suffix().toLower();
    if (GerberViewer::isManufacturingFile(path) || GerberViewer::isManufacturingArchive(path)) return Kind::Manufacturing;
    static const std::map<QString, Kind> known = {
        {QStringLiteral("pdf"), Kind::Pdf},       {QStringLiteral("png"), Kind::Picture},  {QStringLiteral("jpg"), Kind::Picture},
        {QStringLiteral("jpeg"), Kind::Picture},  {QStringLiteral("gif"), Kind::Picture},  {QStringLiteral("bmp"), Kind::Picture},
        {QStringLiteral("webp"), Kind::Picture},  {QStringLiteral("svg"), Kind::Picture},  {QStringLiteral("ico"), Kind::Picture},
        {QStringLiteral("tif"), Kind::Picture},   {QStringLiteral("tiff"), Kind::Picture}, {QStringLiteral("md"), Kind::Markdown},
        {QStringLiteral("markdown"), Kind::Markdown}, {QStringLiteral("htm"), Kind::Writing}, {QStringLiteral("html"), Kind::Writing},
        {QStringLiteral("csv"), Kind::Table},     {QStringLiteral("tsv"), Kind::Table},    {QStringLiteral("xlsx"), Kind::Table},
        {QStringLiteral("ods"), Kind::Table},     {QStringLiteral("docx"), Kind::Writing}, {QStringLiteral("odt"), Kind::Writing},
        {QStringLiteral("step"), Kind::Model},    {QStringLiteral("stp"), Kind::Model},    {QStringLiteral("stl"), Kind::Model},
        {QStringLiteral("wrl"), Kind::Model}};
    if (const auto found = known.find(ending); found != known.end()) return found->second;
    // Anything else is a text when it reads as one: sources, settings, logs, files without an ending.
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return Kind::Unknown;
    const QByteArray start = file.read(8192);
    if (start.startsWith("\xff\xfe") || start.startsWith("\xfe\xff")) return Kind::Text;
    int odd = 0;
    for (const char c : start) {
        if (c == 0) return Kind::Unknown;
        if (static_cast<unsigned char>(c) < 32 && c != '\n' && c != '\r' && c != '\t' && c != '\f' && c != 27) ++odd;
    }
    return odd * 50 > start.size() ? Kind::Unknown : Kind::Text;
}

QString DocumentPage::keyOf(const QString& path) {
    const QFileInfo file(path);
    if (GerberViewer::isManufacturingFile(path)) return QDir::cleanPath(file.absolutePath()) + QLatin1Char('/');
    return QDir::cleanPath(file.absoluteFilePath());
}

// ---- the page ---------------------------------------------------------------------

DocumentPage::DocumentPage(const QString& path, QWidget* parent) : QWidget(parent), m_path(QDir::cleanPath(QFileInfo(path).absoluteFilePath())), m_kind(kindOf(path)) {
    setObjectName(QStringLiteral("documentPage"));
    const QFileInfo file(m_path);
    m_title = m_kind == Kind::Manufacturing && GerberViewer::isManufacturingFile(m_path) ? QStringLiteral("Gerber: ") + file.absoluteDir().dirName() : file.fileName();
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    // Above: which file it is, and the way to its own program and its folder.
    auto* bar = new QWidget(this);
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(8, 4, 8, 4);
    auto* where = new QLabel(QDir::toNativeSeparators(m_path), bar);
    where->setTextInteractionFlags(Qt::TextSelectableByMouse);
    where->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    where->setToolTip(where->text());
    auto* own = new QPushButton(Icons::get(QStringLiteral("window")), tr("Open in Its Own Program"), bar);
    own->setObjectName(QStringLiteral("documentOwnProgram"));
    auto* folder = new QPushButton(Icons::get(QStringLiteral("folder-open")), tr("Show the Folder"), bar);
    row->addWidget(where, 1);
    row->addWidget(own);
    row->addWidget(folder);
    column->addWidget(bar);
    connect(own, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(m_path)); });
    connect(folder, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_path).absolutePath())); });
    QWidget* shown = nullptr;
    try {
        shown = contents();
    } catch (const std::exception& error) {
        shown = notShown(findings::inLanguage(error.what()));
    }
    column->addWidget(shown, 1);
}

QWidget* DocumentPage::notShown(const QString& why) {
    m_problem = why;
    auto* page = new QLabel(this);
    page->setObjectName(QStringLiteral("documentProblem"));
    page->setAlignment(Qt::AlignCenter);
    page->setWordWrap(true);
    const QFileInfo file(m_path);
    page->setText(tr("%1\n%2, %3\n\n%4").arg(file.fileName(), QLocale().formattedDataSize(file.size()), QLocale().toString(file.lastModified(), QLocale::ShortFormat), why));
    return page;
}

QWidget* DocumentPage::contents() {
    if (!QFileInfo::exists(m_path)) return notShown(tr("The file is no longer there."));
    const QString ending = QFileInfo(m_path).suffix().toLower();
    switch (m_kind) {
        case Kind::Pdf: {
#ifdef CTRLBOARD_PDF
            auto* document = new QPdfDocument(this);
            if (document->load(m_path); document->status() != QPdfDocument::Status::Ready) return notShown(tr("The PDF file cannot be read."));
            auto* box = new QWidget(this);
            auto* column = new QVBoxLayout(box);
            column->setContentsMargins(0, 0, 0, 0);
            column->setSpacing(0);
            auto* tools = new QHBoxLayout;
            tools->setContentsMargins(8, 0, 8, 4);
            auto* view = new QPdfView(box);
            view->setObjectName(QStringLiteral("documentPdf"));
            view->setDocument(document);
            view->setPageMode(QPdfView::PageMode::MultiPage);
            view->setZoomMode(QPdfView::ZoomMode::FitToWidth);
            // The zoom the page has now while it follows the window: what the buttons go on from.
            const auto zoomNow = [view, document] {
                if (view->zoomMode() == QPdfView::ZoomMode::Custom) return view->zoomFactor();
                const QSizeF page = document->pagePointSize(0);
                const double dots = view->logicalDpiX() / 72.0;
                const double across = (view->viewport()->width() - 12) / std::max(1.0, page.width() * dots), down = (view->viewport()->height() - 12) / std::max(1.0, page.height() * dots);
                return view->zoomMode() == QPdfView::ZoomMode::FitToWidth ? across : std::min(across, down);
            };
            const auto zoom = [view, zoomNow](double by) {
                const double to = std::clamp(zoomNow() * by, 0.1, 12.0);
                view->setZoomMode(QPdfView::ZoomMode::Custom);
                view->setZoomFactor(to);
            };
            const auto button = [&](const QString& text, const QString& name) {
                auto* made = new QPushButton(text, box);
                made->setObjectName(name);
                tools->addWidget(made);
                return made;
            };
            connect(button(QStringLiteral("+"), QStringLiteral("pdfNearer")), &QPushButton::clicked, view, [zoom] { zoom(1.25); });
            connect(button(QStringLiteral("\u2212"), QStringLiteral("pdfFarther")), &QPushButton::clicked, view, [zoom] { zoom(0.8); });
            connect(button(tr("Page Width"), QStringLiteral("pdfWidth")), &QPushButton::clicked, view, [view] { view->setZoomMode(QPdfView::ZoomMode::FitToWidth); });
            connect(button(tr("Whole Page"), QStringLiteral("pdfWhole")), &QPushButton::clicked, view, [view] { view->setZoomMode(QPdfView::ZoomMode::FitInView); });
            tools->addWidget(new QLabel(tr("Pages: %1").arg(document->pageCount()), box));
            tools->addStretch(1);
            column->addLayout(tools);
            column->addWidget(view, 1);
            return box;
#else
            return notShown(tr("This build of the program cannot show PDF files."));
#endif
        }
        case Kind::Picture: {
            QPixmap picture;
            if (ending == QStringLiteral("svg")) {
                QSvgRenderer drawing(m_path);
                if (!drawing.isValid()) return notShown(tr("The picture cannot be read."));
                QSizeF size = drawing.defaultSize();
                if (size.isEmpty()) size = {800, 600};
                size *= std::clamp(2400.0 / std::max(size.width(), size.height()), 0.1, 8.0);   // drawn large enough to look into
                QImage image(size.toSize(), QImage::Format_ARGB32_Premultiplied);
                image.fill(Qt::white);
                QPainter painter(&image);
                drawing.render(&painter);
                painter.end();
                picture = QPixmap::fromImage(image);
            } else {
                QImageReader reader(m_path);
                reader.setAutoTransform(true);
                reader.setDecideFormatFromContent(true);
                picture = QPixmap::fromImage(reader.read());
            }
            if (picture.isNull()) return notShown(tr("The picture cannot be read."));
            return new PictureView(picture, this);
        }
        case Kind::Markdown: {
            auto* view = new QTextBrowser(this);
            view->setObjectName(QStringLiteral("documentText"));
            view->setSearchPaths({QFileInfo(m_path).absolutePath()});   // its pictures lie beside it
            view->document()->setBaseUrl(QUrl::fromLocalFile(QFileInfo(m_path).absolutePath() + QLatin1Char('/')));
            view->setMarkdown(asText(readAll(m_path).left(kMostText)));
            view->setOpenLinks(false);
            connect(view, &QTextBrowser::anchorClicked, this, [view](const QUrl& link) {
                if (link.isRelative() && link.path().isEmpty()) view->scrollToAnchor(link.fragment());
                else if (link.scheme() == QStringLiteral("http") || link.scheme() == QStringLiteral("https")) QDesktopServices::openUrl(link);
            });
            view->document()->setDocumentMargin(20);
            return view;
        }
        case Kind::Writing: {
            auto* view = new QTextBrowser(this);
            view->setObjectName(QStringLiteral("documentText"));
            view->setOpenLinks(false);
            view->setSearchPaths({QFileInfo(m_path).absolutePath()});
            const QByteArray bytes = readAll(m_path);
            view->setHtml(ending.startsWith(QStringLiteral("htm")) ? asText(bytes.left(kMostText)) : readOfficeWriting(bytes.toStdString()));
            view->document()->setDocumentMargin(20);
            return view;
        }
        case Kind::Table: {
            const QByteArray bytes = readAll(m_path);
            if (ending == QStringLiteral("csv") || ending == QStringLiteral("tsv")) return tableOf(readCsv(asText(bytes.left(kMostText))), this);
            const std::vector<OfficeSheet> sheets = readOfficeSheets(bytes.toStdString());
            if (sheets.size() == 1) return tableOf(sheets.front().rows, this);
            auto* tabs = new QTabWidget(this);
            tabs->setTabPosition(QTabWidget::South);
            for (const OfficeSheet& sheet : sheets) tabs->addTab(tableOf(sheet.rows, tabs), sheet.name);
            return tabs;
        }
        case Kind::Model: {
            std::shared_ptr<const core::Mesh3> model;
            if (ending == QStringLiteral("stl")) {
                core::Mesh3 mesh;
                mesh.vertices = io::readStl(readAll(m_path).toStdString());
                model = core::finishMesh(std::move(mesh));
            } else if (ending == QStringLiteral("wrl")) {
                model = ctrlboard::step::readVrml(readAll(m_path).toStdString());
            } else {
                model = ctrlboard::step::readStep(m_path.toStdString());
            }
            if (!model || model->triangles() == 0) return notShown(tr("The model has no surfaces to show."));
            return new ModelView(model, this);
        }
        case Kind::Manufacturing: {
            QStringList paths;
            if (GerberViewer::isManufacturingFile(m_path)) {
                for (const QFileInfo& file : QFileInfo(m_path).absoluteDir().entryInfoList(QDir::Files, QDir::Name | QDir::IgnoreCase)) {
                    if (GerberViewer::isManufacturingFile(file.fileName())) paths << file.absoluteFilePath();
                }
            }
            if (paths.isEmpty()) paths << m_path;
            auto* viewer = new GerberViewer(this);
            viewer->setWindowFlags(Qt::Widget);
            if (!viewer->openPaths(paths)) {
                delete viewer;
                return notShown(tr("%1 holds no Gerber or drill file that could be read.").arg(QFileInfo(m_path).fileName()));
            }
            return viewer;
        }
        case Kind::Text: {
            auto* view = new QPlainTextEdit(this);
            view->setObjectName(QStringLiteral("documentText"));
            view->setReadOnly(true);
            view->setLineWrapMode(QPlainTextEdit::NoWrap);
            QFont fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
            view->setFont(fixed);
            view->setTabStopDistance(4 * QFontMetricsF(fixed).horizontalAdvance(QLatin1Char(' ')));
            QFile file(m_path);
            if (!file.open(QIODevice::ReadOnly)) return notShown(file.errorString());
            QString text = asText(file.read(kMostText));
            if (file.size() > kMostText) text += QStringLiteral("\n\n") + tr("... the rest of the file is not shown (%1 in all)").arg(QLocale().formattedDataSize(file.size()));
            view->setPlainText(text);
            return view;
        }
        case Kind::Unknown: break;
    }
    return notShown(tr("The program does not show files of this kind. Open it in its own program."));
}

// ---- tables and writings ----------------------------------------------------------

std::vector<QStringList> readCsv(const QString& text) {
    // The separator that stands most often in the first lines, outside quotes.
    std::map<QChar, int> seen{{QLatin1Char(','), 0}, {QLatin1Char(';'), 0}, {QLatin1Char('\t'), 0}};
    bool quoted = false;
    int lines = 0;
    for (const QChar c : text) {
        if (c == QLatin1Char('"')) quoted = !quoted;
        if (quoted) continue;
        if (c == QLatin1Char('\n') && ++lines > 10) break;
        if (const auto found = seen.find(c); found != seen.end()) ++found->second;
    }
    QChar separator = QLatin1Char(',');
    for (const auto& [c, count] : seen) {
        if (count > seen[separator]) separator = c;
    }
    std::vector<QStringList> rows;
    QStringList row;
    QString field;
    quoted = false;
    bool any = false;
    const auto endRow = [&] {
        row << field;
        field.clear();
        if (any) rows.push_back(row);
        row.clear();
        any = false;
    };
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (i == 0 && c == QChar(0xfeff)) continue;
        if (quoted) {
            if (c != QLatin1Char('"')) field += c;
            else if (i + 1 < text.size() && text[i + 1] == QLatin1Char('"')) field += c, ++i;
            else quoted = false;
        } else if (c == QLatin1Char('"') && field.isEmpty()) {
            quoted = any = true;
        } else if (c == separator) {
            row << field;
            field.clear();
            any = true;
        } else if (c == QLatin1Char('\n')) {
            endRow();
        } else if (c != QLatin1Char('\r')) {
            field += c;
            any = true;
        }
    }
    if (any) endRow();
    return rows;
}

std::vector<OfficeSheet> readOfficeSheets(const std::string& bytes) {
    const std::map<std::string, std::string> files = io::readZipArchive(bytes);
    const auto part = [&](const std::string& name) {
        const auto found = files.find(name);
        return found == files.end() ? QByteArray() : QByteArray::fromStdString(found->second);
    };
    std::vector<OfficeSheet> sheets;
    const int mostColumns = 1024, mostRows = 100000;   // a sheet may say "and a million empty ones more"
    const auto trim = [](OfficeSheet& sheet) {
        for (QStringList& row : sheet.rows) {
            while (!row.isEmpty() && row.last().isEmpty()) row.removeLast();
        }
        while (!sheet.rows.empty() && sheet.rows.back().isEmpty()) sheet.rows.pop_back();
    };
    if (const QByteArray content = part("content.xml"); !content.isEmpty()) {
        // OpenDocument: <table:table> of <table:table-row> of <table:table-cell>, each with <text:p>.
        QXmlStreamReader xml(content);
        QStringList row;
        QString cell;
        int cellTimes = 1, rowTimes = 1, paragraphs = 0;
        bool inCell = false, inNote = false;
        while (!xml.atEnd()) {
            xml.readNext();
            const auto name = xml.name();
            if (xml.isStartElement()) {
                const auto times = [&](const char* attribute) {
                    for (const QXmlStreamAttribute& a : xml.attributes()) {
                        if (a.name() == QLatin1String(attribute)) return std::max(1, a.value().toInt());
                    }
                    return 1;
                };
                if (name == QLatin1String("table")) {
                    OfficeSheet sheet;
                    for (const QXmlStreamAttribute& a : xml.attributes()) {
                        if (a.name() == QLatin1String("name")) sheet.name = a.value().toString();
                    }
                    sheets.push_back(sheet);
                } else if (name == QLatin1String("table-row")) {
                    row.clear();
                    rowTimes = times("number-rows-repeated");
                } else if (name == QLatin1String("table-cell") || name == QLatin1String("covered-table-cell")) {
                    cell.clear();
                    paragraphs = 0;
                    inCell = true;
                    cellTimes = times("number-columns-repeated");
                } else if (name == QLatin1String("annotation")) {
                    inNote = true;   // a remark on a cell is not its text
                } else if (inCell && !inNote && name == QLatin1String("p")) {
                    if (paragraphs++ > 0) cell += QLatin1Char('\n');
                } else if (inCell && !inNote && name == QLatin1String("s")) {
                    cell += QString(times("c"), QLatin1Char(' '));
                }
            } else if (xml.isCharacters() && inCell && !inNote && paragraphs > 0) {
                cell += xml.text();
            } else if (xml.isEndElement()) {
                if (name == QLatin1String("annotation")) {
                    inNote = false;
                } else if (name == QLatin1String("table-cell") || name == QLatin1String("covered-table-cell")) {
                    inCell = false;
                    for (int i = 0; i < cellTimes && row.size() < mostColumns; ++i) row << cell;
                } else if (name == QLatin1String("table-row") && !sheets.empty()) {
                    while (!row.isEmpty() && row.last().isEmpty()) row.removeLast();
                    // Empty rows repeated to the end of the sheet are not copied out one by one.
                    const int copies = row.isEmpty() ? std::min(rowTimes, 1000) : rowTimes;
                    for (int i = 0; i < copies && static_cast<int>(sheets.back().rows.size()) < mostRows; ++i) sheets.back().rows.push_back(row);
                }
            }
        }
        for (OfficeSheet& sheet : sheets) trim(sheet);
        if (sheets.empty()) throw std::runtime_error("The file holds no table");
        return sheets;
    }
    const QByteArray workbook = part("xl/workbook.xml");
    if (workbook.isEmpty()) throw std::runtime_error("The file is neither an XLSX nor an ODS table");
    std::vector<QString> shared;   // the texts of the cells stand in one list
    {
        QXmlStreamReader xml(part("xl/sharedStrings.xml"));
        QString text;
        bool inText = false, inPhonetic = false;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && xml.name() == QLatin1String("si")) text.clear();
            else if (xml.isStartElement() && xml.name() == QLatin1String("rPh")) inPhonetic = true;
            else if (xml.isEndElement() && xml.name() == QLatin1String("rPh")) inPhonetic = false;
            else if (xml.isStartElement() && xml.name() == QLatin1String("t")) inText = !inPhonetic;
            else if (xml.isEndElement() && xml.name() == QLatin1String("t")) inText = false;
            else if (xml.isCharacters() && inText) text += xml.text();
            else if (xml.isEndElement() && xml.name() == QLatin1String("si")) shared.push_back(text);
        }
    }
    std::map<QString, QString> targets;   // r:id -> file of the sheet
    {
        QXmlStreamReader xml(part("xl/_rels/workbook.xml.rels"));
        while (!xml.atEnd()) {
            if (xml.readNext() == QXmlStreamReader::StartElement && xml.name() == QLatin1String("Relationship")) {
                targets[xml.attributes().value(QLatin1String("Id")).toString()] = xml.attributes().value(QLatin1String("Target")).toString();
            }
        }
    }
    QXmlStreamReader book(workbook);
    while (!book.atEnd()) {
        if (book.readNext() != QXmlStreamReader::StartElement || book.name() != QLatin1String("sheet")) continue;
        OfficeSheet sheet;
        QString id;
        for (const QXmlStreamAttribute& a : book.attributes()) {
            if (a.name() == QLatin1String("name")) sheet.name = a.value().toString();
            if (a.name() == QLatin1String("id") && a.qualifiedName().contains(QLatin1Char(':'))) id = a.value().toString();
        }
        QString target = targets.count(id) ? targets[id] : QStringLiteral("worksheets/sheet%1.xml").arg(sheets.size() + 1);
        target = target.startsWith(QLatin1Char('/')) ? target.mid(1) : QStringLiteral("xl/") + target;
        QXmlStreamReader xml(part(target.toStdString()));
        QString type, value;
        int row = -1, column = -1;
        bool inValue = false;
        while (!xml.atEnd()) {
            xml.readNext();
            const auto name = xml.name();
            if (xml.isStartElement()) {
                if (name == QLatin1String("row")) {
                    const int given = xml.attributes().value(QLatin1String("r")).toInt();
                    row = given > 0 ? given - 1 : row + 1;
                    column = -1;
                } else if (name == QLatin1String("c")) {
                    const QString place = xml.attributes().value(QLatin1String("r")).toString();
                    int at = 0;
                    for (const QChar c : place) {
                        if (c >= QLatin1Char('A') && c <= QLatin1Char('Z')) at = at * 26 + (c.unicode() - 'A' + 1);
                    }
                    column = at > 0 ? at - 1 : column + 1;
                    type = xml.attributes().value(QLatin1String("t")).toString();
                    value.clear();
                } else if (name == QLatin1String("v") || name == QLatin1String("t")) {
                    inValue = true;
                }
            } else if (xml.isCharacters() && inValue) {
                value += xml.text();
            } else if (xml.isEndElement()) {
                if (name == QLatin1String("v") || name == QLatin1String("t")) {
                    inValue = false;
                } else if (name == QLatin1String("c") && row >= 0 && row < mostRows && column >= 0 && column < mostColumns && !value.isEmpty()) {
                    if (type == QLatin1String("s")) {
                        const int index = value.toInt();
                        value = index >= 0 && index < static_cast<int>(shared.size()) ? shared[static_cast<std::size_t>(index)] : QString();
                    } else if (type == QLatin1String("b")) {
                        value = value == QLatin1String("1") ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
                    }
                    if (static_cast<int>(sheet.rows.size()) <= row) sheet.rows.resize(static_cast<std::size_t>(row) + 1);
                    QStringList& cells = sheet.rows[static_cast<std::size_t>(row)];
                    while (cells.size() <= column) cells << QString();
                    cells[column] = value;
                }
            }
        }
        trim(sheet);
        sheets.push_back(std::move(sheet));
    }
    if (sheets.empty()) throw std::runtime_error("The file holds no table");
    return sheets;
}

QString readOfficeWriting(const std::string& bytes) {
    const std::map<std::string, std::string> files = io::readZipArchive(bytes);
    const auto part = [&](const std::string& name) {
        const auto found = files.find(name);
        return found == files.end() ? QByteArray() : QByteArray::fromStdString(found->second);
    };
    const bool open = files.count("content.xml") > 0;
    const QByteArray content = open ? part("content.xml") : part("word/document.xml");
    if (content.isEmpty()) throw std::runtime_error("The file is neither a DOCX nor an ODT document");
    // The pictures of a DOCX are named by ids, those of an ODT by their place in the archive.
    std::map<QString, QString> targets;
    if (!open) {
        QXmlStreamReader xml(part("word/_rels/document.xml.rels"));
        while (!xml.atEnd()) {
            if (xml.readNext() == QXmlStreamReader::StartElement && xml.name() == QLatin1String("Relationship")) {
                targets[xml.attributes().value(QLatin1String("Id")).toString()] = QStringLiteral("word/") + xml.attributes().value(QLatin1String("Target")).toString();
            }
        }
    }
    const auto picture = [&](const QString& name) -> QString {
        const QByteArray data = part(name.toStdString());
        const QString ending = QFileInfo(name).suffix().toLower();
        if (data.isEmpty() || data.size() > 20'000'000 || !(ending == QLatin1String("png") || ending == QLatin1String("jpg") || ending == QLatin1String("jpeg") || ending == QLatin1String("gif"))) return {};
        const QImage image = QImage::fromData(data);
        if (image.isNull()) return {};
        return QStringLiteral("<br><img width=\"%1\" src=\"data:image/%2;base64,%3\"><br>").arg(std::min(image.width(), 760)).arg(ending == QLatin1String("jpg") ? QStringLiteral("jpeg") : ending, QString::fromLatin1(data.toBase64()));
    };
    QString html, paragraph, tag = QStringLiteral("p");
    int depth = 0;   // paragraphs inside each other (a text frame in a paragraph)
    bool inText = false;
    QXmlStreamReader xml(content);
    while (!xml.atEnd()) {
        xml.readNext();
        const auto name = xml.name();
        const auto attribute = [&](const char* wanted) {
            for (const QXmlStreamAttribute& a : xml.attributes()) {
                if (a.name() == QLatin1String(wanted)) return a.value().toString();
            }
            return QString();
        };
        if (xml.isStartElement()) {
            if (name == QLatin1String("p") || (open && name == QLatin1String("h"))) {
                if (depth++ == 0) {
                    paragraph.clear();
                    tag = QStringLiteral("p");
                    if (open && name == QLatin1String("h")) tag = QStringLiteral("h%1").arg(std::clamp(attribute("outline-level").toInt(), 1, 6));
                }
                inText = open;
            } else if (!open && name == QLatin1String("pStyle")) {
                const QString style = attribute("val");
                if (style.startsWith(QLatin1String("Heading"), Qt::CaseInsensitive)) tag = QStringLiteral("h%1").arg(std::clamp(style.right(1).toInt(), 1, 6));
                else if (style.compare(QLatin1String("Title"), Qt::CaseInsensitive) == 0) tag = QStringLiteral("h1");
            } else if (!open && name == QLatin1String("t")) {
                inText = true;
            } else if (!open && name == QLatin1String("blip")) {
                paragraph += picture(targets[attribute("embed")]);
            } else if (open && name == QLatin1String("image")) {
                paragraph += picture(attribute("href"));
            } else if (name == QLatin1String("tab")) {
                paragraph += QStringLiteral("&nbsp;&nbsp;&nbsp;&nbsp;");
            } else if (name == QLatin1String("line-break") || (!open && name == QLatin1String("br"))) {
                paragraph += QStringLiteral("<br>");
            } else if (open && name == QLatin1String("s")) {
                paragraph += QString(std::max(1, attribute("c").toInt()), QLatin1Char(' '));
            } else if (name == QLatin1String("table") || (!open && name == QLatin1String("tbl"))) {
                html += QStringLiteral("<table border=\"1\" cellspacing=\"0\" cellpadding=\"4\">");
            } else if (name == QLatin1String("table-row") || (!open && name == QLatin1String("tr"))) {
                html += QStringLiteral("<tr>");
            } else if (name == QLatin1String("table-cell") || (!open && name == QLatin1String("tc"))) {
                html += QStringLiteral("<td>");
            } else if (open && name == QLatin1String("list-item")) {
                html += QStringLiteral("<li>");
            } else if (open && name == QLatin1String("list")) {
                html += QStringLiteral("<ul>");
            }
        } else if (xml.isCharacters() && depth > 0 && inText) {
            paragraph += xml.text().toString().toHtmlEscaped();
        } else if (xml.isEndElement()) {
            if (name == QLatin1String("p") || (open && name == QLatin1String("h"))) {
                if (depth > 0 && --depth == 0) html += QStringLiteral("<%1>%2</%1>").arg(tag, paragraph);
            } else if (!open && name == QLatin1String("t")) {
                inText = false;
            } else if (name == QLatin1String("table") || (!open && name == QLatin1String("tbl"))) {
                html += QStringLiteral("</table>");
            } else if (name == QLatin1String("table-row") || (!open && name == QLatin1String("tr"))) {
                html += QStringLiteral("</tr>");
            } else if (name == QLatin1String("table-cell") || (!open && name == QLatin1String("tc"))) {
                html += QStringLiteral("</td>");
            } else if (open && name == QLatin1String("list-item")) {
                html += QStringLiteral("</li>");
            } else if (open && name == QLatin1String("list")) {
                html += QStringLiteral("</ul>");
            }
        }
    }
    return html;
}

// ---- 3D models --------------------------------------------------------------------

ModelView::ModelView(const std::shared_ptr<const core::Mesh3>& model, QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("documentModel"));
    setMinimumSize(80, 80);
    core::Board stand;   // a board without an outline: only the model is drawn
    core::MechPart part;
    part.kind = core::MechPart::Kind::Mesh;
    part.mesh = std::make_shared<std::vector<float>>(model->vertices);
    part.meshColours = std::make_shared<std::vector<std::uint32_t>>(model->colours);
    stand.parts.push_back(part);
    m_scene = std::make_shared<io::Scene>(io::buildScene(stand));
    setToolTip(tr("Left button turns, right button moves, the wheel zooms, a double click shows it as at first"));
    m_settle = new QTimer(this);
    m_settle->setSingleShot(true);
    m_settle->setInterval(200);
    connect(m_settle, &QTimer::timeout, this, [this] { renderModel(true); });
}

bool ModelView::drawn() const { return !m_picture.isNull(); }

void ModelView::renderModel(bool fine) {
    if (width() < 10 || height() < 10) return;
    // While it moves a large model is drawn smaller, so that it follows the mouse.
    const double part = fine || m_scene->triangles.size() < 60000 ? 1.0 : 0.5;
    const int w = std::max(10, static_cast<int>(width() * part)), h = std::max(10, static_cast<int>(height() * part));
    io::Camera camera = io::fitCamera(*m_scene, w, h, m_yaw, m_pitch);
    camera.scale *= m_zoom;
    if (!m_shift.isNull()) {
        const double depth = camera.project(camera.target).z;
        camera.target = camera.pointAt(w / 2.0 - m_shift.x() * part, h / 2.0 - m_shift.y() * part, depth);
    }
    const io::Frame frame = io::render(*m_scene, camera, 0x1b2028, fine ? 2 : 1);
    const QImage image(frame.rgb.data(), frame.width, frame.height, frame.width * 3, QImage::Format_RGB888);
    m_picture = QPixmap::fromImage(image.copy());
    update();
}

void ModelView::paintEvent(QPaintEvent*) {
    if (m_picture.isNull()) renderModel(true);
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawPixmap(rect(), m_picture);
}

void ModelView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    m_settle->start();
}

void ModelView::mousePressEvent(QMouseEvent* event) {
    m_dragging = event->button() == Qt::LeftButton ? 1 : 2;
    m_last = event->pos();
}

void ModelView::mouseMoveEvent(QMouseEvent* event) {
    if (!m_dragging) return;
    const QPoint by = event->pos() - m_last;
    m_last = event->pos();
    if (m_dragging == 1) {
        m_yaw += (std::abs(m_pitch) > 90 ? -1 : 1) * by.x() * 0.6;   // upside down the picture still follows the hand
        m_pitch = std::remainder(m_pitch + by.y() * 0.6, 360.0);
    } else {
        m_shift += by;
    }
    renderModel(false);
}

void ModelView::mouseReleaseEvent(QMouseEvent*) {
    m_dragging = 0;
    renderModel(true);
}

void ModelView::mouseDoubleClickEvent(QMouseEvent*) {
    m_yaw = -35, m_pitch = 35, m_zoom = 1;
    m_shift = {};
    renderModel(true);
}

void ModelView::wheelEvent(QWheelEvent* event) {
    m_zoom = std::clamp(m_zoom * std::pow(1.15, event->angleDelta().y() / 120.0), 0.05, 200.0);
    renderModel(false);
    m_settle->start();
}
