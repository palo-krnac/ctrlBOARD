#include "LogoDialog.h"

#include <algorithm>

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include "BoardView.h"
#include "Folders.h"
#include "LengthBox.h"
#include "ctrlboard/core/BoardShape.h"

using namespace ctrlboard::core;

namespace {

class Preview : public QWidget {
public:
    Preview(const Logo& logo, QWidget* parent) : QWidget(parent), m_logo(logo) { setMinimumSize(340, 260); }
    QColor ink = Qt::white;
    bool mirrored = false;

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), QColor(0x1d, 0x5c, 0x3a));
        if (m_logo.shapes.empty()) return;
        const double scale = 0.9 * std::min(width() / toMm(m_logo.width), height() / std::max(0.001, toMm(m_logo.height)));
        painter.translate(width() / 2.0, height() / 2.0);
        painter.scale(mirrored ? -scale : scale, -scale);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        QPainterPath all;
        for (const std::vector<Point>& shape : m_logo.shapes) {
            QPolygonF polygon;
            for (Point p : shape) polygon << QPointF(toMm(p.x), toMm(p.y));
            all.addPolygon(polygon);
            all.closeSubpath();
        }
        all.setFillRule(Qt::WindingFill);
        painter.drawPath(all);
    }

private:
    const Logo& m_logo;
};

}  // namespace

LogoDialog::LogoDialog(ctrlboard::mcp::Session& session, QWidget* parent) : QDialog(parent), m_session(session) {
    setObjectName(QStringLiteral("logo"));
    setWindowTitle(tr("Logo from a Picture"));
    const auto length = [this](const char* name, double value, double low, double high) {
        auto* box = new LengthBox(this);
        box->setObjectName(QString::fromLatin1(name));
        box->setRange(low, high);
        box->setValue(value);
        return box;
    };
    auto* choose = new QPushButton(tr("Choose a Picture..."), this);
    choose->setObjectName(QStringLiteral("choose"));
    m_file = new QLabel(tr("PNG, JPEG, BMP, GIF or SVG"), this);
    m_file->setWordWrap(true);
    m_width = length("width", QSettings().value(QStringLiteral("logo/width"), 15).toDouble(), 0.5, 1000);
    m_height = length("height", 10, 0.01, 2000);
    const OutlineSize size = outlineSize(session.board.outline);
    m_x = length("x", toMm((size.low.x + size.high.x) / 2), -2000, 2000);
    m_y = length("y", toMm((size.low.y + size.high.y) / 2), -2000, 2000);
    m_ink = new QComboBox(this);
    m_ink->setObjectName(QStringLiteral("ink"));
    m_ink->addItems({tr("As fits the picture"), tr("What is dark"), tr("What is light"), tr("All that is not transparent")});
    m_threshold = new QSlider(Qt::Horizontal, this);
    m_threshold->setObjectName(QStringLiteral("threshold"));
    m_threshold->setRange(5, 95);
    m_threshold->setValue(50);
    m_layer = new QComboBox(this);
    m_layer->setObjectName(QStringLiteral("layer"));
    for (const BoardView::DrawRow& row : BoardView::drawRows()) {
        if (row.layer == DrawLayer::Edge || row.layer == DrawLayer::Margin || row.layer == DrawLayer::Courtyard || row.layer == DrawLayer::Adhesive || row.layer == DrawLayer::Paste) continue;
        m_layer->addItem(BoardView::drawRowName(row));
    }
    m_layer->setCurrentIndex(std::max(0, m_layer->findText(QSettings().value(QStringLiteral("logo/layer"), QStringLiteral("F.SilkS")).toString())));
    auto* form = new QFormLayout;
    form->addRow(choose, m_file);
    form->addRow(tr("Layer"), m_layer);
    form->addRow(tr("Width"), m_width);
    form->addRow(tr("Height"), m_height);
    form->addRow(tr("What is printed"), m_ink);
    form->addRow(tr("How dark it must be"), m_threshold);
    form->addRow(tr("Middle at X"), m_x);
    form->addRow(tr("Middle at Y"), m_y);
    m_picture = new Preview(m_logo, this);
    auto* columns = new QHBoxLayout;
    columns->addLayout(form);
    columns->addWidget(m_picture, 1);
    m_words = new QLabel(this);
    m_words->setObjectName(QStringLiteral("words"));
    m_words->setWordWrap(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    m_ok->setText(tr("Put It on the Board"));
    m_ok->setEnabled(false);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(columns, 1);
    layout->addWidget(m_words);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &LogoDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    m_later = new QTimer(this);
    m_later->setSingleShot(true);
    m_later->setInterval(120);
    connect(m_later, &QTimer::timeout, this, &LogoDialog::trace);
    connect(choose, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Choose a Picture"), QSettings().value(QStringLiteral("logo/folder"), lastFolder()).toString(), tr("Pictures (*.png *.jpg *.jpeg *.bmp *.gif *.svg)"));
        if (path.isEmpty()) return;
        QSettings().setValue(QStringLiteral("logo/folder"), QFileInfo(path).absolutePath());
        openPicture(path);
    });
    connect(m_width, &QDoubleSpinBox::valueChanged, this, [this] { m_later->start(); });
    connect(m_height, &QDoubleSpinBox::valueChanged, this, [this](double value) {
        // The shape of the picture stays: the width follows.
        if (m_logo.height <= 0 || m_logo.width <= 0) return;
        const QSignalBlocker quiet(m_width);
        m_width->setValue(value * toMm(m_logo.width) / toMm(m_logo.height));
        m_later->start();
    });
    connect(m_threshold, &QSlider::valueChanged, this, [this] { m_later->start(); });
    connect(m_ink, &QComboBox::currentIndexChanged, this, [this] { trace(); });
    connect(m_layer, &QComboBox::currentIndexChanged, this, [this] { trace(); });
}

