#include "Folders.h"
#include "Findings.h"
#include "FrameEditor.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QScreen>
#include <QScrollArea>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QImage>
#include <QPushButton>
#include <QSvgRenderer>
#include <QTableWidget>
#include <QVBoxLayout>

#include "Appearance.h"
#include "LibraryEditor.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/Outputs.h"

using namespace ctrlboard::core;

// The picture of the sheet, kept in its shape.
class FramePreview : public QWidget {
public:
    using QWidget::QWidget;
    void setPicture(const QByteArray& svg, const QString& paper) {
        m_paper = paper;
        m_renderer.load(svg);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        const QSizeF picture = m_renderer.defaultSize();
        if (!m_renderer.isValid() || picture.isEmpty()) {
            return;
        }
        const double scale = std::min(width() / picture.width(), height() / picture.height());
        const QSizeF shown = picture * scale;
        painter.fillRect(QRectF(QPointF((width() - shown.width()) / 2, (height() - shown.height()) / 2), shown), QColor(m_paper));
        m_renderer.render(&painter, QRectF(QPointF((width() - shown.width()) / 2, (height() - shown.height()) / 2), shown));
    }

private:
    QSvgRenderer m_renderer;
    QString m_paper = QStringLiteral("#ffffff");
};

namespace {

QDoubleSpinBox* spin(QWidget* parent, double low, double high, double step) {
    auto* box = new QDoubleSpinBox(parent);
    box->setRange(low, high);
    box->setSingleStep(step);
    box->setDecimals(1);
    box->setSuffix(QStringLiteral(" mm"));
    return box;
}

QString cell(const QTableWidget* table, int row, int column) {
    const QTableWidgetItem* item = table->item(row, column);
    return item ? item->text().trimmed() : QString();
}

double numberIn(const QTableWidget* table, int row, int column, double fallback = 0) {
    bool ok = false;
    const double value = cell(table, row, column).replace(',', '.').toDouble(&ok);
    return ok ? value : fallback;
}

QTableWidgetItem* tick(bool on) {
    auto* item = new QTableWidgetItem;
    item->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    item->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    return item;
}

// A name that is safe as a file name.
QString fileNameOf(QString name) {
    for (QChar& c : name) {
        if (!c.isLetterOrNumber() && c != ' ' && c != '-' && c != '_' && c != '.') {
            c = '_';
        }
    }
    return name.trimmed();
}

}  // namespace

QString FrameEditor::framesFolder() { return QFileInfo(LibraryEditor::ownLibraryPath()).absolutePath() + QStringLiteral("/frames"); }

std::vector<FrameTemplate> FrameEditor::ownFrames() {
    std::vector<FrameTemplate> frames;
    const QDir folder(framesFolder());
    for (const QString& name : folder.entryList({QStringLiteral("*.ctrlframe")}, QDir::Files, QDir::Name)) {
        try {
            frames.push_back(ctrlboard::io::readFrame(ctrlboard::io::readTextFile(folder.filePath(name).toStdString())));
        } catch (const std::exception&) {
            // A file that is not a frame is passed over.
        }
    }
    return frames;
}

