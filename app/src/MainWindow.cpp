#include "Folders.h"
#include "MainWindow.h"
#include "Findings.h"

#include "BomCost.h"
#include "Paper.h"
#include <QScrollBar>
#include <QLocale>
#include <mutex>
#include <chrono>
#include "LengthBox.h"
#include "Enclosures.h"
#include "LayerBar.h"
#include "TearOff.h"
#include "View3dBar.h"
#include "Git.h"
#include "IconChoice.h"
#include <QProgressBar>
#include <QStandardItemModel>
#include <QToolButton>
#include <QFrame>
#include <QGridLayout>
#include "GerberViewer.h"
#include "SimulationWindow.h"
#include "PowerWindow.h"
#include "LineWidths.h"
#include "LogoDialog.h"
#include "PinDialog.h"
#include "TransistorLoss.h"
#include "ctrleda/io/EagleImport.h"
#include "ctrleda/io/EasyEdaImport.h"
#include "ctrleda/io/AltiumImport.h"
#include "ctrleda/route/PairRoute.h"
#include "ctrleda/route/Fanout.h"
#include "FarModels.h"
#include "LibraryPacks.h"
#include "Plugins.h"

#include "ctrleda/core/Arrange.h"
#include "CadImport.h"
#include "ctrleda/io/CadDrawing.h"
#include "ctrleda/io/Specctra.h"
#include "ctrleda/core/Calc.h"
#include "ctrleda/core/SchEdit.h"

#include <algorithm>
#include <clocale>
#include <thread>
#include <chrono>
#include <atomic>
#include <cmath>
#include <map>

#include <QAction>
#include <QActionGroup>
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QCollator>
#include <QComboBox>
#include <QDate>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <functional>
#include <set>

#include <QDirIterator>
#include <QScreen>
#include <QWindow>
#include <QSettings>
#include <QStandardPaths>
#include <QPainter>
#include <QPageSize>
#include <QPageLayout>
#include <QVBoxLayout>
#include <QProgressDialog>
#include <QSvgRenderer>
#include <QPdfWriter>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontComboBox>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QPointer>
#include <QDateTime>
#include <QPlainTextEdit>
#include <QProcess>
#include <QTemporaryDir>
#include <QGuiApplication>
#include <QScrollArea>
#include <QSet>
#include <QTreeWidgetItemIterator>
#include <QUrl>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QStatusBar>
#include <QKeyEvent>
#include <QTabBar>
#include <QTabWidget>
#include <QScopedValueRollback>
#include <QToolBar>
#include <QTreeWidget>

#include "Appearance.h"
#include "Application.h"
#include "BoardView.h"
#include "SchematicView.h"
#include "BoardSetup.h"
#include "FrameEditor.h"
#include "PartPreview.h"
#include "Properties.h"
#include "Shapes.h"
#include "SettingsDialog.h"
#include "LibraryEditor.h"
#include "Icons.h"
#include "AgentDialog.h"
#include "McpHttpServer.h"
#include "Settings.h"
#include "Theme.h"
#include "Translator.h"
#include "ctrleda/core/Copper.h"
#include "ctrleda/core/Model3d.h"
#include "ctrleda/core/OutlineFont.h"
#include "ctrleda/io/Stl.h"
#include "ctrleda/step/Step.h"
#include "ctrleda/core/Teardrops.h"
#include "ctrleda/core/Zones.h"
#include "ctrleda/io/BoardFile.h"
#include "ctrleda/io/Fabrication.h"
#include "ctrleda/io/Ipc2581.h"
#include "ctrleda/io/Odb.h"
#include "ctrleda/io/KicadImport.h"
#include "ctrleda/route/Tune.h"
#include "DocumentPage.h"
#include "ctrleda/core/Length.h"
#include "ctrleda/io/Outputs.h"
#include "ctrleda/route/Router.h"

using namespace ctrleda;
using core::fromMm;
using core::toMm;

// Qt takes over the language of the system on Linux and macOS, and with it how the C library writes numbers: under a
// Slovak or German system "0.25" in a file would be read as 0. Files always have a point; what the user sees is
// written by QLocale, which this does not touch.
static void numbersWithAPoint() { std::setlocale(LC_NUMERIC, "C"); }
Q_COREAPP_STARTUP_FUNCTION(numbersWithAPoint)

namespace {

// Up and Down typed in a search field move through the list under it, as in KiCad's chooser; the
// categories are stepped over.
class ListKeys : public QObject {
public:
    ListKeys(QTreeWidget* list, QObject* parent) : QObject(parent), m_list(list) {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() != QEvent::KeyPress) return QObject::eventFilter(watched, event);
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key != Qt::Key_Down && key != Qt::Key_Up) return QObject::eventFilter(watched, event);
        QTreeWidgetItem* item = m_list->currentItem();
        do {
            item = item ? (key == Qt::Key_Down ? m_list->itemBelow(item) : m_list->itemAbove(item))
                        : m_list->topLevelItem(0);
        } while (item && !item->parent());
        if (item) m_list->setCurrentItem(item);
        return true;
    }

private:
    QTreeWidget* m_list;
};

QDoubleSpinBox* lengthBox(double value, double low, double high, double step = 0.05) {
    auto* box = new LengthBox;
    box->setRange(low, high);
    box->setSingleStep(step);
    box->setValue(value);
    return box;
}

}  // namespace

MainWindow::MainWindow() {
    setAcceptDrops(true);  // a board or a project of another program dropped on the window is opened, as in KiCad
    m_session.board.name = tr("Untitled").toStdString();
    m_session.board.setRectangularOutline(fromMm(100), fromMm(80));
    m_session.board.presetOutline = m_session.board.outline;
    m_session.board.schematic.sheet.paper = "A4";   // a new project: an A4 sheet with a title block as KiCad draws it
    m_session.board.schematic.frame = core::builtinFrame("Standard");
    m_saved = io::writeBoard(m_session.board);

    // A copy of unsaved work every few minutes, for the case the program ends without saving.
    m_recovery = std::make_unique<Recovery>();
    m_autosave = new QTimer(this);
    m_autosave->setObjectName(QStringLiteral("autosave"));
    connect(m_autosave, &QTimer::timeout, this, [this] { keepCopy(); });

    m_view = new BoardView(m_session, this);
    m_schematic = new SchematicView(m_session, this);
    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->tabBar()->setDrawBase(false);   // no bright line beside the tabs
    // The board has its tools down its left side too; they are filled in once the menus exist.
    m_boardPage = new QWidget(this);
    auto* boardRow = new QHBoxLayout(m_boardPage);
    boardRow->setContentsMargins(0, 0, 0, 0);
    boardRow->setSpacing(0);
    m_boardBar = new QToolBar(m_boardPage);
    m_boardBar->setOrientation(Qt::Vertical);
    m_boardBar->setIconSize(QSize(22, 22));
    m_boardBar->setMovable(false);
    m_boardBar->setObjectName(QStringLiteral("boardTools"));
    boardRow->addWidget(m_boardBar);
    boardRow->addWidget(m_view, 1);
    // Down its right side what is drawn and cut: the outline, cutouts, lines and shapes, holes, the edge.
    m_drawBar = new QToolBar(m_boardPage);
    m_drawBar->setOrientation(Qt::Vertical);
    m_drawBar->setIconSize(QSize(22, 22));
    m_drawBar->setMovable(false);
    m_drawBar->setObjectName(QStringLiteral("drawTools"));
    boardRow->addWidget(m_drawBar);
    m_tabs->addTab(m_boardPage, tr("Board"));
    // The schematic has its tools down its left side, as schematic editors do.
    m_schematicPage = new QWidget(this);
    auto* schematicRow = new QHBoxLayout(m_schematicPage);
    schematicRow->setContentsMargins(0, 0, 0, 0);
    schematicRow->setSpacing(0);
    auto* schematicBar = new QToolBar(m_schematicPage);
    schematicBar->setOrientation(Qt::Vertical);
    schematicBar->setIconSize(QSize(22, 22));
    schematicBar->setMovable(false);
    schematicBar->setObjectName(QStringLiteral("schematicTools"));
    schematicRow->addWidget(schematicBar);
    // Above the drawing: which sheet is shown, when it is not the top one.
    auto* schematicColumn = new QVBoxLayout;
    schematicColumn->setContentsMargins(0, 0, 0, 0);
    schematicColumn->setSpacing(0);
    m_sheetPath = new QLabel(m_schematicPage);
    m_sheetPath->setObjectName(QStringLiteral("sheetPath"));
    m_sheetPath->setContentsMargins(8, 4, 8, 4);
    m_sheetPath->hide();
    schematicColumn->addWidget(m_sheetPath);
    schematicColumn->addWidget(m_schematic, 1);
    schematicRow->addLayout(schematicColumn, 1);
    buildSchematicTools(schematicBar);
    m_tabs->addTab(m_schematicPage, tr("Schematic"));
    m_library = new LibraryEditor(m_session, this);
    m_tabs->addTab(m_library, tr("Library"));
    // The board, the schematic and the library are opened from the Project panel on the left, as in Altium, from
    // the View menu or by Ctrl+Alt+1, 2, 3. The tabs above show when there is more: the start page, files.
    m_tabs->setTabsClosable(true);
    m_tabs->setElideMode(Qt::ElideNone);   // whole names; with many tabs the bar moves by its arrows and the wheel
    m_tabs->setUsesScrollButtons(true);
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &MainWindow::closeTab);
    m_tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabs->tabBar(), &QWidget::customContextMenuRequested, this, &MainWindow::tabMenu);
    // Pulled out of the bar with the mouse a tab becomes a window where it is let go: on the second monitor.
    m_tabs->tabBar()->setToolTip(tr("Pull a tab out with the mouse to have it in its own window, on another monitor for example"));
    new TearOff(m_tabs->tabBar(), [this](QPoint at) {
        const int index = m_tabs->tabBar()->tabAt(at);
        return index < 0 || m_tabs->widget(index) == m_start ? QString() : m_tabs->tabText(index);
    }, [this](QPoint pressed, QPoint where) {
        QWidget* page = m_tabs->widget(m_tabs->tabBar()->tabAt(pressed));
        if (!page) return;
        if (qobject_cast<DocumentPage*>(page)) detachDocument(page, &where);
        else detachPageTo(page, where);
    });
    updateTabs();
    setCentralWidget(m_tabs);
    buildActions();
    buildPanels();
    qApp->installEventFilter(this);   // every dialog is kept on the screen when it opens
    // Once the window is up: the sizes of the panels, unless those of the last time were put back.
    QTimer::singleShot(0, this, [this] {
        if (!m_panelsRestored) defaultPanelSizes();
        keepProjectOnTop();
    });

    m_position = new QLabel(this);
    m_open = new QLabel(this);
    m_agent = new QLabel(this);
    connect(m_agent, &QLabel::linkActivated, this, [this] {
        if (QAction* action = findChild<QAction*>(QStringLiteral("cmd:AI Agent (MCP)..."))) action->trigger();
    });
    m_packNews = new QLabel(this);
    m_packNews->setObjectName(QStringLiteral("packNews"));
    m_packNews->hide();
    connect(m_packNews, &QLabel::linkActivated, this, [this] { libraryPacks(); });
    statusBar()->addPermanentWidget(m_packNews);
    statusBar()->addPermanentWidget(m_agent);
    statusBar()->addPermanentWidget(m_open);
    statusBar()->addPermanentWidget(m_position);

    connect(m_view, &BoardView::cursorMoved, this, [this](double x, double y) {
        m_position->setText(positionText(x, y));
    });
    connect(m_view, &BoardView::hint, this, [this](const QString& text) { statusBar()->showMessage(text); });
    connect(m_view, &BoardView::selectionChanged, this, &MainWindow::refreshProperties);
    connect(m_schematic, &SchematicView::selectionChanged, this, &MainWindow::refreshProperties);
    connect(m_view, &BoardView::selectionChanged, this, [this] { probeFromBoard(m_view); });
    connect(m_schematic, &SchematicView::selectionChanged, this, &MainWindow::probeFromSchematic);
    // The pin clicked in the schematic is marked on the pad, the pad clicked on the board on the pin.
    connect(m_schematic, &SchematicView::pinPicked, this, [this](int symbol, int pin) {
        m_schematic->setMarkedPin(-1, -1);
        const core::Schematic& sheet = m_schematic->sheet();
        int footprint = -1;
        std::string number;
        if (pin >= 0 && symbol >= 0 && symbol < static_cast<int>(sheet.symbols.size())) {
            const core::SchSymbol& part = sheet.symbols[static_cast<std::size_t>(symbol)];
            if (pin < static_cast<int>(part.symbol.pins.size())) number = part.symbol.pins[static_cast<std::size_t>(pin)].number;
            footprint = m_session.board.findFootprint(part.reference);
        }
        for (BoardView* view : {m_view, static_cast<BoardView*>(m_view3dWindow)}) {
            if (view) view->setMarkedPad(footprint, footprint < 0 ? std::string() : number);
        }
    });
    connect(m_view, &BoardView::padPicked, this, [this](int footprint, int pad) {
        m_view->setMarkedPad(-1);
        const auto& board = m_session.board;
        m_schematic->setMarkedPin(-1, -1);
        if (footprint < 0 || footprint >= static_cast<int>(board.footprints.size()) || pad < 0) return;
        const core::Footprint& part = board.footprints[static_cast<std::size_t>(footprint)];
        const core::Schematic& sheet = m_schematic->sheet();   // probeFromBoard has opened the sheet of the part
        for (std::size_t s = 0; s < sheet.symbols.size(); ++s) {
            const core::SchSymbol& symbol = sheet.symbols[s];
            if (symbol.reference != part.reference) continue;
            for (std::size_t p = 0; p < symbol.symbol.pins.size(); ++p) {
                const core::SymbolPin& pin = symbol.symbol.pins[p];
                if (pin.number != part.pads[static_cast<std::size_t>(pad)].name || (pin.unit != 0 && symbol.symbol.units > 1 && pin.unit != symbol.unit)) continue;
                m_schematic->setMarkedPin(static_cast<int>(s), static_cast<int>(p));
                return;
            }
        }
    });
    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::refreshProperties);
    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::showInTree);  // what is open is shown in bold
    connect(m_view, &BoardView::view3dChanged, this, [this] {
        showInTree();
        m_view3d->setChecked(m_view->is3d());
        m_routeTool->setEnabled(onSchematic() || !m_view->is3d());
    });
    connect(m_view, &BoardView::dimensionActivated, this, &MainWindow::editDimension);
    connect(m_view, &BoardView::itemActivated, this, &MainWindow::editProperties);
    connect(m_view, &BoardView::exactSizeWanted, this, [this](const QString& typed) {
        shapes::askSize(this, *m_view, typed);
        m_view->setFocus();
    });
    connect(m_view, &BoardView::toolChanged, this, [this] { showDrawStrip(); });
    connect(m_view, &BoardView::textWanted, this, [this](core::Point at) { editBoardDrawing(-1, at); });
    connect(m_view, &BoardView::pourDrawn, this, [this](int index) { properties::editZone(this, m_session, index, true); });
    const auto showTool = [this] {
        if (onSchematic()) {
            const SchematicView::Tool tool = m_schematic->tool();
            lightTool(tool == SchematicView::Tool::Wire ? m_routeTool : SchematicView::isLabelTool(tool) ? m_labelTool
                      : tool == SchematicView::Tool::Select ? m_selectTool : nullptr);
            for (const auto& [which, action] : m_schematicTools) {
                action->setChecked(which == static_cast<int>(tool));
            }
        } else {
            markBoardTool();
        }
        m_labelTool->setEnabled(onSchematic());
        m_routeTool->setEnabled(onSchematic() || !m_view->is3d());
    };
    connect(m_view, &BoardView::toolChanged, this, showTool);
    connect(m_schematic, &SchematicView::toolChanged, this, showTool);
    connect(m_tabs, &QTabWidget::currentChanged, this, showTool);
    // Each page shows its own menus, commands and panels; the library editor has its own lists and tables.
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] { showPageItems(); });
    // Another window of the program is worked in: the tools and the properties are those of its page.
    connect(qApp, &QGuiApplication::focusWindowChanged, this, [this, showTool] {
        // Files that came to the folder of the project, or went, while something else was in front: a window of the
        // program that wrote them, or another program.
        if (!m_path.isEmpty() && m_gitRoot.isEmpty() && QFileInfo(QFileInfo(m_path).absolutePath()).lastModified() != m_folderStamp) refreshSheets();
        showPageItems();
        showTool();
        refreshProperties();
    });
    showPageItems();
    showTool();
    connect(m_schematic, &SchematicView::hint, this, [this](const QString& text) { statusBar()->showMessage(text); });
    connect(m_schematic, &SchematicView::cursorMoved, this, [this](double x, double y) {
        m_position->setText(positionText(x, y));
    });
    connect(m_schematic, &SchematicView::labelRequested, this, &MainWindow::askLabel);
    connect(m_schematic, &SchematicView::textRequested, this, &MainWindow::askText);
    connect(m_schematic, &SchematicView::imageRequested, this, [this](core::Point at) {
        const QString path = QFileDialog::getOpenFileName(this, tr("Picture"), startFolder(), tr("Pictures (*.png *.jpg *.jpeg)"));
        if (path.isEmpty()) return;
        const core::SchImage image = properties::readImageFile(this, path);
        if (!image.data.empty()) m_schematic->addImage(at, image);
    });
    connect(m_schematic, &SchematicView::tableRequested, this, [this](core::Point at) {
        // A new table of three rows and three columns; its cells are typed in its window.
        core::SchTable table;
        table.resize(3, 3);
        m_schematic->addTable(at, table);
        const int index = static_cast<int>(m_schematic->sheet().tables.size()) - 1;
        if (!properties::editTable(this, m_session, m_schematic->sheet(), index)) return;
        m_schematic->refresh();
    });
    connect(m_schematic, &SchematicView::sheetRequested, this, &MainWindow::askSheet);
    connect(m_schematic, &SchematicView::sheetPinRequested, this, &MainWindow::askSheetPin);
    connect(m_schematic, &SchematicView::sheetChanged, this, [this] {
        refreshSheets();
        const QString name = m_schematic->sheetName();
        m_sheetPath->setVisible(!name.isEmpty());
        m_sheetPath->setText(tr("Sheet: <b>%1</b>").arg(name.toHtmlEscaped().replace(QStringLiteral("/"), QStringLiteral(" / "))));
        if (m_sheetUp) {
            m_sheetUp->setEnabled(!name.isEmpty());
        }
    });
    connect(m_schematic, &SchematicView::symbolActivated, this, &MainWindow::editSymbol);
    connect(m_schematic, &SchematicView::frameActivated, this, &MainWindow::editSheet);
    // After the click is done with: a menu holds on to the mouse.
    connect(m_schematic, &SchematicView::menuWanted, this, &MainWindow::workMenu, Qt::QueuedConnection);
    connect(m_view, &BoardView::menuWanted, this, &MainWindow::workMenu, Qt::QueuedConnection);
    connect(m_schematic, &SchematicView::itemActivated, this, [this](SchematicView::Selection) { editProperties(); });
    connect(m_view, &BoardView::activeLayerChanged, this, [this] {
        if (!m_refreshing) {
            refreshLayers();
        }
    });

    m_session.onChange = [this] { sessionChanged(); };
    FarModels::serve();
    connect(&FarModels::instance(), &FarModels::arrived, this, [this] {
        if (m_session.modelsArrived() > 0) m_session.notify();   // else it was for a preview
    });
    connect(&FarModels::instance(), &FarModels::failed, this, [this](const QString& reason) { statusBar()->showMessage(reason, 10000); });

    // AI agents reach the open board through this.
    serveAgents(Settings::load().mcpEnabled);
    // The user's own parts, made in the library editor.
    m_session.loadOwnLibrary(LibraryEditor::ownLibraryPath().toStdString());
    sessionChanged();

    // The libraries. Thousands of parts take a moment to read, so the window is shown first.
    QTimer::singleShot(0, this, [this] { readLibraries(); });
}

// The mouse and the shortcuts as the settings say.
MainWindow::~MainWindow() {
    // A reading of the libraries still going: it touches nothing of the window, but is let finish.
    for (QThread* thread : m_libraryThreads) {
        thread->wait();
        delete thread;
    }
    // The copy for recovery goes with the window (see Recovery).
}

// F finishes the track being drawn, as in KiCad and Allegro, whichever command has that key otherwise.
bool MainWindow::finishesOnF(const char* name) {
    if (onSchematic() || onLibrary()) return false;
    const QAction* action = findChild<QAction*>(QStringLiteral("cmd:") + QString::fromLatin1(name));
    return action && action->shortcuts().contains(QKeySequence(Qt::Key_F)) && activeView()->completeRoute();
}

void MainWindow::applySettings() {
    const Settings settings = Settings::load();
    if (settings.autosaveMinutes > 0) {
        m_autosave->start(settings.autosaveMinutes * 60'000);
    } else {
        m_autosave->stop();
        boardInFile();   // no copies: an old one would only be offered by mistake
    }
    m_view->setNavigation(settings);
    if (m_view3dWindow) m_view3dWindow->setNavigation(settings);
    m_schematic->setWheel(settings.wheelStep, settings.invertWheel, settings.zoomToCursor);
    for (QAction* action : findChildren<QAction*>()) {
        if (!action->objectName().startsWith(QStringLiteral("cmd:"))) continue;
        const auto found = settings.shortcuts.find(action->objectName().mid(4));
        if (found != settings.shortcuts.end()) {
            action->setShortcut(found->second);
        } else {
            action->setShortcuts(action->property("defaultShortcuts").value<QList<QKeySequence>>());
        }
    }
}

void MainWindow::editSettings(int chapter) {
    std::vector<SettingsDialog::Command> commands;
    for (QAction* action : findChildren<QAction*>()) {
        if (!action->objectName().startsWith(QStringLiteral("cmd:"))) continue;
        const QList<QKeySequence> usual = action->property("defaultShortcuts").value<QList<QKeySequence>>();
        QString text = action->text();
        text.remove(QStringLiteral("..."));
        commands.push_back({action->objectName().mid(4), text, usual.isEmpty() ? QKeySequence() : usual.first()});
    }
    const Settings before = Settings::load();
    SettingsDialog dialog(before, commands, this);
    dialog.showChapter(chapter);
    // Another look shows at once; Cancel puts the old one back.
    const auto look = [this](const QString& scheme, const QString& colours, const QString& font, const QString& changes) {
        Theme::apply(*qApp, scheme);
        Appearance::apply(colours, font, changes);
        m_schematic->refresh();
        m_view->boardChanged();
        refreshLayers(true);
    };
    connect(&dialog, &SettingsDialog::appearanceChosen, this, look);
    if (dialog.exec() == QDialog::Accepted) {
        const Settings chosen = dialog.settings();
        chosen.save();
        applySettings();
        look(chosen.scheme, chosen.drawingColours, chosen.drawingFont, chosen.drawingChanges);
        if (chosen.language != before.language) {
            QMessageBox::information(this, tr("Language"), tr("The language changes when ctrlEDA is started again."));
        }
    } else {
        look(before.scheme, before.drawingColours, before.drawingFont, before.drawingChanges);
    }
}

void MainWindow::editLineWidths() {
    Settings settings = Settings::load();
    LineWidthsDialog dialog(Appearance::style(), io::drawingStyle(settings.drawingColours.toStdString()), this);
    const auto look = [&](const QString& changes) {
        Appearance::apply(settings.drawingColours, settings.drawingFont, changes);
        m_schematic->refresh();
    };
    connect(&dialog, &LineWidthsDialog::changed, this, look);
    if (dialog.exec() == QDialog::Accepted) {
        settings.drawingChanges = dialog.changes();
        settings.save();
    }
    look(settings.drawingChanges);
}

void MainWindow::setUnits(const QString& units) {
    m_units = units == QLatin1String("mil") || units == QLatin1String("in") ? units : QStringLiteral("mm");
    QSettings().setValue(QStringLiteral("units"), m_units);
    LengthBox::setUnits(m_units);
    m_view->update();   // the size of the board is written on it
    if (m_library) m_library->unitsChanged();  // its tables show lengths in the chosen units
    if (auto* menu = findChild<QMenu*>(QStringLiteral("unitsMenu"))) {
        for (QAction* action : menu->actions()) action->setChecked(action->data().toString() == m_units);
    }
    for (QPushButton* button : m_unitButtons) button->setChecked(button->objectName() == QStringLiteral("unit:") + m_units);
}

QString MainWindow::positionText(double xMm, double yMm) const {
    if (m_units == QLatin1String("mil")) {
        return QStringLiteral("X %1  Y %2 mil").arg(xMm / 0.0254, 0, 'f', 1).arg(yMm / 0.0254, 0, 'f', 1);
    }
    if (m_units == QLatin1String("in")) {
        return QStringLiteral("X %1  Y %2 in").arg(xMm / 25.4, 0, 'f', 4).arg(yMm / 25.4, 0, 'f', 4);
    }
    return QStringLiteral("X %1  Y %2 mm").arg(xMm, 0, 'f', 2).arg(yMm, 0, 'f', 2);
}

void MainWindow::editAppearance() {
    editSettings(2);  // appearance and language are a chapter of the settings
}

// Reads the libraries anew: the folders of the settings, the library packs the user installed, the user's own parts.
void MainWindow::readLibraries() {
    QStringList folders;
    if (qEnvironmentVariableIsSet("CTRLEDA_LIBRARIES")) {
        folders << qEnvironmentVariable("CTRLEDA_LIBRARIES");  // "none" for the tests: no folder of that name
    } else {
        for (const QString& folder : Settings::load().libraryFolders) {
            folders << Settings::libraryFolderPath(folder);
        }
        // Library packs the user installed sit beside the user's own parts.
        if (!qEnvironmentVariableIsSet("CTRLEDA_USER_LIBRARY")) {
            folders << QFileInfo(LibraryEditor::ownLibraryPath()).absolutePath();
        }
    }
    folders.removeDuplicates();
    QStringList missing;
    std::vector<std::string> found;
    for (const QString& folder : folders) {
        if (QDir(folder).exists()) {
            found.push_back(folder.toStdString());
        } else if (folder != QStringLiteral("none") && folder != QFileInfo(LibraryEditor::ownLibraryPath()).absolutePath()) {
            // (The user's own folder is made with the first part kept in it: a new user has none, and that is in order.)
            missing << QDir::toNativeSeparators(folder);
        }
    }
    const int reading = ++m_libraryReading;   // a newer reading makes this one's result void
    auto read = std::make_shared<std::vector<std::vector<mcp::Session::LibraryFile>>>();
    if (found.empty()) {
        librariesRead(std::move(*read), missing);
        return;
    }
    // Read beside the window, several files at once: the window can be used meanwhile, and the parts
    // come in together when all are read.
    statusBar()->showMessage(tr("Reading the libraries..."));
    QThread* thread = QThread::create([found, read] {
        for (const std::string& folder : found) read->push_back(mcp::Session::readLibraryFolder(folder));
    });
    m_libraryThreads.push_back(thread);
    connect(thread, &QThread::finished, this, [this, thread, reading, read, missing] {
        m_libraryThreads.removeAll(thread);
        thread->deleteLater();
        if (reading == m_libraryReading) librariesRead(std::move(*read), missing);
    });
    thread->start();
}

void MainWindow::librariesRead(std::vector<std::vector<mcp::Session::LibraryFile>>&& read, const QStringList& missing) {
    m_session.resetLibraries();
    for (std::vector<mcp::Session::LibraryFile>& folder : read) m_session.addLibraries(std::move(folder));
    m_session.loadOwnLibrary(LibraryEditor::ownLibraryPath().toStdString());  // last: the user's parts win over bundled ones
    const auto withModels = [this] {
        return std::count_if(m_session.board.footprints.begin(), m_session.board.footprints.end(), [](const core::Footprint& f) { return f.model != nullptr; });
    };
    const auto before = withModels();
    m_session.resolveModels();
    m_library->refreshList();
    // Parts of a board opened meanwhile that got their 3D models now: drawn again.
    if (withModels() != before) {
        m_view->boardChanged();
        if (m_view3dWindow && m_view3dWindow->isVisible()) m_view3dWindow->boardChanged();
    }
    statusBar()->showMessage(tr("Libraries: %1 footprints, %2 symbols.").arg(m_session.library.size()).arg(m_session.symbols.size()) +
                                 (missing.isEmpty() || qEnvironmentVariableIsSet("CTRLEDA_USER_LIBRARY") ? QString()
                                      : QStringLiteral(" ") + tr("Not found: %1").arg(missing.join(QStringLiteral(", ")))),
                             8000);
    emit librariesReady();
}

// The folders the libraries are read from, kept in the settings.
void MainWindow::editLibraryFolders() {
    Settings settings = Settings::load();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Library Folders"));
    dialog.resize(620, 380);
    auto* layout = new QVBoxLayout(&dialog);
    auto* note = new QLabel(tr("Every library file (.ctrllib) in these folders and below them is read when the program starts. "
                               "A folder inside the program's own folder is kept as a relative path, so it is found wherever the "
                               "program is installed. Program folder: %1").arg(QDir::toNativeSeparators(QCoreApplication::applicationDirPath())), &dialog);
    note->setWordWrap(true);
    note->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* list = new QListWidget(&dialog);
    list->setObjectName(QStringLiteral("libraryFolders"));
    const auto show = [&] {
        list->clear();
        for (const QString& folder : settings.libraryFolders) {
            const QString path = Settings::libraryFolderPath(folder);
            auto* item = new QListWidgetItem(QDir::isAbsolutePath(folder) ? QDir::toNativeSeparators(folder)
                                                                         : tr("%1   (in the program folder)").arg(QDir::toNativeSeparators(folder)), list);
            item->setToolTip(QDir::toNativeSeparators(path));
            if (!QDir(path).exists()) {
                item->setForeground(QColor(0xd9, 0x8a, 0x00));
                item->setText(item->text() + QStringLiteral("   — ") + tr("not found"));
            }
        }
    };
    show();
    auto* row = new QHBoxLayout;
    auto* add = new QPushButton(tr("Add Folder..."), &dialog);
    auto* remove = new QPushButton(tr("Remove"), &dialog);
    auto* usual = new QPushButton(tr("As Installed"), &dialog);
    row->addWidget(add);
    row->addWidget(remove);
    row->addWidget(usual);
    row->addStretch(1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(note);
    layout->addWidget(list, 1);
    layout->addLayout(row);
    layout->addWidget(buttons);
    connect(add, &QPushButton::clicked, &dialog, [&] {
        const QString folder = QFileDialog::getExistingDirectory(&dialog, tr("Folder with Libraries"), QCoreApplication::applicationDirPath());
        if (!folder.isEmpty()) {
            const QString entry = Settings::libraryFolderEntry(folder);
            if (!settings.libraryFolders.contains(entry)) {
                settings.libraryFolders << entry;
            }
            show();
        }
    });
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        if (list->currentRow() >= 0) {
            settings.libraryFolders.removeAt(list->currentRow());
            show();
        }
    });
    connect(usual, &QPushButton::clicked, &dialog, [&] {
        settings.libraryFolders = Settings{}.libraryFolders;
        show();
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    settings.save();
    readLibraries();
}

void MainWindow::showSchematic() { showPage(m_schematicPage); }

void MainWindow::showBoard() { showPage(m_boardPage); }

void MainWindow::showLibrary(const QString& name) {
    showPage(m_library);
    if (!m_library->letGo()) return;
    if (!m_library->open(name)) {
        m_library->setKind(LibraryEditor::Kind::Symbol);
        m_library->open(name);
    }
}

// ---- actions ------------------------------------------------------------------

McpHttpServer* MainWindow::serveAgents(bool on) {
    delete m_mcp;
    m_mcp = nullptr;
    m_agent->setToolTip({});
    const auto link = [this](const QString& text) { m_agent->setText(QStringLiteral("<a href=\"#agent\">%1</a>").arg(text)); };
    if (!on) {
        link(tr("MCP: off"));
        return nullptr;
    }
    m_mcp = new McpHttpServer(m_session, Settings::agentKey(), this);
    // An agent's edit in the middle of a drag would change what the drag counts by, and Esc would take back the
    // agent's edit instead of the drag. A dialog may hold on to what it was opened for; the agent's own does not.
    m_mcp->setBusy([this] {
        if (const QWidget* dialog = QApplication::activeModalWidget(); dialog && dialog->objectName() != QLatin1String("agentDialog")) return true;
        const QList<BoardView*> boards = findChildren<BoardView*>();
        const QList<SchematicView*> schematics = findChildren<SchematicView*>();
        return std::any_of(boards.begin(), boards.end(), [](const BoardView* view) { return view->busy(); }) ||
               std::any_of(schematics.begin(), schematics.end(), [](const SchematicView* view) { return view->busy(); });
    });
    if (m_mcp->start(static_cast<quint16>(Settings::load().mcpPort))) {
        link(tr("MCP: %1").arg(m_mcp->address()));
        m_agent->setToolTip(tr("Address for AI agents. They work on the board that is open here. Click for the key they need."));
    } else {
        link(tr("MCP: no free port"));
    }
    return m_mcp;
}

void MainWindow::buildActions() {
    // `name` is the English name of the command: shown translated, and what its shortcut is kept under.
    const auto add = [this](QMenu* menu, QToolBar* bar, const QString& icon, const char* name,
                            const QKeySequence& shortcut, auto slot) {
        const QString text = tr(name);
        QAction* action = new QAction(icon.isEmpty() ? QIcon() : Icons::get(icon), text, this);
        action->setObjectName(QStringLiteral("cmd:") + QString::fromUtf8(name));
        action->setProperty("defaultShortcuts", QVariant::fromValue(QList<QKeySequence>{shortcut}));
        action->setShortcut(shortcut);
        // What goes wrong in a command is said, and the program goes on.
        connect(action, &QAction::triggered, this, [slot](bool on) mutable {
            Application::guarded([&] {
                if constexpr (std::is_invocable_v<decltype(slot)&, bool>) slot(on);
                else slot();
            });
        });
        menu->addAction(action);
        if (bar && !icon.isEmpty()) {
            bar->addAction(action);
        }
        return action;
    };

    QToolBar* bar = addToolBar(tr("Main"));
    bar->setObjectName(QStringLiteral("mainBar"));
    bar->setMovable(false);
    // A low bar of icons alone; the name of each is in its tooltip, so the drawing keeps the room.
    bar->setIconSize(QSize(18, 18));
    bar->setToolButtonStyle(Qt::ToolButtonIconOnly);

    QMenu* file = menuBar()->addMenu(tr("File"));
    add(file, nullptr, "home", QT_TR_NOOP("Start Page"), QKeySequence(), [this] { showWelcome(); });
    add(file, bar, "file-plus", QT_TR_NOOP("New"), QKeySequence::New, [this] { newBoard(); });
    add(file, bar, "folder-open", QT_TR_NOOP("Open"), QKeySequence::Open, [this] { open(); });
    add(file, bar, "device-floppy", QT_TR_NOOP("Save"), QKeySequence::Save, [this] { save(); });
    add(file, nullptr, "file-save-as", QT_TR_NOOP("Save As..."), QKeySequence::SaveAs, [this] { saveAs(); });
    {
        QMenu* gitMenu = file->addMenu(Icons::get(QStringLiteral("git-branch")), tr("Git"));
        gitMenu->setObjectName(QStringLiteral("gitMenu"));
        add(gitMenu, nullptr, "git-branch", QT_TR_NOOP("Clone from Git..."), QKeySequence(), [this] { cloneDialog(); });
        add(gitMenu, nullptr, "folder", QT_TR_NOOP("Folder for Downloaded Projects..."), QKeySequence(), [this] {
            const QString chosen = QFileDialog::getExistingDirectory(this, tr("Folder for Downloaded Projects"), projectsFolder());
            if (!chosen.isEmpty()) setProjectsFolder(chosen);
        });
        add(gitMenu, nullptr, "arrow-down", QT_TR_NOOP("Pull"), QKeySequence(), [this] { gitPull(); });
        add(gitMenu, nullptr, "arrow-up", QT_TR_NOOP("Commit and Push..."), QKeySequence(), [this] { commitDialog(); });
        add(gitMenu, nullptr, "refresh", QT_TR_NOOP("Refresh Git Status"), QKeySequence(), [this] { refreshGit(); });
        add(gitMenu, nullptr, "git-branch", QT_TR_NOOP("Branches..."), QKeySequence(), [this] { branchesDialog(); });
        add(gitMenu, nullptr, "", QT_TR_NOOP("History of the Board..."), QKeySequence(), [this] { if (!m_path.isEmpty()) historyDialog(m_path); });
        add(gitMenu, nullptr, "", QT_TR_NOOP("Compare the Board with the Last Commit"), QKeySequence(), [this] { compareDialog(QStringLiteral("HEAD"), tr("The board against the last commit")); });
    }
    // The example projects that come with the program, from the folder beside it.
    {
        QMenu* examples = file->addMenu(tr("Examples"));
        const QDir folder(QCoreApplication::applicationDirPath() + QStringLiteral("/examples"));
        QDirIterator walk(folder.path(), {QStringLiteral("*.ctrlboard")}, QDir::Files, QDirIterator::Subdirectories);
        QStringList found;
        while (walk.hasNext()) {
            found << walk.next();
        }
        found.sort();
        for (const QString& path : found) {
            examples->addAction(folder.relativeFilePath(path).chopped(10), this, [this, path] {
                // An example opens as a new, unsaved board: the program folder is not a place to write to.
                if (confirmDiscard() && openFile(path)) {
                    m_path.clear();
                    m_session.notify();
                }
            });
        }
        examples->setEnabled(!found.isEmpty());
    }
    file->addSeparator();
    // Everything that comes from another program stands in one place, sorted by the program it comes from.
    QMenu* import = file->addMenu(Icons::get(QStringLiteral("import")), tr("Import"));
    import->setObjectName(QStringLiteral("importMenu"));
    QMenu* fromKicad = import->addMenu(QStringLiteral("KiCad"));
    QMenu* fromEagle = import->addMenu(QStringLiteral("EAGLE"));
    QMenu* fromRouter = import->addMenu(tr("External Router (Specctra)"));
    // Library packs are unpacked into this folder; the program reads them at the next start.
    add(file, nullptr, "folder-open", QT_TR_NOOP("My Libraries Folder"), {}, [this] {
        const QString folder = QFileInfo(LibraryEditor::ownLibraryPath()).absolutePath();
        QDir().mkpath(folder);
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
        statusBar()->showMessage(tr("Library packs go into %1; they are read when the program starts.").arg(QDir::toNativeSeparators(folder)), 15000);
    });
    add(file, nullptr, "books", QT_TR_NOOP("Library Packs..."), {}, [this] { libraryPacks(); });
    add(file, nullptr, "folder-open", QT_TR_NOOP("Library Folders..."), {}, [this] { editLibraryFolders(); });
    add(fromKicad, nullptr, "import", QT_TR_NOOP("Import KiCad Footprints..."), {}, [this] { importFootprints(); });
    add(fromKicad, nullptr, "import", QT_TR_NOOP("Import KiCad Symbols..."), {}, [this] { importSymbols(); });
    add(fromKicad, nullptr, "import", QT_TR_NOOP("Import KiCad Netlist..."), {}, [this] { importNetlist(); });
    add(fromKicad, nullptr, "import", QT_TR_NOOP("Import KiCad Project..."), {}, [this] {
        if (!confirmDiscard()) {
            return;
        }
        const QString path = QFileDialog::getOpenFileName(this, tr("Import KiCad Project"), startFolder(),
                                                          tr("KiCad projects (*.kicad_pro *.kicad_sch *.kicad_pcb *.pro *.sch)"));
        if (!path.isEmpty()) {
            importKicadProject(path);
        }
    });
    add(fromEagle, nullptr, "import", QT_TR_NOOP("Import EAGLE Project..."), {}, [this] {
        if (!confirmDiscard()) {
            return;
        }
        const QString path = QFileDialog::getOpenFileName(this, tr("Import EAGLE Project"), startFolder(), tr("EAGLE schematics and boards (*.sch *.brd)"));
        if (!path.isEmpty()) {
            importKicadProject(path);   // the file's ending says whose project it is
        }
    });
    QMenu* fromEasyEda = import->addMenu(QStringLiteral("EasyEDA"));
    add(fromEasyEda, nullptr, "import", QT_TR_NOOP("Import EasyEDA Project..."), {}, [this] {
        if (!confirmDiscard()) {
            return;
        }
        const QString path = QFileDialog::getOpenFileName(this, tr("Import EasyEDA Project"), startFolder(), tr("EasyEDA projects, schematics and boards (*.epro *.epro2 *.json *.zip)"));
        if (!path.isEmpty()) {
            importKicadProject(path);
        }
    });
    QMenu* fromAltium = import->addMenu(QStringLiteral("Altium Designer"));
    add(fromAltium, nullptr, "import", QT_TR_NOOP("Import Altium Project..."), {}, [this] {
        if (!confirmDiscard()) {
            return;
        }
        const QString path = QFileDialog::getOpenFileName(this, tr("Import Altium Project"), startFolder(),
                                                          tr("Altium projects, schematics and boards (*.PrjPcb *.SchDoc *.PcbDoc *.prjpcb *.schdoc *.pcbdoc)"));
        if (!path.isEmpty()) {
            importKicadProject(path);
        }
    });
    file->addSeparator();
    // And everything written for another program or for the maker: the fabrication files first, the rest after.
    QMenu* exportMenu = file->addMenu(Icons::get(QStringLiteral("export")), tr("Export"));
    exportMenu->setObjectName(QStringLiteral("exportMenu"));
    QAction* fabrication = add(exportMenu, nullptr, "file-export", QT_TR_NOOP("Fabrication Files..."), {}, [this] { exportFabrication(); });
    add(exportMenu, nullptr, "sch-table", QT_TR_NOOP("Bill of Materials and Prices..."), {}, [this] {
        BomCostDialog dialog(m_session, this);
        dialog.exec();
    });
    exportMenu->addSeparator();
    add(file, nullptr, "stack-2", QT_TR_NOOP("Gerber Viewer..."), {}, [this] {
        // The files of this board as they would be written now, read back as the maker's machines read them.
        auto* viewer = new GerberViewer(this);
        viewer->setAttribute(Qt::WA_DeleteOnClose);
        if (m_session.board.outline.size() >= 3) {
            const std::string name = m_path.isEmpty() ? (m_session.board.name.empty() ? std::string("board") : m_session.board.name) : QFileInfo(m_path).completeBaseName().toStdString();
            viewer->setFiles(io::fabricationFiles(m_session.board, name));
        }
        viewer->show();
    });
    add(exportMenu, nullptr, "pdf", QT_TR_NOOP("Export PDF..."), {}, [this] { printOrPdf(); });
    add(file, nullptr, "layout-grid", QT_TR_NOOP("Make a Panel..."), {}, [this] {
        mcp::Session shownPanel;   // what the picture shows; it must outlive the picture
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("panel"));
        dialog.setWindowTitle(tr("Make a Panel"));
        auto* row = new QHBoxLayout(&dialog);
        auto* form = new QFormLayout;
        row->addLayout(form);
        auto* side = new QVBoxLayout;
        row->addLayout(side, 1);
        auto* picture = new BoardView(shownPanel, &dialog);
        picture->setObjectName(QStringLiteral("panelPicture"));
        picture->setAttribute(Qt::WA_TransparentForMouseEvents);
        picture->setFocusPolicy(Qt::NoFocus);
        picture->setMinimumSize(420, 340);
        side->addWidget(picture, 1);
        auto* size = new QLabel(&dialog);
        size->setObjectName(QStringLiteral("panelSize"));
        size->setWordWrap(true);
        size->setMinimumHeight(size->fontMetrics().lineSpacing() * 2);
        side->addWidget(size);
        auto* columns = new QSpinBox(&dialog);
        auto* rows = new QSpinBox(&dialog);
        for (QSpinBox* count : {columns, rows}) {
            count->setRange(1, 20);
            count->setValue(2);
        }
        auto* gap = lengthBox(0, 0, 50, 0.5);
        gap->setObjectName(QStringLiteral("gap"));
        auto* rail = lengthBox(5, 0, 50, 0.5);
        auto* parting = new QComboBox(&dialog);
        parting->setObjectName(QStringLiteral("parting"));
        parting->addItems({tr("V-cuts"), tr("Tabs with mouse bites")});
        form->addRow(tr("Boards side by side"), columns);
        form->addRow(tr("Boards above each other"), rows);
        form->addRow(tr("Parted by"), parting);
        auto* gapLabel = new QLabel(tr("Waste strip between the boards"), &dialog);
        form->addRow(gapLabel, gap);
        auto* railLabel = new QLabel(tr("Strip along the bottom and the top"), &dialog);
        form->addRow(railLabel, rail);
        // The tabs: their width and number on an edge, the holes along the board edges.
        auto* tabWidth = lengthBox(5, 1, 20, 0.5);
        tabWidth->setObjectName(QStringLiteral("tabWidth"));
        auto* tabCount = new QSpinBox(&dialog);
        tabCount->setObjectName(QStringLiteral("tabsPerEdge"));
        tabCount->setRange(0, 20);
        tabCount->setSpecialValueText(tr("one for every 60 mm"));
        auto* biteDrill = lengthBox(0.5, 0.2, 1.5, 0.05);
        biteDrill->setObjectName(QStringLiteral("biteDrill"));
        auto* biteSpacing = lengthBox(0.75, 0.25, 3, 0.05);
        biteSpacing->setObjectName(QStringLiteral("biteSpacing"));
        form->addRow(tr("Width of a tab"), tabWidth);
        form->addRow(tr("Tabs on a board edge"), tabCount);
        form->addRow(tr("Holes of the mouse bites"), biteDrill);
        form->addRow(tr("Holes apart, centre to centre"), biteSpacing);
        auto* marks = new QCheckBox(tr("Marks for the cameras in the strips (three fiducials)"), &dialog);
        marks->setObjectName(QStringLiteral("fiducials"));
        auto* holes = new QCheckBox(tr("Tooling holes in the strips, diameter"), &dialog);
        holes->setObjectName(QStringLiteral("toolingHoles"));
        auto* holeSize = lengthBox(3, 1, 10, 0.1);
        holeSize->setObjectName(QStringLiteral("toolingHole"));
        holeSize->setEnabled(false);
        connect(holes, &QCheckBox::toggled, holeSize, &QWidget::setEnabled);
        form->addRow(marks);
        form->addRow(holes, holeSize);
        auto* note = new QLabel(&dialog);
        form->addRow(note);
        const auto showParting = [=](int index) {
            const bool tabs = index == 1;
            for (QWidget* field : std::initializer_list<QWidget*>{tabWidth, tabCount, biteDrill, biteSpacing}) {
                field->setEnabled(tabs);
                form->setRowVisible(field, tabs);   // of no use with V-cuts
            }
            gapLabel->setText(tabs ? tr("Slot milled round each board") : tr("Waste strip between the boards"));
            railLabel->setText(tabs ? tr("Frame round the panel") : tr("Strip along the bottom and the top"));
            // Room for the cutter; back at V-cuts the boards lie side by side again, unless a gap was typed.
            if (tabs && gap->value() < 1) {
                gap->setProperty("before", gap->value());
                gap->setValue(2);
            } else if (!tabs && gap->property("before").isValid()) {
                if (gap->value() == 2) gap->setValue(gap->property("before").toDouble());
                gap->setProperty("before", QVariant());
            }
            note->setText(tabs ? tr("The panel is written to a file of its own and this board stays as it is.\n"
                                    "The boards hang on tabs across the slot; each tab has a row of holes along the board edge,\n"
                                    "moved along it where the holes would come near copper.")
                               : tr("The panel is written to a file of its own and this board stays as it is.\n"
                                    "The boards are parted along V-cuts, drawn on the layer Dwgs.User."));
        };
        connect(parting, &QComboBox::currentIndexChanged, &dialog, showParting);
        showParting(0);
        // V-cuts run straight across the panel: a board of any other shape than a rectangle hangs on tabs.
        {
            const std::vector<core::Point>& outline = m_session.board.outline;
            bool rectangular = outline.size() == 4;
            if (rectangular) {
                core::Coord left = outline[0].x, right = left, low = outline[0].y, high = low;
                for (core::Point p : outline) left = std::min(left, p.x), right = std::max(right, p.x), low = std::min(low, p.y), high = std::max(high, p.y);
                for (core::Point p : outline) rectangular = rectangular && (p.x == left || p.x == right) && (p.y == low || p.y == high);
            }
            if (!rectangular) {
                parting->setCurrentIndex(1);
                if (auto* model = qobject_cast<QStandardItemModel*>(parting->model())) {
                    model->item(0)->setEnabled(false);
                    model->item(0)->setToolTip(tr("V-cuts run straight across the panel; this board is not a rectangle"));
                }
            }
        }
        auto* openIt = new QCheckBox(tr("Open the panel when it is written"), &dialog);
        openIt->setObjectName(QStringLiteral("openPanel"));
        openIt->setToolTip(tr("The files for the maker are written from the panel, so it has to be open for that"));
        openIt->setChecked(true);
        form->addRow(openIt);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        core::PanelOptions options;
        core::Board panel;
        core::PanelResult made;
        const auto make = [&] {
            options.columns = columns->value();
            options.rows = rows->value();
            options.gap = fromMm(gap->value());
            options.rail = fromMm(rail->value());
            options.fiducials = marks->isChecked();
            options.toolingHole = holes->isChecked() ? fromMm(holeSize->value()) : 0;
            options.parting = parting->currentIndex() == 1 ? core::PanelOptions::Parting::Tabs : core::PanelOptions::Parting::VCut;
            options.tabWidth = fromMm(tabWidth->value());
            options.tabsPerEdge = tabCount->value();
            options.biteDrill = fromMm(biteDrill->value());
            options.biteSpacing = fromMm(biteSpacing->value());
            panel = {};
            made = core::makePanel(m_session.board, options, panel);
            buttons->button(QDialogButtonBox::Ok)->setEnabled(made.done);
            size->setText(made.done ? tr("%1 boards, %2 x %3 mm").arg(made.boards).arg(core::toMm(made.width), 0, 'f', 2).arg(core::toMm(made.height), 0, 'f', 2)
                                    : findings::inLanguage(made.reason));
            // What cannot be made keeps the last picture, dimmed, beside the reason.
            picture->setEnabled(made.done);
            if (!made.done) return;
            shownPanel.board = panel;
            shownPanel.notify();
            picture->fit();
        };
        // A moment after the last change: a full board many times over takes longer than a key.
        auto* soon = new QTimer(&dialog);
        soon->setSingleShot(true);
        soon->setInterval(120);
        connect(soon, &QTimer::timeout, &dialog, make);
        for (QSpinBox* box : dialog.findChildren<QSpinBox*>()) connect(box, &QSpinBox::valueChanged, soon, qOverload<>(&QTimer::start));
        for (QDoubleSpinBox* box : dialog.findChildren<QDoubleSpinBox*>()) connect(box, &QDoubleSpinBox::valueChanged, soon, qOverload<>(&QTimer::start));
        for (QCheckBox* box : {marks, holes}) connect(box, &QCheckBox::toggled, soon, qOverload<>(&QTimer::start));
        connect(parting, &QComboBox::currentIndexChanged, soon, qOverload<>(&QTimer::start));
        soon->start();
        dialog.resize(900, 520);
        if (dialog.exec() != QDialog::Accepted) return;
        make();   // with what was typed last
        if (!made.done) {
            QMessageBox::warning(this, tr("Make a Panel"), findings::inLanguage(made.reason));
            return;
        }
        const QString suggested = (m_path.isEmpty() ? QString::fromStdString(m_session.board.name) : QFileInfo(m_path).completeBaseName()) +
                                  QStringLiteral("-panel-%1x%2.ctrlboard").arg(options.columns).arg(options.rows);
        const QString path = QFileDialog::getSaveFileName(this, tr("Make a Panel"), startFolder() + QLatin1Char('/') + suggested, tr("ctrlEDA board (*.ctrlboard)"));
        if (path.isEmpty()) return;
        try {
            io::saveBoard(panel, path.toStdString());
            statusBar()->showMessage(tr("Panel of %1 boards, %2 x %3 mm, written: %4").arg(made.boards).arg(core::toMm(made.width), 0, 'f', 2)
                                         .arg(core::toMm(made.height), 0, 'f', 2).arg(QDir::toNativeSeparators(path)), 12000);
            if (made.tabsOnCopper > 0) {
                QMessageBox::warning(this, tr("Make a Panel"),
                                     tr("On %1 board edges no place along the edge kept the holes of a tab clear of the copper, even with a narrower tab.\n"
                                        "The rule check of the panel names the pads; the copper runs near the edge all along there.").arg(made.tabsOnCopper));
            } else if (made.narrowTabs > 0) {
                statusBar()->showMessage(statusBar()->currentMessage() + QStringLiteral(" — ") +
                                             tr("tabs made narrower to keep their holes clear of the copper: %1").arg(made.narrowTabs), 12000);
            }
            if (openIt->isChecked()) openAny(path);
        } catch (const std::exception& error) {
            QMessageBox::warning(this, tr("Make a Panel"), findings::inLanguage(error.what()));
        }
    });
    add(exportMenu, nullptr, "export", QT_TR_NOOP("Export STEP..."), {}, [this] {
        const QString suggested = m_path.isEmpty() ? QString::fromStdString(m_session.board.name) : QFileInfo(m_path).completeBaseName();
        const QString path = QFileDialog::getSaveFileName(this, tr("Export STEP"), startFolder() + QLatin1Char('/') + suggested + QStringLiteral(".step"), tr("STEP model (*.step *.stp)"));
        if (path.isEmpty()) return;
        try {
            QApplication::setOverrideCursor(Qt::WaitCursor);
            const ctrleda::step::BoardStepResult written = ctrleda::step::writeBoardStep(m_session.board, path.toStdString());
            QApplication::restoreOverrideCursor();
            statusBar()->showMessage(tr("STEP written: the board with %1 holes, %2 components and parts: %3").arg(written.holes).arg(written.parts).arg(QDir::toNativeSeparators(path)), 10000);
        } catch (const std::exception& error) {
            QApplication::restoreOverrideCursor();
            QMessageBox::warning(this, tr("Export STEP"), findings::inLanguage(error.what()));
        }
    });
    // An autorouter of another maker: the design goes out as Specctra DSN, its tracks come back as a session.
    add(exportMenu, nullptr, "export", QT_TR_NOOP("Export for an External Router (DSN)..."), {}, [this] {
        const QString suggested = m_path.isEmpty() ? QString::fromStdString(m_session.board.name) : QFileInfo(m_path).completeBaseName();
        const QString path = QFileDialog::getSaveFileName(this, tr("Export for an External Router"), startFolder() + QLatin1Char('/') + suggested + QStringLiteral(".dsn"), tr("Specctra design (*.dsn)"));
        if (path.isEmpty()) return;
        try {
            io::writeTextFile(path.toStdString(), io::specctraDsn(m_session.board));
            statusBar()->showMessage(tr("Design written: %1. Route it (for example in FreeRouting) and bring the session file back.").arg(QDir::toNativeSeparators(path)), 12000);
        } catch (const std::exception& error) {
            QMessageBox::warning(this, tr("Export for an External Router"), findings::inLanguage(error.what()));
        }
    });
    add(fromRouter, nullptr, "import", QT_TR_NOOP("Import Tracks of an External Router (SES)..."), {}, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Import Tracks of an External Router"), startFolder(), tr("Specctra session (*.ses)"));
        if (path.isEmpty()) return;
        try {
            core::Board changed = m_session.board;
            const io::SessionReport report = io::applySpecctraSession(changed, io::readTextFile(path.toStdString()));
            if (!changed.zones.empty()) core::fillZones(changed);
            m_session.checkpoint();
            m_session.board = changed;
            m_session.notify();
            QString message = tr("%1 tracks and %2 vias taken over. Check the rules (F10).").arg(report.tracks).arg(report.vias);
            if (!report.unknownNets.empty()) message += QLatin1Char(' ') + tr("Nets the board does not have: %1.").arg(report.unknownNets.size());
            statusBar()->showMessage(message, 12000);
        } catch (const std::exception& error) {
            QMessageBox::warning(this, tr("Import Tracks of an External Router"), findings::inLanguage(error.what()));
        }
    });
    add(exportMenu, nullptr, "export", QT_TR_NOOP("Export DXF..."), {}, [this] {
        const QString suggested = m_path.isEmpty() ? QString::fromStdString(m_session.board.name) : QFileInfo(m_path).completeBaseName();
        const QString path = QFileDialog::getSaveFileName(this, tr("Export DXF"), startFolder() + QLatin1Char('/') + suggested + QStringLiteral(".dxf"), tr("DXF drawing (*.dxf)"));
        if (path.isEmpty()) return;
        try {
            io::writeTextFile(path.toStdString(), io::boardDxf(m_session.board));
            statusBar()->showMessage(tr("DXF written (outline, holes, drawings; millimetres): %1").arg(QDir::toNativeSeparators(path)), 8000);
        } catch (const std::exception& error) {
            QMessageBox::warning(this, tr("Export DXF"), findings::inLanguage(error.what()));
        }
    });
    add(import, nullptr, "brd-outline", QT_TR_NOOP("Board Shape from DXF or DWG..."), {}, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Board Shape from DXF or DWG"), startFolder(), tr("CAD drawings (*.dxf *.dwg *.DXF *.DWG)"));
        if (path.isEmpty()) return;
        keepFolder(path);
        importCad(path);
    });
    add(exportMenu, nullptr, "sch-part", QT_TR_NOOP("Pins for the Firmware (board.h)..."), {}, [this] { showPinHeader(this, m_session.board); });
    add(exportMenu, nullptr, "export", QT_TR_NOOP("Export SPICE Netlist..."), {}, [this] {
        const QString suggested = m_path.isEmpty() ? QString::fromStdString(m_session.board.name) : QFileInfo(m_path).completeBaseName();
        const QString path = QFileDialog::getSaveFileName(this, tr("Export SPICE Netlist"), startFolder() + QLatin1Char('/') + suggested + QStringLiteral(".cir"), tr("SPICE netlist (*.cir *.net *.sp)"));
        if (path.isEmpty()) return;
        try {
            io::writeTextFile(path.toStdString(), io::spiceNetlist(m_session.board.schematic, m_session.board.name));
            statusBar()->showMessage(tr("SPICE netlist written: %1").arg(QDir::toNativeSeparators(path)), 8000);
        } catch (const std::exception& error) {
            QMessageBox::warning(this, tr("Export SPICE Netlist"), findings::inLanguage(error.what()));
        }
    });
    add(file, nullptr, "printer", QT_TR_NOOP("Print..."), QKeySequence::Print, [this] { printOrPdf(); });
    file->addSeparator();
    add(file, nullptr, "settings", QT_TR_NOOP("Settings..."), QKeySequence(Qt::CTRL | Qt::Key_Comma), [this] { editSettings(); });
    file->addSeparator();
    add(file, nullptr, "logout", QT_TR_NOOP("Quit"), QKeySequence::Quit, [this] { close(); });
    bar->addSeparator();

    QMenu* edit = menuBar()->addMenu(tr("Edit"));
    m_undo = add(edit, bar, "arrow-back-up", QT_TR_NOOP("Undo"), QKeySequence::Undo, [this] {
        // In the middle of drawing or moving, as in KiCad: the last piece goes back, what is carried is put
        // back, a drag is left alone. Only then the last edit is undone.
        if (onLibrary()) {
            m_library->undo();  // the part being edited has a history of its own
            return;
        }
        if (onSchematic() && m_schematic->undoWhileBusy()) return;
        if (!onSchematic() && !onLibrary()) {
            BoardView* view = activeView();
            if (view->isDragging() || view->stepBack()) return;
        }
        if (m_session.undo()) {
            m_session.notify();
        }
    });
    m_redo = add(edit, bar, "arrow-forward-up", QT_TR_NOOP("Redo"), QKeySequence::Redo, [this] {
        if (onLibrary()) {
            m_library->redo();
            return;
        }
        if (onSchematic() && m_schematic->busy()) return;
        if (!onSchematic() && !onLibrary() && (activeView()->isDragging() || activeView()->isRouting())) return;
        if (m_session.redo()) {
            m_session.notify();
        }
    });
    // Both keys people are used to, on every system: Ctrl+Y as well as Ctrl+Shift+Z.
    {
        QList<QKeySequence> keys = {QKeySequence(QKeySequence::Redo)};
        for (const QKeySequence& key : {QKeySequence(Qt::CTRL | Qt::Key_Y), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)}) {
            if (!keys.contains(key)) keys << key;
        }
        m_redo->setShortcuts(keys);
        m_redo->setProperty("defaultShortcuts", QVariant::fromValue(keys));
    }
    edit->addSeparator();
    // The same keys work on the board and in the schematic.
    add(edit, nullptr, "search", QT_TR_NOOP("Find..."), QKeySequence::Find, [this] {
        // In the schematic texts are looked for and replaced, on the board a part is looked for.
        if (onSchematic()) findInSchematic();
        else findOnBoard();
    });
    add(edit, nullptr, "brd-properties", QT_TR_NOOP("Properties..."), QKeySequence(Qt::Key_E), [this] { editProperties(); });
    add(edit, nullptr, "rotate-360", QT_TR_NOOP("Rotate"), QKeySequence(Qt::Key_R), [this] {
        if (onLibrary()) m_library->turnSelected(LibraryEditor::Turn::Left);
        else onSchematic() ? m_schematic->rotateSelected() : activeView()->rotateSelected();
    });
    add(edit, nullptr, "flip-vertical", QT_TR_NOOP("Flip / Mirror"), QKeySequence(Qt::Key_F), [this] {
        if (onLibrary()) {
            m_library->turnSelected(LibraryEditor::Turn::MirrorHorizontal);
        } else {
            if (finishesOnF("Flip / Mirror")) return;
            if (!onSchematic() && activeView()->changeBundleSpacing(1)) return;
            onSchematic() ? m_schematic->mirrorSelected() : activeView()->flipSelected();
        }
    });
    // Cut, copy, paste and duplicate on the board as in the schematic (KiCad has them in both editors). In a
    // text field the keys stay the field's own.
    add(edit, nullptr, "", QT_TR_NOOP("Cut"), QKeySequence::Cut, [this] {
        if (onLibrary()) return;
        if (onSchematic()) {
            m_schematic->copySelected();
            m_schematic->deleteSelected();
        } else {
            activeView()->cutSelected();
        }
    });
    add(edit, nullptr, "", QT_TR_NOOP("Copy"), QKeySequence::Copy, [this] {
        if (onLibrary()) return;
        if (onSchematic()) m_schematic->copySelected();
        else activeView()->copySelected();
    });
    add(edit, nullptr, "", QT_TR_NOOP("Paste"), QKeySequence::Paste, [this] {
        if (onLibrary()) return;
        if (onSchematic()) m_schematic->paste();
        else activeView()->paste();
    });
    add(edit, nullptr, "", QT_TR_NOOP("Duplicate"), QKeySequence(Qt::CTRL | Qt::Key_D), [this] {
        if (onLibrary()) {
            m_library->duplicateSelected();
            return;
        }
        if (onSchematic()) m_schematic->duplicateSelected();
        else activeView()->duplicateSelected();
    });
    add(edit, nullptr, "trash", QT_TR_NOOP("Delete"), QKeySequence::Delete, [this] {
        if (onLibrary()) {
            m_library->deleteSelected();
        } else {
            onSchematic() ? m_schematic->deleteSelected() : activeView()->deleteSelected();
        }
    });
    add(edit, nullptr, "", QT_TR_NOOP("Select All"), QKeySequence::SelectAll, [this] {
        if (auto* table = qobject_cast<QAbstractItemView*>(QApplication::focusWidget())) {
            table->selectAll();  // in a table of the library editor: its cells
            return;
        }
        if (onLibrary()) {
            m_library->canvas()->selectAll();
            return;
        }
        if (onSchematic()) m_schematic->selectAll();
        else activeView()->selectAll();
    });
    add(edit, nullptr, "", QT_TR_NOOP("Zoom to Selection"), {}, [this] {
        if (onLibrary()) return;
        if (onSchematic() ? m_schematic->zoomToSelection() : activeView()->zoomToSelection()) return;
        statusBar()->showMessage(tr("Nothing is selected."), 8000);
    });
    add(edit, nullptr, "", QT_TR_NOOP("Select Connection"), QKeySequence(Qt::CTRL | Qt::Key_4), [this] {
        if (onSchematic()) m_schematic->selectConnection();
        else if (!onLibrary()) activeView()->selectConnection();
    });
    {
        // As KiCad's Highlight Cross-probed Nets.
        QAction* nets = add(edit, nullptr, "", QT_TR_NOOP("Show the Net in the Schematic and on the Board"), {}, [] {});
        nets->setObjectName(QStringLiteral("probeNets"));
        nets->setCheckable(true);
        nets->setChecked(QSettings().value(QStringLiteral("probe/nets"), true).toBool());
        connect(nets, &QAction::toggled, this, [this](bool on) {
            QSettings().setValue(QStringLiteral("probe/nets"), on);
            if (on) return;
            m_schematic->clearShownNet();
            if (m_probedNet > 0 && m_view->highlightedNet() == m_probedNet) m_view->setHighlightedNet(0);
            m_probedNet = 0;
        });
    }
    // As KiCad's Selection Filter: what a click or a frame on the board may take.
    QMenu* filter = edit->addMenu(tr("Selection Filter"));
    filter->setObjectName(QStringLiteral("selectionFilter"));
    for (const auto& [name, kind] : std::initializer_list<std::pair<const char*, BoardView::Selection::Kind>>{
             {QT_TR_NOOP("Footprints"), BoardView::Selection::Kind::Footprint}, {QT_TR_NOOP("Tracks"), BoardView::Selection::Kind::Track},
             {QT_TR_NOOP("Vias"), BoardView::Selection::Kind::Via}, {QT_TR_NOOP("Drawings and Texts"), BoardView::Selection::Kind::Drawing},
             {QT_TR_NOOP("Keepout Areas"), BoardView::Selection::Kind::Keepout}, {QT_TR_NOOP("Rule Areas"), BoardView::Selection::Kind::RuleArea},
             {QT_TR_NOOP("Cutouts"), BoardView::Selection::Kind::Cutout}, {QT_TR_NOOP("Outline of the Board"), BoardView::Selection::Kind::Outline}, {QT_TR_NOOP("Copper Pours"), BoardView::Selection::Kind::Zone}}) {
        QAction* toggle = filter->addAction(tr(name));
        toggle->setObjectName(QStringLiteral("filter:") + QLatin1String(name));
        toggle->setCheckable(true);
        toggle->setChecked(true);
        connect(toggle, &QAction::toggled, this, [this, kind = kind](bool on) {
            m_view->setPickable(kind, on);
            statusBar()->showMessage(on ? QString() : tr("The selection filter leaves something out."), 6000);
        });
    }
    m_pageActions.emplace_back(filter->menuAction(), OnBoard);
    // As KiCad's Move Exactly: what is selected moves by a distance typed in.
    add(edit, nullptr, "", QT_TR_NOOP("Move Exactly..."), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M), [this] {
        if (onLibrary()) return;
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("moveExactly"));
        dialog.setWindowTitle(tr("Move Exactly"));
        auto* form = new QFormLayout(&dialog);
        const auto field = [&](const char* name) {
            auto* box = new QDoubleSpinBox(&dialog);
            box->setObjectName(QString::fromLatin1(name));
            box->setRange(-2000, 2000);
            box->setDecimals(3);
            box->setSuffix(QStringLiteral(" mm"));
            return box;
        };
        QDoubleSpinBox* right = field("right");
        QDoubleSpinBox* up = field("up");
        form->addRow(tr("To the right"), right);
        form->addRow(tr("Up"), up);
        if (onSchematic()) form->addRow(new QLabel(tr("In the schematic the distance is rounded to the grid."), &dialog));
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        const core::Point step{fromMm(right->value()), fromMm(up->value())};
        const bool moved = onSchematic() ? m_schematic->moveSelectedBy(step) : activeView()->moveSelectedBy(step);
        if (!moved) statusBar()->showMessage(tr("Nothing selected that can move."), 8000);
    });
    // As KiCad's Position Relative To: the selected part goes to a place given from the grid origin (or the corner
    // of the board), what goes with it keeping its distances.
    add(edit, nullptr, "", QT_TR_NOOP("Position Relative to the Grid Origin..."), {}, [this] {
        if (onLibrary() || onSchematic()) return;
        const BoardView::Selection picked = m_view->selection();
        core::Point now;
        const core::Board& board = m_session.board;
        if (picked.kind == BoardView::Selection::Kind::Footprint && picked.index < static_cast<int>(board.footprints.size())) {
            now = board.footprints[static_cast<std::size_t>(picked.index)].position;
        } else if (picked.kind == BoardView::Selection::Kind::Via && picked.index < static_cast<int>(board.vias.size())) {
            now = board.vias[static_cast<std::size_t>(picked.index)].position;
        } else {
            statusBar()->showMessage(tr("Select a part or a via first."), 8000);
            return;
        }
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("positionRelative"));
        dialog.setWindowTitle(tr("Position Relative to the Grid Origin"));
        auto* form = new QFormLayout(&dialog);
        const auto field = [&](const char* name, double value) {
            auto* box = new QDoubleSpinBox(&dialog);
            box->setObjectName(QString::fromLatin1(name));
            box->setRange(-2000, 2000);
            box->setDecimals(3);
            box->setSuffix(QStringLiteral(" mm"));
            box->setValue(value);
            return box;
        };
        const core::Point origin = board.gridOrigin;
        QDoubleSpinBox* x = field("x", toMm(now.x - origin.x));
        QDoubleSpinBox* y = field("y", toMm(now.y - origin.y));
        form->addRow(tr("To the right of the origin"), x);
        form->addRow(tr("Above the origin"), y);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        const core::Point to{origin.x + fromMm(x->value()), origin.y + fromMm(y->value())};
        if (!m_view->moveSelectedBy({to.x - now.x, to.y - now.y})) statusBar()->showMessage(tr("Nothing selected that can move."), 8000);
    });
    // As KiCad's Move Corner To: the corner of the selected outline, area or drawing nearest the cursor, to a
    // place typed in from the grid origin.
    add(edit, nullptr, "", QT_TR_NOOP("Move Corner To..."), {}, [this] {
        if (onLibrary() || onSchematic()) return;
        core::Point now;
        if (!m_view->nearestCorner(now)) {
            statusBar()->showMessage(tr("Select an outline, an area or a drawing with corners first."), 8000);
            return;
        }
        const core::Point origin = m_session.board.gridOrigin;
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("moveCornerTo"));
        dialog.setWindowTitle(tr("Move Corner To"));
        auto* form = new QFormLayout(&dialog);
        const auto field = [&](const char* name, double value) {
            auto* box = new QDoubleSpinBox(&dialog);
            box->setObjectName(QString::fromLatin1(name));
            box->setRange(-2000, 2000);
            box->setDecimals(3);
            box->setSuffix(QStringLiteral(" mm"));
            box->setValue(value);
            return box;
        };
        QDoubleSpinBox* x = field("x", toMm(now.x - origin.x));
        QDoubleSpinBox* y = field("y", toMm(now.y - origin.y));
        form->addRow(tr("To the right of the origin"), x);
        form->addRow(tr("Above the origin"), y);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        m_view->moveCornerTo({fromMm(x->value()), fromMm(y->value())});
    });
    // As KiCad's Get and Move Footprint: a footprint chosen by its reference comes to the cursor.
    add(edit, nullptr, "", QT_TR_NOOP("Get and Move Footprint..."), {}, [this] {
        if (onLibrary() || onSchematic()) return;
        QStringList references;
        for (const core::Footprint& footprint : m_session.board.footprints) references << QString::fromStdString(footprint.reference);
        if (references.isEmpty()) return;
        bool ok = false;
        const QString chosen = QInputDialog::getItem(this, tr("Get and Move Footprint"), tr("Reference"), references, 0, true, &ok);
        if (!ok) return;
        const int index = static_cast<int>(references.indexOf(chosen.trimmed()));
        if (index < 0 || !activeView()->getAndMove(index)) {
            statusBar()->showMessage(tr("No footprint %1 that can move.").arg(chosen), 8000);
            return;
        }
        activeView()->setFocus();
    });
    edit->addSeparator();
    // Putting footprints on the board in order. Several are selected with Shift or with a frame.
    {
        using ctrleda::core::Align;
        const auto onBoard = [this] { return !onLibrary() && !onSchematic(); };
        QMenu* align = edit->addMenu(tr("Align"));
        // The same as icons in the bar at the top, as a drawing program has them: edges, middles, spread evenly.
        QToolBar* mainBar = findChild<QToolBar*>(QStringLiteral("mainBar"));
        m_pageActions.emplace_back(mainBar->addSeparator(), OnBoard);
        struct Edge {
            const char* name;
            const char* icon;
            Align edge;
        };
        const Edge edges[] = {{QT_TR_NOOP("Left Edges"), "layout-align-left", Align::Left}, {QT_TR_NOOP("Middles in a Column"), "layout-align-center", Align::CentreX},
                              {QT_TR_NOOP("Right Edges"), "layout-align-right", Align::Right}, {QT_TR_NOOP("Top Edges"), "layout-align-top", Align::Top},
                              {QT_TR_NOOP("Middles in a Row"), "layout-align-middle", Align::CentreY}, {QT_TR_NOOP("Bottom Edges"), "layout-align-bottom", Align::Bottom}};
        for (const Edge& edge : edges) {
            QAction* action = align->addAction(Icons::get(QString::fromLatin1(edge.icon)), tr(edge.name), this, [this, onBoard, which = edge.edge] {
                if (onBoard()) {
                    activeView()->alignSelected(which);
                }
            });
            action->setObjectName(QStringLiteral("cmd:Align ") + QLatin1String(edge.name));
            action->setToolTip(tr("Align: %1").arg(tr(edge.name)));
            mainBar->addAction(action);
            m_pageActions.emplace_back(action, OnBoard);
        }
        QMenu* spread = edit->addMenu(tr("Distribute"));
        QAction* across = spread->addAction(Icons::get(QStringLiteral("layout-distribute-horizontal")), tr("Evenly Left to Right"), this,
                                            [this, onBoard] { if (onBoard()) activeView()->distributeSelected(true); });
        QAction* down = spread->addAction(Icons::get(QStringLiteral("layout-distribute-vertical")), tr("Evenly Top to Bottom"), this,
                                          [this, onBoard] { if (onBoard()) activeView()->distributeSelected(false); });
        across->setObjectName(QStringLiteral("cmd:Distribute Evenly Left to Right"));
        down->setObjectName(QStringLiteral("cmd:Distribute Evenly Top to Bottom"));
        for (QAction* action : {across, down}) {
            action->setToolTip(tr("Distribute: %1").arg(action->text()));
            mainBar->addAction(action);
            m_pageActions.emplace_back(action, OnBoard);
        }
        add(edit, nullptr, "lock", QT_TR_NOOP("Lock / Unlock"), QKeySequence(Qt::Key_L), [this, onBoard] {
            if (onBoard()) {
                activeView()->toggleLockSelected();
            }
        });
        add(edit, nullptr, "group", QT_TR_NOOP("Group"), QKeySequence(Qt::CTRL | Qt::Key_G), [this, onBoard] {
            // The selected footprints become one group: picking one picks them all.
            const std::vector<int> chosen = activeView()->selectedFootprints();
            if (!onBoard() || chosen.size() < 2) {
                statusBar()->showMessage(tr("Select two or more footprints first (Shift adds, or draw a frame)."), 5000);
                return;
            }
            // Footprints that are in groups already: those groups go into the new one as they are (a group in a group).
            std::set<int> tops;
            bool loose = false;
            const int open = activeView()->enteredGroup();
            for (int index : chosen) {
                const int top = m_session.board.groupWithin(m_session.board.footprints[static_cast<std::size_t>(index)].group, open);
                if (top == 0) loose = true;
                else tops.insert(top);
            }
            if (!loose && tops.size() == 1) {
                statusBar()->showMessage(tr("These footprints are one group already."), 5000);
                return;
            }
            m_session.checkpoint();
            const int group = m_session.board.groupAround(chosen, open);
            // The tracks and vias between them join: the group is moved with its routing.
            const int copper = m_session.board.groupCopper(group);
            m_session.notify();
            statusBar()->showMessage(copper > 0 ? tr("%1 footprints are a group now, with %2 tracks and vias between them.").arg(chosen.size()).arg(copper)
                                                : tr("%1 footprints are a group now.").arg(chosen.size()), 5000);
        });
        add(edit, nullptr, "ungroup", QT_TR_NOOP("Ungroup"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_G), [this, onBoard] {
            if (!onBoard()) return;
            core::Board& board = m_session.board;
            const std::vector<int> chosen = activeView()->selectedFootprints();
            const BoardView::Selection picked = activeView()->selection();
            const int drawingGroup = picked.kind == BoardView::Selection::Kind::Drawing && picked.index < static_cast<int>(board.drawings.size())
                                         ? board.drawings[static_cast<std::size_t>(picked.index)].group : 0;
            // A group with groups in it: only its outermost level goes; the groups inside stay groups.
            {
                std::set<int> nested;
                for (int index : chosen) {
                    const int top = board.groupWithin(board.footprints[static_cast<std::size_t>(index)].group, activeView()->enteredGroup());
                    if (std::any_of(board.groupParents.begin(), board.groupParents.end(), [&](const auto& link) { return link.second == top; })) nested.insert(top);
                }
                if (!nested.empty()) {
                    m_session.checkpoint();
                    for (int top : nested) board.ungroupLevel(top);
                    m_session.notify();
                    statusBar()->showMessage(tr("The outer group is gone; the groups inside it stay."), 5000);
                    return;
                }
            }
            // A selected track leaves its group with its route, a selected via alone.
            if (chosen.empty() && picked.kind == BoardView::Selection::Kind::Track && picked.index >= 0 && picked.index < static_cast<int>(board.tracks.size())) {
                if (board.tracks[static_cast<std::size_t>(picked.index)].group == 0) return;
                m_session.checkpoint();
                const core::Board::Route route = board.routeOf(static_cast<std::size_t>(picked.index));
                const int left = board.setCopperGroup(route.tracks, route.vias, 0);
                m_session.notify();
                statusBar()->showMessage(tr("%1 tracks and vias are out of the group.").arg(left), 5000);
                return;
            }
            if (chosen.empty() && picked.kind == BoardView::Selection::Kind::Via && picked.index >= 0 && picked.index < static_cast<int>(board.vias.size())) {
                if (board.vias[static_cast<std::size_t>(picked.index)].group == 0) return;
                m_session.checkpoint();
                board.vias[static_cast<std::size_t>(picked.index)].group = 0;
                m_session.notify();
                statusBar()->showMessage(tr("%1 tracks and vias are out of the group.").arg(1), 5000);
                return;
            }
            // A selected keepout or area with rules leaves its group alone.
            if (chosen.empty() && (picked.kind == BoardView::Selection::Kind::Keepout || picked.kind == BoardView::Selection::Kind::RuleArea) && picked.index >= 0) {
                const bool keepout = picked.kind == BoardView::Selection::Kind::Keepout;
                if (picked.index >= static_cast<int>(keepout ? board.keepouts.size() : board.ruleAreas.size())) return;
                int& group = keepout ? board.keepouts[static_cast<std::size_t>(picked.index)].group : board.ruleAreas[static_cast<std::size_t>(picked.index)].group;
                if (group == 0) return;
                m_session.checkpoint();
                (keepout ? board.keepouts[static_cast<std::size_t>(picked.index)].group : board.ruleAreas[static_cast<std::size_t>(picked.index)].group) = 0;
                m_session.notify();
                statusBar()->showMessage(tr("The area is out of the group."), 5000);
                return;
            }
            const bool any = drawingGroup != 0 || std::any_of(chosen.begin(), chosen.end(), [&](int index) { return board.footprints[static_cast<std::size_t>(index)].group != 0; });
            if (!any) return;
            m_session.checkpoint();
            std::set<int> left;
            for (int index : chosen) left.insert(board.footprints[static_cast<std::size_t>(index)].group);
            // Out of its group into the group around it, if there is one.
            const auto around = [&](int group) {
                const auto parent = board.groupParents.find(group);
                return parent == board.groupParents.end() ? 0 : parent->second;
            };
            for (int index : chosen) board.footprints[static_cast<std::size_t>(index)].group = around(board.footprints[static_cast<std::size_t>(index)].group);
            // A group that has no footprint left lets its tracks and vias go too (into the group around it).
            for (int was : left) {
                if (was != 0 && std::none_of(board.footprints.begin(), board.footprints.end(), [&](const core::Footprint& f) { return f.group == was; }) &&
                    std::none_of(board.groupParents.begin(), board.groupParents.end(), [&](const auto& link) { return link.second == was; })) {
                    board.ungroupLevel(was);
                }
            }
            if (activeView()->enteredGroup() != 0 && std::none_of(board.footprints.begin(), board.footprints.end(), [&](const core::Footprint& f) {
                    return board.inGroup(f.group, activeView()->enteredGroup());
                })) {
                activeView()->leaveGroup();
            }
            if (drawingGroup != 0) {
                for (core::FootprintGraphic& drawing : board.drawings) {
                    if (drawing.group == drawingGroup) drawing.group = 0;
                }
            }
            m_session.notify();
        });
        add(edit, nullptr, "group-enter", QT_TR_NOOP("Enter Group"), {}, [this, onBoard] {
            // As KiCad: what lies inside the group of the selected footprint can be picked on its own.
            if (!onBoard()) return;
            if (!activeView()->enterGroup()) {
                statusBar()->showMessage(tr("Select a footprint of a group first."), 5000);
                return;
            }
            statusBar()->showMessage(tr("In the group: a click picks what is inside it. Esc or a double-click beside it goes out."), 8000);
        });
        add(edit, nullptr, "group-leave", QT_TR_NOOP("Leave Group"), {}, [this, onBoard] {
            if (onBoard() && activeView()->leaveGroup() && activeView()->enteredGroup() == 0) statusBar()->showMessage(tr("Out of the group."), 4000);
        });
        add(edit, nullptr, "group-add", QT_TR_NOOP("Add to a Group..."), {}, [this, onBoard] {
            if (onBoard()) addCopperToGroup();
        });
        add(edit, nullptr, "brd-array", QT_TR_NOOP("Create Array..."), {}, [this, onBoard] {
            if (!onBoard() || m_view->selection().kind != BoardView::Selection::Kind::Footprint) {
                statusBar()->showMessage(tr("Select one footprint on the board first."), 5000);
                return;
            }
            QDialog dialog(this);
            dialog.setWindowTitle(tr("Create Array"));
            auto* form = new QFormLayout(&dialog);
            auto* columns = new QSpinBox(&dialog);
            auto* rows = new QSpinBox(&dialog);
            columns->setRange(1, 100);
            rows->setRange(1, 100);
            columns->setValue(2);
            auto* dx = new LengthBox(&dialog);
            auto* dy = new LengthBox(&dialog);
            for (QDoubleSpinBox* step : {dx, dy}) {
                step->setRange(-500, 500);
            }
            dx->setValue(2.54);
            dy->setValue(-2.54);
            form->addRow(tr("Columns"), columns);
            form->addRow(tr("Rows"), rows);
            form->addRow(tr("Step along X"), dx);
            form->addRow(tr("Step along Y"), dy);
            form->addRow(new QLabel(tr("The copies get the next free references and belong to no net."), &dialog));
            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
            connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            form->addRow(buttons);
            if (dialog.exec() == QDialog::Accepted) {
                m_view->arraySelected(columns->value(), rows->value(), dx->value(), dy->value());
            }
        });
    }
    bar->addSeparator();

    QMenu* tools = menuBar()->addMenu(tr("Tools"));
    auto* toolGroup = new QActionGroup(this);
    m_selectTool = add(tools, bar, "pointer", QT_TR_NOOP("Select"), QKeySequence(Qt::Key_S), [this] {
        onSchematic() ? m_schematic->setTool(SchematicView::Tool::Select) : m_view->setTool(BoardView::Tool::Select);
    });
    m_routeTool = add(tools, bar, "brd-track", QT_TR_NOOP("Track / Wire"), {}, [this] {
        // While a track is drawn the key makes it wider, as in KiCad and Allegro.
        if (!onSchematic() && !onLibrary() && m_view->nextWidth(1)) return;
        onSchematic() ? m_schematic->setTool(SchematicView::Tool::Wire) : m_view->setTool(BoardView::Tool::Route);
    });
    m_routeTool->setShortcuts({QKeySequence(Qt::Key_X), QKeySequence(Qt::Key_W)});
    m_routeTool->setProperty("defaultShortcuts", QVariant::fromValue(m_routeTool->shortcuts()));
    m_labelTool = add(tools, nullptr, "sch-label", QT_TR_NOOP("Net Name"), QKeySequence(Qt::Key_L), [this] {
        if (onSchematic()) {
            m_schematic->setTool(SchematicView::Tool::Label);
        }
    });
    QAction* shove = nullptr;
    {
        // KiCad's router pushes what is in its way aside; here too, before it looks for a way around.
        shove = add(tools, nullptr, "", QT_TR_NOOP("Push Other Tracks Aside"), {}, [] {});
        shove->setCheckable(true);
        shove->setChecked(QSettings().value(QStringLiteral("board/shove"), true).toBool());
        m_view->setShoveTracks(shove->isChecked());
        connect(shove, &QAction::toggled, this, [this](bool on) {
            m_view->setShoveTracks(on);
            QSettings().setValue(QStringLiteral("board/shove"), on);
        });
    }
    {
        // As KiCad's arc corner mode (Ctrl+/ while routing): each corner of a track being laid becomes an arc.
        QAction* rounded = add(tools, nullptr, "", QT_TR_NOOP("Round Corners While Routing"), {}, [] {});
        rounded->setObjectName(QStringLiteral("roundWhileRouting"));
        rounded->setCheckable(true);
        rounded->setChecked(QSettings().value(QStringLiteral("board/arcCorners"), false).toBool());
        m_view->setArcCorners(rounded->isChecked());
        connect(rounded, &QAction::toggled, this, [this](bool on) {
            m_view->setArcCorners(on);
            QSettings().setValue(QStringLiteral("board/arcCorners"), on);
        });
        connect(m_view, &BoardView::arcCornersChanged, rounded, [rounded](bool on) {
            const QSignalBlocker quiet(rounded);
            rounded->setChecked(on);
            QSettings().setValue(QStringLiteral("board/arcCorners"), on);
        });
    }
    {
        QAction* walk = add(tools, nullptr, "", QT_TR_NOOP("Route Around Obstacles"), {}, [] {});
        walk->setCheckable(true);
        walk->setChecked(QSettings().value(QStringLiteral("board/walkAround"), true).toBool());
        m_view->setWalkAround(walk->isChecked());
        connect(walk, &QAction::toggled, this, [this](bool on) {
            m_view->setWalkAround(on);
            QSettings().setValue(QStringLiteral("board/walkAround"), on);
        });
        // As Altium's Shift+R: push, then around, then as drawn whatever the rules say, and from the beginning.
        add(tools, nullptr, "", QT_TR_NOOP("Next Way of Dealing with Obstacles"), QKeySequence(Qt::SHIFT | Qt::Key_R), [this, shove, walk] {
            if (onSchematic() || onLibrary()) return;
            const bool pushing = shove->isChecked(), around = walk->isChecked();
            shove->setChecked(!pushing && !around);
            walk->setChecked(pushing || !around);
            statusBar()->showMessage(shove->isChecked() ? tr("Tracks in the way are pushed aside, else the track goes around.")
                                     : walk->isChecked() ? tr("The track goes around what is in its way and pushes nothing.")
                                                         : tr("The track goes as it is drawn, whatever is in its way."), 6000);
            m_view->routingChanged();
        });
        QAction* old = add(tools, nullptr, "", QT_TR_NOOP("Take Off the Old Way When a Net Is Drawn Anew"), {}, [] {});
        old->setCheckable(true);
        old->setChecked(QSettings().value(QStringLiteral("board/removeOldWay"), true).toBool());
        m_view->setRemoveOldWay(old->isChecked());
        connect(old, &QAction::toggled, this, [this](bool on) {
            m_view->setRemoveOldWay(on);
            QSettings().setValue(QStringLiteral("board/removeOldWay"), on);
        });
        QAction* facts = add(tools, nullptr, "", QT_TR_NOOP("Show Length and Width at the Mouse"), {}, [] {});
        facts->setCheckable(true);
        facts->setChecked(QSettings().value(QStringLiteral("board/routeFacts"), true).toBool());
        m_view->setRouteFactsShown(facts->isChecked());
        connect(facts, &QAction::toggled, this, [this](bool on) {
            m_view->setRouteFactsShown(on);
            QSettings().setValue(QStringLiteral("board/routeFacts"), on);
        });
        QAction* calm = add(tools, nullptr, "", QT_TR_NOOP("Fade Texts and Outlines While Routing"), {}, [] {});
        calm->setCheckable(true);
        calm->setChecked(QSettings().value(QStringLiteral("board/calmRouting"), true).toBool());
        m_view->setCalmRouting(calm->isChecked());
        connect(calm, &QAction::toggled, this, [this](bool on) {
            m_view->setCalmRouting(on);
            QSettings().setValue(QStringLiteral("board/calmRouting"), on);
        });
    }
    {
        // Vias and copper layers by keys, as in KiCad (V, +, -, Page Up, Page Down); the keys can be changed in
        // the settings like any other. While a track is drawn a change of layer lays a via.
        QMenu* layers = tools->addMenu(tr("Layers and Vias"));
        const auto onBoard = [this](auto what) {
            return [this, what] {
                if (!onSchematic()) what();
            };
        };
        add(layers, nullptr, "", QT_TR_NOOP("Via While Drawing"), QKeySequence(Qt::Key_V), onBoard([this] { m_view->viaWhileDrawing(false); }));
        add(layers, nullptr, "", QT_TR_NOOP("Via to the Next Layer Only"), QKeySequence(Qt::SHIFT | Qt::Key_V), onBoard([this] { m_view->viaWhileDrawing(true); }));
        add(layers, nullptr, "", QT_TR_NOOP("Next Copper Layer"), QKeySequence(Qt::Key_Plus), onBoard([this] {
            m_view->changeLayer((m_view->activeLayer() + 1) % std::max(1, m_session.board.copperLayers));
        }));
        add(layers, nullptr, "", QT_TR_NOOP("Previous Copper Layer"), QKeySequence(Qt::Key_Minus), onBoard([this] {
            const int layers = std::max(1, m_session.board.copperLayers);
            m_view->changeLayer((m_view->activeLayer() + layers - 1) % layers);
        }));
        add(layers, nullptr, "", QT_TR_NOOP("Front Copper"), QKeySequence(Qt::Key_PageUp), onBoard([this] { m_view->changeLayer(0); }));
        add(layers, nullptr, "", QT_TR_NOOP("Back Copper"), QKeySequence(Qt::Key_PageDown), onBoard([this] { m_view->changeLayer(m_session.board.copperLayers - 1); }));
    }
    {
        // What the keys do while something is drawn (Enter, Backspace, / as in KiCad), as commands so their
        // keys can be changed. They act only while the board or the schematic has the keyboard, so
        // Enter and Backspace still work in the fields of the panels.
        QMenu* drawing = tools->addMenu(tr("While Drawing"));
        const auto inView = [this](QAction* action) {
            action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
            m_view->addAction(action);
            m_schematic->addAction(action);
        };
        inView(add(drawing, nullptr, "", QT_TR_NOOP("Finish Drawing"), QKeySequence(Qt::Key_Return), [this] {
            if (onSchematic()) m_schematic->finishDrawing();
            else if (!onLibrary()) m_view->finishDrawing();
        }));
        inView(add(drawing, nullptr, "", QT_TR_NOOP("Take Back the Last Piece"), QKeySequence(Qt::Key_Backspace), [this] {
            if (onSchematic()) m_schematic->stepBack();
            else if (!onLibrary()) m_view->stepBack();
        }));
        inView(add(drawing, nullptr, "", QT_TR_NOOP("Narrower Track"), QKeySequence(Qt::SHIFT | Qt::Key_W), [this] {
            if (!onSchematic() && !onLibrary()) m_view->nextWidth(-1);
        }));
        inView(add(drawing, nullptr, "", QT_TR_NOOP("Switch the Corner of the Wire"), QKeySequence(Qt::Key_Slash), [this] {
            if (onSchematic()) m_schematic->switchCorner();
            else if (!onLibrary()) m_view->switchPosture();
        }));
    }
    for (QAction* action : {m_selectTool, m_routeTool, m_labelTool}) {
        action->setCheckable(true);
        toolGroup->addAction(action);
    }
    m_selectTool->setChecked(true);
    bar->addSeparator();

    // Plugins: programs of the user's that work on the open board over MCP. The menu lists the ones
    // installed each time it opens.
    tools->addSeparator();
    QMenu* pluginMenu = tools->addMenu(tr("Plugins"));
    pluginMenu->setObjectName(QStringLiteral("pluginMenu"));
    const auto openPlugins = [this](const QString& id) {
        PluginsDialog dialog(m_session, plugins::folder(), this);
        if (!id.isEmpty()) {
            const std::vector<plugins::Plugin> all = plugins::installed(plugins::folder());
            for (std::size_t i = 0; i < all.size(); ++i) {
                if (all[i].id == id) dialog.run(static_cast<int>(i));
            }
        }
        dialog.exec();
    };
    connect(pluginMenu, &QMenu::aboutToShow, this, [this, pluginMenu, openPlugins] {
        pluginMenu->clear();
        QAction* manage = pluginMenu->addAction(tr("Plugin Manager..."));
        connect(manage, &QAction::triggered, this, [openPlugins] { openPlugins({}); });
        const std::vector<plugins::Plugin> all = plugins::installed(plugins::folder());
        if (!all.empty()) pluginMenu->addSeparator();
        for (const plugins::Plugin& plugin : all) {
            QAction* run = pluginMenu->addAction(plugin.name);
            run->setToolTip(plugin.description);
            const QString id = plugin.id;
            connect(run, &QAction::triggered, this, [openPlugins, id] { openPlugins(id); });
        }
    });
    // A menu with nothing in it until it opens would not open on some systems.
    pluginMenu->addAction(tr("Plugin Manager..."));
    add(tools, nullptr, "", QT_TR_NOOP("AI Agent (MCP)..."), {}, [this] {
        AgentDialog dialog(m_mcp, [this](bool on) {
            Settings settings = Settings::load();
            settings.mcpEnabled = on;
            settings.save();
            return serveAgents(on);
        }, this);
        dialog.exec();
    });

    QMenu* board = menuBar()->addMenu(tr("Board"));
    add(board, nullptr, "sch-to-brd", QT_TR_NOOP("Update from Schematic"), QKeySequence(Qt::Key_F8), [this] { updateBoardFromSchematic(); });
    add(board, nullptr, "brd-to-sch", QT_TR_NOOP("Update the Schematic from the Board"), {}, [this] { updateSchematicFromBoard(); });
    // Numbering the parts of the schematic; the footprints on the board follow their parts.
    const auto number = [this](core::AnnotateOptions options) {
        m_session.checkpoint();
        const std::map<std::string, std::string> changed = core::annotateSchematic(m_session.board.schematic, options);
        core::renameParts(m_session.board, changed);
        m_session.notify();
        statusBar()->showMessage(tr("%1 parts got a new number.").arg(changed.size()), 8000);
    };
    add(board, nullptr, "", QT_TR_NOOP("Number New Parts"), {}, [number] { number({}); });
    add(board, nullptr, "", QT_TR_NOOP("Number All Parts Again"), {}, [number] {
        core::AnnotateOptions all;
        all.all = true;
        number(all);
    });
    // As KiCad's Annotate dialog: which parts, from which number, by sheet.
    add(board, nullptr, "", QT_TR_NOOP("Number Parts..."), {}, [this, number] {
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("numberParts"));
        dialog.setWindowTitle(tr("Number Parts"));
        auto* form = new QFormLayout(&dialog);
        auto* which = new QComboBox(&dialog);
        which->setObjectName(QStringLiteral("which"));
        which->addItems({tr("Only those not numbered yet (R?)"), tr("All of them anew")});
        auto* scope = new QComboBox(&dialog);
        scope->setObjectName(QStringLiteral("scope"));
        scope->addItems({tr("The whole schematic"), tr("The selected parts only")});
        std::set<const core::SchSymbol*> selected;
        if (onSchematic()) {
            for (const SchematicView::Selection& item : m_schematic->selected()) {
                if (item.kind == SchematicView::Selection::Kind::Symbol) selected.insert(&m_schematic->sheet().symbols[static_cast<std::size_t>(item.index)]);
            }
        }
        if (selected.empty()) scope->setEnabled(false);
        else scope->setCurrentIndex(1);
        auto* first = new QSpinBox(&dialog);
        first->setObjectName(QStringLiteral("first"));
        first->setRange(1, 99999);
        auto* bySheet = new QCheckBox(tr("By sheet: sheet 1 from 101, sheet 2 from 201, ..."), &dialog);
        bySheet->setObjectName(QStringLiteral("bySheet"));
        form->addRow(tr("Parts"), which);
        form->addRow(tr("Where"), scope);
        form->addRow(tr("First number"), first);
        form->addRow(bySheet);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        core::AnnotateOptions options;
        options.all = which->currentIndex() == 1;
        options.start = first->value();
        options.perSheet = bySheet->isChecked();
        if (scope->currentIndex() == 1) options.only = selected;
        number(options);
    });
    add(board, nullptr, "", QT_TR_NOOP("Bus Aliases..."), {}, [this] {
        if (properties::editBusAliases(this, m_session)) {
            statusBar()->showMessage(tr("The schematic has %1 bus aliases.").arg(core::busAliases(m_session.board.schematic).size()), 8000);
        }
    });
    add(board, nullptr, "brd-part", QT_TR_NOOP("Place Part..."), QKeySequence(Qt::Key_A), [this] {
        if (!onLibrary()) {
            onSchematic() ? placeSymbol() : placeFootprint();
        }
    });
    add(board, nullptr, "brd-pair", QT_TR_NOOP("Route a Differential Pair"), {}, [this] {
        showPage(m_boardPage);
        if (m_view->is3d()) m_view->set3d(false);
        m_view->setTool(BoardView::Tool::Pair);
        m_view->setFocus();
    });
    add(board, nullptr, "brd-bundle", QT_TR_NOOP("Route Several Tracks at Once"), QKeySequence(Qt::SHIFT | Qt::Key_X), [this] {
        showPage(m_boardPage);
        if (m_view->is3d()) m_view->set3d(false);
        m_view->setTool(BoardView::Tool::Bundle);
        m_view->setFocus();
    });
    add(board, nullptr, "brd-pair", QT_TR_NOOP("Route Differential Pair Automatically..."), {}, [this] { autorouteDiffPair(); });
    add(board, nullptr, "brd-autoroute", QT_TR_NOOP("Route with an External Router..."), {}, [this] { routeExternally(); });
    add(board, nullptr, "brd-meander", QT_TR_NOOP("Tune Length with the Mouse"), {}, [this] {
        showPage(m_boardPage);
        if (m_view->is3d()) m_view->set3d(false);
        m_view->setTool(BoardView::Tool::Tune);
        m_view->setFocus();
    });
    add(board, nullptr, "brd-via", QT_TR_NOOP("Fan Out Selected Part"), {}, [this] { fanoutSelectedPart(); });
    add(board, nullptr, "brd-track", QT_TR_NOOP("Straighten Tracks"), {}, [this] { straightenTracks(); });
    add(board, nullptr, "brd-track", QT_TR_NOOP("Round Track Corners..."), {}, [this] { roundTrackCorners(); });
    add(board, nullptr, "brd-pour", QT_TR_NOOP("Add Copper Pour..."), {}, [this] { addPour(); });
    add(board, nullptr, "brd-keepout", QT_TR_NOOP("Draw Keepout Area"), {}, [this] {
        showPage(m_boardPage);
        if (m_view->is3d()) m_view->set3d(false);
        m_view->setAreaKind(BoardView::AreaKind::Keepout);
        m_view->setTool(BoardView::Tool::Keepout);
        m_view->setFocus();
    });
    // Drawing with the mouse: the outline of the board, openings in it, lines and shapes on a layer.
    using Kind = BoardView::DrawKind;
    using Target = BoardView::DrawTarget;
    {
        QMenu* shape = board->addMenu(Icons::get(QStringLiteral("brd-outline")), tr("Board Outline"));
        shape->setObjectName(QStringLiteral("outlineMenu"));
        add(shape, nullptr, "sch-rect", QT_TR_NOOP("Rectangular Outline"), {}, [this] { startDrawing(Kind::Rect, Target::Outline); });
        add(shape, nullptr, "sch-circle", QT_TR_NOOP("Round Outline"), {}, [this] { startDrawing(Kind::Circle, Target::Outline); });
        add(shape, nullptr, "sch-polygon", QT_TR_NOOP("Outline of an Own Shape"), {}, [this] { startDrawing(Kind::Polygon, Target::Outline); });
        shape->addSeparator();
        add(shape, nullptr, "brd-outline", QT_TR_NOOP("Size and Shape of the Board..."), {}, [this] { editOutline(-1); });
        shape->addAction(findChild<QAction*>(QStringLiteral("cmd:Board Shape from DXF or DWG...")));
        add(shape, nullptr, "brd-outline", QT_TR_NOOP("Make the Cutout the Outline"), {}, [this] {
            const BoardView::Selection picked = m_view->selection();
            if (onSchematic() || onLibrary() || picked.kind != BoardView::Selection::Kind::Cutout) {
                statusBar()->showMessage(tr("Pick the cutout that is to be the outline of the board first."), 8000);
                return;
            }
            m_session.checkpoint();
            const std::string trouble = core::outlineFromCutout(m_session.board, picked.index);
            if (!m_session.board.zones.empty()) core::fillZones(m_session.board);
            m_view->select({BoardView::Selection::Kind::Outline, 0});
            m_session.notify();
            if (!trouble.empty()) statusBar()->showMessage(findings::inLanguage(trouble), 12000);
        });
        add(shape, nullptr, "brd-outline", QT_TR_NOOP("Outline from the Selected Footprint"), {}, [this] {
            const BoardView::Selection picked = m_view->selection();
            const bool part = !onSchematic() && !onLibrary() && picked.kind == BoardView::Selection::Kind::Footprint;
            if (!part || core::boardOf(m_session.board.footprints[static_cast<std::size_t>(picked.index)]).empty()) {
                statusBar()->showMessage(tr("Pick a footprint that draws the shape of a board on Edge.Cuts first, an enclosure for example."), 8000);
                return;
            }
            m_session.checkpoint();
            std::string trouble;
            core::outlineFromFootprint(m_session.board, picked.index, &trouble);
            if (!m_session.board.zones.empty()) core::fillZones(m_session.board);
            m_session.notify();
            if (!trouble.empty()) statusBar()->showMessage(findings::inLanguage(trouble), 12000);
        });
        QMenu* cut = board->addMenu(Icons::get(QStringLiteral("brd-cutout")), tr("Cutout in the Board"));
        cut->setObjectName(QStringLiteral("cutoutMenu"));
        add(cut, nullptr, "sch-rect", QT_TR_NOOP("Rectangular Cutout"), {}, [this] { startDrawing(Kind::Rect, Target::Cutout); });
        add(cut, nullptr, "sch-circle", QT_TR_NOOP("Round Cutout"), {}, [this] { startDrawing(Kind::Circle, Target::Cutout); });
        add(cut, nullptr, "sch-polygon", QT_TR_NOOP("Cutout of an Own Shape"), {}, [this] { startDrawing(Kind::Polygon, Target::Cutout); });
        QMenu* draw = board->addMenu(Icons::get(QStringLiteral("sch-line")), tr("Draw"));
        draw->setObjectName(QStringLiteral("drawMenu"));
        add(draw, nullptr, "sch-line", QT_TR_NOOP("Draw a Line"), {}, [this] { startDrawing(Kind::Line, Target::Layer); });
        add(draw, nullptr, "sch-rect", QT_TR_NOOP("Draw a Rectangle"), {}, [this] { startDrawing(Kind::Rect, Target::Layer); });
        add(draw, nullptr, "sch-circle", QT_TR_NOOP("Draw a Circle"), {}, [this] { startDrawing(Kind::Circle, Target::Layer); });
        add(draw, nullptr, "sch-arc", QT_TR_NOOP("Draw an Arc"), {}, [this] { startDrawing(Kind::Arc, Target::Layer); });
        add(draw, nullptr, "sch-polygon", QT_TR_NOOP("Draw a Polygon"), {}, [this] { startDrawing(Kind::Polygon, Target::Layer); });
        add(draw, nullptr, "ruler-measure", QT_TR_NOOP("Draw a Dimension"), {}, [this] { startDrawing(Kind::Dimension, Target::Layer); });
    }
    add(board, nullptr, "sch-image", QT_TR_NOOP("Logo from a Picture..."), {}, [this] {
        showPage(m_boardPage);
        if (m_view->is3d()) m_view->set3d(false);
        LogoDialog dialog(m_session, this);
        if (dialog.exec() != QDialog::Accepted) return;
        m_view->setTool(BoardView::Tool::Select);
        m_view->select({BoardView::Selection::Kind::Drawing, dialog.placed()});
        m_view->setFocus();
        statusBar()->showMessage(tr("The logo is on the board, one group: drag it where it belongs."), 10000);
    });
    add(board, nullptr, "brd-hole", QT_TR_NOOP("Screw Holes..."), {}, [this] {
        showPage(m_boardPage);
        if (m_view->is3d()) m_view->set3d(false);
        std::vector<int> atMouse;
        if (shapes::addScrewHoles(this, m_session, atMouse) && !atMouse.empty()) m_view->pickUpAtCursor(atMouse);
        m_view->setFocus();
    });
    add(board, nullptr, "brd-edge", QT_TR_NOOP("Edge Connector (PCI Express)..."), {}, [this] {
        showPage(m_boardPage);
        if (m_view->is3d()) m_view->set3d(false);
        const QString reference = shapes::addEdgeConnector(this, m_session);
        if (reference.isEmpty()) return;
        m_view->select({BoardView::Selection::Kind::Footprint, m_session.board.findFootprint(reference.toStdString())});
        m_view->fit();
        statusBar()->showMessage(tr("%1 is on the edge of the board, its tab is part of the outline.").arg(reference), 10000);
    });
    add(board, nullptr, "brd-to-edge", QT_TR_NOOP("Move to the Board Edge..."), {}, [this] {
        const std::vector<int> parts = m_view->selection().kind == BoardView::Selection::Kind::Footprint ? m_view->selectedFootprints() : std::vector<int>{};
        if (parts.empty()) {
            statusBar()->showMessage(tr("Select a connector first, then move it to the edge."), 8000);
            return;
        }
        if (shapes::moveToEdge(this, m_session, parts) == 0) statusBar()->showMessage(tr("Nothing moved: the part is locked or the board has no outline."), 8000);
    });
    add(board, nullptr, "brd-pour", QT_TR_NOOP("Draw a Copper Pour"), {}, [this] {
        showPage(m_boardPage);
        if (m_view->is3d()) m_view->set3d(false);
        m_view->setAreaKind(BoardView::AreaKind::Pour);
        m_view->setTool(BoardView::Tool::Keepout);
        m_view->setFocus();
    });
    add(board, nullptr, "brd-pour", QT_TR_NOOP("Copper Pours..."), {}, [this] { listPours(); });
    add(board, nullptr, "brd-rule-area", QT_TR_NOOP("Draw an Area with Its Own Rules"), {}, [this] {
        showPage(m_boardPage);
        if (m_view->is3d()) m_view->set3d(false);
        m_view->setAreaKind(BoardView::AreaKind::RuleArea);
        m_view->setTool(BoardView::Tool::Keepout);
        m_view->setFocus();
    });
    add(board, nullptr, "", QT_TR_NOOP("Add Keepout Area..."), {}, [this] { addKeepout(); });
    add(board, nullptr, "sch-text", QT_TR_NOOP("Add Text or Drawing..."), {}, [this] { startDrawing(BoardView::DrawKind::Text, BoardView::DrawTarget::Layer); });
    add(board, nullptr, "sch-line", QT_TR_NOOP("Draw on a Layer..."), {}, [this] {
        // What to draw and on which layer; then it is drawn with the mouse.
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("drawOnLayer"));
        dialog.setWindowTitle(tr("Draw on a Layer"));
        auto* form = new QFormLayout(&dialog);
        auto* kind = new QComboBox(&dialog);
        kind->setObjectName(QStringLiteral("kind"));
        kind->addItems({tr("Line"), tr("Frame"), tr("Circle"), tr("Dimension"), tr("Arc"), tr("Polygon")});
        auto* layer = new QComboBox(&dialog);
        layer->setObjectName(QStringLiteral("layer"));
        for (const BoardView::DrawRow& row : BoardView::drawRows()) layer->addItem(QString::fromStdString(core::drawLayerName(row.layer, row.back)));
        layer->setCurrentIndex(std::max(0, layer->findText(QStringLiteral("Dwgs.User"))));
        auto* lineWidth = lengthBox(QSettings().value(QStringLiteral("board/drawWidth"), 0.15).toDouble(), 0.01, 20);
        lineWidth->setObjectName(QStringLiteral("lineWidth"));
        form->addRow(tr("What"), kind);
        form->addRow(tr("Layer"), layer);
        form->addRow(tr("Line width"), lineWidth);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        QSettings().setValue(QStringLiteral("board/drawWidth"), lineWidth->value());
        core::DrawLayer drawLayer = core::DrawLayer::Drawings;
        bool back = false;
        core::parseDrawLayer(layer->currentText().toStdString(), drawLayer, back);
        showPage(m_boardPage);
        if (m_view->is3d()) m_view->set3d(false);
        m_view->setTool(BoardView::Tool::Select);
        m_view->setDrawing(static_cast<BoardView::DrawKind>(kind->currentIndex()), drawLayer, back, fromMm(lineWidth->value()));
        m_view->setTool(BoardView::Tool::Draw);
        m_view->setFocus();
    });
    add(board, nullptr, "ruler-measure", QT_TR_NOOP("Add Dimension on a Layer..."), {}, [this] {
        // Between two points given by their place; drawn on the chosen layer as lines and a number.
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("dimension2d"));
        dialog.setWindowTitle(tr("Add Dimension on a Layer"));
        auto* form = new QFormLayout(&dialog);
        auto* layer = new QComboBox(&dialog);
        layer->setObjectName(QStringLiteral("layer"));
        for (const BoardView::DrawRow& row : BoardView::drawRows()) layer->addItem(QString::fromStdString(core::drawLayerName(row.layer, row.back)));
        layer->setCurrentIndex(std::max(0, layer->findText(QStringLiteral("Dwgs.User"))));
        QDoubleSpinBox* values[5];
        const char* names[5] = {"x1", "y1", "x2", "y2", "offset"};
        const QString labels[5] = {tr("X of the first point"), tr("Y of the first point"), tr("X of the second point"), tr("Y of the second point"), tr("Distance of the dimension line")};
        double left = 0, right = 10, low = 0;
        if (!m_session.board.outline.empty()) {
            left = right = toMm(m_session.board.outline.front().x);
            low = toMm(m_session.board.outline.front().y);
            for (core::Point p : m_session.board.outline) left = std::min(left, toMm(p.x)), right = std::max(right, toMm(p.x)), low = std::min(low, toMm(p.y));
        }
        const double start[5] = {left, low, right, low, -3};  // the width of the board, under it
        form->addRow(tr("Layer"), layer);
        for (int i = 0; i < 5; ++i) {
            values[i] = new LengthBox(&dialog);
            values[i]->setObjectName(QString::fromLatin1(names[i]));
            values[i]->setRange(-1000, 1000);
            values[i]->setValue(start[i]);
            form->addRow(labels[i], values[i]);
        }
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        core::DrawLayer drawLayer = core::DrawLayer::Drawings;
        bool back = false;
        core::parseDrawLayer(layer->currentText().toStdString(), drawLayer, back);
        // The dimension is one thing: moved and deleted whole; its ends hold on to what they lie on.
        core::Board tried = m_session.board;
        if (core::addLayerDimension(tried, {fromMm(values[0]->value()), fromMm(values[1]->value())},
                                    {fromMm(values[2]->value()), fromMm(values[3]->value())}, fromMm(values[4]->value()), drawLayer, back) == 0) {
            return;
        }
        m_session.checkpoint();
        m_session.board = std::move(tried);
        m_session.notify();
    });
    add(board, nullptr, "", QT_TR_NOOP("Remove Keepout Areas"), {}, [this] {
        if (m_session.board.keepouts.empty()) {
            return;
        }
        m_session.checkpoint();
        m_session.board.keepouts.clear();
        if (!m_session.board.zones.empty()) {
            core::fillZones(m_session.board);
        }
        m_session.notify();
    });
    add(board, nullptr, "brd-meander", QT_TR_NOOP("Tune Length of the Selected Track..."), {}, [this] { tuneSelectedTrack(); });
    add(board, nullptr, "brd-meander", QT_TR_NOOP("Match Lengths of Nets..."), {}, [this] {
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("matchLengths"));
        dialog.setWindowTitle(tr("Match Lengths of Nets"));
        auto* form = new QFormLayout(&dialog);
        auto* names = new QLineEdit(&dialog);
        names->setObjectName(QStringLiteral("nets"));
        names->setPlaceholderText(tr("for example D0, D1, D2 or DATA*"));
        const int lit = m_view->highlightedNet();
        if (lit > 0 && lit < static_cast<int>(m_session.board.nets.size())) names->setText(QString::fromStdString(m_session.board.nets[static_cast<std::size_t>(lit)].name));
        auto* tolerance = lengthBox(0.1, 0, 50);
        auto* amplitude = lengthBox(1.5, 0.2, 50);
        auto* cut = new QComboBox(&dialog);
        cut->setObjectName(QStringLiteral("corners"));
        cut->addItems({tr("Right-angled"), tr("Cut at 45°"), tr("Rounded")});
        cut->setCurrentIndex(static_cast<int>(BoardView::meanderCorners()));
        // The length all are brought to; nothing: that of the longest of them.
        auto* target = lengthBox(0, 0, 5000);
        target->setObjectName(QStringLiteral("target"));
        target->setSpecialValueText(tr("the longest of them"));
        // Groups kept with the board: one is picked to tune it again, or the nets typed are kept under a name.
        auto* groups = new QComboBox(&dialog);
        groups->setObjectName(QStringLiteral("group"));
        groups->addItem(tr("(not kept)"));
        for (const core::Board::LengthGroup& group : m_session.board.lengthGroups) groups->addItem(QString::fromStdString(group.name));
        auto* keepAs = new QLineEdit(&dialog);
        keepAs->setObjectName(QStringLiteral("keepAs"));
        keepAs->setPlaceholderText(tr("a name keeps the group with the board; the rule check then watches it"));
        auto* removeGroup = new QPushButton(tr("Remove the Group"), &dialog);
        removeGroup->setObjectName(QStringLiteral("removeGroup"));
        removeGroup->setEnabled(false);
        bool removed = false;
        connect(groups, &QComboBox::currentIndexChanged, &dialog, [&, this](int index) {
            removeGroup->setEnabled(index > 0);
            if (index <= 0 || index > static_cast<int>(m_session.board.lengthGroups.size())) return;
            const core::Board::LengthGroup& group = m_session.board.lengthGroups[static_cast<std::size_t>(index - 1)];
            QStringList patterns;
            for (const std::string& net : group.nets) patterns << QString::fromStdString(net);
            names->setText(patterns.join(QStringLiteral(", ")));
            tolerance->setValue(toMm(group.tolerance));
            target->setValue(toMm(group.target));
            keepAs->setText(QString::fromStdString(group.name));
        });
        connect(removeGroup, &QPushButton::clicked, &dialog, [&] {
            removed = true;
            dialog.accept();
        });
        form->addRow(tr("Length group"), groups);
        form->addRow(tr("Nets"), names);
        form->addRow(tr("Keep as the group"), keepAs);
        form->addRow(removeGroup);
        form->addRow(tr("Length to bring them to"), target);
        form->addRow(tr("Left alone when this near"), tolerance);
        form->addRow(tr("Greatest height of a bump"), amplitude);
        form->addRow(tr("Corners of the meander"), cut);
        form->addRow(new QLabel(tr("Every net shorter than the longest of them gets a meander\non its longest straight track that has room."), &dialog));
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        if (removed) {
            const int index = m_session.board.findLengthGroup(groups->currentText().toStdString());
            if (index >= 0) {
                m_session.checkpoint();
                m_session.board.lengthGroups.erase(m_session.board.lengthGroups.begin() + index);
                m_session.notify();
                statusBar()->showMessage(tr("The length group %1 is removed; its tracks stay as they are.").arg(groups->currentText()), 8000);
            }
            return;
        }
        std::vector<int> nets;
        const QStringList patterns = names->text().split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
        for (std::size_t net = 1; net < m_session.board.nets.size(); ++net) {
            for (const QString& pattern : patterns) {
                if (core::matchesPattern(m_session.board.nets[net].name, pattern.toStdString())) {
                    nets.push_back(static_cast<int>(net));
                    break;
                }
            }
        }
        if (nets.size() < 2 && (nets.empty() || target->value() <= 0)) {  // one net is enough when the length is given
            statusBar()->showMessage(tr("Name two nets at least."), 6000);
            return;
        }
        core::Board changed = m_session.board;
        // Kept under a name: the nets as they were typed (a pattern takes in nets that come later) and the tolerance.
        const std::string keptAs = keepAs->text().trimmed().toStdString();
        const core::Coord wanted = fromMm(target->value());
        if (!keptAs.empty()) {
            core::Board::LengthGroup group;
            group.name = keptAs;
            for (const QString& pattern : patterns) group.nets.push_back(pattern.toStdString());
            group.tolerance = fromMm(tolerance->value());
            group.target = wanted;
            const int index = changed.findLengthGroup(keptAs);
            if (index >= 0) {
                changed.lengthGroups[static_cast<std::size_t>(index)] = group;
            } else {
                changed.lengthGroups.push_back(group);
            }
        }
        BoardView::setMeanderCorners(static_cast<route::Corners>(cut->currentIndex()));
        const route::MatchResult matched = route::matchLengths(changed, nets, fromMm(tolerance->value()), wanted, fromMm(amplitude->value()), static_cast<route::Corners>(cut->currentIndex()));
        if (matched.tuned > 0 || !keptAs.empty()) {
            m_session.checkpoint();
            m_session.board = changed;
            m_session.notify();
        }
        QString message = tr("Length %1 mm: %2 nets folded, %3 could not be.").arg(matched.targetMm, 0, 'f', 2).arg(matched.tuned).arg(matched.failed);
        for (const route::MatchResult::Net& net : matched.nets) {
            if (!net.done) message += QStringLiteral(" %1: %2.").arg(QString::fromStdString(m_session.board.nets[static_cast<std::size_t>(net.net)].name), findings::inLanguage(net.reason));
        }
        statusBar()->showMessage(message, 15000);
    });
    add(board, nullptr, "versions", QT_TR_NOOP("Assembly Variants..."), {}, [this] { editVariants(); });
    add(board, nullptr, "brd-power", QT_TR_NOOP("Currents and Heat..."), {}, [this] {
        showPage(m_boardPage);
        if (m_view->is3d()) m_view->set3d(false);
        auto* window = findChild<PowerWindow*>(QStringLiteral("powerWindow"));
        if (!window) window = new PowerWindow(m_session, *m_view, this);
        window->boardChanged();
        window->show();
        window->raise();
    });
    add(board, nullptr, "calculator", QT_TR_NOOP("Calculators..."), {}, [this] {
        if (auto* open = findChild<QDialog*>(QStringLiteral("calculators"))) {
            open->raise();
            open->activateWindow();
            return;
        }
        namespace calc = ctrleda::core::calc;
        auto* dialog = new QDialog(this);
        dialog->setObjectName(QStringLiteral("calculators"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(tr("Calculators"));
        auto* tabs = new QTabWidget(dialog);
        auto* layout = new QVBoxLayout(dialog);
        layout->addWidget(tabs);
        const auto box = [dialog](const char* name, double low, double high, double value, int decimals, const QString& suffix) {
            auto* spin = new QDoubleSpinBox(dialog);
            spin->setObjectName(QString::fromLatin1(name));
            spin->setRange(low, high);
            spin->setDecimals(decimals);
            spin->setSingleStep(decimals >= 3 ? 0.01 : 0.1);
            spin->setValue(value);
            spin->setSuffix(suffix);
            return spin;
        };
        // The copper of the front layer of this board, from its build (35 um unless Board Setup says otherwise).
        const double copper = core::toMm(core::stackupOf(m_session.board).front().thickness) * 1000;

        // How wide a track for a current, by IPC-2221.
        auto* widthPage = new QWidget(dialog);
        auto* widthForm = new QFormLayout(widthPage);
        auto* current = box("current", 0.01, 200, 1, 2, tr(" A"));
        auto* rise = box("rise", 1, 100, 10, 0, tr(" °C"));
        auto* thick = box("copper", 5, 500, copper, 0, tr(" µm"));
        auto* length = box("length", 0, 5000, 50, 1, tr(" mm"));
        auto* widthOut = new QLabel(widthPage);
        widthOut->setObjectName(QStringLiteral("widthResult"));
        widthOut->setTextInteractionFlags(Qt::TextSelectableByMouse);
        widthForm->addRow(tr("Current"), current);
        widthForm->addRow(tr("Rise of temperature"), rise);
        widthForm->addRow(tr("Copper"), thick);
        widthForm->addRow(tr("Length of the track"), length);
        widthForm->addRow(widthOut);
        const auto widths = [=] {
            const double t = thick->value() / 1000;
            const double outer = calc::trackWidth(current->value(), rise->value(), t, true), inner = calc::trackWidth(current->value(), rise->value(), t, false);
            const double ohms = calc::trackResistance(outer, length->value(), t);
            widthOut->setText(tr("On an outer layer: %1 mm\nOn an inner layer: %2 mm\nThe outer track %3 mm long: %4 mΩ, it loses %5 mV")
                                  .arg(outer, 0, 'f', 3).arg(inner, 0, 'f', 3).arg(length->value(), 0, 'f', 1).arg(ohms * 1000, 0, 'f', 1).arg(ohms * current->value() * 1000, 0, 'f', 1));
        };
        for (QDoubleSpinBox* spin : {current, rise, thick, length}) connect(spin, &QDoubleSpinBox::valueChanged, dialog, widths);
        widths();
        tabs->addTab(widthPage, tr("Track Width"));

        // The impedance of a track over a plane or between two.
        auto* zPage = new QWidget(dialog);
        auto* zForm = new QFormLayout(zPage);
        auto* kind = new QComboBox(zPage);
        kind->setObjectName(QStringLiteral("kind"));
        kind->addItems({tr("On an outer layer over a plane (microstrip)"), tr("Between two planes (stripline)"), tr("On an outer layer over a plane, ground poured beside it (coplanar)")});
        auto* w = box("width", 0.01, 50, 0.3, 3, tr(" mm"));
        auto* h = box("height", 0.01, 10, 0.2, 3, tr(" mm"));
        auto* nearer = box("nearer", 0, 10, 0, 3, tr(" mm"));
        nearer->setSpecialValueText(tr("In the middle"));
        auto* t = box("zcopper", 0, 500, copper, 0, tr(" µm"));
        auto* er = box("er", 1, 20, 4.3, 2, QString());
        auto* gap = box("gap", 0.01, 50, 0.2, 3, tr(" mm"));
        auto* ground = box("coplanarGap", 0.01, 50, 0.2, 3, tr(" mm"));
        auto* zOut = new QLabel(zPage);
        zOut->setObjectName(QStringLiteral("impedanceResult"));
        zOut->setTextInteractionFlags(Qt::TextSelectableByMouse);
        // The values of a layer of this board, from its build in Board Setup.
        auto* fromLayer = new QComboBox(zPage);
        fromLayer->setObjectName(QStringLiteral("fromLayer"));
        fromLayer->addItem(tr("Own values"));
        for (int layer = 0; layer < m_session.board.copperLayers; ++layer) fromLayer->addItem(QString::fromStdString(m_session.board.layerName(layer)));
        connect(fromLayer, &QComboBox::currentIndexChanged, dialog, [=, this](int index) {
            if (index < 1) return;
            const core::TrackSurround around = core::trackSurround(m_session.board, index - 1);
            if (around.height <= 0) return;  // a board of one layer has no plane to count against
            if (around.stripline || kind->currentIndex() == 1) kind->setCurrentIndex(around.stripline ? 1 : 0);   // coplanar stays coplanar
            h->setValue(core::toMm(around.height));
            nearer->setValue(around.stripline ? core::toMm(around.nearer) : 0);
            t->setValue(core::toMm(around.copper) * 1000);
            er->setValue(around.epsilon);
        });
        zForm->addRow(tr("Take from the layer of this board"), fromLayer);
        zForm->addRow(tr("Track"), kind);
        zForm->addRow(tr("Width of the track"), w);
        zForm->addRow(tr("Dielectric to the plane (between the planes)"), h);
        zForm->addRow(tr("Between two planes: dielectric to the nearer one"), nearer);
        zForm->addRow(tr("Copper"), t);
        zForm->addRow(tr("Permittivity of the dielectric"), er);
        zForm->addRow(tr("Gap to the ground beside the track"), ground);
        zForm->addRow(tr("Gap of a pair"), gap);
        zForm->addRow(zOut);
        // The other way round: the width for an impedance, with the same dielectric and copper.
        auto* wanted = box("wanted", 1, 500, 50, 1, tr(" Ω"));
        auto* widthFor = new QLabel(zPage);
        widthFor->setObjectName(QStringLiteral("widthForImpedance"));
        widthFor->setTextInteractionFlags(Qt::TextSelectableByMouse);
        zForm->addRow(tr("Width for the impedance"), wanted);
        zForm->addRow(widthFor);
        const auto impedance = [=] {
            const bool strip = kind->currentIndex() == 1;
            const bool coplanar = kind->currentIndex() == 2;
            nearer->setEnabled(strip);
            ground->setEnabled(coplanar);
            // Off the middle only when the nearer plane is said and the farther one is really farther.
            const double farther = h->value() - t->value() / 1000 - nearer->value();
            const bool offMiddle = strip && nearer->value() > 0 && farther > nearer->value();
            const double single = coplanar    ? calc::coplanar(w->value(), ground->value(), h->value(), t->value() / 1000, er->value())
                                  : offMiddle ? calc::asymmetricStripline(w->value(), nearer->value(), farther, t->value() / 1000, er->value())
                                  : strip ? calc::stripline(w->value(), h->value(), t->value() / 1000, er->value())
                                          : calc::microstrip(w->value(), h->value(), t->value() / 1000, er->value());
            const double pair = coplanar ? calc::differentialCoplanar(w->value(), gap->value(), ground->value(), h->value(), t->value() / 1000, er->value())
                                : strip ? calc::differentialStripline(single, gap->value(), h->value()) : calc::differentialMicrostrip(single, gap->value(), h->value());
            zOut->setText(tr("One track: %1 Ω\nA pair with that gap: %2 Ω differential\nAn estimate by the usual formulas; the board maker's own calculation decides.")
                              .arg(single, 0, 'f', 1).arg(pair, 0, 'f', 1));
            // A wider track has less impedance: halve between 0.02 and 20 mm.
            const auto ohmsAt = [&](double width) {
                return coplanar    ? calc::coplanar(width, ground->value(), h->value(), t->value() / 1000, er->value())
                       : offMiddle ? calc::asymmetricStripline(width, nearer->value(), farther, t->value() / 1000, er->value())
                       : strip   ? calc::stripline(width, h->value(), t->value() / 1000, er->value())
                                 : calc::microstrip(width, h->value(), t->value() / 1000, er->value());
            };
            double narrow = 0.02, wide = 20;
            if (ohmsAt(narrow) < wanted->value() || ohmsAt(wide) > wanted->value()) {
                widthFor->setText(tr("No track between 0.02 and 20 mm wide has %1 Ω here.").arg(wanted->value(), 0, 'f', 1));
            } else {
                while (wide - narrow > 0.0005) {
                    const double middle = (narrow + wide) / 2;
                    (ohmsAt(middle) > wanted->value() ? narrow : wide) = middle;
                }
                widthFor->setText(tr("%1 Ω needs a track %2 mm wide.").arg(wanted->value(), 0, 'f', 1).arg((narrow + wide) / 2, 0, 'f', 3));
            }
        };
        for (QDoubleSpinBox* spin : {w, h, nearer, t, er, gap, ground, wanted}) connect(spin, &QDoubleSpinBox::valueChanged, dialog, impedance);
        connect(kind, &QComboBox::currentIndexChanged, dialog, impedance);
        impedance();
        tabs->addTab(zPage, tr("Impedance"));

        // What a via carries: the plated wall of its hole is the conductor.
        auto* viaPage = new QWidget(dialog);
        auto* viaForm = new QFormLayout(viaPage);
        auto* viaDrill = box("viaDrill", 0.05, 10, ctrleda::core::toMm(m_session.board.rules.viaDrill), 3, tr(" mm"));
        auto* plating = box("plating", 5, 200, 25, 0, tr(" µm"));
        auto* viaRise = box("viaRise", 1, 100, 10, 0, tr(" °C"));
        auto* through = box("boardThickness", 0.1, 10, ctrleda::core::toMm(m_session.board.thickness), 2, tr(" mm"));
        auto* viaAmps = box("viaCurrent", 0.01, 500, 1, 2, tr(" A"));
        auto* viaOut = new QLabel(viaPage);
        viaOut->setObjectName(QStringLiteral("viaResult"));
        viaOut->setTextInteractionFlags(Qt::TextSelectableByMouse);
        viaForm->addRow(tr("Drill of the via"), viaDrill);
        viaForm->addRow(tr("Copper plated in the hole"), plating);
        viaForm->addRow(tr("Rise of temperature"), viaRise);
        viaForm->addRow(tr("Thickness of the board"), through);
        viaForm->addRow(tr("Current to carry"), viaAmps);
        viaForm->addRow(viaOut);
        const auto vias = [=] {
            const double one = calc::viaCurrent(viaDrill->value(), plating->value() / 1000, viaRise->value());
            const double ohms = calc::viaResistance(viaDrill->value(), plating->value() / 1000, through->value());
            const int count = one > 0 ? static_cast<int>(std::ceil(viaAmps->value() / one - 1e-9)) : 0;
            viaOut->setText(tr("One via carries %1 A and has %2 mΩ\nFor %3 A: %4 vias side by side\nAn estimate by IPC-2221 for the plated wall alone; pads and planes around cool a via.")
                                .arg(one, 0, 'f', 2).arg(ohms * 1000, 0, 'f', 2).arg(viaAmps->value(), 0, 'f', 2).arg(std::max(1, count)));
        };
        for (QDoubleSpinBox* spin : {viaDrill, plating, viaRise, through, viaAmps}) connect(spin, &QDoubleSpinBox::valueChanged, dialog, vias);
        vias();
        tabs->addTab(viaPage, tr("Via"));
        // The losses of a transistor in a half bridge, from the datasheet values of a part of the schematic.
        // These two are long: they scroll, so that the window fits the screen of a laptop.
        const auto scrolled = [tabs](QWidget* page) {
            auto* scroll = new QScrollArea(tabs);
            scroll->setWidget(page);
            scroll->setWidgetResizable(true);
            scroll->setFrameShape(QFrame::NoFrame);
            scroll->setMinimumWidth(page->minimumSizeHint().width() + 24);
            return scroll;
        };
        tabs->addTab(scrolled(transistorLossPage(m_session.board.schematic, dialog)), tr("Transistor Losses"));
        tabs->addTab(scrolled(inverterLossPage(m_session.board.schematic, dialog)), tr("Inverter Losses (IGBT, IPM)"));
        dialog->resize(760, 620);
        dialog->show();
    });
    add(board, nullptr, "", QT_TR_NOOP("Placement Rotations..."), {}, [this] {
        // By how much the placement files turn the parts of a footprint further: one row per footprint.
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("placementRotations"));
        dialog.setWindowTitle(tr("Placement Rotations"));
        dialog.resize(520, 420);
        auto* outer = new QVBoxLayout(&dialog);
        auto* note = new QLabel(tr("The reel of an assembler holds a part differently than its footprint is drawn. Each row turns every part of a footprint "
                                   "in the placement files; a name may end with * for all footprints that start so (SOT-23*)."), &dialog);
        note->setWordWrap(true);
        outer->addWidget(note);
        // Footprint, degrees, and the move of the part in the frame of the footprint (x right, y up as drawn).
        auto* table = new QTableWidget(0, 4, &dialog);
        table->setObjectName(QStringLiteral("rotations"));
        table->setHorizontalHeaderLabels({tr("Footprint"), tr("Degrees"), tr("Move X (mm)"), tr("Move Y (mm)")});
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        const auto addRow = [table](const QString& name, double degrees, double moveX = 0, double moveY = 0) {
            const int row = table->rowCount();
            table->insertRow(row);
            table->setItem(row, 0, new QTableWidgetItem(name));
            table->setItem(row, 1, new QTableWidgetItem(QString::number(degrees)));
            table->setItem(row, 2, new QTableWidgetItem(QString::number(moveX)));
            table->setItem(row, 3, new QTableWidgetItem(QString::number(moveY)));
        };
        {
            std::set<std::string> names;
            for (const auto& [name, degrees] : m_session.board.placementRotations) names.insert(name);
            for (const auto& [name, offset] : m_session.board.placementOffsets) names.insert(name);
            for (const std::string& name : names) {
                const auto turn = m_session.board.placementRotations.find(name);
                const auto move = m_session.board.placementOffsets.find(name);
                addRow(QString::fromStdString(name), turn != m_session.board.placementRotations.end() ? turn->second : 0,
                       move != m_session.board.placementOffsets.end() ? core::toMm(move->second.x) : 0,
                       move != m_session.board.placementOffsets.end() ? core::toMm(move->second.y) : 0);
            }
        }
        outer->addWidget(table, 1);
        auto* row = new QHBoxLayout;
        auto* more = new QPushButton(tr("Add a Row"), &dialog);
        more->setObjectName(QStringLiteral("add"));
        auto* fewer = new QPushButton(tr("Remove the Row"), &dialog);
        auto* jlcpcb = new QPushButton(tr("JLCPCB's Corrections"), &dialog);
        jlcpcb->setObjectName(QStringLiteral("jlcpcb"));
        jlcpcb->setToolTip(tr("Adds the rows JLCPCB's assembly needs for KiCad's footprints (SOT-23, SOIC, QFN ...); rows already here stay"));
        row->addWidget(more);
        row->addWidget(fewer);
        row->addStretch(1);
        row->addWidget(jlcpcb);
        outer->addLayout(row);
        connect(jlcpcb, &QPushButton::clicked, &dialog, [table, addRow] {
            std::set<QString> there;
            for (int r = 0; r < table->rowCount(); ++r) {
                if (table->item(r, 0)) there.insert(table->item(r, 0)->text().trimmed());
            }
            const std::map<std::string, core::Point> moves = io::jlcpcbPlacementOffsets();
            for (const auto& [name, degrees] : io::jlcpcbPlacementRotations()) {
                if (there.count(QString::fromStdString(name))) continue;
                const auto move = moves.find(name);
                addRow(QString::fromStdString(name), degrees, move != moves.end() ? core::toMm(move->second.x) : 0, move != moves.end() ? core::toMm(move->second.y) : 0);
            }
        });
        connect(more, &QPushButton::clicked, &dialog, [this, addRow] {
            // The footprint of the selected part is offered.
            const BoardView::Selection picked = m_view->selection();
            const bool part = picked.kind == BoardView::Selection::Kind::Footprint && picked.index < static_cast<int>(m_session.board.footprints.size());
            addRow(part ? QString::fromStdString(m_session.board.footprints[static_cast<std::size_t>(picked.index)].name) : QString(), 90);
        });
        connect(fewer, &QPushButton::clicked, &dialog, [table] {
            if (table->currentRow() >= 0) table->removeRow(table->currentRow());
        });
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        outer->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        std::map<std::string, double> rotations;
        std::map<std::string, core::Point> offsets;
        const auto valueAt = [table](int r, int column, bool& fine) {
            fine = table->item(r, column) != nullptr;
            if (!fine) return 0.0;
            const QString text = QString(table->item(r, column)->text()).trimmed().replace(QLatin1Char(','), QLatin1Char('.'));
            if (text.isEmpty()) return 0.0;
            return text.toDouble(&fine);
        };
        for (int r = 0; r < table->rowCount(); ++r) {
            const QString name = table->item(r, 0) ? table->item(r, 0)->text().trimmed() : QString();
            bool fine = false, fineX = false, fineY = false;
            const double degrees = valueAt(r, 1, fine);
            const double moveX = valueAt(r, 2, fineX), moveY = valueAt(r, 3, fineY);
            if (name.isEmpty() || !fine) continue;
            rotations[name.toStdString()] = degrees;
            if (fineX && fineY && (moveX != 0 || moveY != 0)) offsets[name.toStdString()] = {fromMm(moveX), fromMm(moveY)};
        }
        if (rotations != m_session.board.placementRotations || offsets != m_session.board.placementOffsets) {
            m_session.checkpoint();
            m_session.board.placementRotations = rotations;
            m_session.board.placementOffsets = offsets;
            m_session.notify();
        }
    });
    add(board, nullptr, "brd-teardrop", QT_TR_NOOP("Add Teardrops"), {}, [this] {
        m_session.checkpoint();
        const int ends = core::addTeardrops(m_session.board);
        m_session.board.teardrops = true;  // they follow the tracks from now on
        if (!m_session.board.zones.empty()) {
            core::fillZones(m_session.board);
        }
        m_session.notify();
        statusBar()->showMessage(tr("Teardrops at %1 track ends.").arg(ends), 8000);
    });
    add(board, nullptr, "", QT_TR_NOOP("Remove Teardrops"), {}, [this] {
        m_session.checkpoint();
        core::removeTeardrops(m_session.board);
        m_session.board.teardrops = false;
        if (!m_session.board.zones.empty()) {
            core::fillZones(m_session.board);
        }
        m_session.notify();
    });
    add(board, nullptr, "brd-setup", QT_TR_NOOP("Board Setup..."), {}, [this] { editRules(); });
    board->addSeparator();
    add(board, nullptr, "brd-autoplace", QT_TR_NOOP("Place Parts Automatically"), {}, [this] {
        // The parts waiting outside the outline go onto the board, near what they are wired to; with
        // none waiting, the question is whether to place everything anew.
        core::Board& board = m_session.board;
        if (board.outline.size() < 3) {
            statusBar()->showMessage(tr("The board has no outline to place the parts in."), 6000);
            return;
        }
        core::PlaceOptions options;
        const bool waiting = std::any_of(board.footprints.begin(), board.footprints.end(), [&](const core::Footprint& footprint) {
            return !footprint.locked && !core::insidePolygon(core::toVec(footprint.position), board.outline);
        });
        if (!waiting) {
            if (QMessageBox::question(this, tr("Place Parts Automatically"), tr("No parts wait outside the board. Place every unlocked part anew?")) != QMessageBox::Yes) {
                return;
            }
            options.onlyOutside = false;
        }
        options.rotate = QSettings().value(QStringLiteral("board/placeTurns"), false).toBool();
        options.bothSides = QSettings().value(QStringLiteral("board/placeBothSides"), false).toBool();
        core::Board changed = board;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const core::PlaceResult placed = core::autoPlace(changed, options);
        QApplication::restoreOverrideCursor();
        if (placed.placed > 0) {
            m_session.checkpoint();
            m_session.board = changed;
            m_session.notify();
        }
        QString message = tr("%1 parts placed.").arg(placed.placed);
        if (placed.turned > 0 || placed.flipped > 0) message += QLatin1Char(' ') + tr("Turned: %1, put on the other side: %2.").arg(placed.turned).arg(placed.flipped);
        if (placed.placed > 0) message += QLatin1Char(' ') + tr("Connections %1 mm, %2 crossings.").arg(placed.wiresMm, 0, 'f', 0).arg(placed.crossings);
        if (placed.placed > 0 && placed.channel < options.channel) message += QLatin1Char(' ') + tr("The board is tight: %1 mm between parts.").arg(core::toMm(placed.channel), 0, 'f', 2);
        if (!placed.noRoom.empty()) message += QLatin1Char(' ') + tr("No room on the board for %1 parts; they stay where they were.").arg(placed.noRoom.size());
        statusBar()->showMessage(message, 10000);
    });
    // What the automatic placement may do with a part besides moving it.
    for (const auto& [text, key] : {std::pair<const char*, const char*>{QT_TR_NOOP("Automatic Placement May Turn Parts"), "board/placeTurns"},
                                    std::pair<const char*, const char*>{QT_TR_NOOP("Automatic Placement May Use the Other Side"), "board/placeBothSides"}}) {
        QAction* may = add(board, nullptr, "", text, {}, [] {});
        may->setCheckable(true);
        may->setChecked(QSettings().value(QLatin1String(key), false).toBool());
        connect(may, &QAction::toggled, this, [key = QString::fromLatin1(key)](bool on) { QSettings().setValue(key, on); });
    }
    add(board, nullptr, "", QT_TR_NOOP("Move Texts off the Pads"), {}, [this] {
        core::Board changed = m_session.board;
        int stuck = 0;
        const int moved = core::tidySilkTexts(changed, &stuck);
        if (moved > 0) {
            m_session.checkpoint();
            m_session.board = changed;
            m_session.notify();
        }
        statusBar()->showMessage(tr("%1 texts of the silkscreen moved off pads; %2 found no free place near.").arg(moved).arg(stuck), 10000);
    });
    add(board, bar, "brd-autoroute", QT_TR_NOOP("Autoroute"), QKeySequence(Qt::Key_F9), [this] { autoroute(); });
    add(board, nullptr, "brd-unroute", QT_TR_NOOP("Remove All Tracks"), {}, [this] { unrouteAll(); });
    add(board, bar, "brd-drc", QT_TR_NOOP("Check Rules"), QKeySequence(Qt::Key_F10), [this] {
        onSchematic() ? checkSchematic() : checkRules();
    });
    bar->addAction(fabrication);
    // Which assembly variant the schematic, the board and 3D show; there only when the board has variants.
    m_variant = new QComboBox(bar);
    m_variant->setObjectName(QStringLiteral("shownVariant"));
    m_variant->setToolTip(tr("Assembly variant shown in the schematic, on the board and in 3D"));
    m_variant->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_variantAction = bar->addWidget(m_variant);
    m_variantAction->setVisible(false);
    connect(m_variant, &QComboBox::activated, this, [this](int index) {
        const std::string chosen = index <= 0 ? std::string() : m_variant->itemText(index).toStdString();
        if (chosen == m_session.board.shownVariant) return;
        m_session.checkpoint();
        m_session.board.shownVariant = chosen;
        m_session.notify();
    });
    bar->addSeparator();

    QMenu* view = menuBar()->addMenu(tr("View"));
    add(view, bar, "view-fit", QT_TR_NOOP("Fit"), QKeySequence(Qt::Key_Home), [this] {
        if (onLibrary()) {
            m_library->fit();
        } else if (onSchematic()) {
            m_schematic->fit();
        } else {
            if (finishesOnF("Fit")) return;
            activeView()->fit();
        }
    });
    // The board seen from below, as KiCad's Flip Board View: left and right change places, for work on the back.
    {
        QAction* flip = add(view, nullptr, "", QT_TR_NOOP("Flip Board View"), {}, [this] {
            const bool flipped = !m_view->flipped();
            m_view->setFlipped(flipped);
            if (m_view3dWindow) m_view3dWindow->setFlipped(flipped);
        });
        flip->setCheckable(true);
    }
    // One button turns the board into a solid thing and back.
    m_view3d = add(view, bar, "cube", QT_TR_NOOP("3D"), QKeySequence(Qt::ALT | Qt::Key_3), [this] {
        showPage(m_boardPage);
        m_view->set3d(m_view3d->isChecked());
    });
    // As in KiCad, and 3 alone beside 2 for the way back.
    m_view3d->setShortcuts({QKeySequence(Qt::ALT | Qt::Key_3), QKeySequence(Qt::Key_3)});
    m_view3d->setProperty("defaultShortcuts", QVariant::fromValue(m_view3d->shortcuts()));
    m_view3d->setCheckable(true);
    add(view, nullptr, "view-2d", QT_TR_NOOP("2D"), QKeySequence(Qt::Key_2), [this] {
        showPage(m_boardPage);
        m_view->set3d(false);
    });
    {
        QAction* sizes = add(view, nullptr, "ruler-measure", QT_TR_NOOP("Size of the Board at Its Edges"), {}, [this](bool on) {
            QSettings().setValue(QStringLiteral("board/showSize"), on);
            m_view->setShowBoardSize(on);
        });
        sizes->setCheckable(true);
        sizes->setChecked(QSettings().value(QStringLiteral("board/showSize"), true).toBool());
        m_view->setShowBoardSize(sizes->isChecked());
    }
    // The unit of the lengths shown at the cursor.
    {
        m_units = QSettings().value(QStringLiteral("units"), QStringLiteral("mm")).toString();
        LengthBox::setUnits(m_units);
        QMenu* units = view->addMenu(tr("Units"));
        units->setObjectName(QStringLiteral("unitsMenu"));
        auto* choices = new QActionGroup(units);
        const std::pair<const char*, QString> offered[] = {{"mm", tr("Millimetres")}, {"mil", tr("Mils (thousandths of an inch)")}, {"in", tr("Inches")}};
        for (const auto& [id, name] : offered) {
            QAction* action = units->addAction(name);
            action->setCheckable(true);
            action->setData(QString::fromLatin1(id));
            action->setChecked(m_units == QLatin1String(id));
            choices->addAction(action);
            connect(action, &QAction::triggered, this, [this, action] { setUnits(action->data().toString()); });
        }
    }
    // The cursor of the board and the schematic: the pointer alone, or with a cross drawn on the grid.
    {
        QMenu* cursor = view->addMenu(tr("Cursor"));
        cursor->setObjectName(QStringLiteral("cursorMenu"));
        auto* styles = new QActionGroup(cursor);
        const QStringList names = {tr("Pointer Only"), tr("Small Cross"), tr("Cross over the Whole Window")};
        for (int i = 0; i < names.size(); ++i) {
            QAction* action = cursor->addAction(names[i]);
            action->setCheckable(true);
            action->setChecked(static_cast<int>(Appearance::cursor()) == i);
            styles->addAction(action);
            connect(action, &QAction::triggered, this, [this, i] {
                Appearance::setCursor(static_cast<Appearance::Cursor>(i));
                m_view->cursorStyleChanged();
                m_schematic->cursorStyleChanged();
            });
        }
    }
    // The grid of the board: its step, as KiCad offers them, and whether it is drawn.
    {
        QSettings settings;
        m_view->setGrid(settings.value(QStringLiteral("board/grid"), 50'000).toLongLong());
        m_view->setGridVisible(settings.value(QStringLiteral("board/gridVisible"), true).toBool());
        QMenu* grid = view->addMenu(tr("Grid"));
        grid->setObjectName(QStringLiteral("gridMenu"));
        QAction* shown = grid->addAction(tr("Show Grid"));
        shown->setCheckable(true);
        shown->setChecked(m_view->gridVisible());
        connect(shown, &QAction::toggled, this, [this](bool on) {
            m_view->setGridVisible(on);
            QSettings().setValue(QStringLiteral("board/gridVisible"), on);
        });
        grid->addSeparator();
        auto* steps = new QActionGroup(grid);
        // The same steps in the bar at the top, to change while working: an eye that shows the grid and a list.
        QToolBar* mainBar = findChild<QToolBar*>(QStringLiteral("mainBar"));
        auto* gridShown = new QToolButton(mainBar);
        gridShown->setObjectName(QStringLiteral("gridShown"));
        gridShown->setDefaultAction(shown);
        shown->setIcon(Icons::get(QStringLiteral("layout-grid")));
        shown->setToolTip(tr("Show Grid"));
        auto* gridBox = new QComboBox(mainBar);
        gridBox->setObjectName(QStringLiteral("gridBox"));
        gridBox->setToolTip(tr("Grid of the board"));
        gridBox->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        m_pageActions.emplace_back(mainBar->addWidget(gridShown), OnBoard);
        m_pageActions.emplace_back(mainBar->addWidget(gridBox), OnBoard);
        for (core::Coord step : BoardView::grids()) {
            const double mils = toMm(step) / 0.0254;
            const QString name = QStringLiteral("%1 mm  (%2 mil)").arg(toMm(step), 0, 'g', 6).arg(mils, 0, 'g', 4);
            QAction* action = grid->addAction(name);
            action->setCheckable(true);
            action->setChecked(step == m_view->grid());
            action->setData(static_cast<qlonglong>(step));
            steps->addAction(action);
            gridBox->addItem(name, static_cast<qlonglong>(step));
            connect(action, &QAction::triggered, this, [this, step, gridBox] {
                m_view->setGrid(step);
                QSettings().setValue(QStringLiteral("board/grid"), static_cast<qlonglong>(step));
                const QSignalBlocker quiet(gridBox);
                gridBox->setCurrentIndex(gridBox->findData(static_cast<qlonglong>(step)));
                statusBar()->showMessage(tr("Grid %1 mm").arg(toMm(step)), 4000);
            });
        }
        gridBox->setCurrentIndex(std::max(0, gridBox->findData(static_cast<qlonglong>(m_view->grid()))));
        connect(gridBox, &QComboBox::activated, this, [steps](int index) {
            if (index >= 0 && index < steps->actions().size()) steps->actions()[index]->trigger();   // as from the menu
        });
    }
    // As KiCad's Grid Origin: the grid of the board runs through the point under the cursor.
    add(view, nullptr, "focus-centered", QT_TR_NOOP("Grid Origin Here"), {}, [this] { m_view->setGridOriginAtCursor(false); });
    add(view, nullptr, "", QT_TR_NOOP("Grid Origin Back to the Corner"), {}, [this] { m_view->setGridOriginAtCursor(true); });
    view->addSeparator();
    // With the tabs gone: the pages from the menu and by keys.
    add(view, nullptr, "brd-track", QT_TR_NOOP("Go to the Board"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_1), [this] { showBoard(); });
    add(view, nullptr, "sch-sheet", QT_TR_NOOP("Go to the Schematic"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_2), [this] { showSchematic(); });
    add(view, nullptr, "books", QT_TR_NOOP("Go to the Library"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_3), [this] { showPage(m_library); });
    view->addSeparator();
    // For several monitors: the schematic on one, the board on another, the 3D picture on a third.
    add(view, nullptr, "window", QT_TR_NOOP("Schematic in Its Own Window"), {}, [this] { detachPage(m_schematicPage); });
    add(view, nullptr, "window", QT_TR_NOOP("Board in Its Own Window"), {}, [this] { detachPage(m_boardPage); });
    add(view, nullptr, "window", QT_TR_NOOP("Library in Its Own Window"), {}, [this] { detachPage(m_library); });
    add(view, nullptr, "window", QT_TR_NOOP("3D in Its Own Window"), QKeySequence(Qt::SHIFT | Qt::Key_3), [this] { open3dWindow(); });
    add(view, nullptr, "windows", QT_TR_NOOP("All Windows Back into One"), {}, [this] {
        for (QWidget* page : {m_boardPage, static_cast<QWidget*>(m_schematicPage), static_cast<QWidget*>(m_library)}) attachPage(page);
        if (m_view3dWindow) m_view3dWindow->hide();
        m_tabs->setCurrentWidget(m_boardPage);
    });
    view->addSeparator();
    add(view, nullptr, "contrast", QT_TR_NOOP("Appearance..."), {}, [this] { editAppearance(); });

    QMenu* solid = menuBar()->addMenu(tr("3D"));
    add(solid, nullptr, "box", QT_TR_NOOP("Insert Enclosure..."), {}, [this] { insertEnclosure(); });
    add(solid, nullptr, "windows", QT_TR_NOOP("Boards in the Enclosure..."), {}, [this] { enclosureBoards(); });
    add(solid, nullptr, "save", QT_TR_NOOP("Save the Enclosure with Its Connectors..."), {}, [this] { keepEnclosure(); });
    add(solid, nullptr, "cube", QT_TR_NOOP("Insert Model (STEP, STL)..."), {}, [this] { insertStl(); });
    // Two clicks in the 3D view: from what, to what.
    add(solid, bar, "dimensions", QT_TR_NOOP("Dimension"), QKeySequence(Qt::Key_D), [this] {
        showPage(m_boardPage);
        m_view->setTool(BoardView::Tool::Dimension);
        m_view->setFocus();
    });
    add(solid, nullptr, "", QT_TR_NOOP("Dimension by Names..."), {}, [this] { addDimension(); });
    const auto cutOpenings = [this](bool round) {
        // Each part gets its opening in the enclosure it is inside (else the first); the parts are those
        // selected on the board or in 3D.
        core::Board& board = m_session.board;
        int enclosure = -1;
        for (std::size_t i = 0; i < board.parts.size(); ++i) {
            if (board.parts[i].kind == core::MechPart::Kind::Box && board.parts[i].wall > 0) {
                enclosure = static_cast<int>(i);
                break;
            }
        }
        if (enclosure < 0) {
            statusBar()->showMessage(tr("The board has no enclosure. Insert one first (3D > Insert Enclosure)."), 8000);
            return;
        }
        std::vector<int> chosen = m_view->selectedFootprints();
        if (chosen.empty() && m_view->selection().kind == BoardView::Selection::Kind::Footprint) chosen.push_back(m_view->selection().index);
        if (chosen.empty()) {
            statusBar()->showMessage(tr("Select the part the opening is for: a connector, a switch, a display."), 8000);
            return;
        }
        std::vector<std::pair<int, core::MechPart::Opening>> cut;
        QStringList without;
        for (int index : chosen) {
            if (index < 0 || index >= static_cast<int>(board.footprints.size())) continue;
            const core::Footprint& footprint = board.footprints[static_cast<std::size_t>(index)];
            const int into = core::enclosureOf(board, footprint);
            core::MechPart::Opening opening;
            if (core::openingFor(board, board.parts[static_cast<std::size_t>(into)], footprint, core::fromMm(0.3), opening)) {
                if (round) {
                    opening.round = true;
                    opening.width = opening.height = std::max(opening.width, opening.height);
                }
                cut.push_back({into, opening});
            } else {
                without << QString::fromStdString(footprint.reference);
            }
        }
        if (!cut.empty()) {
            m_session.checkpoint();
            for (const auto& [into, opening] : cut) board.parts[static_cast<std::size_t>(into)].openings.push_back(opening);
            m_session.notify();
        }
        QString message = tr("Openings cut: %1.").arg(cut.size());
        if (!without.isEmpty()) message += QLatin1Char(' ') + tr("No 3D model, so no opening: %1.").arg(without.join(QStringLiteral(", ")));
        statusBar()->showMessage(message, 10000);
    };
    add(solid, nullptr, "", QT_TR_NOOP("Opening in the Enclosure for the Selected Part"), {}, [cutOpenings] { cutOpenings(false); });
    add(solid, nullptr, "", QT_TR_NOOP("Round Opening in the Enclosure for the Selected Part"), {}, [cutOpenings] { cutOpenings(true); });
    add(solid, nullptr, "", QT_TR_NOOP("3D Models from the Library"), {}, [this] {
        m_session.checkpoint();
        const int given = m_session.modelsFromLibrary();
        int without = 0;
        for (const core::Footprint& footprint : m_session.board.footprints) {
            without += footprint.model ? 0 : 1;
        }
        const auto coming = std::count_if(m_session.board.footprints.begin(), m_session.board.footprints.end(),
                                          [this](const core::Footprint& part) { return !part.model && m_session.modelComing(part.modelName, part.name); });
        if (given == 0 && coming == 0) {
            m_session.forgetCheckpoint();
        }
        m_session.notify();
        QString message = tr("Models added: %1. Parts still without a model: %2.").arg(given).arg(without);
        if (coming > 0) message += QLatin1Char(' ') + tr("Being fetched for %1 of them.").arg(coming);
        statusBar()->showMessage(message, 10000);
    });
    solid->addSeparator();
    // How it is looked at: the same as in the corner of the 3D view.
    const auto in3d = [this] {
        if (!in3dWindow()) {
            showPage(m_boardPage);
            m_view->set3d(true);
        }
        return activeView();
    };
    QMenu* sides = solid->addMenu(tr("Look"));
    sides->setObjectName(QStringLiteral("view3dSidesMenu"));
    for (const View3dBar::Side& side : View3dBar::sides()) {
        add(sides, nullptr, "", side.name, {}, [in3d, side] {
            BoardView* view = in3d();
            view->setViewAngle(side.yaw, side.pitch);
            view->fit();
        });
    }
    add(solid, nullptr, "section", QT_TR_NOOP("Section"), {}, [in3d] {
        BoardView* view = in3d();
        View3dBar::toggleSection(view, !view->section().on);
    });
    solid->addSeparator();
    add(solid, nullptr, "brd-collide", QT_TR_NOOP("Check Collisions"), QKeySequence(Qt::Key_F11), [this] { checkCollisions(); });
    add(solid, nullptr, "", QT_TR_NOOP("Board Thickness..."), {}, [this] { editThickness(); });

    QMenu* help = menuBar()->addMenu(tr("Help"));
    add(help, nullptr, "info", QT_TR_NOOP("About ctrlEDA"), {}, [this] { about(); });

    // The schematic has a menu of its own, as the board has; the commands both pages share are in both.
    QMenu* schematicMenu = new QMenu(tr("Schematic"), this);
    menuBar()->insertMenu(view->menuAction(), schematicMenu);
    const auto command = [this](const char* name) { return findChild<QAction*>(QStringLiteral("cmd:") + QString::fromUtf8(name)); };
    for (const char* name : {"Update from Schematic", "Update the Schematic from the Board"}) schematicMenu->addAction(command(name));
    schematicMenu->addSeparator();
    add(schematicMenu, nullptr, "sch-frame", QT_TR_NOOP("Sheet and Frame..."), {}, [this] { editSheet(); });
    add(schematicMenu, nullptr, "", QT_TR_NOOP("Line Widths..."), {}, [this] { editLineWidths(); });
    for (const char* name : {"Place Part...", "Number New Parts", "Number All Parts Again", "Number Parts...", "Bus Aliases..."}) schematicMenu->addAction(command(name));
    // As KiCad's Align Items to Grid: what came in off the grid (from another program) gets onto it.
    add(schematicMenu, nullptr, "", QT_TR_NOOP("Align Items to Grid"), {}, [this] {
        m_session.checkpoint();
        const int moved = core::alignToGrid(m_schematic->sheet());
        if (moved == 0) {
            m_session.forgetCheckpoint();
            statusBar()->showMessage(tr("Everything on this sheet is on the grid already."), 8000);
            return;
        }
        m_session.notify();
        statusBar()->showMessage(tr("%1 things were put on the grid.").arg(moved), 8000);
    });
    add(schematicMenu, nullptr, "", QT_TR_NOOP("Break Wire"), {}, [this] {
        m_session.checkpoint();
        if (!core::breakWire(m_schematic->sheet(), m_schematic->cursorPoint())) {
            m_session.forgetCheckpoint();
            statusBar()->showMessage(tr("No wire runs under the cursor to break."), 8000);
            return;
        }
        m_session.notify();
    });
    schematicMenu->addSeparator();
    schematicMenu->addAction(command("Check Rules"));
    add(schematicMenu, nullptr, "", QT_TR_NOOP("Simulate..."), {}, [this] {
        // One window, kept open beside the drawing; it takes the nets anew when shown again.
        auto* window = findChild<SimulationWindow*>(QStringLiteral("simulation"));
        if (!window) window = new SimulationWindow(m_session, this);
        window->refreshNets();
        window->show();
        window->raise();
    });
    add(schematicMenu, nullptr, "", QT_TR_NOOP("SPICE Model from the Library..."), {}, [this] {
        // For the part selected on the sheet, a model the program knows (diode, transistor, MOSFET, op-amp).
        auto* window = findChild<SimulationWindow*>(QStringLiteral("simulation"));
        if (!window) window = new SimulationWindow(m_session, this);
        window->refreshNets();
        QString reference;
        const core::Schematic& sheet = m_schematic->sheet();
        for (const SchematicView::Selection& item : m_schematic->selected()) {
            using Kind = SchematicView::Selection::Kind;
            if ((item.kind == Kind::Symbol || item.kind == Kind::Reference || item.kind == Kind::Value) && item.index >= 0 &&
                item.index < static_cast<int>(sheet.symbols.size())) {
                reference = QString::fromStdString(sheet.symbols[static_cast<std::size_t>(item.index)].reference);
                break;
            }
        }
        window->chooseModel(reference);
    });

    // Which page each command belongs to; one not named here is for every page.
    const int B = OnBoard, S = OnSchematic, both = OnBoard | OnSchematic;
    const auto only = [this](QAction* action, int pages) {
        if (action) m_pageActions.push_back({action, pages});
    };
    // The menus of a page: everything in them is of that page, but for what the two pages share.
    const std::set<QString> shared = {"Update from Schematic", "Update the Schematic from the Board", "Place Part...", "Number New Parts",
                                      "Number All Parts Again", "Number Parts...", "Bus Aliases...", "Check Rules"};
    for (QMenu* menu : {board, solid}) {
        for (QAction* action : menu->actions()) {
            if (action->isSeparator()) continue;
            const QString name = action->objectName().mid(4);
            if (!action->objectName().startsWith(QStringLiteral("cmd:")) || !shared.count(name)) only(action, B);
        }
    }
    only(board->menuAction(), B);
    only(solid->menuAction(), B);
    only(schematicMenu->menuAction(), S);
    for (const char* name : {"Update from Schematic", "Update the Schematic from the Board", "Place Part...", "Number New Parts",
                             "Number All Parts Again", "Number Parts...", "Check Rules"}) {
        only(command(name), both);
    }
    only(command("Bus Aliases..."), S);
    // The menu of the board in groups by what is being done: in one list it was taller than the screen. What a later
    // command forgets to name here is still there, at the end.
    {
        std::vector<QAction*> rest;
        for (QAction* action : board->actions()) {
            if (!action->isSeparator()) rest.push_back(action);
            board->removeAction(action);
        }
        const auto take = [&](QMenu* into, QAction* action) {
            if (!action) return;
            into->addAction(action);
            rest.erase(std::remove(rest.begin(), rest.end(), action), rest.end());
        };
        const auto fill = [&](QMenu* into, std::initializer_list<const char*> names) {
            for (const char* name : names) {
                if (*name) take(into, command(name));
                else into->addSeparator();
            }
        };
        const auto group = [&](const char* icon, const QString& name, const char* objectName, std::initializer_list<const char*> names) {
            QMenu* menu = board->addMenu(Icons::get(QString::fromLatin1(icon)), name);
            menu->setObjectName(QString::fromLatin1(objectName));
            fill(menu, names);
        };
        fill(board, {"Update from Schematic", "Update the Schematic from the Board", ""});
        fill(board, {"Place Part..."});
        group("brd-part", tr("Parts"), "partsMenu",
              {"Number New Parts", "Number All Parts Again", "Number Parts...", "", "Place Parts Automatically", "Automatic Placement May Turn Parts",
               "Automatic Placement May Use the Other Side", "", "Move to the Board Edge...", "Move Texts off the Pads", "", "Bill of Materials and Prices...", "Assembly Variants...", "Placement Rotations..."});
        board->addSeparator();
        fill(board, {"Autoroute"});
        group("brd-track", tr("Routing"), "routingMenu",
              {"Route a Differential Pair", "Route Several Tracks at Once", "Fan Out Selected Part", "", "Route Differential Pair Automatically...", "Route with an External Router...", "",
               "Tune Length with the Mouse", "Tune Length of the Selected Track...", "Match Lengths of Nets...", "", "Straighten Tracks", "Round Track Corners...",
               "Add Teardrops", "Remove Teardrops", "", "Remove All Tracks"});
        group("brd-pour", tr("Copper Pours"), "poursMenu", {"Draw a Copper Pour", "Add Copper Pour...", "", "Copper Pours..."});
        group("brd-keepout", tr("Keepouts and Areas with Rules"), "areasMenu",
              {"Draw Keepout Area", "Add Keepout Area...", "Draw an Area with Its Own Rules", "", "Remove Keepout Areas"});
        board->addSeparator();
        for (const char* name : {"outlineMenu", "cutoutMenu", "drawMenu"}) {
            QMenu* menu = findChild<QMenu*>(QString::fromLatin1(name));
            take(board, menu->menuAction());
            if (menu->objectName() == QStringLiteral("drawMenu")) {
                fill(menu, {"", "Add Text or Drawing...", "Draw on a Layer...", "Add Dimension on a Layer...", "Logo from a Picture..."});
            }
        }
        fill(board, {"Screw Holes...", "Edge Connector (PCI Express)...", ""});
        fill(board, {"Check Rules", "Currents and Heat...", "Calculators...", "", "Board Setup..."});
        rest.erase(std::remove(rest.begin(), rest.end(), command("Bus Aliases...")), rest.end());   // of the schematic alone
        for (QAction* action : std::vector<QAction*>(rest)) board->addAction(action);
    }
    only(command("Align Items to Grid"), S);
    only(command("Break Wire"), S);
    only(command("Get and Move Footprint..."), B);
    only(command("Move Corner To..."), B);
    only(command("Position Relative to the Grid Origin..."), B);
    only(command("Grid Origin Here"), B);
    only(command("Grid Origin Back to the Corner"), B);
    only(command("Sheet and Frame..."), S);
    only(command("Line Widths..."), S);
    only(command("Simulate..."), S);
    only(command("SPICE Model from the Library..."), S);
    // File: what is made for the maker of the board, or from the schematic.
    for (const char* name : {"Fabrication Files...", "Export STEP...", "Export for an External Router (DSN)...", "Export DXF...", "Gerber Viewer...",
                             "Make a Panel...", "Import Tracks of an External Router (SES)...", "Board Shape from DXF or DWG..."}) {
        only(command(name), B);
    }
    only(command("Export PDF..."), both);
    only(command("Export SPICE Netlist..."), S);
    only(command("Pins for the Firmware (board.h)..."), both);
    only(command("Print..."), both);
    only(exportMenu->menuAction(), both);
    only(fromRouter->menuAction(), B);
    // Edit: the selection of a drawing; arranging parts is for the board.
    for (const char* name : {"Find...", "Properties...", "Rotate", "Flip / Mirror", "Delete"}) only(command(name), both);
    for (const char* name : {"Lock / Unlock", "Group", "Ungroup", "Enter Group", "Leave Group", "Add to a Group...", "Create Array..."}) only(command(name), B);
    for (QAction* action : edit->actions()) {
        if (action->menu()) only(action, B);   // Align, Distribute
    }
    // Tools.
    only(tools->menuAction(), both);
    only(m_selectTool, both);
    only(m_routeTool, both);
    only(m_labelTool, S);
    only(command("Route Around Obstacles"), B);
    only(command("Push Other Tracks Aside"), B);
    // View: the 3D picture is of the board.
    for (const char* name : {"3D", "2D", "3D in Its Own Window", "Flip Board View", "Size of the Board at Its Edges"}) only(command(name), B);
    for (const char* name : {"Cut", "Copy", "Paste", "Duplicate"}) only(command(name), both);

    applySettings();

    // The tools of the board down its left side: the same actions as in the menus.
    const auto put = [this](std::initializer_list<QString> texts) {
        for (const QString& text : texts) {
            for (QAction* action : findChildren<QAction*>()) {
                if (action->text() == text && !action->icon().isNull()) {
                    m_boardBar->addAction(action);
                    break;
                }
            }
        }
        m_boardBar->addSeparator();
    };
    put({tr("Select"), tr("Track / Wire"), tr("Tune Length with the Mouse"), tr("Place Part..."), tr("Add Copper Pour..."), tr("Draw Keepout Area"), tr("Add Teardrops"), tr("Dimension")});
    put({tr("Properties..."), tr("Rotate"), tr("Flip / Mirror"), tr("Lock / Unlock"), tr("Create Array..."), tr("Delete")});
    put({tr("Update from Schematic"), tr("Autoroute"), tr("Check Rules"), tr("Currents and Heat..."), tr("Board Setup..."), tr("3D")});

    // Down the right side: drawing. A button with several shapes opens its menu.
    const auto choices = [this](const char* menu, const char* icon, const QString& name) {
        auto* button = new QToolButton(m_drawBar);
        button->setObjectName(QString::fromLatin1(menu) + QStringLiteral("Button"));
        button->setIcon(Icons::get(QString::fromLatin1(icon)));
        button->setToolTip(name);
        button->setMenu(findChild<QMenu*>(QString::fromLatin1(menu)));
        button->setPopupMode(QToolButton::InstantPopup);
        m_drawBar->addWidget(button);
    };
    choices("outlineMenu", "brd-outline", tr("Board Outline"));
    choices("cutoutMenu", "brd-cutout", tr("Cutout in the Board"));
    m_drawBar->addSeparator();
    for (const char* name : {"Draw a Line", "Draw a Rectangle", "Draw a Circle", "Draw an Arc", "Draw a Polygon", "Add Text or Drawing...", "Logo from a Picture...", "Draw a Dimension"}) m_drawBar->addAction(command(name));
    m_drawBar->addSeparator();
    for (const char* name : {"Screw Holes...", "Edge Connector (PCI Express)...", "Move to the Board Edge..."}) m_drawBar->addAction(command(name));
}

// Which of the three - select, track or wire, name - is lit; null: none of them, another tool is at work.
void MainWindow::lightTool(QAction* action) {
    if (action) {
        action->setChecked(true);
    } else if (QActionGroup* group = m_selectTool->actionGroup()) {
        group->setExclusionPolicy(QActionGroup::ExclusionPolicy::None);
        for (QAction* one : group->actions()) one->setChecked(false);
        group->setExclusionPolicy(QActionGroup::ExclusionPolicy::Exclusive);
    }
}

// The button of the tool that is worked with is lit, and only that one: also while something is drawn, measured or tuned.
void MainWindow::markBoardTool() {
    using Tool = BoardView::Tool;
    using Kind = BoardView::DrawKind;
    const Tool tool = m_view->tool();
    const char* name = nullptr;
    QString menuButton;
    if (tool == Tool::Dimension) name = "Dimension";
    else if (tool == Tool::Tune) name = "Tune Length with the Mouse";
    else if (tool == Tool::Keepout) {
        if (m_view->areaKind() == BoardView::AreaKind::Keepout) name = "Draw Keepout Area";
        else if (m_view->areaKind() == BoardView::AreaKind::Pour) name = "Add Copper Pour...";
    } else if (tool == Tool::Draw) {
        if (m_view->drawTarget() == BoardView::DrawTarget::Outline) menuButton = QStringLiteral("outlineMenuButton");
        else if (m_view->drawTarget() == BoardView::DrawTarget::Cutout) menuButton = QStringLiteral("cutoutMenuButton");
        else name = m_view->drawKind() == Kind::Line ? "Draw a Line" : m_view->drawKind() == Kind::Rect ? "Draw a Rectangle"
                  : m_view->drawKind() == Kind::Circle ? "Draw a Circle" : m_view->drawKind() == Kind::Arc ? "Draw an Arc"
                  : m_view->drawKind() == Kind::Polygon ? "Draw a Polygon" : m_view->drawKind() == Kind::Text ? "Add Text or Drawing..." : "Draw a Dimension";
    }
    QAction* action = tool == Tool::Select ? m_selectTool : tool == Tool::Route || tool == Tool::Pair || tool == Tool::Bundle ? m_routeTool : nullptr;
    lightTool(action);
    QAction* lit = name ? findChild<QAction*>(QStringLiteral("cmd:") + QString::fromLatin1(name)) : nullptr;
    for (QToolBar* bar : findChildren<QToolBar*>()) {
        for (QToolButton* button : bar->findChildren<QToolButton*>()) {
            const bool on = (lit && button->defaultAction() == lit) || (!menuButton.isEmpty() && button->objectName() == menuButton);
            if (button->property("atWork").toBool() == on) continue;
            button->setProperty("atWork", on);
            button->style()->unpolish(button);
            button->style()->polish(button);
            button->update();
        }
    }
}

// What is drawn next with the mouse: a line, a frame, a circle... on a layer, as the outline of the board or as an
// opening in it.
void MainWindow::startDrawing(BoardView::DrawKind kind, BoardView::DrawTarget target) {
    showPage(m_boardPage);
    if (m_view->is3d()) m_view->set3d(false);
    m_view->setTool(BoardView::Tool::Select);
    core::DrawLayer layer = core::DrawLayer::Silkscreen;
    bool back = false;
    const QSettings settings;
    core::parseDrawLayer(settings.value(QStringLiteral("board/drawLayer"), QStringLiteral("F.SilkS")).toString().toStdString(), layer, back);
    m_view->setDrawing(kind, layer, back, fromMm(settings.value(QStringLiteral("board/drawWidth"), 0.15).toDouble()));
    m_view->setDrawTarget(target);
    m_view->setTool(BoardView::Tool::Draw);
    m_view->setFocus();
}

// While something is drawn on a layer: which layer and how wide a line, in a strip at the top of the board.
void MainWindow::showDrawStrip() {
    const bool on = m_view->tool() == BoardView::Tool::Draw && m_view->drawTarget() == BoardView::DrawTarget::Layer;
    if (!on) {
        if (m_drawStrip) m_drawStrip->hide();
        return;
    }
    if (!m_drawStrip) {
        m_drawStrip = new QFrame(m_view);
        m_drawStrip->setObjectName(QStringLiteral("drawStrip"));
        m_drawStrip->setFrameShape(QFrame::StyledPanel);
        m_drawStrip->setAutoFillBackground(true);
        m_drawStrip->setCursor(Qt::ArrowCursor);
        auto* row = new QHBoxLayout(m_drawStrip);
        row->setContentsMargins(8, 4, 8, 4);
        auto* layer = new QComboBox(m_drawStrip);
        layer->setObjectName(QStringLiteral("drawLayer"));
        layer->setFocusPolicy(Qt::ClickFocus);
        for (const BoardView::DrawRow& one : BoardView::drawRows()) {
            QPixmap patch(12, 12);
            patch.fill(BoardView::drawRowColour(one));
            layer->addItem(QIcon(patch), BoardView::drawRowName(one));
        }
        auto* wide = lengthBox(0.15, 0.01, 20);
        wide->setParent(m_drawStrip);
        wide->setObjectName(QStringLiteral("drawWidth"));
        wide->setFocusPolicy(Qt::ClickFocus);
        row->addWidget(new QLabel(tr("Layer"), m_drawStrip));
        row->addWidget(layer);
        row->addWidget(new QLabel(tr("Line width"), m_drawStrip));
        row->addWidget(wide);
        connect(layer, &QComboBox::activated, this, [this](int index) {
            chooseDrawLayer(index);
            m_view->setFocus();
        });
        connect(wide, &QDoubleSpinBox::valueChanged, this, [this](double value) {
            m_view->setDrawingWidth(fromMm(value));
            QSettings().setValue(QStringLiteral("board/drawWidth"), value);
        });
        connect(wide, &QDoubleSpinBox::editingFinished, m_view, [this] { m_view->setFocus(); });
        m_drawStrip->move(8, 8);
    }
    auto* layer = m_drawStrip->findChild<QComboBox*>(QStringLiteral("drawLayer"));
    for (std::size_t i = 0; i < BoardView::drawRows().size(); ++i) {
        const BoardView::DrawRow& one = BoardView::drawRows()[i];
        if (one.layer == m_view->drawingLayer() && one.back == m_view->drawingBack()) {
            layer->setCurrentIndex(static_cast<int>(i));
            const bool hidden = !m_view->drawRowVisible(static_cast<int>(i));
            if (hidden) m_view->setDrawRowVisible(static_cast<int>(i), true);   // what is drawn is to be seen
            if (hidden || m_drawRow != static_cast<int>(i)) {
                m_drawRow = static_cast<int>(i);
                m_layerSeen = m_view->activeLayer();
                refreshLayers();
            }
        }
    }
    auto* wide = m_drawStrip->findChild<QDoubleSpinBox*>(QStringLiteral("drawWidth"));
    const QSignalBlocker quiet(wide);
    wide->setValue(toMm(m_view->drawingWidth()));
    m_drawStrip->adjustSize();
    m_drawStrip->show();
    m_drawStrip->raise();
}

// The layer lines are drawn on: from the panel of the layers or from the strip, the two say the same.
void MainWindow::chooseDrawLayer(int row) {
    if (row < 0 || row >= static_cast<int>(BoardView::drawRows().size())) return;
    const BoardView::DrawRow& one = BoardView::drawRows()[static_cast<std::size_t>(row)];
    m_drawRow = row;
    m_layerSeen = m_view->activeLayer();
    m_view->setDrawingLayer(one.layer, one.back);
    QSettings().setValue(QStringLiteral("board/drawLayer"), BoardView::drawRowName(one));
    showDrawStrip();
    refreshLayers();
}

void MainWindow::editOutline(int cutout) {
    showPage(m_boardPage);
    if (m_view->is3d()) m_view->set3d(false);
    QString note;
    if (!shapes::editShape(this, m_session, cutout, &note)) return;
    if (cutout < 0) m_view->fit();
    if (!note.isEmpty()) QMessageBox::information(this, tr("Size and Shape of the Board"), note + QLatin1Char('\n') + tr("The connector is no longer on the edge. Put it there again with Edge Connector."));
}

void MainWindow::buildPanels() {
    const auto dock = [this](const QString& title, QWidget* widget, Qt::DockWidgetArea area) {
        auto* panel = new QDockWidget(title, this);
        panel->setObjectName(title);
        panel->setWidget(widget);
        // The panels stay where they are: a press on a title must not tear a panel out of its column.
        // Their sizes are changed by the edges between them.
        panel->setFeatures(QDockWidget::NoDockWidgetFeatures);
        addDockWidget(area, panel);
        return panel;
    };

    // On the left, as Altium's Projects panel, on every page: the project with its documents (the sheets of the
    // schematic as a tree, the board, 3D, the library, the outputs) and the files of its folder. A click opens a
    // document; a double click opens a file of the folder.
    m_sheets = new QTreeWidget(this);
    m_sheets->setObjectName(QStringLiteral("sheetTree"));
    m_sheets->setHeaderHidden(true);
    m_sheets->setMinimumSize(120, 40);
    m_sheets->setIconSize(QSize(16, 16));
    m_pagePanels.push_back({dock(tr("Project"), m_sheets, Qt::LeftDockWidgetArea), OnAll});
    // A document pulled out of the tree opens where it is let go, as a tab does. That is how 3D gets there, too.
    const auto pageOf = [this](QPoint at) -> std::pair<QString, QWidget*> {
        const QTreeWidgetItem* item = m_sheets->itemAt(at);
        if (!item) return {};
        switch (static_cast<ProjectItem>(item->data(0, Qt::UserRole + 1).toInt())) {
            case ProjectItem::Sheet: return {tr("Schematic"), m_schematicPage};
            case ProjectItem::Board: return {tr("Board"), m_boardPage};
            case ProjectItem::Library: return {tr("Library"), m_library};
            case ProjectItem::View3d: return {tr("3D"), nullptr};
            default: return {};
        }
    };
    new TearOff(m_sheets->viewport(), [pageOf](QPoint at) { return pageOf(at).first; }, [this, pageOf](QPoint pressed, QPoint where) {
        const auto [title, page] = pageOf(pressed);
        if (title.isEmpty()) return;
        if (page) {
            detachPageTo(page, where);
            return;
        }
        if (m_view->is3d()) m_view->set3d(false);   // the board goes on beside it in 2D
        open3dWindow();
        m_view3dWindow->showNormal();
        m_view3dWindow->resize(1100, 760);
        windowAt(m_view3dWindow, where);
    });
    connect(m_sheets, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        switch (static_cast<ProjectItem>(item->data(0, Qt::UserRole + 1).toInt())) {
            case ProjectItem::Sheet: {
                std::vector<int> path;
                for (const QVariant& step : item->data(0, Qt::UserRole).toList()) path.push_back(step.toInt());
                showSchematic();
                m_schematic->openSheet(path);
                break;
            }
            case ProjectItem::Board:
                showBoard();
                m_view->set3d(false);
                break;
            case ProjectItem::View3d:
                showBoard();
                m_view->set3d(true);
                break;
            case ProjectItem::Library:
                showPage(m_library);
                break;
            case ProjectItem::Output:
                if (QAction* command = findChild<QAction*>(item->data(0, Qt::UserRole).toString())) command->trigger();
                break;
            case ProjectItem::File: {
                // A file is shown by one click, as the board and the sheets are; one that would take the place of
                // the open board waits for the double click.
                const QString path = item->data(0, Qt::UserRole).toString();
                if (QFileInfo(path).suffix().compare(QStringLiteral("ctrlboard"), Qt::CaseInsensitive) == 0 || !foreignProject(path).isEmpty()) return;
                openDocument(path);
                break;
            }
            default:
                return;   // a folder, a repository: only chosen
        }
        showInTree();
    });
    // As Altium's right click on a document: it can go into a window of its own (another monitor) and back.
    m_sheets->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_sheets, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& where) {
        QTreeWidgetItem* item = m_sheets->itemAt(where);
        if (!item) return;
        QWidget* page = nullptr;
        switch (static_cast<ProjectItem>(item->data(0, Qt::UserRole + 1).toInt())) {
            case ProjectItem::Sheet: page = m_schematicPage; break;
            case ProjectItem::Board: page = m_boardPage; break;
            case ProjectItem::Library: page = m_library; break;
            case ProjectItem::Repository: {
                const QString folder = QDir::cleanPath(item->data(0, Qt::UserRole).toString());
                QMenu menu(this);
                QAction* openIt = folder == m_gitRoot ? nullptr : menu.addAction(tr("Open"));
                QAction* pull = menu.addAction(Icons::get(QStringLiteral("arrow-down")), tr("Pull"));
                QAction* push = menu.addAction(Icons::get(QStringLiteral("arrow-up")), tr("Commit and Push..."));
                QAction* refresh = menu.addAction(Icons::get(QStringLiteral("refresh")), tr("Refresh Git Status"));
                menu.addSeparator();
                QAction* branches = menu.addAction(Icons::get(QStringLiteral("git-branch")), tr("Branches..."));
                QAction* history = menu.addAction(tr("History..."));
                QAction* againstLast = menu.addAction(tr("Compare the Board with the Last Commit"));
                QAction* folderAction = menu.addAction(Icons::get(QStringLiteral("folder-open")), tr("Show the Folder"));
                menu.addSeparator();
                QAction* forget = menu.addAction(tr("Remove from the List"));
                const QAction* chosen = menu.exec(m_sheets->viewport()->mapToGlobal(where));
                if (!chosen) return;
                if (chosen == forget) { removeRepository(folder); return; }
                if (chosen == folderAction) { QDesktopServices::openUrl(QUrl::fromLocalFile(folder)); return; }
                if (folder != m_gitRoot && !openRepository(folder)) return;
                if (chosen == pull) gitPull();
                else if (chosen == push) commitDialog();
                else if (chosen == refresh) refreshGit();
                else if (chosen == branches) branchesDialog();
                else if (chosen == history) historyDialog(m_gitRoot);
                else if (chosen == againstLast) compareDialog(QStringLiteral("HEAD"), tr("The board against the last commit"));
                (void)openIt;
                return;
            }
            case ProjectItem::File: {
                const QString path = item->data(0, Qt::UserRole).toString();
                const bool inGit = !m_gitRoot.isEmpty() && QDir::cleanPath(path).startsWith(m_gitRoot + QLatin1Char('/'));
                const bool manufacturing = GerberViewer::isManufacturingFile(path) || GerberViewer::isManufacturingArchive(path);
                if (!inGit && !manufacturing) return;
                QMenu menu(this);
                QAction* view = manufacturing ? menu.addAction(Icons::get(QStringLiteral("stack-2")), tr("Show in the Gerber Viewer")) : nullptr;
                QAction* history = inGit ? menu.addAction(tr("History...")) : nullptr;
                const bool openBoard = inGit && QFileInfo(path) == QFileInfo(m_path);
                QAction* againstLast = openBoard ? menu.addAction(tr("Compare the Board with the Last Commit")) : nullptr;
                const QAction* chosen = menu.exec(m_sheets->viewport()->mapToGlobal(where));
                if (chosen && chosen == view) showManufacturingFiles(path);
                else if (chosen && chosen == history) historyDialog(path);
                else if (chosen && chosen == againstLast) compareDialog(QStringLiteral("HEAD"), tr("The board against the last commit"));
                return;
            }
            case ProjectItem::View3d: {
                QMenu menu(this);
                QAction* own = menu.addAction(Icons::get(QStringLiteral("window")), tr("Open in Its Own Window"));
                if (menu.exec(m_sheets->viewport()->mapToGlobal(where)) == own) open3dWindow();
                return;
            }
            default: return;
        }
        QMenu menu(this);
        const bool apart = m_tabs->indexOf(page) < 0;
        QAction* open = menu.addAction(tr("Open"));
        QAction* own = menu.addAction(Icons::get(QStringLiteral("window")), apart ? tr("Back into the Main Window") : tr("Open in Its Own Window"));
        const QAction* chosen = menu.exec(m_sheets->viewport()->mapToGlobal(where));
        if (chosen == open) {
            emit m_sheets->itemClicked(item, 0);
        } else if (chosen == own) {
            if (apart) attachPage(page);
            else detachPage(page);
        }
    });
    connect(m_sheets, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        if (static_cast<ProjectItem>(item->data(0, Qt::UserRole + 1).toInt()) == ProjectItem::Repository) {
            if (QDir::cleanPath(item->data(0, Qt::UserRole).toString()) != m_gitRoot) openRepository(item->data(0, Qt::UserRole).toString());
            return;
        }
        if (static_cast<ProjectItem>(item->data(0, Qt::UserRole + 1).toInt()) != ProjectItem::File) return;
        const QString path = item->data(0, Qt::UserRole).toString();
        if (QFileInfo(path).suffix().toLower() == QStringLiteral("ctrlboard")) {
            if (QFileInfo(path) == QFileInfo(m_path)) {
                showWork();
                return;
            }
            if (confirmDiscard()) openFile(path);
        } else if (!foreignProject(path).isEmpty()) {
            openForeign(path);     // KiCad, EAGLE, Altium, EasyEDA: as a board of ctrlEDA
        } else {
            if (path.endsWith(QStringLiteral(".dxf"), Qt::CaseInsensitive) || path.endsWith(QStringLiteral(".dwg"), Qt::CaseInsensitive)) importCad(path);   // the shape of the board
            else openDocument(path);    // everything else on a tab of its own
        }
    });

    // First column: the eye shows or hides the layer. The selected row is
    // the layer new tracks are drawn on.
    m_layers = new QTreeWidget(this);
    m_layers->setObjectName(QStringLiteral("layerList"));
    m_layers->setColumnCount(2);
    m_layers->setHeaderHidden(true);
    m_layers->setRootIsDecorated(false);
    m_layers->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_layers->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_layers->setMinimumSize(120, 40);   // every panel can be made as small or as large as the others leave room for
    m_pagePanels.push_back({dock(tr("Layers"), m_layers, Qt::RightDockWidgetArea), OnBoard});
    connect(m_layers, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item, int column) {
        // A drawing layer is chosen for what is drawn: Edge.Cuts, and the line tool draws the edge of the board.
        if (column != 0 && m_layers->indexOfTopLevelItem(item) >= m_session.board.copperLayers) chooseDrawLayer(m_layers->indexOfTopLevelItem(item) - m_session.board.copperLayers);
        if (column == 0) {
            // The copper layers come first, the drawing layers of the footprints after them.
            const int row = m_layers->indexOfTopLevelItem(item);
            const int copper = m_session.board.copperLayers;
            if (row < copper) {
                m_view->setLayerVisible(row, !m_view->layerVisible(row));
            } else {
                m_view->setDrawRowVisible(row - copper, !m_view->drawRowVisible(row - copper));
            }
            refreshLayers();
        }
    });
    m_layerBar = new LayerBar(m_view);
    new View3dBar(m_view);
    connect(m_layerBar, &LayerBar::activeChosen, this, [this](int layer) {
        m_drawRow = -1;
        m_view->changeLayer(layer);   // while a track is drawn: a via to that layer
        if (!m_view->layerVisible(layer)) m_view->setLayerVisible(layer, true);
        refreshLayers();
    });
    connect(m_layerBar, &LayerBar::visibilityToggled, this, [this](int layer) {
        m_view->setLayerVisible(layer, !m_view->layerVisible(layer));
        refreshLayers();
    });
    connect(m_layerBar, &LayerBar::allShown, this, [this] {
        for (int layer = 0; layer < m_session.board.copperLayers; ++layer) m_view->setLayerVisible(layer, true);
        refreshLayers();
    });
    connect(m_layers, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        // Tracks are drawn on copper only: a drawing layer does not become the active one.
        if (!m_refreshing && item && m_layers->indexOfTopLevelItem(item) < m_session.board.copperLayers) {
            m_drawRow = -1;
            m_view->changeLayer(m_layers->indexOfTopLevelItem(item));   // while a track is drawn: a via to that layer
        } else if (!m_refreshing && item) {
            chooseDrawLayer(m_layers->indexOfTopLevelItem(item) - m_session.board.copperLayers);   // with the arrow keys
        }
    });

    m_nets = new QTreeWidget(this);
    m_nets->setColumnCount(4);
    m_nets->setHeaderLabels({tr("Net"), tr("Pads"), tr("To route"), tr("Length")});
    m_nets->headerItem()->setToolTip(3, tr("Length of the tracks in millimetres"));
    m_nets->setTextElideMode(Qt::ElideMiddle);   // "/IMU/SPI0.MISO" is told by its end as well as by its start
    m_nets->setRootIsDecorated(false);
    // The numbers are seen whole; the name takes what is left and is told in full by its tip.
    m_nets->header()->setStretchLastSection(false);
    m_nets->header()->setMinimumSectionSize(30);
    m_nets->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_nets->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_nets->setMinimumSize(120, 40);
    m_pagePanels.push_back({dock(tr("Nets"), m_nets, Qt::LeftDockWidgetArea), OnBoard});
    connect(m_nets, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        if (!m_refreshing) {
            m_view->setHighlightedNet(item ? item->data(0, Qt::UserRole).toInt() : 0);
            m_probedNet = 0;
            probeNetToSchematic(item ? item->data(0, Qt::UserRole).toInt() : 0);
        }
    });

    // Properties of the selected part.
    auto* properties = new QWidget(this);
    auto* form = new QFormLayout(properties);
    m_propertyTitle = new QLabel(properties);
    m_value = new QLineEdit(properties);
    m_value->setObjectName(QStringLiteral("partValue"));
    m_x = lengthBox(0, -10000, 10000);
    m_y = lengthBox(0, -10000, 10000);
    m_rotation = new QDoubleSpinBox(properties);
    m_rotation->setRange(-360, 360);
    m_rotation->setSingleStep(45);
    m_rotation->setSuffix(QStringLiteral(" °"));
    // At their lowest the place and the turn are shown blank: nothing is selected.
    for (QDoubleSpinBox* field : {m_x, m_y, m_rotation}) field->setSpecialValueText(QStringLiteral(" "));
    m_z = lengthBox(0, -1000, 1000);
    m_model = new QLabel(properties);
    m_model->setWordWrap(true);
    // A long name of a part or a model without a space must not make the fields wider than the panel.
    m_model->setMinimumWidth(1);
    m_propertyTitle->setWordWrap(true);
    m_propertyTitle->setMinimumWidth(1);
    m_modelPick = new QPushButton(tr("3D Model (STEP)..."), properties);
    m_modelDrop = new QPushButton(tr("Remove Model"), properties);
    m_side = new QComboBox(properties);
    m_side->addItems({tr("Front"), tr("Back")});
    m_doNotPlace = new QCheckBox(tr("Do not place"), properties);
    m_doNotPlace->setObjectName(QStringLiteral("partDoNotPlace"));
    // Every parameter of the part: manufacturer, mpn, datasheet, license...
    // The empty last row adds a new one; an empty value removes one.
    m_fields = new QTableWidget(0, 2, properties);
    m_fields->setObjectName(QStringLiteral("partFields"));
    m_fields->setHorizontalHeaderLabels({tr("Field"), tr("Content")});
    m_fields->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_fields->horizontalHeader()->setStretchLastSection(true);
    m_fields->setColumnWidth(0, 96);
    m_fields->verticalHeader()->hide();
    m_fields->setMinimumHeight(120);
    // At the top: how far the board is - parts placed, nets and connections routed, and
    // what the last check found.
    m_status = new QWidget(properties);
    m_status->setObjectName(QStringLiteral("boardStatus"));
    auto* status = new QGridLayout(m_status);
    status->setContentsMargins(0, 0, 0, 6);
    status->setHorizontalSpacing(6);
    status->setVerticalSpacing(3);
    auto* statusHeader = new QLabel(tr("Status"), m_status);
    statusHeader->setObjectName(QStringLiteral("statusHeader"));
    status->addWidget(statusHeader, 0, 0, 1, 3);
    const QString statusNames[3] = {tr("Placed parts"), tr("Routed nets"), tr("Routed connections")};
    for (int row = 0; row < 3; ++row) {
        status->addWidget(new QLabel(statusNames[row], m_status), row + 1, 0);
        m_statusBars[row] = new QProgressBar(m_status);
        m_statusBars[row]->setTextVisible(false);
        m_statusBars[row]->setMaximumHeight(12);
        m_statusBars[row]->setMinimumWidth(24);   // the numbers beside it go first
        status->addWidget(m_statusBars[row], row + 1, 1);
        m_statusCounts[row] = new QLabel(m_status);
        m_statusCounts[row]->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        status->addWidget(m_statusCounts[row], row + 1, 2);
    }
    status->addWidget(new QLabel(tr("Problems"), m_status), 4, 0);
    m_statusProblems = new QLabel(m_status);
    m_statusProblems->setObjectName(QStringLiteral("statusProblems"));
    status->addWidget(m_statusProblems, 4, 1, 1, 2);
    // What the board is: its size and build, and how much is on it.
    auto* infoHeader = new QLabel(tr("Board"), m_status);
    infoHeader->setObjectName(QStringLiteral("statusHeader"));
    status->addWidget(infoHeader, 9, 0, 1, 3);
    m_boardInfo = new QLabel(m_status);
    m_boardInfo->setObjectName(QStringLiteral("boardInfo"));
    m_boardInfo->setTextFormat(Qt::RichText);
    m_boardInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    status->addWidget(m_boardInfo, 10, 0, 1, 3);
    // The selection filter as buttons: an orange one for each kind a click may take, the same as
    // Edit > Selection Filter; and the units as a row of buttons.
    auto* filterHeader = new QLabel(tr("Selection Filter"), m_status);
    filterHeader->setObjectName(QStringLiteral("statusHeader"));
    status->addWidget(filterHeader, 5, 0, 1, 3);
    auto* chips = new QWidget(m_status);
    auto* chipGrid = new QGridLayout(chips);
    chipGrid->setContentsMargins(0, 0, 0, 0);
    chipGrid->setSpacing(2);
    int chipIndex = 0;
    if (QMenu* filterMenu = findChild<QMenu*>(QStringLiteral("selectionFilter"))) {
        for (QAction* toggle : filterMenu->actions()) {
            auto* chip = new QPushButton(toggle->text(), chips);
            chip->setObjectName(QStringLiteral("chip:") + toggle->objectName().mid(7));
            chip->setCheckable(true);
            chip->setChecked(toggle->isChecked());
            chip->setProperty("chip", true);
            chip->setToolTip(toggle->text());
            chip->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);   // two of equal width in a row, however narrow the panel
            connect(chip, &QPushButton::toggled, toggle, &QAction::setChecked);
            connect(toggle, &QAction::toggled, chip, [chip](bool on) {
                const QSignalBlocker quiet(chip);
                chip->setChecked(on);
            });
            chipGrid->addWidget(chip, chipIndex / 2, chipIndex % 2);
            ++chipIndex;
        }
        auto* every = new QPushButton(tr("All"), chips);
        every->setObjectName(QStringLiteral("chip:all"));
        every->setProperty("chip", true);
        every->setToolTip(tr("Everything may be selected again"));
        connect(every, &QPushButton::clicked, this, [filterMenu] {
            for (QAction* toggle : filterMenu->actions()) toggle->setChecked(true);
        });
        chipGrid->addWidget(every, chipIndex / 2, chipIndex % 2);
    }
    status->addWidget(chips, 6, 0, 1, 3);
    auto* unitsHeader = new QLabel(tr("Units"), m_status);
    unitsHeader->setObjectName(QStringLiteral("statusHeader"));
    status->addWidget(unitsHeader, 7, 0, 1, 3);
    auto* unitRow = new QWidget(m_status);
    auto* unitLayout = new QHBoxLayout(unitRow);
    unitLayout->setContentsMargins(0, 0, 0, 0);
    unitLayout->setSpacing(2);
    for (const auto& [id, name] : std::initializer_list<std::pair<const char*, const char*>>{{"mm", "mm"}, {"mil", "mils"}, {"in", "inches"}}) {
        auto* button = new QPushButton(QString::fromLatin1(name), unitRow);
        button->setObjectName(QStringLiteral("unit:") + QLatin1String(id));
        button->setCheckable(true);
        button->setProperty("chip", true);
        button->setChecked(m_units == QLatin1String(id));
        connect(button, &QPushButton::clicked, this, [this, unit = QString::fromLatin1(id)] { setUnits(unit); });
        unitLayout->addWidget(button);
        m_unitButtons.push_back(button);
    }
    status->addWidget(unitRow, 8, 0, 1, 3);
    status->setColumnStretch(1, 1);
    form->addRow(m_propertyTitle);   // what is selected comes first
    form->addRow(m_status);
    form->addRow(tr("Value"), m_value);
    form->addRow(tr("X"), m_x);
    form->addRow(tr("Y"), m_y);
    form->addRow(tr("Z"), m_z);
    form->addRow(tr("Rotation"), m_rotation);
    form->addRow(tr("3D model"), m_model);
    m_modelButtonsRow = new QWidget(properties);
    auto* modelButtons = new QVBoxLayout(m_modelButtonsRow);   // one under the other: side by side they are wider than the panel
    modelButtons->setContentsMargins(0, 0, 0, 0);
    modelButtons->addWidget(m_modelPick);
    modelButtons->addWidget(m_modelDrop);
    form->addRow(m_modelButtonsRow);
    m_propertyForm = form;
    connect(m_modelPick, &QPushButton::clicked, this, &MainWindow::pickModel);
    connect(m_modelDrop, &QPushButton::clicked, this, [this] {
        const BoardView::Selection selection = m_view->selection();
        if (selection.kind == BoardView::Selection::Kind::Footprint && m_session.board.footprints[selection.index].model) {
            m_session.checkpoint();
            m_session.board.footprints[selection.index].model.reset();
            m_session.board.footprints[selection.index].modelName.clear();
            m_session.board.footprints[selection.index].modelPlacement = {};
            m_session.notify();
        }
    });
    form->addRow(tr("Side"), m_side);
    form->addRow(m_doNotPlace);
    form->addRow(m_fields);
    // In a frame that scrolls: the panel may be made lower than its fields are tall, so the others can grow.
    auto* propertiesScroll = new QScrollArea(this);
    propertiesScroll->setWidget(properties);
    propertiesScroll->setWidgetResizable(true);
    propertiesScroll->setFrameShape(QFrame::NoFrame);
    propertiesScroll->setMinimumSize(120, 40);
    m_pagePanels.push_back({dock(tr("Properties"), propertiesScroll, Qt::RightDockWidgetArea), OnBoard | OnSchematic});
    connect(m_value, &QLineEdit::editingFinished, this, &MainWindow::applyProperties);
    connect(m_fields, &QTableWidget::itemChanged, this, [this] {
        if (!m_refreshing) {
            applyProperties();
        }
    });
    for (QDoubleSpinBox* field : {m_x, m_y, m_z, m_rotation}) {
        connect(field, &QDoubleSpinBox::editingFinished, this, &MainWindow::applyProperties);
    }
    connect(m_side, &QComboBox::activated, this, &MainWindow::applyProperties);
    connect(m_doNotPlace, &QCheckBox::clicked, this, &MainWindow::applyProperties);

    m_problems = new QListWidget(this);
    m_problems->setObjectName(QStringLiteral("problems"));
    m_problems->setWordWrap(true);
    m_problems->setMinimumSize(120, 40);
    m_pagePanels.push_back({dock(tr("Problems"), m_problems, Qt::RightDockWidgetArea), OnBoard | OnSchematic});
    // A finding of the rule check that was looked at and is in order can be left out from now on.
    m_problems->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_problems, &QListWidget::customContextMenuRequested, this, [this](const QPoint& where) {
        QMenu menu(this);
        const int row = m_problems->row(m_problems->itemAt(where));
        QAction* exclude = menu.addAction(tr("In order: do not report this finding again"));
        exclude->setEnabled(row >= 0 && row < static_cast<int>(m_problemTypes.size()) && !m_problemTypes[static_cast<std::size_t>(row)].empty());
        QAction* forget = menu.addAction(tr("Report all excluded findings again (%1)").arg(m_session.board.rules.excluded.size()));
        forget->setEnabled(!m_session.board.rules.excluded.empty());
        const QAction* chosen = menu.exec(m_problems->viewport()->mapToGlobal(where));
        if (chosen == exclude) {
            excludeFinding(row);
        } else if (chosen == forget) {
            m_session.checkpoint();
            m_session.board.rules.excluded.clear();
            m_session.notify();
            checkRules();
        }
    });
    connect(m_problems, &QListWidget::currentRowChanged, this, [this](int row) {
        if (m_schematicChecked && row >= 0 && row < static_cast<int>(m_schematicProblems.size())) {
            // A finding of the schematic: its sheet is opened and the view comes to it.
            const core::SchProblem& problem = m_schematicProblems[static_cast<std::size_t>(row)];
            for (const std::vector<int>& path : core::sheetPaths(m_session.board.schematic)) {
                if (core::sheetPathName(m_session.board.schematic, path) != problem.sheet) continue;
                showSchematic();
                if (m_schematic->sheetPath() != path) m_schematic->openSheet(path);
                m_schematic->showPoint(problem.at);
                break;
            }
            return;
        }
        if (row >= 0 && row < static_cast<int>(m_problemPlaces.size())) {
            m_view->zoomTo(m_problemPlaces[row]);
        }
    });
}

// ---- keeping the window in step with the board ---------------------------------

void MainWindow::sessionChanged() {
    if (auto* power = findChild<PowerWindow*>(QStringLiteral("powerWindow"))) power->boardChanged();
    m_view->boardChanged();
    if (const core::EdgeTaken taken = std::exchange(m_session.edgeTaken, core::EdgeNothing); taken != core::EdgeNothing) m_view->edgeBecame(taken);
    if (m_view3dWindow && m_view3dWindow->isVisible()) {
        m_view3dWindow->boardChanged();
    }
    m_schematic->refresh();
    m_library->refreshList();
    refreshLayers();
    refreshSheets();
    refreshNets();
    refreshProperties();
    refreshTitle();
    // Undo and redo stay at hand: while something is drawn undo takes the last piece back, even before the
    // first edit is kept; with nothing to take back they do nothing.
    m_undo->setEnabled(true);
    m_redo->setEnabled(true);  // the library editor keeps a history of its own
    // Findings of the last check may no longer hold: those of the schematic are found again, as KiCad's marks
    // stay where they are; those of the board go.
    if (m_schematicChecked) {
        checkSchematicQuietly();
    } else if (m_problems->count() > 0) {
        m_problems->clear();
        refreshStatusProblems();
        m_problemPlaces.clear();
        m_view->setMarkers({});
    }
}

void MainWindow::refreshSheets() {
    if (!m_sheets) {
        return;
    }
    // The whole tree anew: it is short. What is open is in bold and selected.
    const int scrolled = m_sheets->verticalScrollBar()->value();
    QSet<QString> closed;  // groups the user folded stay folded
    QSet<QString> opened;  // folders beside the project start folded; those the user opened stay open
    for (QTreeWidgetItemIterator it(m_sheets); *it; ++it) {
        if (!(*it)->isExpanded() && (*it)->childCount() > 0) closed.insert((*it)->data(0, Qt::UserRole + 2).toString());
        if ((*it)->isExpanded()) opened.insert((*it)->data(0, Qt::UserRole + 2).toString());
    }
    const QSignalBlocker quiet(m_sheets);
    m_sheets->clear();
    const auto item = [&](QTreeWidgetItem* parent, const QString& text, const QString& icon, ProjectItem kind, const QString& key) {
        auto* made = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_sheets);
        made->setText(0, text);
        if (!icon.isEmpty()) made->setIcon(0, Icons::forTree(icon));
        made->setData(0, Qt::UserRole + 1, static_cast<int>(kind));
        made->setData(0, Qt::UserRole + 2, key);
        return made;
    };
    const QString name = m_path.isEmpty() ? QString::fromStdString(m_session.board.name) : QFileInfo(m_path).completeBaseName();
    QTreeWidgetItem* project = item(nullptr, m_path.isEmpty() ? name : QFileInfo(m_path).fileName(), QStringLiteral("stack-2"), ProjectItem::Group, QStringLiteral("project"));
    project->setToolTip(0, m_path.isEmpty() ? tr("Not saved yet") : QDir::toNativeSeparators(m_path));

    // The schematic: its sheets as they are inside one another.
    QTreeWidgetItem* schematic = item(project, tr("Schematic"), QStringLiteral("sch-sheet"), ProjectItem::Group, QStringLiteral("schematic"));
    const std::function<void(const core::Schematic&, QTreeWidgetItem*, std::vector<int>)> fill =
        [&](const core::Schematic& sheet, QTreeWidgetItem* it, std::vector<int> path) {
            QVariantList steps;
            for (int step : path) steps << step;
            it->setData(0, Qt::UserRole, steps);
            for (std::size_t i = 0; i < sheet.boxes.size() && i < sheet.children.size(); ++i) {
                // A sheet that repeats another one says so: what is drawn on one is drawn on the other.
                const std::string& original = sheet.boxes[i].copyOf;
                QTreeWidgetItem* child = item(it, original.empty() ? QString::fromStdString(sheet.boxes[i].name)
                                                                   : tr("%1 (repeats %2)").arg(QString::fromStdString(sheet.boxes[i].name), QString::fromStdString(original)),
                                              QStringLiteral("sch-sheet"), ProjectItem::Sheet, QString());
                if (!original.empty()) child->setToolTip(0, tr("This sheet repeats %1: what is drawn on one of them is drawn on the other.").arg(QString::fromStdString(original)));
                std::vector<int> deeper = path;
                deeper.push_back(static_cast<int>(i));
                QString key = QStringLiteral("sheet");
                for (int step : deeper) key += QLatin1Char(':') + QString::number(step);
                child->setData(0, Qt::UserRole + 2, key);
                fill(sheet.children[i], child, deeper);
            }
        };
    QTreeWidgetItem* top = item(schematic, name, QStringLiteral("sch-sheet"), ProjectItem::Sheet, QStringLiteral("sheet:top"));
    fill(m_session.board.schematic, top, {});

    // The board, as 2D and as 3D.
    QTreeWidgetItem* pcb = item(project, tr("Board"), QStringLiteral("brd-track"), ProjectItem::Board, QStringLiteral("board"));
    pcb->setToolTip(0, tr("%1 parts, %2 tracks, %3 copper layers").arg(m_session.board.footprints.size()).arg(m_session.board.tracks.size()).arg(m_session.board.copperLayers));
    item(project, tr("3D"), QStringLiteral("cube"), ProjectItem::View3d, QStringLiteral("3d"));

    // The library the parts come from, and the variants of the board.
    QTreeWidgetItem* library = item(project, tr("Library"), QStringLiteral("books"), ProjectItem::Library, QStringLiteral("library"));
    library->setToolTip(0, QDir::toNativeSeparators(LibraryEditor::ownLibraryPath()));
    if (!m_session.board.variants.empty()) {
        QTreeWidgetItem* variants = item(project, tr("Variants"), QStringLiteral("versions"), ProjectItem::Group, QStringLiteral("variants"));
        for (const core::Board::Variant& variant : m_session.board.variants) item(variants, QString::fromStdString(variant.name), QString(), ProjectItem::Group, QString());
    }

    // What is made from it: a click gives the dialog of that output.
    QTreeWidgetItem* outputs = item(project, tr("Outputs"), QStringLiteral("file-export"), ProjectItem::Group, QStringLiteral("outputs"));
    for (const auto& [command, icon] : std::initializer_list<std::pair<const char*, const char*>>{
             {"Fabrication Files...", "file-export"}, {"Bill of Materials and Prices...", "sch-table"}, {"Export PDF...", "pdf"}, {"Print...", "printer"}}) {
        QAction* action = findChild<QAction*>(QStringLiteral("cmd:") + QLatin1String(command));
        if (!action) continue;
        QTreeWidgetItem* output = item(outputs, action->text().remove(QLatin1Char('&')), QString::fromLatin1(icon), ProjectItem::Output, QString());
        output->setData(0, Qt::UserRole, action->objectName());
    }

    // The repository the project is in, as it is in git: its folders and files, what changed marked.
    if (!m_gitRoot.isEmpty()) {
        QString title = tr("Git: %1").arg(QFileInfo(m_gitRoot).fileName());
        if (!m_gitBranch.isEmpty()) title += QStringLiteral(" (%1)").arg(m_gitBranch);
        if (m_gitAhead > 0) title += QStringLiteral("  \u2191%1").arg(m_gitAhead);
        if (m_gitBehind > 0) title += QStringLiteral("  \u2193%1").arg(m_gitBehind);
        QTreeWidgetItem* repo = item(nullptr, title, QStringLiteral("git-branch"), ProjectItem::Repository, QStringLiteral("git"));
        repo->setData(0, Qt::UserRole, m_gitRoot);
        repo->setToolTip(0, tr("%1\nRight click: pull, commit and push").arg(QDir::toNativeSeparators(m_gitRoot)));
        QHash<QString, QTreeWidgetItem*> folders;
        const std::function<QTreeWidgetItem*(const QString&)> folderOf = [&](const QString& relative) -> QTreeWidgetItem* {
            if (relative.isEmpty()) return repo;
            if (QTreeWidgetItem* known = folders.value(relative)) return known;
            const int cut = relative.lastIndexOf(QLatin1Char('/'));
            QTreeWidgetItem* parent = folderOf(cut < 0 ? QString() : relative.left(cut));
            QTreeWidgetItem* made = item(parent, relative.mid(cut + 1), QStringLiteral("folder"), ProjectItem::Group, QStringLiteral("git:") + relative);
            folders.insert(relative, made);
            return made;
        };
        QStringList listed = m_gitFiles;
        for (auto it = m_gitStatus.cbegin(); it != m_gitStatus.cend(); ++it) {
            if (it.value() == QStringLiteral("D") && !listed.contains(it.key())) listed << it.key();   // deleted: still shown, struck out
        }
        listed.sort(Qt::CaseInsensitive);
        // Folders first, then files, as a file manager.
        for (const QString& relative : listed) {
            const int cut = relative.lastIndexOf(QLatin1Char('/'));
            if (cut > 0) folderOf(relative.left(cut));
        }
        const QColor changedColour(242, 140, 30), newColour(80, 200, 90), goneColour(255, 90, 79);
        for (const QString& relative : listed) {
            const int cut = relative.lastIndexOf(QLatin1Char('/'));
            const QString path = m_gitRoot + QLatin1Char('/') + relative;
            const QString kind = m_gitStatus.value(relative);
            QTreeWidgetItem* entry = item(folderOf(cut < 0 ? QString() : relative.left(cut)), relative.mid(cut + 1), QString(), ProjectItem::File, QString());
            entry->setIcon(0, m_fileIcons.icon(QFileInfo(path)));
            entry->setData(0, Qt::UserRole, path);
            QString note = path.endsWith(QStringLiteral(".ctrlboard"), Qt::CaseInsensitive) ? tr("Double click opens it") : foreignProject(path).isEmpty() ? tr("A click shows it on a tab of its own") : tr("Double click opens it as a board of ctrlEDA, kept beside it");
            if (GerberViewer::isManufacturingFile(path)) {
                entry->setIcon(0, Icons::forTree(QStringLiteral("stack-2")));
                note = tr("A click shows it with the other manufacturing files of its folder in the Gerber viewer");
            }
            if (kind == QStringLiteral("M")) { entry->setForeground(0, changedColour); note = tr("Changed since the last commit"); }
            else if (kind == QStringLiteral("A") || kind == QStringLiteral("?")) { entry->setForeground(0, newColour); note = tr("New: not in git yet"); }
            else if (kind == QStringLiteral("D")) { entry->setForeground(0, goneColour); QFont font = entry->font(0); font.setStrikeOut(true); entry->setFont(0, font); note = tr("Deleted"); }
            else if (kind == QStringLiteral("U")) { entry->setForeground(0, goneColour); note = tr("In conflict: changed here and in git"); }
            if (!kind.isEmpty()) entry->setText(0, entry->text(0) + QStringLiteral("  ") + (kind == QStringLiteral("?") ? QStringLiteral("A") : kind));
            entry->setToolTip(0, note);
        }
    }
    // The repositories used, to open again with a double click.
    const QList<GitRepository> repositories = gitRepositories();
    if (!repositories.isEmpty()) {
        QTreeWidgetItem* list = item(nullptr, tr("Git Projects"), QStringLiteral("git-branch"), ProjectItem::Group, QStringLiteral("gitprojects"));
        list->setToolTip(0, tr("The repositories cloned here; a double click opens one"));
        for (const GitRepository& repository : repositories) {
            QTreeWidgetItem* entry = item(list, QFileInfo(repository.folder).fileName(), QString(), ProjectItem::Repository, QString());
            entry->setData(0, Qt::UserRole, repository.folder);
            entry->setToolTip(0, QStringLiteral("%1\n%2").arg(repository.url, QDir::toNativeSeparators(repository.folder)));
        }
    }
    // The files beside the project in its folder, as Altium lists the files of a project.
    if (!m_path.isEmpty() && m_gitRoot.isEmpty()) {
        const QDir folder = QFileInfo(m_path).absoluteDir();
        m_folderStamp = QFileInfo(folder.absolutePath()).lastModified();
        QTreeWidgetItem* group = item(nullptr, tr("Files in %1").arg(folder.dirName()), QStringLiteral("folder-open"), ProjectItem::Group, QStringLiteral("files"));
        group->setToolTip(0, QDir::toNativeSeparators(folder.absolutePath()));
        // Folders first, then files, as a file manager; a few levels deep, so the Gerbers in gerber/ are there too.
        int listed = 0;
        const std::function<void(const QDir&, QTreeWidgetItem*, const QString&, int)> list = [&](const QDir& here, QTreeWidgetItem* parent, const QString& relative, int depth) {
            if (depth < 3) {
                for (const QFileInfo& sub : here.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
                    if (sub.fileName().startsWith(QLatin1Char('.')) || listed >= 400) continue;
                    const QString inside = relative.isEmpty() ? sub.fileName() : relative + QLatin1Char('/') + sub.fileName();
                    QTreeWidgetItem* made = item(parent, sub.fileName(), QStringLiteral("folder"), ProjectItem::Group, QStringLiteral("dir:") + inside);
                    made->setToolTip(0, QDir::toNativeSeparators(sub.absoluteFilePath()));
                    ++listed;
                    list(QDir(sub.absoluteFilePath()), made, inside, depth + 1);
                    if (made->childCount() == 0) delete made;
                }
            }
            for (const QFileInfo& file : here.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
                if (file.fileName().startsWith(QLatin1Char('.')) || listed >= 400) continue;
                QTreeWidgetItem* entry = item(parent, file.fileName(), QString(), ProjectItem::File, QString());
                entry->setIcon(0, m_fileIcons.icon(file));
                entry->setData(0, Qt::UserRole, file.absoluteFilePath());
                entry->setToolTip(0, file.suffix().compare(QStringLiteral("ctrlboard"), Qt::CaseInsensitive) == 0 ? tr("Double click opens it") : tr("A click shows it on a tab of its own"));
                if (GerberViewer::isManufacturingFile(file.fileName())) {
                    entry->setIcon(0, Icons::forTree(QStringLiteral("stack-2")));
                    entry->setToolTip(0, tr("A click shows it with the other manufacturing files of its folder in the Gerber viewer"));
                }
                ++listed;
            }
        };
        list(folder, group, QString(), 0);
    }
    m_sheets->expandAll();
    for (QTreeWidgetItemIterator it(m_sheets); *it; ++it) {
        const QString key = (*it)->data(0, Qt::UserRole + 2).toString();
        if (closed.contains(key) && !key.isEmpty()) (*it)->setExpanded(false);
        // The folders of files start folded; those of a small repository unfolded.
        const bool folder = key.startsWith(QStringLiteral("dir:")) || (key.startsWith(QStringLiteral("git:")) && m_gitFiles.size() > 60);
        if (folder && !opened.contains(key)) (*it)->setExpanded(false);
    }
    m_sheets->verticalScrollBar()->setValue(scrolled);
    showInTree();
}

void MainWindow::showInTree() {
    if (!m_sheets || m_sheets->topLevelItemCount() == 0) return;
    const DocumentPage* document = qobject_cast<DocumentPage*>(m_tabs->currentWidget());
    const int page = pageOfPanels();
    const bool in3d = page == OnBoard && m_view->is3d();
    QVariantList sheet;
    for (const int step : m_schematic->sheetPath()) sheet << step;
    const QString board = m_path.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(m_path).absoluteFilePath());
    const QString shownFile = document ? (document->property("shownFile").isValid() ? document->property("shownFile").toString() : document->path()) : QString();
    QTreeWidgetItem* shown = nullptr;     // what is on the page in front
    QTreeWidgetItem* boardFile = nullptr;
    const QSignalBlocker quiet(m_sheets);
    for (QTreeWidgetItemIterator it(m_sheets); *it; ++it) {
        QTreeWidgetItem* entry = *it;
        const auto kind = static_cast<ProjectItem>(entry->data(0, Qt::UserRole + 1).toInt());
        bool open = false, bold = false;
        switch (kind) {
            case ProjectItem::Sheet: open = page == OnSchematic && entry->data(0, Qt::UserRole).toList() == sheet; break;
            case ProjectItem::Board: open = page == OnBoard && !in3d; break;
            case ProjectItem::View3d: open = in3d; break;
            case ProjectItem::Library: open = page == OnLibrary; break;
            case ProjectItem::File: {
                const QString path = entry->data(0, Qt::UserRole).toString();
                open = document && path.compare(shownFile, Qt::CaseInsensitive) == 0;
                if (!board.isEmpty() && path.endsWith(QStringLiteral(".ctrlboard"), Qt::CaseInsensitive) && QFileInfo(path) == QFileInfo(board)) {
                    boardFile = entry;
                    bold = true;   // the board that is open, whichever page of it is in front
                }
                break;
            }
            case ProjectItem::Repository: bold = !m_gitRoot.isEmpty() && entry->parent() && QDir::cleanPath(entry->data(0, Qt::UserRole).toString()) == m_gitRoot; break;
            default: break;
        }
        if (open && !shown) shown = entry;
        QFont font = entry->font(0);
        if (font.bold() != (open || bold)) {
            font.setBold(open || bold);
            entry->setFont(0, font);
        }
    }
    if (!shown) {
        if (page == OnDocument) m_sheets->setCurrentItem(nullptr);   // the start page: nothing of the tree
        return;
    }
    // The file of the board, when it is the one chosen, stays chosen: it is open too.
    if (boardFile && m_sheets->currentItem() == boardFile && page == OnBoard && !in3d) return;
    for (QTreeWidgetItem* parent = shown->parent(); parent; parent = parent->parent()) parent->setExpanded(true);
    m_sheets->setCurrentItem(shown);
    m_sheets->scrollToItem(shown);   // moves only when it is out of sight
}

void MainWindow::refreshLayers(bool rebuild) {
    const core::Board& board = m_session.board;
    const std::vector<BoardView::DrawRow>& drawRows = BoardView::drawRows();
    const int rows = board.copperLayers + static_cast<int>(drawRows.size());
    m_refreshing = true;
    if (rebuild || m_layers->topLevelItemCount() != rows) {
        m_layers->clear();
        for (int row = 0; row < rows; ++row) {
            const bool copper = row < board.copperLayers;
            auto* item = new QTreeWidgetItem(m_layers);
            item->setText(1, copper ? QString::fromStdString(board.layerName(row)) : BoardView::drawRowName(drawRows[static_cast<std::size_t>(row - board.copperLayers)]));
            QPixmap swatch(14, 14);
            swatch.fill(copper ? BoardView::layerColour(row, board.copperLayers) : BoardView::drawRowColour(drawRows[static_cast<std::size_t>(row - board.copperLayers)]));
            item->setIcon(1, QIcon(swatch));
            item->setToolTip(0, tr("Show or hide the layer"));
        }
    }
    for (int row = 0; row < rows; ++row) {
        const bool visible = row < board.copperLayers ? m_view->layerVisible(row) : m_view->drawRowVisible(row - board.copperLayers);
        m_layers->topLevelItem(row)->setIcon(0, Icons::forTree(visible ? "eye" : "circle"));
    }
    // The layer that is worked on: the drawing layer chosen last, until a copper layer is chosen or another is active.
    if (m_view->activeLayer() != m_layerSeen) m_drawRow = -1;
    m_layerSeen = m_view->activeLayer();
    m_layers->setCurrentItem(m_layers->topLevelItem(m_drawRow >= 0 && board.copperLayers + m_drawRow < rows ? board.copperLayers + m_drawRow : m_view->activeLayer()));
    if (m_layerBar) {
        std::vector<LayerBar::Layer> chips;
        for (int layer = 0; layer < board.copperLayers; ++layer) {
            chips.push_back({QString::fromStdString(board.layerName(layer)), BoardView::layerColour(layer, board.copperLayers), m_view->layerVisible(layer)});
        }
        m_layerBar->setLayers(chips, m_view->activeLayer());
    }
    m_refreshing = false;
}

void MainWindow::refreshNets() {
    const core::Board& board = m_session.board;
    std::map<int, int> pads;
    for (const core::Footprint& footprint : board.footprints) {
        for (const core::Pad& pad : footprint.pads) {
            ++pads[pad.net];
        }
    }
    std::map<int, int> open;
    int total = 0;
    for (const core::Airwire& wire : m_view->airwires()) {
        ++open[wire.net];
        ++total;
    }
    std::map<int, int> pairOf;
    for (const core::DiffPair& pair : core::findDiffPairs(board)) {
        pairOf[pair.positive] = pair.negative;
        pairOf[pair.negative] = pair.positive;
    }
    m_refreshing = true;
    const int selected = m_nets->currentItem() ? m_nets->currentItem()->data(0, Qt::UserRole).toInt() : 0;
    m_nets->clear();
    for (std::size_t net = 1; net < board.nets.size(); ++net) {
        auto* item = new QTreeWidgetItem(m_nets);
        item->setText(0, QString::fromStdString(board.nets[net].name));
        item->setToolTip(0, item->text(0));
        item->setText(1, QString::number(pads[static_cast<int>(net)]));
        item->setText(2, open[static_cast<int>(net)] ? QString::number(open[static_cast<int>(net)]) : QString());
        const double length = core::netLength(board, static_cast<int>(net));
        item->setText(3, length > 0 ? QString::number(length / 1e6, 'f', 2) : QString());
        const auto pair = pairOf.find(static_cast<int>(net));
        if (pair != pairOf.end()) {
            item->setToolTip(0, item->text(0) + QStringLiteral("\n") + tr("Differential pair with %1").arg(QString::fromStdString(board.nets[static_cast<std::size_t>(pair->second)].name)));
            item->setToolTip(3, item->toolTip(0));
        }
        item->setData(0, Qt::UserRole, static_cast<int>(net));
        if (static_cast<int>(net) == selected) {
            m_nets->setCurrentItem(item);
        }
    }
    m_refreshing = false;
    m_open->setText(total == 0 ? tr("All connected") : tr("Open connections: %1").arg(total));
    // The status: a part is placed when it stands on the board; a net of two pads or more is routed when
    // nothing of it is left open; it has one connection fewer than pads.
    QPolygonF outline;
    for (const core::Point& p : board.outline) outline << QPointF(static_cast<double>(p.x), static_cast<double>(p.y));
    int placed = 0;
    for (const core::Footprint& footprint : board.footprints) {
        if (outline.size() < 3 || outline.containsPoint(QPointF(static_cast<double>(footprint.position.x), static_cast<double>(footprint.position.y)), Qt::OddEvenFill)) ++placed;
    }
    int nets = 0, routedNets = 0, connections = 0;
    for (const auto& [net, count] : pads) {
        if (net <= 0 || count < 2) continue;
        ++nets;
        connections += count - 1;
        if (open[net] == 0) ++routedNets;
    }
    const int counts[3][2] = {{placed, static_cast<int>(board.footprints.size())}, {routedNets, nets}, {std::max(0, connections - total), connections}};
    for (int row = 0; row < 3; ++row) {
        m_statusBars[row]->setRange(0, std::max(1, counts[row][1]));
        m_statusBars[row]->setValue(counts[row][1] == 0 ? 1 : counts[row][0]);
        m_statusCounts[row]->setText(QStringLiteral("%1/%2").arg(counts[row][0]).arg(counts[row][1]));
    }
    refreshStatusProblems();
    refreshBoardInfo();
}

QString MainWindow::boardInfoText(const core::Board& board) {
    const auto mm = [](double value, int decimals = 2) { return QLocale().toString(value, 'f', decimals); };
    QStringList rows;
    const auto row = [&rows](const QString& name, const QString& value) {
        rows << QStringLiteral("<tr><td>%1</td><td align=\"right\">&nbsp;&nbsp;%2</td></tr>").arg(name.toHtmlEscaped(), value);
    };
    if (board.outline.size() >= 3) {
        double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
        for (const core::Point& p : board.outline) {
            minX = std::min(minX, core::toMm(p.x)), maxX = std::max(maxX, core::toMm(p.x));
            minY = std::min(minY, core::toMm(p.y)), maxY = std::max(maxY, core::toMm(p.y));
        }
        // The area by the shoelace sum, the cutouts taken away.
        const auto area = [](const std::vector<core::Point>& polygon) {
            double twice = 0;
            for (std::size_t i = 0; i < polygon.size(); ++i) {
                const core::Point& a = polygon[i];
                const core::Point& b = polygon[(i + 1) % polygon.size()];
                twice += core::toMm(a.x) * core::toMm(b.y) - core::toMm(b.x) * core::toMm(a.y);
            }
            return std::abs(twice) / 2;
        };
        double surface = area(board.outline);
        for (const std::vector<core::Point>& cutout : board.cutouts) surface -= area(cutout);
        row(tr("Size"), QStringLiteral("%1 \u00d7 %2 mm").arg(mm(maxX - minX), mm(maxY - minY)));
        row(tr("Area"), QStringLiteral("%1 mm\u00b2").arg(mm(surface, 1)));
    } else {
        row(tr("Size"), tr("no outline yet"));
    }
    row(tr("Copper layers"), QString::number(board.copperLayers));
    row(tr("Thickness"), QStringLiteral("%1 mm").arg(mm(core::toMm(board.thickness))));
    const std::vector<core::Board::StackLayer> stack = core::stackupOf(board);
    for (const core::Board::StackLayer& layer : stack) {
        if (!layer.copper) continue;
        row(tr("Copper"), QStringLiteral("%1 \u00b5m").arg(mm(core::toMm(layer.thickness) * 1000, 0)));
        break;
    }
    double length = 0;
    for (const core::Track& track : board.tracks) {
        length += core::trackLength(track) / 1e6;
    }
    int drilled = static_cast<int>(board.vias.size());
    for (const core::Footprint& footprint : board.footprints) {
        for (const core::Pad& pad : footprint.pads) drilled += pad.drill > 0 ? 1 : 0;
    }
    row(tr("Parts"), QString::number(board.footprints.size()));
    row(tr("Tracks"), QStringLiteral("%1 (%2 mm)").arg(board.tracks.size()).arg(mm(length, 0)));
    row(tr("Vias"), QString::number(board.vias.size()));
    row(tr("Drilled holes"), QString::number(drilled + static_cast<int>(core::mechanicalHoles(board).size())));
    return QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"1\">") + rows.join(QString()) + QStringLiteral("</table>");
}

void MainWindow::refreshBoardInfo() {
    if (m_boardInfo) m_boardInfo->setText(boardInfoText(m_session.board));
}

void MainWindow::refreshStatusProblems() {
    if (!m_statusProblems) return;
    const int found = m_problems ? m_problems->count() : 0;
    m_statusProblems->setText(found == 0 ? tr("none") : QString::number(found));
    m_statusProblems->setStyleSheet(found == 0 ? QString() : QStringLiteral("color: #ff5a4f; font-weight: 600;"));
}

// The parts selected now, when there are several: symbols of the sheet shown, or footprints of the board.
static std::vector<int> severalSelected(bool schematic, SchematicView* sheetView, BoardView* boardView) {
    std::vector<int> picked;
    if (schematic) {
        for (const SchematicView::Selection& item : sheetView->selected()) {
            if (item.kind == SchematicView::Selection::Kind::Symbol && item.index < static_cast<int>(sheetView->sheet().symbols.size())) picked.push_back(item.index);
        }
    } else if (boardView->selection().kind == BoardView::Selection::Kind::Footprint) {
        picked = boardView->selectedFootprints();
    }
    return picked.size() >= 2 ? picked : std::vector<int>{};
}

bool MainWindow::showSeveral() {
    const bool schematic = onSchematic();
    const std::vector<int> picked = severalSelected(schematic, m_schematic, m_view);
    m_multi.reset();
    m_value->setPlaceholderText(QString());
    m_doNotPlace->setTristate(false);
    if (picked.empty()) return false;
    multiedit::Shared shared;
    if (schematic) {
        std::vector<const core::SchSymbol*> items;
        for (int index : picked) items.push_back(&m_schematic->sheet().symbols[static_cast<std::size_t>(index)]);
        shared = multiedit::shared(items, [](const core::SchSymbol& s) { return s.footprint; });
    } else {
        std::vector<const core::Footprint*> items;
        for (int index : picked) items.push_back(&m_session.board.footprints[static_cast<std::size_t>(index)]);
        shared = multiedit::shared(items, [](const core::Footprint& f) { return f.name; });
    }
    m_refreshing = true;
    // Several at once: what they share can be changed for all; where they are and how they turn cannot.
    for (QWidget* field : std::initializer_list<QWidget*>{m_x, m_y, m_rotation, m_z, m_modelPick, m_modelDrop, m_side}) field->setEnabled(false);
    for (QWidget* field : std::initializer_list<QWidget*>{m_value, m_doNotPlace, m_fields}) field->setEnabled(true);
    for (QDoubleSpinBox* field : {m_x, m_y, m_rotation}) field->setValue(field->minimum());
    m_model->setText(QString());
    m_propertyTitle->setText(tr("<b>%1 parts</b> selected: a change goes to all of them").arg(picked.size()));
    m_value->setText(shared.value ? QString::fromStdString(*shared.value) : QString());
    m_value->setPlaceholderText(shared.value ? QString() : tr("(different)"));
    m_doNotPlace->setTristate(!shared.doNotPlace.has_value());
    m_doNotPlace->setCheckState(!shared.doNotPlace ? Qt::PartiallyChecked : *shared.doNotPlace ? Qt::Checked : Qt::Unchecked);
    const int extra = schematic ? 1 : 0;   // the footprint, in the schematic only
    m_fields->setRowCount(static_cast<int>(shared.fields.size()) + extra + 1);
    int row = 0;
    if (schematic) {
        auto* key = new QTableWidgetItem(tr("Footprint"));
        key->setFlags(key->flags() & ~Qt::ItemIsEditable);
        key->setData(Qt::UserRole, true);
        m_fields->setItem(row, 0, key);
        auto* content = new QTableWidgetItem(shared.footprint ? QString::fromStdString(*shared.footprint) : QString());
        if (!shared.footprint) content->setToolTip(tr("Different on the parts; a footprint typed here goes to all of them."));
        m_fields->setItem(row++, 1, content);
    }
    for (const auto& [key, content] : shared.fields) {
        m_fields->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(key)));
        auto* cell = new QTableWidgetItem(QString::fromStdString(content));
        if (shared.mixed.count(key)) cell->setToolTip(tr("Different on the parts; what is typed here goes to all of them."));
        m_fields->setItem(row++, 1, cell);
    }
    m_fields->setItem(row, 0, new QTableWidgetItem);
    m_fields->setItem(row, 1, new QTableWidgetItem);
    m_multi = shared;
    m_refreshing = false;
    return true;
}

bool MainWindow::applySeveral() {
    if (!m_multi) return false;
    const bool schematic = onSchematic();
    const std::vector<int> picked = severalSelected(schematic, m_schematic, m_view);
    if (picked.empty()) return false;
    multiedit::Typed typed;
    typed.value = m_value->text().trimmed().toStdString();
    if (m_doNotPlace->checkState() != Qt::PartiallyChecked) typed.doNotPlace = m_doNotPlace->checkState() == Qt::Checked;
    for (int row = 0; row < m_fields->rowCount(); ++row) {
        const QTableWidgetItem* key = m_fields->item(row, 0);
        const QString content = m_fields->item(row, 1) ? m_fields->item(row, 1)->text().trimmed() : QString();
        if (key && key->data(Qt::UserRole).toBool()) {
            typed.footprint = content.toStdString();
            continue;
        }
        const QString name = key ? key->text().trimmed() : QString();
        if (!name.isEmpty()) typed.fields[name.toStdString()] = content.toStdString();
    }
    core::Board copy = m_session.board;
    bool changed = false;
    if (schematic) {
        core::Schematic& sheet = m_schematic->sheet();
        const auto setFootprint = [](core::SchSymbol& s, const std::string& name) {
            if (s.footprint == name) return false;
            s.footprint = name;
            return true;
        };
        std::vector<core::SchSymbol> before;
        for (int index : picked) before.push_back(sheet.symbols[static_cast<std::size_t>(index)]);
        for (int index : picked) changed = multiedit::apply(sheet.symbols[static_cast<std::size_t>(index)], *m_multi, typed, setFootprint) || changed;
        if (changed) {
            // The step of undo is the board as it was before the change.
            for (std::size_t i = 0; i < picked.size(); ++i) std::swap(before[i], sheet.symbols[static_cast<std::size_t>(picked[i])]);
            m_session.checkpoint();
            for (std::size_t i = 0; i < picked.size(); ++i) std::swap(before[i], sheet.symbols[static_cast<std::size_t>(picked[i])]);
        }
    } else {
        const auto noFootprint = [](core::Footprint&, const std::string&) { return false; };
        for (int index : picked) changed = multiedit::apply(copy.footprints[static_cast<std::size_t>(index)], *m_multi, typed, noFootprint) || changed;
        if (changed) {
            m_session.checkpoint();
            m_session.board.footprints = copy.footprints;
        }
    }
    if (changed) m_session.notify();
    return true;
}

// The state of the board and the selection filter stand in the panel while no part is selected; a part takes their
// place with its own fields, which would else begin below the edge of the panel.
void MainWindow::showBoardStatus() {
    if (!m_status) return;
    const BoardView::Selection::Kind kind = m_view->selection().kind;
    const bool part = kind == BoardView::Selection::Kind::Footprint || kind == BoardView::Selection::Kind::Part;
    m_status->setVisible((pageOfPanels() & OnBoard) != 0 && !part);
}

void MainWindow::refreshProperties() {
    showBoardStatus();
    if (showSeveral()) return;
    const core::Board& board = m_session.board;
    // With nothing to edit the fields are empty: grey fields with the numbers of something selected before
    // read as if they were of something. (Rows are not hidden: Qt 6.4's form layout writes past its memory
    // when rows come and go while it is laid out.)
    const auto showFields = [this](bool on, bool solidToo) {
        if (on) return;
        m_value->clear();
        m_doNotPlace->setChecked(false);
        if (solidToo) return;
        for (QDoubleSpinBox* field : {m_x, m_y, m_rotation}) field->setValue(field->minimum());  // shown blank
    };
    // What only a part on the board has: its height, its 3D model, its side. A symbol has none of these.
    const bool schematicShown = onSchematic();
    if (m_propertyForm) {
        for (QWidget* field : std::initializer_list<QWidget*>{m_z, m_model, m_modelButtonsRow, m_side}) m_propertyForm->setRowVisible(field, !schematicShown);
    }
    if (schematicShown) {
        // The part selected in the schematic: what it is, its value and its fields.
        const SchematicView::Selection picked = m_schematic->selection();
        const bool symbol = picked.kind == SchematicView::Selection::Kind::Symbol &&
                            picked.index < static_cast<int>(m_schematic->sheet().symbols.size());
        m_refreshing = true;
        for (QWidget* field : std::initializer_list<QWidget*>{m_modelPick, m_modelDrop, m_side, m_z}) {
            field->setEnabled(false);
        }
        for (QWidget* field : std::initializer_list<QWidget*>{m_value, m_x, m_y, m_rotation, m_doNotPlace, m_fields}) {
            field->setEnabled(symbol);
        }
        m_model->setText(QString());
        m_z->setValue(0);
        m_fields->setRowCount(0);
        showFields(symbol, false);
        if (symbol) {
            const core::SchSymbol& part = m_schematic->sheet().symbols[picked.index];
            m_propertyTitle->setText(QStringLiteral("<b>%1</b>  %2 → %3")
                                         .arg(QString::fromStdString(part.reference).toHtmlEscaped(),
                                              QString::fromStdString(part.symbol.name).toHtmlEscaped(),
                                              part.footprint.empty() ? tr("no footprint") : QString::fromStdString(part.footprint).toHtmlEscaped()));
            m_value->setText(QString::fromStdString(part.value));
            m_x->setValue(toMm(part.position.x));
            m_y->setValue(toMm(part.position.y));
            m_rotation->setValue(part.rotation);
            m_doNotPlace->setChecked(part.doNotPlace);
            m_fields->setRowCount(static_cast<int>(part.fields.size()) + 1);
            int row = 0;
            for (const auto& [key, content] : part.fields) {
                m_fields->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(key)));
                m_fields->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(content)));
                m_fields->item(row, 1)->setToolTip(QString::fromStdString(content));
                ++row;
            }
            m_fields->setItem(row, 0, new QTableWidgetItem);
            m_fields->setItem(row, 1, new QTableWidgetItem);
        } else if (picked.kind == SchematicView::Selection::Kind::Label && picked.index < static_cast<int>(m_schematic->sheet().labels.size())) {
            m_propertyTitle->setText(tr("Net name <b>%1</b>").arg(QString::fromStdString(m_schematic->sheet().labels[picked.index].net).toHtmlEscaped()));
        } else if (picked.kind == SchematicView::Selection::Kind::Wire) {
            m_propertyTitle->setText(tr("Wire"));
        } else if (picked.kind == SchematicView::Selection::Kind::Sheet && picked.index < static_cast<int>(m_schematic->sheet().boxes.size())) {
            const core::SchSheetBox& box = m_schematic->sheet().boxes[static_cast<std::size_t>(picked.index)];
            m_propertyTitle->setText(tr("Sheet <b>%1</b>, %2 pins. A double-click opens it, E changes its name and pins.")
                                         .arg(QString::fromStdString(box.name).toHtmlEscaped()).arg(box.pins.size()));
        } else {
            m_propertyTitle->setText(tr("Nothing selected"));
        }
        m_refreshing = false;
        return;
    }
    const BoardView::Selection selection = m_view->selection();
    const bool part = selection.kind == BoardView::Selection::Kind::Footprint &&
                      selection.index < static_cast<int>(board.footprints.size());
    m_refreshing = true;
    const bool solid = selection.kind == BoardView::Selection::Kind::Part &&
                       selection.index < static_cast<int>(board.parts.size());
    for (QWidget* field : std::initializer_list<QWidget*>{m_value, m_modelPick, m_modelDrop, m_side, m_doNotPlace, m_fields}) {
        field->setEnabled(part);
    }
    for (QWidget* field : std::initializer_list<QWidget*>{m_x, m_y, m_rotation}) {
        field->setEnabled(part || solid);
    }
    m_z->setEnabled(solid);
    m_z->setValue(0);
    m_model->setText(QString());
    m_fields->setRowCount(0);
    showFields(part, solid);
    if (part) {
        const core::Footprint& footprint = board.footprints[selection.index];
        m_propertyTitle->setText(QStringLiteral("<b>%1</b>  %2").arg(QString::fromStdString(footprint.reference).toHtmlEscaped(),
                                                                    QString::fromStdString(footprint.name).toHtmlEscaped()));
        m_value->setText(QString::fromStdString(footprint.value));
        m_x->setValue(toMm(footprint.position.x));
        m_y->setValue(toMm(footprint.position.y));
        m_rotation->setValue(footprint.rotation);
        m_model->setText(footprint.model ? tr("%1, %2 mm tall").arg(QString::fromStdString(footprint.model->source)).arg(footprint.model->max[2], 0, 'f', 2)
                                         : tr("None: the part is not drawn in 3D"));
        m_model->setToolTip(m_model->text());
        m_modelDrop->setEnabled(footprint.model != nullptr);
        m_side->setCurrentIndex(footprint.side == core::Side::Front ? 0 : 1);
        m_doNotPlace->setChecked(footprint.doNotPlace);
        m_fields->setRowCount(static_cast<int>(footprint.fields.size()) + 1);
        int row = 0;
        for (const auto& [key, content] : footprint.fields) {
            m_fields->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(key)));
            m_fields->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(content)));
            m_fields->item(row, 1)->setToolTip(QString::fromStdString(content));
            ++row;
        }
        m_fields->setItem(row, 0, new QTableWidgetItem);
        m_fields->setItem(row, 1, new QTableWidgetItem);
    } else if (solid) {
        const core::MechPart& item = board.parts[selection.index];
        const core::Bounds3 room = core::partBounds(item);
        m_propertyTitle->setText(tr("<b>%1</b>  %2 × %3 × %4 mm")
                                     .arg(QString::fromStdString(item.name).toHtmlEscaped())
                                     .arg(room.max.x - room.min.x, 0, 'f', 1)
                                     .arg(room.max.y - room.min.y, 0, 'f', 1)
                                     .arg(room.max.z - room.min.z, 0, 'f', 1));
        m_x->setValue(toMm(item.position.x));
        m_y->setValue(toMm(item.position.y));
        m_z->setValue(toMm(item.z));
        m_rotation->setValue(item.rotation);
    } else if (selection.kind == BoardView::Selection::Kind::Dimension &&
               selection.index < static_cast<int>(board.dimensions.size())) {
        const core::Dimension& dimension = board.dimensions[selection.index];
        QString value = QStringLiteral("?");
        try {
            value = QString::number(core::measure(board, dimension), 'f', 2);
        } catch (const std::exception&) {
        }
        m_propertyTitle->setText(tr("Dimension <b>%1</b>: %2 mm along %3. Double-click it to give it a value.")
                                     .arg(QString::fromStdString(dimension.name).toHtmlEscaped(), value,
                                          QString(QChar::fromLatin1(dimension.axis)).toUpper()));
    } else if (selection.kind == BoardView::Selection::Kind::Track && selection.index < static_cast<int>(board.tracks.size())) {
        const core::Track& track = board.tracks[selection.index];
        m_propertyTitle->setText(tr("Track, net %1, %2, %3 mm wide")
                                     .arg(QString::fromStdString(board.nets[track.net].name).toHtmlEscaped(),
                                          QString::fromStdString(board.layerName(track.layer)))
                                     .arg(toMm(track.width), 0, 'f', 2));
    } else if (selection.kind == BoardView::Selection::Kind::Via && selection.index < static_cast<int>(board.vias.size())) {
        m_propertyTitle->setText(tr("Via, net %1").arg(QString::fromStdString(board.nets[board.vias[selection.index].net].name).toHtmlEscaped()));
    } else {
        m_propertyTitle->setText(tr("Nothing selected"));
    }
    m_refreshing = false;
}

void MainWindow::applyProperties() {
    if (m_refreshing) return;
    if (applySeveral()) return;
    core::Board& board = m_session.board;
    if (onSchematic()) {
        const SchematicView::Selection picked = m_schematic->selection();
        if (m_refreshing || picked.kind != SchematicView::Selection::Kind::Symbol ||
            picked.index >= static_cast<int>(m_schematic->sheet().symbols.size())) {
            return;
        }
        core::SchSymbol changed = m_schematic->sheet().symbols[picked.index];
        changed.value = m_value->text().toStdString();
        changed.position = SchematicView::snapped({fromMm(m_x->value()), fromMm(m_y->value())});
        changed.rotation = ((static_cast<int>(std::lround(m_rotation->value() / 90.0)) * 90) % 360 + 360) % 360;
        changed.doNotPlace = m_doNotPlace->isChecked();
        changed.fields.clear();
        for (int row = 0; row < m_fields->rowCount(); ++row) {
            const QString key = m_fields->item(row, 0) ? m_fields->item(row, 0)->text().trimmed() : QString();
            const QString content = m_fields->item(row, 1) ? m_fields->item(row, 1)->text().trimmed() : QString();
            if (!key.isEmpty() && !content.isEmpty()) {
                changed.fields[key.toStdString()] = content.toStdString();
            }
        }
        const core::SchSymbol& current = m_schematic->sheet().symbols[picked.index];
        if (changed.value == current.value && changed.position == current.position && changed.rotation == current.rotation &&
            changed.doNotPlace == current.doNotPlace && changed.fields == current.fields) {
            return;
        }
        m_session.checkpoint();
        m_schematic->sheet().symbols[picked.index] = changed;
        m_session.notify();
        return;
    }
    const BoardView::Selection selection = m_view->selection();
    if (!m_refreshing && selection.kind == BoardView::Selection::Kind::Part &&
        selection.index < static_cast<int>(board.parts.size())) {
        core::MechPart moved = board.parts[selection.index];
        moved.position = {fromMm(m_x->value()), fromMm(m_y->value())};
        moved.z = fromMm(m_z->value());
        moved.rotation = m_rotation->value();
        const core::MechPart& now = board.parts[selection.index];
        if (moved.position == now.position && moved.z == now.z && moved.rotation == now.rotation) {
            return;
        }
        m_session.checkpoint();
        board.parts[selection.index] = moved;
        m_session.notify();
        return;
    }
    if (m_refreshing || selection.kind != BoardView::Selection::Kind::Footprint ||
        selection.index >= static_cast<int>(board.footprints.size())) {
        return;
    }
    core::Footprint changed = board.footprints[selection.index];
    changed.value = m_value->text().toStdString();
    changed.position = {fromMm(m_x->value()), fromMm(m_y->value())};
    changed.rotation = m_rotation->value();
    changed.side = m_side->currentIndex() == 0 ? core::Side::Front : core::Side::Back;
    changed.doNotPlace = m_doNotPlace->isChecked();
    changed.fields.clear();
    for (int row = 0; row < m_fields->rowCount(); ++row) {
        const QString key = m_fields->item(row, 0) ? m_fields->item(row, 0)->text().trimmed() : QString();
        const QString content = m_fields->item(row, 1) ? m_fields->item(row, 1)->text().trimmed() : QString();
        if (!key.isEmpty() && !content.isEmpty()) {
            changed.fields[key.toStdString()] = content.toStdString();
        }
    }

    const core::Footprint& current = board.footprints[selection.index];
    if (changed.value == current.value && changed.position == current.position && changed.rotation == current.rotation &&
        changed.side == current.side && changed.doNotPlace == current.doNotPlace && changed.fields == current.fields) {
        return;
    }
    m_session.checkpoint();
    board.footprints[selection.index] = changed;
    if (!board.zones.empty()) {
        core::fillZones(board);
    }
    m_session.notify();
}

void MainWindow::refreshTitle() {
    const bool changed = io::writeBoard(m_session.board) != m_saved;
    const QString name = m_path.isEmpty() ? QString::fromStdString(m_session.board.name) : QFileInfo(m_path).fileName();
    // A variant shown in the windows is named in the title, so that a crossed-out part is no surprise.
    const core::Board& board = m_session.board;
    const QString variant = board.findVariant(board.shownVariant) >= 0 ? tr(" [variant %1]").arg(QString::fromStdString(board.shownVariant)) : QString();
    setWindowTitle(QStringLiteral("%1%2%3 - ctrlEDA").arg(name, changed ? QStringLiteral(" *") : QString(), variant));
    if (m_variant) {
        QStringList names{tr("No variant")};
        for (const core::Board::Variant& one : board.variants) names << QString::fromStdString(one.name);
        QStringList have;
        for (int i = 0; i < m_variant->count(); ++i) have << m_variant->itemText(i);
        const QSignalBlocker quiet(m_variant);
        if (have != names) {
            m_variant->clear();
            m_variant->addItems(names);
        }
        m_variant->setCurrentIndex(board.findVariant(board.shownVariant) + 1);
        m_variantAction->setVisible(!board.variants.empty());
    }
}

// ---- files --------------------------------------------------------------------

bool MainWindow::confirmDiscard() {
    if (io::writeBoard(m_session.board) == m_saved) {
        return true;
    }
    const auto answer = QMessageBox::question(this, tr("Unsaved Changes"), tr("The board has changes that are not saved. Save them?"),
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (answer == QMessageBox::Save) {
        return save();
    }
    return answer == QMessageBox::Discard;
}

void MainWindow::boardInFile() {
    m_recovery->clear();
    m_copied.clear();
}

bool MainWindow::keepCopy() {
    const std::string text = io::writeBoard(m_session.board);
    if (text == m_saved) {
        if (m_recovery->hasCopy()) boardInFile();   // changed back to what the file holds
        return false;
    }
    if (text == m_copied && m_recovery->hasCopy()) return false;
    const QString name = m_path.isEmpty() ? QString::fromStdString(m_session.board.name) : QFileInfo(m_path).fileName();
    if (!m_recovery->store(text, name, m_path)) {
        statusBar()->showMessage(tr("No copy of the unsaved changes could be written to %1.").arg(QDir::toNativeSeparators(Recovery::folder())), 8000);
        return false;
    }
    m_copied = text;
    return true;
}

void MainWindow::offerRecovery() {
    std::vector<Recovery::Entry> entries = Recovery::orphans();
    if (entries.empty()) return;
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("recovery"));
    dialog.setWindowTitle(tr("Recover Unsaved Work"));
    auto* column = new QVBoxLayout(&dialog);
    auto* about = new QLabel(tr("ctrlEDA ended without saving these boards. A copy of their last changes was kept:"), &dialog);
    about->setWordWrap(true);
    column->addWidget(about);
    auto* list = new QListWidget(&dialog);
    list->setObjectName(QStringLiteral("copies"));
    const auto fill = [&] {
        list->clear();
        for (const Recovery::Entry& entry : entries) {
            QString line = tr("%1 – copy of %2").arg(entry.name, QLocale().toString(entry.made, QLocale::ShortFormat));
            line += QStringLiteral("\n") + (entry.path.isEmpty() ? tr("never saved") : QDir::toNativeSeparators(entry.path));
            // Saved after the copy was made (by another start of the program, by hand): the copy may be older than the file.
            if (entry.fileSaved.isValid() && entry.fileSaved > entry.made) {
                line += QStringLiteral("\n") + tr("The file was saved later, %1: the copy may be older than the file.").arg(QLocale().toString(entry.fileSaved, QLocale::ShortFormat));
            }
            list->addItem(line);
        }
        list->setCurrentRow(0);
    };
    fill();
    column->addWidget(list, 1);
    auto* buttons = new QDialogButtonBox(&dialog);
    QPushButton* recover = buttons->addButton(tr("Recover"), QDialogButtonBox::AcceptRole);
    recover->setObjectName(QStringLiteral("recover"));
    QPushButton* remove = buttons->addButton(tr("Delete Copy"), QDialogButtonBox::DestructiveRole);
    remove->setObjectName(QStringLiteral("delete"));
    QPushButton* later = buttons->addButton(tr("Later"), QDialogButtonBox::RejectRole);
    later->setObjectName(QStringLiteral("later"));
    recover->setDefault(true);
    column->addWidget(buttons);
    connect(recover, &QPushButton::clicked, &dialog, [&] {
        const int row = list->currentRow();
        if (row < 0) return;
        if (recoverCopy(entries[static_cast<std::size_t>(row)])) dialog.accept();
    });
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        const int row = list->currentRow();
        if (row < 0) return;
        if (QMessageBox::question(&dialog, tr("Delete Copy"), tr("Delete the copy of %1? Its unsaved changes are then lost.").arg(entries[static_cast<std::size_t>(row)].name)) != QMessageBox::Yes) return;
        Recovery::discard(entries[static_cast<std::size_t>(row)].id);
        entries.erase(entries.begin() + row);
        if (entries.empty()) {
            dialog.accept();
        } else {
            fill();
        }
    });
    connect(later, &QPushButton::clicked, &dialog, &QDialog::reject);
    dialog.resize(640, 320);
    dialog.exec();
}

bool MainWindow::recoverCopy(const Recovery::Entry& entry) {
    if (!confirmDiscard()) return false;
    const std::string text = Recovery::read(entry.id);
    core::Board board;
    try {
        if (text.empty()) throw std::runtime_error(tr("The copy cannot be read.").toStdString());
        board = io::readBoard(text);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Recover Unsaved Work"), findings::inLanguage(error.what()));
        return false;
    }
    m_session.board = board;
    m_session.undoStack.clear();
    m_session.redoStack.clear();
    m_path = entry.path;
    m_saved.clear();   // not saved: Save writes it to its file, closing asks
    // The copy becomes this window's own: kept again at once, the one left behind deleted.
    boardInFile();
    keepCopy();
    Recovery::discard(entry.id);
    m_view->select({});
    m_session.notify();
    m_view->fit();
    statusBar()->showMessage(tr("Recovered from the copy of %1. Save the board to keep the changes in its file.")
                                 .arg(QLocale().toString(entry.made, QLocale::ShortFormat)), 15000);
    return true;
}

void MainWindow::newBoard() {
    if (!confirmDiscard()) {
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("New Board"));
    auto* form = new QFormLayout(&dialog);
    auto* name = new QLineEdit(tr("Untitled"), &dialog);
    name->selectAll();  // typed over at once
    QDoubleSpinBox* width = lengthBox(100, 1, 2000, 1);
    QDoubleSpinBox* height = lengthBox(80, 1, 2000, 1);
    auto* layers = new QSpinBox(&dialog);
    layers->setRange(1, 32);
    layers->setValue(2);
    form->addRow(tr("Name"), name);
    form->addRow(tr("Width"), width);
    form->addRow(tr("Height"), height);
    form->addRow(tr("Copper layers"), layers);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    core::Board board;
    board.name = name->text().toStdString();
    board.copperLayers = layers->value();
    board.setRectangularOutline(fromMm(width->value()), fromMm(height->value()));
    // The size nobody touched is only a start: the first shape drawn on Edge.Cuts or imported is the board.
    if (width->value() == 100 && height->value() == 80) board.presetOutline = board.outline;
    board.schematic.sheet.paper = "A4";   // a new schematic starts on an A4 sheet; Sheet and Frame changes it
    board.schematic.frame = core::builtinFrame("Standard");
    m_session.board = board;
    m_session.undoStack.clear();
    m_session.redoStack.clear();
    m_path.clear();
    m_saved = io::writeBoard(board);
    boardInFile();
    m_view->select({});
    m_session.notify();
    m_view->fit();
    showWork();
}

void MainWindow::open() {
    if (!confirmDiscard()) {
        return;
    }
    // A project of another program opens here as well; its ending says whose it is.
    const QString path = QFileDialog::getOpenFileName(this, tr("Open Board"), startFolder(),
                                                      tr("Boards and projects") + QStringLiteral(" (*.ctrlboard *.kicad_pro *.kicad_sch *.kicad_pcb *.pro *.sch *.brd *.PrjPcb *.SchDoc *.PcbDoc *.epro *.epro2);;") +
                                                          tr("ctrlEDA boards (*.ctrlboard)"));
    if (path.isEmpty()) return;
    keepFolder(path);
    openAny(path);
}

bool MainWindow::openInPlace(const QString& path) { return confirmDiscard() && openAny(path); }

bool MainWindow::openAny(const QString& path) {
    return QFileInfo(path).suffix().compare(QStringLiteral("ctrlboard"), Qt::CaseInsensitive) == 0 || !QFileInfo::exists(path) ? openFile(path) : importKicadProject(path);
}

bool MainWindow::openFile(const QString& path) {
    try {
        m_session.board = io::loadBoard(path.toStdString());
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Open Board"), findings::inLanguage(error.what()));
        return false;
    }
    m_session.undoStack.clear();
    m_session.redoStack.clear();
    m_path = path;
    m_saved = io::writeBoard(m_session.board);
    boardInFile();
    m_view->select({});
    m_gitRoot = git::topLevel(path);
    refreshGit();
    readNeighbours();
    m_session.notify();
    m_view->fit();
    rememberRecentBoard(path);
    modelsOfConverted();
    showWork();
    return true;
}

QStringList MainWindow::recentBoards() { return QSettings().value(QStringLiteral("files/recent")).toStringList(); }

void MainWindow::rememberRecentBoard(const QString& path) {
    // Not the examples that come with the program: they open as new boards.
    const QString file = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    if (file.startsWith(QDir::cleanPath(QCoreApplication::applicationDirPath()) + QStringLiteral("/examples/"))) return;
    QStringList all = recentBoards();
    all.removeAll(file);
    all.prepend(file);
    while (all.size() > 10) all.removeLast();
    QSettings().setValue(QStringLiteral("files/recent"), all);
}

bool MainWindow::save() {
    if (m_path.isEmpty()) {
        return saveAs();
    }
    try {
        io::saveBoard(m_session.board, m_path.toStdString());
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Save Board"), findings::inLanguage(error.what()));
        return false;
    }
    m_saved = io::writeBoard(m_session.board);
    boardInFile();
    refreshTitle();
    rememberRecentBoard(m_path);
    if (m_gitRoot.isEmpty() || !QDir::cleanPath(QFileInfo(m_path).absoluteFilePath()).startsWith(m_gitRoot + QLatin1Char('/'))) m_gitRoot = git::topLevel(m_path);
    refreshGit();
    return true;
}

// ---- git ------------------------------------------------------------------------

QList<MainWindow::GitRepository> MainWindow::gitRepositories() {
    QList<GitRepository> all;
    QSettings settings;
    const int count = settings.beginReadArray(QStringLiteral("git/repositories"));
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        all.push_back({settings.value(QStringLiteral("url")).toString(), settings.value(QStringLiteral("folder")).toString()});
    }
    settings.endArray();
    return all;
}

static void keepRepositories(const QList<MainWindow::GitRepository>& all) {
    QSettings settings;
    settings.beginWriteArray(QStringLiteral("git/repositories"), static_cast<int>(all.size()));
    for (int i = 0; i < all.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("url"), all[i].url);
        settings.setValue(QStringLiteral("folder"), all[i].folder);
    }
    settings.endArray();
}

QStringList MainWindow::boardsNearby() {
    // Where projects are: the folder for downloads, the repositories known, the folder used last. Not deep and
    // not many files, so that a large disk does not hold the start page up.
    QStringList places{projectsFolder(), QSettings().value(QStringLiteral("folders/last")).toString()};
    for (const GitRepository& repository : gitRepositories()) places << repository.folder;
    std::map<QString, QDateTime> found;
    int looked = 0;
    const std::function<void(const QString&, int)> look = [&](const QString& folder, int depth) {
        for (const QFileInfo& entry : QDir(folder).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name)) {
            if (++looked > 6000) return;
            if (entry.isDir()) {
                if (depth < 4 && !entry.fileName().startsWith(QLatin1Char('.'))) look(entry.absoluteFilePath(), depth + 1);
            } else if (entry.suffix().compare(QStringLiteral("ctrlboard"), Qt::CaseInsensitive) == 0) {
                found[QDir::cleanPath(entry.absoluteFilePath())] = entry.lastModified();
            }
        }
    };
    for (const QString& place : places) {
        if (!place.isEmpty() && QDir(place).exists()) look(place, 0);
    }
    QStringList all;
    for (const auto& [path, when] : found) all << path;
    std::stable_sort(all.begin(), all.end(), [&](const QString& a, const QString& b) { return found[a] > found[b]; });
    return all;
}

// ---- projects of other programs ---------------------------------------------------

QString MainWindow::foreignProject(const QString& path) {
    const QFileInfo file(path);
    const QString ending = file.suffix().toLower(), base = file.absolutePath() + QLatin1Char('/') + file.completeBaseName();
    const auto startsWithText = [&](const char* wanted) {
        QFile look(path);
        return look.open(QIODevice::ReadOnly) && look.read(2000).contains(wanted);
    };
    // Copies KiCad keeps by itself are no projects.
    if (path.contains(QStringLiteral("-backups/")) || file.fileName().startsWith(QStringLiteral("_autosave")) || file.fileName().startsWith(QLatin1Char('.'))) return {};
    // The project file, the board or the schematic of one name are one project.
    const auto kicad = [&]() -> QString {
        for (const char* known : {".kicad_pro", ".pro", ".kicad_pcb", ".kicad_sch", ".sch"}) {
            if (QFileInfo::exists(base + QLatin1String(known))) return base + QLatin1String(known);
        }
        return {};
    };
    // A sheet inside another one has no board of its own: it belongs to the project of its folder.
    const auto ofFolder = [&](const QString& pattern) -> QString {
        const QStringList projects = file.absoluteDir().entryList({pattern}, QDir::Files);
        return projects.size() == 1 ? file.absolutePath() + QLatin1Char('/') + projects.first() : QString();
    };
    if (ending == QStringLiteral("kicad_pcb")) return kicad();
    if (ending == QStringLiteral("kicad_pro")) return QFileInfo::exists(base + QStringLiteral(".kicad_pcb")) || QFileInfo::exists(base + QStringLiteral(".kicad_sch")) ? path : QString();
    if (ending == QStringLiteral("pro")) return QFileInfo::exists(base + QStringLiteral(".kicad_pcb")) || (QFileInfo::exists(base + QStringLiteral(".sch")) && startsWithText("eeschema")) ? path : QString();
    if (ending == QStringLiteral("kicad_sch") || (ending == QStringLiteral("sch") && startsWithText("EESchema"))) {
        const bool own = QFileInfo::exists(base + QStringLiteral(".kicad_pro")) || QFileInfo::exists(base + QStringLiteral(".pro")) || QFileInfo::exists(base + QStringLiteral(".kicad_pcb"));
        const QString folder = own ? QString() : ofFolder(ending == QStringLiteral("sch") ? QStringLiteral("*.pro") : QStringLiteral("*.kicad_pro"));
        return folder.isEmpty() ? kicad() : folder;
    }
    if ((ending == QStringLiteral("sch") || ending == QStringLiteral("brd")) && startsWithText("<eagle")) {
        return QFileInfo::exists(base + QStringLiteral(".brd")) ? base + QStringLiteral(".brd") : path;
    }
    if (ending == QStringLiteral("prjpcb")) return path;
    if (ending == QStringLiteral("schdoc") || ending == QStringLiteral("pcbdoc")) {
        const QString project = ofFolder(QStringLiteral("*.PrjPcb"));
        return project.isEmpty() ? path : project;
    }
    if (ending == QStringLiteral("epro") || ending == QStringLiteral("epro2") || ending == QStringLiteral("json") || ending == QStringLiteral("zip")) {
        return QString::fromStdString(io::easyEdaProject(path.toStdString()));
    }
    return {};
}

QString MainWindow::convertedPath(const QString& project, const QString& which) {
    const QFileInfo file(project);
    QString name = file.completeBaseName();
    if (!which.isEmpty()) name += QStringLiteral(" - ") + QString(which).replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
    return file.absolutePath() + QLatin1Char('/') + name + QStringLiteral(".ctrlboard");
}

QStringList MainWindow::boardsOf(const QString& project) {
    const QString ending = QFileInfo(project).suffix().toLower();
    if (ending != QStringLiteral("epro") && ending != QStringLiteral("epro2") && ending != QStringLiteral("zip") && ending != QStringLiteral("json")) return {};
    QStringList names;
    try {
        for (const std::string& name : io::easyEdaBoards(project.toStdString())) names << QString::fromStdString(name);
    } catch (const std::exception&) {
        return {};   // what is wrong is said when it is read
    }
    return names.size() > 1 ? names : QStringList();
}

bool MainWindow::chooseBoard(const QString& project, QString& which) {
    const QStringList boards = boardsOf(project);
    if (boards.isEmpty()) return true;
    bool ok = false;
    which = QInputDialog::getItem(this, tr("Import EasyEDA Project"), tr("The project holds several boards. Which one?"), boards, 0, false, &ok);
    return ok;
}

// Whose project a file is, and the board read from it. Throws std::runtime_error.
static core::Board readForeign(const QString& path, io::KicadProjectReport* report, bool* fromKicad = nullptr, const QString& which = {}) {
    const QString ending = QFileInfo(path).suffix().toLower();
    if (fromKicad) *fromKicad = false;
    if (ending == QStringLiteral("epro") || ending == QStringLiteral("epro2") || ending == QStringLiteral("json") || ending == QStringLiteral("zip")) {
        return io::importEasyEdaProject(path.toStdString(), report, which.toStdString());
    }
    if (ending == QStringLiteral("prjpcb") || ending == QStringLiteral("schdoc") || ending == QStringLiteral("pcbdoc")) return io::importAltiumProject(path.toStdString(), report);
    if (ending == QStringLiteral("sch") || ending == QStringLiteral("brd")) {
        // KiCad 5 and EAGLE both call a schematic .sch.
        QFile look(path);
        const bool kicad = ending == QStringLiteral("sch") && look.open(QIODevice::ReadOnly) && look.read(200).contains("EESchema");
        if (!kicad) return io::importEagleProject(path.toStdString(), report);
    }
    if (fromKicad) *fromKicad = true;
    return io::importKicadProject(path.toStdString(), report);
}

bool MainWindow::openQuietly(const QString& path, QString* problem) {
    const bool own = QFileInfo(path).suffix().compare(QStringLiteral("ctrlboard"), Qt::CaseInsensitive) == 0 || !QFileInfo::exists(path);
    try {
        m_session.board = own ? io::loadBoard(path.toStdString()) : readForeign(path, nullptr);
    } catch (const std::exception& error) {
        if (problem) *problem = findings::inLanguage(error.what());
        return false;
    }
    m_session.undoStack.clear();
    m_session.redoStack.clear();
    if (own) m_path = path;
    readNeighbours();
    m_saved = io::writeBoard(m_session.board);
    m_view->select({});
    m_schematic->openSheet({});
    m_session.notify();
    m_view->fit();
    return true;
}

QString MainWindow::convertProject(const QString& project, QString* problem, const QString& which) {
    const QString target = convertedPath(project, which);
    if (QFileInfo::exists(target)) return target;   // made before: what was changed in it stays
    try {
        io::saveBoard(readForeign(project, nullptr, nullptr, which), target.toStdString());
        return target;
    } catch (const std::exception& error) {
        if (problem) *problem = findings::inLanguage(error.what());
        return {};
    }
}

bool MainWindow::openForeign(const QString& path) {
    const QString project = foreignProject(path);
    if (project.isEmpty()) return false;
    QString which;
    if (!chooseBoard(project, which)) return false;
    const QString board = convertedPath(project, which);
    if (!m_path.isEmpty() && QFileInfo(board) == QFileInfo(m_path)) {
        showWork();
        return true;
    }
    if (!confirmDiscard()) return false;
    const bool before = QFileInfo::exists(board);
    QString problem;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QString made = convertProject(project, &problem, which);
    QApplication::restoreOverrideCursor();
    if (made.isEmpty()) {
        // Nothing can be written there (or it cannot be read, which the import says): as an unsaved board.
        return importKicadProject(project);
    }
    if (!openFile(made)) return false;
    statusBar()->showMessage((before ? tr("%1 was converted before: opened as it was left.") : tr("Converted to ctrlEDA: %1")).arg(QDir::toNativeSeparators(made)), 12000);
    return true;
}

void MainWindow::modelsOfConverted() {
    core::Board& board = m_session.board;
    if (m_path.isEmpty() || board.footprints.empty() || !QFileInfo::exists(QFileInfo(m_path).absolutePath() + QLatin1Char('/') + QFileInfo(m_path).completeBaseName() + QStringLiteral(".kicad_pcb"))) return;
    // Nothing to look for when every part has its model, or those left (logos, marks) name none; a board
    // converted by an older version, which looked in fewer places, is looked through again.
    int parts = 0, bare = 0;
    bool named = false;
    for (const core::Footprint& footprint : board.footprints) {
        if (footprint.pads.size() < 2) continue;
        ++parts;
        if (footprint.model) continue;
        ++bare;
        named = named || ctrleda::step::namesKicadModel(footprint.modelName);
    }
    if (bare == 0 || (!named && bare * 2 < parts)) return;
    const auto had = std::count_if(board.footprints.begin(), board.footprints.end(), [](const core::Footprint& footprint) { return footprint.model != nullptr; });
    statusBar()->showMessage(tr("Reading the 3D models of the project..."));
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const int found = m_session.modelsForKicadBoard(QFileInfo(m_path).absolutePath().toStdString());
    if (found > had) {
        // Kept, so that the next time they are there at once.
        try {
            io::saveBoard(board, m_path.toStdString());
        } catch (const std::exception&) {
        }
        m_saved = io::writeBoard(board);
        boardInFile();
        m_session.notify();
    }
    QApplication::restoreOverrideCursor();
    statusBar()->showMessage(tr("3D models: %1 of %2 parts.").arg(found).arg(board.footprints.size()), 8000);
}

// ---- tabs of files ----------------------------------------------------------------

void MainWindow::showWork() {
    if (pageOfPanels() != OnDocument) return;
    const core::Board& board = m_session.board;
    showPage(board.footprints.empty() && board.tracks.empty() && !board.schematic.symbols.empty() ? m_schematicPage : m_boardPage);
}

void MainWindow::updateTabs() {
    QTabBar* bar = m_tabs->tabBar();
    for (int i = 0; i < m_tabs->count(); ++i) {
        const QWidget* page = m_tabs->widget(i);
        if (page != m_boardPage && page != m_schematicPage && page != m_library) continue;
        // The three pages of the board stay: no button to close them.
        for (const auto side : {QTabBar::LeftSide, QTabBar::RightSide}) {
            if (QWidget* button = bar->tabButton(i, side)) {
                bar->setTabButton(i, side, nullptr);
                button->deleteLater();
            }
        }
    }
    bar->setVisible(m_tabs->count() > 0);
}

void MainWindow::closeTab(int index) {
    QWidget* page = m_tabs->widget(index);
    if (!page || page == m_boardPage || page == m_schematicPage || page == m_library) return;
    // Back to the work when nothing else was open beside it.
    if (m_tabs->currentWidget() == page && index > 0 && index + 1 >= m_tabs->count()) m_tabs->setCurrentIndex(index - 1);
    m_tabs->removeTab(index);
    if (page == m_start) page->hide();   // kept: it comes back as it was
    else {
        page->setProperty("closing", true);   // opened again before it is gone: a new one
        page->deleteLater();
    }
    updateTabs();
}

DocumentPage* MainWindow::openDocument(const QString& path) {
    // One tab for a file; one that is in a window of its own comes to the front.
    const QString key = DocumentPage::keyOf(path);
    for (DocumentPage* page : findChildren<DocumentPage*>(QStringLiteral("documentPage"))) {
        if (page->key() != key || page->property("closing").toBool()) continue;
        page->setProperty("shownFile", QDir::cleanPath(QFileInfo(path).absoluteFilePath()));   // Gerbers share one tab
        showPage(page);
        showInTree();
        return page;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    auto* page = new DocumentPage(path, this);
    QApplication::restoreOverrideCursor();
    const int index = m_tabs->addTab(page, page->kind() == DocumentPage::Kind::Manufacturing ? Icons::forTree(QStringLiteral("stack-2")) : m_fileIcons.icon(QFileInfo(path)), page->title());
    m_tabs->setTabToolTip(index, QDir::toNativeSeparators(page->path()));
    updateTabs();
    m_tabs->setCurrentIndex(index);
    return page;
}

void MainWindow::tabMenu(const QPoint& where) {
    const int index = m_tabs->tabBar()->tabAt(where);
    QWidget* page = index < 0 ? nullptr : m_tabs->widget(index);
    if (!page) return;
    const bool document = qobject_cast<DocumentPage*>(page) != nullptr, own = page == m_boardPage || page == m_schematicPage || page == m_library;
    QMenu menu(this);
    QAction* apart = document || own ? menu.addAction(Icons::get(QStringLiteral("window")), tr("Open in Its Own Window")) : nullptr;
    QAction* close = own ? nullptr : menu.addAction(tr("Close"));
    QAction* others = menu.addAction(tr("Close All Files"));
    const QAction* chosen = menu.exec(m_tabs->tabBar()->mapToGlobal(where));
    if (!chosen) return;
    if (chosen == apart && own) {
        detachPage(page);
    } else if (chosen == apart) {
        detachDocument(page);
    } else if (chosen == close) {
        closeTab(index);
    } else if (chosen == others) {
        for (int i = m_tabs->count(); i-- > 0;) {
            if (qobject_cast<DocumentPage*>(m_tabs->widget(i))) closeTab(i);
        }
    }
}

void MainWindow::detachDocument(QWidget* page, const QPoint* where) {
    const int index = m_tabs->indexOf(page);
    if (index < 0) return;
    const QString title = m_tabs->tabText(index);
    m_tabs->removeTab(index);
    updateTabs();
    page->setParent(this, Qt::Window);
    page->setAttribute(Qt::WA_DeleteOnClose);
    page->setWindowTitle(QStringLiteral("%1 — ctrlEDA").arg(title));
    page->resize(1000, 720);
    if (where) {
        windowAt(page, *where);
        return;
    }
    page->show();
    keepOnScreen(page);
}

// A window at the place it was dropped: on the monitor of the main window as large as it is, with its title under the
// mouse; on another monitor it fills that.
void MainWindow::windowAt(QWidget* window, QPoint where) {
    const QScreen* target = QGuiApplication::screenAt(where);
    if (!target) target = screen();
    const QRect room = target->availableGeometry();
    window->showNormal();
    if (target != screen()) {
        window->setGeometry(room.adjusted(40, 60, -40, -40));   // the size it goes back to
        window->showMaximized();
    } else {
        window->resize(window->size().boundedTo(room.size() - QSize(16, 48)));
        window->move(where - QPoint(std::min(120, window->width() / 2), 10));
        window->show();
        keepOnScreen(window);
    }
    window->raise();
    window->activateWindow();
}

void MainWindow::detachPageTo(QWidget* page, QPoint where) {
    detachPage(page);
    if (!page->isWindow()) return;
    page->showNormal();
    page->resize(1100, 760);
    windowAt(page, where);
}

// Where a file or folder really lies: git names a folder behind a link by its true place, the window by the link.
static QString realPath(const QString& path) {
    const QFileInfo file(path);
    const QString real = file.canonicalFilePath();
    return real.isEmpty() ? QDir::cleanPath(file.absoluteFilePath()) : real;
}

bool MainWindow::removeRepository(const QString& folder) {
    const QString root = QDir::cleanPath(folder), name = QFileInfo(root).fileName();
    const bool here = QDir(root).exists();
    const qsizetype changed = here ? git::status(root).size() : 0;
    QMessageBox ask(QMessageBox::Question, tr("Remove the Project"), tr("Remove %1 from the list of projects?").arg(name), QMessageBox::NoButton, this);
    ask.setObjectName(QStringLiteral("removeProject"));
    auto* trash = new QCheckBox(tr("Move its folder to the trash too: %1").arg(QDir::toNativeSeparators(root)), &ask);
    trash->setObjectName(QStringLiteral("trashFolder"));
    if (here) {
        ask.setCheckBox(trash);
        if (changed > 0) ask.setInformativeText(tr("Files in it that are changed or new and not in git: %1.").arg(changed));
    }
    QPushButton* yes = ask.addButton(tr("Remove"), QMessageBox::AcceptRole);
    ask.addButton(QMessageBox::Cancel);
    ask.exec();
    if (ask.clickedButton() != yes) return false;
    const bool toTrash = here && trash->isChecked();
    // The project open now is closed with it.
    const QString place = realPath(root) + QLatin1Char('/');
    const auto inside = [&](const QString& path) { return !path.isEmpty() && (realPath(path) + QLatin1Char('/')).startsWith(place, Qt::CaseInsensitive); };
    if (inside(m_path)) {
        if (!confirmDiscard()) return false;
        m_session.board = core::Board{};
        m_session.undoStack.clear();
        m_session.redoStack.clear();
        m_path.clear();
        m_saved = io::writeBoard(m_session.board);
        boardInFile();
        m_view->select({});
        m_schematic->openSheet({});
        m_session.notify();
    }
    if (inside(m_gitRoot)) m_gitRoot.clear();
    for (DocumentPage* page : findChildren<DocumentPage*>(QStringLiteral("documentPage"))) {
        if (!inside(page->path())) continue;
        page->setProperty("closing", true);
        if (const int index = m_tabs->indexOf(page); index >= 0) closeTab(index);
        else page->close();
    }
    forgetRepository(root);
    if (toTrash && !QFile::moveToTrash(root)) {
        gitProblem(tr("Remove the Project"), tr("The folder could not be moved to the trash: %1").arg(QDir::toNativeSeparators(root)));
    }
    refreshGit();
    if (m_refreshStart) m_refreshStart();
    return true;
}

// The last one used first.
void MainWindow::rememberRepository(const QString& url, const QString& folder) {
    QList<GitRepository> all = gitRepositories();
    all.removeIf([&](const GitRepository& known) { return QDir::cleanPath(known.folder) == QDir::cleanPath(folder); });
    all.prepend({url, QDir::cleanPath(folder)});
    keepRepositories(all);
}

void MainWindow::forgetRepository(const QString& folder) {
    QList<GitRepository> all = gitRepositories();
    all.removeIf([&](const GitRepository& known) { return QDir::cleanPath(known.folder) == QDir::cleanPath(folder); });
    keepRepositories(all);
    refreshSheets();
}

bool MainWindow::gitProblem(const QString& title, const QString& what) {
    QString text = what;
    if (git::executable().isEmpty()) {
        text = tr("Git is not installed on this computer. Install it from git-scm.com (Git for Windows) and try again.");
    } else if (what.contains(QStringLiteral("Authentication failed"), Qt::CaseInsensitive) || what.contains(QStringLiteral("could not read Username"), Qt::CaseInsensitive) ||
               what.contains(QStringLiteral("Permission denied"), Qt::CaseInsensitive)) {
        text = tr("Git could not sign in to the repository. Sign in once with git (on Windows the Git Credential Manager asks in its own window), then try again.") + QStringLiteral("\n\n") + what;
    }
    statusBar()->showMessage(title + QStringLiteral(": ") + what.section(QLatin1Char('\n'), -1), 10000);
    if (!qEnvironmentVariableIsSet("CTRLEDA_QUIET_GIT")) QMessageBox::warning(this, title, text);
    return false;
}

void MainWindow::refreshGit() {
    if (!m_gitRoot.isEmpty() && !QDir(m_gitRoot).exists()) m_gitRoot.clear();
    if (m_gitRoot.isEmpty()) {
        m_gitFiles.clear();
        m_gitStatus.clear();
        m_gitBranch.clear();
        m_gitAhead = m_gitBehind = 0;
    } else {
        m_gitFiles = git::files(m_gitRoot);
        m_gitStatus = git::status(m_gitRoot);
        m_gitBranch = git::branch(m_gitRoot);
        git::aheadBehind(m_gitRoot, m_gitAhead, m_gitBehind);
    }
    refreshSheets();
}

// "rev-2" before "rev-10": runs of digits are compared as numbers, on every system alike.
static bool numbersInOrder(const QString& a, const QString& b) {
    qsizetype i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i].isDigit() && b[j].isDigit()) {
            while (i < a.size() && a[i] == QLatin1Char('0')) ++i;
            while (j < b.size() && b[j] == QLatin1Char('0')) ++j;
            qsizetype endA = i, endB = j;
            while (endA < a.size() && a[endA].isDigit()) ++endA;
            while (endB < b.size() && b[endB].isDigit()) ++endB;
            if (endA - i != endB - j) return endA - i < endB - j;
            for (; i < endA; ++i, ++j) {
                if (a[i] != b[j]) return a[i] < b[j];
            }
        } else {
            const QChar x = a[i].toLower(), y = b[j].toLower();
            if (x != y) return x < y;
            ++i, ++j;
        }
    }
    return a.size() - i < b.size() - j;
}

// Opens what is in the repository: its board (the first one, when there are several), or only its files.
bool MainWindow::openRepository(const QString& folder) {
    const QString root = git::topLevel(folder);
    if (root.isEmpty()) return gitProblem(tr("Git"), tr("%1 is not a git repository (any more).").arg(QDir::toNativeSeparators(folder)));
    QStringList boards;
    for (const QString& relative : git::files(root)) {
        if (relative.endsWith(QStringLiteral(".ctrlboard"), Qt::CaseInsensitive)) boards << relative;
    }
    std::sort(boards.begin(), boards.end(), [](const QString& a, const QString& b) { return a.count(QLatin1Char('/')) != b.count(QLatin1Char('/')) ? a.count(QLatin1Char('/')) < b.count(QLatin1Char('/')) : a < b; });
    QString wanted = boards.isEmpty() ? QString() : root + QLatin1Char('/') + boards.first();
    // The one worked on last, when it is one of them.
    for (const QString& recent : recentBoards()) {
        const QString real = realPath(recent), place = realPath(root) + QLatin1Char('/');
        if (real.startsWith(place) && boards.contains(real.mid(place.size()), Qt::CaseInsensitive) && QFileInfo::exists(recent)) {
            wanted = recent;
            break;
        }
    }
    if (boards.isEmpty()) {
        // A project of another program: every board of it is made one of ctrlEDA, beside the original.
        if (!confirmDiscard()) return false;
        QStringList projects;
        for (const QString& relative : git::files(root)) {
            const QString project = foreignProject(root + QLatin1Char('/') + relative);
            if (!project.isEmpty() && !projects.contains(project)) projects << project;
        }
        // Copies that the other program kept (BackupFiles, name-backups) are converted when they are opened by hand.
        const auto spare = [&root](const QString& project) { return QFileInfo(project.mid(root.size() + 1)).path().contains(QStringLiteral("backup"), Qt::CaseInsensitive); };
        if (!std::all_of(projects.begin(), projects.end(), spare)) projects.removeIf(spare);
        // By name with its numbers in order: the last of several revisions is the newest.
        std::sort(projects.begin(), projects.end(), numbersInOrder);
        QProgressDialog progress(tr("Converting the project..."), tr("Stop"), 0, static_cast<int>(projects.size()), this);
        progress.setObjectName(QStringLiteral("convertProgress"));
        progress.setWindowModality(Qt::WindowModal);
        progress.setMinimumDuration(400);
        QStringList failed;
        int made = 0;
        // The newest first, so that it is there even when the rest is stopped.
        for (qsizetype i = projects.size(); i-- > 0 && !progress.wasCanceled();) {
            progress.setLabelText(tr("Converting %1").arg(QFileInfo(projects[i]).completeBaseName()));
            // A project of EasyEDA Pro may hold several boards: each becomes a file of its own.
            QStringList names = boardsOf(projects[i]);
            if (names.isEmpty()) names << QString();
            for (const QString& which : names) {
                QString problem;
                const QString board = convertProject(projects[i], &problem, which);
                if (board.isEmpty()) failed << QFileInfo(projects[i]).fileName() + QStringLiteral(": ") + problem;
                else if (++made == 1) wanted = board;
            }
            progress.setValue(static_cast<int>(projects.size() - i));
        }
        progress.reset();
        if (made > 0 && !openFile(wanted)) return false;
        m_gitRoot = root;
        refreshGit();
        if (made > 0) statusBar()->showMessage(tr("Boards converted to ctrlEDA: %1. They lie beside the originals; the others open from the Project panel.").arg(made), 15000);
        if (!failed.isEmpty()) gitProblem(tr("Convert to ctrlEDA"), tr("Not converted:") + QLatin1Char('\n') + failed.join(QLatin1Char('\n')));
        if (made == 0) {
            // Nothing to edit: at least what the project says about itself.
            for (const QString& name : {QStringLiteral("README.md"), QStringLiteral("Readme.md"), QStringLiteral("readme.md"), QStringLiteral("README.txt"), QStringLiteral("README")}) {
                if (QFileInfo::exists(root + QLatin1Char('/') + name)) {
                    openDocument(root + QLatin1Char('/') + name);
                    break;
                }
            }
        }
        return true;
    }
    if (QFileInfo(wanted) != QFileInfo(m_path)) {
        if (!confirmDiscard() || !openFile(wanted)) return false;
    }
    m_gitRoot = root;
    refreshGit();
    return true;
}

bool MainWindow::cloneRepository(const QString& url, const QString& folder) {
    if (url.trimmed().isEmpty() || folder.isEmpty()) return false;
    if (QDir(folder).exists() && !QDir(folder).isEmpty()) {
        // Cloned before: it is opened as it is.
        if (!git::topLevel(folder).isEmpty()) {
            rememberRepository(url.trimmed(), folder);
            return openRepository(folder);
        }
        return gitProblem(tr("Clone from Git"), tr("The folder %1 is not empty.").arg(QDir::toNativeSeparators(folder)));
    }
    QDir().mkpath(QFileInfo(folder).absolutePath());
    const git::Result result = git::run({QStringLiteral("clone"), QStringLiteral("--"), url.trimmed(), folder}, QFileInfo(folder).absolutePath(), this, tr("Cloning %1...").arg(url.trimmed()));
    if (!result.ok()) return gitProblem(tr("Clone from Git"), result.problem());
    rememberRepository(url.trimmed(), folder);
    return openRepository(folder);
}

bool MainWindow::gitPull() {
    if (m_gitRoot.isEmpty()) return gitProblem(tr("Pull"), tr("The open board is not in a git repository. Clone one first (File > Git > Clone from Git...)."));
    if (!confirmDiscard()) return false;
    const QString before = m_path.isEmpty() ? QString() : QString::fromStdString(m_saved);
    const git::Result result = git::run({QStringLiteral("pull"), QStringLiteral("--no-rebase"), QStringLiteral("--no-edit")}, m_gitRoot, this, tr("Pulling..."));
    if (!result.ok()) {
        refreshGit();
        return gitProblem(tr("Pull"), result.problem());
    }
    // What came changes the open board: it is read again.
    if (!m_path.isEmpty() && QFileInfo::exists(m_path)) {
        QFile file(m_path);
        if (file.open(QIODevice::ReadOnly)) {
            const QByteArray now = file.readAll();
            file.close();
            if (QString::fromUtf8(now) != before) {
                const QString path = m_path;
                openFile(path);
            }
        }
    }
    refreshGit();
    statusBar()->showMessage(result.out.contains(QStringLiteral("Already up to date")) ? tr("Already up to date") : tr("Pulled from git"), 6000);
    return true;
}

bool MainWindow::gitCommitAndPush(const QString& message) {
    if (m_gitRoot.isEmpty()) return gitProblem(tr("Push"), tr("The open board is not in a git repository. Clone one first (File > Git > Clone from Git...)."));
    if (io::writeBoard(m_session.board) != m_saved && !save()) return false;
    git::Result result = git::run({QStringLiteral("add"), QStringLiteral("--all")}, m_gitRoot, nullptr, {}, 60000);
    if (!result.ok()) return gitProblem(tr("Push"), result.problem());
    if (!git::status(m_gitRoot).isEmpty()) {
        const QString text = message.trimmed().isEmpty() ? tr("Changes from ctrlEDA") : message.trimmed();
        result = git::run({QStringLiteral("commit"), QStringLiteral("-m"), text}, m_gitRoot, nullptr, {}, 60000);
        if (!result.ok() && result.problem().contains(QStringLiteral("user.email"))) {
            // A computer where git does not know who commits yet: the name of the account of the computer.
            const QString who = qEnvironmentVariable("USERNAME", qEnvironmentVariable("USER", QStringLiteral("ctrlEDA")));
            result = git::run({QStringLiteral("-c"), QStringLiteral("user.name=") + who, QStringLiteral("-c"), QStringLiteral("user.email=") + who + QStringLiteral("@ctrleda.local"),
                               QStringLiteral("commit"), QStringLiteral("-m"), text}, m_gitRoot, nullptr, {}, 60000);
        }
        if (!result.ok()) {
            refreshGit();
            return gitProblem(tr("Commit"), result.problem());
        }
    }
    result = git::run({QStringLiteral("push")}, m_gitRoot, this, tr("Pushing..."));
    if (!result.ok() && result.problem().contains(QStringLiteral("no upstream branch"))) {
        result = git::run({QStringLiteral("push"), QStringLiteral("--set-upstream"), QStringLiteral("origin"), QStringLiteral("HEAD")}, m_gitRoot, this, tr("Pushing..."));
    }
    refreshGit();
    if (!result.ok()) return gitProblem(tr("Push"), result.problem());
    statusBar()->showMessage(tr("Pushed to git"), 6000);
    return true;
}

QList<MainWindow::GitCommit> MainWindow::gitHistory(const QString& path) const {
    QList<GitCommit> commits;
    if (m_gitRoot.isEmpty()) return commits;
    QStringList args{QStringLiteral("log"), QStringLiteral("--date=short"), QStringLiteral("--format=%h%x1f%ad%x1f%an%x1f%s"), QStringLiteral("-n"), QStringLiteral("200")};
    if (!path.isEmpty() && QDir::cleanPath(path) != m_gitRoot) args << QStringLiteral("--follow") << QStringLiteral("--") << QDir(m_gitRoot).relativeFilePath(path);
    const git::Result result = git::run(args, m_gitRoot, nullptr, {}, 30000);
    if (!result.ok()) return commits;
    for (const QString& line : result.out.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QStringList parts = line.split(QChar(0x1f));
        if (parts.size() == 4) commits.push_back({parts[0], parts[1], parts[2], parts[3]});
    }
    return commits;
}

bool MainWindow::boardAt(const QString& revision, core::Board& board) const {
    if (m_gitRoot.isEmpty() || m_path.isEmpty()) return false;
    const QString relative = QDir(m_gitRoot).relativeFilePath(QFileInfo(m_path).canonicalFilePath().isEmpty() ? m_path : QFileInfo(m_path).canonicalFilePath());
    const git::Result result = git::run({QStringLiteral("show"), revision + QLatin1Char(':') + relative}, m_gitRoot, nullptr, {}, 60000);
    if (!result.ok()) return false;
    try {
        board = io::readBoard(result.out.toStdString());
    } catch (const std::exception&) {
        return false;
    }
    return true;
}

// Parts by their reference: added, removed, moved (or turned, or put on the other side), changed (value
// or footprint); then the rest in numbers - tracks, vias, outline, layers.
std::vector<MainWindow::BoardChange> MainWindow::boardChanges(const core::Board& before, const core::Board& now) {
    std::vector<BoardChange> changes;
    std::map<std::string, const core::Footprint*> old, current;
    for (const core::Footprint& footprint : before.footprints) old[footprint.reference] = &footprint;
    for (const core::Footprint& footprint : now.footprints) current[footprint.reference] = &footprint;
    const auto mm = [](core::Coord value) { return QLocale().toString(core::toMm(value), 'f', 2); };
    for (const auto& [reference, footprint] : current) {
        const QString name = QString::fromStdString(reference);
        const auto was = old.find(reference);
        if (was == old.end()) {
            changes.push_back({BoardChange::Kind::Added, name, tr("%1 added (%2)").arg(name, QString::fromStdString(footprint->value))});
            continue;
        }
        const core::Footprint& before = *was->second;
        if (before.value != footprint->value || before.name != footprint->name) {
            changes.push_back({BoardChange::Kind::Changed, name, tr("%1: %2 → %3").arg(name, QString::fromStdString(before.value + " " + before.name), QString::fromStdString(footprint->value + " " + footprint->name))});
        }
        if (before.position != footprint->position || std::abs(before.rotation - footprint->rotation) > 1e-6 || before.side != footprint->side) {
            QString what = tr("%1 moved by %2, %3 mm").arg(name, mm(footprint->position.x - before.position.x), mm(footprint->position.y - before.position.y));
            if (std::abs(before.rotation - footprint->rotation) > 1e-6) what += tr(", turned to %1°").arg(footprint->rotation);
            if (before.side != footprint->side) what += tr(", on the other side");
            changes.push_back({BoardChange::Kind::Moved, name, what});
        }
    }
    for (const auto& [reference, footprint] : old) {
        if (!current.count(reference)) {
            changes.push_back({BoardChange::Kind::Removed, QString::fromStdString(reference), tr("%1 removed (%2)").arg(QString::fromStdString(reference), QString::fromStdString(footprint->value))});
        }
    }
    const auto count = [&](const QString& what, std::size_t a, std::size_t b) {
        if (a != b) changes.push_back({BoardChange::Kind::Other, QString(), tr("%1: %2 → %3").arg(what).arg(a).arg(b)});
    };
    count(tr("Tracks"), before.tracks.size(), now.tracks.size());
    count(tr("Vias"), before.vias.size(), now.vias.size());
    count(tr("Copper layers"), static_cast<std::size_t>(before.copperLayers), static_cast<std::size_t>(now.copperLayers));
    if (before.outline != now.outline || before.cutouts != now.cutouts) changes.push_back({BoardChange::Kind::Other, QString(), tr("The outline of the board changed")});
    const auto sameTracks = [&] {
        for (std::size_t i = 0; i < now.tracks.size(); ++i) {
            const core::Track &x = before.tracks[i], &y = now.tracks[i];
            if (x.a != y.a || x.b != y.b || x.width != y.width || x.layer != y.layer || x.net != y.net) return false;
        }
        return true;
    };
    if (before.tracks.size() == now.tracks.size() && !sameTracks()) changes.push_back({BoardChange::Kind::Other, QString(), tr("Tracks were changed")});
    return changes;
}

QStringList MainWindow::gitBranches() const {
    QStringList local, remote;
    if (m_gitRoot.isEmpty()) return local;
    const git::Result result = git::run({QStringLiteral("branch"), QStringLiteral("-a"), QStringLiteral("--format=%(refname:short)")}, m_gitRoot, nullptr, {}, 30000);
    for (const QString& line : result.out.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QString name = line.trimmed();
        if (name.isEmpty() || name.endsWith(QStringLiteral("/HEAD")) || name == QStringLiteral("origin")) continue;
        if (name.startsWith(QStringLiteral("origin/"))) remote << name;
        else local << name;
    }
    for (const QString& name : remote) {
        if (!local.contains(name.mid(7))) local << name;
    }
    return local;
}

// To another branch, or a new one from where the work is now; a remote one is checked out as a local one
// that follows it. The open board is read again from the branch.
bool MainWindow::gitSwitch(const QString& branch, bool create) {
    if (m_gitRoot.isEmpty() || branch.trimmed().isEmpty()) return false;
    if (!confirmDiscard()) return false;
    QString name = branch.trimmed();
    if (!create && name.startsWith(QStringLiteral("origin/"))) name = name.mid(7);
    const git::Result result = git::run(create ? QStringList{QStringLiteral("switch"), QStringLiteral("-c"), name} : QStringList{QStringLiteral("switch"), name}, m_gitRoot, this, tr("Switching to %1...").arg(name));
    if (!result.ok()) {
        refreshGit();
        return gitProblem(tr("Branches"), result.problem());
    }
    if (!m_path.isEmpty() && QFileInfo::exists(m_path)) {
        const QString path = m_path;
        openFile(path);
    } else {
        openRepository(m_gitRoot);
    }
    refreshGit();
    statusBar()->showMessage(tr("On the branch %1").arg(name), 6000);
    return true;
}

void MainWindow::historyDialog(const QString& path) {
    const QList<GitCommit> commits = gitHistory(path);
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("gitHistory"));
    dialog.setWindowTitle(tr("History of %1").arg(QFileInfo(path).fileName()));
    dialog.resize(720, 420);
    auto* layout = new QVBoxLayout(&dialog);
    auto* table = new QTableWidget(static_cast<int>(commits.size()), 4, &dialog);
    table->setHorizontalHeaderLabels({tr("Commit"), tr("Date"), tr("Author"), tr("Description")});
    table->horizontalHeader()->setStretchLastSection(true);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    for (int row = 0; row < commits.size(); ++row) {
        const GitCommit& commit = commits[row];
        const QString cells[4] = {commit.hash, commit.date, commit.author, commit.subject};
        for (int column = 0; column < 4; ++column) table->setItem(row, column, new QTableWidgetItem(cells[column]));
    }
    table->resizeColumnsToContents();
    layout->addWidget(table);
    const bool board = path.endsWith(QStringLiteral(".ctrlboard"), Qt::CaseInsensitive) && QFileInfo(path) == QFileInfo(m_path);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    QPushButton* compare = board ? buttons->addButton(tr("Compare the Board with This Version"), QDialogButtonBox::ActionRole) : nullptr;
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const auto compareChosen = [&] {
        const int row = table->currentRow();
        if (row < 0) return;
        dialog.accept();
        compareDialog(commits[row].hash, tr("The board against %1 (%2)").arg(commits[row].hash, commits[row].subject));
    };
    if (compare) {
        connect(compare, &QPushButton::clicked, &dialog, compareChosen);
        connect(table, &QTableWidget::cellDoubleClicked, &dialog, compareChosen);
    }
    dialog.exec();
}

void MainWindow::compareDialog(const QString& revision, const QString& title) {
    core::Board before;
    if (!boardAt(revision, before)) {
        gitProblem(tr("Compare"), tr("The board is not in git at %1 yet.").arg(revision));
        return;
    }
    const std::vector<BoardChange> changes = boardChanges(before, m_session.board);
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("boardChanges"));
    dialog.setWindowTitle(title);
    dialog.setWindowModality(Qt::NonModal);
    dialog.resize(560, 440);
    auto* layout = new QVBoxLayout(&dialog);
    auto* list = new QListWidget(&dialog);
    const QColor colours[] = {QColor(80, 200, 90), QColor(255, 90, 79), QColor(242, 140, 30), QColor(120, 170, 255), QColor()};
    for (const BoardChange& change : changes) {
        auto* item = new QListWidgetItem(change.text, list);
        item->setData(Qt::UserRole, change.reference);
        const QColor colour = colours[static_cast<int>(change.kind)];
        if (colour.isValid()) item->setForeground(colour);
    }
    if (changes.empty()) new QListWidgetItem(tr("Nothing differs."), list);
    layout->addWidget(new QLabel(tr("Changes: %1; a double click shows the part on the board.").arg(changes.size()), &dialog));
    layout->addWidget(list);
    const auto show = [this](const QStringList& references) {
        std::vector<int> indices;
        for (int i = 0; i < static_cast<int>(m_session.board.footprints.size()); ++i) {
            if (references.contains(QString::fromStdString(m_session.board.footprints[static_cast<std::size_t>(i)].reference))) indices.push_back(i);
        }
        if (indices.empty()) return;
        showBoard();
        m_view->selectFootprints(indices);
        m_view->zoomToSelection();
    };
    connect(list, &QListWidget::itemDoubleClicked, &dialog, [show](QListWidgetItem* item) {
        if (!item->data(Qt::UserRole).toString().isEmpty()) show({item->data(Qt::UserRole).toString()});
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    QPushButton* all = buttons->addButton(tr("Select All Changed Parts"), QDialogButtonBox::ActionRole);
    connect(all, &QPushButton::clicked, &dialog, [&] {
        QStringList references;
        for (const BoardChange& change : changes) {
            if (change.kind != BoardChange::Kind::Removed && !change.reference.isEmpty()) references << change.reference;
        }
        show(references);
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

void MainWindow::branchesDialog() {
    if (m_gitRoot.isEmpty()) return;
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("gitBranches"));
    dialog.setWindowTitle(tr("Branches of %1").arg(QFileInfo(m_gitRoot).fileName()));
    dialog.resize(380, 360);
    auto* layout = new QVBoxLayout(&dialog);
    auto* list = new QListWidget(&dialog);
    for (const QString& branch : gitBranches()) {
        auto* item = new QListWidgetItem(branch, list);
        if (branch == m_gitBranch) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
            list->setCurrentItem(item);
        }
    }
    layout->addWidget(list);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    QPushButton* change = buttons->addButton(tr("Switch"), QDialogButtonBox::ActionRole);
    QPushButton* made = buttons->addButton(tr("New Branch..."), QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const auto switchChosen = [&] {
        if (!list->currentItem() || list->currentItem()->text() == m_gitBranch) return;
        if (gitSwitch(list->currentItem()->text(), false)) dialog.accept();
    };
    connect(change, &QPushButton::clicked, &dialog, switchChosen);
    connect(list, &QListWidget::itemDoubleClicked, &dialog, switchChosen);
    connect(made, &QPushButton::clicked, &dialog, [&] {
        bool ok = false;
        const QString name = QInputDialog::getText(&dialog, tr("New Branch"), tr("Name of the branch:"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (ok && !name.isEmpty() && gitSwitch(name, true)) dialog.accept();
    });
    dialog.exec();
}

void MainWindow::cloneDialog() {
    if (git::executable().isEmpty()) {
        gitProblem(tr("Clone from Git"), QString());
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Clone from Git"));
    auto* form = new QFormLayout(&dialog);
    auto* address = new QComboBox(&dialog);
    address->setObjectName(QStringLiteral("gitAddress"));
    address->setEditable(true);
    address->setMinimumWidth(460);
    for (const GitRepository& repository : gitRepositories()) {
        if (address->findText(repository.url) < 0) address->addItem(repository.url);
    }
    address->setCurrentText(QString());
    address->lineEdit()->setPlaceholderText(QStringLiteral("https://github.com/user/board.git"));
    auto* folder = new QLineEdit(&dialog);
    auto* browse = new QPushButton(tr("Browse..."), &dialog);
    auto* row = new QHBoxLayout;
    row->addWidget(folder, 1);
    row->addWidget(browse);
    const QString parent = projectsFolder();
    bool typed = false;
    connect(folder, &QLineEdit::textEdited, &dialog, [&typed] { typed = true; });
    connect(address, &QComboBox::currentTextChanged, &dialog, [&](const QString& url) {
        if (!typed) folder->setText(QDir::toNativeSeparators(parent + QLatin1Char('/') + git::nameFromUrl(url)));
    });
    connect(browse, &QPushButton::clicked, &dialog, [&] {
        const QString chosen = QFileDialog::getExistingDirectory(&dialog, tr("Clone into"), parent);
        if (!chosen.isEmpty()) {
            typed = true;
            folder->setText(QDir::toNativeSeparators(chosen + QLatin1Char('/') + git::nameFromUrl(address->currentText())));
        }
    });
    form->addRow(tr("Address"), address);
    form->addRow(tr("Folder"), row);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Clone"));
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || address->currentText().trimmed().isEmpty()) return;
    if (!confirmDiscard()) return;
    cloneRepository(address->currentText().trimmed(), QDir::fromNativeSeparators(folder->text().trimmed()));
}

void MainWindow::commitDialog() {
    if (m_gitRoot.isEmpty()) {
        gitProblem(tr("Push"), tr("The open board is not in a git repository. Clone one first (File > Git > Clone from Git...)."));
        return;
    }
    bool ok = false;
    const QString message = QInputDialog::getMultiLineText(this, tr("Commit and Push"), tr("What changed:"), QString(), &ok);
    if (ok) gitCommitAndPush(message);
}

// Where a file dialog opens: beside the open board, else where the last board was opened or saved, else the
// documents. Never the folder the program was started in: on Windows that is where it is installed (or
// System32), where nothing can be written.
QString MainWindow::startFolder() const {
    if (!m_path.isEmpty()) return QFileInfo(m_path).absolutePath();
    return lastFolder();
}

void MainWindow::keepFolder(const QString& file) { QSettings().setValue(QStringLiteral("folders/last"), QFileInfo(file).absolutePath()); }

bool MainWindow::saveAs() {
    const QString suggested = m_path.isEmpty() ? startFolder() + QLatin1Char('/') + QString::fromStdString(m_session.board.name.empty() ? std::string("board") : m_session.board.name) + QStringLiteral(".ctrlboard") : m_path;
    QString path = QFileDialog::getSaveFileName(this, tr("Save Board"), suggested, tr("ctrlEDA boards (*.ctrlboard)"));
    if (path.isEmpty()) {
        return false;
    }
    keepFolder(path);
    if (!path.endsWith(QStringLiteral(".ctrlboard"), Qt::CaseInsensitive)) {
        path += QStringLiteral(".ctrlboard");
    }
    m_path = path;
    return save();
}

void MainWindow::restoreWindow() {
    // As it was left; the first time, most of the screen it opens on.
    QSettings settings;
    const QByteArray geometry = settings.value(QStringLiteral("window/geometry2")).toByteArray();
    if (geometry.isEmpty() || !restoreGeometry(geometry)) {
        // The first time it fills the screen; made smaller, it comes back that size.
        const QRect room = screen() ? screen()->availableGeometry() : QRect(0, 0, 1440, 900);
        resize(std::min(1440, room.width() * 9 / 10), std::min(900, room.height() * 9 / 10));
        move(room.center() - rect().center());
        setWindowState(windowState() | Qt::WindowMaximized);
    }
    // The panels as they were left. The first time (and once after the panels became freely sizable): the
    // layers tall enough to show all of them, the findings low, the properties what is left.
    m_panelsRestored = restoreState(settings.value(QStringLiteral("window/state4")).toByteArray(), 4);
    showPageItems();   // the panels put back are those of the page shown
}

void MainWindow::restoreSeparateWindows() {
    QSettings settings;
    const std::pair<const char*, QWidget*> pages[] = {{"schematic", m_schematicPage}, {"board", m_boardPage}, {"library", m_library}, {"3d", nullptr}};
    for (const auto& [name, page] : pages) {
        const QString key = QStringLiteral("windows/") + QLatin1String(name);
        if (!settings.value(key + QStringLiteral("/apart"), false).toBool()) continue;
        QWidget* window = page;
        if (page) {
            detachPage(page);
        } else {
            open3dWindow();
            window = m_view3dWindow;
        }
        if (!window) continue;
        // Where it was; restoreGeometry keeps it on a screen that is there (a monitor taken away since).
        const QByteArray geometry = settings.value(key + QStringLiteral("/geometry")).toByteArray();
        if (!geometry.isEmpty()) window->restoreGeometry(geometry);
        keepOnScreen(window);
    }
    activateWindow();
}

QString MainWindow::projectsFolder() {
    const QString kept = QSettings().value(QStringLiteral("git/folder")).toString();
    if (!kept.isEmpty()) return kept;
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    // The projects of who used the program under its former name stay where they are.
    const QString former = documents + QStringLiteral("/ctrlBOARD"), now = documents + QStringLiteral("/ctrlEDA");
    return QFileInfo(former).isDir() && !QFileInfo::exists(now) ? former : now;
}

void MainWindow::setProjectsFolder(const QString& folder) { QSettings().setValue(QStringLiteral("git/folder"), QDir::cleanPath(folder)); }

void MainWindow::showWelcome() {
    // On a tab before the board, made once; what it lists is looked up anew each time.
    if (m_start) {
        m_refreshStart();
        if (m_tabs->indexOf(m_start) < 0) {
            m_tabs->insertTab(0, m_start, Icons::forTree(QStringLiteral("home")), tr("Start Page"));
            updateTabs();
        }
        m_tabs->setCurrentWidget(m_start);
        return;
    }
    m_start = new QWidget(this);
    QWidget* const page = m_start;
    page->setObjectName(QStringLiteral("welcome"));
    auto* layout = new QHBoxLayout(page);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(24);
    // On the left what to start with.
    auto* start = new QVBoxLayout;
    auto* heading = new QLabel(QStringLiteral("<span style='font-size:20pt;font-weight:600'>ctrlEDA</span>"), page);
    start->addWidget(heading);
    start->addSpacing(12);
    const auto button = [&](const QString& icon, const QString& text, const QString& name) {
        auto* b = new QPushButton(Icons::get(icon), text, page);
        b->setObjectName(name);
        b->setMinimumHeight(34);
        b->setStyleSheet(QStringLiteral("text-align:left;padding-left:10px"));
        start->addWidget(b);
        return b;
    };
    QPushButton* fresh = button(QStringLiteral("file-plus"), tr("New Board"), QStringLiteral("welcomeNew"));
    QPushButton* openOne = button(QStringLiteral("folder-open"), tr("Open a Board..."), QStringLiteral("welcomeOpen"));
    QPushButton* importOne = button(QStringLiteral("import"), tr("Import a Board..."), QStringLiteral("welcomeImport"));
    importOne->setToolTip(tr("A project of KiCad, EAGLE, Altium or EasyEDA: it becomes a board of ctrlEDA, kept beside it"));
    // The boards last worked on from the disk.
    start->addSpacing(14);
    start->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Recent Boards")), page));
    auto* recent = new QListWidget(page);
    recent->setObjectName(QStringLiteral("welcomeRecent"));
    const auto fillRecent = [recent] {
        recent->clear();
        // Those opened last; then others that lie where projects are, so that the list is of use from the first day.
        QStringList files = recentBoards();
        for (const QString& file : boardsNearby()) {
            if (files.size() >= 25) break;
            if (!files.contains(file, Qt::CaseInsensitive)) files << file;
        }
        files.removeIf([](const QString& file) { return !QFileInfo::exists(file); });
        QHash<QString, int> named;
        for (const QString& file : files) ++named[QFileInfo(file).completeBaseName().toLower()];
        for (const QString& file : files) {
            // Two of one name are told apart by their folders.
            QString name = QFileInfo(file).completeBaseName();
            if (named.value(name.toLower()) > 1) name += QStringLiteral(" (%1)").arg(QFileInfo(file).dir().dirName());
            auto* row = new QListWidgetItem(Icons::get(QStringLiteral("file-board")), name, recent);
            row->setToolTip(QDir::toNativeSeparators(file));
            row->setData(Qt::UserRole, file);
        }
        if (recent->count() == 0) {
            auto* none = new QListWidgetItem(tr("No boards yet"), recent);
            none->setFlags(Qt::NoItemFlags);
        }
    };
    start->addWidget(recent, 1);
    auto* left = new QWidget(page);
    left->setLayout(start);
    left->setFixedWidth(260);
    layout->addWidget(left);

    // On the right the projects from GitHub kept in the program.
    auto* right = new QVBoxLayout;
    right->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Projects from GitHub")), page));
    auto* list = new QTreeWidget(page);
    list->setObjectName(QStringLiteral("welcomeProjects"));
    list->setHeaderLabels({tr("Project"), tr("Address"), tr("Folder")});
    list->setRootIsDecorated(false);
    list->setAlternatingRowColors(true);
    list->setColumnWidth(0, 170);
    list->setColumnWidth(1, 280);
    const auto fill = [list, fillRecent] {
        fillRecent();
        list->clear();
        for (const GitRepository& repository : gitRepositories()) {
            // Looked at without running git: the list fills at once, also with many projects.
            const bool here = QFileInfo::exists(repository.folder + QStringLiteral("/.git"));
            auto* row = new QTreeWidgetItem(list, {git::nameFromUrl(repository.url).isEmpty() ? QFileInfo(repository.folder).fileName() : git::nameFromUrl(repository.url),
                                                   repository.url, QDir::toNativeSeparators(repository.folder)});
            row->setIcon(0, Icons::get(here ? QStringLiteral("git-branch") : QStringLiteral("download")));
            row->setToolTip(0, here ? tr("Downloaded: opens at once") : tr("Not on this computer: downloaded when opened"));
            row->setData(0, Qt::UserRole, repository.url);
            row->setData(0, Qt::UserRole + 1, repository.folder);
        }
        if (list->topLevelItemCount() > 0) list->setCurrentItem(list->topLevelItem(0));
    };
    fill();
    m_refreshStart = fill;
    right->addWidget(list, 1);
    auto* rowButtons = new QHBoxLayout;
    auto* openProject = new QPushButton(Icons::get(QStringLiteral("folder-open")), tr("Open"), page);
    openProject->setObjectName(QStringLiteral("welcomeOpenProject"));
    auto* forget = new QPushButton(Icons::get(QStringLiteral("trash")), tr("Remove from the List"), page);
    forget->setObjectName(QStringLiteral("welcomeForget"));
    forget->setToolTip(tr("Takes the project off the list, and its folder to the trash when you say so"));
    rowButtons->addWidget(openProject);
    rowButtons->addWidget(forget);
    rowButtons->addStretch(1);
    right->addLayout(rowButtons);
    right->addSpacing(10);
    // A new project from GitHub, downloaded into the projects folder.
    right->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Download a New Project")), page));
    auto* newRow = new QHBoxLayout;
    auto* address = new QLineEdit(page);
    address->setObjectName(QStringLiteral("welcomeAddress"));
    address->setPlaceholderText(QStringLiteral("https://github.com/user/board.git"));
    auto* download = new QPushButton(Icons::get(QStringLiteral("download")), tr("Download and Open"), page);
    download->setObjectName(QStringLiteral("welcomeDownload"));
    newRow->addWidget(address, 1);
    newRow->addWidget(download);
    right->addLayout(newRow);
    auto* folderRow = new QHBoxLayout;
    auto* folderLabel = new QLabel(page);
    folderLabel->setObjectName(QStringLiteral("welcomeFolder"));
    folderLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    const auto showFolder = [folderLabel] { folderLabel->setText(tr("Projects are downloaded to: %1").arg(QDir::toNativeSeparators(projectsFolder()))); };
    showFolder();
    auto* change = new QPushButton(tr("Change..."), page);
    change->setObjectName(QStringLiteral("welcomeChangeFolder"));
    folderRow->addWidget(folderLabel, 1);
    folderRow->addWidget(change);
    right->addLayout(folderRow);
    layout->addLayout(right, 1);

    connect(fresh, &QPushButton::clicked, page, [this] {
        const std::string before = m_saved;
        const QString path = m_path;
        newBoard();  // asks about unsaved work and for the size of the board
        if (m_saved != before || m_path != path) showWork();
    });
    connect(openOne, &QPushButton::clicked, page, [this] { open(); });
    connect(importOne, &QPushButton::clicked, page, [this] { importBoard(); });
    connect(recent, &QListWidget::itemActivated, page, [this](QListWidgetItem* row) {
        const QString file = row->data(Qt::UserRole).toString();
        if (file.isEmpty()) return;
        if (!m_path.isEmpty() && QFileInfo(file) == QFileInfo(m_path)) {
            showWork();
            return;
        }
        if (confirmDiscard()) openFile(file);
    });
    const auto openRow = [this, fill](QTreeWidgetItem* row) {
        if (!row) return;
        const QString url = row->data(0, Qt::UserRole).toString(), folder = row->data(0, Qt::UserRole + 1).toString();
        // Downloaded: opened as it is. Not (any more): downloaded again to where it was.
        const bool done = !git::topLevel(folder).isEmpty() ? (rememberRepository(url, folder), openRepository(folder)) : cloneRepository(url, folder);
        fill();
        if (done && !m_path.isEmpty() && m_tabs->currentWidget() == m_start) showWork();
    };
    connect(openProject, &QPushButton::clicked, page, [openRow, list] { openRow(list->currentItem()); });
    connect(list, &QTreeWidget::itemActivated, page, [openRow](QTreeWidgetItem* row) { openRow(row); });
    connect(forget, &QPushButton::clicked, page, [this, list] {
        if (QTreeWidgetItem* row = list->currentItem()) removeRepository(row->data(0, Qt::UserRole + 1).toString());
    });
    connect(download, &QPushButton::clicked, page, [this, address, fill] {
        const QString url = address->text().trimmed();
        if (url.isEmpty()) return;
        if (cloneRepository(url, projectsFolder() + QLatin1Char('/') + git::nameFromUrl(url))) address->clear();
        fill();
    });
    connect(address, &QLineEdit::returnPressed, download, &QPushButton::click);
    connect(change, &QPushButton::clicked, page, [this, showFolder, fill] {
        const QString chosen = QFileDialog::getExistingDirectory(this, tr("Folder for Downloaded Projects"), projectsFolder());
        if (chosen.isEmpty()) return;
        setProjectsFolder(chosen);
        showFolder();
        fill();
    });
    m_tabs->insertTab(0, page, Icons::forTree(QStringLiteral("home")), tr("Start Page"));
    updateTabs();
    m_tabs->setCurrentWidget(page);
    if (list->topLevelItemCount() == 0) address->setFocus();
}

void MainWindow::importBoard() {
    const QString path = QFileDialog::getOpenFileName(this, tr("Import a Board"), startFolder(),
                                                      tr("Projects of KiCad, EAGLE, Altium and EasyEDA (*.kicad_pro *.kicad_pcb *.kicad_sch *.pro *.sch *.brd *.PrjPcb *.PcbDoc *.SchDoc *.prjpcb *.pcbdoc *.schdoc *.epro *.epro2 *.json *.zip)"));
    if (path.isEmpty()) return;
    keepFolder(path);
    if (foreignProject(path).isEmpty()) {
        if (confirmDiscard()) importKicadProject(path);   // it says what is wrong with the file
        return;
    }
    openForeign(path);
}

void MainWindow::defaultPanelSizes() {
    QList<QDockWidget*> right, left;
    QList<int> rightHeights, leftHeights;
    const int room = std::max(400, height() - 140);
    for (QDockWidget* panel : findChildren<QDockWidget*>()) {
        if (panel->isFloating() || panel->isHidden()) continue;   // the panels of another page
        if (dockWidgetArea(panel) == Qt::RightDockWidgetArea) {
            const bool layers = panel->widget() == m_layers, problems = panel->widget() == m_problems;
            const int rows = m_layers->topLevelItemCount();
            const int rowHeight = rows > 0 ? std::max(18, m_layers->sizeHintForRow(0)) : 22;
            right << panel;
            rightHeights << (layers ? std::min(room * 55 / 100, rows * rowHeight + 34) : problems ? room * 15 / 100 : room * 30 / 100);
        } else if (dockWidgetArea(panel) == Qt::LeftDockWidgetArea) {
            left << panel;
            leftHeights << (panel->widget() == m_sheets ? room * 50 / 100 : room * 50 / 100);  // the project and the nets half each
        }
    }
    if (!right.isEmpty()) {
        resizeDocks(right, rightHeights, Qt::Vertical);
        resizeDocks({right.first()}, {300}, Qt::Horizontal);
    }
    if (!left.isEmpty()) {
        resizeDocks(left, leftHeights, Qt::Vertical);
        resizeDocks({left.first()}, {280}, Qt::Horizontal);
    }
}

// What a dropped file is: a board of ctrlEDA, a project of another program, or nothing to open.
static bool isCadDrawing(const QString& path) {
    const QString ending = QFileInfo(path).suffix().toLower();
    return ending == QStringLiteral("dxf") || ending == QStringLiteral("dwg");
}

static QString droppedFile(const QMimeData* data) {
    if (!data || !data->hasUrls() || data->urls().size() != 1) return {};
    const QString path = data->urls().front().toLocalFile();
    const QString ending = QFileInfo(path).suffix().toLower();
    static const QStringList known = {QStringLiteral("ctrlboard"), QStringLiteral("kicad_pro"), QStringLiteral("kicad_sch"), QStringLiteral("kicad_pcb"),
                                      QStringLiteral("pro"),       QStringLiteral("sch"),       QStringLiteral("brd"),       QStringLiteral("prjpcb"),
                                      QStringLiteral("schdoc"),    QStringLiteral("pcbdoc"),    QStringLiteral("epro"),      QStringLiteral("epro2")};
    if (known.contains(ending) || isCadDrawing(path)) return path;
    // JSON and ZIP are of anything: only those of EasyEDA are boards.
    const bool maybe = ending == QStringLiteral("json") || ending == QStringLiteral("zip");
    return maybe && !io::easyEdaProject(path.toStdString()).empty() ? path : QString();
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (!droppedFile(event->mimeData()).isEmpty()) event->acceptProposedAction();
}

// The shape of the board, or lines on a layer, from a drawing of a mechanical CAD program.
void MainWindow::importCad(const QString& path) {
    io::CadDrawing drawing;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    try {
        drawing = io::readCad(io::readTextFile(path.toStdString()));
    } catch (const std::exception& error) {
        QApplication::restoreOverrideCursor();
        QMessageBox::warning(this, tr("Board Shape from DXF or DWG"), findings::inLanguage(error.what()));
        return;
    }
    QApplication::restoreOverrideCursor();
    if (drawing.pieces.empty()) {
        QMessageBox::information(this, tr("Board Shape from DXF or DWG"), tr("There are no lines in the drawing that could be read."));
        return;
    }
    showPage(m_boardPage);
    if (m_view->is3d()) m_view->set3d(false);
    CadImportDialog dialog(m_session.board, std::move(drawing), QFileInfo(path).fileName(), this);
    if (dialog.exec() != QDialog::Accepted) return;
    QString note;
    core::Board changed = dialog.result(&note);
    m_session.checkpoint();
    m_session.board = std::move(changed);
    m_view->select({});
    m_session.notify();
    m_view->fit();
    if (!note.isEmpty()) QMessageBox::information(this, tr("Board Shape from DXF or DWG"), note);
}

void MainWindow::dropEvent(QDropEvent* event) {
    const QString path = droppedFile(event->mimeData());
    if (path.isEmpty()) return;
    event->acceptProposedAction();
    if (isCadDrawing(path)) {
        keepFolder(path);
        importCad(path);   // into the board that is open
        return;
    }
    if (!confirmDiscard()) return;
    keepFolder(path);
    openAny(path);
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (confirmDiscard() && m_library->letGo()) {
        boardInFile();   // saved, or given up on purpose: nothing to recover
        // The size of the window and where the panels are, for the next start.
        QSettings settings;
        settings.setValue(QStringLiteral("window/geometry2"), saveGeometry());
        settings.setValue(QStringLiteral("window/state4"), saveState(4));
        // The pages in windows of their own, and where those are, to be put back so at the next start.
        const std::pair<const char*, QWidget*> pages[] = {{"board", m_boardPage}, {"schematic", m_schematicPage}, {"library", m_library}, {"3d", m_view3dWindow}};
        for (const auto& [name, page] : pages) {
            const QString key = QStringLiteral("windows/") + QLatin1String(name);
            const bool apart = page && page->isWindow() && page->isVisible();
            settings.setValue(key + QStringLiteral("/apart"), apart);
            if (apart) settings.setValue(key + QStringLiteral("/geometry"), page->saveGeometry());
        }
        event->accept();
    } else {
        event->ignore();
    }
}

void MainWindow::importFootprints() {
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Folder with KiCad Footprints (.pretty)"));
    if (folder.isEmpty()) {
        return;
    }
    int imported = 0;
    int skipped = 0;
    for (const QString& name : QDir(folder).entryList({QStringLiteral("*.kicad_mod")}, QDir::Files, QDir::Name)) {
        try {
            core::Footprint footprint = io::importKicadFootprint(io::readTextFile(QDir(folder).filePath(name).toStdString()));
            if (footprint.name.empty()) {
                footprint.name = QFileInfo(name).completeBaseName().toStdString();
            }
            m_session.library[footprint.name] = footprint;
            ++imported;
        } catch (const std::exception&) {
            ++skipped;
        }
    }
    statusBar()->showMessage(tr("Footprints imported: %1, skipped: %2. The library now has %3.")
                                 .arg(imported).arg(skipped).arg(m_session.library.size()), 8000);
}

// Folds the selected track into a meander, so that its net gets the length asked for.
// A pair routed from its pads by the program: around what is in the way, through vias where it must, evened out.
void MainWindow::autorouteDiffPair() {
    core::Board& board = m_session.board;
    const std::vector<core::DiffPair> pairs = core::findDiffPairs(board);
    const QString title = tr("Route Differential Pair Automatically");
    if (pairs.empty()) {
        QMessageBox::information(this, title, tr("The board has no differential pair: two nets named alike ending in P and N, + and -, or DP and DM."));
        return;
    }
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("autoroutePair"));
    dialog.setWindowTitle(title);
    auto* form = new QFormLayout(&dialog);
    auto* which = new QComboBox(&dialog);
    which->setObjectName(QStringLiteral("pair"));
    for (const core::DiffPair& pair : pairs) which->addItem(QString::fromStdString(pair.name));
    form->addRow(tr("Pair"), which);
    auto* vias = new QCheckBox(tr("May change the layer through two vias"), &dialog);
    vias->setObjectName(QStringLiteral("vias"));
    vias->setChecked(true);
    form->addRow(vias);
    auto* match = new QCheckBox(tr("Make both nets equally long"), &dialog);
    match->setObjectName(QStringLiteral("match"));
    match->setChecked(true);
    form->addRow(match);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    route::PairRouteOptions options;
    options.vias = vias->isChecked();
    options.match = match->isChecked();
    core::Board changed = board;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const route::PairRouteResult done = route::routeDiffPair(changed, pairs[static_cast<std::size_t>(which->currentIndex())], options);
    QApplication::restoreOverrideCursor();
    if (!done.done) {
        QMessageBox::information(this, title, tr("The pair was not routed: %1.").arg(tr(done.reason.c_str())));
        return;
    }
    m_session.checkpoint();
    board = changed;
    m_view->select({});
    m_session.notify();
    statusBar()->showMessage(tr("The pair is routed: %1 tracks, %2 vias; %3 mm and %4 mm long.")
                                 .arg(done.tracks).arg(done.vias).arg(done.positiveMm, 0, 'f', 3).arg(done.negativeMm, 0, 'f', 3), 10000);
}

// Every pad of the selected part with a net gets a short track and a via: a BGA its dog bones, a QFN its staggered vias.
void MainWindow::fanoutSelectedPart() {
    const BoardView::Selection picked = m_view->selection();
    if (onSchematic() || onLibrary() || picked.kind != BoardView::Selection::Kind::Footprint || picked.index >= static_cast<int>(m_session.board.footprints.size())) {
        statusBar()->showMessage(tr("Select the part to fan out: a BGA, QFN or QFP."), 6000);
        return;
    }
    core::Board changed = m_session.board;
    const bool grid = route::isBallGrid(changed, picked.index);
    const bool microReady = changed.copperLayers > 2 && changed.rules.microViaDiameter > 0 && changed.rules.microViaDrill > 0;
    // How: the usual dog bones and vias beside the pads, or vias in the pads, micro vias, thermal vias.
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("fanout"));
    dialog.setWindowTitle(tr("Fan Out Selected Part"));
    auto* form = new QFormLayout(&dialog);
    form->addRow(new QLabel(grid ? tr("A ball grid: each ball gets a via between four balls (dog bone), towards the corner of its quarter.")
                                 : tr("Pads along the sides: each gets a track out and a via beyond the pad."), &dialog));
    auto* rings = new QSpinBox(&dialog);
    rings->setObjectName(QStringLiteral("outerRings"));
    rings->setRange(0, 10);
    rings->setValue(1);
    if (grid) form->addRow(tr("Outer rings left to escape on their layer"), rings);
    auto* inPad = new QCheckBox(tr("Via in the pad, without a track (the maker must fill and cap it)"), &dialog);
    inPad->setObjectName(QStringLiteral("viaInPad"));
    form->addRow(inPad);
    auto* micro = new QCheckBox(tr("Micro vias to the next layer"), &dialog);
    micro->setObjectName(QStringLiteral("microVias"));
    micro->setEnabled(microReady);
    if (!microReady) micro->setToolTip(tr("A board of more than two layers whose rules give micro vias (Board Setup)."));
    form->addRow(micro);
    auto* heat = new QCheckBox(tr("Thermal vias into the pad under the body"), &dialog);
    heat->setObjectName(QStringLiteral("thermalVias"));
    form->addRow(heat);
    QDoubleSpinBox* pitch = lengthBox(1.0, 0.3, 5, 0.1);
    pitch->setObjectName(QStringLiteral("thermalPitch"));
    form->addRow(tr("Pitch of the thermal vias"), pitch);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    route::FanoutOptions options;
    options.outerRings = rings->value();
    options.viaInPad = inPad->isChecked();
    options.microVias = micro->isEnabled() && micro->isChecked();
    options.thermalVias = heat->isChecked();
    options.thermalPitch = fromMm(pitch->value());
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const route::FanoutResult done = route::fanout(changed, picked.index, options);
    QApplication::restoreOverrideCursor();
    QStringList notes;
    for (const std::string& note : done.notes) notes << tr(note.c_str());
    if (done.vias == 0) {
        QMessageBox::information(this, tr("Fan Out Selected Part"),
                                 tr("Nothing was laid.") + (notes.isEmpty() ? QString() : QStringLiteral("\n") + notes.join(QStringLiteral("\n"))));
        return;
    }
    m_session.checkpoint();
    m_session.board = changed;
    m_session.notify();
    statusBar()->showMessage(tr("%1 vias with their tracks; %2 pads got none.").arg(done.vias).arg(done.skipped) +
                                 (notes.isEmpty() ? QString() : QStringLiteral(" ") + notes.join(QStringLiteral("; "))), 15000);
}

// Jogs and stairs laid again from corner to corner: the net of the selected track, or every net.
void MainWindow::straightenTracks() {
    if (onSchematic() || onLibrary()) return;
    core::Board changed = m_session.board;
    const BoardView::Selection picked = m_view->selection();
    const int net = picked.kind == BoardView::Selection::Kind::Track && picked.index < static_cast<int>(changed.tracks.size())
                        ? changed.tracks[static_cast<std::size_t>(picked.index)].net : -1;
    std::vector<std::size_t> tracks;
    for (std::size_t t = 0; t < changed.tracks.size(); ++t) {
        if ((net < 0 || changed.tracks[t].net == net) && !changed.tracks[t].locked) tracks.push_back(t);
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    int vias = 0;
    const int fewer = route::straighten(changed, tracks, &vias);
    if ((fewer != 0 || vias > 0) && !changed.zones.empty()) core::fillZones(changed);
    QApplication::restoreOverrideCursor();
    if (fewer <= 0 && vias == 0) {
        statusBar()->showMessage(tr("Nothing to straighten: the tracks are as short as the rules let them be."), 8000);
        return;
    }
    m_session.checkpoint();
    m_session.board = changed;
    m_session.notify();
    if (vias > 0) {
        statusBar()->showMessage(tr("Tracks straightened: %1 fewer pieces, %2 vias moved.").arg(std::max(0, fewer)).arg(vias), 10000);
        return;
    }
    statusBar()->showMessage(net < 0 ? tr("Tracks straightened: %1 fewer pieces.").arg(fewer)
                                     : tr("Tracks of %1 straightened: %2 fewer pieces.").arg(QString::fromStdString(changed.nets[static_cast<std::size_t>(net)].name)).arg(fewer), 10000);
}

void MainWindow::addCopperToGroup() {
    core::Board& board = m_session.board;
    const BoardView::Selection picked = activeView()->selection();
    const bool track = picked.kind == BoardView::Selection::Kind::Track && picked.index >= 0 && picked.index < static_cast<int>(board.tracks.size());
    const bool via = picked.kind == BoardView::Selection::Kind::Via && picked.index >= 0 && picked.index < static_cast<int>(board.vias.size());
    const bool keepout = picked.kind == BoardView::Selection::Kind::Keepout && picked.index >= 0 && picked.index < static_cast<int>(board.keepouts.size());
    const bool ruleArea = picked.kind == BoardView::Selection::Kind::RuleArea && picked.index >= 0 && picked.index < static_cast<int>(board.ruleAreas.size());
    if (!track && !via && !keepout && !ruleArea) {
        statusBar()->showMessage(tr("Select a track, a via, a keepout or an area with rules first; a track goes with its whole route up to the pads."), 6000);
        return;
    }
    // The groups of footprints, each named by its first few references.
    std::map<int, QStringList> groups;
    for (const core::Footprint& footprint : board.footprints) {
        if (footprint.group != 0) groups[footprint.group] << QString::fromStdString(footprint.reference);
    }
    if (groups.empty()) {
        statusBar()->showMessage(tr("There is no group of footprints yet; select footprints and use Group (Ctrl+G)."), 6000);
        return;
    }
    std::vector<int> numbers;
    QStringList names;
    for (auto& [number, references] : groups) {
        references.sort();
        numbers.push_back(number);
        names << (references.size() > 4 ? QStringList(references.mid(0, 4)).join(QStringLiteral(", ")) + QStringLiteral(", …") : references.join(QStringLiteral(", ")));
    }
    int group = numbers.front();
    if (numbers.size() > 1) {
        bool ok = false;
        const QString name = QInputDialog::getItem(this, tr("Add to a Group"), tr("The group of footprints:"), names, 0, false, &ok);
        if (!ok) return;
        group = numbers[static_cast<std::size_t>(std::max<qsizetype>(0, names.indexOf(name)))];
    }
    m_session.checkpoint();
    if (keepout || ruleArea) {
        (keepout ? board.keepouts[static_cast<std::size_t>(picked.index)].group : board.ruleAreas[static_cast<std::size_t>(picked.index)].group) = group;
        m_session.notify();
        statusBar()->showMessage(tr("The area belongs to the group of %1 now.").arg(names[static_cast<qsizetype>(std::find(numbers.begin(), numbers.end(), group) - numbers.begin())]), 6000);
        return;
    }
    core::Board::Route route;
    if (track) route = board.routeOf(static_cast<std::size_t>(picked.index));
    else route.vias = {static_cast<std::size_t>(picked.index)};
    board.setCopperGroup(route.tracks, route.vias, group);
    m_session.notify();
    statusBar()->showMessage(tr("%1 tracks and %2 vias belong to the group of %3 now.").arg(route.tracks.size()).arg(route.vias.size()).arg(names[static_cast<qsizetype>(std::find(numbers.begin(), numbers.end(), group) - numbers.begin())]), 6000);
}

void MainWindow::roundTrackCorners() {
    if (onSchematic() || onLibrary()) return;
    // The radius: the last one used, 1 mm the first time.
    QSettings settings;
    bool ok = false;
    const double radius = QInputDialog::getDouble(this, tr("Round Track Corners"),
                                                  tr("Radius of the arcs (mm). The tracks of the selected one's net, or all when no track is selected:"),
                                                  settings.value(QStringLiteral("tracks/cornerRadius"), 1.0).toDouble(), 0.05, 100, 2, &ok);
    if (!ok) return;
    settings.setValue(QStringLiteral("tracks/cornerRadius"), radius);
    core::Board changed = m_session.board;
    const BoardView::Selection picked = m_view->selection();
    const int net = picked.kind == BoardView::Selection::Kind::Track && picked.index < static_cast<int>(changed.tracks.size())
                        ? changed.tracks[static_cast<std::size_t>(picked.index)].net : -1;
    std::vector<std::size_t> tracks;
    for (std::size_t t = 0; t < changed.tracks.size(); ++t) {
        if ((net < 0 || changed.tracks[t].net == net) && !changed.tracks[t].locked) tracks.push_back(t);
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const int rounded = route::roundCorners(changed, tracks, fromMm(radius));
    if (rounded != 0 && !changed.zones.empty()) core::fillZones(changed);
    QApplication::restoreOverrideCursor();
    if (rounded <= 0) {
        statusBar()->showMessage(tr("No corner could be rounded: none with room for an arc that keeps the rules."), 8000);
        return;
    }
    m_session.checkpoint();
    m_session.board = changed;
    m_session.notify();
    statusBar()->showMessage(tr("Corners rounded: %1.").arg(rounded), 10000);
}

// The board goes out as a Specctra design into a folder of its own, the program the user names routes it, and the
// session it writes is put on the board. What the program prints is shown while it runs.
void MainWindow::routeExternally() {
    if (onSchematic() || onLibrary()) showPage(m_boardPage);
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("externalRouter"));
    dialog.setWindowTitle(tr("Route with an External Router"));
    dialog.resize(720, 460);
    auto* all = new QVBoxLayout(&dialog);
    auto* note = new QLabel(tr("The command that starts the router. {dsn} stands for the design the program writes for it, {ses} for the session file it is to write with the result. "
                               "The router is a program of your own (for example FreeRouting); ctrlEDA does not bring one."), &dialog);
    note->setWordWrap(true);
    all->addWidget(note);
    QSettings settings;
    auto* command = new QLineEdit(settings.value(QStringLiteral("externalRouter/command"), QStringLiteral("java -jar freerouting.jar -de {dsn} -do {ses}")).toString(), &dialog);
    command->setObjectName(QStringLiteral("command"));
    all->addWidget(command);
    auto* log = new QPlainTextEdit(&dialog);
    log->setObjectName(QStringLiteral("log"));
    log->setReadOnly(true);
    log->setMaximumBlockCount(5000);
    all->addWidget(log, 1);
    auto* state = new QLabel(&dialog);
    state->setObjectName(QStringLiteral("state"));
    state->setWordWrap(true);
    all->addWidget(state);
    auto* buttons = new QHBoxLayout;
    auto* start = new QPushButton(tr("Route"), &dialog);
    start->setObjectName(QStringLiteral("start"));
    auto* stop = new QPushButton(tr("Stop"), &dialog);
    stop->setObjectName(QStringLiteral("stop"));
    stop->setEnabled(false);
    auto* close = new QPushButton(tr("Close"), &dialog);
    buttons->addStretch(1);
    buttons->addWidget(start);
    buttons->addWidget(stop);
    buttons->addWidget(close);
    all->addLayout(buttons);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);

    QTemporaryDir folder;
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    const QString design = folder.filePath(QStringLiteral("board.dsn")), session = folder.filePath(QStringLiteral("board.ses"));
    bool stopped = false;
    const auto done = [&](const QString& text) {
        start->setEnabled(true);
        stop->setEnabled(false);
        command->setEnabled(true);
        state->setText(text);
    };
    connect(start, &QPushButton::clicked, &dialog, [&] {
        QStringList parts = QProcess::splitCommand(command->text().trimmed());
        if (parts.isEmpty()) {
            state->setText(tr("Write the command that starts the router."));
            return;
        }
        if (!folder.isValid()) {
            state->setText(tr("There is no temporary folder to write the design into."));
            return;
        }
        QFile::remove(session);
        try {
            io::writeTextFile(design.toStdString(), io::specctraDsn(m_session.board));
        } catch (const std::exception& error) {
            state->setText(findings::inLanguage(error.what()));
            return;
        }
        settings.setValue(QStringLiteral("externalRouter/command"), command->text().trimmed());
        for (QString& part : parts) part.replace(QStringLiteral("{dsn}"), QDir::toNativeSeparators(design)).replace(QStringLiteral("{ses}"), QDir::toNativeSeparators(session));
        log->clear();
        stopped = false;
        start->setEnabled(false);
        stop->setEnabled(true);
        command->setEnabled(false);
        state->setText(tr("The router is running..."));
        const QString program = parts.takeFirst();
        // From the folder of the board, so that a router lying beside it is found by its name.
        // That folder may be gone or never made: then the temporary one.
        process.setWorkingDirectory(QDir(startFolder()).exists() ? startFolder() : folder.path());
        process.start(program, parts);
    });
    connect(stop, &QPushButton::clicked, &dialog, [&] {
        stopped = true;
        process.kill();
    });
    connect(&process, &QProcess::readyReadStandardOutput, &dialog, [&] {
        const QString text = QString::fromLocal8Bit(process.readAllStandardOutput());
        log->moveCursor(QTextCursor::End);
        log->insertPlainText(text);
        log->moveCursor(QTextCursor::End);
    });
    connect(&process, &QProcess::errorOccurred, &dialog, [&](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) done(tr("The router could not be started: %1").arg(process.errorString()));
    });
    connect(&process, &QProcess::finished, &dialog, [&](int code, QProcess::ExitStatus) {
        if (stopped) {
            done(tr("Stopped. The board is as it was."));
            return;
        }
        if (!QFileInfo::exists(session)) {
            done(tr("The router ended (code %1) and wrote no session file. The board is as it was.").arg(code));
            return;
        }
        try {
            core::Board changed = m_session.board;
            const io::SessionReport report = io::applySpecctraSession(changed, io::readTextFile(session.toStdString()));
            if (!changed.zones.empty()) core::fillZones(changed);
            m_session.checkpoint();
            m_session.board = changed;
            m_session.notify();
            QString message = tr("%1 tracks and %2 vias taken over. Check the rules (F10).").arg(report.tracks).arg(report.vias);
            if (!report.unknownNets.empty()) message += QLatin1Char(' ') + tr("Nets the board does not have: %1.").arg(report.unknownNets.size());
            done(message);
        } catch (const std::exception& error) {
            done(findings::inLanguage(error.what()));
        }
    });
    dialog.exec();
    // Closed while it still runs: the router is ended and its result is not taken over.
    process.disconnect();
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(3000);
    }
}

void MainWindow::tuneSelectedTrack() {
    core::Board& board = m_session.board;
    const BoardView::Selection picked = m_view->selection();
    if (onSchematic() || onLibrary() || picked.kind != BoardView::Selection::Kind::Track || picked.index >= static_cast<int>(board.tracks.size())) {
        statusBar()->showMessage(tr("Select a straight track of the net that should be longer."), 6000);
        return;
    }
    const int net = board.tracks[static_cast<std::size_t>(picked.index)].net;
    const double now = core::netLength(board, net) / 1e6;
    // The other half of a pair says how long this one should be.
    double wanted = now, pairLength = 0;
    QString partner;
    for (const core::DiffPair& pair : core::findDiffPairs(board)) {
        if (pair.positive == net || pair.negative == net) {
            const int other = pair.positive == net ? pair.negative : pair.positive;
            partner = QString::fromStdString(board.nets[static_cast<std::size_t>(other)].name);
            wanted = std::max(now, core::netLength(board, other) / 1e6);
            pairLength = (now + core::netLength(board, other) / 1e6) / 2;
        }
    }
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("tuneLength"));
    dialog.setWindowTitle(tr("Tune Length"));
    auto* form = new QFormLayout(&dialog);
    form->addRow(tr("Net"), new QLabel(QString::fromStdString(net > 0 ? board.nets[static_cast<std::size_t>(net)].name : std::string()), &dialog));
    form->addRow(tr("Length now"), new QLabel(QStringLiteral("%1 mm").arg(now, 0, 'f', 3), &dialog));
    if (!partner.isEmpty()) {
        form->addRow(tr("Other half of the pair"), new QLabel(QStringLiteral("%1: %2 mm").arg(partner).arg(wanted, 0, 'f', 3), &dialog));
    }
    const auto spin = [&](const char* name, double value, double low, double high) {
        auto* box = new LengthBox(&dialog);
        box->setObjectName(QString::fromLatin1(name));
        box->setRange(low, high);
        box->setValue(value);
        return box;
    };
    auto* target = spin("target", wanted, 0, 5000);
    auto* amplitude = spin("amplitude", 1.5, 0.2, 20);
    form->addRow(tr("Length wanted"), target);
    form->addRow(tr("Height of the bumps, at most"), amplitude);
    auto* cutCorners = new QComboBox(&dialog);
    cutCorners->setObjectName(QStringLiteral("corners"));
    cutCorners->addItems({tr("Right-angled"), tr("Cut at 45°"), tr("Rounded")});
    cutCorners->setCurrentIndex(static_cast<int>(BoardView::meanderCorners()));
    form->addRow(tr("Corners of the meander"), cutCorners);
    // A pair as a whole: both tracks folded together, the length that of the pair.
    auto* together = new QCheckBox(tr("Both tracks of the pair together, side by side (length of the pair)"), &dialog);
    together->setObjectName(QStringLiteral("pair"));
    together->setVisible(!partner.isEmpty());
    form->addRow(together);
    connect(together, &QCheckBox::toggled, &dialog, [=](bool on) { target->setValue(on ? pairLength : wanted); });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    core::Board changed = board;
    const route::Corners corners = static_cast<route::Corners>(cutCorners->currentIndex());
    BoardView::setMeanderCorners(corners);
    const route::TuneResult result = together->isChecked() ? route::tunePairLength(changed, picked.index, fromMm(target->value()), fromMm(amplitude->value()), 0, corners)
                                                           : route::tuneLength(changed, picked.index, fromMm(target->value()), fromMm(amplitude->value()), 0, corners);
    if (!result.done) {
        QMessageBox::information(this, dialog.windowTitle(), tr("The track was not changed: %1.").arg(findings::inLanguage(result.reason)));
        return;
    }
    m_session.checkpoint();
    board = changed;
    if (!board.zones.empty()) {
        core::fillZones(board);
    }
    m_view->select({});
    m_session.notify();
    statusBar()->showMessage((together->isChecked() ? tr("The pair is %1 mm long now, with %2 bumps.") : tr("The net is %1 mm long now, with %2 bumps."))
                                 .arg(result.lengthMm, 0, 'f', 3).arg(result.bumps), 8000);
}

// A whole KiCad project becomes a new, unsaved board with its schematic.
bool MainWindow::importKicadProject(const QString& path) {
    io::KicadProjectReport report;
    core::Board board;
    // An EAGLE schematic or board (.sch, .brd), an Altium or EasyEDA one, or a KiCad project.
    const QString ending = QFileInfo(path).suffix().toLower();
    const bool altium = ending == QStringLiteral("prjpcb") || ending == QStringLiteral("schdoc") || ending == QStringLiteral("pcbdoc");
    const bool easyEda = ending == QStringLiteral("epro") || ending == QStringLiteral("epro2") || ending == QStringLiteral("json") || ending == QStringLiteral("zip");
    bool kicad = false;
    QString title = altium ? tr("Import Altium Project") : easyEda ? tr("Import EasyEDA Project") : tr("Import KiCad Project");
    QString which;
    if (easyEda && !chooseBoard(path, which)) return false;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    try {
        board = readForeign(path, &report, &kicad, which);
        if (!kicad && !altium && !easyEda) title = tr("Import EAGLE Project");
    } catch (const std::exception& error) {
        QApplication::restoreOverrideCursor();
        QMessageBox::warning(this, title, findings::inLanguage(error.what()));
        return false;
    }
    m_session.board = board;
    // The 3D models: from the libraries, else the STEP files the KiCad footprints name.
    const int modelled = kicad ? m_session.modelsForKicadBoard(QFileInfo(path).absolutePath().toStdString()) : 0;
    QApplication::restoreOverrideCursor();
    m_session.undoStack.clear();
    m_session.redoStack.clear();
    m_path.clear();
    m_saved = io::writeBoard(m_session.board);
    m_view->select({});
    m_schematic->openSheet({});
    m_session.notify();
    m_view->fit();
    m_schematic->fit();
    showWork();
    QString text = tr("Schematic: %1 sheets, %2 parts, %3 wires.\nBoard: %4 footprints, %5 tracks, %6 vias, %7 zones.")
                       .arg(report.sheets).arg(report.symbols).arg(report.wires).arg(report.footprints).arg(report.tracks).arg(report.vias).arg(report.zones);
    if (kicad && report.footprints > 0) text += QStringLiteral("\n") + tr("3D models: %1 of %2 parts.").arg(modelled).arg(report.footprints);
    QStringList notes;
    for (const std::string& note : report.notes) {
        const QString said = tr(note.c_str());
        notes << QStringLiteral("• ") + (said == QString::fromStdString(note) ? findings::inLanguage(note) : said);   // with a number in it
    }
    QMessageBox box(QMessageBox::Information, title, text, QMessageBox::Ok, this);
    if (!notes.isEmpty()) {
        box.setInformativeText(notes.join(QStringLiteral("\n")));
    }
    box.exec();
    return true;
}

void MainWindow::importNetlist() {
    const QString path = QFileDialog::getOpenFileName(this, tr("Import KiCad Netlist"), startFolder(), tr("KiCad netlists (*.net)"));
    if (path.isEmpty()) {
        return;
    }
    io::NetlistReport report;
    core::Board board = m_session.board;
    try {
        report = io::applyNetlist(board, io::readKicadNetlist(io::readTextFile(path.toStdString())), m_session.library);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Import KiCad Netlist"), findings::inLanguage(error.what()));
        return;
    }
    m_session.checkpoint();
    m_session.board = board;
    if (!m_session.board.zones.empty()) {
        core::fillZones(m_session.board);
    }
    m_session.notify();
    m_view->fit();
    QStringList lines;
    for (const std::string& line : report.missing) {
        lines << findings::inLanguage(line);
    }
    for (const std::string& pin : report.unknownPins) {
        lines << tr("%1: the footprint has no such pad").arg(QString::fromStdString(pin));
    }
    showProblems(lines, {});
    statusBar()->showMessage(tr("Netlist: %1 parts added below the board, %2 updated, %3 nets.")
                                 .arg(report.added.size()).arg(report.updated.size()).arg(report.nets), 8000);
}

void MainWindow::importSymbols() {
    const QString path = QFileDialog::getOpenFileName(this, tr("Import KiCad Symbols"), startFolder(), tr("KiCad symbol libraries (*.kicad_sym)"));
    if (path.isEmpty()) {
        return;
    }
    try {
        const std::vector<core::SymbolDef> symbols = io::importKicadSymbols(io::readTextFile(path.toStdString()));
        for (const core::SymbolDef& symbol : symbols) {
            m_session.symbols[symbol.name] = symbol;
        }
        statusBar()->showMessage(tr("Symbols imported: %1. The library now has %2.").arg(symbols.size()).arg(m_session.symbols.size()), 8000);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Import KiCad Symbols"), findings::inLanguage(error.what()));
    }
}

// ---- board --------------------------------------------------------------------

// Parts without a footprint cannot come to the board: said before, not left to be found out from an empty board.
// Resistors, capacitors, coils and diodes can be given the usual one here. False: the user goes back.
bool MainWindow::askAboutFootprints(core::Board& board) {
    std::vector<core::SchSymbol*> without;
    int fillable = 0;
    const std::function<void(core::Schematic&)> look = [&](core::Schematic& sheet) {
        for (core::SchSymbol& symbol : sheet.symbols) {
            if (!symbol.footprint.empty() || symbol.symbol.power || symbol.reference.empty() || symbol.reference.front() == '#') continue;
            if (board.findFootprint(symbol.reference) >= 0) continue;
            without.push_back(&symbol);
            if (m_session.library.count(core::usualFootprint(symbol.symbol))) ++fillable;
        }
        for (core::Schematic& child : sheet.children) look(child);
    };
    look(board.schematic);
    if (without.empty()) return true;
    QStringList names;
    for (const core::SchSymbol* symbol : without) {
        const QString name = QString::fromStdString(symbol->reference);
        if (!names.contains(name)) names << name;
    }
    const int all = static_cast<int>(names.size());
    if (all > 12) names = names.mid(0, 12) << QStringLiteral("…");
    QMessageBox box(QMessageBox::Warning, tr("Update from Schematic"),
                    tr("Parts without a footprint: %1. They will not come to the board.").arg(all) + QStringLiteral("\n\n") + names.join(QStringLiteral(", ")),
                    QMessageBox::Cancel, this);
    box.setObjectName(QStringLiteral("withoutFootprint"));
    box.setInformativeText(tr("A footprint is chosen in the properties of the part (double click)."));
    QPushButton* fill = fillable > 0 ? box.addButton(tr("Give %1 parts the 0603 size").arg(fillable), QMessageBox::AcceptRole) : nullptr;
    QPushButton* leave = box.addButton(tr("Go on without them"), fill ? QMessageBox::ActionRole : QMessageBox::AcceptRole);
    box.setDefaultButton(fill ? fill : leave);
    box.exec();
    if (box.clickedButton() == fill && fill) {
        for (core::SchSymbol* symbol : without) {
            if (const std::string usual = core::usualFootprint(symbol->symbol); m_session.library.count(usual)) symbol->footprint = usual;
        }
        return true;
    }
    return box.clickedButton() == leave;
}

void MainWindow::updateBoardFromSchematic() {
    if (m_session.board.schematic.empty()) {
        QMessageBox::information(this, tr("Update from Schematic"), tr("The schematic is empty."));
        return;
    }
    // As KiCad: parts not numbered yet (R?) cannot be told apart on the board; they are numbered first, when
    // the user agrees, else nothing is updated.
    {
        int unnumbered = 0;
        const std::function<void(const core::Schematic&)> count = [&](const core::Schematic& sheet) {
            for (const core::SchSymbol& symbol : sheet.symbols) {
                if (!symbol.symbol.power && !symbol.reference.empty() && symbol.reference.back() == '?') ++unnumbered;
            }
            for (const core::Schematic& child : sheet.children) count(child);
        };
        count(m_session.board.schematic);
        if (unnumbered > 0) {
            if (QMessageBox::question(this, tr("Update from Schematic"),
                                      tr("%1 parts are not numbered yet (R?). Number them now?").arg(unnumbered)) != QMessageBox::Yes) {
                return;
            }
            m_session.checkpoint();
            core::renameParts(m_session.board, core::annotateSchematic(m_session.board.schematic, false));
        }
    }
    core::Board board = m_session.board;
    if (!askAboutFootprints(board)) return;
    const io::NetlistReport report = io::applyNetlist(board, io::schematicNetlist(board.schematic), m_session.library);
    m_session.checkpoint();
    m_session.board = board;
    if (!m_session.board.zones.empty()) {
        core::fillZones(m_session.board);
    }
    m_session.notify();
    showPage(m_boardPage);
    m_view->fit();
    QStringList lines;
    for (const std::string& line : report.replaced) {
        lines << tr("Another footprint: %1").arg(QString::fromStdString(line));
    }
    if (report.copper > 0) {
        lines << tr("%1 tracks and vias went with their pads to another net").arg(report.copper);
    }
    for (const std::string& line : report.missing) {
        lines << findings::inLanguage(line);
    }
    for (const std::string& pin : report.unknownPins) {
        lines << tr("%1: the footprint has no such pad").arg(QString::fromStdString(pin));
    }
    for (const core::SchProblem& problem : core::findSchematicNets(board.schematic).problems) {
        if (problem.type == "no_footprint") continue;  // told above: it did not get to the board
        lines << findings::inLanguage(problem.message);
    }
    showProblems(lines, {});
    statusBar()->showMessage(tr("Schematic: %1 parts added below the board, %2 updated, %3 nets.")
                                 .arg(report.added.size()).arg(report.updated.size()).arg(report.nets), 8000);
    // As KiCad: the new parts hang on the cursor as one bunch; a click puts them down, Esc leaves them below.
    std::vector<int> added;
    for (int f = 0; f < static_cast<int>(m_session.board.footprints.size()); ++f) {
        if (std::find(report.added.begin(), report.added.end(), m_session.board.footprints[static_cast<std::size_t>(f)].reference) != report.added.end()) {
            added.push_back(f);
        }
    }
    if (!added.empty() && m_view->pickUpAtCursor(added)) {
        m_view->setFocus();
        statusBar()->showMessage(tr("%1 new parts hang on the cursor: a click puts them down, Esc leaves them below the board.").arg(added.size()), 12000);
    }
}

// Values, footprints and references changed on the board go back into the schematic.
void MainWindow::updateSchematicFromBoard() {
    if (m_session.board.schematic.empty()) {
        QMessageBox::information(this, tr("Update the Schematic from the Board"), tr("The schematic is empty."));
        return;
    }
    core::Board board = m_session.board;
    const io::SchematicUpdateReport report = io::updateSchematicFromBoard(board, m_session.library);
    if (report.changes() > 0) {
        m_session.checkpoint();
        m_session.board = board;
        m_session.notify();
    }
    QStringList lines;
    for (const auto* list : {&report.references, &report.values, &report.footprints, &report.fields}) {
        for (const std::string& line : *list) lines << QString::fromStdString(line);
    }
    for (const std::string& reference : report.unknown) {
        lines << tr("%1 is on the board but not in the schematic").arg(QString::fromStdString(reference));
    }
    showProblems(lines, {});
    statusBar()->showMessage(tr("Schematic: %1 references, %2 values and %3 footprints taken from the board.")
                                 .arg(report.references.size()).arg(report.values.size()).arg(report.footprints.size()), 8000);
}

// One part in a list to choose from: by what it is found, under which category it stands.
struct MainWindow::PickRow {
    QString name, value;
    std::string category;
    QString text;
};

// The parts that hold every word typed, under their categories; the one that fits best is picked, Enter takes it.
void MainWindow::fillPicker(QTreeWidget* list, QLabel* note, const QString& typedText, const std::vector<PickRow>& rows) {
    const int limit = 300;   // thousands of parts: a category shows its first matches only
    const QStringList words = typedText.toLower().split(' ', Qt::SkipEmptyParts);
    const QString typed = words.join(' ');
    list->clear();
    int matches = 0;
    bool cut = false;
    std::map<std::string, QTreeWidgetItem*> groups;
    std::map<std::string, int> counts;
    QTreeWidgetItem* best = nullptr;
    int bestRank = 99;
    QString bestName;
    for (const PickRow& row : rows) {
        const QString haystack = row.text.toLower();
        if (!std::all_of(words.begin(), words.end(), [&](const QString& word) { return haystack.contains(word); })) continue;
        ++matches;
        QTreeWidgetItem*& group = groups[row.category];
        if (!group) {
            group = new QTreeWidgetItem(list);
            group->setFlags(Qt::ItemIsEnabled);
        }
        if (++counts[row.category] > limit) {
            cut = true;
            continue;
        }
        auto* item = new QTreeWidgetItem(group);
        item->setText(0, row.name);
        if (words.isEmpty()) continue;
        // How well it matches what was typed, as KiCad ranks it: the name itself, the name starting with it, the
        // value, then anything else.
        const QString lowName = row.name.toLower(), lowValue = row.value.toLower();
        const int rank = lowName == typed ? 0 : lowValue == typed ? 1 : lowName.startsWith(typed) ? 2 : lowValue.startsWith(typed) ? 3 : lowName.contains(typed) ? 4 : 5;
        if (!best || rank < bestRank || (rank == bestRank && lowName.size() < bestName.size())) {
            best = item;
            bestRank = rank;
            bestName = lowName;
        }
    }
    QTreeWidgetItem* first = nullptr;
    for (const auto& [category, group] : groups) {
        group->setText(0, QStringLiteral("%1  (%2)").arg(tr(category.c_str())).arg(counts[category]));
        // With something typed, or little to show, the categories stand open.
        group->setExpanded(!words.isEmpty() || matches <= 40 || groups.size() == 1);
        if (!first && group->isExpanded()) first = group->child(0);
    }
    list->sortItems(0, Qt::AscendingOrder);
    note->setText(cut ? tr("%1 parts match; a category shows its first %2. Type more to narrow it down.").arg(matches).arg(limit)
                      : tr("%1 parts match.").arg(matches));
    if (best) list->setCurrentItem(best);
    else if (first) list->setCurrentItem(first);
}

void MainWindow::placeFootprint() {
    if (m_session.library.empty()) {
        QMessageBox::information(this, tr("Place Footprint"), tr("The library is empty. Import KiCad footprints first (File menu)."));
        return;
    }
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("placeFootprint"));
    dialog.setWindowTitle(tr("Place Footprint"));
    dialog.resize(760, 780);
    auto* form = new QFormLayout(&dialog);
    auto* filter = new QLineEdit(&dialog);
    filter->setPlaceholderText(tr("Search: name, value, manufacturer, parameters"));
    auto* list = new QTreeWidget(&dialog);
    list->setObjectName(QStringLiteral("partTree"));
    list->setHeaderHidden(true);
    auto* preview = new PartPreview(&dialog);
    auto* reference = new QLineEdit(&dialog);
    reference->setObjectName(QStringLiteral("reference"));
    auto* value = new QLineEdit(&dialog);
    auto* note = new QLabel(&dialog);
    form->addRow(filter);
    form->addRow(list);
    form->addRow(preview);
    form->addRow(tr("Reference"), reference);
    form->addRow(tr("Value"), value);
    form->addRow(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    // What the installed libraries lack may be in a pack.
    bool inPacks = false;
    auto* more = buttons->addButton(tr("Search in Library Packs..."), QDialogButtonBox::ResetRole);
    more->setObjectName(QStringLiteral("searchPacks"));
    more->setAutoDefault(false);
    connect(more, &QPushButton::clicked, &dialog, [&] {
        inPacks = true;
        dialog.reject();
    });
    const auto chosen = [&]() -> const core::Footprint* {
        const QTreeWidgetItem* item = list->currentItem();
        if (!item || !item->parent()) return nullptr;
        const auto found = m_session.library.find(item->text(0).toStdString());
        return found == m_session.library.end() ? nullptr : &found->second;
    };
    const auto fill = [&] {
        std::vector<PickRow> rows;
        rows.reserve(m_session.library.size());
        for (const auto& [name, footprint] : m_session.library) {
            PickRow row{QString::fromStdString(name), QString::fromStdString(footprint.value), core::footprintCategory(footprint),
                        QString::fromStdString(name + " " + footprint.value)};
            for (const auto& [key, content] : footprint.fields) row.text += ' ' + QString::fromStdString(content);
            rows.push_back(std::move(row));
        }
        fillPicker(list, note, filter->text(), rows);
    };
    // The next free reference of its kind stands ready until one is typed.
    const auto freeReference = [&](const core::Footprint& footprint) {
        static const std::map<std::string, std::string> letters = {{"Resistors", "R"}, {"Capacitors", "C"}, {"Inductors", "L"}, {"Diodes", "D"},
            {"Connectors", "J"}, {"Crystals", "Y"}, {"Fuses", "F"}, {"Switches and relays", "SW"}, {"Test points and marks", "TP"},
            {"Transformers", "T"}, {"Transistor packages", "Q"}, {"Enclosures", "MP"}};
        const auto known = letters.find(core::footprintCategory(footprint));
        const std::string letter = known == letters.end() ? "U" : known->second;
        const core::Schematic all = core::flattenSchematic(m_session.board.schematic);
        for (int n = 1;; ++n) {
            const std::string name = letter + std::to_string(n);
            if (m_session.board.findFootprint(name) < 0 &&
                std::none_of(all.symbols.begin(), all.symbols.end(), [&](const core::SchSymbol& symbol) { return symbol.reference == name; })) return name;
        }
    };
    connect(list, &QTreeWidget::currentItemChanged, &dialog, [&] {
        const core::Footprint* footprint = chosen();
        std::shared_ptr<const core::Mesh3> model;
        if (footprint && !footprint->model && !footprint->modelName.empty()) model = m_session.findModel(footprint->modelName, footprint->name);
        preview->show(nullptr, footprint, model);
        if (footprint && !reference->isModified()) reference->setText(QString::fromStdString(freeReference(*footprint)));
    });
    connect(&FarModels::instance(), &FarModels::arrived, &dialog, [&] {
        if (const core::Footprint* footprint = chosen(); footprint && !footprint->model && !footprint->modelName.empty()) {
            preview->show(nullptr, footprint, m_session.findModel(footprint->modelName, footprint->name));
        }
    });
    const auto finish = [&] {
        const std::string name = reference->text().trimmed().toStdString();
        if (!chosen() || name.empty() || m_session.board.findFootprint(name) >= 0) {
            QMessageBox::warning(&dialog, tr("Place Footprint"), tr("Choose a footprint from the library and a reference that is not used yet."));
            return;   // the window stays, with what was chosen
        }
        dialog.accept();
    };
    connect(buttons, &QDialogButtonBox::accepted, &dialog, finish);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(list, &QTreeWidget::itemDoubleClicked, &dialog, [&](QTreeWidgetItem* item) {
        if (item->parent()) finish();
    });
    connect(filter, &QLineEdit::textChanged, &dialog, fill);
    fill();
    filter->installEventFilter(new ListKeys(list, &dialog));
    filter->setFocus();
    const int answer = dialog.exec();
    if (inPacks) libraryPacks(filter->text().trimmed());
    if (answer != QDialog::Accepted) return;
    core::Footprint part = *chosen();
    part.reference = reference->text().trimmed().toStdString();
    part.value = value->text().toStdString();
    // In the middle of the board, and from there on the cursor: a click puts it down.
    core::Coord x = 0, y = 0;
    for (core::Point p : m_session.board.outline) {
        x += p.x / static_cast<core::Coord>(m_session.board.outline.size());
        y += p.y / static_cast<core::Coord>(m_session.board.outline.size());
    }
    part.position = {x, y};
    m_session.checkpoint();
    m_session.board.footprints.push_back(part);
    const int index = static_cast<int>(m_session.board.footprints.size()) - 1;
    m_view->select({BoardView::Selection::Kind::Footprint, index});
    if (!m_session.board.zones.empty()) {
        core::fillZones(m_session.board);
    }
    m_session.notify();
    // An enclosure is not carried about: the board has taken its shape around the place it stands in.
    if (!core::isEnclosure(part) && m_view->pickUpAtCursor({index})) m_view->setFocus();
}

void MainWindow::addPour() {
    core::Board& board = m_session.board;
    if (board.nets.size() < 2 || board.outline.size() < 3) {
        QMessageBox::information(this, tr("Add Copper Pour"), tr("The board needs an outline and at least one net."));
        return;
    }
    // Over the whole board, GND to start with; everything is set in its window.
    m_session.checkpoint();
    core::Zone zone;
    zone.net = 1;
    for (std::size_t n = 1; n < board.nets.size(); ++n) {
        if (board.nets[n].name == "GND") zone.net = static_cast<int>(n);
    }
    // On the back, when the net has something there to pour to; with all its parts on the front, on the front.
    const auto reaches = [&](int layer) {
        for (const core::CopperItem& item : core::collectCopper(board)) {
            if (item.net == zone.net && (item.layer < 0 || item.layer == layer)) return true;
        }
        return false;
    };
    zone.layer = board.copperLayers - 1;
    if (!reaches(zone.layer) && reaches(0)) zone.layer = 0;
    board.zones.push_back(zone);
    properties::editZone(this, m_session, static_cast<int>(board.zones.size()) - 1, true);
}

// Every copper pour of the board in a list: opened, removed, put higher or lower in priority, poured again.
void MainWindow::listPours() {
    if (onSchematic() || onLibrary()) showPage(m_boardPage);
    core::Board& board = m_session.board;
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("pours"));
    dialog.setWindowTitle(tr("Copper Pours"));
    dialog.resize(640, 380);
    auto* layout = new QVBoxLayout(&dialog);
    auto* list = new QTableWidget(0, 5, &dialog);
    list->setObjectName(QStringLiteral("pourList"));
    list->setHorizontalHeaderLabels({tr("Name"), tr("Net"), tr("Layer"), tr("Priority"), tr("Outline")});
    list->horizontalHeader()->setStretchLastSection(true);
    list->setSelectionBehavior(QAbstractItemView::SelectRows);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->verticalHeader()->hide();
    const auto fill = [&, list] {
        const int keep = list->currentRow();
        list->setRowCount(static_cast<int>(board.zones.size()));
        for (int row = 0; row < list->rowCount(); ++row) {
            const core::Zone& zone = board.zones[static_cast<std::size_t>(row)];
            const QString net = zone.net > 0 && zone.net < static_cast<int>(board.nets.size()) ? QString::fromStdString(board.nets[static_cast<std::size_t>(zone.net)].name) : QString();
            list->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(zone.name)));
            list->setItem(row, 1, new QTableWidgetItem(net));
            list->setItem(row, 2, new QTableWidgetItem(QString::fromStdString(board.layerName(zone.layer))));
            list->setItem(row, 3, new QTableWidgetItem(QString::number(zone.priority)));
            list->setItem(row, 4, new QTableWidgetItem(zone.outline.size() < 3 ? tr("the whole board") : tr("corners: %1").arg(zone.outline.size())
                                                       + (zone.hatched ? QStringLiteral(", ") + tr("hatched") : QString())));
        }
        list->resizeColumnsToContents();
        if (keep >= 0 && keep < list->rowCount()) list->selectRow(keep);
    };
    fill();
    layout->addWidget(list, 1);
    auto* buttons = new QHBoxLayout;
    const auto button = [&](const QString& text, const char* name) {
        auto* made = new QPushButton(text, &dialog);
        made->setObjectName(QLatin1String(name));
        buttons->addWidget(made);
        return made;
    };
    QPushButton* open = button(tr("Properties..."), "pourOpen");
    QPushButton* added = button(tr("New..."), "pourNew");
    QPushButton* removed = button(tr("Remove"), "pourRemove");
    QPushButton* higher = button(tr("Higher Priority"), "pourHigher");
    QPushButton* lower = button(tr("Lower Priority"), "pourLower");
    QPushButton* again = button(tr("Pour All Again"), "pourAgain");
    buttons->addStretch(1);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const auto row = [list] { return list->currentRow(); };
    connect(open, &QPushButton::clicked, &dialog, [&, row] {
        if (row() >= 0) properties::editZone(&dialog, m_session, row());
        fill();
    });
    connect(list, &QTableWidget::cellDoubleClicked, &dialog, [open] { open->click(); });
    connect(added, &QPushButton::clicked, &dialog, [&] {
        addPour();
        fill();
        list->selectRow(list->rowCount() - 1);
    });
    connect(removed, &QPushButton::clicked, &dialog, [&, row] {
        if (row() < 0) return;
        m_session.checkpoint();
        board.zones.erase(board.zones.begin() + row());
        core::fillZones(board);
        m_session.notify();
        fill();
    });
    for (const auto& [push, step] : {std::pair{higher, 1}, std::pair{lower, -1}}) {
        const int by = step;
        connect(push, &QPushButton::clicked, &dialog, [&, row, by] {
            if (row() < 0) return;
            core::Zone& zone = board.zones[static_cast<std::size_t>(row())];
            if (zone.priority + by < 0) return;
            m_session.checkpoint();
            zone.priority += by;
            core::fillZones(board);
            m_session.notify();
            fill();
        });
    }
    connect(again, &QPushButton::clicked, &dialog, [&] {
        m_session.checkpoint();
        core::fillZones(board);
        m_session.notify();
        statusBar()->showMessage(tr("Every copper pour is poured again."), 5000);
    });
    dialog.exec();
}

// A text, a line, a rectangle or a circle drawn on the board itself, on any layer that is not copper:
// a logo text on the silkscreen, a note for the factory, a mark on a user layer.
void MainWindow::editBoardDrawing(int index, core::Point at) {
    core::Board& board = m_session.board;
    const bool fresh = index < 0 || index >= static_cast<int>(board.drawings.size());
    core::FootprintGraphic drawing;
    if (fresh) {
        drawing.kind = core::FootprintGraphic::Kind::Text;
        drawing.layer = m_view->drawingLayer();   // as the strip at the top of the board has it
        drawing.back = m_view->drawingBack();
        drawing.size = fromMm(1.5);
        drawing.width = m_view->drawingWidth();
        drawing.a = at;
        drawing.b = {at.x + fromMm(10), at.y};
        drawing.radius = fromMm(2);
    } else {
        drawing = board.drawings[static_cast<std::size_t>(index)];
    }
    const bool rectangle = drawing.kind == core::FootprintGraphic::Kind::Polygon;
    if (rectangle && drawing.points.size() >= 3) {
        // A polygon is shown by the box around it; one that is no rectangle keeps its corners unless the box is changed.
        drawing.a = drawing.b = drawing.points.front();
        for (core::Point p : drawing.points) {
            drawing.a = {std::min(drawing.a.x, p.x), std::min(drawing.a.y, p.y)};
            drawing.b = {std::max(drawing.b.x, p.x), std::max(drawing.b.y, p.y)};
        }
    }
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("boardDrawing"));
    dialog.setWindowTitle(fresh ? tr("Add Text or Drawing") : tr("Text or Drawing of the Board"));
    auto* form = new QFormLayout(&dialog);
    auto* kind = new QComboBox(&dialog);
    kind->setObjectName(QStringLiteral("kind"));
    kind->addItems({tr("Text"), tr("Line"), tr("Rectangle"), tr("Circle"), tr("Arc")});
    const bool arc = drawing.kind == core::FootprintGraphic::Kind::Arc;
    kind->setCurrentIndex(drawing.kind == core::FootprintGraphic::Kind::Text ? 0 : drawing.kind == core::FootprintGraphic::Kind::Line ? 1 : rectangle ? 2 : arc ? 4 : 3);
    // An arc is kept by its ends and its bow; here it is shown by its ends and its radius.
    core::Point arcMiddleWas;
    core::Coord arcRadiusWas = 0;
    const core::Coord bowWas = arc ? drawing.radius : 0;
    if (arc && core::arcCentre(drawing, arcMiddleWas, arcRadiusWas)) drawing.radius = arcRadiusWas;
    kind->setEnabled(fresh);
    auto* layer = new QComboBox(&dialog);
    layer->setObjectName(QStringLiteral("layer"));
    for (const BoardView::DrawRow& row : BoardView::drawRows()) {
        layer->addItem(QString::fromStdString(core::drawLayerName(row.layer, row.back)));
    }
    layer->setCurrentIndex(std::max(0, layer->findText(QString::fromStdString(core::drawLayerName(drawing.layer, drawing.back)))));
    auto* text = new QLineEdit(QString::fromStdString(drawing.text), &dialog);
    text->setObjectName(QStringLiteral("text"));
    const auto number = [&](const char* name, core::Coord value, double low) {
        auto* box = new LengthBox(&dialog);
        box->setObjectName(QString::fromLatin1(name));
        box->setRange(low, 1000);
        box->setValue(toMm(value));
        return box;
    };
    QDoubleSpinBox* x1 = number("x1", drawing.a.x, -1000);
    QDoubleSpinBox* y1 = number("y1", drawing.a.y, -1000);
    QDoubleSpinBox* x2 = number("x2", drawing.b.x, -1000);
    QDoubleSpinBox* y2 = number("y2", drawing.b.y, -1000);
    QDoubleSpinBox* radius = number("radius", drawing.radius, 0.01);
    QDoubleSpinBox* size = number("size", drawing.size > 0 ? drawing.size : fromMm(1.5), 0.2);
    QDoubleSpinBox* width = number("width", drawing.width, 0);
    auto* rotation = new QDoubleSpinBox(&dialog);
    rotation->setObjectName(QStringLiteral("rotation"));
    rotation->setRange(-360, 360);
    rotation->setSuffix(QStringLiteral(" °"));
    rotation->setValue(drawing.rotation);
    form->addRow(tr("What"), kind);
    form->addRow(tr("Layer"), layer);
    form->addRow(tr("Text"), text);
    form->addRow(tr("Height of the letters"), size);
    // The lettering: the pen's strokes, or a font drawn as outlines (those that come with ctrlEDA, those of this machine).
    auto* font = new QComboBox(&dialog);
    font->setObjectName(QStringLiteral("font"));
    font->setEditable(true);
    font->addItem(tr("Strokes of a pen"), QString());
    for (const std::string& name : core::outlineFontNames()) font->addItem(QString::fromStdString(name), QString::fromStdString(name));
    if (drawing.font.empty()) {
        font->setCurrentIndex(0);
    } else {
        const int known = font->findData(QString::fromStdString(drawing.font));
        if (known >= 0) font->setCurrentIndex(known);
        else font->setEditText(QString::fromStdString(drawing.font));
    }
    form->addRow(tr("Lettering"), font);
    form->addRow(tr("Rotation"), rotation);
    // How the text stands against its place, as a text editor has it: three icons for left, centre and right,
    // three for up and down, one for mirrored.
    auto* align = new IconChoice({{QStringLiteral("text-align-left"), tr("Begins at its place")},
                                  {QStringLiteral("text-align-center"), tr("Around its place")},
                                  {QStringLiteral("text-align-right"), tr("Ends at its place")}}, &dialog);
    align->setObjectName(QStringLiteral("align"));
    align->setCurrentIndex(drawing.align < 0 ? 0 : drawing.align > 0 ? 2 : 1);
    auto* valign = new IconChoice({{QStringLiteral("text-on-line"), tr("Stands on its place")},
                                   {QStringLiteral("text-on-middle"), tr("Around its place")},
                                   {QStringLiteral("text-under-line"), tr("Hangs under its place")}}, &dialog);
    valign->setObjectName(QStringLiteral("valign"));
    valign->setCurrentIndex(drawing.valign < 0 ? 0 : drawing.valign > 0 ? 2 : 1);
    auto* mirrored = iconToggle(QStringLiteral("flip-horizontal"), tr("Written mirrored (reads right through the board)"), drawing.mirrored, &dialog);
    mirrored->setObjectName(QStringLiteral("mirrored"));
    auto* placing = new QWidget(&dialog);
    auto* placingRow = new QHBoxLayout(placing);
    placingRow->setContentsMargins(0, 0, 0, 0);
    placingRow->setSpacing(10);
    placingRow->addWidget(align);
    placingRow->addWidget(valign);
    placingRow->addWidget(mirrored);
    placingRow->addStretch(1);
    form->addRow(tr("Alignment"), placing);
    form->addRow(tr("X (start, corner, middle)"), x1);
    form->addRow(tr("Y (start, corner, middle)"), y1);
    form->addRow(tr("X (end, opposite corner)"), x2);
    form->addRow(tr("Y (end, opposite corner)"), y2);
    form->addRow(tr("Radius"), radius);
    form->addRow(tr("Line width"), width);
    // Only the rows the chosen kind uses can be filled in.
    const auto show = [&] {
        const int chosen = kind->currentIndex();
        for (QWidget* field : {static_cast<QWidget*>(text), static_cast<QWidget*>(size), static_cast<QWidget*>(rotation), static_cast<QWidget*>(align), static_cast<QWidget*>(valign), static_cast<QWidget*>(mirrored), static_cast<QWidget*>(font)}) field->setEnabled(chosen == 0);
        x2->setEnabled(chosen == 1 || chosen == 2 || chosen == 4);
        y2->setEnabled(chosen == 1 || chosen == 2 || chosen == 4);
        radius->setEnabled(chosen == 3 || chosen == 4);
    };
    connect(kind, &QComboBox::currentIndexChanged, &dialog, show);
    show();
    if (kind->currentIndex() == 0) {
        text->setFocus();   // the words are what one comes to write
        text->selectAll();
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    core::FootprintGraphic made = drawing;
    const core::Point a{fromMm(x1->value()), fromMm(y1->value())}, b{fromMm(x2->value()), fromMm(y2->value())};
    const int chosen = kind->currentIndex();
    core::parseDrawLayer(layer->currentText().toStdString(), made.layer, made.back);
    made.width = fromMm(width->value());
    if (chosen == 0) {
        if (text->text().trimmed().isEmpty()) return;
        made.kind = core::FootprintGraphic::Kind::Text;
        made.text = text->text().toStdString();
        made.size = fromMm(size->value());
        made.rotation = rotation->value();
        made.align = align->currentIndex() - 1;
        made.valign = valign->currentIndex() - 1;
        made.mirrored = mirrored->isChecked();
        // A name typed in, or one of the list; the first row is the pen.
        const QString typed = font->currentText().trimmed();
        made.font = font->currentIndex() == 0 && typed == font->itemText(0) ? std::string() : (font->findText(typed) >= 0 ? font->itemData(font->findText(typed)).toString() : typed).toStdString();
        made.a = a;
    } else if (chosen == 1) {
        if (a == b) return;
        made.kind = core::FootprintGraphic::Kind::Line;
        made.a = a;
        made.b = b;
    } else if (chosen == 2) {
        if (a.x == b.x || a.y == b.y) return;
        made.kind = core::FootprintGraphic::Kind::Polygon;
        if (!(a == drawing.a && b == drawing.b && !fresh)) {
            made.points = {a, {b.x, a.y}, b, {a.x, b.y}};
        }
    } else if (chosen == 4) {
        if (a == b) return;
        // From the ends and the radius back to the bow: on the side it was on, and the long way round
        // if it went the long way round. A radius too small for the two ends gives half a circle.
        const double chord = std::hypot(static_cast<double>(b.x - a.x), static_cast<double>(b.y - a.y));
        const double r = std::max(static_cast<double>(fromMm(radius->value())), chord / 2);
        const double sag = std::sqrt(std::max(0.0, r * r - chord * chord / 4));
        const bool longWay = arc && std::abs(static_cast<double>(bowWas)) > static_cast<double>(arcRadiusWas) + 1;
        const double bow = longWay ? r + sag : r - sag;
        made.kind = core::FootprintGraphic::Kind::Arc;
        made.a = a;
        made.b = b;
        made.radius = static_cast<core::Coord>(std::llround(bowWas < 0 ? -bow : bow));
        if (arc && a == drawing.a && b == drawing.b && fromMm(radius->value()) == arcRadiusWas) made.radius = bowWas;  // untouched: exactly as it was
        if (made.radius == 0) return;
    } else {
        made.kind = core::FootprintGraphic::Kind::Circle;
        made.a = a;
        made.radius = fromMm(radius->value());
    }
    m_session.checkpoint();
    if (fresh) {
        board.drawings.push_back(made);
        m_view->select({BoardView::Selection::Kind::Drawing, static_cast<int>(board.drawings.size()) - 1});
    } else {
        board.drawings[static_cast<std::size_t>(index)] = made;
    }
    m_session.notify();
}

void MainWindow::addKeepout() {
    core::Board& board = m_session.board;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Add Keepout Area"));
    auto* form = new QFormLayout(&dialog);
    auto* layer = new QComboBox(&dialog);
    layer->addItem(tr("Every copper layer"));
    for (int i = 0; i < board.copperLayers; ++i) {
        layer->addItem(QString::fromStdString(board.layerName(i)));
    }
    QDoubleSpinBox* corner[4];
    const double start[4] = {0, 0, 5, 5};
    for (int i = 0; i < 4; ++i) {
        corner[i] = new LengthBox(&dialog);
        corner[i]->setRange(-1000, 1000);
        corner[i]->setValue(start[i]);
    }
    form->addRow(tr("Layer"), layer);
    form->addRow(tr("Left"), corner[0]);
    form->addRow(tr("Bottom"), corner[1]);
    form->addRow(tr("Right"), corner[2]);
    form->addRow(tr("Top"), corner[3]);
    form->addRow(new QLabel(tr("Poured copper stays out of the area, autoroute lays nothing there and the rule check reports tracks in it."), &dialog));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const core::Coord x0 = fromMm(std::min(corner[0]->value(), corner[2]->value())), x1 = fromMm(std::max(corner[0]->value(), corner[2]->value()));
    const core::Coord y0 = fromMm(std::min(corner[1]->value(), corner[3]->value())), y1 = fromMm(std::max(corner[1]->value(), corner[3]->value()));
    if (x0 == x1 || y0 == y1) {
        return;
    }
    m_session.checkpoint();
    core::Keepout keepout;
    keepout.layer = layer->currentIndex() - 1;
    keepout.outline = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    board.keepouts.push_back(keepout);
    if (!board.zones.empty()) {
        core::fillZones(board);
    }
    m_session.notify();
}

void MainWindow::editRules() {
    BoardSetup setup(m_session.board, this);
    if (setup.exec() != QDialog::Accepted) {
        return;
    }
    const core::Rules rules = setup.rules();
    const std::vector<core::Board::StackLayer> stack = setup.stackup();
    if (rules == m_session.board.rules && stack == m_session.board.stackup) {
        return;
    }
    m_session.checkpoint();
    m_session.board.rules = rules;
    if (stack != m_session.board.stackup) {
        core::setStackup(m_session.board, stack);  // the window lets nothing through that would be refused here
    }
    if (!m_session.board.zones.empty()) {
        core::fillZones(m_session.board);
    }
    m_session.notify();
}

void MainWindow::autoroute() {
    // The router works on a copy of the board in a thread of its own. As Eagle did, the window shows the
    // tracks as they are laid and how many of the connections are made, in per cent; Stop keeps what is
    // routed so far.
    statusBar()->showMessage(tr("Routing..."));
    core::Board board = m_session.board;
    const std::vector<core::Track> tracksBefore = m_session.board.tracks;
    const std::vector<core::Via> viasBefore = m_session.board.vias;
    route::Result result;
    QString failure;
    std::atomic<int> done{0}, total{0};
    std::atomic<bool> stop{false}, finished{false};
    // What is laid so far, taken from the router's copy between two nets (in its own thread) now and then.
    std::mutex shotLock;
    std::vector<core::Track> shotTracks;
    std::vector<core::Via> shotVias;
    bool shotNew = false;
    auto lastShot = std::chrono::steady_clock::now();
    route::Options options;
    options.progress = [&](int routed, int all) {
        done = routed;
        total = all;
        const auto now = std::chrono::steady_clock::now();
        if (now - lastShot > std::chrono::milliseconds(120)) {
            const std::lock_guard<std::mutex> hold(shotLock);
            shotTracks = board.tracks;
            shotVias = board.vias;
            shotNew = true;
            lastShot = now;
        }
        return !stop.load();
    };
    // All connections of the board, as the status counts them: a net of n pads has n - 1.
    int connections = 0;
    {
        std::map<int, int> pads;
        for (const core::Footprint& footprint : m_session.board.footprints) {
            for (const core::Pad& pad : footprint.pads) ++pads[pad.net];
        }
        for (const auto& [net, count] : pads) {
            if (net > 0 && count >= 2) connections += count - 1;
        }
        connections = std::max(1, connections);
    }
    QProgressDialog progress(tr("Routing..."), tr("Stop"), 0, 100, this);
    progress.setObjectName(QStringLiteral("autorouteProgress"));
    progress.setWindowTitle(tr("Autoroute"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setAutoReset(false);
    progress.setAutoClose(false);
    // In the lower right corner, so the board is seen behind it.
    progress.adjustSize();
    progress.move(mapToGlobal(QPoint(width() - progress.width() - 24, height() - progress.height() - 48)));
    std::thread worker([&] {
        try {
            result = route::autoroute(board, options);
        } catch (const std::exception& error) {
            failure = findings::inLanguage(error.what());
        }
        finished = true;
    });
    int percent = 0;
    auto lastCount = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    while (!finished.load()) {
        QApplication::processEvents(QEventLoop::AllEvents, 50);
        bool fresh = false;
        {
            const std::lock_guard<std::mutex> hold(shotLock);
            if (shotNew) {
                m_session.board.tracks = shotTracks;
                m_session.board.vias = shotVias;
                shotNew = false;
                fresh = true;
            }
        }
        if (fresh) {
            m_view->update();
            // The share of the connections that are made, counted on what is shown (not more often than
            // three times a second: on a large board the count takes a while).
            const auto now = std::chrono::steady_clock::now();
            if (now - lastCount > std::chrono::milliseconds(300)) {
                const int open = static_cast<int>(core::findAirwires(m_session.board).size());
                percent = std::clamp((connections - open) * 100 / connections, 0, 99);
                lastCount = now;
            }
        }
        progress.setValue(percent);
        const QString pass = total.load() > 0 ? tr("net %1 of %2").arg(std::min(done.load() + 1, total.load())).arg(total.load()) : QString();
        progress.setLabelText(tr("Routing: %1 % of the connections made").arg(percent) + (pass.isEmpty() ? QString() : QStringLiteral("\n") + pass));
        statusBar()->showMessage(tr("Routing: %1 %").arg(percent));
        if (progress.wasCanceled()) {
            stop = true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    worker.join();
    progress.reset();
    // The board as it was before the pictures of the routing: the undo step starts from there.
    m_session.board.tracks = tracksBefore;
    m_session.board.vias = viasBefore;
    if (!failure.isEmpty()) {
        m_session.notify();
        statusBar()->clearMessage();
        QMessageBox::warning(this, tr("Autoroute"), failure);
        return;
    }
    m_session.checkpoint();
    m_session.board = board;
    m_session.notify();

    QStringList lines;
    for (const route::NetResult& net : result.nets) {
        if (!net.routed) {
            lines << tr("Net %1 is not routed: %2").arg(QString::fromStdString(board.nets[net.net].name), findings::inLanguage(net.reason));
        }
    }
    for (const std::string& note : result.pairNotes) {
        // "USB: why": the pair was routed as two nets instead.
        const std::size_t colon = note.find(": ");
        const QString why = colon == std::string::npos ? QString() : tr(note.substr(colon + 2).c_str());
        lines << tr("Pair %1 is not routed as a pair: %2").arg(QString::fromStdString(note.substr(0, colon)), why);
    }
    // What the fan-out of the ball grids did before the routing.
    for (const auto& [reference, done] : result.fanouts) {
        QStringList notes;
        for (const std::string& note : done.notes) notes << tr(note.c_str());
        lines << tr("%1 was fanned out: %2 vias. %3").arg(QString::fromStdString(reference)).arg(done.vias).arg(notes.join(QStringLiteral("; ")));
    }
    showProblems(lines, {});
    statusBar()->showMessage((result.stopped ? tr("Stopped. ") : QString()) +
                             tr("Routed %1 nets, %2 failed, in %3 s.").arg(result.routed).arg(result.failed).arg(result.seconds, 0, 'f', 1) +
                             (result.pairs > 0 ? QStringLiteral(" ") + tr("%1 differential pairs as pairs.").arg(result.pairs) : QString()), 10000);
}

void MainWindow::unrouteAll() {
    if (m_session.board.tracks.empty() && m_session.board.vias.empty()) {
        return;
    }
    m_session.checkpoint();
    std::erase_if(m_session.board.tracks, [](const core::Track& track) { return !track.locked; });  // locked ones stay
    std::erase_if(m_session.board.vias, [](const core::Via& via) { return !via.locked; });
    m_view->select({});
    if (!m_session.board.zones.empty()) {
        core::fillZones(m_session.board);
    }
    m_session.notify();
}

void MainWindow::checkRules() {
    m_schematicChecked = false;
    m_schematicProblems.clear();
    m_schematic->setProblems({});
    const drc::Report report = drc::check(m_session.board);
    QStringList lines;
    std::vector<core::Point> places;
    for (const drc::Violation& violation : report.violations) {
        lines << (violation.severity == core::Severity::Warning ? tr("Warning: %1") : tr("Error: %1")).arg(findings::inLanguage(violation.message));
        places.push_back(violation.at);
    }
    showProblems(lines, places);
    for (const drc::Violation& violation : report.violations) m_problemTypes.push_back(violation.type);
    // Warnings are told apart by their colour.
    for (int row = 0; row < m_problems->count() && row < static_cast<int>(report.violations.size()); ++row) {
        if (report.violations[static_cast<std::size_t>(row)].severity == core::Severity::Warning) {
            m_problems->item(row)->setForeground(QColor(0xd9, 0x8a, 0x00));
        }
    }
    statusBar()->showMessage(report.clean() ? tr("The board passes the rule check.")
                                            : tr("Rule check: %1 errors, %2 warnings.").arg(report.errors()).arg(report.warnings()), 10000);
    if (report.excluded > 0) {
        statusBar()->showMessage(statusBar()->currentMessage() + QLatin1Char(' ') + tr("Left out as in order: %1.").arg(report.excluded), 10000);
    }
}

void MainWindow::excludeFinding(int row) {
    if (row < 0 || row >= static_cast<int>(m_problemTypes.size()) || row >= static_cast<int>(m_problemPlaces.size()) || m_problemTypes[static_cast<std::size_t>(row)].empty()) {
        return;
    }
    m_session.checkpoint();
    m_session.board.rules.excluded.push_back({m_problemTypes[static_cast<std::size_t>(row)], m_problemPlaces[static_cast<std::size_t>(row)]});
    m_session.notify();
    checkRules();
}

void MainWindow::showProblems(const QStringList& lines, const std::vector<core::Point>& places) {
    m_problems->clear();
    m_problems->addItems(lines);
    refreshStatusProblems();
    m_problemPlaces = places;
    m_problemTypes.clear();  // filled by the rule check only: other lists have nothing to exclude
    m_view->setMarkers(places);
}

bool MainWindow::writePdf(const QString& path, QString* error) const { return Paper(m_session.board.withVariant(m_session.board.shownVariant), PaperOptions()).writePdf(path, error); }

void MainWindow::printOrPdf() {
    const QString name = m_path.isEmpty() ? QString::fromStdString(m_session.board.name) : QFileInfo(m_path).completeBaseName();
    // As it is shown: the parts a variant leaves out are crossed out on the drawings too.
    core::Board built = m_session.board.withVariant(m_session.board.shownVariant);
    if (!built.shownVariant.empty()) built.name += " (" + built.shownVariant + ")";
    PaperDialog dialog(built, m_schematic->sheetPath(), startFolder() + QLatin1Char('/') + name + QStringLiteral(".pdf"), this);
    dialog.exec();
    if (!dialog.written().isEmpty()) statusBar()->showMessage(tr("PDF written: %1").arg(QDir::toNativeSeparators(dialog.written())), 8000);
}

// Assembly variants: for each, which parts are left out and which have another value.
void MainWindow::editVariants() {
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("variants"));
    dialog.setWindowTitle(tr("Assembly Variants"));
    dialog.resize(980, 560);
    auto* outer = new QVBoxLayout(&dialog);
    auto* top = new QHBoxLayout;
    auto* choice = new QComboBox(&dialog);
    choice->setObjectName(QStringLiteral("variant"));
    auto* addButton = new QPushButton(tr("New..."), &dialog);
    addButton->setObjectName(QStringLiteral("add"));
    auto* removeButton = new QPushButton(tr("Remove"), &dialog);
    removeButton->setObjectName(QStringLiteral("remove"));
    top->addWidget(new QLabel(tr("Variant"), &dialog));
    top->addWidget(choice, 1);
    auto* copyButton = new QPushButton(tr("Duplicate..."), &dialog);
    copyButton->setObjectName(QStringLiteral("copy"));
    top->addWidget(addButton);
    top->addWidget(copyButton);
    top->addWidget(removeButton);
    outer->addLayout(top);
    auto* findRow = new QHBoxLayout;
    auto* find = new QLineEdit(&dialog);
    find->setObjectName(QStringLiteral("find"));
    find->setClearButtonEnabled(true);
    find->setPlaceholderText(tr("Reference or value"));
    auto* differing = new QCheckBox(tr("Only what differs from the board"), &dialog);
    differing->setObjectName(QStringLiteral("differing"));
    findRow->addWidget(find, 1);
    findRow->addWidget(differing);
    outer->addLayout(findRow);
    auto* hint = new QLabel(tr("A variant is the same board built with other parts: some are left out, some have another value.\nNew... makes the first one."), &dialog);
    hint->setObjectName(QStringLiteral("hint"));
    hint->setAlignment(Qt::AlignCenter);
    outer->addWidget(hint, 1);
    auto* table = new QTableWidget(&dialog);
    table->setObjectName(QStringLiteral("parts"));
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setColumnCount(6);
    table->setHorizontalHeaderLabels({tr("Reference"), tr("Value"), tr("Placed"), tr("Value in this variant"), tr("Part number in this variant"),
                                      tr("Other fields (name=content; ...)")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->horizontalHeader()->setStretchLastSection(true);
    table->verticalHeader()->setVisible(false);
    outer->addWidget(table, 1);
    outer->addWidget(new QLabel(tr("Fabrication Files writes a bill of materials and placement files for each variant."), &dialog));
    // The variant the windows show: its parts left out are crossed in the schematic and missing in 3D.
    auto* showRow = new QHBoxLayout;
    auto* showChoice = new QCheckBox(tr("Show the chosen variant in the schematic and in 3D"), &dialog);
    showChoice->setObjectName(QStringLiteral("showVariant"));
    showChoice->setChecked(!m_session.board.shownVariant.empty());
    showRow->addWidget(showChoice);
    showRow->addStretch(1);
    outer->addLayout(showRow);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    outer->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    std::vector<core::Board::Variant> variants = m_session.board.variants;
    int shown = -1;
    bool filling = false;
    // What the table says goes into the variant it shows.
    const auto keep = [&] {
        if (shown < 0 || shown >= static_cast<int>(variants.size())) return;
        core::Board::Variant& variant = variants[static_cast<std::size_t>(shown)];
        variant.notPlaced.clear();
        variant.values.clear();
        for (int row = 0; row < table->rowCount(); ++row) {
            const std::string reference = table->item(row, 0)->text().toStdString();
            if (table->item(row, 2)->checkState() != Qt::Checked) variant.notPlaced.insert(reference);
            const QString value = table->item(row, 3)->text().trimmed();
            if (!value.isEmpty() && value != table->item(row, 1)->text()) variant.values[reference] = value.toStdString();
            // The part number of the variant, and the other fields that differ in it: "manufacturer=TDK; lcsc=C1234".
            std::map<std::string, std::string> fields;
            const QString number = table->item(row, 4)->text().trimmed();
            if (!number.isEmpty()) fields["mpn"] = number.toStdString();
            for (const QString& entry : table->item(row, 5)->text().split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
                const qsizetype equals = entry.indexOf(QLatin1Char('='));
                const QString name = equals > 0 ? entry.left(equals).trimmed() : QString();
                if (!name.isEmpty() && name != QLatin1String("mpn")) fields[name.toStdString()] = entry.mid(equals + 1).trimmed().toStdString();
            }
            if (fields.empty()) {
                variant.fields.erase(reference);
            } else {
                variant.fields[reference] = fields;
            }
        }
    };
    // By their references as people read them: R2 before R10.
    std::vector<const core::Footprint*> parts;
    for (const core::Footprint& footprint : m_session.board.footprints) parts.push_back(&footprint);
    QCollator order;
    order.setNumericMode(true);
    std::stable_sort(parts.begin(), parts.end(), [&](const core::Footprint* a, const core::Footprint* b) {
        return order.compare(QString::fromStdString(a->reference), QString::fromStdString(b->reference)) < 0;
    });
    const auto filter = [&] {
        const QString wanted = find->text().trimmed();
        for (int row = 0; row < table->rowCount(); ++row) {
            bool shows = wanted.isEmpty();
            for (int column : {0, 1, 3}) shows = shows || table->item(row, column)->text().contains(wanted, Qt::CaseInsensitive);
            if (differing->isChecked()) {
                const bool leftOut = table->item(row, 2)->flags().testFlag(Qt::ItemIsUserCheckable) && table->item(row, 2)->checkState() != Qt::Checked;
                shows = shows && (leftOut || !table->item(row, 3)->text().isEmpty() || !table->item(row, 4)->text().isEmpty() || !table->item(row, 5)->text().isEmpty());
            }
            table->setRowHidden(row, !shows);
        }
    };
    const auto show = [&](int index) {
        keep();
        filling = true;
        shown = index;
        const bool any = index >= 0 && index < static_cast<int>(variants.size());
        hint->setVisible(!any);
        for (QWidget* widget : std::initializer_list<QWidget*>{table, removeButton, copyButton, find, differing}) widget->setEnabled(any);
        table->setVisible(any);
        table->setRowCount(any ? static_cast<int>(parts.size()) : 0);
        for (int row = 0; row < table->rowCount(); ++row) {
            const core::Footprint& footprint = *parts[static_cast<std::size_t>(row)];
            const core::Board::Variant& variant = variants[static_cast<std::size_t>(index)];
            const auto fixed = [](const QString& text) {
                auto* item = new QTableWidgetItem(text);
                item->setFlags(item->flags() & ~Qt::ItemIsEditable);
                return item;
            };
            table->setItem(row, 0, fixed(QString::fromStdString(footprint.reference)));
            table->setItem(row, 1, fixed(QString::fromStdString(footprint.value)));
            auto* placed = new QTableWidgetItem;
            placed->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            placed->setCheckState(variant.notPlaced.count(footprint.reference) || footprint.doNotPlace ? Qt::Unchecked : Qt::Checked);
            if (footprint.doNotPlace) placed->setFlags(Qt::NoItemFlags);  // left out on the board itself
            table->setItem(row, 2, placed);
            const auto value = variant.values.find(footprint.reference);
            table->setItem(row, 3, new QTableWidgetItem(value == variant.values.end() ? QString() : QString::fromStdString(value->second)));
            const auto fields = variant.fields.find(footprint.reference);
            const bool numbered = fields != variant.fields.end() && fields->second.count("mpn");
            table->setItem(row, 4, new QTableWidgetItem(numbered ? QString::fromStdString(fields->second.at("mpn")) : QString()));
            QStringList others;
            if (fields != variant.fields.end()) {
                for (const auto& [name, content] : fields->second) {
                    if (name != "mpn") others << QString::fromStdString(name) + QLatin1Char('=') + QString::fromStdString(content);
                }
            }
            table->setItem(row, 5, new QTableWidgetItem(others.join(QStringLiteral("; "))));
        }
        filter();
        filling = false;
    };
    connect(find, &QLineEdit::textChanged, &dialog, filter);
    connect(differing, &QCheckBox::toggled, &dialog, filter);
    // A part chosen among others takes them with it: left out or placed all at once.
    connect(table, &QTableWidget::itemChanged, &dialog, [&](QTableWidgetItem* item) {
        if (filling || item->column() != 2 || !item->isSelected()) return;
        filling = true;
        for (const QModelIndex& index : table->selectionModel()->selectedRows(2)) {
            QTableWidgetItem* other = table->item(index.row(), 2);
            if (!table->isRowHidden(index.row()) && other->flags().testFlag(Qt::ItemIsUserCheckable)) other->setCheckState(item->checkState());
        }
        filling = false;
    });
    const auto list = [&](int choose) {
        filling = true;
        choice->clear();
        for (const core::Board::Variant& variant : variants) choice->addItem(QString::fromStdString(variant.name));
        choice->setCurrentIndex(choose);
        filling = false;
        shown = -1;  // the table belongs to no variant until it is filled again
        show(choose);
    };
    connect(choice, &QComboBox::currentIndexChanged, &dialog, [&](int index) {
        if (!filling) show(index);
    });
    const auto make = [&](bool copy) {
        bool ok = false;
        const QString name = QInputDialog::getText(&dialog, tr("Assembly Variants"), tr("Name of the variant:"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        for (const core::Board::Variant& variant : variants) {
            if (variant.name != name.toStdString()) continue;
            QMessageBox::information(&dialog, tr("Assembly Variants"), tr("There is a variant of this name already."));
            return;
        }
        keep();
        core::Board::Variant made;
        if (copy && shown >= 0) made = variants[static_cast<std::size_t>(shown)];
        made.name = name.toStdString();
        variants.push_back(std::move(made));
        list(static_cast<int>(variants.size()) - 1);
    };
    connect(addButton, &QPushButton::clicked, &dialog, [&] { make(false); });
    connect(copyButton, &QPushButton::clicked, &dialog, [&] { make(true); });
    connect(removeButton, &QPushButton::clicked, &dialog, [&] {
        if (shown < 0 || shown >= static_cast<int>(variants.size())) return;
        variants.erase(variants.begin() + shown);
        list(variants.empty() ? -1 : 0);
    });
    {
        const int current = m_session.board.findVariant(m_session.board.shownVariant);
        list(variants.empty() ? -1 : std::max(0, current));
    }
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    keep();
    const std::string showNow = showChoice->isChecked() && shown >= 0 && shown < static_cast<int>(variants.size()) ? variants[static_cast<std::size_t>(shown)].name : std::string();
    if (!(variants == m_session.board.variants) || showNow != m_session.board.shownVariant) {
        m_session.checkpoint();
        m_session.board.variants = variants;
        m_session.board.shownVariant = showNow;
        m_session.notify();
    }
}

void MainWindow::showManufacturingFiles(const QString& path) {
    // A Gerber or drill file comes with the others of its folder, as they go to the factory together; a ZIP
    // archive alone, with all it holds. On a tab, as every file.
    openDocument(path);
}

void MainWindow::exportFabrication() {
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Folder for the Fabrication Files"));
    if (folder.isEmpty()) {
        return;
    }
    const core::Board& board = m_session.board;
    std::string name = board.name.empty() ? "board" : board.name;
    for (char& c : name) {
        if (c == '/' || c == '\\' || c == ':' || c == ' ') {
            c = '_';
        }
    }
    std::map<std::string, std::string> files = io::fabricationFiles(board, name);
    files[name + "-bom.csv"] = io::bomCsv(board);
    for (auto& [file, content] : io::assemblyExtras(board, name)) files[file] = std::move(content);
    if (const std::string marks = io::fiducialsCsv(board); !marks.empty()) files[name + "-fiducials.csv"] = marks;
    files[name + "-placement.csv"] = io::placementCsv(board);
    files[name + "-top.pos"] = io::placementPos(board, core::Side::Front);
    files[name + "-bottom.pos"] = io::placementPos(board, core::Side::Back);
    files[name + ".ipc"] = io::ipcD356(board);  // the netlist for the electrical test
    files[name + "-ipc2581.xml"] = io::ipc2581(board, name);  // all of it in one file, for houses that read IPC-2581
    files[name + "-odb.zip"] = io::odbArchive(board, name);    // and as an ODB++ job
    // Each assembly variant gets a bill of materials and placement files of its own.
    for (const core::Board::Variant& variant : board.variants) {
        const core::Board built = board.withVariant(variant.name);
        std::string tag = variant.name;
        for (char& c : tag) {
            if (c == '/' || c == '\\' || c == ':' || c == ' ') c = '_';
        }
        files[name + "-" + tag + "-bom.csv"] = io::bomCsv(built);
        for (auto& [file, content] : io::assemblyExtras(built, name + "-" + tag)) files[file] = std::move(content);
        files[name + "-" + tag + "-placement.csv"] = io::placementCsv(built);
        files[name + "-" + tag + "-top.pos"] = io::placementPos(built, core::Side::Front);
        files[name + "-" + tag + "-bottom.pos"] = io::placementPos(built, core::Side::Back);
    }
    files[name + "-fabrication.zip"] = io::zipArchive(files);  // everything in one file for the factory
    try {
        for (const auto& [file, content] : files) {
            io::writeTextFile(QDir(folder).filePath(QString::fromStdString(file)).toStdString(), content);
        }
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Fabrication Files"), findings::inLanguage(error.what()));
        return;
    }
    refreshSheets();   // they are in the project tree at once
    const drc::Report report = drc::check(board);
    if (report.clean()) {
        statusBar()->showMessage(tr("Files written: %1.").arg(files.size()), 10000);
    } else {
        QMessageBox::warning(this, tr("Fabrication Files"),
                             tr("%1 files were written, but the rule check has %2 errors and %3 warnings. Run Check Rules before ordering.")
                                 .arg(files.size()).arg(report.errors()).arg(report.warnings()));
    }
}

// ---- drawing the schematic --------------------------------------------------------

// A page is "on" when it is the tab shown in the main window, or, taken out into a window of its own, when that window is the one worked in.
bool MainWindow::in3dWindow() const { return m_view3dWindow && m_view3dWindow->isVisible() && (m_3dHasKeys || m_view3dWindow->isActiveWindow()); }

BoardView* MainWindow::activeView() const { return in3dWindow() ? m_view3dWindow : m_view; }

bool MainWindow::pageActive(const QWidget* page) const {
    if (in3dWindow()) {
        return false;  // the keys go to the 3D window: its own selection is worked on
    }
    if (m_tabs->indexOf(const_cast<QWidget*>(page)) < 0) {
        return page->isActiveWindow();
    }
    return m_tabs->currentWidget() == page && !(m_schematicPage->isWindow() && m_schematicPage->isActiveWindow()) &&
           !(m_library->isWindow() && m_library->isActiveWindow()) && !(m_boardPage->isWindow() && m_boardPage->isActiveWindow());
}

void MainWindow::showPage(QWidget* page) {
    if (m_tabs->indexOf(page) >= 0) {
        m_tabs->setCurrentWidget(page);
    } else {
        page->raise();
        page->activateWindow();
    }
}

// Takes a page out of the tabs into a window of its own, for another monitor. Closing that window puts it back.
void MainWindow::detachPage(QWidget* page) {
    const int index = m_tabs->indexOf(page);
    if (index < 0) {
        showPage(page);
        return;
    }
    const QString title = m_tabs->tabText(index);
    page->setProperty("tabTitle", title);
    m_tabs->removeTab(index);
    if (m_tabs->indexOf(m_boardPage) >= 0) m_tabs->setCurrentWidget(m_boardPage);   // the work, not whatever tab was beside it
    updateTabs();
    page->setParent(this, Qt::Window);
    page->setWindowTitle(QStringLiteral("%1 — ctrlEDA").arg(title));
    // The commands of the menus work in that window too.
    for (QAction* action : findChildren<QAction*>()) {
        if (action->objectName().startsWith(QStringLiteral("cmd:"))) page->addAction(action);
    }
    page->installEventFilter(this);
    // On the next screen that has no window of the program yet, if there is one.
    const QList<QScreen*> screens = QGuiApplication::screens();
    QScreen* target = nullptr;
    for (QScreen* candidate : screens) {
        bool taken = candidate == screen();
        for (QWidget* other : {m_boardPage, static_cast<QWidget*>(m_schematicPage), static_cast<QWidget*>(m_library), static_cast<QWidget*>(m_view3dWindow)}) {
            taken = taken || (other && other != page && other->isWindow() && other->isVisible() && other->screen() == candidate);
        }
        if (!taken) {
            target = candidate;
            break;
        }
    }
    if (target) {
        page->setGeometry(target->availableGeometry());
        page->showMaximized();
    } else {
        page->resize(1100, 760);
        page->show();
    }
    page->activateWindow();
    refreshProperties();
}

bool MainWindow::netProbing() const {
    const QAction* nets = findChild<QAction*>(QStringLiteral("probeNets"));
    return nets && nets->isChecked();
}

void MainWindow::probeNetToBoard() {
    using Kind = SchematicView::Selection::Kind;
    const SchematicView::Selection picked = m_schematic->selection();
    const auto light = [&](int net) {
        for (BoardView* view : {m_view, static_cast<BoardView*>(m_view3dWindow)}) {
            if (view && (net > 0 || view->highlightedNet() == m_probedNet)) view->setHighlightedNet(net);
        }
        m_probedNet = net;
    };
    const core::Schematic& sheet = m_schematic->sheet();
    const bool power = picked.kind == Kind::Symbol && picked.index >= 0 && picked.index < static_cast<int>(sheet.symbols.size()) &&
                       sheet.symbols[static_cast<std::size_t>(picked.index)].symbol.power;
    const core::SchNetOnSheet* shown = nullptr;
    std::vector<core::SchNetOnSheet> nets;
    if (netProbing() && (picked.kind == Kind::Wire || picked.kind == Kind::Label || power)) {
        nets = core::netsOnSheet(m_session.board.schematic, m_schematic->sheetPath());
        for (const core::SchNetOnSheet& net : nets) {
            const std::vector<int>& of = picked.kind == Kind::Wire ? net.wires : net.labels;
            const bool here = power ? std::any_of(net.symbolPins.begin(), net.symbolPins.end(), [&](const auto& pin) { return pin.first == picked.index; })
                                    : std::find(of.begin(), of.end(), picked.index) != of.end();
            if (here) shown = &net;
        }
    }
    if (!shown) {
        m_schematic->clearShownNet();
        if (m_probedNet > 0) light(0);
        return;
    }
    m_schematic->setShownNet(*shown);
    // On the board the net may have another name (a board of its own): it is found by a pad of one of its pins.
    const auto& board = m_session.board;
    int net = 0;
    for (const auto& [reference, number] : shown->pins) {
        const int footprint = board.findFootprint(reference);
        if (footprint < 0 || net > 0) continue;
        for (const core::Pad& pad : board.footprints[static_cast<std::size_t>(footprint)].pads) {
            if (pad.name == number && pad.net > 0) net = pad.net;
        }
    }
    if (net == 0) net = std::max(0, board.findNet(shown->name));
    if (net > 0 || m_probedNet > 0) light(net);
}

void MainWindow::probeNetToSchematic(int net) {
    if (net <= 0 || !netProbing()) {
        m_schematic->clearShownNet();
        return;
    }
    std::set<std::pair<std::string, std::string>> pads;
    for (const core::Footprint& footprint : m_session.board.footprints) {
        for (const core::Pad& pad : footprint.pads) {
            if (pad.net == net) pads.insert({footprint.reference, pad.name});
        }
    }
    const core::Schematic& root = m_session.board.schematic;
    const std::string& name = m_session.board.nets[static_cast<std::size_t>(net)].name;
    // On the sheet that is open when the net is there, else on the first that has it.
    std::vector<std::vector<int>> paths = core::sheetPaths(root);
    std::stable_partition(paths.begin(), paths.end(), [&](const std::vector<int>& path) { return path == m_schematic->sheetPath(); });
    const core::SchConnectivity found = core::findSchematicNets(root);
    for (const std::vector<int>& path : paths) {
        bool known = false;
        for (const core::SchNetOnSheet& candidate : core::netsOnSheet(root, path, found)) {
            const bool same = pads.empty() ? candidate.name == name : std::any_of(candidate.pins.begin(), candidate.pins.end(), [&](const auto& pin) { return pads.count(pin) != 0; });
            if (!same) continue;
            known = true;
            if (candidate.wires.empty() && candidate.symbolPins.empty()) break;
            m_schematic->openSheet(path);
            m_schematic->setShownNet(candidate);
            return;
        }
        if (!known) break;   // no such net in the schematic
    }
    m_schematic->clearShownNet();
}

void MainWindow::probeFromSchematic() {
    if (m_probing) return;
    const QScopedValueRollback<bool> busy(m_probing, true);
    m_schematic->setMarkedPin(-1, -1);
    for (BoardView* view : {m_view, static_cast<BoardView*>(m_view3dWindow)}) {
        if (view) view->setMarkedPad(-1);
    }
    probeNetToBoard();
    const core::Schematic& sheet = m_schematic->sheet();
    // Probes for the simulation, while its window picks on the schematic.
    if (auto* simulation = findChild<SimulationWindow*>(QStringLiteral("simulation")); simulation && simulation->picking()) {
        std::vector<std::string> probes;
        const core::SchConnectivity nets = core::findSchematicNets(m_session.board.schematic);
        for (const SchematicView::Selection& item : m_schematic->selected()) {
            using Kind = SchematicView::Selection::Kind;
            if (item.kind == Kind::Label && item.index >= 0 && item.index < static_cast<int>(sheet.labels.size())) {
                probes.push_back(io::spiceNode(sheet.labels[static_cast<std::size_t>(item.index)].net));
            } else if (item.kind == Kind::Wire) {
                for (const core::SchNetOnSheet& net : core::netsOnSheet(m_session.board.schematic, m_schematic->sheetPath())) {
                    if (std::find(net.wires.begin(), net.wires.end(), item.index) != net.wires.end()) probes.push_back(io::spiceNode(net.name));
                }
            } else if ((item.kind == Kind::Symbol || item.kind == Kind::Reference || item.kind == Kind::Value) && item.index >= 0 &&
                       item.index < static_cast<int>(sheet.symbols.size())) {
                // The nets on the part's pins, and the current through a source.
                const core::SchSymbol& symbol = sheet.symbols[static_cast<std::size_t>(item.index)];
                for (const core::SchNet& net : nets.nets) {
                    for (const auto& [reference, pin] : net.pins) {
                        if (reference == symbol.reference) {
                            probes.push_back(io::spiceNode(net.name));
                            break;
                        }
                    }
                }
                const char first = symbol.reference.empty() ? ' ' : static_cast<char>(std::toupper(static_cast<unsigned char>(symbol.reference.front())));
                if (first == 'V') probes.push_back("i(" + symbol.reference + ")");
            }
        }
        probes.erase(std::remove(probes.begin(), probes.end(), std::string("0")), probes.end());
        if (!probes.empty()) simulation->addProbes(probes);
    }
    std::set<std::string> references;
    for (const SchematicView::Selection& item : m_schematic->selected()) {
        using Kind = SchematicView::Selection::Kind;
        if ((item.kind != Kind::Symbol && item.kind != Kind::Reference && item.kind != Kind::Value) || item.index < 0 ||
            item.index >= static_cast<int>(sheet.symbols.size())) {
            continue;
        }
        const core::SchSymbol& symbol = sheet.symbols[static_cast<std::size_t>(item.index)];
        if (!symbol.reference.empty() && symbol.reference.front() != '#' && !symbol.symbol.power) references.insert(symbol.reference);
    }
    if (references.empty()) return;
    std::vector<int> footprints;
    const auto& board = m_session.board;
    for (std::size_t i = 0; i < board.footprints.size(); ++i) {
        if (references.count(board.footprints[i].reference)) footprints.push_back(static_cast<int>(i));
    }
    if (footprints.empty()) return;
    for (BoardView* view : {m_view, static_cast<BoardView*>(m_view3dWindow)}) {
        if (!view) continue;
        view->selectFootprints(footprints);
        view->reveal(board.footprints[static_cast<std::size_t>(footprints.front())].position);
    }
}

void MainWindow::probeFromBoard(BoardView* from) {
    if (m_probing || !from) return;
    const QScopedValueRollback<bool> busy(m_probing, true);
    const auto& board = m_session.board;
    // The marks from before go; a net lit from the schematic too.
    m_schematic->setMarkedPin(-1, -1);
    for (BoardView* view : {m_view, static_cast<BoardView*>(m_view3dWindow)}) {
        if (!view) continue;
        view->setMarkedPad(-1);
        if (m_probedNet > 0 && view->highlightedNet() == m_probedNet) view->setHighlightedNet(0);
    }
    m_probedNet = 0;
    // The net of a track, a via or poured copper is shown in the schematic.
    {
        using Kind = BoardView::Selection::Kind;
        const BoardView::Selection picked = from->selection();
        const auto netOf = [&](const auto& list) { return picked.index >= 0 && picked.index < static_cast<int>(list.size()) ? list[static_cast<std::size_t>(picked.index)].net : 0; };
        probeNetToSchematic(picked.kind == Kind::Track ? netOf(board.tracks) : picked.kind == Kind::Via ? netOf(board.vias) : picked.kind == Kind::Zone ? netOf(board.zones) : 0);
    }
    std::vector<int> footprints = from->selectedFootprints();
    if (footprints.empty() && from->selection().kind == BoardView::Selection::Kind::Footprint) footprints.push_back(from->selection().index);
    std::set<std::string> references;
    for (int index : footprints) {
        if (index >= 0 && index < static_cast<int>(board.footprints.size()) && !board.footprints[static_cast<std::size_t>(index)].reference.empty()) {
            references.insert(board.footprints[static_cast<std::size_t>(index)].reference);
        }
    }
    if (references.empty()) return;
    // The other picture of the board selects the same.
    for (BoardView* view : {m_view, static_cast<BoardView*>(m_view3dWindow)}) {
        if (view && view != from) view->selectFootprints(footprints);
    }
    // In the schematic: the sheet that is shown when a part is on it, else the first sheet that has one.
    const auto onSheet = [&](const core::Schematic& sheet) {
        std::vector<int> found;
        for (std::size_t i = 0; i < sheet.symbols.size(); ++i) {
            if (references.count(sheet.symbols[i].reference)) found.push_back(static_cast<int>(i));
        }
        return found;
    };
    std::vector<int> symbols = onSheet(m_schematic->sheet());
    if (symbols.empty()) {
        std::vector<int> path;
        std::function<bool(const core::Schematic&)> search = [&](const core::Schematic& sheet) {
            if (!onSheet(sheet).empty()) return true;
            for (std::size_t i = 0; i < sheet.children.size(); ++i) {
                path.push_back(static_cast<int>(i));
                if (search(sheet.children[i])) return true;
                path.pop_back();
            }
            return false;
        };
        if (!search(board.schematic)) return;
        m_schematic->openSheet(path);
        symbols = onSheet(m_schematic->sheet());
    }
    m_schematic->selectSymbols(symbols);
}

void MainWindow::attachPage(QWidget* page) {
    if (m_tabs->indexOf(page) >= 0) {
        return;
    }
    page->removeEventFilter(this);
    for (QAction* action : page->actions()) {
        if (action->objectName().startsWith(QStringLiteral("cmd:"))) page->removeAction(action);
    }
    // Back at its old place: board, schematic, library, after the start page.
    const QWidget* order[] = {m_boardPage, m_schematicPage, m_library};
    int at = m_start && m_tabs->indexOf(m_start) >= 0 ? 1 : 0;
    for (const QWidget* other : order) {
        if (other == page) break;
        at += m_tabs->indexOf(const_cast<QWidget*>(other)) >= 0 ? 1 : 0;
    }
    page->setWindowFlags(Qt::Widget);
    m_tabs->insertTab(at, page, page->property("tabTitle").toString());
    m_tabs->setCurrentWidget(page);
    updateTabs();
}

// The 3D picture of the board in a window of its own: it follows every change, and parts can be moved in it.
void MainWindow::open3dWindow() {
    if (!m_view3dWindow) {
        m_view3dWindow = new BoardView(m_session, this);
        m_view3dWindow->setWindowFlags(Qt::Window);
        m_view3dWindow->setObjectName(QStringLiteral("view3dWindow"));
        m_view3dWindow->setWindowTitle(QStringLiteral("3D — ctrlEDA"));
        m_view3dWindow->setNavigation(Settings::load());
        new View3dBar(m_view3dWindow);
        m_view3dWindow->set3d(true);
        m_view3dWindow->resize(1100, 760);
        // The commands of the main window answer to their keys here too, and work on what is selected here.
        for (QAction* action : findChildren<QAction*>()) {
            if (action->objectName().startsWith(QLatin1String("cmd:"))) m_view3dWindow->addAction(action);
        }
        connect(m_view3dWindow, &BoardView::itemActivated, this, &MainWindow::editProperties);
        connect(m_view3dWindow, &BoardView::selectionChanged, this, [this] { probeFromBoard(m_view3dWindow); });
        m_view3dWindow->installEventFilter(this);
        const QList<QScreen*> screens = QGuiApplication::screens();
        for (QScreen* candidate : screens) {
            bool taken = candidate == screen();
            for (QWidget* other : {m_boardPage, static_cast<QWidget*>(m_schematicPage), static_cast<QWidget*>(m_library)}) {
                taken = taken || (other->isWindow() && other->isVisible() && other->screen() == candidate);
            }
            if (!taken) {
                m_view3dWindow->setGeometry(candidate->availableGeometry());
                break;
            }
        }
    }
    m_view3dWindow->boardChanged();
    m_view3dWindow->show();
    m_view3dWindow->raise();
    m_view3dWindow->activateWindow();
}

// A window of the program is never larger than the screen it opens on, and never off it.
void MainWindow::keepOnScreen(QWidget* window) {
    const QScreen* screen = window->screen() ? window->screen() : QGuiApplication::primaryScreen();
    if (!screen) return;
    const QRect room = screen->availableGeometry();
    const QSize most = room.size() - QSize(16, 48);   // the frame and the title of the window
    if (window->width() > most.width() || window->height() > most.height()) {
        window->resize(window->size().boundedTo(most));
    }
    QPointer<QWidget> shown = window;
    QTimer::singleShot(0, window, [shown, room] {
        if (!shown) return;
        QRect frame = shown->frameGeometry();
        if (room.contains(frame)) return;
        const int x = std::clamp(frame.x(), room.left(), std::max(room.left(), room.right() - frame.width() + 1));
        const int y = std::clamp(frame.y(), room.top(), std::max(room.top(), room.bottom() - frame.height() + 1));
        shown->move(x, y);
    });
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    // Back from another program, or from another window of this one: the boards beside this one may be new.
    if (event->type() == QEvent::WindowActivate && (watched == this || watched == m_view3dWindow)) readNeighbours();
    if (event->type() == QEvent::Show) {
        if (auto* dialog = qobject_cast<QDialog*>(watched); dialog && dialog->isWindow()) {
            keepOnScreen(dialog);
        }
    }
    if (event->type() == QEvent::Close && (watched == m_boardPage || watched == m_schematicPage || watched == m_library)) {
        event->ignore();
        attachPage(static_cast<QWidget*>(watched));
        return true;
    }
    // Which window has the keys: the 3D window says when it gets and when it loses them.
    if (watched == m_view3dWindow && (event->type() == QEvent::WindowActivate || event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide)) {
        m_3dHasKeys = event->type() == QEvent::WindowActivate;
    }
    return QMainWindow::eventFilter(watched, event);
}

bool MainWindow::onSchematic() const { return pageActive(m_schematicPage); }

int MainWindow::pageOfActions() const {
    if (in3dWindow()) return OnBoard;
    // A page in a window of its own that is being worked in.
    if (m_schematicPage->isWindow() && m_schematicPage->isActiveWindow()) return OnSchematic;
    if (m_boardPage->isWindow() && m_boardPage->isActiveWindow()) return OnBoard;
    if (m_library->isWindow() && m_library->isActiveWindow()) return OnLibrary;
    return pageOfPanels();
}

int MainWindow::pageOfPanels() const {
    const QWidget* shown = m_tabs->currentWidget();
    return shown == m_schematicPage ? OnSchematic : shown == m_library ? OnLibrary : shown == m_boardPage ? OnBoard : OnDocument;
}

void MainWindow::showPageItems() {
    const int commands = pageOfActions(), panels = pageOfPanels();
    for (const auto& [action, pages] : m_pageActions) action->setVisible((pages & commands) != 0);
    // No two lines beside each other on the bar where the commands between them are hidden.
    if (auto* bar = findChild<QToolBar*>(QStringLiteral("mainBar"))) {
        bool line = true;
        for (QAction* action : bar->actions()) {
            if (action->isSeparator()) action->setVisible(!line), line = true;
            else if (action->isVisible()) line = false;
        }
    }
    for (const auto& [panel, pages] : m_pagePanels) panel->setVisible((pages & panels) != 0);
    showBoardStatus();
    keepProjectOnTop();
}

// The project with its documents is always at the top of the left column, as in Altium; the nets and any
// other panel of that side go under it, whatever an older layout put back.
void MainWindow::keepProjectOnTop() {
    QDockWidget* project = m_sheets ? qobject_cast<QDockWidget*>(m_sheets->parentWidget()) : nullptr;
    if (!project || project->isFloating() || dockWidgetArea(project) != Qt::LeftDockWidgetArea || !isVisible()) return;
    for (QDockWidget* panel : findChildren<QDockWidget*>()) {
        if (panel == project || panel->isHidden() || panel->isFloating() || dockWidgetArea(panel) != Qt::LeftDockWidgetArea) continue;
        const bool sameColumn = panel->geometry().left() < project->geometry().right() && project->geometry().left() < panel->geometry().right();
        if (!tabifiedDockWidgets(panel).contains(project) && (!sameColumn || panel->geometry().top() >= project->geometry().top())) continue;
        const int below = panel->height(), above = project->height();
        removeDockWidget(panel);
        splitDockWidget(project, panel, Qt::Vertical);
        panel->show();
        resizeDocks({project, panel}, {std::max(above, 120), std::max(below, 120)}, Qt::Vertical);
    }
}

// The buttons down the left side of the schematic: one for each thing that
// can be put on the sheet, then what is done with the selection.
void MainWindow::buildSchematicTools(QToolBar* bar) {
    auto* group = new QActionGroup(bar);
    const auto tool = [&](const QString& icon, const QString& text, SchematicView::Tool which) {
        QAction* action = bar->addAction(Icons::get(icon), text, this, [this, which] {
            m_schematic->setTool(which);
            m_schematic->setFocus();
        });
        action->setCheckable(true);
        action->setToolTip(text);
        action->setObjectName(QStringLiteral("cmd:Schematic tool: ") + icon);  // its keys can be changed in the settings
        group->addAction(action);
        m_schematicTools.emplace_back(static_cast<int>(which), action);
        return action;
    };
    const auto button = [&](const QString& icon, const QString& text, auto slot) {
        QAction* action = bar->addAction(Icons::get(icon), text, this, slot);
        action->setToolTip(text);
        action->setObjectName(QStringLiteral("cmd:Schematic tool: ") + icon);
        return action;
    };
    tool("pointer", tr("Select (S)"), SchematicView::Tool::Select)->setChecked(true);
    bar->addSeparator();
    QAction* part = button("sch-part", tr("Add Part (A)"), [this] { placeSymbol(); });
    QAction* power = button("sch-power", tr("Add Power Symbol (P)"), [this] { placePower(); });
    power->setShortcut(QKeySequence(Qt::Key_P));
    // Placing a part is a tool of the view too: its button shows while it lasts.
    part->setCheckable(true);
    group->addAction(part);
    m_schematicTools.emplace_back(static_cast<int>(SchematicView::Tool::Place), part);
    tool("sch-wire", tr("Wire (W)"), SchematicView::Tool::Wire);
    tool("sch-bus", tr("Bus (B)"), SchematicView::Tool::Bus)->setShortcuts({QKeySequence(Qt::Key_B), QKeySequence(Qt::SHIFT | Qt::Key_B)});
    tool("sch-busentry", tr("Bus Entry (slanted wire from a bus; R turns it)"), SchematicView::Tool::BusEntry);
    tool("sch-label", tr("Net Name (L)"), SchematicView::Tool::Label);
    tool("sch-global", tr("Global Net Name (Ctrl+L): the same net on every sheet"), SchematicView::Tool::GlobalLabel)->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_L));
    tool("sch-hier", tr("Hierarchical Net Name (H): out of this sheet to the pin of its box"), SchematicView::Tool::HierLabel)->setShortcut(QKeySequence(Qt::Key_H));
    tool("sch-noconnect", tr("Not Connected (Q)"), SchematicView::Tool::NoConnect)->setShortcut(QKeySequence(Qt::Key_Q));
    tool("sch-text", tr("Text (T)"), SchematicView::Tool::Text)->setShortcut(QKeySequence(Qt::Key_T));
    tool("sch-image", tr("Picture (PNG, JPEG; no part of the circuit)"), SchematicView::Tool::Image);
    tool("sch-table", tr("Table (no part of the circuit)"), SchematicView::Tool::Table);
    tool("sch-line", tr("Line (no part of the circuit)"), SchematicView::Tool::Line);
    tool("sch-rect", tr("Frame (no part of the circuit)"), SchematicView::Tool::Rect);
    tool("sch-circle", tr("Circle (no part of the circuit)"), SchematicView::Tool::Circle);
    tool("sch-arc", tr("Arc (no part of the circuit)"), SchematicView::Tool::Arc);
    tool("sch-polygon", tr("Polygon (no part of the circuit)"), SchematicView::Tool::Polygon);
    bar->addSeparator();
    // Sheets in sheets: a box for a new sheet, pins on its edge, and the way back up.
    tool("sch-sheet", tr("Add Sheet"), SchematicView::Tool::Sheet);
    tool("sch-sheet-pin", tr("Sheet Pin"), SchematicView::Tool::SheetPin);
    m_sheetUp = button("sch-sheet-up", tr("Up One Sheet"), [this] { m_schematic->leaveSheet(); });
    m_sheetUp->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Backspace));   // as in KiCad
    m_sheetUp->setEnabled(false);
    bar->addSeparator();
    button("rotate-360", tr("Rotate (R)"), [this] { m_schematic->rotateSelected(); });
    button("flip-vertical", tr("Mirror"), [this] { m_schematic->mirrorSelected(); });
    button("copy", tr("Copy (Ctrl+C)"), [this] { m_schematic->copySelected(); });
    button("sch-paste", tr("Paste (Ctrl+V)"), [this] { m_schematic->paste(); });
    button("trash", tr("Delete (Del)"), [this] { m_schematic->deleteSelected(); });
    bar->addSeparator();
    button("sch-frame", tr("Sheet and Frame"), [this] { editSheet(); });
    button("check", tr("Check the Schematic (F10)"), [this] { checkSchematic(); });
    button("refresh", tr("Update the Board from the Schematic (F8)"), [this] { updateBoardFromSchematic(); });
    // The keys each tool comes with, for the settings to go back to.
    for (QAction* action : bar->actions()) {
        if (action->objectName().startsWith(QStringLiteral("cmd:"))) {
            action->setProperty("defaultShortcuts", QVariant::fromValue(action->shortcuts()));
        }
    }
}

// The menu of the right button: what can be done with what was clicked. Its commands are those of the menu bar,
// with their keys, so whoever looks here learns them.
void MainWindow::workMenu(const QPoint& global) {
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("workMenu"));
    const auto put = [&](std::initializer_list<const char*> names) {
        for (const char* name : names) {
            if (!*name) menu.addSeparator();
            else if (QAction* action = findChild<QAction*>(QStringLiteral("cmd:") + QString::fromUtf8(name))) menu.addAction(action);
        }
    };
    if (onSchematic()) {
        using Kind = SchematicView::Selection::Kind;
        const SchematicView::Selection picked = m_schematic->selection();
        const core::Schematic& sheet = m_schematic->sheet();
        const auto up = [&] {
            if (m_sheetUp && m_sheetUp->isEnabled()) menu.addAction(m_sheetUp);
        };
        if (m_schematic->selected().empty()) {
            put({"Track / Wire", "Net Name", "Place Part...", "", "Paste", "Select All", ""});
            up();
            put({"Fit", "Sheet and Frame..."});
        } else {
            if (picked.kind == Kind::Sheet) {
                QAction* open = menu.addAction(Icons::get(QStringLiteral("sch-sheet")), tr("Open the Sheet"));
                connect(open, &QAction::triggered, this, [this, index = picked.index] { m_schematic->enterSheet(index); });
                menu.setDefaultAction(open);
            }
            put({"Properties..."});
            // (Of a reference or a value that was clicked: its part.)
            if ((picked.kind == Kind::Symbol || picked.kind == Kind::Reference || picked.kind == Kind::Value) && picked.index < static_cast<int>(sheet.symbols.size()) && !sheet.symbols[static_cast<std::size_t>(picked.index)].symbol.power) {
                const int part = m_session.board.findFootprint(sheet.symbols[static_cast<std::size_t>(picked.index)].reference);
                QAction* there = menu.addAction(Icons::get(QStringLiteral("brd-track")), tr("Show on the Board"));
                there->setEnabled(part >= 0);
                connect(there, &QAction::triggered, this, [this, part] {
                    showPage(m_boardPage);
                    m_view->select({BoardView::Selection::Kind::Footprint, part});
                    m_view->zoomTo(m_session.board.footprints[static_cast<std::size_t>(part)].position);
                });
            }
            if (picked.kind == Kind::Wire || picked.kind == Kind::Label) put({"Select Connection"});
            put({"", "Rotate", "Flip / Mirror", "Move Exactly...", "", "Cut", "Copy", "Paste", "Duplicate", "Delete", "", "Zoom to Selection"});
            up();
        }
    } else {
        using Kind = BoardView::Selection::Kind;
        const BoardView::Selection picked = m_view->selection();
        const bool copper = !m_view->selectedTracks().empty() || !m_view->selectedVias().empty() || picked.kind == Kind::Track || picked.kind == Kind::Via;
        const bool parts = !m_view->selectedFootprints().empty() || picked.kind == Kind::Footprint;
        if (!copper && !parts && picked.kind == Kind::None) {
            put({"Track / Wire", "Route Several Tracks at Once", "Draw a Copper Pour", "Place Part...", "", "Paste", "Select All", "", "Fit", "Flip Board View",
                 "Grid Origin Here", "Board Setup..."});
        } else {
            put({"Properties..."});
            if (picked.kind == Kind::Footprint && picked.index < static_cast<int>(m_session.board.footprints.size())) {
                core::SchFindOptions only;
                only.values = only.netNames = only.texts = false;
                only.matchCase = only.whole = true;
                const auto found = core::findInSchematic(m_session.board.schematic, m_session.board.footprints[static_cast<std::size_t>(picked.index)].reference, only);
                QAction* there = menu.addAction(Icons::get(QStringLiteral("sch-sheet")), tr("Show in the Schematic"));
                there->setEnabled(!found.empty());
                if (!found.empty()) {
                    connect(there, &QAction::triggered, this, [this, at = found.front()] {
                        showPage(m_schematicPage);
                        if (m_schematic->sheetPath() != at.sheet) m_schematic->openSheet(at.sheet);
                        m_schematic->select({SchematicView::Selection::Kind::Symbol, at.index});
                        m_schematic->showPoint(at.at);
                    });
                }
            }
            if (copper) put({"Select Connection", "Tune Length of the Selected Track...", "Straighten Tracks"});
            if (picked.kind == Kind::Cutout) put({"Make the Cutout the Outline"});
            if (picked.kind == Kind::Outline) put({"Board Shape from DXF or DWG..."});
            if (parts) put({"Fan Out Selected Part"});
            if (picked.kind == Kind::Footprint && !core::boardOf(m_session.board.footprints[static_cast<std::size_t>(picked.index)]).empty()) put({"Outline from the Selected Footprint"});
            put({"", "Rotate", "Flip / Mirror", "Move Exactly...", "Lock / Unlock", "Group", "Ungroup", "", "Cut", "Copy", "Paste", "Duplicate", "Delete", "",
                 "Zoom to Selection"});
        }
    }
    menu.exec(global);
}

// The title block, the paper and the frame of the schematic sheet.
void MainWindow::editSheet() {
    core::Schematic& schematic = m_schematic->sheet();
    FrameEditor editor(schematic.sheet, schematic.frame, QString::fromStdString(m_session.board.name), this);
    if (editor.exec() != QDialog::Accepted) {
        return;
    }
    const core::SheetInfo sheet = editor.sheet();
    const core::FrameTemplate frame = editor.frame();
    if (editor.forAllSheets()) {
        // Every sheet of the schematic gets this paper, frame and title block; each keeps its own title.
        m_session.checkpoint();
        const std::function<void(core::Schematic&)> each = [&](core::Schematic& one) {
            core::SheetInfo next = sheet;
            next.title = &one == &schematic ? sheet.title : one.sheet.title;
            next.origin = one.sheet.origin;
            const bool resized = next.paper != one.sheet.paper || next.landscape != one.sheet.landscape || next.userWidth != one.sheet.userWidth ||
                                 next.userHeight != one.sheet.userHeight;
            one.sheet = next;
            one.frame = frame;
            if (resized) io::centreSheet(one);
            for (core::Schematic& child : one.children) each(child);
        };
        each(m_session.board.schematic);
        m_session.notify();
        m_schematic->fit();
        return;
    }
    if (sheet == schematic.sheet && frame == schematic.frame) {
        return;
    }
    m_session.checkpoint();
    const bool moved = sheet.paper != schematic.sheet.paper || sheet.landscape != schematic.sheet.landscape ||
                       sheet.userWidth != schematic.sheet.userWidth || sheet.userHeight != schematic.sheet.userHeight;
    schematic.sheet = sheet;
    schematic.frame = frame;
    if (moved) {
        io::centreSheet(schematic);
    }
    m_session.notify();
    m_schematic->fit();
    if (!io::drawingFitsSheet(schematic)) {
        statusBar()->showMessage(tr("The drawing is larger than the sheet: choose a larger paper."), 15000);
    }
}

// A power symbol: ground, or a supply named by its net.
void MainWindow::placePower() {
    if (!onSchematic()) {
        return;
    }
    QStringList names = {QStringLiteral("GND"), QStringLiteral("Earth"), QStringLiteral("+3V3"), QStringLiteral("+5V"), QStringLiteral("+12V"), QStringLiteral("+24V"), QStringLiteral("VBUS"), QStringLiteral("VIN")};
    for (const core::SchSymbol& symbol : m_session.board.schematic.symbols) {
        const QString name = QString::fromStdString(symbol.value);
        if (symbol.symbol.power && !name.isEmpty() && !names.contains(name)) {
            names << name;
        }
    }
    bool ok = false;
    const QString name = QInputDialog::getItem(this, tr("Power Symbol"), tr("Net of the symbol:"), names, 0, true, &ok).trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }
    // GND: one bar; Earth: three bars; any other net: a supply.
    const bool earth = name.compare(QStringLiteral("Earth"), Qt::CaseInsensitive) == 0;
    const bool ground = earth || name == QStringLiteral("GND");
    const auto found = m_session.symbols.find(earth ? "EARTH" : ground ? "GND" : "PWR");
    if (found == m_session.symbols.end()) {
        return;
    }
    m_schematic->startPlacing(found->second, ground ? std::string() : name.toStdString());
    m_schematic->setFocus();
}

// A new sheet: a box here, and an empty page behind it.
void MainWindow::askSheet(core::Point at) {
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("addSheet"));
    dialog.setWindowTitle(tr("Add Sheet"));
    auto* form = new QFormLayout(&dialog);
    auto* nameEdit = new QLineEdit(&dialog);
    nameEdit->setObjectName(QStringLiteral("name"));
    // One drawing used more than once: the new sheet repeats a sheet that is here already.
    auto* repeats = new QComboBox(&dialog);
    repeats->setObjectName(QStringLiteral("repeats"));
    repeats->addItem(tr("A sheet of its own"), QString());
    for (const QString& other : m_schematic->sheetBoxNames()) {
        repeats->addItem(tr("The same drawing as %1").arg(other), other);
    }
    form->addRow(tr("Name of the sheet:"), nameEdit);
    form->addRow(tr("Drawing"), repeats);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const QString name = dialog.exec() == QDialog::Accepted ? nameEdit->text().trimmed() : QString();
    if (name.isEmpty()) {
        return;
    }
    if (m_schematic->addSheet(at, name.toStdString(), repeats->currentData().toString().toStdString())) {
        m_schematic->setTool(SchematicView::Tool::Select);
        statusBar()->showMessage(tr("Double-click the box to draw on the sheet %1.").arg(name), 10000);
    } else {
        QMessageBox::information(this, tr("Add Sheet"), tr("This sheet already has a sheet of that name, or the name holds a slash."));
    }
}

// A pin on the edge of a sheet box: inside the sheet, a net name with the same text is joined to it.
void MainWindow::askSheetPin(int box, core::Point at) {
    const core::Schematic& here = m_schematic->sheet();
    if (box < 0 || box >= static_cast<int>(here.boxes.size())) return;
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("sheetPin"));
    dialog.setWindowTitle(tr("Sheet Pin"));
    auto* form = new QFormLayout(&dialog);
    auto* name = new QComboBox(&dialog);
    name->setObjectName(QStringLiteral("name"));
    name->setEditable(true);
    name->setMinimumWidth(240);
    auto* shape = new QComboBox(&dialog);
    shape->setObjectName(QStringLiteral("shape"));
    shape->addItem(tr("Input"), static_cast<int>(core::LabelShape::Input));
    shape->addItem(tr("Output"), static_cast<int>(core::LabelShape::Output));
    shape->addItem(tr("Bidirectional"), static_cast<int>(core::LabelShape::Bidirectional));
    shape->addItem(tr("Tri-state"), static_cast<int>(core::LabelShape::TriState));
    shape->addItem(tr("Passive"), static_cast<int>(core::LabelShape::Passive));
    shape->setCurrentIndex(2);
    // The hierarchical names inside the sheet that have no pin yet come first, with their shape.
    std::map<QString, int> shapes;
    if (box < static_cast<int>(here.children.size())) {
        for (const core::SchLabel& label : here.children[static_cast<std::size_t>(box)].labels) {
            if (!label.hierarchical) continue;
            const QString net = QString::fromStdString(label.net);
            const auto& pins = here.boxes[static_cast<std::size_t>(box)].pins;
            if (std::any_of(pins.begin(), pins.end(), [&](const core::SheetPin& pin) { return pin.name == label.net; }) || shapes.count(net)) continue;
            shapes[net] = static_cast<int>(label.shape);
            name->addItem(net);
        }
    }
    name->setCurrentIndex(name->count() > 0 ? 0 : -1);
    const auto follow = [&] {
        const auto found = shapes.find(name->currentText().trimmed());
        if (found != shapes.end()) shape->setCurrentIndex(shape->findData(found->second));
    };
    connect(name, &QComboBox::currentTextChanged, &dialog, follow);
    follow();
    form->addRow(tr("Name of the pin:"), name);
    form->addRow(tr("Shape"), shape);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    name->setFocus();
    if (dialog.exec() != QDialog::Accepted) return;
    const QString chosen = name->currentText().trimmed();
    if (chosen.isEmpty()) return;
    if (m_schematic->addSheetPin(box, at, chosen.toStdString(), static_cast<core::LabelShape>(shape->currentData().toInt()))) {
        statusBar()->showMessage(tr("Inside the sheet, a net name %1 is joined to this pin.").arg(chosen), 10000);
    } else {
        QMessageBox::information(this, tr("Sheet Pin"), tr("The box already has a pin of that name or a pin at this place."));
    }
}

void MainWindow::askText(core::Point at) {
    bool ok = false;
    const QString text = QInputDialog::getMultiLineText(this, tr("Text"), tr("Note on the sheet:"), QString(), &ok).trimmed();
    if (ok && !text.isEmpty()) {
        m_schematic->addText(at, text.toStdString());
    }
}
bool MainWindow::onLibrary() const { return pageActive(m_library); }

void MainWindow::placeSymbol() {
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Place Part"));
    dialog.resize(760, 780);
    auto* form = new QFormLayout(&dialog);
    auto* filter = new QLineEdit(&dialog);
    filter->setPlaceholderText(tr("Search: name, value, manufacturer, parameters"));
    // The parts are listed under the categories of the library, as in the library editor.
    auto* list = new QTreeWidget(&dialog);
    list->setObjectName(QStringLiteral("partTree"));
    list->setHeaderHidden(true);
    auto* value = new QLineEdit(&dialog);
    auto* note = new QLabel(&dialog);
    auto* preview = new PartPreview(&dialog);
    form->addRow(filter);
    form->addRow(list);
    form->addRow(preview);
    form->addRow(tr("Value"), value);
    form->addRow(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    // What the installed libraries lack may be in a pack.
    bool inPacks = false;
    auto* more = buttons->addButton(tr("Search in Library Packs..."), QDialogButtonBox::ResetRole);
    more->setObjectName(QStringLiteral("searchPacks"));
    more->setAutoDefault(false);
    connect(more, &QPushButton::clicked, &dialog, [&] {
        inPacks = true;
        dialog.reject();
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(list, &QTreeWidget::itemDoubleClicked, &dialog, [&](QTreeWidgetItem* item) {
        if (item->parent()) {
            dialog.accept();
        }
    });

    const auto fill = [&] {
        std::vector<PickRow> rows;
        rows.reserve(m_session.symbols.size());
        for (const auto& [name, symbol] : m_session.symbols) {
            PickRow row{QString::fromStdString(name), QString::fromStdString(symbol.value), core::symbolCategory(symbol),
                        QString::fromStdString(name + " " + symbol.value + " " + symbol.footprint)};
            for (const auto& [key, content] : symbol.fields) row.text += ' ' + QString::fromStdString(content);
            rows.push_back(std::move(row));
        }
        fillPicker(list, note, filter->text(), rows);
    };
    connect(filter, &QLineEdit::textChanged, &dialog, fill);
    connect(list, &QTreeWidget::currentItemChanged, &dialog, [&](QTreeWidgetItem* item) {
        if (!item || !item->parent()) {
            preview->show(nullptr, nullptr);
            return;
        }
        const auto found = m_session.symbols.find(item->text(0).toStdString());
        if (found != m_session.symbols.end()) {
            // The symbol, and the footprint it names with its 3D model.
            const auto footprint = m_session.library.find(found->second.footprint);
            std::shared_ptr<const core::Mesh3> model;
            if (footprint != m_session.library.end() && !footprint->second.model && !footprint->second.modelName.empty()) {
                model = m_session.findModel(footprint->second.modelName, footprint->second.name);
            }
            preview->show(&found->second, footprint != m_session.library.end() ? &footprint->second : nullptr, model);
            const std::string named = found->second.value.empty() ? found->second.name : found->second.value;
            value->setText(QString::fromStdString(found->second.power && !core::isGroundSymbol(found->second) ? std::string("+3V3") : named));
            value->setPlaceholderText(found->second.power ? tr("Name of the net, for example +3V3") : QString());
        }
    });
    connect(&FarModels::instance(), &FarModels::arrived, &dialog, [&] {
        const QTreeWidgetItem* item = list->currentItem();
        const auto symbol = item && item->parent() ? m_session.symbols.find(item->text(0).toStdString()) : m_session.symbols.end();
        const auto footprint = symbol == m_session.symbols.end() ? m_session.library.end() : m_session.library.find(symbol->second.footprint);
        if (footprint == m_session.library.end() || footprint->second.model || footprint->second.modelName.empty()) return;
        preview->show(&symbol->second, &footprint->second, m_session.findModel(footprint->second.modelName, footprint->second.name));
    });
    fill();
    filter->installEventFilter(new ListKeys(list, &dialog));
    filter->setFocus();
    const int answer = dialog.exec();
    if (inPacks) libraryPacks(filter->text().trimmed());
    if (answer != QDialog::Accepted || !list->currentItem() || !list->currentItem()->parent()) {
        return;
    }
    const auto found = m_session.symbols.find(list->currentItem()->text(0).toStdString());
    if (found == m_session.symbols.end()) {
        return;
    }
    if (found->second.power && !core::isGroundSymbol(found->second) && value->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, tr("Place Part"), tr("A power symbol needs the name of its net as its value, for example +3V3."));
        return;
    }
    m_schematic->startPlacing(found->second, found->second.power && core::isGroundSymbol(found->second) ? std::string() : value->text().trimmed().toStdString());
    m_schematic->setFocus();
}

QStringList MainWindow::netNamesOffered() const {
    // Names already in the schematic come first: joining a net is the usual case.
    QStringList names;
    const auto offer = [&](const std::string& text) {
        const QString name = QString::fromStdString(text);
        if (!name.isEmpty() && !names.contains(name)) {
            names << name;
        }
    };
    // On a sheet inside another, the pins of its box are the names that lead out.
    const std::vector<int>& path = m_schematic->sheetPath();
    if (!path.empty()) {
        const core::Schematic* above = m_session.board.schematic.sheetAt(std::vector<int>(path.begin(), path.end() - 1));
        if (above && path.back() < static_cast<int>(above->boxes.size())) {
            for (const core::SheetPin& pin : above->boxes[static_cast<std::size_t>(path.back())].pins) {
                offer(pin.name);
            }
        }
    }
    for (const core::SchLabel& label : m_schematic->sheet().labels) {
        offer(label.net);
    }
    for (const core::SchSymbol& symbol : m_schematic->sheet().symbols) {
        if (symbol.symbol.power) {
            offer(symbol.value);
        }
    }
    return names;
}

void MainWindow::askLabel(core::Point at) {
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("netName"));
    dialog.setWindowTitle(tr("Net Name"));
    auto* form = new QFormLayout(&dialog);
    // The tool chosen says which kind it is; it can still be changed here.
    core::SchLabel label;
    label.global = m_schematic->tool() == SchematicView::Tool::GlobalLabel;
    label.hierarchical = m_schematic->tool() == SchematicView::Tool::HierLabel;
    const properties::LabelForm fields = properties::labelForm(form, &dialog, label, netNamesOffered());
    fields.name->setObjectName(QStringLiteral("name"));
    fields.name->setCurrentIndex(-1);
    // As KiCad: the name after the one placed last is offered, ready to be typed over.
    const std::string offered = core::nextName(m_lastLabel);
    if (!m_lastLabel.empty() && offered != m_lastLabel && fields.name->lineEdit()) {
        fields.name->setEditText(QString::fromStdString(offered));
        fields.name->lineEdit()->selectAll();
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    fields.name->setFocus();
    if (dialog.exec() == QDialog::Accepted) {
        fields.read(label);
        if (!label.net.empty()) {
            m_schematic->addLabel(at, label);
            m_schematic->floatLastLabel();
            m_lastLabel = label.net;
        }
    }
}

void MainWindow::editSymbol(int index) {
    properties::editSymbol(this, m_session, m_schematic->sheet(), index);
}

// The window with everything about the one thing that is selected.
// Find and replace on all sheets of the schematic. The window stays open beside the drawing; a row of
// the list shows the thing on its sheet.
void MainWindow::findInSchematic() {
    if (auto* open = findChild<QDialog*>(QStringLiteral("find"))) {
        open->raise();
        open->activateWindow();
        return;
    }
    auto* dialog = new QDialog(this);
    dialog->setObjectName(QStringLiteral("find"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Find and Replace in the Schematic"));
    dialog->resize(520, 480);
    auto* form = new QFormLayout(dialog);
    auto* what = new QLineEdit(dialog);
    what->setObjectName(QStringLiteral("what"));
    auto* with = new QLineEdit(dialog);
    with->setObjectName(QStringLiteral("with"));
    form->addRow(tr("Find"), what);
    form->addRow(tr("Replace with"), with);
    auto* where = new QHBoxLayout;
    const auto tick = [&](const char* name, const QString& label, bool on) {
        auto* box = new QCheckBox(label, dialog);
        box->setObjectName(QString::fromLatin1(name));
        box->setChecked(on);
        where->addWidget(box);
        return box;
    };
    QCheckBox* references = tick("references", tr("References"), true);
    QCheckBox* values = tick("values", tr("Values"), true);
    QCheckBox* netNames = tick("netNames", tr("Net names"), true);
    QCheckBox* texts = tick("texts", tr("Notes"), true);
    QCheckBox* fieldsToo = tick("fields", tr("Fields and footprints"), true);
    form->addRow(where);
    where = new QHBoxLayout;
    QCheckBox* matchCase = tick("matchCase", tr("Match case"), false);
    QCheckBox* whole = tick("whole", tr("Whole text only"), false);
    // As KiCad's search in the selection: what was selected when the window opened.
    QCheckBox* inSelection = tick("inSelection", tr("Only in the selection"), false);
    const std::vector<int> selectedSheet = m_schematic->sheetPath();
    std::set<std::pair<int, int>> selectedItems;  // (what it is: 0 part, 1 net name, 2 note; its index)
    for (const SchematicView::Selection& item : m_schematic->selected()) {
        if (item.kind == SchematicView::Selection::Kind::Symbol) selectedItems.insert({0, item.index});
        if (item.kind == SchematicView::Selection::Kind::Label) selectedItems.insert({1, item.index});
        if (item.kind == SchematicView::Selection::Kind::Text) selectedItems.insert({2, item.index});
    }
    inSelection->setEnabled(!selectedItems.empty());
    inSelection->setChecked(selectedItems.size() > 1);  // several selected: they are what is meant, as in KiCad
    where->addStretch(1);
    form->addRow(where);
    auto* results = new QTreeWidget(dialog);
    results->setObjectName(QStringLiteral("results"));
    results->setRootIsDecorated(false);
    results->setHeaderLabels({tr("Sheet"), tr("What"), tr("Text")});
    form->addRow(results);
    auto* count = new QLabel(dialog);
    count->setObjectName(QStringLiteral("count"));
    auto* replaceAll = new QPushButton(tr("Replace All"), dialog);
    replaceAll->setObjectName(QStringLiteral("replaceAll"));
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(count, 1);
    bottom->addWidget(replaceAll);
    form->addRow(bottom);

    const auto options = [=] {
        core::SchFindOptions chosen;
        chosen.references = references->isChecked();
        chosen.values = values->isChecked();
        chosen.netNames = netNames->isChecked();
        chosen.texts = texts->isChecked();
        chosen.fields = fieldsToo->isChecked();
        chosen.matchCase = matchCase->isChecked();
        chosen.whole = whole->isChecked();
        return chosen;
    };
    const auto search = [=, this] {
        results->clear();
        std::vector<core::SchFound> found = core::findInSchematic(m_session.board.schematic, what->text().toStdString(), options());
        if (inSelection->isChecked()) {
            const core::Schematic* shown = m_session.board.schematic.sheetAt(selectedSheet);
            std::erase_if(found, [&](const core::SchFound& item) {
                if (item.sheet != selectedSheet || !shown) return true;
                const bool part = item.kind == core::SchFound::Kind::Reference || item.kind == core::SchFound::Kind::Value || item.kind == core::SchFound::Kind::Field;
                const bool label = item.kind == core::SchFound::Kind::NetName && item.index < static_cast<int>(shown->labels.size()) &&
                                   shown->labels[static_cast<std::size_t>(item.index)].net == item.text;
                const int what = item.kind == core::SchFound::Kind::Text ? 2 : label ? 1 : part || item.kind == core::SchFound::Kind::NetName ? 0 : -1;
                return !selectedItems.count({what, item.index});
            });
        }
        for (const core::SchFound& item : found) {
            const QString sheet = QString::fromStdString(core::sheetPathName(m_session.board.schematic, item.sheet));
            auto* row = new QTreeWidgetItem(results, {sheet.isEmpty() ? tr("Top sheet") : sheet,
                                                      item.kind == core::SchFound::Kind::Reference ? tr("Reference") : item.kind == core::SchFound::Kind::Value ? tr("Value")
                                                      : item.kind == core::SchFound::Kind::NetName ? tr("Net name") : item.kind == core::SchFound::Kind::Field ? tr("Field") : tr("Note"),
                                                      QString::fromStdString(item.text)});
            QVariantList path;
            for (int step : item.sheet) path << step;
            row->setData(0, Qt::UserRole, path);
            row->setData(1, Qt::UserRole, static_cast<int>(item.kind));
            row->setData(2, Qt::UserRole, item.index);
            row->setData(0, Qt::UserRole + 1, QPointF(static_cast<double>(item.at.x), static_cast<double>(item.at.y)));
        }
        count->setText(what->text().isEmpty() ? QString() : tr("Found: %1").arg(found.size()));
        // Replacing works on the whole schematic; in the selection only finding.
        replaceAll->setEnabled(!found.empty() && !inSelection->isChecked());
    };
    connect(what, &QLineEdit::textChanged, dialog, search);
    for (QCheckBox* box : {references, values, netNames, texts, fieldsToo, matchCase, whole, inSelection}) {
        connect(box, &QCheckBox::toggled, dialog, search);
    }
    // A row is shown on its sheet: selected, in the middle of the window.
    connect(results, &QTreeWidget::currentItemChanged, dialog, [this](QTreeWidgetItem* row) {
        if (!row) return;
        std::vector<int> path;
        for (const QVariant& step : row->data(0, Qt::UserRole).toList()) path.push_back(step.toInt());
        if (!m_session.board.schematic.sheetAt(path)) return;
        showPage(m_schematic);
        m_schematic->openSheet(path);
        const auto kind = static_cast<core::SchFound::Kind>(row->data(1, Qt::UserRole).toInt());
        const core::Schematic& sheet = *m_session.board.schematic.sheetAt(path);
        const int index = row->data(2, Qt::UserRole).toInt();
        const bool label = kind == core::SchFound::Kind::NetName && index < static_cast<int>(sheet.labels.size()) &&
                           sheet.labels[static_cast<std::size_t>(index)].net == row->text(2).toStdString();
        m_schematic->select({kind == core::SchFound::Kind::Text ? SchematicView::Selection::Kind::Text
                             : label ? SchematicView::Selection::Kind::Label : SchematicView::Selection::Kind::Symbol, index});
        const QPointF at = row->data(0, Qt::UserRole + 1).toPointF();
        m_schematic->showAt({static_cast<core::Coord>(at.x()), static_cast<core::Coord>(at.y())});
    });
    connect(replaceAll, &QPushButton::clicked, dialog, [=, this] {
        m_session.checkpoint();
        std::map<std::string, std::string> renamed;
        const int changed = core::replaceInSchematic(m_session.board.schematic, what->text().toStdString(), with->text().toStdString(), options(), &renamed);
        core::renameParts(m_session.board, renamed);
        m_session.notify();
        search();
        count->setText(tr("Replaced: %1").arg(changed));
    });
    search();
    dialog->show();
}

void MainWindow::findOnBoard() {
    if (auto* open = findChild<QDialog*>(QStringLiteral("findOnBoard"))) {
        open->raise();
        open->activateWindow();
        return;
    }
    auto* dialog = new QDialog(this);
    dialog->setObjectName(QStringLiteral("findOnBoard"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Find on the Board"));
    dialog->resize(480, 420);
    auto* form = new QFormLayout(dialog);
    auto* what = new QLineEdit(dialog);
    what->setObjectName(QStringLiteral("what"));
    what->setPlaceholderText(tr("Reference, value, footprint, a field such as the part number, a net or a text"));
    what->setToolTip(tr("Vias and tracks are found by the name of their net, tracks also by a copper layer named in full (B.Cu) or by their width in millimetres (0.25); drawings by what they are (line, arc, circle, polygon) or by their layer (F.SilkS, Dwgs.User)"));
    form->addRow(tr("Find"), what);
    // The texts drawn on the board can be given another text; what the parts say comes from the schematic.
    auto* with = new QLineEdit(dialog);
    with->setObjectName(QStringLiteral("with"));
    with->setPlaceholderText(tr("in the texts drawn on the board"));
    auto* replaceAll = new QPushButton(tr("Replace All"), dialog);
    replaceAll->setObjectName(QStringLiteral("replaceAll"));
    auto* replaceRow = new QHBoxLayout;
    replaceRow->addWidget(with, 1);
    replaceRow->addWidget(replaceAll);
    form->addRow(tr("Replace with"), replaceRow);
    auto* results = new QTreeWidget(dialog);
    results->setObjectName(QStringLiteral("results"));
    results->setRootIsDecorated(false);
    results->setHeaderLabels({tr("Reference"), tr("Value"), tr("Footprint"), tr("Side")});
    form->addRow(results);
    auto* count = new QLabel(dialog);
    count->setObjectName(QStringLiteral("count"));
    form->addRow(count);
    const auto search = [=, this] {
        results->clear();
        const std::vector<int> found = core::findFootprints(m_session.board, what->text().toStdString());
        for (int index : found) {
            const core::Footprint& part = m_session.board.footprints[static_cast<std::size_t>(index)];
            auto* row = new QTreeWidgetItem(results, {QString::fromStdString(part.reference), QString::fromStdString(part.value), QString::fromStdString(part.name),
                                                      part.side == core::Side::Back ? tr("Back") : tr("Front")});
            row->setData(0, Qt::UserRole, QString::fromStdString(part.reference));
        }
        // Nets by their name and the texts written on the board come after the parts.
        const std::vector<int> nets = core::findNets(m_session.board, what->text().toStdString());
        for (int net : nets) {
            auto* row = new QTreeWidgetItem(results, {QString::fromStdString(m_session.board.nets[static_cast<std::size_t>(net)].name), tr("net"), QString(), QString()});
            row->setData(0, Qt::UserRole + 1, net);
        }
        const std::vector<int> texts = core::findBoardTexts(m_session.board, what->text().toStdString());
        for (int index : texts) {
            const core::FootprintGraphic& text = m_session.board.drawings[static_cast<std::size_t>(index)];
            auto* row = new QTreeWidgetItem(results, {QString::fromStdString(text.text).replace(QLatin1Char('\n'), QLatin1Char(' ')), tr("text"), QString(),
                                                      text.back ? tr("Back") : tr("Front")});
            row->setData(0, Qt::UserRole + 2, index + 1);
        }
        // The vias of the nets found, and the drawings that are no text: by what they are or by their layer.
        const std::vector<int> vias = core::findVias(m_session.board, what->text().toStdString());
        for (int index : vias) {
            const core::Via& via = m_session.board.vias[static_cast<std::size_t>(index)];
            auto* row = new QTreeWidgetItem(results, {QString::fromStdString(m_session.board.nets[static_cast<std::size_t>(via.net)].name), tr("via"),
                                                      QStringLiteral("%1, %2").arg(toMm(via.position.x), 0, 'f', 2).arg(toMm(via.position.y), 0, 'f', 2), QString()});
            row->setData(0, Qt::UserRole + 3, index + 1);
        }
        // The tracks of the nets found (or of a copper layer named in full), one row for each route.
        const std::vector<std::vector<int>> routes = core::tracksByRoute(m_session.board, core::findTracks(m_session.board, what->text().toStdString()));
        for (const std::vector<int>& route : routes) {
            double length = 0;
            QStringList layers;
            for (int index : route) {
                const core::Track& track = m_session.board.tracks[static_cast<std::size_t>(index)];
                length += core::trackLength(track);
                const QString layer = QString::fromStdString(m_session.board.layerName(track.layer));
                if (!layers.contains(layer)) layers << layer;
            }
            const core::Track& first = m_session.board.tracks[static_cast<std::size_t>(route.front())];
            auto* row = new QTreeWidgetItem(results, {QString::fromStdString(m_session.board.nets[static_cast<std::size_t>(first.net)].name), tr("tracks"),
                                                      tr("%1 mm, %2 pieces").arg(length / 1e6, 0, 'f', 2).arg(route.size()), layers.join(QStringLiteral(", "))});
            row->setData(0, Qt::UserRole + 4, route.front() + 1);
        }
        const std::vector<int> drawings = core::findBoardDrawings(m_session.board, what->text().toStdString());
        for (int index : drawings) {
            const core::FootprintGraphic& drawing = m_session.board.drawings[static_cast<std::size_t>(index)];
            const QString kind = drawing.kind == core::FootprintGraphic::Kind::Line ? tr("Line") : drawing.kind == core::FootprintGraphic::Kind::Arc ? tr("Arc")
                               : drawing.kind == core::FootprintGraphic::Kind::Circle ? tr("Circle") : tr("Polygon");
            auto* row = new QTreeWidgetItem(results, {kind, tr("drawing"), QString::fromStdString(core::drawLayerName(drawing.layer, drawing.back)),
                                                      drawing.back ? tr("Back") : tr("Front")});
            row->setData(0, Qt::UserRole + 2, index + 1);
        }
        const std::size_t all = found.size() + nets.size() + texts.size() + vias.size() + routes.size() + drawings.size();
        count->setText(what->text().isEmpty() ? QString() : tr("Found: %1").arg(all));
        if (all == 1) results->setCurrentItem(results->topLevelItem(0));
    };
    connect(what, &QLineEdit::textChanged, dialog, search);
    connect(replaceAll, &QPushButton::clicked, dialog, [=, this] {
        core::Board changed = m_session.board;
        const int done = core::replaceBoardTexts(changed, what->text().toStdString(), with->text().toStdString());
        if (done > 0) {
            m_session.checkpoint();
            m_session.board = std::move(changed);
            m_session.notify();
        }
        search();
        count->setText(tr("Replaced in %1 texts of the board.").arg(done));
    });
    // A row is shown on the board: selected, in the middle of the window.
    connect(results, &QTreeWidget::currentItemChanged, dialog, [this](QTreeWidgetItem* row) {
        if (!row) return;
        if (const int net = row->data(0, Qt::UserRole + 1).toInt(); net > 0) {
            // A net lights up; the window goes to its first pad.
            showPage(m_boardPage);
            m_view->setHighlightedNet(net);
            for (const core::Footprint& part : m_session.board.footprints) {
                for (const core::Pad& pad : part.pads) {
                    if (pad.net == net) {
                        m_view->zoomTo(core::padPosition(part, pad));
                        return;
                    }
                }
            }
            return;
        }
        if (const int track = row->data(0, Qt::UserRole + 4).toInt(); track > 0 && track <= static_cast<int>(m_session.board.tracks.size())) {
            // The first track of the route is selected; the window goes to its middle.
            const core::Track& first = m_session.board.tracks[static_cast<std::size_t>(track - 1)];
            showPage(m_boardPage);
            m_view->select({BoardView::Selection::Kind::Track, track - 1});
            m_view->zoomTo({(first.a.x + first.b.x) / 2, (first.a.y + first.b.y) / 2});
            return;
        }
        if (const int via = row->data(0, Qt::UserRole + 3).toInt(); via > 0 && via <= static_cast<int>(m_session.board.vias.size())) {
            showPage(m_boardPage);
            m_view->select({BoardView::Selection::Kind::Via, via - 1});
            m_view->zoomTo(m_session.board.vias[static_cast<std::size_t>(via - 1)].position);
            return;
        }
        if (const int text = row->data(0, Qt::UserRole + 2).toInt(); text > 0 && text <= static_cast<int>(m_session.board.drawings.size())) {
            const core::FootprintGraphic& drawing = m_session.board.drawings[static_cast<std::size_t>(text - 1)];
            showPage(m_boardPage);
            m_view->select({BoardView::Selection::Kind::Drawing, text - 1});
            // A polygon has no place of its own: its first corner.
            m_view->zoomTo(drawing.kind == core::FootprintGraphic::Kind::Polygon && !drawing.points.empty() ? drawing.points.front() : drawing.a);
            return;
        }
        const int index = m_session.board.findFootprint(row->data(0, Qt::UserRole).toString().toStdString());
        if (index < 0) return;
        showPage(m_boardPage);
        m_view->select({BoardView::Selection::Kind::Footprint, index});
        m_view->zoomTo(m_session.board.footprints[static_cast<std::size_t>(index)].position);
    });
    dialog->show();
    what->setFocus();
}

void MainWindow::editProperties() {
    if (onSchematic()) {
        SchematicView::Selection picked = m_schematic->selection();
        core::Schematic& sheet = m_schematic->sheet();
        // Of several things only wires have properties they share: how their lines are drawn.
        if (picked.kind == SchematicView::Selection::Kind::None) {
            for (const SchematicView::Selection& item : m_schematic->selected()) {
                if (item.kind == SchematicView::Selection::Kind::Wire) { picked = item; break; }
            }
        }
        switch (picked.kind) {
            case SchematicView::Selection::Kind::Symbol: properties::editSymbol(this, m_session, sheet, picked.index); break;
            case SchematicView::Selection::Kind::Reference:
            case SchematicView::Selection::Kind::Value: properties::editSymbol(this, m_session, sheet, picked.index, properties::Texts); break;
            case SchematicView::Selection::Kind::Label: properties::editLabel(this, m_session, sheet, picked.index, netNamesOffered()); break;
            case SchematicView::Selection::Kind::Text: properties::editText(this, m_session, sheet, picked.index); break;
            case SchematicView::Selection::Kind::Wire: {
                std::vector<int> wires;
                for (const SchematicView::Selection& item : m_schematic->selected()) if (item.kind == SchematicView::Selection::Kind::Wire) wires.push_back(item.index);
                properties::editWire(this, m_session, sheet, picked.index, wires);
                break;
            }
            case SchematicView::Selection::Kind::Drawing: properties::editSheetDrawing(this, m_session, sheet, picked.index); break;
            case SchematicView::Selection::Kind::Image: properties::editImage(this, m_session, sheet, picked.index); break;
            case SchematicView::Selection::Kind::Table: properties::editTable(this, m_session, sheet, picked.index); break;
            case SchematicView::Selection::Kind::Sheet: {
                // The box of a sheet: its name and its pins. The boxes that repeat it follow the new name
                // and lose a pin together with it.
                if (picked.index < 0 || picked.index >= static_cast<int>(sheet.boxes.size())) break;
                const core::SchSheetBox before = sheet.boxes[static_cast<std::size_t>(picked.index)];
                QDialog dialog(this);
                dialog.setObjectName(QStringLiteral("sheetBox"));
                dialog.setWindowTitle(tr("Sheet"));
                auto* layout = new QVBoxLayout(&dialog);
                auto* form = new QFormLayout;
                auto* nameEdit = new QLineEdit(QString::fromStdString(before.name), &dialog);
                nameEdit->setObjectName(QStringLiteral("name"));
                form->addRow(tr("Name of the sheet:"), nameEdit);
                layout->addLayout(form);
                layout->addWidget(new QLabel(tr("Pins of the sheet"), &dialog));
                auto* pins = new QListWidget(&dialog);
                pins->setObjectName(QStringLiteral("pins"));
                for (const core::SheetPin& pin : before.pins) pins->addItem(QString::fromStdString(pin.name));
                layout->addWidget(pins);
                auto* removePin = new QPushButton(tr("Remove the Pin"), &dialog);
                removePin->setObjectName(QStringLiteral("removePin"));
                removePin->setEnabled(false);
                layout->addWidget(removePin);
                auto* fromNames = new QPushButton(tr("Add Pins for the Hierarchical Names Inside"), &dialog);
                fromNames->setObjectName(QStringLiteral("syncPins"));
                bool synced = false;
                connect(fromNames, &QPushButton::clicked, pins, [&, pins] {
                    core::Schematic probe = sheet;
                    if (core::syncSheetPins(probe, picked.index) <= 0) {
                        QMessageBox::information(&dialog, tr("Sheet"), tr("Every hierarchical net name inside has its pin already."));
                        return;
                    }
                    synced = true;
                    pins->clear();
                    for (const core::SheetPin& pin : probe.boxes[static_cast<std::size_t>(picked.index)].pins) pins->addItem(QString::fromStdString(pin.name));
                });
                layout->addWidget(fromNames);
                auto* note = new QLabel(tr("A pin is added with the Sheet Pin tool. The wires that ended on a removed pin stay."), &dialog);
                note->setWordWrap(true);
                layout->addWidget(note);
                connect(pins, &QListWidget::currentRowChanged, removePin, [removePin](int row) { removePin->setEnabled(row >= 0); });
                connect(removePin, &QPushButton::clicked, pins, [pins] { delete pins->takeItem(pins->currentRow()); });
                auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
                layout->addWidget(buttons);
                connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
                connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
                if (dialog.exec() != QDialog::Accepted) break;
                const QString name = nameEdit->text().trimmed();
                core::Schematic tried = sheet;
                bool any = false;
                if (synced) any = core::syncSheetPins(tried, picked.index) > 0;
                const std::vector<core::SheetPin> had = tried.boxes[static_cast<std::size_t>(picked.index)].pins;
                for (const core::SheetPin& pin : had) {
                    if (pins->findItems(QString::fromStdString(pin.name), Qt::MatchExactly).isEmpty()) {
                        any = core::removeSheetPin(tried, picked.index, pin.name) || any;
                    }
                }
                if (!name.isEmpty() && name.toStdString() != before.name) {
                    if (!core::renameSheetBox(tried, picked.index, name.toStdString())) {
                        statusBar()->showMessage(tr("This sheet already has a sheet of that name."), 6000);
                        break;
                    }
                    any = true;
                }
                if (!any) break;
                m_session.checkpoint();
                sheet = tried;
                m_session.notify();
                break;
            }
            default: statusBar()->showMessage(tr("Select one thing to see its properties."), 4000); break;
        }
        return;
    }
    if (onLibrary()) {
        return;
    }
    const BoardView::Selection picked = activeView()->selection();
    switch (picked.kind) {
        case BoardView::Selection::Kind::Footprint: properties::editFootprint(this, m_session, picked.index); break;
        case BoardView::Selection::Kind::Track: properties::editTrack(this, m_session, picked.index); break;
        case BoardView::Selection::Kind::Via: properties::editVia(this, m_session, picked.index); break;
        case BoardView::Selection::Kind::Keepout: properties::editKeepout(this, m_session, picked.index); break;
        case BoardView::Selection::Kind::Part:
            if (!properties::editEnclosure(this, m_session, picked.index)) statusBar()->showMessage(tr("Only an enclosure has properties of its own; the rest is in the panel on the right."), 6000);
            break;
        case BoardView::Selection::Kind::RuleArea: properties::editRuleArea(this, m_session, picked.index); break;
        case BoardView::Selection::Kind::Zone: properties::editZone(this, m_session, picked.index); break;
        case BoardView::Selection::Kind::Drawing: editBoardDrawing(picked.index); break;
        case BoardView::Selection::Kind::Outline: editOutline(-1); break;
        case BoardView::Selection::Kind::Cutout: editOutline(picked.index); break;
        default: statusBar()->showMessage(tr("Select one thing to see its properties."), 4000); break;
    }
}

void MainWindow::checkSchematic() {
    m_schematicChecked = true;  // from now on the marks follow every edit, until the board is checked
    checkSchematicQuietly();
    const int nets = static_cast<int>(core::findSchematicNets(m_session.board.schematic).nets.size());
    statusBar()->showMessage(m_schematicProblems.empty() ? tr("The schematic has no problems: %1 nets.").arg(nets)
                                                         : tr("Problems found: %1").arg(m_schematicProblems.size()), 10000);
}

void MainWindow::checkSchematicQuietly() {
    core::SchConnectivity result = core::findSchematicNets(m_session.board.schematic);
    for (core::SchProblem& problem : core::offGridPins(m_session.board.schematic)) result.problems.push_back(std::move(problem));
    QStringList lines;
    for (const core::SchProblem& problem : result.problems) {
        // With the sheet it is on, when that is not the top one.
        lines << (problem.sheet.empty() ? QString() : QStringLiteral("[%1] ").arg(QString::fromStdString(problem.sheet))) +
                     findings::inLanguage(problem.message);
    }
    const QSignalBlocker quiet(m_problems);  // filling the list is not a choice of a row
    showProblems(lines, {});
    m_schematicProblems = result.problems;
    m_schematic->setProblems(result.problems);
}

// ---- 3D: enclosure, models, dimensions, collisions -------------------------------

namespace {

std::string freeName(const core::Board& board, const QString& wanted) {
    QString base = wanted.trimmed().isEmpty() ? QStringLiteral("part") : wanted.trimmed();
    QString name = base;
    for (int n = 2; name == QStringLiteral("board") || board.findPart(name.toStdString()) >= 0 ||
                    board.findFootprint(name.toStdString()) >= 0; ++n) {
        name = base + QString::number(n);
    }
    return name.toStdString();
}

}  // namespace

void MainWindow::libraryPacks(const QString& wanted) {
    const QString folder = QFileInfo(LibraryEditor::ownLibraryPath()).absolutePath();
    QDir().mkpath(folder);
    m_packNews->hide();
    LibraryPacksDialog dialog(folder, this, wanted);
    dialog.exec();
    if (dialog.changed()) readLibraries();
}

// The installed packs against the lists of their sources, quietly and once a day.
void MainWindow::lookForPackUpdates(bool now) {
    const QString folder = QFileInfo(LibraryEditor::ownLibraryPath()).absolutePath();
    QSettings settings;
    const QString key = QStringLiteral("libraries/lastLook"), today = QDate::currentDate().toString(Qt::ISODate);
    if (!packs::lookForUpdates() || !packs::anyInstalled(folder) || (!now && settings.value(key).toString() == today)) return;
    auto* lists = new PackLists(this);
    connect(lists, &PackLists::ready, this, [this, lists, folder, key, today] {
        lists->deleteLater();
        if (lists->packs().empty()) return;   // no net: asked again at the next start
        QSettings().setValue(key, today);
        const auto news = std::count_if(lists->packs().begin(), lists->packs().end(), [&](const packs::Pack& pack) { return packs::hasUpdate(folder, pack); });
        if (news == 0) return;
        m_packNews->setText(QStringLiteral("<a href=\"packs\">%1</a>").arg(tr("Library packs with a new version: %1").arg(news)));
        m_packNews->show();
    });
    lists->read(false);
}

void MainWindow::insertEnclosure() {
    core::Board& board = m_session.board;
    enclosures::Choice choice;
    if (!enclosures::choose(this, m_session, board.outline.size() >= 3, choice)) {
        return;
    }
    if (choice.own) {
        m_session.checkpoint();
        board.parts.push_back(core::makeEnclosure(board, freeName(board, tr("enclosure")), fromMm(choice.gap), fromMm(choice.wall),
                                                  fromMm(choice.height), fromMm(choice.standoff)));
        board.parts.back().lid = choice.lid;
        m_session.notify();
        m_view->set3d(true);
        m_view->select({BoardView::Selection::Kind::Part, static_cast<int>(board.parts.size()) - 1});
        return;
    }
    const auto found = m_session.library.find(choice.footprint);
    if (found == m_session.library.end()) return;
    m_session.checkpoint();
    // Another enclosure takes the place of the one the board was in, and its name.
    core::Footprint box = found->second;
    const core::OutlineSize size = core::outlineSize(board.outline);
    box.position = {(size.low.x + size.high.x) / 2, (size.low.y + size.high.y) / 2};
    if (const int old = core::enclosureFootprint(board); old >= 0) {
        box.reference = board.footprints[static_cast<std::size_t>(old)].reference;
        board.footprints.erase(board.footprints.begin() + old);
    } else {
        box.reference = core::freeReference(board, "MP");
    }
    board.footprints.push_back(box);
    const int index = static_cast<int>(board.footprints.size()) - 1;
    std::string trouble;
    if (!box.places.empty()) (void)core::takePlace(board, index, choice.place, &trouble);
    else m_session.takeEdges();
    const core::FittingsReport fittings = m_session.putFittings(board);
    m_session.resolveModels();
    m_session.notify();
    m_view->set3d(true);
    m_view->fit();
    if (!trouble.empty()) statusBar()->showMessage(findings::inLanguage(trouble), 12000);
    else if (!fittings.missing.empty()) statusBar()->showMessage(enclosures::missingFittings(fittings), 12000);
    else if (!fittings.added.empty()) statusBar()->showMessage(tr("%1 connectors came with the enclosure, to the board and to the schematic.").arg(fittings.added.size()), 12000);
    else if (box.places.size() > 1) statusBar()->showMessage(tr("This enclosure takes more boards: 3D > Boards in the Enclosure."), 12000);
}

void MainWindow::keepEnclosure() {
    const int index = core::enclosureFootprint(m_session.board);
    if (index < 0) {
        QMessageBox::information(this, tr("Save the Enclosure with Its Connectors"), tr("The board is in no enclosure of the library. Insert one first (3D > Insert Enclosure)."));
        return;
    }
    std::vector<int> selected = m_view->selectedFootprints();
    std::erase(selected, index);
    if (!enclosures::keep(this, m_session, index, selected)) return;
    m_session.notify();
    statusBar()->showMessage(tr("The enclosure is in your library. It is offered in 3D > Insert Enclosure."), 12000);
}

void MainWindow::enclosureBoards() {
    const int index = core::enclosureFootprint(m_session.board);
    if (index < 0 || m_session.board.footprints[static_cast<std::size_t>(index)].places.size() < 2) {
        QMessageBox::information(this, tr("Boards in the Enclosure"),
                                 index < 0 ? tr("The board is in no enclosure of the library. Insert one first (3D > Insert Enclosure).")
                                           : tr("This enclosure has a place for one board only."));
        return;
    }
    // The others are named from the folder of this one, so it must have one.
    if (m_path.isEmpty() && !save()) return;
    enclosures::editBoards(this, m_session, index, m_path, [this](const QString& path) { openInPlace(path); });
}

void MainWindow::readNeighbours() {
    const auto pictures = [this] {
        std::vector<const core::Mesh3*> all;
        for (const core::Footprint& footprint : m_session.board.footprints) {
            for (const core::EnclosureNeighbour& other : footprint.neighbours) all.push_back(other.mesh.get());
        }
        return all;
    };
    const auto before = pictures();
    if (before.empty() || m_path.isEmpty()) return;
    const std::vector<std::string> missing = io::readNeighbours(m_session.board, QFileInfo(m_path).absolutePath().toStdString());
    if (!missing.empty()) statusBar()->showMessage(tr("Boards of the enclosure that cannot be read: %1").arg(QString::fromStdString(missing.front())), 8000);
    if (pictures() == before) return;
    m_view->boardChanged();
    if (m_view3dWindow && m_view3dWindow->isVisible()) m_view3dWindow->boardChanged();
}

void MainWindow::insertStl() {
    const QString path = QFileDialog::getOpenFileName(this, tr("Insert Model"), startFolder(), tr("3D models (*.step *.stp *.stl)"));
    if (path.isEmpty()) {
        return;
    }
    if (!path.endsWith(QStringLiteral(".stl"), Qt::CaseInsensitive)) {
        // A STEP file: millimetres and colours are in the file.
        core::Board& target = m_session.board;
        core::MechPart solid;
        solid.kind = core::MechPart::Kind::Mesh;
        try {
            QApplication::setOverrideCursor(Qt::WaitCursor);
            const std::shared_ptr<const core::Mesh3> model = step::readStep(path.toStdString());
            QApplication::restoreOverrideCursor();
            solid.mesh = std::make_shared<std::vector<float>>(model->vertices);
            solid.meshColours = std::make_shared<std::vector<std::uint32_t>>(model->colours);
        } catch (const std::exception& error) {
            QApplication::restoreOverrideCursor();
            QMessageBox::warning(this, tr("Insert Model"), findings::inLanguage(error.what()));
            return;
        }
        solid.name = freeName(target, QFileInfo(path).completeBaseName());
        m_session.checkpoint();
        target.parts.push_back(solid);
        m_session.notify();
        m_view->set3d(true);
        m_view->select({BoardView::Selection::Kind::Part, static_cast<int>(target.parts.size()) - 1});
        return;
    }
    // An STL file does not say what its numbers mean.
    const QStringList units = {tr("millimetres"), tr("inches"), tr("metres")};
    bool ok = false;
    const QString unit = QInputDialog::getItem(this, tr("Insert STL Model"), tr("The numbers in the file are"), units, 0, false, &ok);
    if (!ok) {
        return;
    }
    const double scale = unit == units[1] ? 25.4 : unit == units[2] ? 1000.0 : 1.0;
    core::Board& board = m_session.board;
    core::MechPart part;
    part.kind = core::MechPart::Kind::Mesh;
    try {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            throw std::runtime_error(tr("Cannot open %1").arg(path).toStdString());
        }
        part.mesh = std::make_shared<std::vector<float>>(io::readStl(file.readAll().toStdString(), scale));
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Insert STL Model"), findings::inLanguage(error.what()));
        return;
    }
    part.name = freeName(board, QFileInfo(path).completeBaseName());
    part.opacity = 0.6;
    m_session.checkpoint();
    board.parts.push_back(part);
    m_session.notify();
    m_view->set3d(true);
    m_view->select({BoardView::Selection::Kind::Part, static_cast<int>(board.parts.size()) - 1});
    statusBar()->showMessage(tr("%1: %2 triangles. Move it with the mouse or in Properties.")
                                 .arg(QString::fromStdString(part.name)).arg(part.mesh->size() / 9), 10000);
}

void MainWindow::pickModel() {
    const BoardView::Selection selection = m_view->selection();
    if (selection.kind != BoardView::Selection::Kind::Footprint) {
        return;
    }
    const QString path = QFileDialog::getOpenFileName(this, tr("3D Model"), startFolder(), tr("STEP models (*.step *.stp)"));
    if (path.isEmpty()) {
        return;
    }
    std::shared_ptr<const core::Mesh3> model;
    try {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        model = step::readStep(path.toStdString());
        QApplication::restoreOverrideCursor();
    } catch (const std::exception& error) {
        QApplication::restoreOverrideCursor();
        QMessageBox::warning(this, tr("3D Model"), findings::inLanguage(error.what()));
        return;
    }
    m_session.checkpoint();
    m_session.board.footprints[selection.index].model = model;
    m_session.board.footprints[selection.index].modelName.clear();
    m_session.board.footprints[selection.index].modelPlacement = {};
    m_session.notify();
}

void MainWindow::addDimension() {
    core::Board& board = m_session.board;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Dimension"));
    auto* form = new QFormLayout(&dialog);
    const auto things = [&](QComboBox* box) {
        box->addItem(tr("Board"), QStringLiteral("board"));
        for (const core::Footprint& footprint : board.footprints) {
            box->addItem(QString::fromStdString(footprint.reference), QStringLiteral("footprint"));
        }
        for (const core::MechPart& part : board.parts) {
            box->addItem(QString::fromStdString(part.name), QStringLiteral("part"));
        }
        // The pads last, each as reference.pad: a dimension to the copper or the hole of a pad.
        for (const core::Footprint& footprint : board.footprints) {
            for (const core::Pad& pad : footprint.pads) {
                if (!pad.name.empty()) box->addItem(QString::fromStdString(footprint.reference + "." + pad.name), QStringLiteral("pad"));
            }
        }
    };
    const auto edges = [&](QComboBox* box) {
        box->addItem(tr("Centre"), QStringLiteral("centre"));
        box->addItem(tr("Low side (left, bottom)"), QStringLiteral("min"));
        box->addItem(tr("High side (right, top)"), QStringLiteral("max"));
        box->addItem(tr("Inside of the low wall"), QStringLiteral("inner_min"));
        box->addItem(tr("Inside of the high wall"), QStringLiteral("inner_max"));
        box->addItem(tr("Low edge of the hole of a pad"), QStringLiteral("hole_min"));
        box->addItem(tr("High edge of the hole of a pad"), QStringLiteral("hole_max"));
    };
    auto* from = new QComboBox(&dialog);
    auto* fromEdge = new QComboBox(&dialog);
    auto* to = new QComboBox(&dialog);
    auto* toEdge = new QComboBox(&dialog);
    things(from), things(to), edges(fromEdge), edges(toEdge);
    from->setObjectName(QStringLiteral("from"));
    to->setObjectName(QStringLiteral("to"));
    fromEdge->setObjectName(QStringLiteral("fromEdge"));
    toEdge->setObjectName(QStringLiteral("toEdge"));
    fromEdge->setCurrentIndex(1);
    // The selected thing is the one to be placed.
    const BoardView::Selection selection = m_view->selection();
    if (selection.kind == BoardView::Selection::Kind::Footprint) {
        to->setCurrentIndex(1 + selection.index);
    } else if (selection.kind == BoardView::Selection::Kind::Part) {
        to->setCurrentIndex(1 + static_cast<int>(board.footprints.size()) + selection.index);
    } else if (to->count() > 1) {
        to->setCurrentIndex(1);
    }
    auto* axis = new QComboBox(&dialog);
    axis->addItems({QStringLiteral("X"), QStringLiteral("Y"), tr("Z (height)")});
    auto* fixed = new QCheckBox(tr("Set the distance now"), &dialog);
    auto* value = lengthBox(0, -10000, 10000);
    value->setEnabled(false);
    connect(fixed, &QCheckBox::toggled, value, &QWidget::setEnabled);
    form->addRow(tr("From"), from);
    form->addRow(QString(), fromEdge);
    form->addRow(tr("To"), to);
    form->addRow(QString(), toEdge);
    form->addRow(tr("Along"), axis);
    form->addRow(fixed, value);
    form->addRow(new QLabel(tr("A dimension always shows the real distance. Giving it a value moves\n"
                               "the thing at its To end; the board itself never moves."), &dialog));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const auto anchor = [&](QComboBox* thing, QComboBox* edge) {
        core::DimAnchor result;
        const QString kind = thing->currentData().toString();
        result.kind = kind == QStringLiteral("footprint") ? core::DimAnchor::Kind::Footprint
                      : kind == QStringLiteral("part")    ? core::DimAnchor::Kind::Part
                      : kind == QStringLiteral("pad")     ? core::DimAnchor::Kind::Pad
                                                          : core::DimAnchor::Kind::Board;
        if (result.kind != core::DimAnchor::Kind::Board) {
            result.name = thing->currentText().toStdString();
        }
        result.edge = edge->currentData().toString().toStdString();
        return result;
    };
    core::Dimension dimension;
    dimension.from = anchor(from, fromEdge);
    dimension.to = anchor(to, toEdge);
    dimension.axis = "xyz"[axis->currentIndex()];
    for (int n = 1;; ++n) {
        dimension.name = "D" + std::to_string(n);
        if (board.findDimension(dimension.name) < 0) {
            break;
        }
    }
    const core::Board before = board;
    try {
        if (fixed->isChecked()) {
            core::setDimension(board, dimension, value->value());
        }
        core::measure(board, dimension);
    } catch (const std::exception& error) {
        board = before;
        QMessageBox::warning(this, tr("Dimension"), findings::inLanguage(error.what()));
        return;
    }
    board.dimensions.push_back(dimension);
    m_session.undoStack.push_back(before);
    m_session.redoStack.clear();
    if (!board.zones.empty()) {
        core::fillZones(board);
    }
    m_session.notify();
    m_view->set3d(true);
    m_view->select({BoardView::Selection::Kind::Dimension, static_cast<int>(board.dimensions.size()) - 1});
}

void MainWindow::editDimension(int index) {
    const core::Board& board = m_session.board;
    if (index < 0 || index >= static_cast<int>(board.dimensions.size())) {
        return;
    }
    double now = 0;
    try {
        now = core::measure(board, board.dimensions[index]);
    } catch (const std::exception&) {
        return;
    }
    bool ok = false;
    const double wanted = QInputDialog::getDouble(this, tr("Dimension"),
                                                  tr("%1, distance in mm:").arg(QString::fromStdString(board.dimensions[index].name)),
                                                  now, -10000, 10000, 3, &ok);
    if (!ok || wanted == now) {
        return;
    }
    QString error;
    if (!m_view->setDimensionValue(index, wanted, &error)) {
        QMessageBox::warning(this, tr("Dimension"), error);
    }
}

void MainWindow::checkCollisions() {
    QStringList lines;
    std::vector<core::Point> places;
    for (const core::Collision& collision : core::findCollisions(m_session.board)) {
        const QString first = collision.first == "board" ? tr("The board") : QString::fromStdString(collision.first);
        const QString second = collision.second == "board" ? tr("the board") : QString::fromStdString(collision.second);
        lines << tr("%1 runs into %2").arg(first, second);
        places.push_back({fromMm(collision.at.x), fromMm(collision.at.y)});
    }
    showProblems(lines, places);
    statusBar()->showMessage(lines.isEmpty() ? tr("Nothing collides.") : tr("Collisions found: %1").arg(lines.size()), 10000);
}

void MainWindow::editThickness() {
    if (!m_session.board.stackup.empty()) {
        // With a build of its own the board is as thick as its layers together.
        QMessageBox::information(this, tr("Board Thickness"),
                                 tr("This board has a build of its own, and its thickness is the sum of its layers: %1 mm.\n"
                                    "Change the layers in Board Setup, on the page Layers.").arg(QString::number(toMm(m_session.board.thickness), 'g', 9)));
        return;
    }
    bool ok = false;
    const double mm = QInputDialog::getDouble(this, tr("Board Thickness"), tr("Thickness in mm:"),
                                              toMm(m_session.board.thickness), 0.1, 10, 2, &ok);
    if (ok && fromMm(mm) != m_session.board.thickness) {
        m_session.checkpoint();
        m_session.board.thickness = fromMm(mm);
        m_session.notify();
    }
}

void MainWindow::about() {
    QMessageBox::about(this, tr("About ctrlEDA"),
                       tr("ctrlEDA %1\n\nFree, open-source printed circuit board design with an autorouter and an MCP "
                          "server for AI agents.\n\nLicence: GPL-3.0").arg(QStringLiteral(CTRLEDA_VERSION)) + QStringLiteral("\n\n") +
                           tr("Made with Qt (LGPL-3.0), Open CASCADE (LGPL-2.1), Clipper2, nlohmann/json and stb_truetype. Their licences are in the folder \"licenses\" of the program."));
}