bool LogoDialog::openPicture(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        m_words->setText(tr("The file cannot be read: %1").arg(file.errorString()));
        return false;
    }
    const QByteArray bytes = file.readAll();
    m_bytes.assign(bytes.constData(), static_cast<std::size_t>(bytes.size()));
    m_file->setText(QFileInfo(path).fileName());
    trace();
    return m_logo.error.empty();
}

void LogoDialog::trace() {
    m_later->stop();
    if (m_bytes.empty()) return;
    LogoOptions options;
    options.width = fromMm(m_width->value());
    options.ink = static_cast<LogoOptions::Ink>(m_ink->currentIndex());
    // To the right more is printed.
    options.threshold = 1 - m_threshold->value() / 100.0;
    m_logo = traceLogo(m_bytes, options);
    DrawLayer layer = DrawLayer::Silkscreen;
    bool back = false;
    parseDrawLayer(m_layer->currentText().toStdString(), layer, back);
    auto* preview = static_cast<Preview*>(m_picture);
    preview->mirrored = false;   // as it reads, whichever side it is on
    preview->ink = layer == DrawLayer::Mask ? QColor(0xe0, 0xb0, 0x40) : layer == DrawLayer::Silkscreen ? QColor(0xf2, 0xf2, 0xf2) : BoardView::drawRowColour({layer, back, false});
    m_picture->update();
    m_ok->setEnabled(m_logo.error.empty());
    if (!m_logo.error.empty()) {
        static const std::pair<const char*, const char*> known[] = {
            {"The picture is empty", QT_TR_NOOP("The picture is empty.")},
            {"The picture is larger than 40 MB", QT_TR_NOOP("The picture is larger than 40 MB.")},
            {"The SVG has only letters: turn them into curves first", QT_TR_NOOP("The SVG has only letters: turn them into curves first, for example in Inkscape by Path - Object to Path.")},
            {"The SVG has no size or cannot be read", QT_TR_NOOP("The SVG has no size or cannot be read.")},
            {"The SVG has nothing drawn", QT_TR_NOOP("The SVG has nothing drawn.")},
            {"This is no PNG, JPEG, BMP, GIF or SVG picture", QT_TR_NOOP("This is no PNG, JPEG, BMP, GIF or SVG picture.")},
            {"The picture has too many points", QT_TR_NOOP("The picture has too many points.")},
            {"The picture is damaged", QT_TR_NOOP("The picture is damaged.")},
            {"Nothing of the picture is printed: change what is drawn or the threshold", QT_TR_NOOP("Nothing of the picture is printed: change what is printed or how dark it must be.")},
            {"The picture has too many details for a logo; a photograph must be made simpler first", QT_TR_NOOP("The picture has too many details for a logo; a photograph must be made simpler first.")}};
        QString said = QString::fromStdString(m_logo.error);
        for (const auto& [english, words] : known) if (said == QLatin1String(english)) said = tr(words);
        m_words->setText(said);
        return;
    }
    {
        const QSignalBlocker quiet(m_height);
        m_height->setValue(toMm(m_logo.height));
    }
    QStringList said;
    if (m_logo.tooThin > 0) said << tr("%1 % of it is in lines thinner than 0.15 mm, which many makers cannot print. Make the logo larger or its lines thicker.").arg(QLocale().toString(m_logo.tooThin * 100, 'f', 1));
    if (m_logo.hasText) said << tr("Letters in the SVG were left out: turn them into curves first, for example in Inkscape by Path - Object to Path.");
    if (back) said << tr("On the back it is mirrored so that it reads from there.");
    if (layer == DrawLayer::Mask) said << tr("The solder mask is open there: what lies under it is seen, copper in the finish of the board.");
    m_words->setText(said.join(QLatin1Char(' ')));
}

void LogoDialog::accept() {
    trace();   // with the last value typed
    if (m_logo.shapes.empty()) return;
    DrawLayer layer = DrawLayer::Silkscreen;
    bool back = false;
    parseDrawLayer(m_layer->currentText().toStdString(), layer, back);
    m_session.checkpoint();
    m_placed = addLogo(m_session.board, m_logo, layer, back, {fromMm(m_x->value()), fromMm(m_y->value())});
    m_session.notify();
    QSettings().setValue(QStringLiteral("logo/width"), m_width->value());
    QSettings().setValue(QStringLiteral("logo/layer"), m_layer->currentText());
    QDialog::accept();
}