FrameEditor::FrameEditor(const SheetInfo& sheet, const FrameTemplate& frame, const QString& project, QWidget* parent)
    : QDialog(parent), m_project(project), m_origin(sheet.origin) {
    setWindowTitle(tr("Sheet and Frame"));
    // As large as it likes on a large screen, never larger than the screen; what does not fit scrolls.
    QSize wanted(1420, 880);
    if (const QScreen* screen = QGuiApplication::primaryScreen()) {
        wanted = wanted.boundedTo(screen->availableSize() - QSize(40, 80));
    }
    resize(wanted);
    auto* outer = new QVBoxLayout(this);
    auto* content = new QWidget(this);
    auto* columns = new QHBoxLayout(content);
    columns->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new QScrollArea(this);
    scroll->setWidget(content);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scroll, 1);
    auto* left = new QVBoxLayout;
    columns->addLayout(left, 0);

    // What the title block says.
    auto* sheetBox = new QGroupBox(tr("Sheet"), this);
    auto* sheetForm = new QFormLayout(sheetBox);
    const auto line = [&](const QString& label, const std::string& value, const char* name) {
        auto* edit = new QLineEdit(QString::fromStdString(value), sheetBox);
        edit->setObjectName(QString::fromLatin1(name));
        sheetForm->addRow(label, edit);
        connect(edit, &QLineEdit::textChanged, this, [this] { refresh(); });
        return edit;
    };
    m_title = line(tr("Title"), sheet.title, "title");
    m_title->setPlaceholderText(project);
    m_number = line(tr("Number"), sheet.number, "number");
    m_revision = line(tr("Revision"), sheet.revision, "revision");
    m_date = line(tr("Date"), sheet.date, "date");
    auto* today = new QPushButton(tr("Today"), sheetBox);
    sheetForm->addRow(QString(), today);
    connect(today, &QPushButton::clicked, this, [this] { m_date->setText(QDate::currentDate().toString(Qt::ISODate)); });
    m_author = line(tr("Author"), sheet.author, "author");
    m_company = line(tr("Company"), sheet.company, "company");
    for (int i = 0; i < 9; ++i) {
        const std::string name = "comment" + std::to_string(i + 1);
        m_comments[i] = line(tr("Comment %1").arg(i + 1), sheet.comments[static_cast<std::size_t>(i)], name.c_str());
    }
    m_paper = new QComboBox(sheetBox);
    m_paper->setObjectName(QStringLiteral("paper"));
    m_paper->addItem(tr("By the drawing"), QStringLiteral("auto"));
    for (const PaperSize& size : paperSizes()) {
        m_paper->addItem(QStringLiteral("%1  (%2 × %3 mm)").arg(QString::fromStdString(size.name)).arg(size.width).arg(size.height),
                         QString::fromStdString(size.name));
    }
    m_paper->addItem(tr("User size"), QStringLiteral("User"));
    m_paper->setCurrentIndex(std::max(0, m_paper->findData(QString::fromStdString(sheet.paper))));
    m_orientation = new QComboBox(sheetBox);
    m_orientation->setObjectName(QStringLiteral("orientation"));
    m_orientation->addItems({tr("Landscape"), tr("Portrait")});
    m_orientation->setCurrentIndex(sheet.landscape ? 0 : 1);
    // A paper of one's own size, as KiCad's "User".
    const auto sizeBox = [&](double value, const char* name) {
        auto* box = new QDoubleSpinBox(sheetBox);
        box->setObjectName(QString::fromLatin1(name));
        box->setRange(50, 5000);
        box->setDecimals(1);
        box->setSuffix(QStringLiteral(" mm"));
        box->setValue(value > 0 ? value : 297);
        connect(box, &QDoubleSpinBox::valueChanged, this, [this] { refresh(); });
        return box;
    };
    m_userWidth = sizeBox(sheet.userWidth > 0 ? sheet.userWidth : 297, "userWidth");
    m_userHeight = sizeBox(sheet.userHeight > 0 ? sheet.userHeight : 210, "userHeight");
    auto* userRow = new QWidget(sheetBox);
    auto* userLayout = new QHBoxLayout(userRow);
    userLayout->setContentsMargins(0, 0, 0, 0);
    userLayout->addWidget(m_userWidth);
    userLayout->addWidget(new QLabel(QStringLiteral("×"), userRow));
    userLayout->addWidget(m_userHeight);
    const auto userShown = [this] {
        const bool user = m_paper->currentData().toString() == QStringLiteral("User");
        m_userWidth->setEnabled(user);
        m_userHeight->setEnabled(user);
    };
    userShown();
    connect(m_paper, &QComboBox::currentIndexChanged, this, userShown);
    sheetForm->addRow(tr("Paper"), m_paper);
    sheetForm->addRow(tr("User size"), userRow);
    sheetForm->addRow(tr("Orientation"), m_orientation);
    m_allSheets = new QCheckBox(tr("Use the title block and the paper for all sheets"), sheetBox);
    m_allSheets->setObjectName(QStringLiteral("allSheets"));
    sheetForm->addRow(m_allSheets);
    left->addWidget(sheetBox);

    // The frame: one that comes with the program, or one of the user's.
    auto* frameBox = new QGroupBox(tr("Frame"), this);
    auto* frameLayout = new QVBoxLayout(frameBox);
    auto* chooser = new QHBoxLayout;
    m_frames = new QComboBox(frameBox);
    chooser->addWidget(m_frames, 1);
    frameLayout->addLayout(chooser);
    chooser = new QHBoxLayout;
    auto* saveOwnButton = new QPushButton(tr("Save as Mine..."), frameBox);
    auto* removeButton = new QPushButton(tr("Remove"), frameBox);
    auto* loadButton = new QPushButton(tr("From File..."), frameBox);
    auto* saveButton = new QPushButton(tr("To File..."), frameBox);
    for (QPushButton* button : {saveOwnButton, removeButton, loadButton, saveButton}) {
        chooser->addWidget(button);
    }
    frameLayout->addLayout(chooser);

    auto* measures = new QFormLayout;
    m_name = new QLineEdit(frameBox);
    m_margin = spin(frameBox, 0, 50, 1);
    m_gap = spin(frameBox, 0, 20, 1);
    m_zones = new QCheckBox(tr("Zones: numbers and letters along the border"), frameBox);
    m_zoneSize = spin(frameBox, 10, 500, 10);
    m_blockWidth = spin(frameBox, 0, 400, 5);
    m_blockHeight = spin(frameBox, 0, 200, 1);
    measures->addRow(tr("Name"), m_name);
    measures->addRow(tr("Edge of paper to border"), m_margin);
    measures->addRow(tr("Outer to inner border"), m_gap);
    measures->addRow(m_zones);
    measures->addRow(tr("Size of a zone"), m_zoneSize);
    measures->addRow(tr("Title block width"), m_blockWidth);
    measures->addRow(tr("Title block height"), m_blockHeight);
    frameLayout->addLayout(measures);

    left->addWidget(frameBox);
    left->addStretch(1);

    // Right: the picture, and under it what the title block is made of.
    auto* right = new QVBoxLayout;
    columns->addLayout(right, 1);
    m_preview = new FramePreview(this);
    m_preview->setMinimumSize(420, 280);
    right->addWidget(m_preview, 3);
    auto* tables = new QHBoxLayout;
    right->addLayout(tables, 2);
    const auto table = [&](const QString& title, const QStringList& headers) {
        auto* frameLayout = new QVBoxLayout;
        tables->addLayout(frameLayout, headers.size() > 5 ? 3 : 2);
        auto* header = new QHBoxLayout;
        header->addWidget(new QLabel(title, this), 1);
        auto* add = new QPushButton(QStringLiteral("+"), this);
        auto* remove = new QPushButton(QStringLiteral("−"), this);
        add->setFixedWidth(40);
        remove->setFixedWidth(40);
        header->addWidget(add);
        header->addWidget(remove);
        frameLayout->addLayout(header);
        auto* widget = new QTableWidget(0, headers.size(), this);
        widget->setHorizontalHeaderLabels(headers);
        widget->verticalHeader()->setVisible(false);
        widget->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        widget->setSelectionBehavior(QAbstractItemView::SelectRows);
        frameLayout->addWidget(widget, 1);
        connect(add, &QPushButton::clicked, this, [this, widget] { addRow(widget); });
        connect(remove, &QPushButton::clicked, this, [this, widget] { removeRow(widget); });
        connect(widget, &QTableWidget::itemChanged, this, [this] { refresh(); });
        return widget;
    };
    m_lines = table(tr("Lines of the title block (mm from its corner)"), {tr("X1"), tr("Y1"), tr("X2"), tr("Y2"), tr("Width")});
    m_texts = table(tr("Texts of the title block"), {tr("X"), tr("Y"), tr("Text"), tr("Size"), tr("Bold"), tr("Accent")});
    m_texts->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    for (int column : {0, 1, 3, 4, 5}) {
        m_texts->horizontalHeader()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    }
    m_images = table(tr("Pictures of the title block (a logo)"), {tr("X"), tr("Y"), tr("Width"), tr("Height"), tr("File")});
    m_images->setObjectName(QStringLiteral("images"));
    auto* fields = new QLabel(tr("In a text: ${TITLE} ${NUMBER} ${REV} ${DATE} ${AUTHOR} ${COMPANY} ${FILE} ${PAPER} ${SHEET} ${SHEETS}"), this);
    fields->setWordWrap(true);
    fields->setTextInteractionFlags(Qt::TextSelectableByMouse);
    right->addWidget(fields);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    outer->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    for (QDoubleSpinBox* box : {m_margin, m_gap, m_zoneSize, m_blockWidth, m_blockHeight}) {
        connect(box, &QDoubleSpinBox::valueChanged, this, [this] { refresh(); });
    }
    connect(m_zones, &QCheckBox::toggled, this, [this] { refresh(); });
    connect(m_paper, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_orientation, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_name, &QLineEdit::textChanged, this, [this] { refresh(); });
    connect(m_frames, &QComboBox::activated, this, [this](int index) {
        const QString name = m_frames->itemText(index);
        if (m_frames->itemData(index).toBool()) {
            for (const FrameTemplate& own : ownFrames()) {
                if (QString::fromStdString(own.name) == name) {
                    setFrame(own);
                }
            }
        } else {
            setFrame(builtinFrame(name.toStdString()));
        }
    });
    connect(saveOwnButton, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Save as Mine"), tr("Name of the frame:"), QLineEdit::Normal, m_name->text(), &ok).trimmed();
        if (ok && !name.isEmpty() && !saveOwn(name)) {
            QMessageBox::warning(this, tr("Save as Mine"), tr("The frame could not be written into %1.").arg(QDir::toNativeSeparators(framesFolder())));
        }
    });
    connect(removeButton, &QPushButton::clicked, this, [this] {
        if (!removeOwn(m_frames->currentText())) {
            QMessageBox::information(this, tr("Remove"), tr("Only a frame of your own can be removed."));
        }
    });
    connect(loadButton, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Frame from File"), lastFolder(), tr("Frames (*.ctrlframe)"));
        if (path.isEmpty()) {
            return;
        }
        try {
            setFrame(ctrlboard::io::readFrame(ctrlboard::io::readTextFile(path.toStdString())));
        } catch (const std::exception& error) {
            QMessageBox::warning(this, tr("Frame from File"), findings::inLanguage(error.what()));
        }
    });
    connect(saveButton, &QPushButton::clicked, this, [this] {
        QString path = QFileDialog::getSaveFileName(this, tr("Frame to File"), inLastFolder(fileNameOf(m_name->text()) + QStringLiteral(".ctrlframe")), tr("Frames (*.ctrlframe)"));
        if (path.isEmpty()) {
            return;
        }
        if (!path.endsWith(QStringLiteral(".ctrlframe"))) {
            path += QStringLiteral(".ctrlframe");
        }
        try {
            ctrlboard::io::writeTextFile(path.toStdString(), ctrlboard::io::writeFrame(this->frame()));
        } catch (const std::exception& error) {
            QMessageBox::warning(this, tr("Frame to File"), findings::inLanguage(error.what()));
        }
    });

    setFrame(frame);
}

QLineEdit* FrameEditor::field(const QString& name) const { return findChild<QLineEdit*>(name); }

bool FrameEditor::forAllSheets() const { return m_allSheets && m_allSheets->isChecked(); }

void FrameEditor::listFrames(const QString& choose) {
    m_frames->clear();
    for (const FrameTemplate& builtin : builtinFrames()) {
        m_frames->addItem(QString::fromStdString(builtin.name), false);
    }
    for (const FrameTemplate& own : ownFrames()) {
        m_frames->addItem(QString::fromStdString(own.name), true);
    }
    int index = m_frames->findText(choose);
    if (index < 0) {
        // A frame that came with the file and is in no list.
        m_frames->addItem(choose, false);
        index = m_frames->count() - 1;
    }
    m_frames->setCurrentIndex(index);
}

void FrameEditor::setFrame(const FrameTemplate& frame) {
    m_filling = true;
    listFrames(QString::fromStdString(frame.name));
    m_name->setText(QString::fromStdString(frame.name));
    m_margin->setValue(frame.margin);
    m_gap->setValue(frame.gap);
    m_zones->setChecked(frame.zones);
    m_zoneSize->setValue(frame.zoneSize);
    m_blockWidth->setValue(frame.blockWidth);
    m_blockHeight->setValue(frame.blockHeight);
    const auto number = [](double value) { return new QTableWidgetItem(QString::number(value, 'g', 6)); };
    m_lines->setRowCount(static_cast<int>(frame.lines.size()));
    for (int row = 0; row < m_lines->rowCount(); ++row) {
        const FrameLine& line = frame.lines[static_cast<std::size_t>(row)];
        const double values[] = {line.x1, line.y1, line.x2, line.y2, line.width};
        for (int column = 0; column < 5; ++column) {
            m_lines->setItem(row, column, number(values[column]));
        }
    }
    m_texts->setRowCount(static_cast<int>(frame.texts.size()));
    for (int row = 0; row < m_texts->rowCount(); ++row) {
        const FrameText& text = frame.texts[static_cast<std::size_t>(row)];
        m_texts->setItem(row, 0, number(text.x));
        m_texts->setItem(row, 1, number(text.y));
        m_texts->setItem(row, 2, new QTableWidgetItem(QString::fromStdString(text.text)));
        m_texts->setItem(row, 3, number(text.size));
        m_texts->setItem(row, 4, tick(text.bold));
        m_texts->setItem(row, 5, tick(text.accent));
    }
    m_images->setRowCount(static_cast<int>(frame.images.size()));
    for (int row = 0; row < m_images->rowCount(); ++row) {
        const FrameImage& image = frame.images[static_cast<std::size_t>(row)];
        const double values[] = {image.x, image.y, image.width, image.height};
        for (int column = 0; column < 4; ++column) {
            m_images->setItem(row, column, number(values[column]));
        }
        auto* name = new QTableWidgetItem(QString::fromStdString(image.name));
        name->setFlags(name->flags() & ~Qt::ItemIsEditable);
        name->setData(Qt::UserRole, QString::fromStdString(image.data));
        name->setData(Qt::UserRole + 1, QString::fromStdString(image.type));
        m_images->setItem(row, 4, name);
    }
    m_filling = false;
    refresh();
}

SheetInfo FrameEditor::sheet() const {
    SheetInfo sheet;
    sheet.title = m_title->text().trimmed().toStdString();
    sheet.number = m_number->text().trimmed().toStdString();
    sheet.revision = m_revision->text().trimmed().toStdString();
    sheet.date = m_date->text().trimmed().toStdString();
    sheet.author = m_author->text().trimmed().toStdString();
    sheet.company = m_company->text().trimmed().toStdString();
    for (int i = 0; i < 9; ++i) sheet.comments[static_cast<std::size_t>(i)] = m_comments[i]->text().trimmed().toStdString();
    sheet.paper = m_paper->currentData().toString().toStdString();
    if (sheet.paper == "User") {
        sheet.userWidth = m_userWidth->value();
        sheet.userHeight = m_userHeight->value();
    }
    sheet.landscape = m_orientation->currentIndex() == 0;
    sheet.origin = m_origin;
    return sheet;
}

FrameTemplate FrameEditor::frame() const {
    FrameTemplate frame;
    frame.name = m_name->text().trimmed().isEmpty() ? std::string("Frame") : m_name->text().trimmed().toStdString();
    frame.margin = m_margin->value();
    frame.gap = m_gap->value();
    frame.zones = m_zones->isChecked();
    frame.zoneSize = m_zoneSize->value();
    frame.blockWidth = m_blockWidth->value();
    frame.blockHeight = m_blockHeight->value();
    for (int row = 0; row < m_lines->rowCount(); ++row) {
        frame.lines.push_back({numberIn(m_lines, row, 0), numberIn(m_lines, row, 1), numberIn(m_lines, row, 2), numberIn(m_lines, row, 3),
                               std::clamp(numberIn(m_lines, row, 4, 0.15), 0.05, 5.0)});
    }
    for (int row = 0; row < m_texts->rowCount(); ++row) {
        FrameText text;
        text.x = numberIn(m_texts, row, 0);
        text.y = numberIn(m_texts, row, 1);
        text.text = cell(m_texts, row, 2).toStdString();
        text.size = std::clamp(numberIn(m_texts, row, 3, 2.5), 0.5, 50.0);
        text.bold = m_texts->item(row, 4) && m_texts->item(row, 4)->checkState() == Qt::Checked;
        text.accent = m_texts->item(row, 5) && m_texts->item(row, 5)->checkState() == Qt::Checked;
        frame.texts.push_back(text);
    }
    for (int row = 0; row < m_images->rowCount(); ++row) {
        const QTableWidgetItem* file = m_images->item(row, 4);
        if (!file) continue;
        FrameImage image;
        image.x = numberIn(m_images, row, 0);
        image.y = numberIn(m_images, row, 1);
        image.width = std::clamp(numberIn(m_images, row, 2, 20), 0.5, 400.0);
        image.height = std::clamp(numberIn(m_images, row, 3, 8), 0.5, 200.0);
        image.name = file->text().toStdString();
        image.data = file->data(Qt::UserRole).toString().toStdString();
        image.type = file->data(Qt::UserRole + 1).toString().toStdString();
        frame.images.push_back(image);
    }
    return frame;
}

// A picture for the title block from a PNG, JPEG or SVG file.
bool FrameEditor::addImage(const QString& path) {
    QFile file(path);
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (!file.open(QIODevice::ReadOnly) || file.size() > 2 * 1024 * 1024) {
        return false;
    }
    const QByteArray bytes = file.readAll();
    const QString type = suffix == QLatin1String("svg") ? QStringLiteral("svg")
                       : suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg") ? QStringLiteral("jpeg") : QStringLiteral("png");
    // The box takes the proportions of the picture, 8 mm high.
    double ratio = 2.5;
    if (type == QLatin1String("svg")) {
        const QSizeF size = QSvgRenderer(bytes).defaultSize();
        if (size.isEmpty()) return false;
        ratio = size.width() / size.height();
    } else {
        const QImage image = QImage::fromData(bytes);
        if (image.isNull()) return false;
        ratio = static_cast<double>(image.width()) / image.height();
    }
    m_filling = true;
    const int row = m_images->rowCount();
    m_images->insertRow(row);
    const double height = std::min(8.0, std::max(2.0, m_blockHeight->value() - 2));
    const QString values[] = {QStringLiteral("2"), QStringLiteral("1"), QString::number(height * ratio, 'g', 4), QString::number(height, 'g', 4)};
    for (int column = 0; column < 4; ++column) {
        m_images->setItem(row, column, new QTableWidgetItem(values[column]));
    }
    auto* name = new QTableWidgetItem(QFileInfo(path).fileName());
    name->setFlags(name->flags() & ~Qt::ItemIsEditable);
    name->setData(Qt::UserRole, QString::fromLatin1(bytes.toBase64()));
    name->setData(Qt::UserRole + 1, type);
    m_images->setItem(row, 4, name);
    m_filling = false;
    m_images->setCurrentCell(row, 0);
    refresh();
    return true;
}

void FrameEditor::addRow(QTableWidget* table) {
    if (table == m_images) {
        const QString path = QFileDialog::getOpenFileName(this, tr("Picture for the Title Block"), lastFolder(), tr("Pictures (*.png *.jpg *.jpeg *.svg)"));
        if (!path.isEmpty() && !addImage(path)) {
            QMessageBox::information(this, tr("Picture for the Title Block"), tr("The picture cannot be read, or it is larger than 2 MB."));
        }
        return;
    }
    m_filling = true;
    const int row = table->rowCount();
    table->insertRow(row);
    if (table == m_lines) {
        const QString values[] = {QStringLiteral("0"), QStringLiteral("0"), QString::number(m_blockWidth->value()), QStringLiteral("0"), QStringLiteral("0.15")};
        for (int column = 0; column < 5; ++column) {
            table->setItem(row, column, new QTableWidgetItem(values[column]));
        }
    } else {
        table->setItem(row, 0, new QTableWidgetItem(QStringLiteral("2")));
        table->setItem(row, 1, new QTableWidgetItem(QStringLiteral("5")));
        table->setItem(row, 2, new QTableWidgetItem(tr("Text")));
        table->setItem(row, 3, new QTableWidgetItem(QStringLiteral("2.5")));
        table->setItem(row, 4, tick(false));
        table->setItem(row, 5, tick(false));
    }
    m_filling = false;
    table->setCurrentCell(row, 0);
    refresh();
}

void FrameEditor::removeRow(QTableWidget* table) {
    const int row = table->currentRow();
    if (row >= 0) {
        table->removeRow(row);
        refresh();
    }
}

bool FrameEditor::saveOwn(const QString& name) {
    FrameTemplate own = frame();
    own.name = name.trimmed().toStdString();
    if (own.name.empty() || !QDir().mkpath(framesFolder())) {
        return false;
    }
    try {
        ctrlboard::io::writeTextFile((framesFolder() + '/' + fileNameOf(name) + QStringLiteral(".ctrlframe")).toStdString(), ctrlboard::io::writeFrame(own));
    } catch (const std::exception&) {
        return false;
    }
    setFrame(own);
    return true;
}

bool FrameEditor::removeOwn(const QString& name) {
    const QString path = framesFolder() + '/' + fileNameOf(name) + QStringLiteral(".ctrlframe");
    if (!QFile::exists(path) || !QFile::remove(path)) {
        return false;
    }
    setFrame(builtinFrame("ctrlBOARD"));
    return true;
}

// The picture: an empty sheet with this frame, filled in as the fields say.
void FrameEditor::refresh() {
    if (m_filling) {
        return;
    }
    Schematic empty;
    empty.sheet = sheet();
    empty.sheet.origin = {};
    empty.frame = frame();
    m_previewSvg = QString::fromStdString(ctrlboard::io::renderSchematicSvg(empty, Appearance::style(), m_project.toStdString()));
    m_preview->setPicture(m_previewSvg.toUtf8(), QString::fromStdString(Appearance::style().paper));
}
