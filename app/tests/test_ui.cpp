#include <clocale>
// Tests of the window. They move the mouse and press keys the way a person
// does and then look at the board.

#include <cmath>

#include <QFrame>
#include <QRadioButton>
#include <QScrollBar>
#include <QAbstractButton>
#include <QGraphicsView>
#include <QPdfWriter>
#include <QTextBrowser>
#include <QHBoxLayout>
#include <QPlainTextEdit>
#include <QClipboard>
#include <QMimeData>
#include <QSignalSpy>
#include <limits>
#include <QInputDialog>
#include <QTableWidgetItem>
#include <QTimer>
#include <QFileInfo>
#include <QPrinter>
#include <QPushButton>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>
#include <QKeySequenceEdit>
#include <QListWidget>
#include <QSpinBox>
#include <QMouseEvent>
#include "SettingsDialog.h"
#include "SimulationWindow.h"
#include <QMenu>
#include <QDialog>
#include <QCheckBox>
#include <functional>
#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QDoubleSpinBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDialogButtonBox>
#include <QTcpServer>
#include <QTcpSocket>
#include <QDirIterator>
#include <QStandardItemModel>
#include <QScopeGuard>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QHostAddress>
#include <QElapsedTimer>
#include <QPlainTextEdit>
#include <QLabel>
#include <QTabBar>
#include <QTabWidget>

#include "LengthBox.h"
#include <QTableWidget>
#include <QTcpSocket>
#include <QToolBar>
#include <QTreeWidget>
#include <QDockWidget>
#include <QFile>
#include <QCryptographicHash>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QMessageBox>
#include <QSysInfo>
#include "Recovery.h"
#include <QtTest>
#include <QToolButton>
#include <QProgressBar>
#include <QProgressDialog>

#include "Appearance.h"
#include "Application.h"
#include "ctrleda/io/KicadImport.h"
#include "ctrleda/core/Length.h"
#include "BoardSetup.h"
#include "BoardView.h"
#include "View3dBar.h"
#include "PowerWindow.h"
#include "LogoDialog.h"
#include "ctrleda/core/BoardShape.h"
#include "DrawingList.h"
#include "Findings.h"
#include "FrameEditor.h"
#include "ctrleda/io/Outputs.h"
#include "ctrleda/io/GerberView.h"
#include "LibraryEditor.h"
#include "BomCost.h"
#include "CadImport.h"
#include "Paper.h"
#include "MainWindow.h"
#include "Git.h"
#include "IconChoice.h"
#include "Translator.h"
#include "DocumentPage.h"
#include "GerberViewer.h"
#include "FarModels.h"
#include "LibraryPacks.h"
#include "ctrleda/io/ModelFile.h"
#include "Plugins.h"
#include "View3dGl.h"
#include "ctrleda/io/Fabrication.h"
#include "PartPreview.h"
#include "McpHttpServer.h"
#include "Properties.h"
#include "SchematicView.h"
#include "ctrleda/drc/Drc.h"
#include "ctrleda/core/SchEdit.h"
#include "Settings.h"
#include "Theme.h"
#include "Icons.h"
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QUrl>
#include <QFontMetricsF>
#include <QMenuBar>
#include <QScreen>
#include <QScrollArea>
#include "ctrleda/core/Copper.h"
#include "ctrleda/core/Model3d.h"
#include "ctrleda/io/BoardFile.h"
#include "ctrleda/mcp/Session.h"
#include "AgentDialog.h"
#include "McpHttpServer.h"

using namespace ctrleda::core;

namespace {

// With CTRLEDA_SAVE_PICTURES set, the picture of a window goes to that folder: to look at it.
void picture(QWidget* widget, const char* name) {
    if (widget && qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) {
        widget->grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QLatin1Char('/') + QLatin1String(name));
    }
}

Footprint chip(const std::string& reference, double x, double y) {
    Footprint footprint;
    footprint.reference = reference;
    footprint.name = "R_0603";
    footprint.position = {fromMm(x), fromMm(y)};
    for (int i = 0; i < 2; ++i) {
        Pad pad;
        pad.name = std::to_string(i + 1);
        pad.offset = {fromMm(i == 0 ? -0.8 : 0.8), 0};
        pad.width = fromMm(0.8);
        pad.height = fromMm(0.9);
        footprint.pads.push_back(pad);
    }
    // Its 3D model: a block over the pads, 0.45 mm tall.
    Mesh3 mesh;
    mesh.source = "chip.step";
    const float c[8][3] = {{-1.2f, -0.45f, 0}, {1.2f, -0.45f, 0}, {1.2f, 0.45f, 0}, {-1.2f, 0.45f, 0},
                           {-1.2f, -0.45f, 0.45f}, {1.2f, -0.45f, 0.45f}, {1.2f, 0.45f, 0.45f}, {-1.2f, 0.45f, 0.45f}};
    const int faces[12][3] = {{0, 1, 2}, {0, 2, 3}, {4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4},
                              {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}};
    for (const auto& face : faces) {
        for (int corner : face) {
            mesh.vertices.insert(mesh.vertices.end(), {c[corner][0], c[corner][1], c[corner][2]});
        }
    }
    footprint.model = finishMesh(std::move(mesh));
    return footprint;
}

// Two resistors on a 30 x 20 mm board, R1 pad 2 and R2 pad 1 on net A.
Board sample() {
    Board board;
    board.name = "sample";
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {chip("R1", 8, 10), chip("R2", 22, 10)};
    const int net = board.addNet("A");
    board.footprints[0].pads[1].net = net;
    board.footprints[1].pads[0].net = net;
    return board;
}

QPoint at(const BoardView& view, double xMm, double yMm) { return view.toScreen({fromMm(xMm), fromMm(yMm)}).toPoint(); }


}  // namespace

// The application as it runs, its errors written down in place of a window that would wait for a click.
class TestApplication : public Application {
public:
    using Application::Application;
    static inline QStringList errors;

protected:
    void report(const QString& what) override { errors << what; }
};

class UiTest : public QObject {
    Q_OBJECT

private slots:
    void cleanup() { QCOMPARE(TestApplication::errors, QStringList()); }

    void aPartIsSelectedMovedTurnedAndFlipped() {
        ctrleda::mcp::Session session;
        session.board = sample();
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));

        // The view shows the whole board: its corners are inside the widget.
        QVERIFY(view.rect().contains(at(view, 0, 0)));
        QVERIFY(view.rect().contains(at(view, 30, 20)));

        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 10));
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::Footprint);
        QCOMPARE(view.selection().index, 0);

        // Drag R1 five millimetres to the right and three up.
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 10));
        QTest::mouseMove(&view, at(view, 10, 11));
        QTest::mouseMove(&view, at(view, 13, 13));
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at(view, 13, 13));
        const Point moved = session.board.footprints[0].position;
        QVERIFY(std::abs(toMm(moved.x) - 13) < 0.1);
        QVERIFY(std::abs(toMm(moved.y) - 13) < 0.1);
        QCOMPARE(moved.x % 50'000, 0);  // on the 0.05 mm grid
        QCOMPARE(session.undoStack.size(), std::size_t(1));  // one step for the whole drag

        view.rotateSelected();
        QCOMPARE(session.board.footprints[0].rotation, 90.0);
        view.flipSelected();
        QCOMPARE(session.board.footprints[0].side, Side::Back);

        // Undo takes the steps back one by one.
        QVERIFY(session.undo());
        QVERIFY(session.undo());
        QVERIFY(session.undo());
        QCOMPARE(session.board.footprints[0].position, (Point{fromMm(8), fromMm(10)}));
        QCOMPARE(session.board.footprints[0].side, Side::Front);

        // A click on nothing clears the selection; Delete removes what is selected.
        view.boardChanged();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 15, 3));
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::None);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 22, 10));
        view.deleteSelected();
        QCOMPARE(session.board.footprints.size(), std::size_t(1));
    }

    void severalPartsAreSelectedMovedLinedUpAndLocked() {
        ctrleda::mcp::Session session;
        session.board = sample();
        session.board.footprints[1].position.y = fromMm(14);
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));

        // A frame drawn over empty board selects every footprint it touches.
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, at(view, 3, 18));
        QTest::mouseMove(&view, at(view, 15, 12));
        QTest::mouseMove(&view, at(view, 27, 6));
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at(view, 27, 6));
        QCOMPARE(view.selectedFootprints().size(), std::size_t(2));

        // Shift takes one out and puts it back.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::ShiftModifier, at(view, 22, 14));
        QCOMPARE(view.selectedFootprints(), std::vector<int>{0});
        QTest::mouseClick(&view, Qt::LeftButton, Qt::ShiftModifier, at(view, 22, 14));
        QCOMPARE(view.selectedFootprints().size(), std::size_t(2));

        // Lined up by their middles: R1 comes to the row of R2, which was clicked last.
        view.alignSelected(ctrleda::core::Align::CentreY);
        QCOMPARE(session.board.footprints[0].position.y, fromMm(14));

        // Dragging one of them moves both, in one step of undo.
        const std::size_t steps = session.undoStack.size();
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 14));
        QTest::mouseMove(&view, at(view, 9, 13));
        QTest::mouseMove(&view, at(view, 10, 10));
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at(view, 10, 10));
        QVERIFY(std::abs(toMm(session.board.footprints[0].position.x) - 10) < 0.1);
        QVERIFY(std::abs(toMm(session.board.footprints[1].position.x) - 24) < 0.1);
        QVERIFY(std::abs(toMm(session.board.footprints[1].position.y) - 10) < 0.1);
        QCOMPARE(session.undoStack.size(), steps + 1);

        // A locked footprint is not turned or deleted.
        view.selectFootprints({1});
        view.toggleLockSelected();
        QVERIFY(session.board.footprints[1].locked);
        view.selectFootprints({0, 1});
        view.rotateSelected();
        QCOMPARE(session.board.footprints[0].rotation, 90.0);
        QCOMPARE(session.board.footprints[1].rotation, 0.0);
        view.deleteSelected();
        QCOMPARE(session.board.footprints.size(), std::size_t(1));
        QCOMPARE(session.board.footprints[0].reference, std::string("R2"));

        // An array repeats it.
        view.selectFootprints({0});
        view.arraySelected(3, 1, -3.0, 0.0);
        QCOMPARE(session.board.footprints.size(), std::size_t(3));
        QCOMPARE(view.selectedFootprints().size(), std::size_t(3));
    }

    void textsAndDrawingsOfTheBoardAreAddedMovedAndEdited() {
        MainWindow window;
        window.session().board = sample();
        window.session().notify();
        window.resize(1300, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        Board& board = window.session().board;
        QAction* action = window.findChild<QAction*>("cmd:Add Text or Drawing...");
        QVERIFY(action);
        // A line from (12, 3) to (18, 3) on a user layer.
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("boardDrawing");
            QVERIFY(dialog);
            dialog->findChild<QComboBox*>("kind")->setCurrentIndex(1);
            auto* layer = dialog->findChild<QComboBox*>("layer");
            layer->setCurrentIndex(layer->findText("Dwgs.User"));
            dialog->findChild<QDoubleSpinBox*>("x1")->setValue(12);
            dialog->findChild<QDoubleSpinBox*>("y1")->setValue(3);
            dialog->findChild<QDoubleSpinBox*>("x2")->setValue(18);
            dialog->findChild<QDoubleSpinBox*>("y2")->setValue(3);
            dialog->accept();
        });
        action->trigger();
        window.findChild<BoardView*>()->drawTo({fromMm(5), fromMm(5)});   // the place is clicked first
        QCOMPARE(board.drawings.size(), std::size_t{1});
        QCOMPARE(board.drawings[0].kind, FootprintGraphic::Kind::Line);
        QCOMPARE(board.drawings[0].layer, DrawLayer::Drawings);
        // A text that stands on its place and ends there; opened again, the window shows what it has.
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("boardDrawing");
            QVERIFY(dialog);
            dialog->findChild<QComboBox*>("kind")->setCurrentIndex(0);
            dialog->findChild<QLineEdit*>("text")->setText("REV A");
            QCOMPARE(dialog->findChild<IconChoice*>("valign")->currentIndex(), 1);
            dialog->findChild<IconChoice*>("valign")->setCurrentIndex(0);
            dialog->findChild<IconChoice*>("align")->setCurrentIndex(2);
            picture(dialog, "board-text-dialog.png");
            // In the font that comes with ctrlEDA, bold.
            auto* font = dialog->findChild<QComboBox*>("font");
            QVERIFY(font);
            QCOMPARE(font->currentIndex(), 0);
            font->setCurrentIndex(font->findText("Sans Bold"));
            dialog->accept();
        });
        action->trigger();
        window.findChild<BoardView*>()->drawTo({fromMm(5), fromMm(5)});   // the place is clicked first
        QCOMPARE(board.drawings.size(), std::size_t{2});
        QCOMPARE(board.drawings[1].kind, FootprintGraphic::Kind::Text);
        QCOMPARE(board.drawings[1].valign, -1);
        QCOMPARE(board.drawings[1].align, 1);
        QCOMPARE(board.drawings[1].font, std::string("Sans Bold"));
        QVERIFY(window.session().undo());
        QCOMPARE(board.drawings.size(), std::size_t{1});
        // It is picked by its stroke, dragged 2 mm up, and deleted.
        auto* view = window.findChild<BoardView*>();
        view->select({});
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 15, 3));
        QCOMPARE(view->selection().kind, BoardView::Selection::Kind::Drawing);
        // On a grid coarser than a pixel of the smallest window: the mouse goes by whole pixels.
        const auto fine = view->grid();
        view->setGrid(fromMm(0.5));
        const QPoint from = at(*view, 15, 3), to = at(*view, 15, 5);
        QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(view, (from + to) / 2);
        QTest::mouseMove(view, to);
        QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, to);
        QCOMPARE(board.drawings[0].a.y, fromMm(5));
        view->setGrid(fine);
        QCOMPARE(board.drawings[0].b, (Point{fromMm(18), fromMm(5)}));
        // Its window changes it: the end goes to (20, 5).
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("boardDrawing");
            QVERIFY(dialog);
            QVERIFY(!dialog->findChild<QComboBox*>("kind")->isEnabled());
            dialog->findChild<QDoubleSpinBox*>("x2")->setValue(20);
            dialog->accept();
        });
        window.editBoardDrawing(0);
        QCOMPARE(board.drawings[0].b.x, fromMm(20));
        // An arc in the same window: shown by its ends and its radius, kept by its ends and its bow.
        {
            FootprintGraphic arc;
            arc.kind = FootprintGraphic::Kind::Arc;
            arc.layer = DrawLayer::Drawings;
            arc.width = fromMm(0.15);
            arc.a = {fromMm(2), fromMm(12)};
            arc.b = {fromMm(10), fromMm(12)};
            arc.radius = fromMm(-2);  // radius 5: (4² + 2²) / (2·2)
            board.drawings.push_back(arc);
            const int index = static_cast<int>(board.drawings.size()) - 1;
            // Opened and closed without a change it stays exactly as it was.
            QTimer::singleShot(0, &window, [&] {
                auto* dialog = window.findChild<QDialog*>("boardDrawing");
                QVERIFY(dialog);
                QCOMPARE(dialog->findChild<QComboBox*>("kind")->currentIndex(), 4);
                QVERIFY(dialog->findChild<QDoubleSpinBox*>("radius")->isEnabled());
                QVERIFY(dialog->findChild<QDoubleSpinBox*>("x2")->isEnabled());
                QVERIFY(std::abs(dialog->findChild<QDoubleSpinBox*>("radius")->value() - 5.0) < 1e-6);
                dialog->accept();
            });
            window.editBoardDrawing(index);
            QCOMPARE(board.drawings[static_cast<std::size_t>(index)].kind, FootprintGraphic::Kind::Arc);
            QCOMPARE(board.drawings[static_cast<std::size_t>(index)].radius, fromMm(-2));
            // A radius of 4 between ends 8 apart is half a circle, on the side it was on.
            QTimer::singleShot(0, &window, [&] {
                auto* dialog = window.findChild<QDialog*>("boardDrawing");
                dialog->findChild<QDoubleSpinBox*>("radius")->setValue(4);
                dialog->accept();
            });
            window.editBoardDrawing(index);
            QCOMPARE(board.drawings[static_cast<std::size_t>(index)].radius, fromMm(-4));
            // Too small a radius for its ends gives half a circle as well.
            QTimer::singleShot(0, &window, [&] {
                auto* dialog = window.findChild<QDialog*>("boardDrawing");
                dialog->findChild<QDoubleSpinBox*>("radius")->setValue(1);
                dialog->accept();
            });
            window.editBoardDrawing(index);
            QCOMPARE(board.drawings[static_cast<std::size_t>(index)].radius, fromMm(-4));
            board.drawings.pop_back();
            view->select({BoardView::Selection::Kind::Drawing, 0});
        }
        view->deleteSelected();
        QVERIFY(board.drawings.empty());
        QVERIFY(window.session().undo());
        QCOMPARE(board.drawings.size(), std::size_t{1});
    }

    void aCutoutAndAnAreaWithItsOwnRulesAreDrawnWithTheSameTool() {
        ctrleda::mcp::Session session;
        session.board = sample();
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setAreaKind(BoardView::AreaKind::Cutout);
        view.setTool(BoardView::Tool::Keepout);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 18, 2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 18, 5));
        QTest::keyClick(&view, Qt::Key_Return);
        QCOMPARE(session.board.cutouts.size(), std::size_t{1});
        QVERIFY(session.board.keepouts.empty());
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::Cutout);

        view.setAreaKind(BoardView::AreaKind::RuleArea);
        view.setTool(BoardView::Tool::Keepout);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 15));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 18, 15));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 18, 18));
        QTest::keyClick(&view, Qt::Key_Return);
        QCOMPARE(session.board.ruleAreas.size(), std::size_t{1});
        QCOMPARE(session.board.ruleAreas[0].outline.size(), std::size_t{3});
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::RuleArea);
        // A corner of the selected area is dragged by its handle; the other corners stay.
        view.setTool(BoardView::Tool::Select);
        view.select({BoardView::Selection::Kind::RuleArea, 0});
        const std::vector<Point> corners = session.board.ruleAreas[0].outline;
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, view.toScreen(corners[2]).toPoint());
        QTest::mouseMove(&view, view.toScreen(corners[2]).toPoint() + QPoint(30, 0));
        QTest::mouseMove(&view, at(view, 22, 19));
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at(view, 22, 19));
        QCOMPARE(session.board.ruleAreas[0].outline.size(), std::size_t{3});
        QCOMPARE(session.board.ruleAreas[0].outline[0], corners[0]);
        QCOMPARE(session.board.ruleAreas[0].outline[1], corners[1]);
        QVERIFY(std::abs(session.board.ruleAreas[0].outline[2].x - fromMm(22)) < fromMm(0.6));
        QVERIFY(std::abs(session.board.ruleAreas[0].outline[2].y - fromMm(19)) < fromMm(0.6));

        // The cutout is picked by its edge and deleted alone.
        view.setTool(BoardView::Tool::Select);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 15, 2));
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::Cutout);
        view.deleteSelected();
        QVERIFY(session.board.cutouts.empty());
        QCOMPARE(session.board.ruleAreas.size(), std::size_t{1});
    }

    void aLengthGroupIsKeptPickedAndRemovedInTheWindowForMatchingLengths() {
        MainWindow window;
        Board fresh;
        fresh.setRectangularOutline(fromMm(60), fromMm(30));
        const int a = fresh.addNet("D0"), b = fresh.addNet("D1"), c = fresh.addNet("D2");
        fresh.tracks.push_back({a, 0, {fromMm(10), fromMm(5)}, {fromMm(50), fromMm(5)}, fromMm(0.2)});
        fresh.tracks.push_back({b, 0, {fromMm(10), fromMm(12)}, {fromMm(46), fromMm(12)}, fromMm(0.2)});
        fresh.tracks.push_back({c, 0, {fromMm(10), fromMm(20)}, {fromMm(40), fromMm(20)}, fromMm(0.2)});
        window.session().board = fresh;
        window.session().notify();
        window.resize(1300, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        Board& board = window.session().board;
        QAction* action = window.findChild<QAction*>("cmd:Match Lengths of Nets...");
        QVERIFY(action);
        // Typed and kept under a name: the nets are tuned and the group stays with the board.
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("matchLengths");
            QVERIFY(dialog);
            QCOMPARE(dialog->findChild<QComboBox*>("group")->count(), 1);
            QVERIFY(!dialog->findChild<QPushButton*>("removeGroup")->isEnabled());
            dialog->findChild<QLineEdit*>("nets")->setText("D*");
            dialog->findChild<QLineEdit*>("keepAs")->setText("DATA");
            dialog->accept();
        });
        action->trigger();
        QCOMPARE(board.lengthGroups.size(), std::size_t{1});
        QCOMPARE(board.lengthGroups[0].name, std::string("DATA"));
        QCOMPARE(board.lengthGroups[0].nets, std::vector<std::string>{"D*"});
        QVERIFY(std::abs(ctrleda::core::netLength(board, c) - 40e6) < 10);
        QCOMPARE(ctrleda::core::lengthGroupState(board, board.lengthGroups[0]).off, 0);
        // One step back takes both the bumps and the group away.
        QVERIFY(window.session().undo());
        QVERIFY(window.session().board.lengthGroups.empty());
        QVERIFY(window.session().redo());
        // Picked from the list it fills the window in; removed, its tracks stay.
        const std::size_t tracks = board.tracks.size();
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("matchLengths");
            auto* groups = dialog->findChild<QComboBox*>("group");
            QCOMPARE(groups->count(), 2);
            groups->setCurrentIndex(1);
            QCOMPARE(dialog->findChild<QLineEdit*>("nets")->text(), QString("D*"));
            QCOMPARE(dialog->findChild<QLineEdit*>("keepAs")->text(), QString("DATA"));
            auto* remove = dialog->findChild<QPushButton*>("removeGroup");
            QVERIFY(remove->isEnabled());
            remove->click();
        });
        action->trigger();
        QVERIFY(board.lengthGroups.empty());
        QCOMPARE(board.tracks.size(), tracks);
        // A length of its own: all are brought to it, one net is enough, and the group keeps it.
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("matchLengths");
            auto* length = dialog->findChild<QDoubleSpinBox*>("target");
            QVERIFY(length);
            QCOMPARE(length->value(), 0.0);
            length->setValue(44);
            dialog->findChild<QLineEdit*>("nets")->setText("D2");
            dialog->findChild<QLineEdit*>("keepAs")->setText("LONG");
            dialog->accept();
        });
        action->trigger();
        QVERIFY(std::abs(ctrleda::core::netLength(board, c) - 44e6) < 10);
        QCOMPARE(board.lengthGroups.size(), std::size_t{1});
        QCOMPARE(board.lengthGroups[0].target, fromMm(44));
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("matchLengths");
            dialog->findChild<QComboBox*>("group")->setCurrentIndex(1);
            QCOMPARE(dialog->findChild<QDoubleSpinBox*>("target")->value(), 44.0);  // picked, the group fills its length in
            dialog->findChild<QPushButton*>("removeGroup")->click();
        });
        action->trigger();
        QVERIFY(board.lengthGroups.empty());
        // Without a name nothing is kept, as before.
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("matchLengths");
            dialog->findChild<QLineEdit*>("nets")->setText("D0, D1");
            dialog->accept();
        });
        action->trigger();
        QVERIFY(board.lengthGroups.empty());
    }

    void theCursorIsAPointerASmallCrossOrACrossOverTheWholeWindow() {
        const Appearance::Cursor before = Appearance::cursor();
        ctrleda::mcp::Session session;
        session.board = sample();
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        SchematicView sheet(session);
        sheet.resize(900, 600);
        sheet.show();
        QVERIFY(QTest::qWaitForWindowExposed(&sheet));
        // How many pixels of a row or a column differ between two pictures of a view.
        const auto changedInRow = [](const QImage& a, const QImage& b, int y) {
            int count = 0;
            for (int x = 0; x < a.width(); ++x) count += a.pixel(x, y) != b.pixel(x, y);
            return count;
        };
        const auto changedInColumn = [](const QImage& a, const QImage& b, int x) {
            int count = 0;
            for (int y = 0; y < a.height(); ++y) count += a.pixel(x, y) != b.pixel(x, y);
            return count;
        };
        // The mouse over a place of a view, no button held.
        const auto hover = [](QWidget* widget, QPoint at) {
            QMouseEvent move(QEvent::MouseMove, QPointF(at), QPointF(widget->mapToGlobal(at)), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(widget, &move);
        };
        for (QWidget* widget : {static_cast<QWidget*>(&view), static_cast<QWidget*>(&sheet)}) {
            const QPoint at(430, 310);
            Appearance::setCursor(Appearance::Cursor::Pointer);
            hover(widget, at);
            const QImage plain = widget->grab().toImage();
            // Lines over the whole window, through the place on the grid nearest the mouse.
            Appearance::setCursor(Appearance::Cursor::FullCross);
            hover(widget, at + QPoint(1, 0));
            hover(widget, at);
            const QImage full = widget->grab().toImage();
            int row = -1, column = -1;
            for (int y = at.y() - 40; y <= at.y() + 40 && row < 0; ++y) {
                if (changedInRow(plain, full, y) > full.width() * 9 / 10) row = y;
            }
            for (int x = at.x() - 40; x <= at.x() + 40 && column < 0; ++x) {
                if (changedInColumn(plain, full, x) > full.height() * 9 / 10) column = x;
            }
            QVERIFY2(row >= 0, "no line across the window");
            QVERIFY2(column >= 0, "no line down the window");
            // A small cross at the same place: a few pixels each way, nothing at the edges.
            Appearance::setCursor(Appearance::Cursor::SmallCross);
            hover(widget, at + QPoint(1, 0));
            hover(widget, at);
            const QImage small = widget->grab().toImage();
            const int across = changedInRow(plain, small, row), down = changedInColumn(plain, small, column);
            QVERIFY(across >= 20 && across <= 40);
            QVERIFY(down >= 20 && down <= 40);
            QCOMPARE(small.pixel(2, row), plain.pixel(2, row));
            QCOMPARE(small.pixel(small.width() - 3, row), plain.pixel(small.width() - 3, row));
            // The mouse gone from the view, the cross goes too.
            QEvent leave(QEvent::Leave);
            QApplication::sendEvent(widget, &leave);
            QCOMPARE(changedInRow(plain, widget->grab().toImage(), row), 0);
        }
        // With a drawn cross the pointer stays an arrow in a tool; without one a tool shows the cross of the system.
        Appearance::setCursor(Appearance::Cursor::FullCross);
        view.setTool(BoardView::Tool::Route);
        QCOMPARE(view.cursor().shape(), Qt::ArrowCursor);
        Appearance::setCursor(Appearance::Cursor::Pointer);
        view.cursorStyleChanged();
        QCOMPARE(view.cursor().shape(), Qt::CrossCursor);
        sheet.setTool(SchematicView::Tool::Wire);
        QCOMPARE(sheet.cursor().shape(), Qt::CrossCursor);
        Appearance::setCursor(Appearance::Cursor::SmallCross);
        sheet.cursorStyleChanged();
        QCOMPARE(sheet.cursor().shape(), Qt::ArrowCursor);
        // Remembered for the next start.
        QCOMPARE(QSettings().value("view/cursor").toInt(), 1);
        Appearance::setCursor(before);
    }

    void linesFramesCirclesAndDimensionsAreDrawnOnALayerWithTheMouse() {
        ctrleda::mcp::Session session;
        session.board = sample();
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        Board& board = session.board;
        const std::size_t before = board.drawings.size();
        view.setDrawing(BoardView::DrawKind::Rect, DrawLayer::Drawings, false);
        view.setTool(BoardView::Tool::Draw);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 18, 5));
        QCOMPARE(board.drawings.size(), before + 1);
        QCOMPARE(board.drawings.back().kind, FootprintGraphic::Kind::Polygon);
        QCOMPARE(board.drawings.back().points.size(), std::size_t{4});
        QCOMPARE(board.drawings.back().layer, DrawLayer::Drawings);

        view.setTool(BoardView::Tool::Select);
        view.setDrawing(BoardView::DrawKind::Circle, DrawLayer::Silkscreen, false);
        view.setTool(BoardView::Tool::Draw);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 15));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 14, 15));
        QCOMPARE(board.drawings.size(), before + 2);
        QCOMPARE(board.drawings.back().kind, FootprintGraphic::Kind::Circle);
        QVERIFY(std::abs(board.drawings.back().radius - fromMm(2)) < fromMm(0.3));

        // A broken line goes on from its end until a double-click.
        view.setTool(BoardView::Tool::Select);
        view.setDrawing(BoardView::DrawKind::Line, DrawLayer::Drawings, false);
        view.setTool(BoardView::Tool::Draw);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 2, 2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 6, 2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 6, 6));
        QCOMPARE(board.drawings.size(), before + 4);
        QCOMPARE(board.drawings.back().a, board.drawings[board.drawings.size() - 2].b);

        // An arc: start, end, a point it passes - a half circle from (2,22) to (6,22) by way of (4,24), one drawing.
        view.setTool(BoardView::Tool::Select);
        view.setDrawing(BoardView::DrawKind::Arc, DrawLayer::Drawings, false, fromMm(0.3));
        view.setTool(BoardView::Tool::Draw);
        const std::size_t beforeArc = board.drawings.size();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 2, 22));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 6, 22));
        QCOMPARE(board.drawings.size(), beforeArc);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 4, 24));
        QCOMPARE(board.drawings.size(), beforeArc + 1);
        {
            const FootprintGraphic drawn = board.drawings.back();
            QCOMPARE(drawn.kind, FootprintGraphic::Kind::Arc);
            QCOMPARE(drawn.width, fromMm(0.3));
            QCOMPARE(drawn.group, 0);
            QCOMPARE(drawn.a, (Point{fromMm(2), fromMm(22)}));
            QCOMPARE(drawn.b, (Point{fromMm(6), fromMm(22)}));
            Point centre;
            Coord radius = 0;
            QVERIFY(ctrleda::core::arcCentre(drawn, centre, radius));
            QCOMPARE(centre, (Point{fromMm(4), fromMm(22)}));
            QCOMPARE(radius, fromMm(2));
            Coord highest = 0;
            for (Point p : ctrleda::core::graphicPath(drawn)) highest = std::max(highest, p.y);
            QVERIFY(std::abs(highest - fromMm(24)) < fromMm(0.02));
            // It is picked by its curve, not by the line between its ends, and moved whole.
            view.setTool(BoardView::Tool::Select);
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 4, 22));
            QVERIFY(!(view.selection().kind == BoardView::Selection::Kind::Drawing && view.selection().index == static_cast<int>(beforeArc)));
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 4, 24));
            QCOMPARE(view.selection().kind, BoardView::Selection::Kind::Drawing);
            QCOMPARE(view.selection().index, static_cast<int>(beforeArc));
            // Three points on one line give a line.
            view.setTool(BoardView::Tool::Draw);
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 10, 22));
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 14, 22));
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 22));
            QCOMPARE(board.drawings.size(), beforeArc + 2);
            QCOMPARE(board.drawings.back().kind, FootprintGraphic::Kind::Line);
        }
        // A polygon: a click for each corner, Enter closes it.
        view.setTool(BoardView::Tool::Select);
        view.setDrawing(BoardView::DrawKind::Polygon, DrawLayer::Drawings, false);
        view.setTool(BoardView::Tool::Draw);
        const std::size_t beforePolygon = board.drawings.size();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 10, 22));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 14, 22));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 14, 25));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 11, 26));
        QCOMPARE(board.drawings.size(), beforePolygon);
        QTest::keyClick(&view, Qt::Key_Return);
        QCOMPARE(board.drawings.size(), beforePolygon + 1);
        QCOMPARE(board.drawings.back().kind, FootprintGraphic::Kind::Polygon);
        QCOMPARE(board.drawings.back().points.size(), std::size_t{4});
        // Or a click on the first corner.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 20, 22));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 24, 22));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 22, 25));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 20, 22));
        QCOMPARE(board.drawings.size(), beforePolygon + 2);
        QCOMPARE(board.drawings.back().points.size(), std::size_t{3});

        // A dimension: two points and the place of its line; it is several drawings with a number.
        view.setTool(BoardView::Tool::Select);
        view.setDrawing(BoardView::DrawKind::Dimension, DrawLayer::Drawings, false);
        view.setTool(BoardView::Tool::Draw);
        const std::size_t plain = board.drawings.size();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 2, 10));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 10));
        QCOMPARE(board.drawings.size(), plain);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 7, 13));
        QVERIFY(board.drawings.size() > plain + 2);
        QVERIFY(std::any_of(board.drawings.begin() + static_cast<std::ptrdiff_t>(plain), board.drawings.end(),
                            [](const FootprintGraphic& g) { return g.kind == FootprintGraphic::Kind::Text; }));
        // The dimension is one thing: dragged by one of its lines it moves whole, deleted it goes whole.
        const int group = board.drawings.back().group;
        QVERIFY(group != 0);
        const std::vector<FootprintGraphic> was(board.drawings.begin() + static_cast<std::ptrdiff_t>(plain), board.drawings.end());
        view.setTool(BoardView::Tool::Select);
        view.select({BoardView::Selection::Kind::Drawing, static_cast<int>(board.drawings.size()) - 1});
        view.deleteSelected();
        QCOMPARE(board.drawings.size(), plain);
        QVERIFY(session.undo());
        QCOMPARE(board.drawings.size(), plain + was.size());
        QVERIFY(session.undo());
        QCOMPARE(board.drawings.size(), plain);
        QVERIFY(board.layerDimensions.empty());  // between free points nothing is held

        // A dimension put on a pad and on a corner of the board holds on to them: it follows the part.
        QVERIFY(!board.footprints.empty() && !board.footprints[0].pads.empty() && !board.outline.empty());
        const Point pad = ctrleda::core::padPosition(board.footprints[0], board.footprints[0].pads[0]);
        const Point corner = board.outline[0];
        view.setTool(BoardView::Tool::Draw);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(corner.x), toMm(corner.y)));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(pad.x), toMm(pad.y)));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(pad.x) + 4, toMm(pad.y) + 6));
        QCOMPARE(board.layerDimensions.size(), std::size_t{1});
        QCOMPARE(board.layerDimensions[0].a.outline, 0);
        QCOMPARE(board.layerDimensions[0].b.footprint, board.footprints[0].reference);
        const auto numberOf = [&] {
            for (const FootprintGraphic& g : board.drawings) {
                if (g.group == board.layerDimensions[0].group && g.kind == FootprintGraphic::Kind::Text) return g.text;
            }
            return std::string();
        };
        const std::string first = numberOf();
        QVERIFY(!first.empty());
        session.checkpoint();
        board.footprints[0].position.x += fromMm(2.5);
        session.notify();
        QVERIFY(numberOf() != first);
        QCOMPARE(board.layerDimensions[0].b.at, ctrleda::core::padPosition(board.footprints[0], board.footprints[0].pads[0]));
        QVERIFY(session.undo());
        session.notify();
        QCOMPARE(numberOf(), first);
    }

    void groupedFootprintsArePickedTogether() {
        ctrleda::mcp::Session session;
        session.board = sample();
        Board& board = session.board;
        QVERIFY(board.footprints.size() >= 2);
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        board.footprints[0].group = board.footprints[1].group = board.freeGroup();
        const Point at0 = board.footprints[0].position;
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(at0.x), toMm(at0.y)));
        QCOMPARE(view.selectedFootprints().size(), std::size_t{2});
        QCOMPARE(view.selection().index, 0);
        // The track and the via between the two join the group and are dragged along; a track elsewhere stays.
        {
            const Point p0 = board.footprints[0].position, p1 = board.footprints[1].position;
            const Point middle{(p0.x + p1.x) / 2, (p0.y + p1.y) / 2};
            const int group = board.footprints[0].group;
            board.tracks.clear();
            board.vias.clear();
            // On the way between the two, clear of the middle of the first, where the mouse takes hold.
            const Point nearer{p0.x + (p1.x - p0.x) * 2 / 5, p0.y + (p1.y - p0.y) * 2 / 5};
            board.tracks.push_back({0, 0, nearer, middle, fromMm(0.2)});
            board.tracks.push_back({0, 0, {fromMm(-30), fromMm(-30)}, {fromMm(-25), fromMm(-30)}, fromMm(0.2)});
            board.vias.push_back({0, middle, fromMm(0.6), fromMm(0.3)});
            QCOMPARE(board.groupCopper(group), 2);
            QCOMPARE(board.tracks[0].group, group);
            QCOMPARE(board.tracks[1].group, 0);
            const Board before = board;
            const QPoint from = at(view, toMm(p0.x), toMm(p0.y)), to = at(view, toMm(p0.x) + 5, toMm(p0.y) + 3);
            QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, from);
            QTest::mouseMove(&view, (from + to) / 2);
            QTest::mouseMove(&view, to);
            QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, to);
            const Point shift{board.footprints[0].position.x - before.footprints[0].position.x, board.footprints[0].position.y - before.footprints[0].position.y};
            QVERIFY(shift.x != 0 && shift.y != 0);
            QCOMPARE(board.footprints[1].position, (Point{before.footprints[1].position.x + shift.x, before.footprints[1].position.y + shift.y}));
            QCOMPARE(board.tracks[0].a, (Point{before.tracks[0].a.x + shift.x, before.tracks[0].a.y + shift.y}));
            QCOMPARE(board.tracks[0].b, (Point{before.tracks[0].b.x + shift.x, before.tracks[0].b.y + shift.y}));
            QCOMPARE(board.vias[0].position, (Point{before.vias[0].position.x + shift.x, before.vias[0].position.y + shift.y}));
            QCOMPARE(board.tracks[1].a, before.tracks[1].a);
            // One step back puts all of it where it was.
            QVERIFY(session.undo());
            QCOMPARE(session.board.tracks[0].a, before.tracks[0].a);
            QCOMPARE(session.board.vias[0].position, before.vias[0].position);
            QCOMPARE(session.board.footprints[0].position, before.footprints[0].position);
            // Turned, the whole group goes round the footprint that was picked, its track and via with it.
            view.select({});
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(p0.x), toMm(p0.y)));
            QCOMPARE(view.selectedFootprints().size(), std::size_t{2});
            view.rotateSelected();
            const auto turned = [&](Point p) { return Point{p0.x - (p.y - p0.y), p0.y + (p.x - p0.x)}; };
            QCOMPARE(board.footprints[0].position, p0);
            QCOMPARE(board.footprints[1].position, turned(p1));
            QCOMPARE(board.tracks[0].b, turned(before.tracks[0].b));
            QCOMPARE(board.vias[0].position, turned(before.vias[0].position));
            QCOMPARE(board.tracks[1].a, before.tracks[1].a);
            QVERIFY(session.undo());
            QCOMPARE(session.board.footprints[1].position, p1);
            // Two footprints picked one by one, not as a group, each turn where they stand.
            board.footprints[0].group = board.footprints[1].group = 0;
            view.selectFootprints({0, 1});
            view.rotateSelected();
            QCOMPARE(board.footprints[1].position, p1);
            QVERIFY(session.undo());
            board.footprints[0].group = board.footprints[1].group = group;
            view.select({});
        }
        // Out of the group it is picked alone again.
        board.footprints[1].group = 0;
        view.select({});
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(at0.x), toMm(at0.y)));
        QCOMPARE(view.selectedFootprints().size(), std::size_t{1});
        // A group in a group: a click picks the outer one; opened (Ctrl+double-click), the inner one alone.
        if (board.footprints.size() >= 3) {
            board.footprints[0].group = board.footprints[1].group = board.footprints[2].group = 0;
            board.groupParents.clear();
            const int inner = board.groupAround({0, 1});
            const int outer = board.groupAround({0, 2});
            view.select({});
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(at0.x), toMm(at0.y)));
            QCOMPARE(view.selectedFootprints().size(), std::size_t{3});
            QTest::mouseDClick(&view, Qt::LeftButton, Qt::ControlModifier, at(view, toMm(at0.x), toMm(at0.y)));
            QCOMPARE(view.enteredGroup(), outer);
            QCOMPARE(view.selectedFootprints().size(), std::size_t{2});   // the inner group
            view.select({});
            const Point at2 = board.footprints[2].position;
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(at2.x), toMm(at2.y)));
            QCOMPARE(view.selectedFootprints().size(), std::size_t{1});   // in the outer one directly: alone
            // Moved alone inside the open group.
            const Point was0 = board.footprints[0].position;
            view.moveSelectedBy({fromMm(1), 0});
            QCOMPARE(board.footprints[0].position, was0);
            QVERIFY(session.undo());
            // Esc with nothing selected goes out again.
            view.select({});
            QTest::keyClick(&view, Qt::Key_Escape);
            QCOMPARE(view.enteredGroup(), 0);
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(at2.x), toMm(at2.y)));
            QCOMPARE(view.selectedFootprints().size(), std::size_t{3});
            (void)inner;
            view.select({});
        }
    }

    void theTablesOfTheLibraryEditorShowLengthsInTheChosenUnits() {
        // A cell of a table: exact to the nanometre in each of the units, no zeros at its end.
        LengthBox::setUnits("mm");
        QCOMPARE(LengthBox::tableText(1.27), QString("1.27"));
        QCOMPARE(LengthBox::tableText(0.000001), QString("0.000001"));
        QCOMPARE(LengthBox::tableText(-0.0), QString("0"));
        QVERIFY(std::abs(LengthBox::tableValue("2,5") - 2.5) < 1e-12);
        QVERIFY(std::abs(LengthBox::tableValue("100 mil") - 2.54) < 1e-12);  // units written after a number win
        QVERIFY(std::abs(LengthBox::tableValue("0.1in") - 2.54) < 1e-12);
        bool fine = true;
        LengthBox::tableValue("wide", &fine);
        QVERIFY(!fine);
        LengthBox::setUnits("mil");
        QCOMPARE(LengthBox::tableText(1.27), QString("50"));
        QCOMPARE(LengthBox::tableText(0.6), QString("23.62205"));
        QCOMPARE(fromMm(LengthBox::tableValue(LengthBox::tableText(0.6))), fromMm(0.6));  // there and back: the same nanometres
        QVERIFY(std::abs(LengthBox::tableValue("50") - 1.27) < 1e-12);
        QVERIFY(std::abs(LengthBox::tableValue("1 mm") - 1.0) < 1e-12);
        LengthBox::setUnits("in");
        QCOMPARE(LengthBox::tableText(25.4), QString("1"));
        QCOMPARE(fromMm(LengthBox::tableValue(LengthBox::tableText(0.123457))), fromMm(0.123457));
        LengthBox::setUnits("mm");

        ctrleda::mcp::Session session;
        LibraryEditor editor(session);
        editor.resize(1300, 700);
        editor.show();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));
        editor.startNew("UNITS-8");
        PadPattern pattern;
        pattern.kind = PadPattern::Kind::TwoRows;
        pattern.pins = 8;
        editor.addPads(pattern);
        const ctrleda::core::Footprint before = editor.footprint();
        QCOMPARE(editor.table()->item(0, 3)->text(), QString("-2.7"));
        QVERIFY(editor.table()->horizontalHeaderItem(3)->text().endsWith("(mm)"));
        // In mils: the same pads, other numbers, and the heads of the columns say so.
        LengthBox::setUnits("mil");
        editor.unitsChanged();
        QVERIFY(editor.table()->horizontalHeaderItem(3)->text().endsWith("(mil)"));
        QCOMPARE(editor.table()->item(0, 4)->text(), QString("75"));  // 1.905 mm
        QCOMPARE(editor.footprint().pads.size(), before.pads.size());
        for (std::size_t i = 0; i < before.pads.size(); ++i) {
            QCOMPARE(editor.footprint().pads[i].offset, before.pads[i].offset);
            QCOMPARE(editor.footprint().pads[i].width, before.pads[i].width);
            QCOMPARE(editor.footprint().pads[i].height, before.pads[i].height);
        }
        // A width typed in mils; every other pad stays to the nanometre although all cells are read again.
        editor.table()->item(0, 5)->setText("80");
        QCOMPARE(editor.footprint().pads[0].width, fromMm(2.032));
        for (std::size_t i = 1; i < before.pads.size(); ++i) {
            QCOMPARE(editor.footprint().pads[i].offset, before.pads[i].offset);
            QCOMPARE(editor.footprint().pads[i].width, before.pads[i].width);
        }
        // Millimetres written out in a cell are taken as millimetres.
        editor.table()->item(1, 5)->setText("1.5 mm");
        QCOMPARE(editor.footprint().pads[1].width, fromMm(1.5));
        LengthBox::setUnits("mm");
        editor.unitsChanged();
        QCOMPARE(editor.table()->item(0, 5)->text(), QString("2.032"));
        QCOMPARE(editor.table()->item(1, 5)->text(), QString("1.5"));
    }

    void aDrawingIsMadeAPolygonByItsKindInTheTable() {
        QTemporaryDir folder;
        qputenv("CTRLEDA_USER_LIBRARY", folder.filePath("own.ctrllib").toLocal8Bit());
        ctrleda::mcp::Session session;
        LibraryEditor editor(session);
        editor.resize(1300, 700);
        editor.show();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));
        editor.startNew("RING");
        auto* table = editor.findChild<QTableWidget*>("graphicsTable");
        QVERIFY(table);
        // A circle of the footprint becomes a polygon of sixteen corners on its ring.
        QPushButton* circle = nullptr;
        for (QPushButton* button : editor.findChildren<QPushButton*>()) {
            if (button->text() == QStringLiteral("+ ") + LibraryEditor::tr("Circle")) circle = button;
        }
        QVERIFY(circle);
        circle->click();
        QCOMPARE(editor.footprint().graphics.size(), std::size_t{1});
        const FootprintGraphic ring = editor.footprint().graphics[0];
        QCOMPARE(ring.kind, FootprintGraphic::Kind::Circle);
        table->item(0, 1)->setText(LibraryEditor::tr("Polygon"));
        const FootprintGraphic& made = editor.footprint().graphics[0];
        QCOMPARE(made.kind, FootprintGraphic::Kind::Polygon);
        QCOMPARE(made.points.size(), std::size_t{16});
        for (const Point p : made.points) {
            QVERIFY(std::abs(std::hypot(static_cast<double>(p.x - ring.a.x), static_cast<double>(p.y - ring.a.y)) - static_cast<double>(ring.radius)) < 2);
        }
        QVERIFY(table->item(0, 8)->text().count(QLatin1Char(';')) == 15);   // its corners, to be written over
        // Back again: the same circle. A text it cannot become; the table then says polygon still.
        table->item(0, 1)->setText(LibraryEditor::tr("Circle"));
        QCOMPARE(editor.footprint().graphics[0].kind, FootprintGraphic::Kind::Circle);
        QVERIFY(std::abs(editor.footprint().graphics[0].a.x - ring.a.x) <= 1 && std::abs(editor.footprint().graphics[0].a.y - ring.a.y) <= 1);
        QVERIFY(std::abs(editor.footprint().graphics[0].radius - ring.radius) <= 1);
        QVERIFY(editor.footprint().graphics[0].points.empty());
        table->item(0, 1)->setText(LibraryEditor::tr("Polygon"));
        table->item(0, 1)->setText(LibraryEditor::tr("Text"));
        QCOMPARE(editor.footprint().graphics[0].kind, FootprintGraphic::Kind::Polygon);
        QCOMPARE(table->item(0, 1)->text(), LibraryEditor::tr("Polygon"));
        // A line through a polygon and back is the same line, an arc the same arc.
        table->item(0, 1)->setText(LibraryEditor::tr("Line"));
        table->item(0, 2)->setText("1");
        table->item(0, 3)->setText("2");
        table->item(0, 4)->setText("5");
        table->item(0, 5)->setText("2");
        table->item(0, 1)->setText(LibraryEditor::tr("Polygon"));
        table->item(0, 1)->setText(LibraryEditor::tr("Line"));
        QCOMPARE(editor.footprint().graphics[0].a, (Point{fromMm(1), fromMm(2)}));
        QCOMPARE(editor.footprint().graphics[0].b, (Point{fromMm(5), fromMm(2)}));
        table->item(0, 1)->setText(LibraryEditor::tr("Arc"));
        table->item(0, 6)->setText("1");
        table->item(0, 1)->setText(LibraryEditor::tr("Polygon"));
        table->item(0, 1)->setText(LibraryEditor::tr("Arc"));
        QCOMPARE(editor.footprint().graphics[0].a, (Point{fromMm(1), fromMm(2)}));
        QVERIFY(std::abs(editor.footprint().graphics[0].radius - fromMm(1)) < 2000);
        // A rectangle of a symbol becomes its four corners.
        editor.setKind(LibraryEditor::Kind::Symbol);
        editor.startNew("BOX");
        editor.addGraphic(ctrleda::core::SymbolGraphic::Kind::Rect);
        const ctrleda::core::SymbolGraphic box = editor.symbol().graphics.back();
        const int row = static_cast<int>(editor.symbol().graphics.size()) - 1;
        table->item(row, 0)->setText(LibraryEditor::tr("Polygon"));
        QCOMPARE(editor.symbol().graphics.back().kind, ctrleda::core::SymbolGraphic::Kind::Polygon);
        QCOMPARE(editor.symbol().graphics.back().points,
                 (std::vector<Point>{box.a, {box.b.x, box.a.y}, box.b, {box.a.x, box.b.y}}));
        table->item(row, 0)->setText(LibraryEditor::tr("Rectangle"));
        QCOMPARE(editor.symbol().graphics.back().kind, ctrleda::core::SymbolGraphic::Kind::Rect);
        QCOMPARE(std::min(editor.symbol().graphics.back().a.x, editor.symbol().graphics.back().b.x), std::min(box.a.x, box.b.x));
        QCOMPARE(std::max(editor.symbol().graphics.back().a.y, editor.symbol().graphics.back().b.y), std::max(box.a.y, box.b.y));
    }

    void aNetAndAPinPickedInTheSchematicAreShownOnTheBoardAndTheOtherWayRound() {
        MainWindow window;
        window.resize(1400, 900);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        Board board;
        board.setRectangularOutline(fromMm(40), fromMm(20));
        Schematic& drawing = board.schematic;
        const auto put = [&](Schematic& sheet, const char* reference, double x) {
            SchSymbol part = makeSchSymbol(drawing, builtinSymbols().at("R"));
            part.reference = reference;
            part.position = {fromMm(x), 0};
            sheet.symbols.push_back(part);
        };
        put(drawing, "R1", 0);
        put(drawing, "R2", 25.4);
        const auto pinOf = [&](const SchSymbol& part, int pin) { return pinPosition(part, part.symbol.pins[static_cast<std::size_t>(pin)]); };
        drawing.wires.push_back({pinOf(drawing.symbols[0], 0), pinOf(drawing.symbols[1], 0)});
        // A sheet below with a net of its own.
        Schematic below;
        put(below, "R3", 0);
        put(below, "R4", 25.4);
        below.wires.push_back({pinOf(below.symbols[0], 0), pinOf(below.symbols[1], 0)});
        ctrleda::core::SchSheetBox box;
        box.name = "sub";
        box.position = {fromMm(50.8), 0};
        drawing.boxes.push_back(box);
        drawing.children.push_back(below);
        const int top = board.addNet("TOP"), sub = board.addNet("SUB");
        double x = 5;
        for (const char* reference : {"R1", "R2", "R3", "R4"}) {
            Footprint part;
            part.reference = reference;
            part.position = {fromMm(x), fromMm(10)};
            for (int i = 0; i < 2; ++i) {
                Pad pad;
                pad.name = std::to_string(i + 1);
                pad.offset = {fromMm(i == 0 ? -1.5 : 1.5), 0};
                pad.width = pad.height = fromMm(1.2);
                pad.net = i == 0 ? (x < 15 ? top : sub) : 0;
                part.pads.push_back(pad);
            }
            board.footprints.push_back(part);
            x += 9;
        }
        board.tracks.push_back({sub, 0, {fromMm(21.5), fromMm(13)}, {fromMm(30.5), fromMm(13)}, fromMm(0.3)});
        window.session().board = board;
        window.session().notify();
        window.showSchematic();
        auto* view = window.findChild<BoardView*>();
        auto* schematic = window.findChild<SchematicView*>();
        auto* on = window.findChild<QAction*>("probeNets");
        QVERIFY(on && on->isChecked());
        // The wire of the top sheet: its net lights up on the board, although it has another name there.
        schematic->select({SchematicView::Selection::Kind::Wire, 0});
        QCOMPARE(view->highlightedNet(), top);
        QCOMPARE(schematic->shownNetWires(), std::vector<int>{0});
        schematic->select({});
        QCOMPARE(view->highlightedNet(), 0);
        QVERIFY(!schematic->showsNet());
        // A pin clicked: the part is selected and the pad marked.
        const SchSymbol& r2 = window.session().board.schematic.symbols[1];
        const Point pin = pinOf(r2, 1), body = r2.position;
        QTest::mouseClick(schematic, Qt::LeftButton, Qt::NoModifier, schematic->toScreen({pin.x, pin.y + (body.y - pin.y) / 4}).toPoint());
        QCOMPARE(view->markedPad(), (std::pair<int, std::string>{1, "2"}));
        QVERIFY(!schematic->grab().isNull());
        // A track of the other net on the board: its sheet opens and the wire there is shown.
        window.showBoard();
        if (view->is3d()) view->set3d(false);
        view->select({BoardView::Selection::Kind::Track, 0});
        QCOMPARE(schematic->sheetPath(), std::vector<int>{0});
        QCOMPARE(schematic->shownNetWires(), std::vector<int>{0});
        QCOMPARE(view->markedPad().first, -1);
        // A pad clicked: its pin is marked on the sheet of the part.
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 5 - 1.5, 10));
        QCOMPARE(schematic->sheetPath(), std::vector<int>{});
        QCOMPARE(schematic->markedPin(), (std::pair<int, int>{0, 0}));
        QVERIFY(!view->grab().isNull());
        // Switched off, a wire lights nothing up.
        on->setChecked(false);
        window.showSchematic();
        schematic->select({SchematicView::Selection::Kind::Wire, 0});
        QCOMPARE(view->highlightedNet(), 0);
        QVERIFY(!schematic->showsNet());
        on->setChecked(true);
    }

    void copperPoursAreDrawnSetListedAndSelected() {
        MainWindow window;
        window.session().board = sample();
        window.resize(1400, 900);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.showBoard();
        Board& board = window.session().board;
        auto* view = window.findChild<BoardView*>();
        if (view->is3d()) view->set3d(false);
        const std::size_t before = board.zones.size();
        // New over the whole board: its window opens with every setting; Cancel takes it away again.
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog && dialog->objectName() == "zone");
            QVERIFY(dialog->findChild<QCheckBox*>("wholeBoard")->isChecked());
            dialog->reject();
        });
        window.findChild<QAction*>("cmd:Add Copper Pour...")->trigger();
        QCOMPARE(board.zones.size(), before);
        // Drawn with the mouse: four corners and Enter, then its window: named, hatched, priority 2, own clearance.
        window.findChild<QAction*>("cmd:Draw a Copper Pour")->trigger();
        QCOMPARE(view->tool(), BoardView::Tool::Keepout);
        for (const auto& [x, y] : {std::pair{2.0, 2.0}, std::pair{18.0, 2.0}, std::pair{18.0, 15.0}, std::pair{2.0, 15.0}}) {
            QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, x, y));
        }
        bool seen = false;
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog && dialog->objectName() == "zone");
            QVERIFY(!dialog->findChild<QCheckBox*>("wholeBoard")->isChecked());
            QCOMPARE(dialog->findChild<QTableWidget*>("corners")->rowCount(), 4);
            dialog->findChild<QLineEdit*>("name")->setText("pour A");
            dialog->findChild<QCheckBox*>("hatched")->setChecked(true);
            dialog->findChild<QSpinBox*>("priority")->setValue(2);
            dialog->findChild<QDoubleSpinBox*>("clearance")->setValue(0.5);
            dialog->findChild<QDoubleSpinBox*>("hatchAngle")->setValue(45);
            dialog->findChild<QDoubleSpinBox*>("edgeClearance")->setValue(1.0);
            seen = true;
            dialog->accept();
        });
        QTest::keyClick(view, Qt::Key_Return);
        QVERIFY(seen);
        QCOMPARE(board.zones.size(), before + 1);
        const Zone& made = board.zones.back();
        QCOMPARE(made.name, std::string("pour A"));
        QVERIFY(made.hatched);
        QCOMPARE(made.priority, 2);
        QCOMPARE(made.clearance, fromMm(0.5));
        QCOMPARE(made.hatchAngle, 45.0);
        QCOMPARE(made.edgeClearance, fromMm(1.0));
        QCOMPARE(made.outline.size(), std::size_t{4});
        // Picked by its edge; its corner dragged; Delete takes it.
        view->setTool(BoardView::Tool::Select);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 10, 2));
        QCOMPARE(view->selection().kind, BoardView::Selection::Kind::Zone);
        QCOMPARE(view->selection().index, static_cast<int>(before));
        // The list: every pour, its priority changed there.
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog && dialog->objectName() == "pours");
            auto* list = dialog->findChild<QTableWidget*>("pourList");
            QCOMPARE(list->rowCount(), static_cast<int>(before + 1));
            QCOMPARE(list->item(static_cast<int>(before), 0)->text(), QStringLiteral("pour A"));
            list->selectRow(static_cast<int>(before));
            dialog->findChild<QPushButton*>("pourHigher")->click();
            QCOMPARE(list->item(static_cast<int>(before), 3)->text(), QStringLiteral("3"));
            dialog->reject();
        });
        window.findChild<QAction*>("cmd:Copper Pours...")->trigger();
        QCOMPARE(board.zones.back().priority, 3);
        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) {
            QTest::qWait(50);
            window.grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/pour-drawn.png"));
        }
        view->deleteSelected();
        QCOMPARE(board.zones.size(), before);
    }

    void aCornerOfAPolygonPadIsPulledWithTheMouse() {
        ctrleda::mcp::Session session;
        LibraryEditor editor(session);
        editor.resize(1300, 700);
        editor.show();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));
        editor.startNew("POLY-2");
        PadPattern pattern;
        pattern.kind = PadPattern::Kind::TwoRows;
        pattern.pins = 2;
        editor.addPads(pattern);
        // The first pad becomes a polygon: it gets the corners of an octagon; turned a quarter to see that the pull allows for it.
        editor.table()->item(0, 2)->setText("Polygon");
        QCOMPARE(editor.footprint().pads[0].shape, ctrleda::core::PadShape::Polygon);
        QCOMPARE(editor.footprint().pads[0].outline.size(), std::size_t{8});
        editor.table()->item(0, 7)->setText("90");
        QCOMPARE(editor.footprint().pads[0].rotation, 90.0);
        auto* canvas = editor.findChild<PartCanvas*>();
        QVERIFY(canvas);
        canvas->fit();
        const ctrleda::core::Pad before = editor.footprint().pads[0];
        const std::vector<Point> corners = ctrleda::core::padCorners(editor.footprint(), before, 0);
        // Corner 2 is pulled 0.5 mm away from the middle of the pad, along both axes.
        const Point centre = ctrleda::core::padPosition(editor.footprint(), before);
        const Point from = corners[2];
        const Point to{from.x + (from.x >= centre.x ? fromMm(0.5) : -fromMm(0.5)), from.y + (from.y >= centre.y ? fromMm(0.5) : -fromMm(0.5))};
        const QPoint p = canvas->toScreen(from).toPoint(), q = canvas->toScreen(to).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, p);
        QTest::mouseMove(canvas, (p + q) / 2);
        QTest::mouseMove(canvas, q);
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, q);
        const ctrleda::core::Pad after = editor.footprint().pads[0];
        QCOMPARE(after.offset, before.offset);  // the pad itself stays
        QCOMPARE(after.outline.size(), std::size_t{8});
        for (std::size_t i = 0; i < 8; ++i) {
            if (i != 2) QCOMPARE(after.outline[i], before.outline[i]);
        }
        QVERIFY(after.outline[2] != before.outline[2]);
        // On the board the corner is where the mouse let it go, whatever the rotation of the pad.
        const Point landed = ctrleda::core::padCorners(editor.footprint(), after, 0)[2];
        QVERIFY(std::abs(toMm(landed.x) - toMm(to.x)) < 0.06);
        QVERIFY(std::abs(toMm(landed.y) - toMm(to.y)) < 0.06);
        // The box of the pad grew with it and the table shows the new corner.
        QVERIFY(after.width > before.width || after.height > before.height);
        QVERIFY(editor.table()->item(0, 13)->text() != QString());
        QVERIFY(editor.changed());
        // Taken in its middle, the pad is moved as before and keeps its corners.
        const QPoint m = canvas->toScreen(centre).toPoint(), n = canvas->toScreen({centre.x + fromMm(1), centre.y}).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, m);
        QTest::mouseMove(canvas, (m + n) / 2);
        QTest::mouseMove(canvas, n);
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, n);
        QVERIFY(editor.footprint().pads[0].offset != before.offset);
        QCOMPARE(editor.footprint().pads[0].outline, after.outline);
        // With Alt: a click on a corner takes it away, a click on a side puts one there.
        {
            const ctrleda::core::Pad pad = editor.footprint().pads[0];
            const std::vector<Point> now = ctrleda::core::padCorners(editor.footprint(), pad, 0);
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->toScreen(now[5]).toPoint());
            QCOMPARE(editor.footprint().pads[0].outline.size(), std::size_t{7});
            QCOMPARE(editor.footprint().pads[0].outline[5], pad.outline[6]);
            QCOMPARE(editor.footprint().pads[0].offset, pad.offset);  // nothing moved
            const std::vector<Point> seven = ctrleda::core::padCorners(editor.footprint(), editor.footprint().pads[0], 0);
            const Point half{(seven[0].x + seven[1].x) / 2, (seven[0].y + seven[1].y) / 2};
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->toScreen(half).toPoint());
            QCOMPARE(editor.footprint().pads[0].outline.size(), std::size_t{8});
            const Point added = ctrleda::core::padCorners(editor.footprint(), editor.footprint().pads[0], 0)[1];
            QVERIFY(std::abs(toMm(added.x) - toMm(half.x)) < 0.06);
            QVERIFY(std::abs(toMm(added.y) - toMm(half.y)) < 0.06);
            QCOMPARE(editor.footprint().pads[0].offset, pad.offset);
        }
    }

    void aLengthFieldShowsTheChosenUnitsAndKeepsMillimetres() {
        LengthBox::setUnits("mil");
        LengthBox mils;
        mils.setRange(-2000, 2000);
        mils.setValue(2.54);
        QCOMPARE(mils.text(), mils.locale().toString(100.0, 'f', 2) + " mil");
        // Typed in mils, read in millimetres.
        mils.findChild<QLineEdit*>()->setText("50 mil");
        mils.interpretText();
        QVERIFY(std::abs(mils.value() - 1.27) < 1e-9);
        LengthBox::setUnits("in");
        LengthBox inches;
        inches.setRange(-2000, 2000);
        inches.setValue(25.4);
        QCOMPARE(inches.text(), inches.locale().toString(1.0, 'f', 5) + " in");
        QCOMPARE(mils.suffix(), QString(" mil"));  // a field keeps the units it was made with
        LengthBox::setUnits("mm");
        LengthBox plain;
        plain.setValue(0.2);
        QCOMPARE(plain.text(), plain.locale().toString(0.2, 'f', 3) + " mm");
        plain.findChild<QLineEdit*>()->setText("0,35");
        plain.interpretText();
        QVERIFY(std::abs(plain.value() - 0.35) < 1e-9);
    }

    void aKeepoutAreaIsDrawnCornerByCornerAndDeletedOnItsOwn() {
        ctrleda::mcp::Session session;
        session.board = sample();
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Keepout);
        // Two corners are no area yet.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 18, 2));
        QTest::keyClick(&view, Qt::Key_Return);
        QVERIFY(session.board.keepouts.empty());
        // Four corners, one taken back, Enter closes the triangle.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 18, 2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 18, 5));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 5));
        QTest::keyClick(&view, Qt::Key_Backspace);
        QTest::keyClick(&view, Qt::Key_Return);
        QCOMPARE(session.board.keepouts.size(), std::size_t{1});
        QCOMPARE(session.board.keepouts[0].outline.size(), std::size_t{3});
        QCOMPARE(session.board.keepouts[0].layer, -1);
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::Keepout);
        // A second one; then the first is picked by its edge and deleted alone.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 15));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 18, 15));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 18, 18));
        QTest::keyClick(&view, Qt::Key_Return);
        QCOMPARE(session.board.keepouts.size(), std::size_t{2});
        view.setTool(BoardView::Tool::Select);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 15, 2));
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::Keepout);
        QCOMPARE(view.selection().index, 0);
        view.deleteSelected();
        QCOMPARE(session.board.keepouts.size(), std::size_t{1});
        QVERIFY(session.board.keepouts[0].outline[0].y > fromMm(10));
        QVERIFY(session.undo());
        QCOMPARE(session.board.keepouts.size(), std::size_t{2});
    }

    void aDifferentialPairIsLaidInOneStroke() {
        // Two parts with the pads of a pair 1 mm apart, 20 mm from each other, the second one 4 mm higher.
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(40), fromMm(20));
        const int p = board.addNet("USB_DP"), n = board.addNet("USB_DM");
        board.rules.clearance = fromMm(0.15);
        board.rules.diffPairGap = fromMm(0.15);
        board.rules.trackWidth = fromMm(0.2);
        const auto part = [&](const char* reference, double x, double y) {
            Footprint footprint;
            footprint.reference = reference;
            footprint.position = {fromMm(x), fromMm(y)};
            Pad plus, minus;
            plus.name = "1";
            plus.offset = {0, fromMm(0.5)};
            plus.width = plus.height = fromMm(0.5);
            plus.net = p;
            minus = plus;
            minus.name = "2";
            minus.offset = {0, -fromMm(0.5)};
            minus.net = n;
            footprint.pads = {plus, minus};
            board.footprints.push_back(footprint);
        };
        part("J1", 8, 6);
        part("U1", 30, 10);
        BoardView view(session);
        view.resize(1000, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Pair);
        // A click on nothing of a pair starts nothing.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 20, 15));
        QVERIFY(!view.layingPair());
        // From the positive pad of J1: the line starts between the two pads.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 6.5));
        QVERIFY(view.layingPair());
        QVERIFY(board.tracks.empty());
        QTest::mouseMove(&view, at(view, 15, 6));
        QVERIFY(!view.grab().isNull());   // the next piece is shown
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 15, 6));
        // Two stubs from the pads and one piece each.
        QCOMPARE(board.tracks.size(), std::size_t(4));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 19, 10));   // up at 45 degrees
        QCOMPARE(board.tracks.size(), std::size_t(6));
        // A corner taken back, and laid again.
        QTest::keyClick(&view, Qt::Key_Backspace);
        QCOMPARE(board.tracks.size(), std::size_t(4));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 19, 10));
        // A turn straight back is refused and nothing changes.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 16, 7));
        QCOMPARE(board.tracks.size(), std::size_t(6));
        QVERIFY(view.layingPair());
        // A click on a pad of U1 ends between its two pads, with a stub to each.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 30, 9.5));
        QVERIFY(!view.layingPair());
        QCOMPARE(board.tracks.size(), std::size_t(10));
        // The positive track is the upper one, as its pads are; every track is of one of the two nets.
        int plus = 0, minus = 0;
        for (const ctrleda::core::Track& track : board.tracks) {
            QCOMPARE(track.width, fromMm(0.2));
            (track.net == p ? plus : minus) += 1;
            QVERIFY(track.net == p || track.net == n);
        }
        QCOMPARE(plus, 5);
        QCOMPARE(minus, 5);
        // Both nets are whole and nothing breaks a rule; where they run side by side the gap is the one of the rules.
        const ctrleda::drc::Report report = ctrleda::drc::check(board);
        for (const ctrleda::drc::Violation& violation : report.violations) {
            QVERIFY2(violation.type != "clearance" && violation.type != "short" && violation.type != "unconnected" && violation.type != "diff_pair_gap",
                     violation.message.c_str());
        }
        QVERIFY(ctrleda::core::findAirwires(board).empty());
        const std::vector<ctrleda::core::DiffPair> pairs = ctrleda::core::findDiffPairs(board);
        QVERIFY(ctrleda::core::diffPairCoupling(board, pairs[0], fromMm(0.15)).coupled > 15e6);
        if (qEnvironmentVariableIsSet("CTRLEDA_TEST_KEEP")) ctrleda::io::saveBoard(board, qEnvironmentVariable("CTRLEDA_TEST_KEEP").toStdString());
        // One step back takes the whole stroke away.
        QVERIFY(session.undo());
        QVERIFY(board.tracks.empty());

        // A via for each of the two tracks, and on on the back.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 6.5));
        QTest::keyClick(&view, Qt::Key_V);                 // nothing laid yet: no vias
        QVERIFY(board.vias.empty());
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 16, 6));
        QTest::keyClick(&view, Qt::Key_V);
        QCOMPARE(board.vias.size(), std::size_t(2));
        QCOMPARE(view.activeLayer(), 1);
        QCOMPARE(board.vias[0].net, p);
        QCOMPARE(board.vias[1].net, n);
        QVERIFY(board.vias[0].position.y > board.vias[1].position.y);   // the positive one on the side of its track
        // Far enough apart for the rules: their copper and their holes.
        const double between = std::hypot(static_cast<double>(board.vias[0].position.x - board.vias[1].position.x),
                                          static_cast<double>(board.vias[0].position.y - board.vias[1].position.y));
        QVERIFY(between >= static_cast<double>(board.vias[0].diameter + board.rules.clearance));
        const std::size_t front = board.tracks.size();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 24, 6));
        QVERIFY(board.tracks.size() > front);
        for (std::size_t i = front; i < board.tracks.size(); ++i) QCOMPARE(board.tracks[i].layer, 1);
        for (std::size_t i = 0; i < front; ++i) QCOMPARE(board.tracks[i].layer, 0);
        // Backspace takes back only what is on the back; the vias and the front stay.
        QTest::keyClick(&view, Qt::Key_Backspace);
        QCOMPARE(board.tracks.size(), front);
        QCOMPARE(board.vias.size(), std::size_t(2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 24, 6));
        QTest::keyClick(&view, Qt::Key_Escape);
        // Each net is one conductor from its pad through its via to the end on the back, and no rule is broken.
        for (const ctrleda::drc::Violation& violation : ctrleda::drc::check(board).violations) {
            QVERIFY2(violation.type != "clearance" && violation.type != "short" && violation.type != "hole_to_hole",
                     violation.message.c_str());
        }
        {
            const ctrleda::core::Connectivity joined = ctrleda::core::findConnectivity(board);
            std::map<int, std::set<int>> groups;   // net -> groups of its tracks and vias
            for (std::size_t i = 0; i < joined.items.size(); ++i) {
                if (joined.items[i].kind != ctrleda::core::CopperItem::Kind::Pad) groups[joined.items[i].net].insert(joined.group[i]);
            }
            QCOMPARE(groups[p].size(), std::size_t(1));
            QCOMPARE(groups[n].size(), std::size_t(1));
        }
        if (qEnvironmentVariableIsSet("CTRLEDA_TEST_KEEP")) ctrleda::io::saveBoard(board, (qEnvironmentVariable("CTRLEDA_TEST_KEEP") + ".via.ctrlboard").toStdString());
        QVERIFY(session.undo());
        QVERIFY(board.tracks.empty());
        QVERIFY(board.vias.empty());

        // Its class asks for 90 ohm between the two and 50 ohm each: the pair is laid as wide and as far apart as that takes.
        {
            ctrleda::core::NetClass usb;
            usb.name = "USB";
            usb.patterns = {"USB_*"};
            usb.impedance = 50;
            usb.diffImpedance = 90;
            board.rules.classes.push_back(usb);
            const Coord width = board.trackWidthOn(p, 0), gap = ctrleda::core::pairGapOn(board, p, n, 0, width);
            QVERIFY(width != fromMm(0.2) && gap != fromMm(0.15));
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 6.5));
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 20, 6));
            QTest::keyClick(&view, Qt::Key_Escape);
            const ctrleda::core::Track& plus = board.tracks[1];    // after the stub from its pad
            const ctrleda::core::Track& minus = board.tracks[3];
            QCOMPARE(plus.width, width);
            QCOMPARE(minus.width, width);
            QCOMPARE(plus.a.y - minus.a.y, gap + width);
            for (const ctrleda::drc::Violation& violation : ctrleda::drc::check(board).violations) {
                QVERIFY2(violation.type != "diff_pair_gap" && violation.type != "impedance", violation.message.c_str());
            }
            QVERIFY(session.undo());
            board.rules.classes.clear();
        }

        // Esc ends a stroke that reached no pad and keeps what was laid.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 5.5));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 14, 6));
        QTest::keyClick(&view, Qt::Key_Escape);
        QVERIFY(!view.layingPair());
        QCOMPARE(board.tracks.size(), std::size_t(4));
        QCOMPARE(view.tool(), BoardView::Tool::Pair);
        // From pads to pads with a single click: straight, slanted, straight, square to the pads at both ends.
        QTest::keyClick(&view, Qt::Key_Escape);
        board.tracks.clear();
        board.vias.clear();
        view.boardChanged();
        view.setTool(BoardView::Tool::Pair);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 6.5));
        QVERIFY(view.layingPair());
        QTest::mouseMove(&view, at(view, 20, 8));
        QTest::mouseMove(&view, at(view, 30, 10.5));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 30, 10.5));
        QVERIFY(!view.layingPair());
        QVERIFY(findAirwires(board).empty());
        QVERIFY(std::any_of(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return t.a.y != t.b.y && t.a.x != t.b.x; }));
        QVERIFY(board.tracks.size() >= 10);   // a stub, three pieces and a stub each
        for (const ctrleda::drc::Violation& violation : ctrleda::drc::check(board).violations) {
            QVERIFY2(violation.type != "clearance" && violation.type != "short", violation.message.c_str());
        }
    }

    void aPairDrawnByHandGoesRoundWhatIsInItsWayAndTakesBlindVias() {
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(40), fromMm(20));
        const int p = board.addNet("USB_DP"), n = board.addNet("USB_DM"), gnd = board.addNet("GND");
        board.rules.clearance = fromMm(0.15);
        board.rules.diffPairGap = fromMm(0.15);
        board.rules.trackWidth = fromMm(0.2);
        Footprint connector;
        connector.reference = "J1";
        connector.position = {fromMm(8), fromMm(6)};
        Pad plus;
        plus.name = "1";
        plus.offset = {0, fromMm(0.5)};
        plus.width = plus.height = fromMm(0.5);
        plus.net = p;
        Pad minus = plus;
        minus.name = "2";
        minus.offset = {0, -fromMm(0.5)};
        minus.net = n;
        connector.pads = {plus, minus};
        board.footprints.push_back(connector);
        // A pad of another net right in the way: it cannot be pushed aside.
        Footprint post;
        post.reference = "TP1";
        post.position = {fromMm(15), fromMm(6)};
        Pad block;
        block.name = "1";
        block.width = block.height = fromMm(1.5);
        block.net = gnd;
        post.pads = {block};
        board.footprints.push_back(post);
        BoardView view(session);
        view.resize(1000, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Pair);
        QVERIFY(view.walkAround());
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 6.5));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 22, 6));
        QVERIFY(view.layingPair());
        QVERIFY(board.tracks.size() > 4);   // more corners than a straight piece
        for (const ctrleda::drc::Violation& violation : ctrleda::drc::check(board).violations) {
            QVERIFY2(violation.type != "clearance" && violation.type != "short", violation.message.c_str());
        }
        // Both tracks reach the cursor (each a little to its side of the line).
        for (const int net : {p, n}) {
            Coord furthest = 0;
            for (const ctrleda::core::Track& t : board.tracks) {
                if (t.net == net) furthest = std::max({furthest, t.a.x, t.b.x});
            }
            QVERIFY(std::abs(furthest - fromMm(22)) <= fromMm(0.3));
        }
        QTest::keyClick(&view, Qt::Key_Escape);
        QVERIFY(session.undo());
        QVERIFY(board.tracks.empty());
        // Without walking around the piece goes straight and the rule check shows the pad in the way.
        view.setWalkAround(false);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 6.5));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 22, 6));
        QCOMPARE(board.tracks.size(), std::size_t(4));
        QTest::keyClick(&view, Qt::Key_Escape);
        QVERIFY(session.undo());
        view.setWalkAround(true);

        // On four layers with a blind span from the front to In1: a change of layer while laying the pair
        // sets two blind vias, the pair goes on on In1.
        board.copperLayers = 4;
        board.rules.viaSpans = {{0, 1}};
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 6.5));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 6));
        view.changeLayer(1);
        QCOMPARE(board.vias.size(), std::size_t(2));
        QCOMPARE(view.activeLayer(), 1);
        for (const ctrleda::core::Via& via : board.vias) {
            QVERIFY(ctrleda::core::viaOnLayer(board, via, 0));
            QVERIFY(ctrleda::core::viaOnLayer(board, via, 1));
            QVERIFY(!ctrleda::core::viaOnLayer(board, via, 3));
        }
        QTest::keyClick(&view, Qt::Key_Escape);
        QVERIFY(session.undo());
        QVERIFY(board.vias.empty());
        // Shift+V: to the next layer only, though the rules list no such span... the vias join two layers.
        board.rules.viaSpans.clear();
        view.setActiveLayer(0);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 6.5));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 6));
        view.viaWhileDrawing(true);
        QCOMPARE(board.vias.size(), std::size_t(2));
        QCOMPARE(view.activeLayer(), 1);
        QVERIFY(!ctrleda::core::viaOnLayer(board, board.vias[0], 2));
        // The plain V: through vias, to the back.
        QTest::keyClick(&view, Qt::Key_Escape);
        QVERIFY(session.undo());
        view.setActiveLayer(0);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 6.5));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 6));
        view.viaWhileDrawing(false);
        QCOMPARE(view.activeLayer(), 3);
        QVERIFY(ctrleda::core::viaOnLayer(board, board.vias[0], 2));
        QTest::keyClick(&view, Qt::Key_Escape);
    }

    void aTrackJoinsPadsThatHaveNoNetAsInKicad() {
        // Parts put on the board without a schematic: their pads belong to no net. A track from one to
        // the other still goes, and the two pads and the track get a net of their own.
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(30), fromMm(20));
        board.footprints = {chip("R1", 8, 10), chip("J1", 22, 10)};
        const std::size_t netsBefore = board.nets.size();
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Route);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8.8, 10));    // R1 pad 2
        QVERIFY(view.isRouting());
        const int net = board.footprints[0].pads[1].net;
        QVERIFY(net > 0);
        QCOMPARE(board.nets[static_cast<std::size_t>(net)].name, std::string("Net-(R1-Pad2)"));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 21.2, 10));   // J1 pad 1
        QVERIFY(!board.tracks.empty());
        QCOMPARE(board.footprints[1].pads[0].net, net);
        for (const Track& track : board.tracks) QCOMPARE(track.net, net);
        QVERIFY(!view.isRouting());                       // ended on the pad
        QCOMPARE(board.footprints[0].pads[0].net, 0);     // the other pads are left as they were
        QCOMPARE(board.footprints[1].pads[1].net, 0);
        QCOMPARE(board.nets.size(), netsBefore + 1);

        // A second track from the other pad of R1 to a pad that has a net takes that net.
        board.footprints[1].pads[1].net = board.addNet("+5V");
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 7.2, 10));    // R1 pad 1: a new net
        const int second = board.footprints[0].pads[0].net;
        QVERIFY(second > 0 && second != net);
        QTest::keyClick(&view, Qt::Key_Escape);
        // Ctrl+Z takes the track and the nets given back, one step at a time.
        QVERIFY(session.undo());
        QCOMPARE(board.footprints[0].pads[0].net, 0);
        QVERIFY(session.undo());
        QVERIFY(board.tracks.empty());
        QCOMPARE(board.footprints[0].pads[1].net, 0);
        QCOMPARE(board.footprints[1].pads[0].net, 0);
    }

    void aTrackDrawnThroughAnAreaTakesItsTrackWidthThere() {
        ctrleda::mcp::Session session;
        session.board = sample();
        Board& board = session.board;
        board.ruleAreas.push_back({"fine", -1, {{fromMm(11), fromMm(8)}, {fromMm(14), fromMm(8)}, {fromMm(14), fromMm(12)}, {fromMm(11), fromMm(12)}}, 0, 0, fromMm(0.1)});
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Route);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8.8, 10));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 16, 10));
        // Up to the area, through it narrow, and on.
        QCOMPARE(board.tracks.size(), std::size_t(3));
        QCOMPARE(board.tracks[0].width, board.rules.trackWidth);
        QCOMPARE(board.tracks[0].b, (Point{fromMm(11), fromMm(10)}));
        QCOMPARE(board.tracks[1].width, fromMm(0.1));
        QCOMPARE(board.tracks[1].b, (Point{fromMm(14), fromMm(10)}));
        QCOMPARE(board.tracks[2].width, board.rules.trackWidth);
        QCOMPARE(board.tracks[2].b, (Point{fromMm(16), fromMm(10)}));
        // The window of the area shows and sets that width.
        const auto fill = [](std::function<void(QDialog*)> change) {
            QTimer::singleShot(0, [change] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                change(dialog);
                dialog->accept();
            });
        };
        fill([](QDialog* dialog) {
            QCOMPARE(dialog->findChild<QDoubleSpinBox*>(QStringLiteral("trackWidth"))->value(), 0.1);
            dialog->findChild<QDoubleSpinBox*>(QStringLiteral("trackWidth"))->setValue(0.15);
        });
        QVERIFY(properties::editRuleArea(nullptr, session, 0));
        QCOMPARE(board.ruleAreas[0].trackWidth, fromMm(0.15));
    }

    void aKeepoutAreaMayLetTracksOrViasThrough() {
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(30), fromMm(20));
        Keepout area;
        area.outline = {{fromMm(5), fromMm(5)}, {fromMm(10), fromMm(5)}, {fromMm(10), fromMm(10)}};
        board.keepouts.push_back(area);
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* copper = dialog->findChild<QCheckBox*>(QStringLiteral("copper"));
            auto* tracks = dialog->findChild<QCheckBox*>(QStringLiteral("tracks"));
            auto* vias = dialog->findChild<QCheckBox*>(QStringLiteral("vias"));
            QVERIFY(copper && tracks && vias);
            QVERIFY(tracks->isChecked() && vias->isChecked());
            tracks->setChecked(false);
            copper->setChecked(false);
            QVERIFY(!vias->isEnabled());   // only with copper
            copper->setChecked(true);
            QVERIFY(vias->isEnabled());
            dialog->accept();
        });
        QVERIFY(properties::editKeepout(nullptr, session, 0));
        QVERIFY(board.keepouts[0].copper);
        QVERIFY(!board.keepouts[0].keepsTracks());
        QVERIFY(board.keepouts[0].keepsVias());
    }

    void aTrackLeavesAPadNarrowedBetweenCloseNeighbours() {
        // Three tall pads 0.5 mm apart; the track of the middle one is 0.6 wide and has no room between the other two.
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(20), fromMm(20));
        board.rules.clearance = fromMm(0.1);
        board.rules.trackWidth = fromMm(0.6);
        board.rules.minTrackWidth = fromMm(0.1);
        const int nets[3] = {board.addNet("L"), board.addNet("M"), board.addNet("R")};
        Footprint chip;
        chip.reference = "U1";
        chip.position = {fromMm(10), fromMm(5)};
        for (int i = 0; i < 3; ++i) {
            Pad pad;
            pad.name = std::to_string(i + 1);
            pad.offset = {fromMm(0.5 * (i - 1)), 0};
            pad.width = fromMm(0.25);
            pad.height = fromMm(1.6);
            pad.net = nets[i];
            chip.pads.push_back(pad);
        }
        board.footprints.push_back(chip);
        BoardView view(session);
        view.resize(900, 900);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Route);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 10, 5));
        QTest::mouseMove(&view, at(view, 10, 9));
        QVERIFY(!view.grab().isNull());
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 10, 9));
        // A narrow piece out of the pad, then the full width.
        QCOMPARE(board.tracks.size(), std::size_t(2));
        QCOMPARE(board.tracks[0].a, (Point{fromMm(10), fromMm(5)}));
        QCOMPARE(board.tracks[0].width, fromMm(0.1));
        QCOMPARE(board.tracks[1].width, fromMm(0.6));
        QCOMPARE(board.tracks[0].b, board.tracks[1].a);
        QVERIFY(board.tracks[0].b.y > fromMm(5.8) && board.tracks[0].b.y <= fromMm(6.3));
        QCOMPARE(board.tracks[1].b, (Point{fromMm(10), fromMm(9)}));
        for (const ctrleda::drc::Violation& violation : ctrleda::drc::check(board).violations) {
            QVERIFY2(violation.type != "clearance" && violation.type != "short" && violation.type != "track_width", violation.message.c_str());
        }
        if (qEnvironmentVariableIsSet("CTRLEDA_TEST_KEEP")) ctrleda::io::saveBoard(board, (qEnvironmentVariable("CTRLEDA_TEST_KEEP") + ".neck.ctrlboard").toStdString());
        // The next piece, in the open, is of the full width again.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 14, 9));
        QCOMPARE(board.tracks.back().width, fromMm(0.6));
    }

    void cornersBecomeArcsWhileRoutingWithCtrlSlash() {
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(30), fromMm(30));
        board.rules.trackWidth = fromMm(0.25);
        const int net = board.addNet("S");
        Footprint part;
        part.reference = "TP1";
        part.position = {fromMm(5), fromMm(5)};
        Pad pad;
        pad.name = "1";
        pad.width = pad.height = fromMm(1);
        pad.net = net;
        part.pads.push_back(pad);
        board.footprints.push_back(part);
        BoardView view(session);
        view.resize(900, 900);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Route);
        QSignalSpy switched(&view, &BoardView::arcCornersChanged);
        QTest::keyClick(&view, Qt::Key_Slash, Qt::ControlModifier);
        QVERIFY(view.arcCorners());
        QCOMPARE(switched.count(), 1);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 5, 5));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 15, 5));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 15, 15));
        // The corner at (15, 5) is an arc between the two straight pieces; the ends stay.
        const auto arcs = std::count_if(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return t.bow != 0; });
        QCOMPARE(static_cast<int>(arcs), 1);
        QVERIFY(std::none_of(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return t.a == Point{fromMm(15), fromMm(5)} || t.b == Point{fromMm(15), fromMm(5)}; }));
        QVERIFY(std::any_of(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return t.b == Point{fromMm(15), fromMm(15)}; }));
        // Off again: the next corner stays sharp.
        QTest::keyClick(&view, Qt::Key_Slash, Qt::ControlModifier);
        QVERIFY(!view.arcCorners());
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 25, 15));
        QVERIFY(std::any_of(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return t.a == Point{fromMm(15), fromMm(15)}; }));
    }

    void aTrackOfAnImpedanceClassIsDrawnAsWideAsItsLayerAsks() {
        ctrleda::mcp::Session session;
        session.board = sample();
        session.board.copperLayers = 4;
        Board& board = session.board;
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Route);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8.8, 10));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 11, 10));
        QVERIFY(!board.tracks.empty());
        const int net = board.tracks.back().net;
        QCOMPARE(board.tracks.back().width, board.rules.trackWidth);
        // Its class now asks for 50 ohm: the next piece is as wide as that takes on the front...
        ctrleda::core::NetClass controlled;
        controlled.name = "Z50";
        controlled.patterns = {board.nets[static_cast<std::size_t>(net)].name};
        controlled.impedance = 50;
        board.rules.classes.push_back(controlled);
        const Coord front = ctrleda::core::widthForImpedance(board, 0, 50), inner = ctrleda::core::widthForImpedance(board, 1, 50);
        QVERIFY(front > 0 && inner > 0 && front != inner);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 13, 10));
        QCOMPARE(board.tracks.back().width, front);
        // ...and after a via to In1, as wide as it takes there.
        QTest::keyClick(&view, Qt::Key_V, Qt::ShiftModifier);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 15, 10));
        QCOMPARE(board.tracks.back().layer, 1);
        QCOMPARE(board.tracks.back().width, inner);
        QVERIFY(!view.grab().isNull());
    }

    void cornersOfTracksAreRoundedFromTheMenu() {
        MainWindow window;
        Board& board = window.session().board;
        board = Board{};
        board.setRectangularOutline(fromMm(40), fromMm(30));
        const int a = board.addNet("A");
        board.tracks.push_back({a, 0, {fromMm(5), fromMm(5)}, {fromMm(20), fromMm(5)}, fromMm(0.25)});
        board.tracks.push_back({a, 0, {fromMm(20), fromMm(5)}, {fromMm(20), fromMm(20)}, fromMm(0.25)});
        window.session().notify();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QAction* round = window.findChild<QAction*>("cmd:Round Track Corners...");
        QVERIFY(round);
        const std::size_t steps = window.session().undoStack.size();
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->setDoubleValue(2.0);
            dialog->accept();
        });
        round->trigger();
        QCOMPARE(board.tracks.size(), std::size_t(2 + 1));   // the two shortened, the arc one track
        QCOMPARE(std::count_if(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return t.bow != 0; }), 1);
        QVERIFY(std::none_of(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return t.a == Point{fromMm(20), fromMm(5)} || t.b == Point{fromMm(20), fromMm(5)}; }));
        QCOMPARE(window.session().undoStack.size(), steps + 1);
    }

    void aRouteIsAddedToAGroupAndTakenOutFromTheMenu() {
        MainWindow window;
        Board& board = window.session().board;
        board = Board{};
        board.setRectangularOutline(fromMm(40), fromMm(30));
        const int a = board.addNet("A");
        for (const char* reference : {"R1", "R2"}) {
            Footprint footprint;
            footprint.reference = reference;
            footprint.position = {fromMm(reference[1] == '1' ? 5 : 15), fromMm(5)};
            board.footprints.push_back(footprint);
        }
        board.tracks.push_back({a, 0, {fromMm(5), fromMm(15)}, {fromMm(20), fromMm(15)}, fromMm(0.25)});
        board.tracks.push_back({a, 0, {fromMm(20), fromMm(15)}, {fromMm(20), fromMm(25)}, fromMm(0.25)});
        board.vias.push_back({a, {fromMm(30), fromMm(25)}, fromMm(0.6), fromMm(0.3)});
        window.session().notify();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* view = window.findChild<BoardView*>();
        QAction* add = window.findChild<QAction*>("cmd:Add to a Group...");
        QAction* ungroup = window.findChild<QAction*>("cmd:Ungroup");
        QVERIFY(view && add && ungroup);
        // No group yet: nothing changes.
        view->select({BoardView::Selection::Kind::Track, 0});
        add->trigger();
        QCOMPARE(board.tracks[0].group, 0);
        const int group = board.freeGroup();
        board.footprints[0].group = board.footprints[1].group = group;
        window.session().notify();
        const std::size_t steps = window.session().undoStack.size();
        view->select({BoardView::Selection::Kind::Track, 0});
        add->trigger();
        QCOMPARE(board.tracks[0].group, group);
        QCOMPARE(board.tracks[1].group, group);   // the rest of the route came along
        QCOMPARE(window.session().undoStack.size(), steps + 1);
        view->select({BoardView::Selection::Kind::Via, 0});
        add->trigger();
        QCOMPARE(board.vias[0].group, group);
        // Ungroup with a track selected takes its route out; the footprints stay a group.
        view->select({BoardView::Selection::Kind::Track, 1});
        ungroup->trigger();
        QCOMPARE(board.tracks[0].group, 0);
        QCOMPARE(board.tracks[1].group, 0);
        QCOMPARE(board.vias[0].group, group);
        QCOMPARE(board.footprints[0].group, group);
        view->select({BoardView::Selection::Kind::Via, 0});
        ungroup->trigger();
        QCOMPARE(board.vias[0].group, 0);
    }

    void theKeysWhileDrawingAreCommandsThatKeepToTheDrawing() {
        MainWindow window;
        window.session().board = sample();
        window.session().notify();
        window.resize(1300, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.activateWindow();
        auto* view = window.findChild<BoardView*>();
        QAction* finish = window.findChild<QAction*>("cmd:Finish Drawing");
        QAction* back = window.findChild<QAction*>("cmd:Take Back the Last Piece");
        QAction* corner = window.findChild<QAction*>("cmd:Switch the Corner of the Wire");
        QVERIFY(view && finish && back && corner);
        QCOMPARE(finish->shortcut(), QKeySequence(Qt::Key_Return));
        QCOMPARE(back->shortcut(), QKeySequence(Qt::Key_Backspace));
        QCOMPARE(corner->shortcut(), QKeySequence(Qt::Key_Slash));
        // Only while the board or the schematic has the keyboard: fields of the panels keep Enter and Backspace.
        QCOMPARE(back->shortcutContext(), Qt::WidgetWithChildrenShortcut);
        QVERIFY(view->actions().contains(back));
        view->setFocus();
        QSignalSpy backs(back, &QAction::triggered), finishes(finish, &QAction::triggered);
        Board& board = window.session().board;
        view->setAreaKind(BoardView::AreaKind::Cutout);
        view->setTool(BoardView::Tool::Keepout);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 12, 2));
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 18, 2));
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 30, 2));   // a corner too far
        QTest::keyClick(view, Qt::Key_Backspace);
        QCOMPARE(backs.count(), 1);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 18, 5));
        QTest::keyClick(view, Qt::Key_Return);
        QCOMPARE(finishes.count(), 1);
        QCOMPARE(board.cutouts.size(), std::size_t{1});
        QCOMPARE(board.cutouts[0].size(), std::size_t{3});
        QVERIFY(std::none_of(board.cutouts[0].begin(), board.cutouts[0].end(), [](const Point& p) { return p.x > fromMm(25); }));  // taken back
        // Given another key, the command goes by it; Enter on the board still finishes as before.
        finish->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_J));
        view->setTool(BoardView::Tool::Keepout);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 12, 15));
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 18, 15));
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 18, 18));
        QTest::keyClick(view, Qt::Key_J, Qt::ControlModifier);
        QCOMPARE(board.cutouts.size(), std::size_t{2});
        QVERIFY(!view->finishDrawing());   // nothing drawn now
        QVERIFY(!view->stepBack());
    }

    void anotherProgramRoutesTheBoard() {
#ifdef Q_OS_WIN
        QSKIP("the stand-in for the router is a shell script");
#endif
        MainWindow window;
        Board& board = window.session().board;
        board = Board{};
        board.setRectangularOutline(fromMm(40), fromMm(20));
        board.addNet("SIG");
        window.session().notify();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        // A stand-in for a router: reads the design, prints a line and writes a session with one track.
        QTemporaryDir folder;
        const QString script = folder.filePath("router.sh");
        QFile file(script);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("grep -q '(pcb' \"$1\" || exit 3\necho routing SIG\n[ \"$2\" = none ] && exit 5\n"
                   "echo '(session b (routes (resolution um 10) (network_out (net SIG (wire (path F.Cu 2500 50000 100000 300000 100000))))))' > \"$2\"\n");
        file.close();
        QAction* route = window.findChild<QAction*>("cmd:Route with an External Router...");
        QVERIFY(route);
        QString taken, refused, missing, printed;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("externalRouter");
            QVERIFY(dialog);
            auto* command = dialog->findChild<QLineEdit*>("command");
            auto* start = dialog->findChild<QPushButton*>("start");
            auto* state = dialog->findChild<QLabel*>("state");
            command->setText(QStringLiteral("no-such-router-here {dsn}"));
            start->click();
            QTRY_VERIFY(start->isEnabled());
            missing = state->text();
            command->setText(QStringLiteral("sh \"%1\" {dsn} none").arg(script));
            start->click();
            QTRY_VERIFY(start->isEnabled());
            refused = state->text();
            QCOMPARE(board.tracks.size(), std::size_t(0));
            command->setText(QStringLiteral("sh \"%1\" {dsn} {ses}").arg(script));
            start->click();
            QTRY_VERIFY(start->isEnabled());
            taken = state->text();
            printed = dialog->findChild<QPlainTextEdit*>("log")->toPlainText();
            dialog->accept();
        });
        route->trigger();
        QVERIFY2(missing.contains("could not be started"), qPrintable(missing));
        QVERIFY2(refused.contains("(code 5)"), qPrintable(refused));
        QVERIFY2(taken.contains("1 tracks"), qPrintable(taken));
        QVERIFY(printed.contains("routing SIG"));
        QCOMPARE(board.tracks.size(), std::size_t(1));
        QCOMPARE(board.tracks[0].b.x, fromMm(30));
        QVERIFY(window.session().undo());
        QCOMPARE(board.tracks.size(), std::size_t(0));
        QSettings().remove("externalRouter/command");
    }

    void aPairIsFoldedWithTheMouseAndPushesOthersAside() {
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(50), fromMm(30));
        const int p = board.addNet("USB_P"), n = board.addNet("USB_N"), other = board.addNet("X");
        board.tracks.push_back({p, 0, {fromMm(5), fromMm(15)}, {fromMm(45), fromMm(15)}, fromMm(0.2)});
        board.tracks.push_back({n, 0, {fromMm(5), fromMm(14.6)}, {fromMm(45), fromMm(14.6)}, fromMm(0.2)});
        board.tracks.push_back({other, 0, {fromMm(3), fromMm(16.2)}, {fromMm(47), fromMm(16.2)}, fromMm(0.2)});
        BoardView view(session);
        view.resize(1000, 700);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.setFocus();
        QStringList hints;
        connect(&view, &BoardView::hint, [&](const QString& text) { hints << text; });
        view.setTool(BoardView::Tool::Tune);
        view.setTuneTarget(p, fromMm(43));
        const auto pairLength = [&] { return (ctrleda::core::netLength(board, p) + ctrleda::core::netLength(board, n)) / 2; };
        // Below, where there is room: both follow the mouse and the other track stays.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 20, 15));
        QVERIFY(view.isTuning());
        QTest::mouseMove(&view, at(view, 20, 12.5));
        QVERIFY(std::abs(pairLength() - 43e6) < 5000);
        QVERIFY(hints.back().contains(QStringLiteral("USB_P + USB_N")));
        QCOMPARE(std::count_if(board.tracks.begin(), board.tracks.end(), [&](const auto& t) { return t.net == other; }), std::ptrdiff_t(1));
        // Its bumps are arcs; / makes them cut and square ones, then arcs again, and the choice is kept.
        const auto arcs = [&] { return std::count_if(board.tracks.begin(), board.tracks.end(), [](const auto& t) { return t.bow != 0; }); };
        const auto rounded = arcs();
        QVERIFY(rounded > 0);
        if (qEnvironmentVariableIsSet("CTRLEDA_PICTURES")) {
            view.grab().save(qEnvironmentVariable("CTRLEDA_PICTURES") + "/meander-pair.png");
        }
        for (int i = 0; i < 2; ++i) {
            QTest::keyClick(&view, Qt::Key_Slash);
            QCOMPARE(arcs(), std::ptrdiff_t(0));
            QVERIFY(std::abs(pairLength() - 43e6) < 5000);
        }
        QVERIFY(BoardView::meanderCorners() == ctrleda::route::Corners::Square);
        QTest::keyClick(&view, Qt::Key_Slash);
        QCOMPARE(arcs(), rounded);
        QVERIFY(BoardView::meanderCorners() == ctrleda::route::Corners::Round);
        // Above, where the other track runs: it is lifted over the bumps, and Esc puts everything back.
        QTest::mouseMove(&view, at(view, 20, 17));
        QVERIFY(std::abs(pairLength() - 43e6) < 5000);
        QVERIFY(std::count_if(board.tracks.begin(), board.tracks.end(), [&](const auto& t) { return t.net == other; }) > 1);
        QTest::keyClick(&view, Qt::Key_Escape);
        QCOMPARE(board.tracks.size(), std::size_t(3));
        QVERIFY(session.undoStack.empty());
        // With Ctrl the track alone: its partner keeps its length.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::ControlModifier, at(view, 20, 15));
        QTest::mouseMove(&view, at(view, 20, 17));
        QCOMPARE(ctrleda::core::netLength(board, n), 40e6);
        QVERIFY(std::abs(ctrleda::core::netLength(board, p) - 43e6) < 5000);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 20, 17));
        QCOMPARE(session.undoStack.size(), std::size_t(1));
        QVERIFY(session.undo());
        QCOMPARE(board.tracks.size(), std::size_t(3));
    }

    void bothTracksOfAPairAreTunedTogetherFromTheDialog() {
        MainWindow window;
        Board& board = window.session().board;
        board = Board{};
        board.setRectangularOutline(fromMm(60), fromMm(30));
        board.rules.clearance = fromMm(0.15);
        const int p = board.addNet("USB_P"), n = board.addNet("USB_N");
        board.tracks.push_back({p, 0, {fromMm(5), fromMm(10)}, {fromMm(45), fromMm(10)}, fromMm(0.2)});
        board.tracks.push_back({n, 0, {fromMm(5), fromMm(10.35)}, {fromMm(45), fromMm(10.35)}, fromMm(0.2)});
        window.session().notify();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* view = window.findChild<BoardView*>();
        QAction* tune = window.findChild<QAction*>("cmd:Tune Length of the Selected Track...");
        QVERIFY(view && tune);
        view->select({BoardView::Selection::Kind::Track, 0});
        bool seen = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("tuneLength");
            QVERIFY(dialog);
            auto* together = dialog->findChild<QCheckBox*>("pair");
            auto* target = dialog->findChild<QDoubleSpinBox*>("target");
            QVERIFY(together && target);
            QVERIFY(!together->isHidden());
            together->setChecked(true);
            QCOMPARE(target->value(), 40.0);   // the length of the pair
            target->setValue(46);
            seen = true;
            dialog->accept();
        });
        tune->trigger();
        QVERIFY(seen);
        QVERIFY(std::abs(ctrleda::core::netLength(board, p) - 46e6) < 0.03e6);
        QVERIFY(std::abs(ctrleda::core::netLength(board, n) - 46e6) < 0.03e6);
    }

    void aDimensionIsTakenToTheHoleOfAPad() {
        MainWindow window;
        Board& board = window.session().board;
        board = Board{};
        board.setRectangularOutline(fromMm(30), fromMm(20));
        Footprint mount;
        mount.reference = "H1";
        mount.position = {fromMm(10), fromMm(10)};
        Pad ring;
        ring.name = "1";
        ring.width = ring.height = fromMm(3);
        ring.drill = fromMm(2);
        ring.type = PadType::ThroughHole;
        mount.pads = {ring};
        board.footprints.push_back(mount);
        window.session().notify();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QAction* add = window.findChild<QAction*>("cmd:Dimension by Names...");
        QVERIFY(add);
        QTimer::singleShot(0, &window, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto* to = dialog->findChild<QComboBox*>("to");
            auto* toEdge = dialog->findChild<QComboBox*>("toEdge");
            QVERIFY(to && toEdge);
            const int pad = to->findText("H1.1");
            QVERIFY(pad > 0);
            to->setCurrentIndex(pad);
            toEdge->setCurrentIndex(toEdge->findData(QStringLiteral("hole_min")));
            dialog->accept();
        });
        add->trigger();
        QCOMPARE(board.dimensions.size(), std::size_t{1});
        QCOMPARE(board.dimensions[0].to.kind, ctrleda::core::DimAnchor::Kind::Pad);
        QCOMPARE(board.dimensions[0].to.edge, std::string("hole_min"));
        QVERIFY(std::abs(ctrleda::core::measure(board, board.dimensions[0]) - 9.0) < 1e-6);
    }

    void thePanelDialogOffersTabsWithMouseBites() {
        MainWindow window;
        window.session().board.setRectangularOutline(fromMm(20), fromMm(10));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QAction* panel = window.findChild<QAction*>("cmd:Make a Panel...");
        QVERIFY(panel);
        bool seen = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("panel");
            QVERIFY(dialog);
            auto* parting = dialog->findChild<QComboBox*>("parting");
            auto* gap = dialog->findChild<QDoubleSpinBox*>("gap");
            auto* tabWidth = dialog->findChild<QDoubleSpinBox*>("tabWidth");
            auto* bites = dialog->findChild<QDoubleSpinBox*>("biteDrill");
            QVERIFY(parting && gap && tabWidth && bites);
            QCOMPARE(parting->count(), 2);
            QVERIFY(!tabWidth->isEnabled());   // V-cuts first
            QCOMPARE(gap->value(), 0.0);
            parting->setCurrentIndex(1);
            QVERIFY(tabWidth->isEnabled());
            QVERIFY(bites->isEnabled());
            QCOMPARE(gap->value(), 2.0);       // a slot needs room for the cutter
            parting->setCurrentIndex(0);
            QVERIFY(!bites->isEnabled());
            QVERIFY(!bites->isVisible());      // of no use with V-cuts
            // The picture and the size follow what is set; what cannot be made says why.
            auto* size = dialog->findChild<QLabel*>("panelSize");
            auto* ok = dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            QVERIFY(size && dialog->findChild<QWidget*>("panelPicture"));
            QTRY_VERIFY2(size->text().contains("40.00") && size->text().contains("30.00"), qPrintable(size->text()));
            QVERIFY(ok->isEnabled());
            parting->setCurrentIndex(1);
            tabWidth->setValue(20);
            QTRY_VERIFY(!ok->isEnabled());
            QVERIFY(!size->text().isEmpty());
            tabWidth->setValue(5);
            QTRY_VERIFY(ok->isEnabled());
            seen = true;
            dialog->reject();
        });
        panel->trigger();
        QVERIFY(seen);
        // A round board: V-cuts cannot part it, tabs are chosen and V-cuts are not offered.
        std::vector<Point> round;
        for (int k = 0; k < 36; ++k) round.push_back({fromMm(10 + 10 * std::cos(k * M_PI / 18)), fromMm(10 + 10 * std::sin(k * M_PI / 18))});
        window.session().board.outline = round;
        seen = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("panel");
            QVERIFY(dialog);
            auto* parting = dialog->findChild<QComboBox*>("parting");
            QCOMPARE(parting->currentIndex(), 1);
            QVERIFY(dialog->findChild<QDoubleSpinBox*>("tabWidth")->isEnabled());
            auto* model = qobject_cast<QStandardItemModel*>(parting->model());
            QVERIFY(model && !model->item(0)->isEnabled());
            seen = true;
            dialog->reject();
        });
        panel->trigger();
        QVERIFY(seen);
    }

    void layersAndViasHaveCommandsWithKeys() {
        MainWindow window;
        window.session().board = sample();
        window.session().board.copperLayers = 4;
        window.session().board.rules.viaSpans = {{0, 1}};
        window.session().notify();
        window.resize(1300, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        Board& board = window.session().board;
        auto* view = window.findChild<BoardView*>();
        QVERIFY(view);
        QAction* next = window.findChild<QAction*>("cmd:Next Copper Layer");
        QAction* previous = window.findChild<QAction*>("cmd:Previous Copper Layer");
        QAction* back = window.findChild<QAction*>("cmd:Back Copper");
        QAction* frontLayer = window.findChild<QAction*>("cmd:Front Copper");
        QAction* via = window.findChild<QAction*>("cmd:Via While Drawing");
        QVERIFY(next && previous && back && frontLayer && via);
        QCOMPARE(next->shortcut(), QKeySequence(Qt::Key_Plus));
        QCOMPARE(back->shortcut(), QKeySequence(Qt::Key_PageDown));
        QCOMPARE(via->shortcut(), QKeySequence(Qt::Key_V));
        // Not drawing: the layer to work on changes, round the board.
        QCOMPARE(view->activeLayer(), 0);
        next->trigger();
        QCOMPARE(view->activeLayer(), 1);
        previous->trigger();
        previous->trigger();
        QCOMPARE(view->activeLayer(), 3);
        frontLayer->trigger();
        QCOMPARE(view->activeLayer(), 0);
        via->trigger();   // nothing drawn: no via
        QVERIFY(board.vias.empty());
        // Drawing a track: to In1 by the blind via of the rules, to the back by a through via.
        view->setTool(BoardView::Tool::Route);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 8.8, 10));
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 11, 10));
        QVERIFY(!board.tracks.empty());
        next->trigger();
        QCOMPARE(view->activeLayer(), 1);
        QCOMPARE(board.vias.size(), std::size_t(1));
        QCOMPARE(ctrleda::core::viaFirstLayer(board, board.vias[0]), 0);
        QCOMPARE(ctrleda::core::viaLastLayer(board, board.vias[0]), 1);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 13, 10));
        QCOMPARE(board.tracks.back().layer, 1);
        back->trigger();
        QCOMPARE(view->activeLayer(), 3);
        QCOMPARE(board.vias.size(), std::size_t(2));
        QVERIFY(ctrleda::core::viaIsThrough(board, board.vias[1]));
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 15, 10));
        QCOMPARE(board.tracks.back().layer, 3);
    }

    void aClickOnACopperLayerWhileDrawingSetsAViaAcrossSeveralLayers() {
        // Six layers; the maker drills 1-3, 1-2 and 3-4 (front to In2, front to In1, In2 to In3).
        MainWindow window;
        window.session().board = sample();
        window.session().board.copperLayers = 6;
        window.session().board.rules.viaSpans = {{0, 2}, {0, 1}, {2, 3}};
        window.session().notify();
        window.resize(1300, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        Board& board = window.session().board;
        QCOMPARE(ctrleda::core::viaSpanBetween(board, 0, 2), (std::pair<int, int>{0, 2}));
        QCOMPARE(ctrleda::core::viaSpanBetween(board, 1, 0), (std::pair<int, int>{0, 1}));
        QCOMPARE(ctrleda::core::viaSpanBetween(board, 1, 2), (std::pair<int, int>{0, 2}));   // the shortest that holds both
        QCOMPARE(ctrleda::core::viaSpanBetween(board, 3, 5), (std::pair<int, int>{0, 5}));   // none: through
        auto* view = window.findChild<BoardView*>();
        auto* layers = window.findChild<QTreeWidget*>(QStringLiteral("layerList"));
        QVERIFY(view && layers);
        view->setTool(BoardView::Tool::Route);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 8.8, 10));
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 11, 10));
        QVERIFY(!board.tracks.empty());
        // From the front straight to In2: one blind via 1-3.
        layers->setCurrentItem(layers->topLevelItem(2));
        QCOMPARE(view->activeLayer(), 2);
        QCOMPARE(board.vias.size(), std::size_t(1));
        QCOMPARE(ctrleda::core::viaFirstLayer(board, board.vias[0]), 0);
        QCOMPARE(ctrleda::core::viaLastLayer(board, board.vias[0]), 2);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 13, 10));
        QCOMPARE(board.tracks.back().layer, 2);
        // In2 to In3 by the buried 3-4, then to the back: no span holds it, a through via.
        layers->setCurrentItem(layers->topLevelItem(3));
        QCOMPARE(ctrleda::core::viaFirstLayer(board, board.vias[1]), 2);
        QCOMPARE(ctrleda::core::viaLastLayer(board, board.vias[1]), 3);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 15, 10));
        layers->setCurrentItem(layers->topLevelItem(5));
        QCOMPARE(board.vias.size(), std::size_t(3));
        QVERIFY(ctrleda::core::viaIsThrough(board, board.vias[2]));
        QCOMPARE(view->activeLayer(), 5);
        // Backspace takes the last via back and the layer before it.
        QTest::keyClick(view, Qt::Key_Backspace);
        QCOMPARE(board.vias.size(), std::size_t(2));
        QCOMPARE(view->activeLayer(), 3);
        QTest::keyClick(view, Qt::Key_Escape);
        // Not drawing: a click on a layer only chooses it.
        layers->setCurrentItem(layers->topLevelItem(4));
        QCOMPARE(view->activeLayer(), 4);
        QCOMPARE(board.vias.size(), std::size_t(2));
    }

    void aTrackIsFoldedIntoAMeanderWithTheMouse() {
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(40), fromMm(20));
        board.nets = {{""}, {"CLK"}, {"D0"}};
        board.tracks.push_back({1, 0, {fromMm(5), fromMm(10)}, {fromMm(35), fromMm(10)}, fromMm(0.2)});
        board.tracks.push_back({2, 0, {fromMm(5), fromMm(4)}, {fromMm(35), fromMm(4)}, fromMm(0.2)});
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.setFocus();
        QStringList hints;
        connect(&view, &BoardView::hint, [&](const QString& text) { hints << text; });
        view.setTool(BoardView::Tool::Tune);
        view.setTuneTarget(1, fromMm(34));
        QCOMPARE(view.tuneTarget(1), fromMm(34));
        // A click on the track, the mouse 1.5 mm above it near its middle: bumps up to that height, above it.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 20, 10));
        QVERIFY(view.isTuning());
        QTest::mouseMove(&view, at(view, 22, 11.5));
        QVERIFY(std::abs(ctrleda::core::netLength(board, 1) - 34e6) < 2000);
        QVERIFY(hints.back().contains(QStringLiteral("34.000")));
        Coord highest = 0, lowest = fromMm(10);
        for (const ctrleda::core::Track& t : board.tracks) {
            if (t.net != 1) continue;
            highest = std::max({highest, t.a.y, t.b.y});
            lowest = std::min({lowest, t.a.y, t.b.y});
        }
        QCOMPARE(lowest, fromMm(10));
        QVERIFY(highest > fromMm(10.5) && highest <= fromMm(11.5) + 1);
        // Below the track: the bumps go there.
        QTest::mouseMove(&view, at(view, 22, 8.8));
        highest = 0, lowest = fromMm(10);
        for (const ctrleda::core::Track& t : board.tracks) {
            if (t.net != 1) continue;
            highest = std::max({highest, t.a.y, t.b.y});
            lowest = std::min({lowest, t.a.y, t.b.y});
        }
        QCOMPARE(highest, fromMm(10));
        QVERIFY(lowest < fromMm(9.5));
        // Esc drops it, the track is as it was and nothing is to undo.
        QTest::keyClick(&view, Qt::Key_Escape);
        QVERIFY(!view.isTuning());
        QCOMPARE(board.tracks.size(), std::size_t(2));
        QVERIFY(session.undoStack.empty());
        // Again, kept with a second click: one step to undo.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 20, 10));
        QTest::mouseMove(&view, at(view, 15, 11.2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 15, 11.2));
        QVERIFY(!view.isTuning());
        QVERIFY(std::abs(ctrleda::core::netLength(board, 1) - 34e6) < 2000);
        QCOMPARE(session.undoStack.size(), std::size_t(1));
        QVERIFY(session.undo());
        QCOMPARE(board.tracks.size(), std::size_t(2));
        // A track of D0 1 mm below CLK all along, pushing switched off: bumps below would reach it, so none are laid there, and it is said why.
        view.setShoveTracks(false);
        board.tracks.push_back({2, 0, {fromMm(3), fromMm(9)}, {fromMm(37), fromMm(9)}, fromMm(0.2)});
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 20, 10));
        QTest::mouseMove(&view, at(view, 20, 6));
        QCOMPARE(board.tracks.size(), std::size_t(3));
        QVERIFY(hints.back().contains(QStringLiteral("no room")));
        QTest::keyClick(&view, Qt::Key_Escape);
        board.tracks.pop_back();
        // A net of a length group goes to the group's length; no target needs to be set.
        board.lengthGroups.push_back({"bus", {"D*"}, fromMm(0.1), fromMm(33)});
        QCOMPARE(view.tuneTarget(2), fromMm(33));
        // A net with neither: the length is asked for.
        board.lengthGroups.clear();
        bool asked = false;
        QTimer::singleShot(0, [&] {
            auto* dialog = view.findChild<QInputDialog*>(QStringLiteral("tuneTarget"));
            QVERIFY(dialog);
            asked = true;
            dialog->setDoubleValue(32);
            dialog->accept();
        });
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 20, 4));
        QVERIFY(asked);
        QVERIFY(view.isTuning());
        QCOMPARE(view.tuneTarget(2), fromMm(32));
        QTest::mouseMove(&view, at(view, 20, 5.5));
        QVERIFY(std::abs(ctrleda::core::netLength(board, 2) - 32e6) < 2000);
        QTest::keyClick(&view, Qt::Key_Escape);
    }

    void anArcTrackIsPickedAlongTheArc() {
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(30), fromMm(30));
        board.nets = {{""}, {"SIG"}};
        ctrleda::core::Track arc{1, 0, {fromMm(10), fromMm(10)}, {fromMm(20), fromMm(10)}, fromMm(0.3)};
        arc.bow = ctrleda::core::arcBow(arc.a, arc.b, {fromMm(15), fromMm(15)});
        board.tracks.push_back(arc);
        BoardView view(session);
        view.resize(900, 700);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        // On the line between the ends there is nothing; on top of the arc there is the track.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 15, 10));
        QVERIFY(view.selectedTracks().empty());
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 15, 15));
        QCOMPARE(view.selectedTracks(), std::vector<int>{0});
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 15 + 5 * std::cos(0.6), 10 + 5 * std::sin(0.6)));
        QCOMPARE(view.selectedTracks(), std::vector<int>{0});
        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) view.grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/arc-track.png"));
    }

    void shiftVPlacesAViaOnlyToTheNextLayer() {
        ctrleda::mcp::Session session;
        session.board = sample();
        session.board.copperLayers = 4;
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Route);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8.8, 10));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 10));
        const Board& board = session.board;
        // Front to In1: a blind via, and the track goes on on In1.
        QTest::keyClick(&view, Qt::Key_V, Qt::ShiftModifier);
        QCOMPARE(board.vias.size(), std::size_t(1));
        QVERIFY(!ctrleda::core::viaIsThrough(board, board.vias[0]));
        QCOMPARE(ctrleda::core::viaFirstLayer(board, board.vias[0]), 0);
        QCOMPARE(ctrleda::core::viaLastLayer(board, board.vias[0]), 1);
        QCOMPARE(view.activeLayer(), 1);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 14, 10));
        QCOMPARE(board.tracks.back().layer, 1);
        // In1 to In2: a buried one. In2 to the back: blind. At the back it goes up again.
        QTest::keyClick(&view, Qt::Key_V, Qt::ShiftModifier);
        QCOMPARE(ctrleda::core::viaFirstLayer(board, board.vias[1]), 1);
        QCOMPARE(ctrleda::core::viaLastLayer(board, board.vias[1]), 2);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 16, 10));
        QTest::keyClick(&view, Qt::Key_V, Qt::ShiftModifier);
        QCOMPARE(view.activeLayer(), 3);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 18, 10));
        QTest::keyClick(&view, Qt::Key_V, Qt::ShiftModifier);
        QCOMPARE(view.activeLayer(), 2);
        QCOMPARE(ctrleda::core::viaFirstLayer(board, board.vias[3]), 2);
        QCOMPARE(ctrleda::core::viaLastLayer(board, board.vias[3]), 3);
        // The tracks and the vias between them are one conductor.
        const ctrleda::core::Connectivity joined = ctrleda::core::findConnectivity(board);
        int group = -1;
        for (std::size_t i = 0; i < joined.items.size(); ++i) {
            if (joined.items[i].kind == ctrleda::core::CopperItem::Kind::Pad) continue;
            if (group < 0) group = joined.group[i];
            QCOMPARE(joined.group[i], group);
        }
        // Plain V is a via through the board, as before.
        QTest::keyClick(&view, Qt::Key_V);
        QVERIFY(ctrleda::core::viaIsThrough(board, board.vias[4]));
        // With a micro via in the rules Shift+V places one of its sizes.
        QCOMPARE(board.vias[0].diameter, board.rules.viaDiameter);
        session.board.rules.microViaDiameter = fromMm(0.3);
        session.board.rules.microViaDrill = fromMm(0.1);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 20, 10));
        QTest::keyClick(&view, Qt::Key_V, Qt::ShiftModifier);
        QCOMPARE(board.vias.back().diameter, fromMm(0.3));
        QCOMPARE(board.vias.back().drill, fromMm(0.1));
        QCOMPARE(view.activeLayer(), 1);
        QTest::keyClick(&view, Qt::Key_V);
        QCOMPARE(board.vias.back().diameter, board.rules.viaDiameter);
        QCOMPARE(view.activeLayer(), 0);
        QCOMPARE(view.activeLayer(), 0);
        QVERIFY(!view.grab().isNull());   // and they are drawn: a half in the colour of each layer
        // On a board of two layers Shift+V is a plain via.
        ctrleda::mcp::Session two;
        two.board = sample();
        BoardView plain(two);
        plain.resize(900, 600);
        plain.show();
        QVERIFY(QTest::qWaitForWindowExposed(&plain));
        plain.activateWindow();
        plain.setFocus();
        plain.setTool(BoardView::Tool::Route);
        QTest::mouseClick(&plain, Qt::LeftButton, Qt::NoModifier, at(plain, 8.8, 10));
        QTest::mouseClick(&plain, Qt::LeftButton, Qt::NoModifier, at(plain, 12, 10));
        QTest::keyClick(&plain, Qt::Key_V, Qt::ShiftModifier);
        QCOMPARE(two.board.vias.size(), std::size_t(1));
        QVERIFY(ctrleda::core::viaIsThrough(two.board, two.board.vias[0]));
        QCOMPARE(plain.activeLayer(), 1);
    }

    void severalTracksAreDrawnAtOnceFromAFrameToAnotherPart() {
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(50), fromMm(30));
        board.rules.clearance = fromMm(0.15);
        board.rules.trackWidth = fromMm(0.2);
        std::vector<int> nets;
        for (int i = 0; i < 6; ++i) nets.push_back(board.addNet("D" + std::to_string(i)));
        const auto row = [&](const char* reference, double x, double y, double dx, double dy, double w, double h) {
            Footprint part;
            part.reference = reference;
            part.position = {fromMm(x), fromMm(y)};
            for (int i = 0; i < 6; ++i) {
                Pad pad;
                pad.name = std::to_string(i + 1);
                pad.offset = {fromMm(dx * i), fromMm(dy * i)};
                pad.width = fromMm(w);
                pad.height = fromMm(h);
                pad.net = nets[static_cast<std::size_t>(i)];
                part.pads.push_back(pad);
            }
            board.footprints.push_back(part);
        };
        row("U1", 10, 6, 1.27, 0, 0.6, 1.5);
        row("U2", 40, 22, 0, -1.27, 1.5, 0.6);
        const Board bare = board;
        BoardView view(session);
        view.resize(1200, 760);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        const auto rules = [&] {
            for (const ctrleda::drc::Violation& violation : ctrleda::drc::check(board).violations) {
                QVERIFY2(violation.type != "clearance" && violation.type != "short", violation.message.c_str());
            }
        };
        const auto frame = [&] {
            view.setTool(BoardView::Tool::Bundle);
            QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8.5, 4));
            QTest::mouseMove(&view, at(view, 14, 7));
            QTest::mouseMove(&view, at(view, 17.5, 8));
            QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at(view, 17.5, 8));
        };
        frame();
        QVERIFY(view.layingBundle());
        QCOMPARE(view.bundleSize(), 6);
        // A corner on the way, then a pad of the other part: all six end there.
        QTest::mouseMove(&view, at(view, 13, 12));
        QTest::mouseMove(&view, at(view, 20, 17));
        QVERIFY(!view.routeFacts().isEmpty());
        QVERIFY(!view.grab().isNull());
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 20, 17));
        QVERIFY(view.layingBundle());
        QVERIFY(board.tracks.size() >= 12);
        QTest::keyClick(&view, Qt::Key_Backspace);
        QVERIFY(board.tracks.empty());
        QVERIFY(view.layingBundle());
        QTest::mouseMove(&view, at(view, 30, 20));
        QTest::mouseMove(&view, at(view, 40, 18.2));
        picture(&view, "bundle.png");
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 40, 18.2));
        QVERIFY(!view.layingBundle());
        QVERIFY(findAirwires(board).empty());
        rules();
        QCOMPARE(session.undoStack.size(), std::size_t{1});
        QVERIFY(session.undo());
        QVERIFY(board.tracks.empty());
        view.boardChanged();

        // F does the whole of it.
        view.setTool(BoardView::Tool::Select);
        frame();
        QVERIFY(view.completeRoute());
        QVERIFY(!view.layingBundle());
        QVERIFY(findAirwires(board).empty());
        rules();
        QVERIFY(session.undo());
        view.boardChanged();

        // M: all of them equally long where they end.
        view.setTool(BoardView::Tool::Select);
        frame();
        QTest::keyClick(&view, Qt::Key_M);
        QTest::mouseMove(&view, at(view, 30, 20));
        QTest::mouseMove(&view, at(view, 40, 18.2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 40, 18.2));
        QVERIFY(!view.layingBundle());
        QVERIFY(findAirwires(board).empty());
        rules();
        double shortest = 1e300, longest = 0;
        for (int net : nets) {
            const double length = ctrleda::core::netLength(board, net) / 1e6;
            shortest = std::min(shortest, length);
            longest = std::max(longest, length);
        }
        picture(&view, "bundle-even.png");
        QVERIFY2(longest - shortest <= 0.11, qPrintable(QStringLiteral("%1 to %2").arg(shortest).arg(longest)));
        QVERIFY(session.undo());
        view.boardChanged();

        // Wider apart, vias for all, and on on the other side.
        view.setTool(BoardView::Tool::Select);
        frame();
        QTest::keyClick(&view, Qt::Key_M);   // off again
        QTest::mouseMove(&view, at(view, 13, 12));
        QTest::mouseMove(&view, at(view, 13, 15));
        QTest::keyClick(&view, Qt::Key_B);
        QTest::keyClick(&view, Qt::Key_V);
        QCOMPARE(board.vias.size(), std::size_t(6));
        QCOMPARE(view.activeLayer(), board.copperLayers - 1);
        QTest::mouseMove(&view, at(view, 25, 25));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 25, 25));
        QVERIFY(std::any_of(board.tracks.begin(), board.tracks.end(), [&](const Track& t) { return t.layer == board.copperLayers - 1; }));
        QTest::keyClick(&view, Qt::Key_Escape);
        QVERIFY(!view.layingBundle());
        rules();
    }

    void aTrackIsDrawnFreelyWithTheButtonHeldAndBesideAnotherOne() {
        ctrleda::mcp::Session session;
        session.board = sample();
        Board& board = session.board;
        const int other = board.addNet("OTHER");
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Route);
        const Point a = padPosition(board.footprints[0], board.footprints[0].pads[1]), b = padPosition(board.footprints[1], board.footprints[1].pads[0]);
        const auto drag = [&](double x, double y) {
            QMouseEvent move(QEvent::MouseMove, QPointF(at(view, x, y)), view.mapToGlobal(QPointF(at(view, x, y))), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&view, &move);
        };
        // From the pad up in a bow and down on to the other pad.
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(a.x), toMm(a.y)));
        QVERIFY(view.isRouting());
        for (int i = 1; i <= 40; ++i) {
            const double t = i / 40.0;
            drag(toMm(a.x) + (toMm(b.x) - toMm(a.x)) * t, toMm(a.y) + 5 * std::sin(3.14159 * t));
        }
        QVERIFY(view.isScribbling());
        QVERIFY(board.tracks.empty());
        QVERIFY(!view.grab().isNull());
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(b.x), toMm(b.y)));
        QVERIFY(!view.isRouting());
        QVERIFY(board.tracks.size() >= 3 && board.tracks.size() <= 12);
        Coord highest = 0;
        for (const Track& track : board.tracks) {
            QVERIFY(ctrleda::route::alongEight(track.a, track.b));
            highest = std::max(highest, std::max(track.a.y, track.b.y));
        }
        QVERIFY(highest > a.y + fromMm(4));   // where the hand went, not the shortest way
        QCOMPARE(findAirwires(board).size(), std::size_t(0));
        QVERIFY(session.undo());
        view.boardChanged();

        // H: beside a track with a corner, at the distance of the rules.
        board.tracks = {{other, 0, {fromMm(5), fromMm(15)}, {fromMm(20), fromMm(15)}, fromMm(0.3)}, {other, 0, {fromMm(20), fromMm(15)}, {fromMm(24), fromMm(11)}, fromMm(0.3)}};
        view.boardChanged();
        const Board before = board;
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(a.x), toMm(a.y)));
        QTest::keyClick(&view, Qt::Key_H);
        QVERIFY(view.hugging());
        QTest::mouseMove(&view, at(view, 17, 14.2));
        const std::vector<Point> way = view.routeShown();
        const double keep = 0.15 + toMm(board.clearanceBetween(board.footprints[0].pads[1].net, other)) + toMm(board.trackWidthOn(board.footprints[0].pads[1].net, 0)) / 2;
        QVERIFY(std::abs(15 - keep - toMm(way.back().y)) < 0.02);
        picture(&view, "hug.png");
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 17, 14.2));
        QVERIFY(board.tracks.size() > before.tracks.size());
        for (const ctrleda::drc::Violation& violation : ctrleda::drc::check(board).violations) {
            QVERIFY2(violation.type != "clearance" && violation.type != "short", violation.message.c_str());
        }
        QTest::keyClick(&view, Qt::Key_H);
        QVERIFY(!view.hugging());
        QTest::keyClick(&view, Qt::Key_Escape);
    }

    void aTrackIsFinishedByKeyMadeWiderAndTheOldWayGoes() {
        ctrleda::mcp::Session session;
        session.board = sample();
        Board& board = session.board;
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Route);
        const Point a = padPosition(board.footprints[0], board.footprints[0].pads[1]);
        const int net = board.footprints[0].pads[1].net;
        const auto open = [&] {
            int n = 0;
            for (const auto& wire : findAirwires(board)) n += wire.net == net;
            return n;
        };
        QVERIFY(open() > 0);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(a.x), toMm(a.y)));
        QVERIFY(view.isRouting());
        const Coord own = view.routeWidthNow();
        QTest::keyClick(&view, Qt::Key_W);
        QVERIFY(view.routeWidthNow() > own);
        const Coord wide = view.routeWidthNow();
        QTest::keyClick(&view, Qt::Key_F);
        QVERIFY(!view.isRouting());
        QCOMPARE(open(), 0);
        QCOMPARE(board.tracks.back().width, wide);
        const std::vector<Track> first = board.tracks;
        const Point b = first.back().b;
        // Drawn anew another way: the first one goes, and comes back with one step of undo.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(a.x), toMm(a.y)));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, (toMm(a.x) + toMm(b.x)) / 2, toMm(a.y) + 4));
        QTest::mouseMove(&view, at(view, toMm(b.x), toMm(b.y)));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(b.x), toMm(b.y)));
        QVERIFY(!view.isRouting());
        QCOMPARE(open(), 0);
        for (const Track& was : first) {
            QVERIFY(std::none_of(board.tracks.begin(), board.tracks.end(), [&](const Track& t) { return t.a == was.a && t.b == was.b; }));
        }
        QVERIFY(session.undo());
        QCOMPARE(board.tracks.size(), first.size());
    }

    void aTrackFollowsTheMouseInStraightAndSlantedPiecesAndMeetsThePadSquarely() {
        ctrleda::mcp::Session session;
        session.board = sample();
        Board& board = session.board;
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Route);
        const auto even = [&] {
            const std::vector<Point> way = view.routeShown();
            for (std::size_t i = 1; i < way.size(); ++i) {
                if (!ctrleda::route::alongEight(way[i - 1], way[i])) return false;
            }
            return way.size() >= 2;
        };
        const Point start = padPosition(board.footprints[0], board.footprints[0].pads[1]);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(start.x), toMm(start.y)));
        QVERIFY(view.isRouting());
        // Out to the right first: straight, then slanted, all the way to the mouse.
        QTest::mouseMove(&view, at(view, toMm(start.x) + 1, toMm(start.y)));
        QTest::mouseMove(&view, at(view, toMm(start.x) + 6, toMm(start.y) + 3.4));
        std::vector<Point> way = view.routeShown();
        QCOMPARE(way.size(), std::size_t(3));
        QCOMPARE(way[1].y, start.y);
        QVERIFY(even());
        QVERIFY(std::abs(toMm(way.back().y - start.y) - 3.4) < 0.3);   // it reaches the mouse, not only its own direction
        // "/": the slanted piece first.
        QVERIFY(view.switchPosture());
        way = view.routeShown();
        QCOMPARE(way[1].x - start.x, way[1].y - start.y);
        QVERIFY(view.switchPosture());
        QCOMPARE(view.routeShown()[1].y, start.y);
        picture(&view, "route-posture.png");
        // Nearly level with the start: exactly level, one piece.
        QTest::mouseMove(&view, at(view, toMm(start.x) + 5, toMm(start.y) + 2 / 25.0));
        QCOMPARE(view.routeShown().size(), std::size_t(2));
        QCOMPARE(view.routeShown().back().y, start.y);
        // Everywhere on the board every piece lies along the eight directions.
        for (double x = 3; x < 27; x += 1.37) {
            for (double y = 3; y < 17; y += 2.13) {
                QTest::mouseMove(&view, at(view, x, y));
                QVERIFY2(even(), qPrintable(QStringLiteral("%1 %2").arg(x).arg(y)));
            }
        }
        // V sets the via under the mouse, with the track up to it.
        QTest::keyClick(&view, Qt::Key_Escape);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, toMm(start.x), toMm(start.y)));
        const std::size_t before = board.tracks.size(), vias = board.vias.size();
        QTest::mouseMove(&view, at(view, toMm(start.x) + 3, toMm(start.y) + 5));
        QTest::keyClick(&view, Qt::Key_V);
        QCOMPARE(board.vias.size(), vias + 1);
        QVERIFY(board.tracks.size() > before);
        QVERIFY(std::abs(toMm(board.vias.back().position.x - start.x) - 3) < 0.4);
        for (const Track& track : board.tracks) QVERIFY(ctrleda::route::alongEight(track.a, track.b));
    }

    void aTrackIsDrawnFromPadToPadWithAVia() {
        ctrleda::mcp::Session session;
        session.board = sample();
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Route);

        // A click on empty board starts nothing.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 15, 4));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 16, 4));
        QVERIFY(session.board.tracks.empty());

        // From R1 pad 2 (8.8, 10): right, a via, on the back, a via, to R2 pad 1 (21.2, 10).
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8.8, 10));
        QTest::mouseMove(&view, at(view, 12, 10.2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 12, 10.2));  // snaps to a straight line
        QCOMPARE(session.board.tracks.size(), std::size_t(1));
        QCOMPARE(session.board.tracks[0].a, (Point{fromMm(8.8), fromMm(10)}));
        QCOMPARE(session.board.tracks[0].b.y, fromMm(10));
        QCOMPARE(session.board.tracks[0].layer, 0);

        QTest::keyClick(&view, Qt::Key_V);
        QCOMPARE(session.board.vias.size(), std::size_t(1));
        QCOMPARE(view.activeLayer(), 1);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 18, 10));
        QCOMPARE(session.board.tracks[1].layer, 1);
        QTest::keyClick(&view, Qt::Key_V);
        QCOMPARE(view.activeLayer(), 0);

        // A click on the pad of the net ends the track on its centre.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 21.3, 10.1));
        QCOMPARE(session.board.tracks.size(), std::size_t(3));
        QCOMPARE(session.board.tracks[2].b, (Point{fromMm(21.2), fromMm(10)}));
        QVERIFY(findAirwires(session.board).empty());

        // The whole track is one undo step.
        QCOMPARE(session.undoStack.size(), std::size_t(1));
        QVERIFY(session.undo());
        QVERIFY(session.board.tracks.empty());
        QVERIFY(session.board.vias.empty());
    }

    void oneButtonTurnsTheBoardInto3dWhereDimensionsMoveParts() {
        ctrleda::mcp::Session session;
        session.board = sample();
        Board& board = session.board;
        board.parts.push_back(makeEnclosure(board, "box", fromMm(0.5), fromMm(2), fromMm(15), fromMm(3)));
        board.dimensions.push_back({"D1", {DimAnchor::Kind::Board, "", "min"}, {DimAnchor::Kind::Footprint, "R2", "centre"}, 'x'});
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));

        // Straight from above the 3D picture lies exactly on the 2D one.
        const QPoint flat = at(view, 22, 10);
        view.set3d(true);
        QVERIFY(view.is3d());
        view.setViewAngle(0, 90);
        const auto on3d = [&](double x, double y, double z) {
            const Vec3 p = view.camera().project({x, y, z});
            return QPoint(static_cast<int>(p.x), static_cast<int>(p.y));
        };
        // From below the board is seen too: a point on its underside lies nearer than one on its top.
        view.setViewAngle(-30, -50);
        QVERIFY(view.camera().pitch < 0);
        QVERIFY(view.camera().project({10, 10, 0}).z < view.camera().project({10, 10, toMm(board.thickness)}).z);
        const QImage below = view.grab().toImage();
        int coloured = 0;
        for (int y = 0; y < below.height(); y += 4) {
            for (int x = 0; x < below.width(); x += 4) coloured += below.pixelColor(x, y) != below.pixelColor(2, 2);
        }
        QVERIFY(coloured > 200);
        view.setViewAngle(-30, 50);

        // What is under the mouse: a part, the enclosure, nothing.
        const double top = toMm(board.thickness) + 0.45;
        QCOMPARE(view.pick3d(on3d(22.1, 10.2, top)).kind, BoardView::Selection::Kind::Footprint);
        QCOMPARE(view.pick3d(on3d(22.1, 10.2, top)).index, 1);
        QCOMPARE(view.pick3d(on3d(-1.5, 10, 10)).kind, BoardView::Selection::Kind::Part);
        QCOMPARE(view.pick3d(QPoint(3, 3)).kind, BoardView::Selection::Kind::None);

        // A part is dragged along the board, by the same distance the mouse shows.
        const QPoint from = on3d(8.1, 10.2, top), to = on3d(12.1, 14.2, top);
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(&view, (from + to) / 2);
        QTest::mouseMove(&view, to);
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, to);
        QCOMPARE(view.selection().index, 0);
        QVERIFY(std::abs(toMm(board.footprints[0].position.x) - 12.0) < 0.15);
        QVERIFY(std::abs(toMm(board.footprints[0].position.y) - 14.0) < 0.15);
        QCOMPARE(session.undoStack.size(), std::size_t{1});

        // Dragging the empty background turns the view, the board stays as it is.
        const std::string before = ctrleda::io::writeBoard(board);
        const double yaw = view.camera().yaw;
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        QTest::mouseMove(&view, QPoint(45, 5));
        QTest::mouseMove(&view, QPoint(85, 5));
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, QPoint(85, 5));
        QVERIFY(std::abs(view.camera().yaw - yaw) > 10);
        QCOMPARE(ctrleda::io::writeBoard(board), before);

        // A dimension is given a value and the part goes there.
        QSignalSpy asked(&view, &BoardView::dimensionActivated);
        view.repaint();
        const ctrleda::io::DimensionDrawing drawing = ctrleda::io::dimensionDrawing(board, 0);
        const Vec3 label = view.camera().project({(drawing.from.x + drawing.to.x) / 2, drawing.from.y, drawing.from.z});
        QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(static_cast<int>(label.x), static_cast<int>(label.y)));
        QCOMPARE(asked.count(), 1);
        QCOMPARE(asked.first().first().toInt(), 0);
        QVERIFY(view.setDimensionValue(0, 17.25));
        QCOMPARE(board.footprints[1].position.x, fromMm(17.25));
        QVERIFY(session.undo());
        QCOMPARE(session.board.footprints[1].position.x, fromMm(22));

        // The Dimension tool: a click near the left board edge, a click on R1, and the dimension is there.
        view.setViewAngle(0, 90);
        const std::size_t before2 = board.dimensions.size();
        view.setTool(BoardView::Tool::Dimension);
        QVERIFY(view.is3d());
        const Point r1 = board.footprints[0].position;
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, on3d(0.6, toMm(r1.y) + 3, toMm(board.thickness)));
        QCOMPARE(board.dimensions.size(), before2);  // one click is only the start
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, on3d(toMm(r1.x), toMm(r1.y), top));
        QCOMPARE(board.dimensions.size(), before2 + 1);
        QCOMPARE(view.tool(), BoardView::Tool::Select);
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::Dimension);
        const Dimension& made = board.dimensions.back();
        QCOMPARE(made.axis, 'x');
        QCOMPARE(QString::fromStdString(made.from.edge), QString("min"));
        QCOMPARE(made.from.kind, DimAnchor::Kind::Board);
        QCOMPARE(QString::fromStdString(made.to.name), QString("R1"));
        QCOMPARE(QString::fromStdString(made.to.edge), QString("centre"));
        QVERIFY(std::abs(measure(board, made) - toMm(r1.x)) < 1e-6);
        QVERIFY(view.setDimensionValue(static_cast<int>(board.dimensions.size()) - 1, 6.0));
        QCOMPARE(board.footprints[0].position.x, fromMm(6.0));
        view.setViewAngle(-30, 50);

        // Back in 2D the enclosure cannot be selected: it is not there.
        view.set3d(false);
        QVERIFY(!view.is3d());
        QCOMPARE(at(view, 22, 10), flat);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, -1.5, 10));
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::None);
    }

    void theWindowShowsTheBoardAndTheSelectedPart() {
        QTemporaryDir folder;
        const QString path = folder.filePath("sample.ctrlboard");
        ctrleda::io::saveBoard(sample(), path.toStdString());

        MainWindow window;
        window.resize(1280, 800);
        QVERIFY(window.openFile(path));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(window.windowTitle().startsWith("sample.ctrlboard"));
        QVERIFY(!window.windowTitle().contains('*'));

        auto* view = window.findChild<BoardView*>();
        QVERIFY(view);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 22, 10));
        QCOMPARE(view->selection().index, 1);

        // The properties panel shows where R2 is.
        bool sawX = false;
        for (const QDoubleSpinBox* box : window.findChildren<QDoubleSpinBox*>()) {
            sawX = sawX || (box->isEnabled() && qFuzzyCompare(box->value(), 22.0));
        }
        QVERIFY(sawX);

        // Turning the part is an edit: the title shows the board has changed.
        view->rotateSelected();
        QVERIFY(window.windowTitle().contains('*'));

        // A file that is not a board is refused and the board stays.
        QFile bad(folder.filePath("bad.ctrlboard"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("{}");
        bad.close();
        QTimer::singleShot(0, [] {
            if (QWidget* box = QApplication::activeModalWidget()) {
                box->close();
            }
        });
        QVERIFY(!window.openFile(bad.fileName()));
        QVERIFY(window.windowTitle().startsWith("sample.ctrlboard"));

        const QByteArray shot = qgetenv("CTRLEDA_TEST_SHOT");
        if (!shot.isEmpty()) {
            window.grab().save(QString::fromLocal8Bit(shot));
        }
        // Leave without the "unsaved changes" question.
        view->deleteSelected();
        QVERIFY(window.openFile(path));
    }

    void aFootprintIsWorkedOutByIpc7351() {
        QTemporaryDir folder;
        qputenv("CTRLEDA_USER_LIBRARY", folder.filePath("own.ctrllib").toLocal8Bit());
        ctrleda::mcp::Session session;
        LibraryEditor editor(session);
        editor.resize(1300, 700);
        editor.show();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));
        editor.startNew("new");
        auto* button = editor.findChild<QPushButton*>("ipcButton");
        QVERIFY(button && button->isVisible());
        // An LQFP-64, 10 x 10 mm: lead span 11.8 to 12.2, leads 0.45 to 0.75 long and 0.17 to 0.27 wide.
        bool seen = false;
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog && dialog->objectName() == "ipcPattern");
            const auto set = [&](const char* name, double value) { dialog->findChild<QDoubleSpinBox*>(name)->setValue(value); };
            dialog->findChild<QComboBox*>("family")->setCurrentIndex(9);   // QFP
            dialog->findChild<QSpinBox*>("pins")->setValue(64);
            set("pitch", 0.5);
            set("spanMin", 11.8);
            set("spanMax", 12.2);
            set("leadLengthMin", 0.45);
            set("leadLengthMax", 0.75);
            set("leadWidthMin", 0.17);
            set("leadWidthMax", 0.27);
            set("bodyX", 10);
            set("bodyY", 10);
            set("height", 1.6);
            auto* result = dialog->findChild<QLabel*>("result");
            QVERIFY2(result->text().startsWith("QFP50P1200X1200X160-64N"), qPrintable(result->text()));
            QVERIFY(result->text().contains("12.9"));
            // A lead wider than the pitch cannot be worked out: OK is off until it is right again.
            set("leadWidthMax", 0.6);
            QVERIFY(!dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
            set("leadWidthMax", 0.27);
            QVERIFY(dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
            seen = true;
            dialog->accept();
        });
        button->click();
        QVERIFY(seen);
        QCOMPARE(editor.footprint().pads.size(), std::size_t{64});
        QCOMPARE(editor.footprint().pads[0].offset, (Point{-fromMm(5.675), fromMm(3.75)}));
        QCOMPARE(editor.footprint().pads[0].width, fromMm(1.55));
        QVERIFY(std::any_of(editor.footprint().graphics.begin(), editor.footprint().graphics.end(),
                            [](const FootprintGraphic& g) { return g.layer == DrawLayer::Courtyard; }));
        QCOMPARE(editor.findChild<QLineEdit*>("partName")->text(), QStringLiteral("QFP50P1200X1200X160-64N"));
        // A BGA from its ball: 8 x 8 balls of 0.45 mm at 0.8 mm, the corner A1 left out.
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QComboBox*>("family")->setCurrentIndex(15);   // BGA
            dialog->findChild<QSpinBox*>("pins")->setValue(64);
            dialog->findChild<QLineEdit*>("skip")->setText("1");
            dialog->findChild<QDoubleSpinBox*>("pitch")->setValue(0.8);
            dialog->findChild<QDoubleSpinBox*>("ball")->setValue(0.45);
            dialog->findChild<QDoubleSpinBox*>("bodyX")->setValue(7);
            dialog->findChild<QDoubleSpinBox*>("bodyY")->setValue(7);
            dialog->findChild<QDoubleSpinBox*>("height")->setValue(1.2);
            auto* result = dialog->findChild<QLabel*>("result");
            QVERIFY2(result->text().startsWith("BGA63C80P8X8_700X700X120N"), qPrintable(result->text()));
            dialog->accept();
        });
        button->click();
        QCOMPARE(editor.footprint().pads.size(), std::size_t{63});
        QCOMPARE(editor.footprint().pads[0].name, std::string("A2"));
        QCOMPARE(editor.footprint().pads[0].width, fromMm(0.4));
        // A MiniMELF diode (3.5 x 1.5 mm, end caps 0.25 to 0.5 mm) with rounded corners.
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QComboBox*>("family")->setCurrentIndex(6);   // MELF diode
            const auto set = [&](const char* name, double value) { dialog->findChild<QDoubleSpinBox*>(name)->setValue(value); };
            set("spanMin", 3.3);
            set("spanMax", 3.7);
            set("leadWidthMin", 1.4);
            set("leadWidthMax", 1.6);
            set("leadLengthMin", 0.25);
            set("leadLengthMax", 0.5);
            set("bodyX", 0);
            set("bodyY", 0);
            dialog->findChild<QCheckBox*>("rounded")->setChecked(true);
            auto* result = dialog->findChild<QLabel*>("result");
            QVERIFY2(result->text().startsWith("DIOMELF3515N"), qPrintable(result->text()));
            dialog->accept();
        });
        button->click();
        QCOMPARE(editor.footprint().pads.size(), std::size_t{2});
        QCOMPARE(editor.footprint().pads[0].shape, PadShape::RoundRect);
        QCOMPARE(editor.footprint().pads[0].width, fromMm(1.125));   // (Z - G) / 2 = (4.50 - 2.25) / 2
        // A standard outline picked fills the fields: TSSOP-20 of JEDEC MO-153.
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QCheckBox*>("rounded")->setChecked(false);
            auto* standard = dialog->findChild<QComboBox*>("standard");
            QVERIFY(standard->count() > 20);
            standard->setCurrentIndex(standard->findText(QStringLiteral("TSSOP-20 (MO-153 AC)")));
            QCOMPARE(dialog->findChild<QSpinBox*>("pins")->value(), 20);
            QCOMPARE(dialog->findChild<QDoubleSpinBox*>("pitch")->value(), 0.65);
            auto* result = dialog->findChild<QLabel*>("result");
            QVERIFY2(result->text().startsWith("SOP65P640X120-20N"), qPrintable(result->text()));
            dialog->accept();
        });
        button->click();
        QCOMPARE(editor.footprint().pads.size(), std::size_t{20});
        // A DPAK: two leads and the heat tab, the tab's sizes in their own fields.
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto* family = dialog->findChild<QComboBox*>("family");
            family->setCurrentIndex(family->count() - 1);   // DPAK, D2PAK
            const auto set = [&](const char* name, double value) { dialog->findChild<QDoubleSpinBox*>(name)->setValue(value); };
            dialog->findChild<QSpinBox*>("pins")->setValue(3);
            dialog->findChild<QLineEdit*>("skip")->setText("2");
            set("pitch", 2.28);
            set("spanMin", 9.40);
            set("spanMax", 10.41);
            set("leadLengthMin", 1.40);
            set("leadLengthMax", 1.78);
            set("leadWidthMin", 0.63);
            set("leadWidthMax", 0.89);
            set("tabWidthMin", 4.95);
            set("tabWidthMax", 5.46);
            set("tabLengthMin", 5.0);
            set("tabLengthMax", 5.6);
            set("height", 2.38);
            auto* result = dialog->findChild<QLabel*>("result");
            QVERIFY2(result->text().startsWith("TO228P991X238-3N"), qPrintable(result->text()));
            QVERIFY(dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
            dialog->accept();
        });
        button->click();
        QCOMPARE(editor.footprint().pads.size(), std::size_t{3});
        QVERIFY(editor.footprint().pads[2].width > editor.footprint().pads[0].width);
    }

    // A symbol made with the mouse and the keys alone: pins put down by clicks, a body, all of it framed and turned.
    void aSymbolIsDrawnWithTheToolsBesideThePicture() {
        ctrleda::mcp::Session session;
        LibraryEditor editor(session);
        editor.resize(1500, 900);
        editor.show();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));
        editor.setKind(LibraryEditor::Kind::Symbol);
        editor.startNew(QStringLiteral("CHIP"));
        PartCanvas* canvas = editor.canvas();
        const Coord g = kSchematicGrid;
        const auto at = [&](Point p) { return canvas->toScreen(p).toPoint(); };
        const auto click = [&](Point p, Qt::KeyboardModifiers keys = Qt::NoModifier) { QTest::mouseClick(canvas, Qt::LeftButton, keys, at(p)); };
        QTest::keyClick(canvas, Qt::Key_P);
        QCOMPARE(canvas->draw(), PartCanvas::Draw::Pin);
        click({-4 * g, 0});
        click({-4 * g, -g});
        QTest::keyClick(canvas, Qt::Key_R);
        QTest::keyClick(canvas, Qt::Key_R);
        click({3 * g, 0});
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(canvas->draw(), PartCanvas::Draw::None);
        QCOMPARE(editor.symbol().pins.size(), std::size_t(3));
        QCOMPARE(editor.symbol().pins[1].number, std::string("2"));
        QCOMPARE(editor.symbol().pins[1].at, (Point{-4 * g, -g}));
        QCOMPARE(editor.symbol().pins[2].angle, 180);
        auto* rectangle = editor.findChild<QAction*>(QStringLiteral("libraryTool:2"));
        QVERIFY(rectangle);
        rectangle->trigger();
        click({-3 * g, g});
        click({2 * g, -2 * g});
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(editor.symbol().graphics.size(), std::size_t(1));

        // A frame around everything takes it all; four turns bring it back to where it was.
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, at({-5 * g, 2 * g}));
        QTest::mouseMove(canvas, at({0, 0}));
        QTest::mouseMove(canvas, at({4 * g, -3 * g}));
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, at({4 * g, -3 * g}));
        QCOMPARE(canvas->items().size(), std::size_t(3));
        QCOMPARE(canvas->shapes().size(), std::size_t(1));
        const SymbolDef before = editor.symbol();
        QTest::keyClick(canvas, Qt::Key_R);
        QCOMPARE(editor.symbol().pins[0].angle, 90);
        for (int i = 0; i < 3; ++i) QTest::keyClick(canvas, Qt::Key_R);
        for (std::size_t i = 0; i < 3; ++i) {
            QCOMPARE(editor.symbol().pins[i].at, before.pins[i].at);
            QCOMPARE(editor.symbol().pins[i].angle, before.pins[i].angle);
        }
        // Dragged by one of them, all go.
        const Point grip{-3 * g - g / 2, 0};
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, at(grip));
        QTest::mouseMove(canvas, at({grip.x, g}));
        QTest::mouseMove(canvas, at({grip.x, 2 * g}));
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, at({grip.x, 2 * g}));
        QCOMPARE(editor.symbol().pins[2].at, (Point{3 * g, 2 * g}));
        QCOMPARE(editor.symbol().graphics[0].a.y, 3 * g);
        // One alone, mirrored and copied: the copy gets the next free number.
        QTest::keyClick(canvas, Qt::Key_Escape);
        canvas->setSelected(0);
        QTest::keyClick(canvas, Qt::Key_X);
        QCOMPARE(editor.symbol().pins[0].angle, 180);
        QTest::keyClick(canvas, Qt::Key_D, Qt::ControlModifier);
        QCOMPARE(editor.symbol().pins.size(), std::size_t(4));
        QCOMPARE(editor.symbol().pins[3].number, std::string("4"));
        QTest::keyClick(canvas, Qt::Key_Delete);
        QCOMPARE(editor.symbol().pins.size(), std::size_t(3));
        // With nothing selected the key takes nothing.
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTest::keyClick(canvas, Qt::Key_Delete);
        QCOMPARE(editor.symbol().pins.size(), std::size_t(3));
        QVERIFY(editor.undo());
        QCOMPARE(editor.symbol().pins.size(), std::size_t(4));

        // An arc that bows to the other side keeps its bow when something else is written in the tables.
        editor.addGraphic(SymbolGraphic::Kind::Arc);
        const int row = editor.graphicsTable()->rowCount() - 1;
        editor.graphicsTable()->item(row, 5)->setText(QStringLiteral("-1.27"));
        QCOMPARE(editor.symbol().graphics.back().radius, fromMm(-1.27));
        editor.table()->item(0, 1)->setText(QStringLiteral("VCC"));
        QCOMPARE(editor.symbol().graphics.back().radius, fromMm(-1.27));
        QCOMPARE(editor.symbol().pins[0].name, std::string("VCC"));
    }

    void footprintsAndSymbolsAreMadeInTheLibraryEditor() {
        QTemporaryDir folder;
        const QString file = folder.filePath("own.ctrllib");
        qputenv("CTRLEDA_USER_LIBRARY", file.toLocal8Bit());
        ctrleda::mcp::Session session;
        LibraryEditor editor(session);
        editor.resize(1300, 700);
        editor.show();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));

        // A footprint: eight pads in two rows, as for an SOIC.
        editor.startNew("MY_SOIC-8");
        PadPattern pattern;
        pattern.kind = PadPattern::Kind::TwoRows;
        pattern.pins = 8;
        editor.addPads(pattern);
        QCOMPARE(editor.footprint().pads.size(), std::size_t{8});
        QCOMPARE(editor.footprint().pads[0].offset, (Point{fromMm(-2.7), fromMm(1.905)}));
        QCOMPARE(editor.footprint().pads[4].offset, (Point{fromMm(2.7), fromMm(-1.905)}));  // pin 5 is opposite pin 4
        QCOMPARE(editor.table()->rowCount(), 8);

        // A value typed into the table changes the pad.
        editor.table()->item(0, 5)->setText("2,0");
        QCOMPARE(editor.footprint().pads[0].width, fromMm(2.0));

        // The pictures under the tables show the footprint being edited.
        QVERIFY(editor.preview());
        QVERIFY(editor.preview()->hasFootprint());
        QVERIFY(!editor.preview()->hasSymbol());

        // The openings of one pad, and the corners of a polygon pad, are written in the table.
        editor.table()->item(1, 10)->setText("0.1");
        editor.table()->item(1, 12)->setText("x");
        QVERIFY(editor.footprint().pads[1].maskExpansion == fromMm(0.1));
        QVERIFY(editor.footprint().pads[1].noPaste);
        QVERIFY(!editor.footprint().pads[1].pasteShrink.has_value());
        editor.table()->item(1, 10)->setText("");
        QVERIFY(!editor.footprint().pads[1].maskExpansion.has_value());
        editor.table()->item(1, 12)->setText("");
        const QString plain = editor.table()->item(2, 2)->text();
        editor.table()->item(2, 2)->setText("Polygon");
        QCOMPARE(editor.footprint().pads[2].shape, PadShape::Polygon);
        editor.table()->item(2, 13)->setText("-1 -0.3; 1 -0.3; 1 0.3; 0 0.6; -1 0.3");
        QCOMPARE(editor.footprint().pads[2].outline.size(), std::size_t{5});
        QCOMPARE(editor.footprint().pads[2].width, fromMm(2.0));
        QCOMPARE(editor.footprint().pads[2].height, fromMm(1.2));
        editor.table()->item(2, 2)->setText(plain);
        QVERIFY(editor.footprint().pads[2].shape != PadShape::Polygon);

        // A pad is dragged in the drawing; it lands on the 0.05 mm grid and the table follows.
        PartCanvas* canvas = editor.canvas();
        const QPoint from = canvas->toScreen(editor.footprint().pads[7].offset).toPoint();
        const QPoint to = canvas->toScreen({fromMm(2.7), fromMm(3.0)}).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(canvas, (from + to) / 2);
        QTest::mouseMove(canvas, to);
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, to);
        QCOMPARE(canvas->selected(), 7);
        QVERIFY(std::abs(toMm(editor.footprint().pads[7].offset.y) - 3.0) < 0.06);
        QCOMPARE(editor.footprint().pads[7].offset.y % 50'000, Coord{0});
        QCOMPARE(editor.table()->currentRow(), 7);

        editor.addRow();
        QCOMPARE(QString::fromStdString(editor.footprint().pads[8].name), QString("9"));
        editor.removeSelectedRow();
        QCOMPARE(editor.footprint().pads.size(), std::size_t{8});

        // Drawing with the mouse: two clicks make a rectangle of four lines on the silkscreen, on the
        // grid; a line goes on from its end; a right click ends the drawing.
        {
            const std::size_t before = editor.footprint().graphics.size();
            canvas->setDraw(PartCanvas::Draw::Rectangle);
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->toScreen({fromMm(-1.5), fromMm(-2.5)}).toPoint());
            QCOMPARE(editor.footprint().graphics.size(), before);
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->toScreen({fromMm(1.5), fromMm(2.5)}).toPoint());
            QCOMPARE(editor.footprint().graphics.size(), before + 4);
            QCOMPARE(editor.footprint().graphics.back().layer, DrawLayer::Silkscreen);
            QCOMPARE(editor.footprint().graphics[before].a.x % 50'000, Coord{0});
            QVERIFY(std::abs(toMm(editor.footprint().graphics[before].a.x) + 1.5) < 0.06);
            QCOMPARE(editor.graphicsTable()->rowCount(), static_cast<int>(before + 4));
            canvas->setDraw(PartCanvas::Draw::Circle, DrawLayer::Fabrication, false, fromMm(0.1));
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->toScreen({0, 0}).toPoint());
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->toScreen({fromMm(1.0), 0}).toPoint());
            QCOMPARE(editor.footprint().graphics.back().kind, FootprintGraphic::Kind::Circle);
            QCOMPARE(editor.footprint().graphics.back().layer, DrawLayer::Fabrication);
            QVERIFY(std::abs(toMm(editor.footprint().graphics.back().radius) - 1.0) < 0.06);
            QTest::mouseClick(canvas, Qt::RightButton, Qt::NoModifier, canvas->toScreen({0, 0}).toPoint());
            QCOMPARE(canvas->draw(), PartCanvas::Draw::None);
            // The circle is taken by its line and dragged: its middle moves, its radius stays, its row is marked.
            const Coord radius = editor.footprint().graphics.back().radius;
            const QPoint ring = canvas->toScreen({0, -radius}).toPoint();
            const QPoint there = canvas->toScreen({fromMm(0.5), fromMm(0.25) - radius}).toPoint();
            QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, ring);
            QTest::mouseMove(canvas, (ring + there) / 2);
            QTest::mouseMove(canvas, there);
            QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, there);
            QVERIFY(std::abs(toMm(editor.footprint().graphics.back().a.x) - 0.5) < 0.06);
            QVERIFY(std::abs(toMm(editor.footprint().graphics.back().a.y) - 0.25) < 0.06);
            QCOMPARE(editor.footprint().graphics.back().radius, radius);
            QCOMPARE(editor.graphicsTable()->currentRow(), editor.graphicsTable()->rowCount() - 1);
            // A line: taken by its end only that end goes, taken by its middle the whole line.
            canvas->setDraw(PartCanvas::Draw::Line);
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->toScreen({fromMm(-1.0), fromMm(4.5)}).toPoint());
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->toScreen({fromMm(1.0), fromMm(4.5)}).toPoint());
            QTest::mouseClick(canvas, Qt::RightButton, Qt::NoModifier, canvas->toScreen({0, 0}).toPoint());
            const auto pull = [&](Point fromAt, Point toAt) {
                const QPoint p = canvas->toScreen(fromAt).toPoint(), q = canvas->toScreen(toAt).toPoint();
                QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, p);
                QTest::mouseMove(canvas, (p + q) / 2);
                QTest::mouseMove(canvas, q);
                QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, q);
            };
            const auto near = [](Coord value, double mm) { return std::abs(toMm(value) - mm) < 0.06; };
            pull({fromMm(1.0), fromMm(4.5)}, {fromMm(1.0), fromMm(5.0)});
            {
                const FootprintGraphic& line = editor.footprint().graphics.back();
                QCOMPARE(line.kind, FootprintGraphic::Kind::Line);
                QVERIFY(near(line.a.x, -1.0) && near(line.a.y, 4.5));
                QVERIFY(near(line.b.x, 1.0) && near(line.b.y, 5.0));
            }
            pull({0, fromMm(4.75)}, {fromMm(0.5), fromMm(4.75)});
            {
                const FootprintGraphic& line = editor.footprint().graphics.back();
                QVERIFY(near(line.a.x, -0.5) && near(line.a.y, 4.5));
                QVERIFY(near(line.b.x, 1.5) && near(line.b.y, 5.0));
            }
            // A polygon: a click for each corner, Backspace takes the last one away, a click on the first closes it.
            // The button "+ Polygon" starts it when drawing with the mouse is chosen.
            {
                const std::size_t had = editor.footprint().graphics.size();
                auto* byMouse = editor.findChild<QCheckBox*>("byMouse");
                auto* addShape = editor.findChild<QPushButton*>("addShape");
                QVERIFY(byMouse && addShape);
                QVERIFY(addShape->text().contains("Polygon"));
                byMouse->setChecked(true);
                addShape->click();
                QCOMPARE(canvas->draw(), PartCanvas::Draw::Polygon);
                const auto click = [&](double x, double y) { QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->toScreen({fromMm(x), fromMm(y)}).toPoint()); };
                click(-1.0, 6.0);
                click(1.0, 6.0);
                click(1.0, 7.0);
                click(3.0, 9.0);  // a slip of the hand
                QTest::keyClick(canvas, Qt::Key_Backspace);
                click(-1.0, 7.0);
                QCOMPARE(editor.footprint().graphics.size(), had);  // nothing until it is closed
                click(-1.0, 6.0);
                QCOMPARE(editor.footprint().graphics.size(), had + 1);
                const FootprintGraphic& shape = editor.footprint().graphics.back();
                QCOMPARE(shape.kind, FootprintGraphic::Kind::Polygon);
                QCOMPARE(shape.points.size(), std::size_t{4});
                QVERIFY(near(shape.points[2].x, 1.0) && near(shape.points[2].y, 7.0));
                QVERIFY(near(shape.points[3].x, -1.0) && near(shape.points[3].y, 7.0));
                // The tool goes on: three more corners and Enter make a triangle; two corners make nothing.
                click(2.0, 6.0);
                click(3.0, 6.0);
                click(2.5, 7.0);
                QTest::keyClick(canvas, Qt::Key_Return);
                QCOMPARE(editor.footprint().graphics.size(), had + 2);
                QCOMPARE(editor.footprint().graphics.back().points.size(), std::size_t{3});
                click(2.0, 8.0);
                click(3.0, 8.0);
                QTest::keyClick(canvas, Qt::Key_Return);
                QCOMPARE(editor.footprint().graphics.size(), had + 2);
                QTest::keyClick(canvas, Qt::Key_Escape);
                QCOMPARE(canvas->draw(), PartCanvas::Draw::None);
                // Without the mouse the button adds a triangle for the table.
                byMouse->setChecked(false);
                addShape->click();
                QCOMPARE(editor.footprint().graphics.size(), had + 3);
                QCOMPARE(editor.footprint().graphics.back().kind, FootprintGraphic::Kind::Polygon);
                // Its corners are written in the table, and written there they change it.
                {
                    auto* table = editor.graphicsTable();
                    const int row = table->rowCount() - 1;
                    QCOMPARE(table->item(row, 8)->text().count(QLatin1Char(';')), 2);
                    table->item(row, 8)->setText("-1 -1; 1 -1; 1 1; -1 1");
                    QCOMPARE(editor.footprint().graphics.back().points,
                             (std::vector<Point>{{-fromMm(1), -fromMm(1)}, {fromMm(1), -fromMm(1)}, {fromMm(1), fromMm(1)}, {-fromMm(1), fromMm(1)}}));
                }
                // An arc: "+ Arc" adds half a circle for the table; with the mouse its start, its end and a point it passes.
                {
                    auto* addArc = editor.findChild<QPushButton*>("addFootprintArc");
                    QVERIFY(addArc && !addArc->isHidden());
                    const std::size_t hadArcs = editor.footprint().graphics.size();
                    addArc->click();
                    QCOMPARE(editor.footprint().graphics.size(), hadArcs + 1);
                    QCOMPARE(editor.footprint().graphics.back().kind, FootprintGraphic::Kind::Arc);
                    QCOMPARE(editor.footprint().graphics.back().radius, fromMm(1));
                    byMouse->setChecked(true);
                    addArc->click();
                    QCOMPARE(canvas->draw(), PartCanvas::Draw::Arc);
                    click(-2.0, 10.0);
                    click(2.0, 10.0);
                    QCOMPARE(editor.footprint().graphics.size(), hadArcs + 1);
                    click(0.0, 12.0);
                    QCOMPARE(editor.footprint().graphics.size(), hadArcs + 2);
                    const FootprintGraphic drawn = editor.footprint().graphics.back();
                    QCOMPARE(drawn.kind, FootprintGraphic::Kind::Arc);
                    Point centre;
                    Coord radius = 0;
                    QVERIFY(ctrleda::core::arcCentre(drawn, centre, radius));
                    QVERIFY(near(centre.x, 0.0) && near(centre.y, 10.0));
                    QVERIFY(std::abs(toMm(radius) - 2.0) < 0.06);
                    QTest::keyClick(canvas, Qt::Key_Escape);
                    byMouse->setChecked(false);
                    // Picked by its curve; its end is pulled by itself.
                    QSignalSpy pickedSpy(canvas, &PartCanvas::pickedGraphic);
                    click(0.0, 12.0);
                    QCOMPARE(pickedSpy.count(), 1);
                    QCOMPARE(pickedSpy.last().at(0).toInt(), static_cast<int>(hadArcs + 1));
                    pickedSpy.clear();
                    click(0.0, 10.0);  // the line between its ends is not the arc
                    QVERIFY(pickedSpy.isEmpty() || pickedSpy.last().at(0).toInt() != static_cast<int>(hadArcs + 1));
                    // Taken by its top and pulled, the arc bows to the other side; its ends stay.
                    {
                        const FootprintGraphic was = editor.footprint().graphics[hadArcs + 1];
                        const QPoint top = canvas->toScreen({0, fromMm(12)}).toPoint(), down = canvas->toScreen({0, fromMm(9)}).toPoint();
                        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, top);
                        QTest::mouseMove(canvas, (top + down) / 2);
                        QTest::mouseMove(canvas, down);
                        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, down);
                        const FootprintGraphic now = editor.footprint().graphics[hadArcs + 1];
                        QCOMPARE(now.kind, FootprintGraphic::Kind::Arc);
                        QCOMPARE(now.a, was.a);
                        QCOMPARE(now.b, was.b);
                        QVERIFY((now.radius > 0) != (was.radius > 0));
                        const Point through = ctrleda::core::arcMiddle(now.a, now.b, now.radius);
                        QVERIFY(near(through.x, 0.0) && near(through.y, 9.0));
                    }
                }
                // A corner of the triangle drawn before is pulled by itself.
                {
                    const std::vector<Point> before = editor.footprint().graphics[had + 1].points;
                    const Point target{before[2].x, before[2].y + fromMm(0.5)};
                    const QPoint p = canvas->toScreen(before[2]).toPoint(), q = canvas->toScreen(target).toPoint();
                    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, p);
                    QTest::mouseMove(canvas, (p + q) / 2);
                    QTest::mouseMove(canvas, q);
                    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, q);
                    const std::vector<Point>& after = editor.footprint().graphics[had + 1].points;
                    QCOMPARE(after[0], before[0]);
                    QCOMPARE(after[1], before[1]);
                    QVERIFY(std::abs(toMm(after[2].y) - toMm(target.y)) < 0.06);
                    QVERIFY(std::abs(toMm(after[2].x) - toMm(target.x)) < 0.06);
                }
            }
        }

        // Saved, it is the user's own part and is in the user's library file.
        QVERIFY(editor.changed());
        QVERIFY(editor.save());
        QVERIFY(!editor.changed());
        QVERIFY(session.library.count("MY_SOIC-8"));
        QVERIFY(session.ownFootprints.count("MY_SOIC-8"));

        // A symbol as a box from a list of pins.
        editor.setKind(LibraryEditor::Kind::Symbol);
        editor.startNew("MY_CHIP");
        editor.makeBox({{"1", "VCC", "left"}, {"2", "IN", "left"}, {"3", "OUT", "right"}, {"4", "GND", "bottom"}});
        QCOMPARE(editor.symbol().pins.size(), std::size_t{4});
        QVERIFY(!editor.symbol().graphics.empty());
        // A corner of the box is pulled by itself: the opposite corner stays, the pulled one lands on the grid.
        {
            canvas->fit();
            std::size_t boxAt = 0;
            while (boxAt < editor.symbol().graphics.size() && editor.symbol().graphics[boxAt].kind != SymbolGraphic::Kind::Rect) ++boxAt;
            QVERIFY(boxAt < editor.symbol().graphics.size());
            const SymbolGraphic before = editor.symbol().graphics[boxAt];
            const Point target{before.b.x + kSchematicGrid, before.b.y + kSchematicGrid};
            const QPoint p = canvas->toScreen(before.b).toPoint(), q = canvas->toScreen(target).toPoint();
            QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, p);
            QTest::mouseMove(canvas, (p + q) / 2);
            QTest::mouseMove(canvas, q);
            QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, q);
            QCOMPARE(editor.symbol().graphics[boxAt].a, before.a);
            QCOMPARE(editor.symbol().graphics[boxAt].b, target);
        }
        // An arc of a symbol with the mouse: its start, its end, a point it goes through.
        {
            const std::size_t had = editor.symbol().graphics.size();
            auto* byMouse = editor.findChild<QCheckBox*>("byMouse");
            auto* addShape = editor.findChild<QPushButton*>("addShape");
            QVERIFY(addShape->text().contains("Arc"));
            byMouse->setChecked(true);
            addShape->click();
            QCOMPARE(canvas->draw(), PartCanvas::Draw::Arc);
            const Point start{-4 * kSchematicGrid, 8 * kSchematicGrid}, end{4 * kSchematicGrid, 8 * kSchematicGrid};
            const Point through{0, 10 * kSchematicGrid};
            for (Point p : {start, end}) QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->toScreen(p).toPoint());
            QCOMPARE(editor.symbol().graphics.size(), had);  // the bow is still to come
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->toScreen(through).toPoint());
            QCOMPARE(editor.symbol().graphics.size(), had + 1);
            const SymbolGraphic& arc = editor.symbol().graphics.back();
            QCOMPARE(arc.kind, SymbolGraphic::Kind::Arc);
            QCOMPARE(arc.a, start);
            QCOMPARE(arc.b, end);
            QCOMPARE(arc.radius, 2 * kSchematicGrid);
            QTest::mouseClick(canvas, Qt::RightButton, Qt::NoModifier, canvas->toScreen({0, 0}).toPoint());
            QCOMPARE(canvas->draw(), PartCanvas::Draw::None);
            byMouse->setChecked(false);
        }
        // A polygon of a symbol with the mouse; one of its corners is pulled by itself; the table keeps its
        // corners when anything else of the part is typed; saved, it is in the library as a polygon.
        {
            const std::size_t had = editor.symbol().graphics.size();
            auto* byMouse = editor.findChild<QCheckBox*>("byMouse");
            auto* addPolygon = editor.findChild<QPushButton*>("addSymbolPolygon");
            QVERIFY(addPolygon && addPolygon->isVisibleTo(&editor));
            byMouse->setChecked(true);
            addPolygon->click();
            QCOMPARE(canvas->draw(), PartCanvas::Draw::Polygon);
            const Point c0{-4 * kSchematicGrid, 12 * kSchematicGrid}, c1{4 * kSchematicGrid, 12 * kSchematicGrid}, c2{0, 16 * kSchematicGrid};
            for (Point p : {c0, c1, c2, c0}) QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->toScreen(p).toPoint());
            QCOMPARE(editor.symbol().graphics.size(), had + 1);
            QCOMPARE(editor.symbol().graphics.back().kind, SymbolGraphic::Kind::Polygon);
            QCOMPARE(editor.symbol().graphics.back().points, (std::vector<Point>{c0, c1, c2}));
            QTest::mouseClick(canvas, Qt::RightButton, Qt::NoModifier, canvas->toScreen({0, 0}).toPoint());
            byMouse->setChecked(false);
            canvas->fit();
            // The top corner goes one grid up; the others stay.
            const Point up{0, 17 * kSchematicGrid};
            const QPoint p = canvas->toScreen(c2).toPoint(), q = canvas->toScreen(up).toPoint();
            QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, p);
            QTest::mouseMove(canvas, (p + q) / 2);
            QTest::mouseMove(canvas, q);
            QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, q);
            QCOMPARE(editor.symbol().graphics.back().points, (std::vector<Point>{c0, c1, up}));
            // With Alt: a click on a side adds a corner there, a click on a corner takes it away again.
            {
                const Point onSide{0, 12 * kSchematicGrid};  // the middle of the lower side
                QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->toScreen(onSide).toPoint());
                QCOMPARE(editor.symbol().graphics.back().points, (std::vector<Point>{c0, onSide, c1, up}));
                QVERIFY(editor.changed());
                QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->toScreen(onSide).toPoint());
                QCOMPARE(editor.symbol().graphics.back().points, (std::vector<Point>{c0, c1, up}));
                QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->toScreen(c0).toPoint());
                QCOMPARE(editor.symbol().graphics.back().points.size(), std::size_t{3});  // three stay
            }
            // Its row writes its corners; marking it filled in the table leaves them alone.
            auto* drawings = editor.graphicsTable();
            const int row = drawings->rowCount() - 1;
            QCOMPARE(drawings->item(row, 5)->text().count(QLatin1Char(';')), 2);
            drawings->item(row, 6)->setText(drawings->item(0, 6)->text() == "No" ? "Yes" : drawings->item(row, 6)->text());
            QVERIFY(editor.save());
            const SymbolGraphic& kept = session.symbols.at("MY_CHIP").graphics.back();
            QCOMPARE(kept.kind, SymbolGraphic::Kind::Polygon);
            QCOMPARE(kept.points, (std::vector<Point>{c0, c1, up}));
            // Corners written in the table: four now; words that are no corners leave them as they were.
            drawings->item(row, 5)->setText("0 0; 2.54 0; 2.54 2.54; 0 2.54");
            QCOMPARE(editor.symbol().graphics.back().points,
                     (std::vector<Point>{{0, 0}, {fromMm(2.54), 0}, {fromMm(2.54), fromMm(2.54)}, {0, fromMm(2.54)}}));
            drawings->item(row, 5)->setText("a corner");
            QCOMPARE(editor.symbol().graphics.back().points.size(), std::size_t{4});
            QVERIFY(editor.save());
            QCOMPARE(session.symbols.at("MY_CHIP").graphics.back().points.size(), std::size_t{4});
            // Without the mouse the button adds a triangle.
            addPolygon->click();
            QCOMPARE(editor.symbol().graphics.back().kind, SymbolGraphic::Kind::Polygon);
            QCOMPARE(editor.symbol().graphics.back().points.size(), std::size_t{3});
            editor.graphicsTable()->setCurrentCell(editor.graphicsTable()->rowCount() - 1, 0);
        }
        editor.addGraphic(SymbolGraphic::Kind::Circle);
        QVERIFY(editor.save());
        QVERIFY(session.ownSymbols.count("MY_CHIP"));

        // A symbol of several units: the column Unit of the pins and of the drawing says where each belongs,
        // and the drawing shows one unit at a time.
        auto* rows = editor.findChild<QTableWidget*>(QStringLiteral("rows"));
        auto* shown = editor.findChild<QComboBox*>(QStringLiteral("unitShown"));
        QVERIFY(rows);
        QVERIFY(shown);
        QCOMPARE(shown->count(), 1);
        rows->item(0, 8)->setText(QStringLiteral("1"));
        rows->item(1, 8)->setText(QStringLiteral("1"));
        rows->item(2, 8)->setText(QStringLiteral("2"));
        QVERIFY(editor.save());
        QCOMPARE(session.symbols.at("MY_CHIP").units, 2);
        QCOMPARE(session.symbols.at("MY_CHIP").pins[2].unit, 2);
        QCOMPARE(session.symbols.at("MY_CHIP").pins[3].unit, 0);
        // One pin's name and number moved on their own, written as x y in the table (S-02).
        QVERIFY(rows->item(1, 9));
        QVERIFY(rows->item(1, 9)->text().isEmpty());
        rows->item(1, 9)->setText(LengthBox::tableText(1.27) + " " + LengthBox::tableText(-0.635));
        rows->item(1, 10)->setText(LengthBox::tableText(0) + " " + LengthBox::tableText(2.54));
        QVERIFY(editor.save());
        QCOMPARE(session.symbols.at("MY_CHIP").pins[1].nameShift, (Point{fromMm(1.27), fromMm(-0.635)}));
        QCOMPARE(session.symbols.at("MY_CHIP").pins[1].numberShift, (Point{0, fromMm(2.54)}));
        QCOMPARE(session.symbols.at("MY_CHIP").pins[0].nameShift, Point{});
        QVERIFY(editor.open("MY_CHIP"));
        QVERIFY(!rows->item(1, 9)->text().isEmpty());
        QCOMPARE(shown->count(), 3);  // all, unit 1, unit 2
        // Opened, it shows its first unit (all of them lie over each other); all of them can still be chosen.
        QCOMPARE(editor.canvas()->shownUnit(), 1);
        QCOMPARE(shown->currentIndex(), 1);
        shown->setCurrentIndex(0);
        QCOMPARE(editor.canvas()->shownUnit(), 0);
        shown->setCurrentIndex(2);
        QCOMPARE(editor.canvas()->shownUnit(), 2);

        // A part that comes with the program is not changed: saving an edit of it makes the user's version.
        editor.setKind(LibraryEditor::Kind::Footprint);
        QVERIFY(editor.open("R_0603"));
        QVERIFY(!editor.removeOwn("R_0603"));
        editor.table()->item(0, 5)->setText("0.95");
        QVERIFY(editor.save());
        QVERIFY(session.ownFootprints.count("R_0603"));

        // A new session finds the user's parts in the file.
        ctrleda::mcp::Session later;
        QVERIFY(later.loadOwnLibrary(file.toStdString()));
        QCOMPARE(later.library.at("MY_SOIC-8").pads.size(), std::size_t{8});
        QCOMPARE(later.library.at("R_0603").pads[0].width, fromMm(0.95));
        QCOMPARE(later.symbols.at("MY_CHIP").pins.size(), std::size_t{4});
        // A part goes into another category: it is then the user's own, listed under that category, and
        // the file has it there. In the list it is dragged onto the name of the category.
        {
            const std::string before = ctrleda::core::footprintCategory(session.library.at("C_0603"));
            QVERIFY(before != "Connectors");
            QVERIFY(!session.ownFootprints.count("C_0603"));
            QVERIFY(editor.moveToCategory("C_0603", "Connectors"));
            QCOMPARE(QString::fromStdString(ctrleda::core::footprintCategory(session.library.at("C_0603"))), QString("Connectors"));
            QVERIFY(session.ownFootprints.count("C_0603"));
            QTreeWidgetItem* connectors = nullptr;
            for (int i = 0; i < editor.tree()->topLevelItemCount(); ++i) {
                if (editor.tree()->topLevelItem(i)->data(0, Qt::UserRole + 1).toString() == "Connectors") connectors = editor.tree()->topLevelItem(i);
            }
            QVERIFY(connectors);
            QVERIFY(connectors->flags() & Qt::ItemIsDropEnabled);
            bool listed = false;
            for (int i = 0; i < connectors->childCount(); ++i) {
                listed = listed || connectors->child(i)->data(0, Qt::UserRole).toString() == "C_0603";
                QVERIFY(connectors->child(i)->flags() & Qt::ItemIsDragEnabled);
            }
            QVERIFY(listed);
            ctrleda::mcp::Session reread;
            QVERIFY(reread.loadOwnLibrary(file.toStdString()));
            QCOMPARE(QString::fromStdString(reread.library.at("C_0603").fields.at("category")), QString("Connectors"));
            // The part that is open keeps what was typed and shows its new category when saved.
            QVERIFY(editor.open("R_0603"));
            editor.table()->item(0, 5)->setText("0.90");
            QVERIFY(editor.moveToCategory("R_0603", "Connectors"));
            QVERIFY(editor.save());
            QCOMPARE(session.library.at("R_0603").pads[0].width, fromMm(0.90));
            QCOMPARE(QString::fromStdString(session.library.at("R_0603").fields.at("category")), QString("Connectors"));
            // Dropped in the list: a row of one category onto another category, or onto a part of it.
            const auto rowOf = [&](const QString& name, QTreeWidgetItem*& group) {
                for (int i = 0; i < editor.tree()->topLevelItemCount(); ++i) {
                    QTreeWidgetItem* top = editor.tree()->topLevelItem(i);
                    for (int k = 0; k < top->childCount(); ++k) {
                        if (top->child(k)->data(0, Qt::UserRole).toString() == name) {
                            group = top;
                            return top->child(k);
                        }
                    }
                }
                return static_cast<QTreeWidgetItem*>(nullptr);
            };
            QTreeWidgetItem *fromGroup = nullptr, *toGroup = nullptr;
            QTreeWidgetItem* diode = rowOf("SOT-23", fromGroup);
            QTreeWidgetItem* onto = rowOf("C_0603", toGroup);
            QVERIFY(diode && onto && fromGroup != toGroup);
            QVERIFY(!editor.dropOn(diode, fromGroup));  // onto its own category: nothing
            QVERIFY(!editor.dropOn(fromGroup, toGroup)); // a category itself is not dragged
            QVERIFY(editor.dropOn(diode, onto));
            QCOMPARE(QString::fromStdString(ctrleda::core::footprintCategory(session.library.at("SOT-23"))), QString("Connectors"));
            editor.setGrouping(LibraryEditor::Grouping::Library);
            QTreeWidgetItem* anyGroup = nullptr;
            QVERIFY(!editor.dropOn(rowOf("MountingHole_3.2mm_M3", anyGroup), editor.tree()->topLevelItem(0)));  // only by category
            editor.setGrouping(LibraryEditor::Grouping::Category);
            // Nothing by that name, or no category: refused.
            QString why;
            QVERIFY(!editor.moveToCategory("NO_SUCH_PART", "Connectors", &why));
            QVERIFY(!why.isEmpty());
            QVERIFY(!editor.moveToCategory("C_0603", "  "));
        }
        QVERIFY(editor.removeOwn("MY_SOIC-8"));
        QVERIFY(!session.library.count("MY_SOIC-8"));
        qunsetenv("CTRLEDA_USER_LIBRARY");
    }

    void theSchematicIsSimulatedAndItsCurvesShown() {
        // An RC low pass fed by a step: V1 between IN and ground, R1 from IN to OUT, C1 from OUT to ground.
        ctrleda::mcp::Session session;
        Schematic& schematic = session.board.schematic;
        const auto put = [&](const char* symbol, const char* reference, double x, const char* value) {
            SchSymbol part = makeSchSymbol(schematic, builtinSymbols().at(symbol));
            part.reference = reference;
            part.value = value;
            part.position = {fromMm(x), 0};
            schematic.symbols.push_back(part);
            return pinPosition(part, part.symbol.pins[0]);
        };
        put("R", "V1", 0, "");
        schematic.symbols[0].fields["spice_model"] = "DC 0 AC 1 PULSE(0 5 0 1n 1n 1 2)";
        put("R", "R1", 10.16, "1k");
        put("C", "C1", 20.32, "100n");
        const auto pins = [&](int i) {
            const SchSymbol& part = schematic.symbols[static_cast<std::size_t>(i)];
            return std::pair{pinPosition(part, part.symbol.pins[0]), pinPosition(part, part.symbol.pins[1])};
        };
        schematic.labels = {{"IN", pins(0).first}, {"IN", pins(1).first}, {"OUT", pins(1).second}, {"OUT", pins(2).first},
                            {"GND", pins(0).second}, {"GND", pins(2).second}};
        SimulationWindow window(session);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* nets = window.findChild<QListWidget*>("nets");
        QCOMPARE(nets->count(), 2);   // IN and OUT; ground is no probe
        QCOMPARE(window.findChild<QComboBox*>("source")->count(), 1);
        // Probes picked on the schematic: a net is ticked, a current goes into the field of more probes.
        QVERIFY(window.findChild<QPushButton*>("pickProbes"));
        QCOMPARE(window.addProbes({"OUT", "i(V1)", "OUT"}), 2);
        QCOMPARE(window.probes().size(), std::size_t{2});
        QCOMPARE(window.findChild<QLineEdit*>("moreProbes")->text(), QStringLiteral("i(V1)"));
        QCOMPARE(window.addProbes({"OUT"}), 0);
        window.findChild<QLineEdit*>("moreProbes")->clear();
        for (int i = 0; i < nets->count(); ++i) nets->item(i)->setCheckState(Qt::Unchecked);
        // What makes no sense is said before ngspice is asked.
        auto* kind = window.findChild<QComboBox*>("analysis");
        kind->setCurrentIndex(kind->findData(static_cast<int>(ctrleda::io::SimAnalysis::Kind::Tran)));
        window.findChild<QLineEdit*>("tranStop")->setText("0");
        QVERIFY(!window.run());
        QVERIFY(!window.findChild<QLabel*>("status")->text().isEmpty());
        window.findChild<QLineEdit*>("tranStep")->setText("2u");
        window.findChild<QLineEdit*>("tranStop")->setText("1m");
        const ctrleda::io::SimAnalysis set = window.analysis();
        QCOMPARE(set.step, 2e-6);
        QCOMPARE(set.stop, 1e-3);
        for (int i = 0; i < nets->count(); ++i) nets->item(i)->setCheckState(Qt::Checked);
        window.findChild<QLineEdit*>("moreProbes")->setText("i(V1)");
        QCOMPARE(window.probes().size(), std::size_t{3});
        // Several runs: a part through values, or Monte Carlo; what makes no sense is said.
        auto* runs = window.findChild<QComboBox*>("runs");
        QVERIFY(window.runs().empty());
        runs->setCurrentIndex(1);
        QVERIFY(window.findChild<QComboBox*>("sweepPart")->findText("R1") >= 0);
        window.findChild<QComboBox*>("sweepPart")->setCurrentText("R1");
        window.findChild<QLineEdit*>("sweepStart")->setText("1k");
        window.findChild<QLineEdit*>("sweepStop")->setText("2k");
        window.findChild<QLineEdit*>("sweepStep")->setText("1k");
        QCOMPARE(window.runs().size(), std::size_t{2});
        window.findChild<QLineEdit*>("sweepStep")->setText("-1k");
        QVERIFY(!window.run());
        window.findChild<QLineEdit*>("sweepStep")->setText("1k");
        runs->setCurrentIndex(2);
        window.findChild<QSpinBox*>("mcRuns")->setValue(5);
        QCOMPARE(window.runs().size(), std::size_t{5});
        QCOMPARE(window.runs()[0].label, std::string("nominal"));
        runs->setCurrentIndex(0);
        // A model of the library for a part: one step to undo.
        QVERIFY(window.findChild<QPushButton*>("models"));
        QVERIFY(window.giveModel("C1", "1N4148"));
        QCOMPARE(session.board.schematic.symbols[2].fields.at("spice_model"), std::string("1N4148"));
        QVERIFY(session.undo());
        QVERIFY(session.board.schematic.symbols[2].fields.count("spice_model") == 0);
        QVERIFY(!window.giveModel("NONE", "1N4148"));
        QVERIFY(!window.giveModel("C1", "NONE"));
        if (ctrleda::io::findNgspice().empty()) QSKIP("ngspice is not installed here");
        QVERIFY2(window.run(), qPrintable(window.findChild<QLabel*>("status")->text()));
        // After five time constants (0.5 ms) OUT is nearly at 5 V.
        const auto curves = window.findChild<SimulationPlot*>()->curves();
        QCOMPARE(curves.size(), std::size_t{3});
        QVERIFY(std::abs(curves[1].second.back() - 5.0) < 0.05);
        // AC: -3 dB near 1.59 kHz (the next point of 20 a decade lies a little above it).
        kind->setCurrentIndex(kind->findData(static_cast<int>(ctrleda::io::SimAnalysis::Kind::Ac)));
        window.findChild<QLineEdit*>("moreProbes")->clear();
        QVERIFY(window.run());
        QVERIFY(window.findChild<QCheckBox*>("phase")->isVisibleTo(&window));
        const auto gain = window.findChild<SimulationPlot*>()->curves()[1];
        double atCorner = 0;
        for (std::size_t i = 0; i < gain.first.size(); ++i) {
            if (gain.first[i] >= 1591) { atCorner = gain.second[i]; break; }
        }
        QVERIFY2(std::abs(atCorner + 3) < 1.0, qPrintable(QString::number(atCorner) + " " + QString::number(gain.first.size()) + " " + QString::number(gain.first.empty() ? 0 : gain.first.back())));
        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) {
            QTest::qWait(50);
            window.grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/simulation-ac.png"));
        }
        // The operating point as a table.
        kind->setCurrentIndex(kind->findData(static_cast<int>(ctrleda::io::SimAnalysis::Kind::Op)));
        QVERIFY(window.run());
        QVERIFY(window.findChild<QTableWidget*>("values")->rowCount() >= 2);
        // R1 through two values in time: each net once for each run.
        kind->setCurrentIndex(kind->findData(static_cast<int>(ctrleda::io::SimAnalysis::Kind::Tran)));
        runs->setCurrentIndex(1);
        QVERIFY2(window.run(), qPrintable(window.findChild<QLabel*>("status")->text()));
        QCOMPARE(window.result().names.size(), std::size_t{1 + 2 * 2});
        QVERIFY(QString::fromStdString(window.result().names[3]).endsWith("[R1=2000]"));
        auto* plot = window.findChild<SimulationPlot*>();
        QVERIFY(!plot->spread());
        // Monte Carlo: a colour and a line of values for each net, the least and the most of its runs around the nominal one.
        runs->setCurrentIndex(2);
        QVERIFY2(window.run(), qPrintable(window.findChild<QLabel*>("status")->text()));
        QVERIFY(plot->spread());
        plot->setCursors(1e-4, std::numeric_limits<double>::quiet_NaN());
        QCOMPARE(plot->cursorLines().size(), qsizetype{1 + 2});   // the head, IN and OUT
        for (int c = 0; c < static_cast<int>(window.result().names.size()) - 1; ++c) {
            if (!plot->nominal(c) || plot->probeOf(c) != "v(out)") continue;
            const auto [low, high] = plot->spreadAt(c, 1e-4);
            QVERIFY(low < plot->valueAt(c, 1e-4) && plot->valueAt(c, 1e-4) < high);
        }
        QVERIFY(!plot->grab().isNull());
        runs->setCurrentIndex(0);
    }

    void simulationCurvesHaveGraphsByUnitAndTwoCursors() {
        // A charging RC as ngspice would give it: two voltages and a current over 1 ms.
        ctrleda::io::SimResult result;
        result.names = {"time", "v(in)", "v(out)", "i(v1)"};
        result.real.assign(4, {});
        for (int i = 0; i <= 100; ++i) {
            const double t = i * 1e-5;
            result.real[0].push_back(t);
            result.real[1].push_back(5.0);
            result.real[2].push_back(5.0 * (1 - std::exp(-t / 1e-4)));
            result.real[3].push_back(-5e-3 * std::exp(-t / 1e-4));
        }
        SimulationPlot plot;
        plot.resize(900, 600);
        plot.setResult(result);
        plot.show();
        QVERIFY(QTest::qWaitForWindowExposed(&plot));
        // Volts together, amperes apart; or each curve alone.
        QCOMPARE(plot.panes(), (std::vector<std::vector<int>>{{0, 1}, {2}}));
        plot.setSeparate(true);
        QCOMPARE(plot.panes().size(), std::size_t{3});
        plot.setSeparate(false);
        // Between two points the value is laid on the line between them.
        QVERIFY(std::abs(plot.valueAt(1, 1.5e-5) - (plot.valueAt(1, 1e-5) + plot.valueAt(1, 2e-5)) / 2) < 1e-9);
        // A click puts A, Shift+click B, at the x under the mouse.
        const QRectF area = QRectF(plot.rect()).adjusted(64, 14, -14, -40);
        const auto pixel = [&](double t) { return QPoint(static_cast<int>(std::lround(area.left() + t / 1e-3 * area.width())), static_cast<int>(area.center().y())); };
        QTest::mouseClick(&plot, Qt::LeftButton, Qt::NoModifier, pixel(1e-4));
        QVERIFY(std::abs(plot.cursorA() - 1e-4) < 3e-6);
        QVERIFY(!std::isfinite(plot.cursorB()));
        QTest::mouseClick(&plot, Qt::LeftButton, Qt::ShiftModifier, pixel(5e-4));
        QVERIFY(std::abs(plot.cursorB() - 5e-4) < 3e-6);
        // Exactly where asked: at one time constant v(out) is 63 % of 5 V; the box says it, with the difference.
        plot.setCursors(1e-4, 5e-4);
        const QStringList lines = plot.cursorLines();
        QCOMPARE(lines.size(), 4);
        QVERIFY2(lines[0].contains(QStringLiteral("Δ 400µs")) && lines[0].contains(QStringLiteral("1/Δ 2.5kHz")), qPrintable(lines[0]));
        QVERIFY2(lines[2].startsWith(QStringLiteral("v(out):")) && lines[2].contains(QStringLiteral("A 3.16")), qPrintable(lines[2]));
        QVERIFY2(lines[3].contains(QStringLiteral("mA")), qPrintable(lines[3]));
        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) {
            QTest::qWait(50);
            plot.grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/simulation-cursors.png"));
        }
        // Esc takes them away; a new result keeps only cursors that lie in it.
        plot.setFocus();
        QTest::keyClick(&plot, Qt::Key_Escape);
        QVERIFY(!std::isfinite(plot.cursorA()) && !std::isfinite(plot.cursorB()));
        plot.setCursors(5e-4, 2e-3);
        plot.setResult(result);
        QVERIFY(std::isfinite(plot.cursorA()));
        QVERIFY(!std::isfinite(plot.cursorB()));
    }

    void picturesAndTablesArePutOnTheSheetMovedEditedAndRemoved() {
        ctrleda::mcp::Session session;
        Schematic& schematic = session.board.schematic;
        SchematicView view(session);
        view.resize(1000, 700);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        // A picture from a file the window draws itself.
        QTemporaryDir folder;
        QImage drawn(300, 100, QImage::Format_RGB32);
        drawn.fill(Qt::darkCyan);
        drawn.setDotsPerMeterX(11811);
        drawn.setDotsPerMeterY(11811);
        const QString path = folder.filePath("logo.png");
        QVERIFY(drawn.save(path));
        const SchImage picture = properties::readImageFile(&view, path);
        QVERIFY(!picture.data.empty());
        QVERIFY(std::abs(toMm(picture.width) - 25.4) < 0.05);
        view.addImage({fromMm(10.16), fromMm(10.16)}, picture);
        QCOMPARE(schematic.images.size(), std::size_t{1});
        QCOMPARE(view.selection().kind, SchematicView::Selection::Kind::Image);
        SchTable table;
        table.resize(2, 2);
        view.addTable({fromMm(60.96), fromMm(30.48)}, table);
        QCOMPARE(view.selection().kind, SchematicView::Selection::Kind::Table);
        view.fit();
        const auto at = [&](Point p) { return view.toScreen(p).toPoint(); };
        // A click inside the picture takes it, a drag moves it on the grid.
        const Point middle{schematic.images[0].at.x + schematic.images[0].width / 2, schematic.images[0].at.y + schematic.images[0].height / 2};
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(middle));
        QCOMPARE(view.selection().kind, SchematicView::Selection::Kind::Image);
        const Point before = schematic.images[0].at;
        const QPoint press = at(middle), release = at({middle.x + fromMm(5.08), middle.y});
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseMove(&view, (press + release) / 2);
        QTest::mouseMove(&view, release);
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, release);
        QCOMPARE(schematic.images[0].at, (Point{before.x + fromMm(5.08), before.y}));
        // The table's window: cells, a row more, its widths.
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QSpinBox*>("rows")->setValue(3);
            auto* cells = dialog->findChild<QTableWidget*>("cells");
            QCOMPARE(cells->rowCount(), 3);
            cells->setItem(0, 0, new QTableWidgetItem("Rev"));
            cells->setItem(2, 1, new QTableWidgetItem("B"));
            dialog->findChild<QLineEdit*>("columnWidths")->setText("12.7 30");
            dialog->accept();
        });
        QVERIFY(properties::editTable(nullptr, session, schematic, 0));
        QCOMPARE(schematic.tables[0].rows.size(), std::size_t{3});
        QCOMPARE(QString::fromStdString(schematic.tables[0].cells[0][0]), QString("Rev"));
        QCOMPARE(QString::fromStdString(schematic.tables[0].cells[2][1]), QString("B"));
        QCOMPARE(schematic.tables[0].columns, (std::vector<Coord>{fromMm(12.7), fromMm(30)}));
        // The two cells of the first row joined into one and put in the middle; then split again.
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto* cells = dialog->findChild<QTableWidget*>("cells");
            cells->setRangeSelected(QTableWidgetSelectionRange(0, 0, 0, 1), true);
            dialog->findChild<QToolButton*>("mergeCells")->click();
            QCOMPARE(cells->columnSpan(0, 0), 2);
            dialog->findChild<QToolButton*>("alignCenter")->click();
            cells->clearSelection();
            cells->setCurrentCell(2, 1);
            dialog->findChild<QToolButton*>("alignRight")->click();
            dialog->accept();
        });
        QVERIFY(properties::editTable(nullptr, session, schematic, 0));
        QCOMPARE(schematic.tables[0].merged.size(), std::size_t{1});
        QCOMPARE(schematic.tables[0].merged[0].columns, 2);
        QCOMPARE(schematic.tables[0].alignOf(0, 0), 'c');
        QCOMPARE(schematic.tables[0].alignOf(2, 1), 'r');
        QCOMPARE(schematic.tables[0].alignOf(1, 0), 'l');
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto* cells = dialog->findChild<QTableWidget*>("cells");
            QCOMPARE(cells->columnSpan(0, 0), 2);   // as it was kept
            cells->setCurrentCell(0, 0);
            dialog->findChild<QToolButton*>("splitCells")->click();
            dialog->accept();
        });
        QVERIFY(properties::editTable(nullptr, session, schematic, 0));
        QVERIFY(schematic.tables[0].merged.empty());
        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) {
            view.refresh();
            view.fit();
            QTest::qWait(50);
            view.grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/sheet-image-table.png"));
        }
        // Copied and pasted, then everything removed and brought back.
        view.select({SchematicView::Selection::Kind::Table, 0});
        view.copySelected();
        view.paste();
        QCOMPARE(schematic.tables.size(), std::size_t{2});
        view.selectAll();
        view.deleteSelected();
        QVERIFY(schematic.images.empty());
        QVERIFY(schematic.tables.empty());
        session.undo();
        view.refresh();
        QCOMPARE(schematic.tables.size(), std::size_t{2});
        QCOMPARE(schematic.images.size(), std::size_t{1});
    }

    void whatIsPastedHangsOnTheCursorAndAWireGoesTheWayTheMouseWent() {
        ctrleda::mcp::Session session;
        Schematic& schematic = session.board.schematic;
        SchSymbol part = makeSchSymbol(schematic, builtinSymbols().at("R"));
        part.position = {fromMm(50.8), fromMm(50.8)};
        schematic.symbols.push_back(part);
        SchematicView view(session);
        view.resize(1000, 700);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto at = [&](Point p) { return view.toScreen(p).toPoint(); };

        // Pasted: the copy follows the mouse and stays where the click puts it, as in KiCad.
        view.select({SchematicView::Selection::Kind::Symbol, 0});
        view.copySelected();
        const QPoint start = at({fromMm(76.2), fromMm(50.8)});
        QTest::mouseMove(&view, start);
        view.paste();
        QCOMPARE(schematic.symbols.size(), std::size_t{2});
        const Point pasted = schematic.symbols[1].position;
        const QPoint later = start + QPoint(0, 120);
        QTest::mouseMove(&view, start + QPoint(0, 60));
        QTest::mouseMove(&view, later);
        QVERIFY(schematic.symbols[1].position.y < pasted.y);  // it went down with the mouse
        const Point moved = schematic.symbols[1].position;
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, later);
        QTest::mouseMove(&view, later + QPoint(80, 0));
        QCOMPARE(schematic.symbols[1].position, moved);  // put down: it no longer follows
        // Esc takes a paste back.
        view.paste();
        QCOMPARE(schematic.symbols.size(), std::size_t{3});
        QTest::keyClick(&view, Qt::Key_Escape);
        QCOMPARE(schematic.symbols.size(), std::size_t{2});
        // M picks what is selected up and moves it.
        view.select({SchematicView::Selection::Kind::Symbol, 1});
        QTest::mouseMove(&view, later);
        QTest::keyClick(&view, Qt::Key_M);
        QTest::mouseMove(&view, later + QPoint(60, 0));
        QTest::mouseMove(&view, later + QPoint(120, 0));
        QVERIFY(schematic.symbols[1].position.x > moved.x);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, later + QPoint(120, 0));

        // A wire from a pin that points sideways, the mouse going down first and then to the left: its first
        // piece goes down, not through the part.
        schematic.wires.clear();
        Point pin = pinPosition(schematic.symbols[0], schematic.symbols[0].symbol.pins[0]);
        view.setTool(SchematicView::Tool::Wire);
        QTest::mouseMove(&view, at(pin));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(pin));
        const Point below = {pin.x, pin.y - 4 * kSchematicGrid};
        const Point end = {pin.x - 6 * kSchematicGrid, pin.y - 4 * kSchematicGrid};
        QTest::mouseMove(&view, at(below));
        QTest::mouseMove(&view, at(end));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(end));
        QTest::keyClick(&view, Qt::Key_Escape);
        QVERIFY(!schematic.wires.empty());
        QCOMPARE(schematic.wires.front().a, pin);
        QCOMPARE(schematic.wires.front().b.x, pin.x);  // the first piece runs upright

        // W4: with the select tool, a click on the open end of a pin starts a wire there (KiCad's auto-start);
        // when it is finished the tool is the select tool again.
        schematic.wires.clear();
        view.setTool(SchematicView::Tool::Select);
        session.notify();
        view.refresh();
        const Point other = pinPosition(schematic.symbols[0], schematic.symbols[0].symbol.pins[1]);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(other));
        QCOMPARE(view.tool(), SchematicView::Tool::Wire);
        const Point away = {other.x + 4 * kSchematicGrid, other.y};
        QTest::mouseMove(&view, at(away));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(away));
        QTest::keyClick(&view, Qt::Key_Escape);
        QCOMPARE(view.tool(), SchematicView::Tool::Select);
        QVERIFY(!schematic.wires.empty());
        QCOMPARE(schematic.wires.front().a, other);

        // W2: the part is dragged; the wire on its pin stays on the pin, its far end stays where it was.
        const Point farEnd = schematic.wires.front().b;
        SchLabel name;
        name.net = "SIG";
        name.at = farEnd;
        schematic.labels.push_back(name);
        const Point body = schematic.symbols[0].position;
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, at(body));
        QTest::mouseMove(&view, at({body.x, body.y + 4 * kSchematicGrid}));
        QTest::mouseMove(&view, at({body.x, body.y + 8 * kSchematicGrid}));
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at({body.x, body.y + 8 * kSchematicGrid}));
        QCOMPARE(schematic.symbols[0].position.y, body.y + 8 * kSchematicGrid);
        const Point moved1 = pinPosition(schematic.symbols[0], schematic.symbols[0].symbol.pins[1]);
        bool onPin = false, farStays = false;
        for (const SchWire& wire : schematic.wires) {
            onPin = onPin || wire.a == moved1 || wire.b == moved1;
            farStays = farStays || wire.a == farEnd || wire.b == farEnd;
        }
        QVERIFY(onPin);
        QVERIFY(farStays);
        QCOMPARE(schematic.labels.back().at, farEnd);  // the net name at the far end stays with it
    }

    // STMBL 5.0: two sheet boxes joined by RX and TX one step apart. Dragged down past the other wire, the two bends
    // came to lie over each other and joined RX with TX.
    void aDraggedSheetBoxDoesNotJoinItsWires() {
        ctrleda::mcp::Session drawn;
        Schematic& sheet = drawn.board.schematic;
        const Coord g = kSchematicGrid;
        SchSheetBox left, right;
        left.name = "ctrl", right.name = "hv";
        left.position = {20 * g, 20 * g}, right.position = {40 * g, 20 * g};
        left.width = right.width = 8 * g;
        left.height = right.height = 6 * g;
        left.pins = {{"RX", {28 * g, 23 * g}}, {"TX", {28 * g, 22 * g}}};
        right.pins = {{"RX", {40 * g, 23 * g}}, {"TX", {40 * g, 22 * g}}};
        sheet.addSheet(left);
        sheet.addSheet(right);
        sheet.wires = {{left.pins[0].at, right.pins[0].at}, {left.pins[1].at, right.pins[1].at}};
        const auto apart = [&] {
            // No end of a wire that starts at RX lies on one that starts at TX.
            std::vector<char> side(sheet.wires.size(), 0);
            const auto spread = [&](Point from, char mark) {
                std::vector<Point> open{from};
                while (!open.empty()) {
                    const Point p = open.back();
                    open.pop_back();
                    for (std::size_t w = 0; w < sheet.wires.size(); ++w) {
                        const SchWire& wire = sheet.wires[w];
                        const bool on = p.x >= std::min(wire.a.x, wire.b.x) && p.x <= std::max(wire.a.x, wire.b.x) && p.y >= std::min(wire.a.y, wire.b.y) && p.y <= std::max(wire.a.y, wire.b.y);
                        if (!on || (side[w] & mark)) continue;
                        side[w] = static_cast<char>(side[w] | mark);
                        open.push_back(wire.a);
                        open.push_back(wire.b);
                    }
                }
            };
            spread(sheet.boxes[0].pins[0].at, 1);
            spread(sheet.boxes[0].pins[1].at, 2);
            return std::none_of(side.begin(), side.end(), [](char s) { return s == 3 || s == 0; });
        };
        QVERIFY(apart());
        SchematicView view(drawn);
        view.resize(1000, 700);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const QPoint from = view.toScreen({24 * g, 21 * g}).toPoint(), to = view.toScreen({19 * g, 12 * g}).toPoint();
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(&view, (from + to) / 2);
        QVERIFY(apart());
        QTest::mouseMove(&view, to);
        QVERIFY(apart());
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, to);
        QCOMPARE(sheet.boxes[0].position, (Point{15 * g, 11 * g}));
        QVERIFY(apart());
        // Turned, its wires go along too.
        view.rotateSelected();
        QVERIFY(apart());
        drawn.undo();
        drawn.undo();
        QCOMPARE(sheet.wires.size(), std::size_t(2));

        // The right button: a click selects and asks for the menu, a drag slides the sheet and asks for nothing.
        QSignalSpy menu(&view, &SchematicView::menuWanted);
        view.select({});
        const QPoint box = view.toScreen({24 * g, 21 * g}).toPoint();
        QTest::mouseClick(&view, Qt::RightButton, Qt::NoModifier, box);
        QCOMPARE(menu.count(), 1);
        QCOMPARE(view.selection().kind, SchematicView::Selection::Kind::Sheet);
        QTest::mousePress(&view, Qt::RightButton, Qt::NoModifier, box);
        QTest::mouseMove(&view, box + QPoint(60, 20));
        QTest::mouseRelease(&view, Qt::RightButton, Qt::NoModifier, box + QPoint(60, 20));
        QCOMPARE(menu.count(), 1);
    }

    void altClickInTheSchematicListsWhatIsUnderTheCursor() {
        ctrleda::mcp::Session drawn;
        Schematic& sheet = drawn.board.schematic;
        sheet.wires.push_back({{fromMm(25.4), fromMm(25.4)}, {fromMm(50.8), fromMm(25.4)}});
        SchLabel label;
        label.net = "SDA";
        label.at = {fromMm(38.1), fromMm(25.4)};
        sheet.labels.push_back(label);
        SchematicView view(drawn);
        view.resize(1000, 700);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTimer::singleShot(50, &view, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            QVERIFY(menu);
            QAction* wireRow = nullptr;
            for (QAction* action : menu->actions()) if (action->text() == "Wire") wireRow = action;
            QVERIFY(wireRow);
            menu->setActiveAction(wireRow);
            QTest::keyClick(menu, Qt::Key_Return);
        });
        // R turns a sheet box with its pins (KiCad's fix R8).
        {
            SchSheetBox box;
            box.name = "power";
            box.position = {fromMm(76.2), fromMm(76.2)};
            box.pins.push_back({"IN", {box.position.x, box.position.y + 2 * kSchematicGrid}, LabelShape::Input});
            const int at = sheet.addSheet(box);
            view.select({SchematicView::Selection::Kind::Sheet, at});
            view.rotateSelected();
            QCOMPARE(sheet.boxes[static_cast<std::size_t>(at)].width, box.height);
            QCOMPARE(sheet.boxes[static_cast<std::size_t>(at)].pins[0].at.y, sheet.boxes[static_cast<std::size_t>(at)].position.y);
            drawn.undo();
            view.select({});
        }
        // A plain click takes the net name; Alt+click lets the wire under it be taken.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::AltModifier, view.toScreen(label.at).toPoint());
        QCOMPARE(view.selected().size(), std::size_t{1});
        QCOMPARE(view.selected().front().kind, SchematicView::Selection::Kind::Wire);
    }

    void aCornerOfAnAreaGoesToAPlaceTypedIn() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        ctrleda::mcp::Session& session = window.session();
        session.board.setRectangularOutline(fromMm(40), fromMm(30));
        Keepout area;
        area.outline = {{fromMm(5), fromMm(5)}, {fromMm(15), fromMm(5)}, {fromMm(15), fromMm(15)}, {fromMm(5), fromMm(15)}};
        session.board.keepouts.push_back(area);
        session.notify();
        window.showBoard();
        auto* board = window.findChild<BoardView*>();
        QTest::qWait(50);   // the board fitted into the window first
        board->select({BoardView::Selection::Kind::Keepout, 0});
        QTest::mouseMove(board, board->toScreen({fromMm(14), fromMm(14)}).toPoint());   // near the corner at (15, 15)
        double shown = 0;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("moveCornerTo");
            if (!dialog) return;
            shown = dialog->findChild<QDoubleSpinBox*>("x")->value();
            dialog->findChild<QDoubleSpinBox*>("x")->setValue(20.5);
            dialog->findChild<QDoubleSpinBox*>("y")->setValue(18);
            dialog->accept();
        });
        window.findChild<QAction*>("cmd:Move Corner To...")->trigger();
        QCOMPARE(shown, 15.0);   // the corner nearest the cursor, from the origin
        QCOMPARE(session.board.keepouts[0].outline[2], (Point{fromMm(20.5), fromMm(18)}));
        QCOMPARE(session.board.keepouts[0].outline[0], (Point{fromMm(5), fromMm(5)}));
        session.undo();
        QCOMPARE(session.board.keepouts[0].outline[2], (Point{fromMm(15), fromMm(15)}));
    }

    void aPartIsPutAtAPlaceGivenFromTheGridOrigin() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        ctrleda::mcp::Session& session = window.session();
        session.board.setRectangularOutline(fromMm(40), fromMm(30));
        session.board.gridOrigin = {fromMm(5), fromMm(5)};
        Footprint part = session.library.at("R_0603");
        part.reference = "R1";
        part.position = {fromMm(20), fromMm(15)};
        session.board.footprints.push_back(part);
        session.notify();
        window.showBoard();
        auto* board = window.findChild<BoardView*>();
        board->select({BoardView::Selection::Kind::Footprint, 0});
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("positionRelative");
            QVERIFY(dialog);
            QCOMPARE(dialog->findChild<QDoubleSpinBox*>("x")->value(), 15.0);   // where it is now, from the origin
            dialog->findChild<QDoubleSpinBox*>("x")->setValue(2.5);
            dialog->findChild<QDoubleSpinBox*>("y")->setValue(-1);
            dialog->accept();
        });
        window.findChild<QAction*>("cmd:Position Relative to the Grid Origin...")->trigger();
        QCOMPARE(session.board.footprints[0].position, (Point{fromMm(7.5), fromMm(4)}));
    }

    void findLooksOnlyInTheSelectionWhenAsked() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        ctrleda::mcp::Session& session = window.session();
        window.showSchematic();
        Schematic& sheet = session.board.schematic;
        for (int i = 0; i < 4; ++i) {
            SchSymbol r = makeSchSymbol(sheet, builtinSymbols().at("R"));
            r.reference = "R" + std::to_string(i + 1);
            r.value = "10k";
            r.position = {fromMm(25.4 * (i + 1)), fromMm(50.8)};
            sheet.symbols.push_back(r);
        }
        session.notify();
        auto* schematic = window.findChild<SchematicView*>();
        QTest::mouseClick(schematic, Qt::LeftButton, Qt::NoModifier, schematic->toScreen(sheet.symbols[1].position).toPoint());
        QTest::mouseClick(schematic, Qt::LeftButton, Qt::ShiftModifier, schematic->toScreen(sheet.symbols[2].position).toPoint());
        QCOMPARE(schematic->selected().size(), std::size_t{2});
        window.findChild<QAction*>("cmd:Find...")->trigger();
        auto* dialog = window.findChild<QDialog*>("find");
        QVERIFY(dialog);
        auto* inSelection = dialog->findChild<QCheckBox*>("inSelection");
        QVERIFY(inSelection->isChecked());   // several selected: the search is in them
        dialog->findChild<QLineEdit*>("what")->setText("10k");
        auto* results = dialog->findChild<QTreeWidget*>("results");
        QCOMPARE(results->topLevelItemCount(), 2);
        QVERIFY(!dialog->findChild<QPushButton*>("replaceAll")->isEnabled());
        inSelection->setChecked(false);
        QCOMPARE(results->topLevelItemCount(), 4);
        dialog->close();
    }

    void theNumberPartsDialogNumbersFromAChosenNumberAndOnlyTheSelected() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        ctrleda::mcp::Session& session = window.session();
        window.showSchematic();
        Schematic& sheet = session.board.schematic;
        for (int i = 0; i < 3; ++i) {
            SchSymbol r = makeSchSymbol(sheet, builtinSymbols().at("R"));
            r.reference = "R" + std::to_string(i + 1);
            r.position = {fromMm(25.4 * (i + 1)), fromMm(50.8)};
            sheet.symbols.push_back(r);
        }
        session.notify();
        auto* schematic = window.findChild<SchematicView*>();
        schematic->select({SchematicView::Selection::Kind::Symbol, 2});
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("numberParts");
            QVERIFY(dialog);
            QCOMPARE(dialog->findChild<QComboBox*>("scope")->currentIndex(), 1);  // a part is selected: the selected only
            dialog->findChild<QComboBox*>("which")->setCurrentIndex(1);
            dialog->findChild<QSpinBox*>("first")->setValue(10);
            dialog->accept();
        });
        window.findChild<QAction*>("cmd:Number Parts...")->trigger();
        QCOMPARE(sheet.symbols[0].reference, std::string("R1"));
        QCOMPARE(sheet.symbols[1].reference, std::string("R2"));
        QCOMPARE(sheet.symbols[2].reference, std::string("R10"));
    }

    void severalPartsAreEditedAtOnceInThePanel() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        ctrleda::mcp::Session& session = window.session();
        auto* schematic = window.findChild<SchematicView*>();
        window.showSchematic();
        Schematic& sheet = session.board.schematic;
        for (int i = 0; i < 3; ++i) {
            SchSymbol r = makeSchSymbol(sheet, builtinSymbols().at("R"));
            r.reference = "R" + std::to_string(i + 1);
            r.value = i == 0 ? "10k" : "4k7";
            r.footprint = "R_0603";
            r.fields["mpn"] = i == 2 ? "B" : "A";
            r.position = {fromMm(25.4 * (i + 1)), fromMm(50.8)};
            sheet.symbols.push_back(r);
        }
        session.notify();
        schematic->selectAll();
        auto* value = window.findChild<QLineEdit*>("partValue");
        auto* fields = window.findChild<QTableWidget*>("partFields");
        QVERIFY(value && fields);
        // The values differ: the field is blank; the footprint is shared, the mpn differs.
        QVERIFY(value->text().isEmpty());
        QVERIFY(!value->placeholderText().isEmpty());
        QCOMPARE(fields->item(0, 1)->text(), QString("R_0603"));
        // A value typed goes to all three, as one step of undo; the mpn that differed stays as it was.
        value->setText("1k");
        emit value->editingFinished();
        for (const SchSymbol& r : sheet.symbols) QCOMPARE(r.value, std::string("1k"));
        QCOMPARE(sheet.symbols[2].fields.at("mpn"), std::string("B"));
        QCOMPARE(session.undoStack.size(), std::size_t{1});
        // The footprint row changed: all get the new footprint.
        fields->item(0, 1)->setText("R_0805");
        for (const SchSymbol& r : sheet.symbols) QCOMPARE(r.footprint, std::string("R_0805"));
        session.undo();
        session.notify();
        QCOMPARE(sheet.symbols[0].footprint, std::string("R_0603"));
        QCOMPARE(sheet.symbols[1].value, std::string("1k"));
        // One part selected: the panel is for that one again.
        schematic->select({SchematicView::Selection::Kind::Symbol, 0});
        QCOMPARE(value->text(), QString("1k"));
        QVERIFY(value->placeholderText().isEmpty());

        // On the board: two footprints selected, "do not place" given to both.
        window.showBoard();
        auto* board = window.findChild<BoardView*>();
        Footprint part = session.library.at("R_0603");
        for (int i = 0; i < 2; ++i) {
            part.reference = "R" + std::to_string(10 + i);
            part.position = {fromMm(10 + 5 * i), fromMm(10)};
            session.board.footprints.push_back(part);
        }
        session.notify();
        const int first = static_cast<int>(session.board.footprints.size()) - 2;
        board->selectFootprints({first, first + 1});
        auto* placed = window.findChild<QCheckBox*>("partDoNotPlace");
        QVERIFY(placed && placed->isEnabled());
        placed->setCheckState(Qt::Checked);
        emit placed->clicked(true);
        QVERIFY(session.board.footprints[static_cast<std::size_t>(first)].doNotPlace);
        QVERIFY(session.board.footprints[static_cast<std::size_t>(first + 1)].doNotPlace);
    }

    void theSchematicCheckMarksItsFindingsAndFollowsTheEdits() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        ctrleda::mcp::Session& session = window.session();
        window.showSchematic();
        Schematic& sheet = session.board.schematic;
        // A wire that ends on nothing: a finding.
        sheet.wires.push_back({{fromMm(25.4), fromMm(25.4)}, {fromMm(35.56), fromMm(25.4)}});
        session.notify();
        auto* problems = window.findChild<QListWidget*>("problems");
        QAction* check = window.findChild<QAction*>("cmd:Check Rules");
        QVERIFY(problems && check);
        check->trigger();
        const int before = problems->count();
        QVERIFY(before >= 1);
        // The wire taken away: the list follows without another check.
        sheet.wires.clear();
        session.notify();
        QVERIFY(problems->count() < before);
        // A board check ends it: the list is of the board then.
        window.showBoard();
        check->trigger();
        sheet.wires.push_back({{fromMm(25.4), fromMm(25.4)}, {fromMm(35.56), fromMm(25.4)}});
        session.notify();
        QCOMPARE(problems->count(), 0);
    }

    // Checks taken from KiCad's fixes of undo and redo.
    void undoAndRedoBehaveAsKiCadsFixesAsk() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        ctrleda::mcp::Session& session = window.session();
        auto* schematic = window.findChild<SchematicView*>();
        QVERIFY(schematic);
        window.showSchematic();
        QAction* undo = window.findChild<QAction*>("cmd:Undo");
        QAction* redo = window.findChild<QAction*>("cmd:Redo");
        QVERIFY(undo && redo);
        Schematic& sheet = session.board.schematic;
        SchSymbol r = makeSchSymbol(sheet, builtinSymbols().at("R"));
        r.position = {fromMm(50.8), fromMm(101.6)};
        sheet.symbols.push_back(r);
        session.notify();
        const auto at = [&](Point p) { return schematic->toScreen(p).toPoint(); };
        const Point pin = pinPosition(sheet.symbols[0], sheet.symbols[0].symbol.pins[0]);

        // U4: a wire with bends is one step of undo.
        schematic->setTool(SchematicView::Tool::Wire);
        QTest::mouseClick(schematic, Qt::LeftButton, Qt::NoModifier, at(pin));
        const Point c1 = {pin.x, pin.y + 4 * kSchematicGrid}, c2 = {pin.x + 6 * kSchematicGrid, pin.y + 4 * kSchematicGrid},
                    c3 = {pin.x + 6 * kSchematicGrid, pin.y + 8 * kSchematicGrid};
        for (Point p : {c1, c2, c3}) {
            QTest::mouseMove(schematic, at(p));
            QTest::mouseClick(schematic, Qt::LeftButton, Qt::NoModifier, at(p));
        }
        // U9: Ctrl+Z while the wire is drawn takes back its last piece, not the whole wire nor the part.
        const std::size_t drawn = sheet.wires.size();
        QVERIFY(drawn >= 3);
        undo->trigger();
        QCOMPARE(session.board.schematic.symbols.size(), std::size_t{1});
        QVERIFY(session.board.schematic.wires.size() < drawn && !session.board.schematic.wires.empty());
        // U10: Redo waits while something is drawn.
        redo->trigger();
        QVERIFY(session.board.schematic.wires.size() < drawn);
        QTest::keyClick(schematic, Qt::Key_Escape);
        QTest::keyClick(schematic, Qt::Key_Escape);
        QVERIFY(!session.board.schematic.wires.empty());
        undo->trigger();  // the whole wire, in one step
        QVERIFY(session.board.schematic.wires.empty());
        QCOMPARE(session.board.schematic.symbols.size(), std::size_t{1});
        redo->trigger();
        QVERIFY(!session.board.schematic.wires.empty());

        // U1: a drag that stretched the wire is undone with the wire as it was.
        const std::vector<SchWire> before = session.board.schematic.wires;
        schematic->setTool(SchematicView::Tool::Select);
        const QPoint body = at(session.board.schematic.symbols[0].position);
        QTest::mousePress(schematic, Qt::LeftButton, Qt::NoModifier, body);
        QTest::mouseMove(schematic, body + QPoint(0, 30));
        QTest::mouseMove(schematic, body + QPoint(0, 60));
        // U10: Ctrl+Z in the middle of the drag does nothing.
        undo->trigger();
        QTest::mouseRelease(schematic, Qt::LeftButton, Qt::NoModifier, body + QPoint(0, 60));
        QVERIFY(!(session.board.schematic.wires == before));
        undo->trigger();
        QVERIFY(session.board.schematic.wires == before);

        // U3, U5: pasted, turned while it hangs on the cursor, then Esc: as if never pasted; one undo step remains
        // for what was there before.
        const std::size_t steps = session.undoStack.size();
        schematic->select({SchematicView::Selection::Kind::Symbol, 0});
        schematic->copySelected();
        QTest::mouseMove(schematic, body + QPoint(120, 0));
        schematic->paste();
        QCOMPARE(session.board.schematic.symbols.size(), std::size_t{2});
        schematic->rotateSelected();
        QTest::keyClick(schematic, Qt::Key_Escape);
        QCOMPARE(session.board.schematic.symbols.size(), std::size_t{1});
        QCOMPARE(session.board.schematic.symbols[0].rotation, 0);
        QCOMPARE(session.undoStack.size(), steps);

        // U8: numbering the parts is one step of undo.
        session.board.schematic.symbols[0].reference = "R?";
        session.notify();
        window.findChild<QAction*>("cmd:Number New Parts")->trigger();
        QCOMPARE(QString::fromStdString(session.board.schematic.symbols[0].reference), QString("R1"));
        undo->trigger();
        QCOMPARE(QString::fromStdString(session.board.schematic.symbols[0].reference), QString("R?"));

        // U9 on the board: Ctrl+Z while a track is drawn takes its last piece back and the track goes on.
        window.showBoard();
        Board& board = session.board;
        board.setRectangularOutline(fromMm(40), fromMm(30));
        for (int i = 0; i < 2; ++i) {
            Footprint part = session.library.at("R_0603");
            part.reference = "R" + std::to_string(i + 1);
            part.position = {fromMm(8 + 20 * i), fromMm(15)};
            board.footprints.push_back(part);
        }
        const int net = board.addNet("N1");
        board.footprints[0].pads[1].net = net;
        board.footprints[1].pads[0].net = net;
        session.notify();
        auto* view = window.findChild<BoardView*>();
        view->fit();
        const auto onBoard = [&](Point p) { return view->toScreen(p).toPoint(); };
        const Point a = padPosition(board.footprints[0], board.footprints[0].pads[1]);
        view->setTool(BoardView::Tool::Route);
        QTest::mouseMove(view, onBoard(a));
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, onBoard(a));
        const Point m1 = {a.x + fromMm(4), a.y + fromMm(4)}, m2 = {a.x + fromMm(10), a.y + fromMm(4)};
        for (Point p : {m1, m2}) {
            QTest::mouseMove(view, onBoard(p));
            QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, onBoard(p));
        }
        QVERIFY(view->isRouting());
        const std::size_t laid = board.tracks.size();
        QVERIFY(laid >= 2);
        undo->trigger();
        QVERIFY(view->isRouting());
        QVERIFY(session.board.tracks.size() < laid && !session.board.tracks.empty());
        undo->trigger();
        undo->trigger();  // nothing laid any more: the track is given up
        QVERIFY(!view->isRouting());
        QVERIFY(session.board.tracks.empty());
        QCOMPARE(session.board.footprints.size(), std::size_t{2});
    }

    // U14: the footprint and symbol editor has undo and redo, as KiCad's editors.
    void thePartInTheLibraryEditorHasUndoAndRedo() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.showLibrary(QString());
        auto* editor = window.findChild<LibraryEditor*>();
        QVERIFY(editor);
        editor->setKind(LibraryEditor::Kind::Footprint);
        editor->startNew(QStringLiteral("UNDO_TEST"));
        QAction* undo = window.findChild<QAction*>("cmd:Undo");
        QAction* redo = window.findChild<QAction*>("cmd:Redo");
        editor->addRow();
        QTest::qWait(750);
        editor->addRow();
        QCOMPARE(editor->footprint().pads.size(), std::size_t{2});
        undo->trigger();
        QCOMPARE(editor->footprint().pads.size(), std::size_t{1});
        undo->trigger();
        QCOMPARE(editor->footprint().pads.size(), std::size_t{0});
        redo->trigger();
        QCOMPARE(editor->footprint().pads.size(), std::size_t{1});
        QCOMPARE(editor->footprint().name, std::string("UNDO_TEST"));
        // The board is not touched by undo in the library.
        QVERIFY(window.session().undoStack.empty());
    }

    // Checks taken from KiCad's fixes of copy, paste and duplicate.
    void copyPasteAndDuplicateBehaveAsKiCadsFixesAsk() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        ctrleda::mcp::Session& session = window.session();
        Board& board = session.board;
        board.setRectangularOutline(fromMm(60), fromMm(40));
        for (int i = 0; i < 2; ++i) {
            Footprint part = session.library.at("R_0603");
            part.reference = "R" + std::to_string(i + 1);
            part.position = {fromMm(10 + 10 * i), fromMm(20)};
            board.footprints.push_back(part);
        }
        const int net = board.addNet("SIG");
        board.footprints[0].pads[1].net = net;
        session.notify();
        auto* view = window.findChild<BoardView*>();
        view->fit();
        const auto onBoard = [&](Point p) { return view->toScreen(p).toPoint(); };
        QAction* copy = window.findChild<QAction*>("cmd:Copy");
        QAction* paste = window.findChild<QAction*>("cmd:Paste");
        QAction* cut = window.findChild<QAction*>("cmd:Cut");
        QAction* duplicate = window.findChild<QAction*>("cmd:Duplicate");
        QVERIFY(copy && paste && cut && duplicate);

        // P5, P8: a footprint is copied and pasted on the board; it hangs on the cursor, gets a new reference
        // and keeps its nets; a click puts it down.
        view->select({BoardView::Selection::Kind::Footprint, 0});
        copy->trigger();
        const QPoint start = onBoard({fromMm(30), fromMm(10)});
        QTest::mouseMove(view, start);
        paste->trigger();
        QCOMPARE(board.footprints.size(), std::size_t{3});
        QCOMPARE(QString::fromStdString(session.board.footprints[2].reference), QString("R3"));
        QCOMPARE(session.board.footprints[2].pads[1].net, net);
        QVERIFY(view->carrying());
        const Point hung = session.board.footprints[2].position;
        QTest::mouseMove(view, start + QPoint(0, 30));
        QTest::mouseMove(view, start + QPoint(0, 60));
        QVERIFY(session.board.footprints[2].position.y < hung.y);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, start + QPoint(0, 60));
        QVERIFY(!view->carrying());
        // Esc takes a paste back.
        paste->trigger();
        QCOMPARE(session.board.footprints.size(), std::size_t{4});
        QTest::keyClick(view, Qt::Key_Escape);
        QCOMPARE(session.board.footprints.size(), std::size_t{3});
        // Duplicate: R4, without touching the clipboard of the system.
        view->select({BoardView::Selection::Kind::Footprint, 1});
        duplicate->trigger();
        QCOMPARE(QString::fromStdString(session.board.footprints[3].reference), QString("R4"));
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, start + QPoint(80, 60));
        // Cut takes it off the board, paste brings it back.
        view->select({BoardView::Selection::Kind::Footprint, 3});
        cut->trigger();
        QCOMPARE(session.board.footprints.size(), std::size_t{3});

        // P11: what was copied goes through the clipboard of the system: another board (here the same window
        // after a new board) pastes it, its net found again by name.
        view->select({BoardView::Selection::Kind::Footprint, 0});
        copy->trigger();
        QVERIFY(QGuiApplication::clipboard()->mimeData()->hasFormat("application/x-ctrleda-board"));
        session.board = Board{};
        session.board.setRectangularOutline(fromMm(60), fromMm(40));
        session.notify();
        auto* fresh = window.findChild<BoardView*>();
        QTest::mouseMove(fresh, fresh->toScreen({fromMm(20), fromMm(20)}).toPoint());
        paste->trigger();
        QCOMPARE(session.board.footprints.size(), std::size_t{1});
        const int found = session.board.footprints[0].pads[1].net;
        QVERIFY(found > 0);
        QCOMPARE(QString::fromStdString(session.board.nets[static_cast<std::size_t>(found)].name), QString("SIG"));
        QTest::keyClick(fresh, Qt::Key_Escape);

        // P1, P11 in the schematic: copied parts get new references, also through the system clipboard.
        window.showSchematic();
        auto* schematic = window.findChild<SchematicView*>();
        Schematic& sheet = session.board.schematic;
        SchSymbol r = makeSchSymbol(sheet, builtinSymbols().at("R"));
        r.position = {fromMm(50.8), fromMm(101.6)};
        sheet.symbols.push_back(r);
        session.notify();
        schematic->select({SchematicView::Selection::Kind::Symbol, 0});
        copy->trigger();
        QVERIFY(QGuiApplication::clipboard()->mimeData()->hasFormat("application/x-ctrleda-schematic"));
        QTest::mouseMove(schematic, schematic->toScreen({fromMm(76.2), fromMm(101.6)}).toPoint());
        paste->trigger();
        QCOMPARE(session.board.schematic.symbols.size(), std::size_t{2});
        QVERIFY(session.board.schematic.symbols[1].reference != session.board.schematic.symbols[0].reference);
        QTest::keyClick(schematic, Qt::Key_Escape);

        // P6: the pad table of the library editor takes rows pasted as from a spreadsheet; extra rows are new pads.
        window.showLibrary(QString());
        auto* editor = window.findChild<LibraryEditor*>();
        editor->setKind(LibraryEditor::Kind::Footprint);
        editor->startNew(QStringLiteral("PASTE_TEST"));
        editor->addRow();
        auto* rows = editor->findChildren<QTableWidget*>().front();
        for (QTableWidget* table : editor->findChildren<QTableWidget*>()) {
            if (table->rowCount() == 1 && table->columnCount() > 3) rows = table;
        }
        rows->setCurrentCell(0, 0);
        QGuiApplication::clipboard()->setText(QStringLiteral("A1\nA2\nA3"));
        rows->setFocus();
        QTest::keySequence(rows, QKeySequence::Paste);
        QCOMPARE(editor->footprint().pads.size(), std::size_t{3});
        QCOMPARE(editor->footprint().pads[2].name, std::string("A3"));
        // S6: Delete on a cell empties the cell, not the whole pad.
        rows->setCurrentCell(2, 0);
        rows->setRangeSelected(QTableWidgetSelectionRange(2, 0, 2, 0), true);
        QTest::keyClick(rows, Qt::Key_Delete);
        QCOMPARE(editor->footprint().pads.size(), std::size_t{3});
        QCOMPARE(editor->footprint().pads[2].name, std::string());
    }

    // Checks taken from KiCad's fixes of rotating and mirroring.
    void aBlockTurnsAndMirrorsAsOneAndTheBoardIsSeenFromBelow() {
        ctrleda::mcp::Session session;
        Schematic& schematic = session.board.schematic;
        for (int i = 0; i < 2; ++i) {
            SchSymbol part = makeSchSymbol(schematic, builtinSymbols().at("R"));
            part.position = {fromMm(50.8 + 15.24 * i), fromMm(101.6)};
            schematic.symbols.push_back(part);
        }
        const auto pin = [&](int s, int p) { return pinPosition(schematic.symbols[static_cast<std::size_t>(s)], schematic.symbols[static_cast<std::size_t>(s)].symbol.pins[static_cast<std::size_t>(p)]); };
        // A wire from the top pin of the first to the top pin of the second, with a bend up.
        const Point a = pin(0, 0), b = pin(1, 0);
        const Point up = {a.x, a.y + 5 * kSchematicGrid}, over = {b.x, a.y + 5 * kSchematicGrid};
        schematic.wires = {{a, up}, {up, over}, {over, b}};
        SchematicView view(session);
        view.resize(1000, 700);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto joined = [&] {
            // Both parts are still on the ends of the wire: one net.
            const SchConnectivity nets = findSchematicNets(session.board.schematic);
            for (const SchNet& net : nets.nets) {
                int on = 0;
                for (const auto& [ref, number] : net.pins) on += (ref == "R1" || ref == "R2") ? 1 : 0;
                if (on == 2) return true;
            }
            return false;
        };
        QVERIFY(joined());
        const double apart = std::hypot(static_cast<double>(schematic.symbols[1].position.x - schematic.symbols[0].position.x),
                                        static_cast<double>(schematic.symbols[1].position.y - schematic.symbols[0].position.y));
        // R1, R3: all of it turned: one block, the parts still as far apart, the wire still on both pins.
        view.selectAll();
        view.rotateSelected();
        QCOMPARE(session.board.schematic.symbols[0].rotation, 90);
        QCOMPARE(session.board.schematic.symbols[0].position.x, session.board.schematic.symbols[1].position.x);  // now one above the other
        QCOMPARE(std::hypot(static_cast<double>(session.board.schematic.symbols[1].position.x - session.board.schematic.symbols[0].position.x),
                            static_cast<double>(session.board.schematic.symbols[1].position.y - session.board.schematic.symbols[0].position.y)), apart);
        QVERIFY(joined());
        for (const SchSymbol& symbol : session.board.schematic.symbols) {
            QCOMPARE(symbol.position.x % 1'270'000, Coord{0});  // on the 1.27 mm grid everything sits on
            QCOMPARE(symbol.position.y % 1'270'000, Coord{0});
        }
        // Mirrored as a block: still joined. Four turns bring it back.
        view.mirrorSelected();
        QVERIFY(joined());
        view.mirrorSelected();
        for (int i = 0; i < 3; ++i) view.rotateSelected();
        QCOMPARE(session.board.schematic.symbols[0].rotation, 0);
        QVERIFY(joined());
        // R7: with nothing selected, turning does nothing.
        const std::size_t steps = session.undoStack.size();
        view.select({});
        view.rotateSelected();
        view.mirrorSelected();
        QCOMPARE(session.undoStack.size(), steps);

        // R6: the board seen from below: left and right change places, a point under the mouse is still that point.
        Board& board = session.board;
        board.setRectangularOutline(fromMm(40), fromMm(30));
        BoardView boardView(session);
        boardView.resize(800, 600);
        boardView.show();
        QVERIFY(QTest::qWaitForWindowExposed(&boardView));
        boardView.fit();
        const Point leftPoint{fromMm(5), fromMm(15)}, rightPoint{fromMm(35), fromMm(15)};
        QVERIFY(boardView.toScreen(leftPoint).x() < boardView.toScreen(rightPoint).x());
        boardView.setFlipped(true);
        QVERIFY(boardView.toScreen(leftPoint).x() > boardView.toScreen(rightPoint).x());
        const Point back = boardView.toBoard(boardView.toScreen(leftPoint));
        QVERIFY(std::abs(back.x - leftPoint.x) < fromMm(0.01) && std::abs(back.y - leftPoint.y) < fromMm(0.01));
        // The command of the window turns the board of the window over, and back.
        MainWindow window;
        window.resize(1000, 700);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* shown = window.findChild<BoardView*>();
        QAction* flip = window.findChild<QAction*>("cmd:Flip Board View");
        QVERIFY(flip && shown);
        flip->trigger();
        QVERIFY(shown->flipped() && flip->isChecked());
        flip->trigger();
        QVERIFY(!shown->flipped() && !flip->isChecked());
    }

    // Checks taken from KiCad's fixes of snapping and the grid.
    void escapeInTheMiddleOfADragPutsItBack() {
        // As KiCad: Esc while dragging gives the drag up; nothing is left to undo or redo.
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(40), fromMm(30));
        Footprint part = session.library.at("R_0603");
        part.reference = "R1";
        part.position = {fromMm(20), fromMm(15)};
        board.footprints.push_back(part);
        BoardView view(session);
        view.resize(800, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.fit();
        const auto at = [&](Point p) { return view.toScreen(p).toPoint(); };
        const Point was = board.footprints[0].position;
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, at(was));
        QTest::mouseMove(&view, at({was.x + fromMm(2), was.y}));
        QTest::mouseMove(&view, at({was.x + fromMm(5), was.y + fromMm(3)}));
        QVERIFY(!(board.footprints[0].position == was));
        QTest::keyClick(&view, Qt::Key_Escape);
        QCOMPARE(session.board.footprints[0].position, was);
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at({was.x + fromMm(5), was.y + fromMm(3)}));
        QCOMPARE(session.board.footprints[0].position, was);
        QVERIFY(session.undoStack.empty());
        QVERIFY(session.redoStack.empty());

        // The same in the schematic.
        ctrleda::mcp::Session drawn;
        Schematic& schematic = drawn.board.schematic;
        SchSymbol symbol = makeSchSymbol(schematic, builtinSymbols().at("R"));
        symbol.position = {fromMm(50.8), fromMm(50.8)};
        schematic.symbols.push_back(symbol);
        SchematicView sheetView(drawn);
        sheetView.resize(1000, 700);
        sheetView.show();
        QVERIFY(QTest::qWaitForWindowExposed(&sheetView));
        const auto on = [&](Point p) { return sheetView.toScreen(p).toPoint(); };
        const Point body = schematic.symbols[0].position;
        QTest::mousePress(&sheetView, Qt::LeftButton, Qt::NoModifier, on(body));
        QTest::mouseMove(&sheetView, on({body.x, body.y + 4 * kSchematicGrid}));
        QTest::mouseMove(&sheetView, on({body.x, body.y + 8 * kSchematicGrid}));
        QVERIFY(!(drawn.board.schematic.symbols[0].position == body));
        QTest::keyClick(&sheetView, Qt::Key_Escape);
        QTest::mouseRelease(&sheetView, Qt::LeftButton, Qt::NoModifier, on({body.x, body.y + 8 * kSchematicGrid}));
        QCOMPARE(drawn.board.schematic.symbols[0].position, body);
        QVERIFY(drawn.undoStack.empty());
        QVERIFY(drawn.redoStack.empty());

        // D8: a frame over half of the part, drawn to the right, takes nothing (the part is not wholly inside);
        // the same frame drawn to the left takes it, as it touches it.
        const QPoint corner = on({body.x - 4 * kSchematicGrid, body.y + 6 * kSchematicGrid});
        const QPoint across = on({body.x, body.y - 6 * kSchematicGrid});
        const auto frame = [&](QPoint from, QPoint to) {
            sheetView.select({});
            QTest::mousePress(&sheetView, Qt::LeftButton, Qt::NoModifier, from);
            QTest::mouseMove(&sheetView, (from + to) / 2);
            QTest::mouseMove(&sheetView, to);
            QTest::mouseRelease(&sheetView, Qt::LeftButton, Qt::NoModifier, to);
            return sheetView.selected().size();
        };
        QCOMPARE(frame(corner, across), std::size_t{0});
        QCOMPARE(frame(QPoint(across.x(), corner.y()), QPoint(corner.x(), across.y())), std::size_t{1});

        // D4: a locked footprint is not dragged.
        view.select({BoardView::Selection::Kind::Footprint, 0});
        view.toggleLockSelected();
        QVERIFY(session.board.footprints[0].locked);
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, at(was));
        QTest::mouseMove(&view, at({was.x + fromMm(2), was.y}));
        QTest::mouseMove(&view, at({was.x + fromMm(5), was.y}));
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at({was.x + fromMm(5), was.y}));
        QCOMPARE(session.board.footprints[0].position, was);

        // D8 on the board: half of the pads in a frame drawn to the right is not enough; drawn to the left it is.
        const auto band = [&](Point from, Point to) {
            view.select({});
            QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, at(from));
            QTest::mouseMove(&view, (at(from) + at(to)) / 2);
            QTest::mouseMove(&view, at(to));
            QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at(to));
            return view.selection().kind == BoardView::Selection::Kind::Footprint;
        };
        QVERIFY(!band({was.x - fromMm(4), was.y + fromMm(4)}, {was.x, was.y - fromMm(4)}));
        QVERIFY(band({was.x, was.y + fromMm(4)}, {was.x - fromMm(4), was.y - fromMm(4)}));
        QVERIFY(band({was.x - fromMm(4), was.y + fromMm(4)}, {was.x + fromMm(4), was.y - fromMm(4)}));
    }

    void moveExactlyAndDeleteInTheMiddleOfAMove() {
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(40), fromMm(30));
        Footprint part = session.library.at("R_0603");
        part.reference = "R1";
        part.position = {fromMm(20), fromMm(15)};
        board.footprints.push_back(part);
        BoardView view(session);
        view.resize(800, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.fit();
        const auto at = [&](Point p) { return view.toScreen(p).toPoint(); };
        // V2: Move Exactly moves by the distance typed, in one step of undo.
        view.select({BoardView::Selection::Kind::Footprint, 0});
        QVERIFY(view.moveSelectedBy({fromMm(1.25), fromMm(-2)}));
        QCOMPARE(session.board.footprints[0].position, (Point{fromMm(21.25), fromMm(13)}));
        QCOMPARE(session.undoStack.size(), std::size_t{1});
        session.undo();
        QCOMPARE(session.board.footprints[0].position, (Point{fromMm(20), fromMm(15)}));
        session.undoStack.clear();
        session.redoStack.clear();
        // V1: Delete in the middle of a drag deletes the part; one undo brings it back where it was.
        const Point was = session.board.footprints[0].position;
        view.select({BoardView::Selection::Kind::Footprint, 0});
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, at(was));
        QTest::mouseMove(&view, at({was.x + fromMm(2), was.y}));
        QTest::mouseMove(&view, at({was.x + fromMm(4), was.y}));
        view.deleteSelected();
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at({was.x + fromMm(4), was.y}));
        QVERIFY(session.board.footprints.empty());
        QCOMPARE(session.undoStack.size(), std::size_t{1});
        session.undo();
        QCOMPARE(session.board.footprints.size(), std::size_t{1});
        QCOMPARE(session.board.footprints[0].position, was);

        // V1: M picks the selected part up, it follows the mouse without a button, a click puts it down;
        // Esc instead puts it back and it stays selected.
        session.undoStack.clear();
        session.redoStack.clear();
        view.select({BoardView::Selection::Kind::Footprint, 0});
        QTest::mouseMove(&view, at(was));
        QTest::keyClick(&view, Qt::Key_M);
        QTest::mouseMove(&view, at({was.x + fromMm(1), was.y}));
        QTest::mouseMove(&view, at({was.x + fromMm(3), was.y}));
        QVERIFY(std::abs(session.board.footprints[0].position.x - (was.x + fromMm(3))) <= fromMm(0.6));
        QTest::keyClick(&view, Qt::Key_Escape);
        QCOMPARE(session.board.footprints[0].position, was);
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::Footprint);
        QVERIFY(session.undoStack.empty());
        QTest::mouseMove(&view, at(was));
        QTest::keyClick(&view, Qt::Key_M);
        QTest::mouseMove(&view, at({was.x + fromMm(1), was.y}));
        QTest::mouseMove(&view, at({was.x + fromMm(3), was.y}));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({was.x + fromMm(3), was.y}));
        QTest::mouseMove(&view, at({was.x + fromMm(6), was.y}));
        QVERIFY(session.board.footprints[0].position.x > was.x + fromMm(2));
        QVERIFY(session.board.footprints[0].position.x < was.x + fromMm(4));  // put down: it no longer follows
        QCOMPARE(session.undoStack.size(), std::size_t{1});

        // V5: Get and Move brings the footprint to the cursor; a click puts it there.
        const Point target = {fromMm(8), fromMm(8)};
        QTest::mouseMove(&view, at(target));
        QVERIFY(view.getAndMove(0));
        QVERIFY(std::abs(session.board.footprints[0].position.x - target.x) <= fromMm(0.6));
        QVERIFY(std::abs(session.board.footprints[0].position.y - target.y) <= fromMm(0.6));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(target));
        QVERIFY(std::abs(session.board.footprints[0].position.x - target.x) <= fromMm(0.6));
        QCOMPARE(session.undoStack.size(), std::size_t{2});

        // The grid through an origin of its own: what comes to the cursor lands on that grid.
        {
            view.setGrid(fromMm(1));
            QTest::mouseMove(&view, at({fromMm(10.3), fromMm(10.3)}));
            view.setGridOriginAtCursor(false);
            const Point origin = session.board.gridOrigin;
            QVERIFY(origin.x % fromMm(1) != 0);  // off the plain grid
            QTest::mouseMove(&view, at({fromMm(14.9), fromMm(12.1)}));
            QVERIFY(view.getAndMove(0));
            const Point brought = session.board.footprints[0].position;
            QCOMPARE((brought.x - origin.x) % fromMm(1), Coord{0});   // on the grid through the origin
            QCOMPARE((brought.y - origin.y) % fromMm(1), Coord{0});
            QTest::keyClick(&view, Qt::Key_Escape);
            view.setGridOriginAtCursor(true);
            QCOMPARE(session.board.gridOrigin, Point{});
            session.undo();
            QCOMPARE(session.board.gridOrigin, origin);
            session.undo();
        }

        // After F8 the new parts come to the cursor as one bunch, keeping their distances; Esc leaves them.
        Footprint second = session.library.at("R_0603");
        second.reference = "R2";
        second.position = {fromMm(30), fromMm(-20)};
        session.board.footprints.push_back(second);
        second.reference = "R3";
        second.position = {fromMm(34), fromMm(-20)};
        session.board.footprints.push_back(second);
        const Point cursorAt = {fromMm(20), fromMm(20)};
        QTest::mouseMove(&view, at(cursorAt));
        QVERIFY(view.pickUpAtCursor({1, 2}));
        const Point p1 = session.board.footprints[1].position, p2 = session.board.footprints[2].position;
        QCOMPARE(p2.x - p1.x, fromMm(4));
        QVERIFY(std::abs((p1.x + p2.x) / 2 - cursorAt.x) <= fromMm(0.6));
        QVERIFY(std::abs(p1.y - cursorAt.y) <= fromMm(0.6));
        QTest::keyClick(&view, Qt::Key_Escape);
        QCOMPARE(session.board.footprints[1].position, (Point{fromMm(30), fromMm(-20)}));

        // In the schematic the distance is rounded to the grid; Delete while a copy hangs on the cursor drops it.
        ctrleda::mcp::Session drawn;
        Schematic& schematic = drawn.board.schematic;
        SchSymbol symbol = makeSchSymbol(schematic, builtinSymbols().at("R"));
        symbol.position = {fromMm(50.8), fromMm(50.8)};
        schematic.symbols.push_back(symbol);
        SchematicView sheetView(drawn);
        sheetView.resize(1000, 700);
        sheetView.show();
        QVERIFY(QTest::qWaitForWindowExposed(&sheetView));
        sheetView.select({SchematicView::Selection::Kind::Symbol, 0});
        QVERIFY(sheetView.moveSelectedBy({fromMm(2.6), 0}));
        QCOMPARE(drawn.board.schematic.symbols[0].position, (Point{fromMm(50.8 + 2.54), fromMm(50.8)}));
        sheetView.select({SchematicView::Selection::Kind::Symbol, 0});
        sheetView.copySelected();
        sheetView.paste();
        QCOMPARE(drawn.board.schematic.symbols.size(), std::size_t{2});
        sheetView.deleteSelected();
        QCOMPARE(drawn.board.schematic.symbols.size(), std::size_t{1});
        QVERIFY(!sheetView.busy());
    }

    void selectConnectionAndSelectAll() {
        // S3: from one wire, Select Connection takes every wire joined to it, and not a wire elsewhere.
        ctrleda::mcp::Session drawn;
        Schematic& schematic = drawn.board.schematic;
        const Coord g = kSchematicGrid;
        schematic.wires = {{{0, 0}, {4 * g, 0}}, {{4 * g, 0}, {4 * g, 4 * g}}, {{2 * g, 0}, {2 * g, -3 * g}}, {{10 * g, 0}, {14 * g, 0}}};
        SchematicView sheetView(drawn);
        sheetView.select({SchematicView::Selection::Kind::Wire, 0});
        sheetView.selectConnection();
        QCOMPARE(sheetView.selected().size(), std::size_t{3});
        for (const auto& item : sheetView.selected()) QVERIFY(item.index != 3);
        // S4: Select All on the board takes every footprint.
        ctrleda::mcp::Session session;
        Footprint part = session.library.at("R_0603");
        for (int i = 0; i < 3; ++i) {
            part.reference = "R" + std::to_string(i + 1);
            part.position = {fromMm(5 + 5 * i), fromMm(5)};
            session.board.footprints.push_back(part);
        }
        session.board.footprints[2].side = Side::Back;
        BoardView view(session);
        view.selectAll();
        QCOMPARE(view.selectedFootprints().size(), std::size_t{3});
        // S1: with the back copper hidden, a part on the back is neither clicked nor taken by Select All.
        session.board.setRectangularOutline(fromMm(25), fromMm(10));
        view.resize(800, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.fit();
        view.setLayerVisible(session.board.copperLayers - 1, false);
        view.select({});
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, view.toScreen(session.board.footprints[2].position).toPoint());
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::None);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, view.toScreen(session.board.footprints[0].position).toPoint());
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::Footprint);
        view.selectAll();
        QCOMPARE(view.selectedFootprints().size(), std::size_t{2});
        // The lasso (Alt+drag on empty board): a free shape around the first two parts takes them, not the third.
        view.setLayerVisible(session.board.copperLayers - 1, true);
        view.select({});
        {
            const std::vector<Point> shape = {{fromMm(2), fromMm(9)}, {fromMm(13), fromMm(9)}, {fromMm(13), fromMm(2)}, {fromMm(2), fromMm(2)}};
            QTest::mousePress(&view, Qt::LeftButton, Qt::AltModifier, view.toScreen(shape[0]).toPoint());
            for (std::size_t i = 1; i < shape.size(); ++i) {
                const QPoint from = view.toScreen(shape[i - 1]).toPoint(), to = view.toScreen(shape[i]).toPoint();
                for (int k = 1; k <= 8; ++k) QTest::mouseMove(&view, from + (to - from) * k / 8);
            }
            QTest::mouseRelease(&view, Qt::LeftButton, Qt::AltModifier, view.toScreen(shape.back()).toPoint());
        }
        QCOMPARE(view.selectedFootprints(), (std::vector<int>{0, 1}));
        // Zoom to Selection: the selected part comes to the middle of the view, bigger than before.
        view.select({BoardView::Selection::Kind::Footprint, 1});
        const double before = QLineF(view.toScreen({fromMm(0), 0}), view.toScreen({fromMm(1), 0})).length();
        QVERIFY(view.zoomToSelection());
        const QPointF middle = view.toScreen(session.board.footprints[1].position);
        QVERIFY(std::abs(middle.x() - view.width() / 2.0) < 30 && std::abs(middle.y() - view.height() / 2.0) < 30);
        QVERIFY(QLineF(view.toScreen({fromMm(0), 0}), view.toScreen({fromMm(1), 0})).length() > before);
        view.select({});
        QVERIFY(!view.zoomToSelection());
    }

    void aNewNetNameHangsOnTheCursorUntilAClick() {
        ctrleda::mcp::Session drawn;
        SchematicView view(drawn);
        view.resize(1000, 700);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto at = [&](Point p) { return view.toScreen(p).toPoint(); };
        const Point start = {fromMm(50.8), fromMm(50.8)}, there = {fromMm(60.96), fromMm(50.8)};
        view.setTool(SchematicView::Tool::Label);
        QTest::mouseMove(&view, at(start));
        SchLabel label;
        label.net = "SDA";
        view.addLabel(start, label);
        view.floatLastLabel();
        QTest::mouseMove(&view, at({fromMm(55.88), start.y}));
        QTest::mouseMove(&view, at(there));
        QCOMPARE(drawn.board.schematic.labels.back().at, there);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(there));
        QTest::mouseMove(&view, at({fromMm(70), start.y}));
        QCOMPARE(drawn.board.schematic.labels.size(), std::size_t{1});
        QCOMPARE(drawn.board.schematic.labels.back().at, there);  // put down
        QCOMPARE(drawn.undoStack.size(), std::size_t{1});
        // Esc gives a new one up.
        label.net = "SCL";
        view.addLabel(start, label);
        view.floatLastLabel();
        QTest::keyClick(&view, Qt::Key_Escape);
        QCOMPARE(drawn.board.schematic.labels.size(), std::size_t{1});
    }

    void theBasicPackagesAreDrawnWithTheirBodies() {
        // A picture of the dressed packages, for a look by eye (CTRLEDA_SAVE_PICTURES), and their outlines are drawn.
        ctrleda::mcp::Session session;
        session.board.setRectangularOutline(fromMm(60), fromMm(20));
        double x = 5;
        int n = 1;
        for (const char* name : {"SOT-23", "SOT-23-5", "SOT-223", "SOIC-8_3.9mm_P1.27mm", "TSSOP-20_4.4mm_P0.65mm", "QFN-32-1EP_5x5mm_P0.5mm_EP3.45x3.45mm",
                                 "PinHeader_1x04_P2.54mm", "PinHeader_2x05_P2.54mm"}) {
            Footprint part = ctrleda::core::basicFootprints().at(name);
            part.reference = "U" + std::to_string(n++);
            part.position = {fromMm(x), fromMm(12)};
            session.board.footprints.push_back(part);
            x += 7;
        }
        BoardView view(session);
        view.resize(1400, 500);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.fit();
        QTest::qWait(30);
        const QImage picture = view.grab().toImage();
        QVERIFY(!picture.isNull());
        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) picture.save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/basic-packages.png"));
    }

    void aBlockOfPartsFlipsWithTheTracksAmongThem() {
        // R5: two parts picked together go to the other side as one block, the track between them with them.
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(40), fromMm(30));
        const int net = board.addNet("N");
        Footprint part = session.library.at("R_0603");
        part.reference = "R1";
        part.position = {fromMm(10), fromMm(10)};
        board.footprints.push_back(part);
        part.reference = "R2";
        part.position = {fromMm(16), fromMm(10)};
        board.footprints.push_back(part);
        board.footprints[0].pads[1].net = board.footprints[1].pads[0].net = net;
        Track between;
        between.net = net, between.layer = 0, between.width = fromMm(0.25);
        between.a = padPosition(board.footprints[0], board.footprints[0].pads[1]);
        between.b = padPosition(board.footprints[1], board.footprints[1].pads[0]);
        board.tracks.push_back(between);
        Track away = between;
        away.a = {fromMm(30), fromMm(20)}, away.b = {fromMm(35), fromMm(20)};
        board.tracks.push_back(away);
        BoardView view(session);
        view.selectFootprints({0, 1});
        view.flipSelected();
        QCOMPARE(board.footprints[0].side, Side::Back);
        QCOMPARE(board.footprints[1].side, Side::Back);
        QVERIFY(board.footprints[0].position.x > board.footprints[1].position.x);   // mirrored: their order swaps
        QCOMPARE(board.tracks[0].layer, board.copperLayers - 1);
        // The track still joins the pads where they are now.
        const Point p1 = padPosition(board.footprints[0], board.footprints[0].pads[1]), p2 = padPosition(board.footprints[1], board.footprints[1].pads[0]);
        QVERIFY((board.tracks[0].a == p1 && board.tracks[0].b == p2) || (board.tracks[0].a == p2 && board.tracks[0].b == p1));
        QCOMPARE(board.tracks[1].layer, 0);   // the track elsewhere stays
        QCOMPARE(session.undoStack.size(), std::size_t{1});
    }

    void tracksAreSelectedTogetherAndByTheirConnection() {
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(40), fromMm(30));
        const int a = board.addNet("A"), b = board.addNet("B");
        const auto track = [&](int net, int layer, Point p, Point q) {
            Track t;
            t.net = net, t.layer = layer, t.a = p, t.b = q, t.width = fromMm(0.25);
            board.tracks.push_back(t);
        };
        // Net A: two pieces on the front, a via, a piece on the back. Net B touches the via's spot on its own layer
        // but is another net; another piece of A lies apart.
        track(a, 0, {fromMm(5), fromMm(5)}, {fromMm(10), fromMm(5)});
        track(a, 0, {fromMm(10), fromMm(5)}, {fromMm(15), fromMm(10)});
        Via via;
        via.net = a, via.position = {fromMm(15), fromMm(10)}, via.diameter = fromMm(0.6), via.drill = fromMm(0.3);
        board.vias.push_back(via);
        track(a, board.copperLayers - 1, {fromMm(15), fromMm(10)}, {fromMm(25), fromMm(10)});
        track(b, 0, {fromMm(15), fromMm(20)}, {fromMm(25), fromMm(20)});
        track(a, 0, {fromMm(30), fromMm(25)}, {fromMm(35), fromMm(25)});
        BoardView view(session);
        view.resize(800, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.fit();
        // X3: U from the first piece takes the copper joined to it: 3 tracks and the via, not B, not the piece apart.
        view.select({BoardView::Selection::Kind::Track, 0});
        QTest::keyClick(&view, Qt::Key_U);
        QCOMPARE(view.selectedTracks().size(), std::size_t{3});
        QCOMPARE(view.selectedVias().size(), std::size_t{1});
        // Shift+click adds the piece apart.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::ShiftModifier, view.toScreen({fromMm(32.5), fromMm(25)}).toPoint());
        QCOMPARE(view.selectedTracks().size(), std::size_t{4});
        // Alt+click where a via sits on a track: a menu of both; the track is chosen from it.
        view.select({});
        QTimer::singleShot(50, &view, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            QVERIFY(menu);
            QStringList rows;
            QAction* trackRow = nullptr;
            for (QAction* action : menu->actions()) {
                if (action->isSeparator() || action->text() == "Select") continue;
                rows << action->text();
                if (action->text().startsWith("Track")) trackRow = action;
            }
            QCOMPARE(rows.size(), 3);   // the via and the two tracks that meet in it
            QVERIFY(rows.front().startsWith("Via"));
            QVERIFY(trackRow);
            menu->setActiveAction(trackRow);
            QTest::keyClick(menu, Qt::Key_Return);
        });
        QTest::mouseClick(&view, Qt::LeftButton, Qt::AltModifier, view.toScreen({fromMm(15), fromMm(10)}).toPoint());
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::Track);
        view.select({BoardView::Selection::Kind::Track, 0});
        QTest::keyClick(&view, Qt::Key_U);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::ShiftModifier, view.toScreen({fromMm(32.5), fromMm(25)}).toPoint());

        // Delete takes them all, as one step of undo; B stays.
        view.deleteSelected();
        QCOMPARE(board.tracks.size(), std::size_t{1});
        QCOMPARE(board.tracks[0].net, b);
        QVERIFY(board.vias.empty());
        QCOMPARE(session.undoStack.size(), std::size_t{1});
        session.undo();
        QCOMPARE(session.board.tracks.size(), std::size_t{5});

        // R5: the tracks and vias selected together go to the other side as one block, mirrored about their middle.
        {
            view.select({BoardView::Selection::Kind::Track, 0});
            QTest::keyClick(&view, Qt::Key_U);   // the 3 tracks and the via of net A
            const Board before = session.board;
            view.flipSelected();
            QCOMPARE(board.tracks[0].layer, before.copperLayers - 1);          // front to back
            QCOMPARE(board.tracks[2].layer, 0);                                // back to front
            QCOMPARE(board.tracks[0].a.x, fromMm(25));                         // mirrored about x = 15 mm
            QCOMPARE(board.vias[0].position.x, fromMm(15));
            QCOMPARE(board.tracks[3].layer, before.tracks[3].layer);           // net B was not selected
            QCOMPARE(board.tracks[4].a, before.tracks[4].a);                   // nor the piece apart
            session.undo();
            session.notify();
        }

        // The selection filter: with vias left out, a click on the via takes the track under it.
        session.notify();
        view.select({});
        const QPoint onVia = view.toScreen({fromMm(15), fromMm(10)}).toPoint();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, onVia);
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::Via);
        view.setPickable(BoardView::Selection::Kind::Via, false);
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::None);  // what is left out is let go
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, onVia);
        QCOMPARE(view.selection().kind, BoardView::Selection::Kind::Track);
        view.setPickable(BoardView::Selection::Kind::Via, true);
    }

    void gerberFilesAndArchivesInTheProjectTreeOpenInTheGerberViewer() {
        // A board with its fabrication files beside it: in Gerbers and as one ZIP for the factory.
        QTemporaryDir folder;
        Board saved = sample();
        const QString path = folder.filePath(QStringLiteral("sensor.ctrlboard"));
        ctrleda::io::saveBoard(saved, path.toStdString());
        const std::map<std::string, std::string> made = ctrleda::io::fabricationFiles(saved, "sensor");
        QDir(folder.path()).mkdir(QStringLiteral("gerber"));
        for (const auto& [name, text] : made) {
            QFile file(folder.filePath(QStringLiteral("gerber/") + QString::fromStdString(name)));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text.data(), static_cast<qint64>(text.size()));
        }
        {
            const std::string zip = ctrleda::io::zipArchive(made);
            QFile file(folder.filePath(QStringLiteral("sensor-fab.zip")));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(zip.data(), static_cast<qint64>(zip.size()));
            QFile other(folder.filePath(QStringLiteral("photos.zip")));
            QVERIFY(other.open(QIODevice::WriteOnly));
            const std::string pictures = ctrleda::io::zipArchive({{"a.jpg", "not really"}});
            other.write(pictures.data(), static_cast<qint64>(pictures.size()));
        }
        QVERIFY(GerberViewer::isManufacturingFile(QStringLiteral("x.GTL")));
        QVERIFY(GerberViewer::isManufacturingFile(QStringLiteral("x.gm1")));
        QVERIFY(GerberViewer::isManufacturingFile(QStringLiteral("x.G2")));
        QVERIFY(GerberViewer::isManufacturingFile(QStringLiteral("x.drl")));
        QVERIFY(!GerberViewer::isManufacturingFile(QStringLiteral("x.pdf")));
        QVERIFY(!GerberViewer::isManufacturingFile(QStringLiteral("x.gif")));
        QVERIFY(GerberViewer::isManufacturingArchive(folder.filePath(QStringLiteral("sensor-fab.zip"))));
        QVERIFY(!GerberViewer::isManufacturingArchive(folder.filePath(QStringLiteral("photos.zip"))));

        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(window.openFile(path));
        auto* tree = window.findChild<QTreeWidget*>(QStringLiteral("sheetTree"));
        const auto entry = [&](const QString& name) -> QTreeWidgetItem* {
            for (QTreeWidgetItemIterator it(tree); *it; ++it) {
                if ((*it)->data(0, Qt::UserRole).toString().endsWith(name)) return *it;
            }
            return nullptr;
        };
        const auto viewers = [&] {
            QList<GerberViewer*> open;
            for (GerberViewer* viewer : window.findChildren<GerberViewer*>(QStringLiteral("gerberViewer"))) {
                if (viewer->isVisible()) open << viewer;
            }
            return open;
        };
        // The archive: all it holds, each file a layer.
        QTreeWidgetItem* archive = entry(QStringLiteral("/sensor-fab.zip"));
        QVERIFY(archive);
        QVERIFY(archive->toolTip(0).size() > 0);
        emit tree->itemDoubleClicked(archive, 0);
        QTRY_COMPARE(viewers().size(), 1);
        int drawn = 0;
        for (const auto& [name, text] : made) {
            if (ctrleda::io::looksLikeDrill(text) || text.find("%FS") != std::string::npos) ++drawn;
        }
        QVERIFY(drawn >= 9);
        QCOMPARE(viewers().front()->layerCount(), drawn);
        QVERIFY(viewers().front()->windowTitle().contains(QStringLiteral("sensor-fab.zip")));
        auto* layerList = viewers().front()->findChild<QListWidget*>();
        QVERIFY(layerList && layerList->count() == drawn);
        QVERIFY(layerList->item(0)->text().startsWith(QStringLiteral("sensor-")));   // the names in the archive, without it
        // On a tab, which its cross closes.
        QVERIFY(!viewers().front()->isWindow());
        if (auto* tabs = window.findChild<QTabWidget*>()) emit tabs->tabCloseRequested(tabs->currentIndex());
        QTRY_COMPARE(viewers().size(), 0);
        // The folder gerber/ is in the tree, folded; a Gerber in it brings the other files of the folder along.
        QTreeWidgetItem* gerberFolder = nullptr;
        for (QTreeWidgetItemIterator it(tree); *it; ++it) {
            if ((*it)->data(0, Qt::UserRole + 2).toString() == QStringLiteral("dir:gerber")) gerberFolder = *it;
        }
        QVERIFY(gerberFolder);
        QVERIFY(!gerberFolder->isExpanded());
        QCOMPARE(gerberFolder->childCount(), static_cast<int>(made.size()));
        QTreeWidgetItem* copper = entry(QStringLiteral("/gerber/sensor-F_Cu.gbr"));
        QVERIFY(copper);
        QVERIFY(copper->toolTip(0).contains(QStringLiteral("Gerber")));
        emit tree->itemDoubleClicked(copper, 0);
        QTRY_COMPARE(viewers().size(), 1);
        QCOMPARE(viewers().front()->layerCount(), drawn);
        // On a tab, which its cross closes.
        QVERIFY(!viewers().front()->isWindow());
        if (auto* tabs = window.findChild<QTabWidget*>()) emit tabs->tabCloseRequested(tabs->currentIndex());
        QTRY_COMPARE(viewers().size(), 0);
        // A folder the user opened stays open when the tree is made anew.
        for (QTreeWidgetItemIterator it(tree); *it; ++it) {
            if ((*it)->data(0, Qt::UserRole + 2).toString() == QStringLiteral("dir:gerber")) gerberFolder = *it;   // made anew since, with the tabs
        }
        gerberFolder->setExpanded(true);
        window.showSchematic();
        window.showBoard();
        for (QTreeWidgetItemIterator it(tree); *it; ++it) {
            if ((*it)->data(0, Qt::UserRole + 2).toString() == QStringLiteral("dir:gerber")) QVERIFY((*it)->isExpanded());
        }
        // The ctrlEDA board itself still opens as a board, a ZIP of pictures in its own program (not here).
        QVERIFY(!GerberViewer::isManufacturingFile(path));
        // The viewer opens files straight from their paths too.
        GerberViewer direct;
        QStringList gerbers;
        for (const QFileInfo& file : QDir(folder.filePath(QStringLiteral("gerber"))).entryInfoList(QDir::Files)) gerbers << file.absoluteFilePath();
        QVERIFY(direct.openPaths(gerbers));
        QCOMPARE(direct.layerCount(), drawn);
        QVERIFY(!direct.openPaths({folder.filePath(QStringLiteral("photos.zip"))}));
    }

    void theProjectPanelListsTheFilesOfTheFolder() {
        // A saved project: beside its documents, the files of its folder, as Altium lists them.
        QTemporaryDir folder;
        Board saved;
        saved.name = "sensor";
        saved.setRectangularOutline(fromMm(30), fromMm(20));
        const QString path = folder.filePath(QStringLiteral("sensor.ctrlboard"));
        ctrleda::io::saveBoard(saved, path.toStdString());
        for (const char* other : {"sensor.pdf", "sensor-gerber.zip", "notes.txt"}) {
            QFile file(folder.filePath(QString::fromLatin1(other)));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(window.openFile(path));
        auto* tree = window.findChild<QTreeWidget*>(QStringLiteral("sheetTree"));
        QCOMPARE(tree->topLevelItemCount(), 2);
        QCOMPARE(tree->topLevelItem(0)->text(0), QStringLiteral("sensor.ctrlboard"));
        QTreeWidgetItem* files = tree->topLevelItem(1);
        QStringList names;
        for (int i = 0; i < files->childCount(); ++i) names << files->child(i)->text(0);
        QCOMPARE(names, (QStringList{"notes.txt", "sensor-gerber.zip", "sensor.ctrlboard", "sensor.pdf"}));
        QVERIFY(files->child(2)->font(0).bold());  // the project that is open
        // Pictures of the panel on each page, to be looked at.
        const auto picture = [&](const char* name) {
            QTest::qWait(80);
            if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) {
                window.grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/project-panel-%1.png").arg(QLatin1String(name)));
            }
        };
        window.showSchematic();
        picture("schematic");
        window.showBoard();
        picture("board");
        window.showLibrary(QString());
        picture("library");

        // The pages are tabs, to be pulled out with the mouse; the panel, the View menu and Ctrl+Alt+1/2/3 open them too.
        auto* pages = window.findChild<QTabWidget*>();
        QVERIFY(pages && pages->tabBar()->isVisible());
        window.findChild<QAction*>("cmd:Go to the Schematic")->trigger();
        QVERIFY(window.findChild<SchematicView*>()->isVisible());
        window.findChild<QAction*>("cmd:Go to the Board")->trigger();
        QVERIFY(window.findChild<BoardView*>()->isVisible());
        // A page taken into its own window and back.
        window.findChild<QAction*>("cmd:Schematic in Its Own Window")->trigger();
        window.findChild<QAction*>("cmd:All Windows Back into One")->trigger();
        QCOMPARE(pages->count(), 3);
    }

    void aLibraryPartIsDrawnForALook() {
        // For a look by eye: CTRLEDA_PICTURE_LIB names a .ctrllib, its first part is drawn on the board and every
        // unit of its first symbol on a sheet, as pictures in CTRLEDA_SAVE_PICTURES. Without them: nothing.
        if (!qEnvironmentVariableIsSet("CTRLEDA_PICTURE_LIB") || !qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) QSKIP("only for pictures");
        const QString out = qEnvironmentVariable("CTRLEDA_SAVE_PICTURES");
        std::vector<Footprint> footprints;
        std::vector<SymbolDef> symbols;
        ctrleda::io::readLibraryParts(ctrleda::io::readTextFile(qEnvironmentVariable("CTRLEDA_PICTURE_LIB").toStdString()), footprints, symbols);
        QVERIFY(!footprints.empty() && !symbols.empty());
        ctrleda::mcp::Session session;
        session.board.setRectangularOutline(fromMm(24), fromMm(24));
        Footprint part = footprints[0];
        part.reference = "U1";
        part.position = {fromMm(12), fromMm(12)};
        session.board.footprints.push_back(part);
        BoardView view(session);
        view.resize(900, 900);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.fit();
        QTest::qWait(50);
        view.grab().save(out + "/library-footprint.png");
        Schematic& sheet = session.board.schematic;
        const int units = std::max(1, symbols[0].units);
        for (int u = 1; u <= units; ++u) {
            SchSymbol unit = makeSchSymbol(sheet, symbols[0], u);
            unit.reference = "U1";
            unit.position = {fromMm(50.8 * ((u - 1) % 4) + 25.4), fromMm(-76.2 * ((u - 1) / 4))};
            sheet.symbols.push_back(unit);
        }
        SchematicView drawn(session);
        drawn.resize(1600, 1100);
        drawn.show();
        QVERIFY(QTest::qWaitForWindowExposed(&drawn));
        drawn.fit();
        QTest::qWait(50);
        drawn.grab().save(out + "/library-symbol.png");
    }

    void theBoardIsDrawnAnewByAnotherThreadWhenTheViewRests() {
        // Zooming only stretches the kept picture; once the wheel rests it is drawn anew by another thread, and the
        // window does not wait for it. What comes back is the same picture as one drawn straight away.
        qputenv("CTRLEDA_SMOOTH_ZOOM", "1");
        ctrleda::mcp::Session session;
        session.board = sample();
        BoardView view(session);
        view.resize(700, 500);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.fit();
        QTest::qWait(50);
        for (int notch = 0; notch < 3; ++notch) {
            QWheelEvent wheel(QPointF(300, 200), view.mapToGlobal(QPointF(300, 200)), {}, {0, 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(&view, &wheel);
            QTest::qWait(20);
        }
        QTest::qWait(1500);   // the glide, the rest and the picture of the other thread
        const QImage later = view.grab().toImage();
        qunsetenv("CTRLEDA_SMOOTH_ZOOM");
        qputenv("CTRLEDA_NO_PAINT_CACHE", "1");
        const QImage straight = view.grab().toImage();
        qunsetenv("CTRLEDA_NO_PAINT_CACHE");
        QCOMPARE(later.size(), straight.size());
        int differ = 0;
        for (int y = 0; y < later.height(); ++y)
            for (int x = 0; x < later.width(); ++x)
                if (later.pixel(x, y) != straight.pixel(x, y)) ++differ;
        QVERIFY2(differ < later.width() * later.height() / 200, qPrintable(QString::number(differ)));
    }

    void numbersInFilesHaveAPointInEveryCountry() {
        // Qt takes the language of the system over on Linux and macOS; under a Slovak one the C library would read 0.25 as 0.
        QCOMPARE(QByteArray(std::setlocale(LC_NUMERIC, nullptr)), QByteArray("C"));
        QCOMPARE(std::strtod("0.25", nullptr), 0.25);
    }

    void anErrorNobodyCaughtIsShownAndTheProgramGoesOn() {
        class Throws : public QObject {
            bool event(QEvent* event) override {
                if (event->type() == QEvent::User) throw std::runtime_error("no room on the disk");
                return QObject::event(event);
            }
        } object;
        QVERIFY(TestApplication::errors.isEmpty());
        // Three commands that end with an error: it is shown once, not three times.
        for (int i = 0; i < 3; ++i) Application::guarded([] { throw std::runtime_error("the folder is gone"); });
        QTest::qWait(50);
        QCOMPARE(TestApplication::errors, QStringList{QStringLiteral("the folder is gone")});
        TestApplication::errors.clear();
#ifndef Q_OS_MACOS   // there an error cannot pass through Qt (see Application)
        for (int i = 0; i < 3; ++i) QCoreApplication::postEvent(&object, new QEvent(QEvent::User));
        QTest::qWait(50);
        QCOMPARE(TestApplication::errors, QStringList{QStringLiteral("no room on the disk")});
        TestApplication::errors.clear();
#endif
    }

    void whatIsWrittenDownIsDrawnTheSame() {
        // A drawing written into a list and played in bands by several threads is the drawing itself: every kind of
        // shape a board or a sheet is made of.
        const auto paint = [](QPainter& p) {
            p.setPen(QPen(Qt::darkGreen, 6, Qt::SolidLine, Qt::RoundCap));
            p.drawPoint(QPointF(30, 30));
            p.drawLine(QPointF(60, 30), QPointF(160, 50));
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(200, 40, 40, 150));
            p.drawRect(QRectF(20, 60, 80, 40));
            p.drawEllipse(QPointF(140, 80), 25, 15);
            p.drawRoundedRect(QRectF(180, 60, 60, 50), 8, 8);
            p.drawPie(QRectF(250, 60, 50, 50), 90 * 16, 180 * 16);
            p.fillRect(QRectF(20, 110, 30, 30), Qt::blue);
            QPainterPath ring;
            ring.addEllipse(QPointF(100, 150), 30, 30);
            ring.addEllipse(QPointF(100, 150), 12, 12);
            p.drawPath(ring);
            p.save();
            p.translate(220, 170);
            p.rotate(30);
            p.scale(2, 2);
            p.setPen(QPen(Qt::black, 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(QPolygonF({{0, 0}, {30, 0}, {15, 20}}));
            QImage picture(10, 10, QImage::Format_RGB32);
            picture.fill(Qt::magenta);
            p.drawImage(QRectF(-20, 0, 15, 15), picture);
            p.restore();
        };
        const DrawingList list = DrawingList::record(paint);
        for (const double zoom : {1.0, 3.0}) {
            QImage straight(static_cast<int>(320 * zoom), static_cast<int>(260 * zoom), QImage::Format_RGB32), played = straight;
            straight.fill(Qt::white);
            {
                QPainter p(&straight);
                p.setRenderHint(QPainter::Antialiasing);
                p.scale(zoom, zoom);
                paint(p);
            }
            DrawingList::inBands(played, [&](QPainter& p, const QRectF& band) {
                p.fillRect(band, Qt::white);
                p.scale(zoom, zoom);
                list.play(p, QRectF(band.left() / zoom, band.top() / zoom, band.width() / zoom, band.height() / zoom), 1 / zoom);
            });
            int differ = 0;
            for (int y = 0; y < straight.height(); ++y) {
                for (int x = 0; x < straight.width(); ++x) {
                    const QColor a = straight.pixelColor(x, y), b = played.pixelColor(x, y);
                    differ += std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue()) > 120;
                }
            }
            QVERIFY2(differ < 40 * zoom, qPrintable(QStringLiteral("%1 at %2").arg(differ).arg(zoom)));
        }
    }

    void aChangeOfTheBoardWhileTheViewGlidesIsShown() {
        // While the view moves the board is not looked at for each picture: a change made just then still appears.
        qputenv("CTRLEDA_SMOOTH_ZOOM", "1");
        const auto off = qScopeGuard([] { qunsetenv("CTRLEDA_SMOOTH_ZOOM"); });
        ctrleda::mcp::Session session;
        session.board = sample();
        BoardView view(session);
        view.resize(700, 500);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.fit();
        QTest::qWait(50);
        const auto turn = [&](int by) {
            QWheelEvent wheel(QPointF(350, 250), view.mapToGlobal(QPointF(350, 250)), {}, {0, by}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(&view, &wheel);
        };
        turn(120);
        QTest::qWait(30);
        turn(-120);
        session.board.footprints.clear();
        session.board.tracks.clear();
        session.board.vias.clear();
        session.board.zones.clear();
        view.update();   // together with the picture of the glide
        QTest::qWait(1500);
        const QImage later = view.grab().toImage();
        qputenv("CTRLEDA_NO_PAINT_CACHE", "1");
        const QImage straight = view.grab().toImage();
        qunsetenv("CTRLEDA_NO_PAINT_CACHE");
        int differ = 0;
        for (int y = 0; y < later.height(); ++y)
            for (int x = 0; x < later.width(); ++x) differ += later.pixel(x, y) != straight.pixel(x, y);
        QVERIFY2(differ < later.width() * later.height() / 200, qPrintable(QString::number(differ)));
    }

    void theProjectStaysAtTheTopOfTheLeftColumn() {
        // An older layout put the nets above the project: the project goes back to the top, the nets under it.
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QDockWidget *project = nullptr, *nets = nullptr;
        for (QDockWidget* dock : window.findChildren<QDockWidget*>()) {
            if (dock->windowTitle() == QStringLiteral("Project")) project = dock;
            if (dock->windowTitle() == QStringLiteral("Nets")) nets = dock;
        }
        QVERIFY(project && nets);
        window.removeDockWidget(project);
        window.splitDockWidget(nets, project, Qt::Vertical);
        project->show();
        QTest::qWait(50);
        QVERIFY(nets->geometry().top() < project->geometry().top());
        window.showSchematic();
        window.showBoard();
        QTest::qWait(50);
        QVERIFY(nets->isVisible() && project->isVisible());
        QVERIFY(project->geometry().top() < nets->geometry().top());
        QCOMPARE(project->geometry().left(), nets->geometry().left());
    }

    void theLayerBarUnderTheBoardChoosesAndHidesLayers() {
        // "All" and a button for each copper layer along the bottom of the board.
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        BoardView* view = window.findChild<BoardView*>();
        QFrame* bar = window.findChild<QFrame*>(QStringLiteral("layerBar"));
        QVERIFY(view && bar && bar->isVisible());
        QCOMPARE(bar->parentWidget(), static_cast<QWidget*>(view));
        QVERIFY(bar->geometry().bottom() < view->height() && bar->geometry().bottom() > view->height() - 60);
        QList<QToolButton*> chips = bar->findChildren<QToolButton*>(QStringLiteral("layerChip"));
        QCOMPARE(chips.size(), 2);   // a new board: front and back
        QVERIFY(chips[0]->isChecked() && !chips[1]->isChecked());
        QTest::mouseClick(chips[1], Qt::LeftButton);
        QCOMPARE(view->activeLayer(), 1);
        chips = bar->findChildren<QToolButton*>(QStringLiteral("layerChip"));
        QVERIFY(chips[1]->isChecked() && !chips[0]->isChecked());
        emit chips[0]->customContextMenuRequested(QPoint(2, 2));   // the right button: shown or hidden
        QVERIFY(!view->layerVisible(0));
        QTest::mouseClick(bar->findChild<QToolButton*>(QStringLiteral("layerAll")), Qt::LeftButton);
        QVERIFY(view->layerVisible(0) && view->layerVisible(1));
    }

    void theStatusShowsHowFarTheBoardIs() {
        // Placed parts, routed nets and connections, and what the check found, at the top of the properties.
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(window.openFile(QStringLiteral(CTRLEDA_EXAMPLES "/drony/openesc-20x20.ctrlboard")));
        QTest::qWait(50);
        QWidget* status = window.findChild<QWidget*>(QStringLiteral("boardStatus"));
        QVERIFY(status && status->isVisible());
        const QList<QProgressBar*> bars = status->findChildren<QProgressBar*>();
        QCOMPARE(bars.size(), 3);
        for (QProgressBar* bar : bars) QVERIFY(bar->maximum() > 0 && bar->value() >= 0 && bar->value() <= bar->maximum());
        QVERIFY(bars[0]->maximum() > 10);   // the parts of the board
        // The selection filter as buttons: the same as the menu, both ways.
        auto* tracks = status->findChild<QPushButton*>(QStringLiteral("chip:Tracks"));
        QAction* trackFilter = window.findChild<QAction*>(QStringLiteral("filter:Tracks"));
        QVERIFY(tracks && trackFilter && tracks->isChecked());
        QTest::mouseClick(tracks, Qt::LeftButton);
        QVERIFY(!trackFilter->isChecked() && !tracks->isChecked());
        trackFilter->setChecked(true);
        QVERIFY(tracks->isChecked());
        QTest::mouseClick(tracks, Qt::LeftButton);
        QTest::mouseClick(status->findChild<QPushButton*>(QStringLiteral("chip:all")), Qt::LeftButton);
        QVERIFY(trackFilter->isChecked());
        // The units as a row of buttons: one at a time, the same as View > Units.
        auto* mils = status->findChild<QPushButton*>(QStringLiteral("unit:mil"));
        auto* mm = status->findChild<QPushButton*>(QStringLiteral("unit:mm"));
        QTest::mouseClick(mils, Qt::LeftButton);
        QVERIFY(mils->isChecked() && !mm->isChecked());
        QCOMPARE(QSettings().value(QStringLiteral("units")).toString(), QStringLiteral("mil"));
        QTest::mouseClick(mm, Qt::LeftButton);
        QVERIFY(mm->isChecked() && !mils->isChecked());
        // What the board is: size, area, build and contents.
        auto* info = status->findChild<QLabel*>(QStringLiteral("boardInfo"));
        QVERIFY(info);
        const QString text = info->text();
        double low = 1e300, high = -1e300;
        for (const ctrleda::core::Point& p : window.session().board.outline) low = std::min(low, ctrleda::core::toMm(p.x)), high = std::max(high, ctrleda::core::toMm(p.x));
        QVERIFY2(text.contains(QLocale().toString(high - low, 'f', 2) + QStringLiteral(" \u00d7 ")), qPrintable(text));
        QVERIFY(text.contains(QStringLiteral(" mm\u00b2")));
        QVERIFY(text.contains(QStringLiteral("Copper layers")) && text.contains(QStringLiteral("Drilled holes")));
        QVERIFY(text.contains(QString::number(window.session().board.footprints.size())));
        window.showSchematic();
        QVERIFY(!status->isVisible());   // a status of the board only
    }

    void theStartPageListsTheProjectsFromGitAndDownloadsNewOnes() {
        // The projects kept in the program to choose from - one not on this computer any more is downloaded
        // again when opened - and a new one by its address, into the folder chosen for projects.
        if (git::executable().isEmpty()) QSKIP("no git on this computer");
        qputenv("CTRLEDA_QUIET_GIT", "1");
        // For a picture in a language: CTRLEDA_PICTURE_LANGUAGE (sk, de...).
        TableTranslator language;
        if (qEnvironmentVariableIsSet("CTRLEDA_PICTURE_LANGUAGE") && language.loadLanguage(qEnvironmentVariable("CTRLEDA_PICTURE_LANGUAGE"))) QApplication::installTranslator(&language);
        const auto english = qScopeGuard([&language] { QApplication::removeTranslator(&language); });
        QTemporaryDir place;
        const auto keep = qScopeGuard([] {
            QSettings().remove(QStringLiteral("git/repositories"));
            QSettings().remove(QStringLiteral("git/folder"));
        });
        const auto gitIn = [](const QString& folder, const QStringList& args) {
            return git::run(QStringList{"-c", "user.name=Test", "-c", "user.email=test@example.com"} + args, folder).ok();
        };
        const QString remote = place.filePath("led-driver.git"), first = place.filePath("first");
        QVERIFY(gitIn(place.path(), {"init", "--bare", "-b", "main", remote}));
        QVERIFY(gitIn(place.path(), {"clone", remote, first}));
        Board board = sample();
        board.name = "on github";
        ctrleda::io::saveBoard(board, (first + "/board.ctrlboard").toStdString());
        QVERIFY(gitIn(first, {"add", "--all"}));
        QVERIFY(gitIn(first, {"commit", "-m", "first"}));
        QVERIFY(gitIn(first, {"push", "-u", "origin", "main"}));
        // Kept in the program, its folder gone; the projects go to a folder of their own.
        QSettings().remove(QStringLiteral("git/repositories"));
        const QString gone = place.filePath("gone/led-driver");
        {
            QSettings settings;
            settings.beginWriteArray(QStringLiteral("git/repositories"), 1);
            settings.setArrayIndex(0);
            settings.setValue(QStringLiteral("url"), remote);
            settings.setValue(QStringLiteral("folder"), gone);
            settings.endArray();
        }
        MainWindow::setProjectsFolder(place.filePath("projects"));
#ifndef Q_OS_WIN
        // The projects folder behind a link, as the temporary one of macOS is: git names its true place.
        if (!QFileInfo::exists(place.filePath("projects"))) {
            QDir().mkpath(place.filePath("true place"));
            QVERIFY(QFile::link(place.filePath("true place"), place.filePath("projects")));
        }
#endif
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        // The start page is a tab before the board, not a window over it.
        window.showWelcome();
        auto* page = window.findChild<QWidget*>(QStringLiteral("welcome"));
        auto* tabs = window.findChild<QTabWidget*>();
        QVERIFY(page && tabs);
        QVERIFY(!page->isWindow());
        QCOMPARE(tabs->indexOf(page), 0);
        QCOMPARE(tabs->currentWidget(), page);
        QVERIFY(tabs->tabBar()->isVisible());
        QCOMPARE(tabs->count(), 4);
        auto* list = page->findChild<QTreeWidget*>(QStringLiteral("welcomeProjects"));
        QCOMPARE(list->topLevelItemCount(), 1);
        QCOMPARE(list->topLevelItem(0)->text(0), QStringLiteral("led-driver"));
        QVERIFY(page->findChild<QLabel*>(QStringLiteral("welcomeFolder"))->text().contains(QDir::toNativeSeparators(place.filePath("projects"))));
        QVERIFY(page->findChild<QPushButton*>(QStringLiteral("welcomeImport")));
        picture(&window, "welcome.png");
        page->findChild<QPushButton*>(QStringLiteral("welcomeOpenProject"))->click();   // downloaded again, opened
        QCOMPARE(window.session().board.name, std::string("on github"));
        QVERIFY(QFileInfo::exists(gone + "/board.ctrlboard"));
        QVERIFY(tabs->currentWidget() != page);   // on the board now; the start page stays a click away

        // A new one by its address: into the projects folder, kept in the list, first.
        window.showWelcome();
        QCOMPARE(tabs->currentWidget(), page);
        QCOMPARE(tabs->count(), 4);
        page->findChild<QLineEdit*>(QStringLiteral("welcomeAddress"))->setText(remote);
        page->findChild<QPushButton*>(QStringLiteral("welcomeDownload"))->click();
        const QString downloaded = place.filePath("projects/led-driver");
        QVERIFY(QFileInfo::exists(downloaded + "/board.ctrlboard"));
        QCOMPARE(MainWindow::gitRepositories().size(), 2);
        QCOMPARE(QDir::cleanPath(MainWindow::gitRepositories().first().folder), QDir::cleanPath(downloaded));
        QCOMPARE(QString::fromStdString(window.session().board.name), QStringLiteral("on github"));

        // Taken off the list. The question first said no to, then yes; the folder stays, for it was not asked to go.
        const auto answer = [&window](const QString& button, bool trash) {
            auto* timer = new QTimer(&window);
            connect(timer, &QTimer::timeout, &window, [&window, timer, button, trash] {
                auto* ask = window.findChild<QMessageBox*>(QStringLiteral("removeProject"));
                if (!ask || !ask->isVisible()) return;   // git is asked first
                timer->stop();
                timer->deleteLater();
                if (trash) ask->findChild<QCheckBox*>(QStringLiteral("trashFolder"))->setChecked(true);
                for (QAbstractButton* one : ask->buttons()) {
                    if (one->text().contains(button)) one->click();
                }
            });
            timer->start(20);
        };
        window.showWelcome();
        auto* forget = page->findChild<QPushButton*>(QStringLiteral("welcomeForget"));
        list->setCurrentItem(list->topLevelItem(1));
        answer(QStringLiteral("Cancel"), false);
        forget->click();
        QCOMPARE(list->topLevelItemCount(), 2);
        list->setCurrentItem(list->topLevelItem(1));
        answer(QStringLiteral("Remove"), false);
        forget->click();
        QCOMPARE(list->topLevelItemCount(), 1);
        QCOMPARE(MainWindow::gitRepositories().size(), 1);
        QVERIFY(QFileInfo::exists(gone + "/board.ctrlboard"));
        // The one that is open is closed with it, and leaves the project panel.
        auto* tree = window.findChild<QTreeWidget*>(QStringLiteral("sheetTree"));
        const auto inTree = [&] {
            for (QTreeWidgetItemIterator it(tree); *it; ++it) {
                if ((*it)->text(0).contains(QStringLiteral("led-driver"))) return true;
            }
            return false;
        };
        QVERIFY(inTree());
        list->setCurrentItem(list->topLevelItem(0));
        answer(QStringLiteral("Remove"), false);
        forget->click();
        QCOMPARE(list->topLevelItemCount(), 0);
        QVERIFY(!inTree());
        QVERIFY(window.session().board.footprints.empty());

        // The boards last opened from the disk: the latest first, one gone from the disk left out; others that
        // lie among the projects after them.
        const auto recentKept = qScopeGuard([] { QSettings().remove(QStringLiteral("files/recent")); });
        QSettings().remove(QStringLiteral("files/recent"));
        Board other = sample();
        other.name = "on the disk";
        const QString local = place.filePath("local/esc.ctrlboard");
        QDir().mkpath(place.filePath("local"));
        ctrleda::io::saveBoard(other, local.toStdString());
        MainWindow::rememberRecentBoard(place.filePath("local/missing.ctrlboard"));
        MainWindow::rememberRecentBoard(local);
        QCOMPARE(MainWindow::recentBoards().first(), QDir::cleanPath(local));
        window.showWelcome();
        auto* recent = page->findChild<QListWidget*>(QStringLiteral("welcomeRecent"));
        QCOMPARE(recent->item(0)->text(), QStringLiteral("esc"));
        QStringList named;
        for (int i = 0; i < recent->count(); ++i) named << recent->item(i)->toolTip();
        QVERIFY(named.contains(QDir::toNativeSeparators(QDir::cleanPath(downloaded + "/board.ctrlboard"))));   // never opened since the list was emptied
        QVERIFY(!named.join(QLatin1Char('|')).contains(QStringLiteral("missing")));
        emit recent->itemActivated(recent->item(0));
        QCOMPARE(window.session().board.name, std::string("on the disk"));
        // Closed: the three pages stay.
        emit tabs->tabCloseRequested(tabs->indexOf(page));
        QCOMPARE(tabs->count(), 3);
    }

    void aDownloadedKicadProjectBecomesABoardAndItsFilesOpenOnTabs() {
        if (git::executable().isEmpty()) QSKIP("no git on this computer");
        qputenv("CTRLEDA_QUIET_GIT", "1");
        QTemporaryDir place;
        const auto keep = qScopeGuard([] {
            for (const char* key : {"git/repositories", "git/folder", "files/recent"}) QSettings().remove(QString::fromLatin1(key));
        });
        QSettings().remove(QStringLiteral("git/repositories"));
        QSettings().remove(QStringLiteral("files/recent"));
        const auto gitIn = [](const QString& folder, const QStringList& args) {
            return git::run(QStringList{"-c", "user.name=Test", "-c", "user.email=test@example.com"} + args, folder).ok();
        };
        const auto write = [](const QString& path, const QByteArray& bytes) {
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(bytes);
        };
        // As such projects are published: a folder for each revision with the KiCad files, and papers beside them.
        const QString first = place.filePath("first"), remote = place.filePath("esp.git");
        QVERIFY(gitIn(place.path(), {"init", "--bare", "-b", "main", remote}));
        QVERIFY(gitIn(place.path(), {"clone", remote, first}));
        const auto pcb = [](const char* reference) {
            return QByteArray("(kicad_pcb (version 20171130) (host pcbnew 5) (layers (0 F.Cu signal) (31 B.Cu signal) (44 Edge.Cuts user))\n (net 0 \"\") (net 1 A)\n"
                              " (module R (layer F.Cu) (at 10 10) (fp_text reference ") + reference + " (at 0 0) (layer F.SilkS)) (pad 1 smd rect (at 0 0) (size 1 1) (layers F.Cu) (net 1 A)))\n"
                              " (gr_line (start 0 0) (end 30 0) (layer Edge.Cuts) (width 0.1)) (gr_line (start 30 0) (end 30 20) (layer Edge.Cuts) (width 0.1))\n"
                              " (gr_line (start 30 20) (end 0 20) (layer Edge.Cuts) (width 0.1)) (gr_line (start 0 20) (end 0 0) (layer Edge.Cuts) (width 0.1))\n)\n";
        };
        for (const auto& [revision, reference] : {std::pair{"rev-2", "R2"}, std::pair{"rev-10", "R10"}, std::pair{"rev-1", "R1"}}) {
            const QString base = first + "/HARDWARE/" + revision + "/esp_" + revision;
            write(base + ".kicad_pcb", pcb(reference));
            write(base + ".pro", "[pcbnew]\n");
        }
        write(first + "/HARDWARE/rev-10/BackupFiles/esp_rev-99.kicad_pcb", pcb("R99"));   // a copy the other program kept
        write(first + "/README.md", "# ESP board\n\nA *board* with a table:\n\n| a | b |\n|---|---|\n| 1 | 2 |\n");
        write(first + "/SOFTWARE/main.c", "int main(void) { return 0; }\n");
        write(first + "/bom.csv", "Part;Value\nR1;\"10k; 1%\"\n");
        write(first + "/table.xlsx", QByteArray::fromStdString(ctrleda::io::zipArchive({
            {"xl/workbook.xml", "<workbook xmlns:r=\"r\"><sheets><sheet name=\"BOM\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>"},
            {"xl/_rels/workbook.xml.rels", "<Relationships><Relationship Id=\"rId1\" Target=\"worksheets/sheet1.xml\"/></Relationships>"},
            {"xl/sharedStrings.xml", "<sst><si><t>Name</t></si><si><r><t>Cap</t></r><r><t>acitor</t></r></si></sst>"},
            {"xl/worksheets/sheet1.xml", "<worksheet><sheetData><row r=\"1\"><c r=\"A1\" t=\"s\"><v>0</v></c></row><row r=\"3\"><c r=\"B3\" t=\"s\"><v>1</v></c><c r=\"C3\"><v>4.7</v></c></row></sheetData></worksheet>"}})));
        write(first + "/sheet.ods", QByteArray::fromStdString(ctrleda::io::zipArchive({{"content.xml",
            "<o:doc xmlns:o=\"o\" xmlns:table=\"t\" xmlns:text=\"x\"><table:table table:name=\"One\"><table:table-row><table:table-cell table:number-columns-repeated=\"2\"><text:p>twice</text:p></table:table-cell>"
            "<table:table-cell table:number-columns-repeated=\"16000\"/></table:table-row><table:table-row table:number-rows-repeated=\"1048575\"><table:table-cell/></table:table-row></table:table></o:doc>"}})));
        write(first + "/manual.odt", QByteArray::fromStdString(ctrleda::io::zipArchive({{"content.xml",
            "<o:doc xmlns:o=\"o\" xmlns:text=\"x\"><text:h text:outline-level=\"2\">Pin map</text:h><text:p>GPIO0 &lt;boot&gt;</text:p></o:doc>"}})));
        write(first + "/cube.wrl", "#VRML V2.0 utf8\nTransform { translation 1 0 0 children [ Shape { appearance Appearance { material DEF RED Material { diffuseColor 1 0 0 } }\n"
                                   "geometry IndexedFaceSet { coord Coordinate { point [ 0 0 0, 1 0 0, 1 1 0, 0 1 0 ] } coordIndex [ 0,1,2,3,-1 ] } } ] }\n");
        QImage image(40, 30, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(first + "/photo.png"));
        write(first + "/firmware.bin", QByteArray("\0\1\2\3binary\0", 12));
        write(first + "/gerber/board-F_Cu.gbr", "%FSLAX46Y46*%\n%MOMM*%\n%ADD10C,1*%\nD10*\nX0Y0D03*\nM02*\n");
        write(first + "/gerber/board-B_Cu.gbr", "%FSLAX46Y46*%\n%MOMM*%\n%ADD10C,1*%\nD10*\nX0Y0D03*\nM02*\n");
#ifdef CTRLEDA_PDF
        {
            QPdfWriter pdf(first + "/schematic.pdf");
            QPainter painter(&pdf);
            painter.drawText(200, 200, QStringLiteral("schematic"));
        }
#endif
        QVERIFY(gitIn(first, {"add", "--all"}));
        QVERIFY(gitIn(first, {"commit", "-m", "first"}));
        QVERIFY(gitIn(first, {"push", "-u", "origin", "main"}));

        MainWindow::setProjectsFolder(place.filePath("projects"));
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.showWelcome();
        auto* page = window.findChild<QWidget*>(QStringLiteral("welcome"));
        auto* tabs = window.findChild<QTabWidget*>();
        page->findChild<QLineEdit*>(QStringLiteral("welcomeAddress"))->setText(remote);
        page->findChild<QPushButton*>(QStringLiteral("welcomeDownload"))->click();
        // Every revision has its board beside it, and the newest - 10 comes after 2 - is open.
        const QString root = place.filePath("projects/esp");
        for (const char* revision : {"rev-1", "rev-2", "rev-10"}) QVERIFY(QFileInfo::exists(root + "/HARDWARE/" + revision + "/esp_" + revision + ".ctrlboard"));
        QVERIFY(!QFileInfo::exists(root + "/HARDWARE/rev-10/BackupFiles/esp_rev-99.ctrlboard"));
        QCOMPARE(window.session().board.footprints.size(), std::size_t(1));
        QCOMPARE(window.session().board.footprints[0].reference, std::string("R10"));
        QVERIFY(tabs->currentWidget() != page);
        QVERIFY(!window.windowTitle().contains(QLatin1Char('*')));   // as in its file: nothing to save
        QVERIFY(MainWindow::recentBoards().first().endsWith(QStringLiteral("esp_rev-10.ctrlboard")));

        auto* tree = window.findChild<QTreeWidget*>(QStringLiteral("sheetTree"));
        const auto open = [&](const QString& name) -> QWidget* {
            for (QTreeWidgetItemIterator it(tree); *it; ++it) {
                if (!(*it)->data(0, Qt::UserRole).toString().endsWith(name)) continue;
                // With the mouse, as a user does it: a click for a file, a second one at once for a board.
                for (QTreeWidgetItem* parent = (*it)->parent(); parent; parent = parent->parent()) parent->setExpanded(true);
                tree->scrollToItem(*it);
                const QPoint at = tree->visualItemRect(*it).center();
                if (!tree->viewport()->rect().contains(at)) return nullptr;
                const int scrolled = tree->verticalScrollBar()->value();
                QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, at);
                const bool board = name.endsWith(QStringLiteral("pcb"));
                if (board) {
                    QTest::mouseDClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, at);
                } else {
                    // The tree stays where it was, with the file that is open chosen in it.
                    if (tree->verticalScrollBar()->value() != scrolled || !tree->currentItem() || !tree->currentItem()->font(0).bold()) return nullptr;
                    if (!tree->currentItem()->data(0, Qt::UserRole).toString().endsWith(name)) return nullptr;
                }
                return tabs->currentWidget();
            }
            return nullptr;
        };
        // Another revision by its KiCad file: the board made from it.
        QVERIFY(open(QStringLiteral("/esp_rev-2.kicad_pcb")));
        QCOMPARE(window.session().board.footprints[0].reference, std::string("R2"));
        // The files, each on its tab.
        const int before = tabs->count();
        QWidget* readme = open(QStringLiteral("/README.md"));
        QVERIFY(readme && readme->findChild<QTextBrowser*>(QStringLiteral("documentText"))->toPlainText().startsWith(QStringLiteral("ESP board")));
        QVERIFY(open(QStringLiteral("/main.c"))->findChild<QPlainTextEdit*>(QStringLiteral("documentText"))->toPlainText().contains(QStringLiteral("int main")));
        auto* csv = open(QStringLiteral("/bom.csv"))->findChild<QTableWidget*>(QStringLiteral("documentTable"));
        QCOMPARE(csv->item(1, 1)->text(), QStringLiteral("10k; 1%"));
        auto* xlsx = open(QStringLiteral("/table.xlsx"))->findChild<QTableWidget*>(QStringLiteral("documentTable"));
        QCOMPARE(xlsx->rowCount(), 3);
        QCOMPARE(xlsx->item(2, 1)->text(), QStringLiteral("Capacitor"));
        QCOMPARE(xlsx->item(2, 2)->text(), QStringLiteral("4.7"));
        auto* ods = open(QStringLiteral("/sheet.ods"))->findChild<QTableWidget*>(QStringLiteral("documentTable"));
        QCOMPARE(ods->rowCount(), 1);
        QCOMPARE(ods->columnCount(), 2);
        QCOMPARE(ods->item(0, 1)->text(), QStringLiteral("twice"));
        QVERIFY(open(QStringLiteral("/manual.odt"))->findChild<QTextBrowser*>(QStringLiteral("documentText"))->toPlainText().contains(QStringLiteral("GPIO0 <boot>")));
        QVERIFY(open(QStringLiteral("/photo.png"))->findChild<QGraphicsView*>(QStringLiteral("documentPicture")));
        auto* model = open(QStringLiteral("/cube.wrl"))->findChild<ModelView*>(QStringLiteral("documentModel"));
        QVERIFY(model);
        QTRY_VERIFY(model->drawn());
        QWidget* binary = open(QStringLiteral("/firmware.bin"));
        QVERIFY(!static_cast<DocumentPage*>(binary)->problem().isEmpty());
        QVERIFY(binary->findChild<QPushButton*>(QStringLiteral("documentOwnProgram")));
        QWidget* copper = open(QStringLiteral("/board-F_Cu.gbr"));
        QCOMPARE(copper->findChild<GerberViewer*>()->layerCount(), 2);
        QCOMPARE(open(QStringLiteral("/board-B_Cu.gbr")), copper);   // they are looked at together
        int opened = 10;
#ifdef CTRLEDA_PDF
        QWidget* pdf = open(QStringLiteral("/schematic.pdf"));
        QVERIFY2(static_cast<DocumentPage*>(pdf)->problem().isEmpty(), qPrintable(static_cast<DocumentPage*>(pdf)->problem()));
        pdf->findChild<QPushButton*>(QStringLiteral("pdfNearer"))->click();
        ++opened;
#endif
        QCOMPARE(tabs->count(), before + opened);
        picture(&window, "documents.png");
        // Opened again: the same tab.
        QCOMPARE(open(QStringLiteral("/README.md")), readme);
        QCOMPARE(tabs->count(), before + opened);
        // The tree follows the tabs too.
        tabs->setCurrentWidget(copper);
        QVERIFY(tree->currentItem()->data(0, Qt::UserRole).toString().endsWith(QStringLiteral("/board-B_Cu.gbr")));
        window.showSchematic();
        QVERIFY(tree->currentItem() && tree->currentItem()->font(0).bold());
        QVERIFY(!tree->currentItem()->data(0, Qt::UserRole).toString().endsWith(QStringLiteral(".gbr")));
        tabs->setCurrentWidget(readme);
        // On a file the commands of the board are not at hand, and Esc in the Gerber viewer closes nothing.
        QVERIFY(!window.findChild<QAction*>(QStringLiteral("cmd:Delete"))->isVisible());
        tabs->setCurrentWidget(copper);
        QTest::keyClick(copper->findChild<GerberViewer*>(), Qt::Key_Escape);
        QVERIFY(copper->findChild<GerberViewer*>()->isVisible());
        emit tabs->tabCloseRequested(tabs->indexOf(readme));
        QCOMPARE(tabs->count(), before + opened - 1);
        // Opened again later: the revision worked on last, not converted anew.
        MainWindow later;
        later.showWelcome();
        auto* there = later.findChild<QWidget*>(QStringLiteral("welcome"));
        QCOMPARE(there->findChild<QTreeWidget*>(QStringLiteral("welcomeProjects"))->topLevelItemCount(), 1);
        there->findChild<QPushButton*>(QStringLiteral("welcomeOpenProject"))->click();
        QCOMPARE(later.session().board.footprints[0].reference, std::string("R2"));
    }

    void theWindowsOfTheirOwnComeBackWhereTheyWere() {
        // The schematic and the 3D picture in windows of their own when the program closes: so again at the next start.
        const auto keep = qScopeGuard([] { QSettings().remove(QStringLiteral("windows")); });
        QRect where;
        {
            MainWindow window;
            window.resize(1280, 800);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            window.findChild<QAction*>("cmd:Schematic in Its Own Window")->trigger();
            QWidget* sheet = window.findChild<SchematicView*>()->window();
            QVERIFY(sheet != &window);
            sheet->showNormal();
            sheet->setGeometry(120, 90, 700, 500);
            QTest::qWait(50);
            where = sheet->geometry();
            window.findChild<QAction*>("cmd:3D in Its Own Window")->trigger();
            QVERIFY(window.close());
        }
        QVERIFY(QSettings().value("windows/schematic/apart").toBool());
        QVERIFY(QSettings().value("windows/3d/apart").toBool());
        QVERIFY(!QSettings().value("windows/board/apart").toBool());
        MainWindow again;
        again.resize(1280, 800);
        again.show();
        QVERIFY(QTest::qWaitForWindowExposed(&again));
        again.restoreSeparateWindows();
        QWidget* sheet = again.findChild<SchematicView*>()->window();
        QVERIFY(sheet != &again && sheet->isVisible());
        QCOMPARE(sheet->size(), where.size());
        auto* solid = again.findChild<BoardView*>(QStringLiteral("view3dWindow"));
        QVERIFY(solid && solid->isVisible());
        QVERIFY(again.findChild<BoardView*>()->window() == &again || again.findChildren<BoardView*>().size() == 2);
    }

    void aBoardIsClonedFromGitPulledAndPushed() {
        // An address and a folder: the repository comes down, its files fill the project tree, the board in
        // it opens; a change is committed and pushed, and what another clone pushed comes with a pull.
        if (git::executable().isEmpty()) QSKIP("no git on this computer");
        qputenv("CTRLEDA_QUIET_GIT", "1");
        QSettings().remove(QStringLiteral("git/repositories"));
        QTemporaryDir place;
        const QString remote = place.filePath("remote.git"), first = place.filePath("first"), mine = place.filePath("work/board");
        const auto gitIn = [](const QString& folder, const QStringList& args) {
            const git::Result result = git::run(QStringList{"-c", "user.name=Test", "-c", "user.email=test@example.com"} + args, folder);
            if (!result.ok()) qWarning() << args << result.problem();
            return result.ok();
        };
        QVERIFY(gitIn(place.path(), {"init", "--bare", "-b", "main", remote}));
        QVERIFY(gitIn(place.path(), {"clone", remote, first}));
        Board board = sample();
        board.name = "from git";
        QDir().mkpath(first + "/hw");
        ctrleda::io::saveBoard(board, (first + "/hw/board.ctrlboard").toStdString());
        QFile readme(first + "/README.md");
        QVERIFY(readme.open(QIODevice::WriteOnly));
        readme.write("# board\n");
        readme.close();
        QVERIFY(gitIn(first, {"add", "--all"}));
        QVERIFY(gitIn(first, {"commit", "-m", "first"}));
        QVERIFY(gitIn(first, {"push", "-u", "origin", "main"}));

        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(window.cloneRepository(remote, mine));
        QCOMPARE(window.gitRoot(), QDir::cleanPath(QFileInfo(mine).canonicalFilePath()));
        QCOMPARE(window.session().board.name, std::string("from git"));   // the board in it is open
        // In the tree: the repository with its folder and files, and the list of repositories.
        auto* tree = window.findChild<QTreeWidget*>(QStringLiteral("sheetTree"));
        QStringList texts;
        for (QTreeWidgetItemIterator it(tree); *it; ++it) texts << (*it)->text(0);
        QVERIFY2(texts.contains("hw") && texts.contains("board.ctrlboard") && texts.contains("README.md"), qPrintable(texts.join(", ")));
        QVERIFY(std::any_of(texts.begin(), texts.end(), [](const QString& t) { return t.startsWith("Git: board (main)"); }));
        QVERIFY(texts.contains("Git Projects"));
        QCOMPARE(MainWindow::gitRepositories().size(), 1);
        QCOMPARE(MainWindow::gitRepositories().first().url, remote);

        // A change: marked in the tree, then committed and pushed.
        window.session().board.name = "changed here";
        QVERIFY(window.gitCommitAndPush("Renamed"));
        const git::Result log = git::run({"log", "--oneline", "main"}, remote);
        QVERIFY2(log.out.contains("Renamed") && log.out.contains("first"), qPrintable(log.out));
        // Another clone changes the board and pushes it: a pull brings it, and the open board is read again.
        QVERIFY(gitIn(first, {"pull"}));
        board.name = "from the other clone";
        ctrleda::io::saveBoard(board, (first + "/hw/board.ctrlboard").toStdString());
        QVERIFY(gitIn(first, {"commit", "-am", "other"}));
        QVERIFY(gitIn(first, {"push"}));
        QVERIFY(window.gitPull());
        QCOMPARE(window.session().board.name, std::string("from the other clone"));
        // A new file shows as new until it is pushed.
        QFile note(QFileInfo(mine).canonicalFilePath() + "/notes.txt");
        QVERIFY(note.open(QIODevice::WriteOnly));
        note.write("x");
        note.close();
        window.refreshGit();
        texts.clear();
        for (QTreeWidgetItemIterator it(tree); *it; ++it) texts << (*it)->text(0);
        QVERIFY2(texts.contains("notes.txt  A"), qPrintable(texts.join(", ")));
        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) window.grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + "/git-tree.png");
        // The history of the board, the board of an older commit against the open one, and branches.
        const QList<MainWindow::GitCommit> history = window.gitHistory(window.session().board.name.empty() ? QString() : QFileInfo(mine).canonicalFilePath() + "/hw/board.ctrlboard");
        QCOMPARE(history.size(), 3);
        QCOMPARE(history.first().subject, QStringLiteral("other"));
        Board older;
        QVERIFY(window.boardAt(history.last().hash, older));
        QCOMPARE(older.name, std::string("from git"));
        window.session().board.footprints[0].position.x += ctrleda::core::fromMm(2);
        const auto changes = MainWindow::boardChanges(older, window.session().board);
        QVERIFY(std::any_of(changes.begin(), changes.end(), [](const MainWindow::BoardChange& c) { return c.kind == MainWindow::BoardChange::Kind::Moved; }));
        window.session().board.footprints[0].position.x -= ctrleda::core::fromMm(2);
        QVERIFY(window.gitSwitch("feature", true));
        QVERIFY(window.gitBranches().contains("feature") && window.gitBranches().contains("main"));
        QVERIFY(window.gitSwitch("main", false));
        QSettings().remove(QStringLiteral("git/repositories"));
        qunsetenv("CTRLEDA_QUIET_GIT");
    }

    void theGridAndTheAlignmentAreInTheBarAtTheTop() {
        // The grid of the board is chosen from a list in the bar while working, the same as View > Grid; the
        // parts are lined up from icons in the bar, as in a drawing program.
        // The step chosen is kept in the settings: given back afterwards, the other tests draw on their grid.
        const QVariant kept = QSettings().value(QStringLiteral("board/grid"));
        const auto giveBack = qScopeGuard([kept] {
            if (kept.isValid()) QSettings().setValue(QStringLiteral("board/grid"), kept);
            else QSettings().remove(QStringLiteral("board/grid"));
        });
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* box = window.findChild<QComboBox*>(QStringLiteral("gridBox"));
        QVERIFY(box && box->isVisible());
        const int other = box->currentIndex() == 0 ? 1 : 0;
        box->setCurrentIndex(other);
        emit box->activated(other);
        QCOMPARE(static_cast<qlonglong>(window.boardView()->grid()), box->itemData(other).toLongLong());
        QAction* checked = nullptr;
        for (QAction* action : window.findChild<QMenu*>(QStringLiteral("gridMenu"))->actions()) {
            if (action->isChecked() && action->data().isValid()) checked = action;
        }
        QVERIFY(checked && checked->data().toLongLong() == box->itemData(other).toLongLong());
        auto* bar = window.findChild<QToolBar*>(QStringLiteral("mainBar"));
        for (const char* name : {"cmd:Align Left Edges", "cmd:Align Middles in a Column", "cmd:Align Right Edges", "cmd:Align Top Edges",
                                 "cmd:Align Middles in a Row", "cmd:Align Bottom Edges", "cmd:Distribute Evenly Left to Right", "cmd:Distribute Evenly Top to Bottom"}) {
            QAction* action = window.findChild<QAction*>(QLatin1String(name));
            QVERIFY2(action && bar->actions().contains(action) && !action->icon().isNull() && action->isVisible(), name);
        }
        window.showSchematic();
        QTest::qWait(50);
        QVERIFY(!window.findChild<QAction*>(QStringLiteral("cmd:Align Left Edges"))->isVisible());
        QTRY_VERIFY(!box->isVisible());
    }

    void timesOfZoomingAProject() {
        // Only for measuring: CTRLEDA_PICTURE_PROJECT names a KiCad project (.kicad_pro, .pro or its board). The
        // wheel is turned over the board and over the sheets; how long a picture takes and until it is sharp.
        if (!qEnvironmentVariableIsSet("CTRLEDA_PICTURE_PROJECT")) QSKIP("only for measuring");
        qputenv("CTRLEDA_SMOOTH_ZOOM", "1");
        const auto off = qScopeGuard([] { qunsetenv("CTRLEDA_SMOOTH_ZOOM"); });
        ctrleda::mcp::Session session;
        session.board = ctrleda::io::importKicadProject(qEnvironmentVariable("CTRLEDA_PICTURE_PROJECT").toStdString());
        const auto measure = [](auto& view, const char* what) {
            view.resize(1900, 1000);
            view.show();
            QVERIFY(QTest::qWaitForWindowExposed(&view));
            QElapsedTimer clock;
            clock.start();
            view.fit();
            view.grab();
            qInfo() << what << "first picture" << clock.elapsed() << "ms";
            for (const int direction : {1, -1}) {
                double worst = 0, sum = 0, sharpest = 0, sharp = 0;
                int pictures = 0;
                QStringList each;
                for (int notch = 0; notch < 10; ++notch) {
                    QWheelEvent wheel(QPointF(900, 480), view.mapToGlobal(QPointF(900, 480)), QPoint(), QPoint(0, 120 * direction), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                    QApplication::sendEvent(&view, &wheel);
                    for (int i = 0; i < 6; ++i) {
                        clock.restart();
                        view.repaint();
                        const double took = clock.nsecsElapsed() / 1e6;
                        worst = std::max(worst, took), sum += took, ++pictures;
                        QTest::qWait(12);
                    }
                    clock.restart();
                    for (int i = 0; i < 1000 && !view.isSharp(); ++i) QTest::qWait(5);
                    const double took = clock.nsecsElapsed() / 1e6;
                    each << QString::number(took, 'f', 0);
                    sharpest = std::max(sharpest, took), sharp += took;
                }
                qInfo() << what << (direction > 0 ? "in: " : "out:") << "a picture" << sum / pictures << "ms, at most" << worst << "; sharp after" << sharp / 10 << "ms, at most" << sharpest << each.join(' ');
            }
            // The picture of the other threads against one drawn straight away, at three sizes.
            for (int size = 0; size < 3; ++size) {
                QTest::qWait(400);
                for (int i = 0; i < 400 && !view.isSharp(); ++i) QTest::qWait(10);
                const QImage later = view.grab().toImage();
                qputenv("CTRLEDA_NO_PAINT_CACHE", "1");
                const QImage straight = view.grab().toImage();
                qunsetenv("CTRLEDA_NO_PAINT_CACHE");
                int differ = 0, much = 0;
                for (int y = 0; y < later.height(); ++y) {
                    for (int x = 0; x < later.width(); ++x) {
                        const QRgb p = later.pixel(x, y), q = straight.pixel(x, y);
                        const int by = std::max({std::abs(qRed(p) - qRed(q)), std::abs(qGreen(p) - qGreen(q)), std::abs(qBlue(p) - qBlue(q))});
                        differ += by > 0, much += by > 48;
                    }
                }
                qInfo() << what << "points that differ from a picture drawn straight away" << differ << "much" << much << "of" << later.width() * later.height();
                if (qEnvironmentVariableIsSet("CTRLEDA_PICTURES")) {
                    const QString name = qEnvironmentVariable("CTRLEDA_PICTURES") + "/zoom-" + what + QString::number(size);
                    later.save(name + "-later.png");
                    straight.save(name + "-straight.png");
                }
                QWheelEvent wheel(QPointF(900, 480), view.mapToGlobal(QPointF(900, 480)), QPoint(), QPoint(0, 480), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                QApplication::sendEvent(&view, &wheel);
            }
        };
        BoardView board(session);
        measure(board, "board");
        SchematicView sheet(session);
        measure(sheet, "schematic");
    }

    void picturesOfTracksDrawnOnABoard() {
        // Only for looking at: CTRLEDA_PICTURE_BOARD names a KiCad board. Its tracks are taken off net by net
        // and the first connection of each drawn again with the mouse, in many small moves, as a hand does.
        if (!qEnvironmentVariableIsSet("CTRLEDA_PICTURE_BOARD") || !qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) QSKIP("only for pictures");
        ctrleda::mcp::Session session;
        QFile file(qEnvironmentVariable("CTRLEDA_PICTURE_BOARD"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        ctrleda::io::importKicadBoard(file.readAll().toStdString(), session.board);
        const Board whole = session.board;
        BoardView view(session);
        view.resize(1400, 900);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.setFocus();
        int drawn = 0, done = 0, askew = 0, moves = 0, shown = 0;
        double worst = 0, sum = 0;
        for (int net = 1; net < static_cast<int>(whole.nets.size()) && drawn < 60; ++net) {
            session.board = whole;
            std::erase_if(session.board.tracks, [&](const Track& t) { return t.net == net; });
            std::erase_if(session.board.vias, [&](const Via& v) { return v.net == net; });
            std::vector<Point> pads;
            for (const Footprint& part : session.board.footprints) {
                for (const Pad& pad : part.pads) {
                    const int layer = padLayer(session.board, part, pad);
                    if (pad.net == net && layer <= 0) pads.push_back(padPosition(part, pad));
                }
            }
            if (pads.size() < 2 || pads.size() > 6) continue;
            const Point a = pads[0], b = pads[1];
            const double span = std::hypot(toMm(b.x - a.x), toMm(b.y - a.y));
            if (span < 1 || span > 20) continue;
            ++drawn;
            view.boardChanged();
            view.setTool(BoardView::Tool::Route);
            view.zoomTo({(a.x + b.x) / 2, (a.y + b.y) / 2});
            const auto to = [&](double k, double off) {
                return view.toScreen(Point{a.x + static_cast<Coord>((b.x - a.x) * k - (b.y - a.y) * off), a.y + static_cast<Coord>((b.y - a.y) * k + (b.x - a.x) * off)}).toPoint();
            };
            view.setActiveLayer(0);
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, to(0, 0));
            if (!view.isRouting()) continue;
            for (int step = 1; step <= 25; ++step) {
                const double k = step / 25.0;
                QElapsedTimer clock;
                clock.start();
                QMouseEvent move(QEvent::MouseMove, QPointF(to(k, 0.15 * std::sin(k * 3.14159))), view.mapToGlobal(QPointF(to(k, 0))), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(&view, &move);
                const double took = clock.nsecsElapsed() / 1e6;
                worst = std::max(worst, took), sum += took, ++moves;
                const std::vector<Point> way = view.routeShown();
                for (std::size_t i = 1; i < way.size(); ++i) askew += !ctrleda::route::alongEight(way[i - 1], way[i]);
                if (shown < 12 && step == 25 && way.size() > 2) picture(&view, qPrintable(QStringLiteral("hand-%1.png").arg(shown++)));
            }
            const std::size_t before = session.board.tracks.size();
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, to(1, 0));
            done += !view.isRouting() && session.board.tracks.size() != before;
            view.setTool(BoardView::Tool::Select);
        }
        qInfo() << drawn << "connections drawn," << done << "finished on their pad," << askew << "pieces askew; a move takes" << sum / std::max(1, moves) << "ms, at most" << worst;
    }

    void picturesOfADownloadedProject() {
        // Only for looking at: CTRLEDA_PICTURE_REPO names a git repository, CTRLEDA_PICTURE_FILES the endings
        // of its files (a;b;c) that are opened on tabs, each with a picture.
        if (!qEnvironmentVariableIsSet("CTRLEDA_PICTURE_REPO") || !qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) QSKIP("only for pictures");
        QTemporaryDir place;
        const auto keep = qScopeGuard([] {
            for (const char* key : {"git/repositories", "git/folder", "files/recent"}) QSettings().remove(QString::fromLatin1(key));
        });
        TableTranslator language;
        if (qEnvironmentVariableIsSet("CTRLEDA_PICTURE_LANGUAGE") && language.loadLanguage(qEnvironmentVariable("CTRLEDA_PICTURE_LANGUAGE"))) QApplication::installTranslator(&language);
        const auto untranslate = qScopeGuard([&language] { QApplication::removeTranslator(&language); });
        MainWindow::setProjectsFolder(place.filePath("projects"));
        MainWindow window;
        window.resize(1400, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.showWelcome();
        auto* page = window.findChild<QWidget*>(QStringLiteral("welcome"));
        auto* tabs = window.findChild<QTabWidget*>();
        page->findChild<QLineEdit*>(QStringLiteral("welcomeAddress"))->setText(qEnvironmentVariable("CTRLEDA_PICTURE_REPO"));
        QElapsedTimer clock;
        clock.start();
        page->findChild<QPushButton*>(QStringLiteral("welcomeDownload"))->click();
        qInfo() << "downloaded, converted and opened in" << clock.elapsed() << "ms:" << QString::fromStdString(window.session().board.name);
        QTest::qWait(500);
        picture(&window, "project-board.png");
        if (auto* view = window.findChild<BoardView*>()) {
            const auto& parts = window.session().board.footprints;
            qInfo() << "3D models:" << std::count_if(parts.begin(), parts.end(), [](const auto& part) { return part.model != nullptr; }) << "of" << parts.size();
            view->set3d(true);
            QTest::qWait(4000);
            picture(&window, "project-3d.png");
            view->set3d(false);
        }
        auto* tree = window.findChild<QTreeWidget*>(QStringLiteral("sheetTree"));
        const QStringList files = qEnvironmentVariable("CTRLEDA_PICTURE_FILES").split(QLatin1Char(';'), Qt::SkipEmptyParts);
        for (int i = 0; i < files.size(); ++i) {
            QTreeWidgetItem* found = nullptr;
            for (QTreeWidgetItemIterator it(tree); *it && !found; ++it) {
                if ((*it)->data(0, Qt::UserRole).toString().endsWith(files[i])) found = *it;
            }
            if (!found) {
                qWarning() << "not in the tree:" << files[i];
                continue;
            }
            clock.restart();
            emit tree->itemDoubleClicked(found, 0);
            const auto took = clock.elapsed();
            QTest::qWait(1500);
            const auto* document = qobject_cast<DocumentPage*>(tabs->currentWidget());
            qInfo() << files[i] << took << "ms" << (document ? document->problem() : QStringLiteral("board"));
            picture(&window, qPrintable(QStringLiteral("project-%1.png").arg(i)));
        }
        window.showWelcome();
        QTest::qWait(200);
        picture(&window, "project-start.png");
    }

    void picturesOfTheBarAndTheRouterAtWork() {
        // Only for looking at: the bar at the top over a board, and the router half way.
        if (!qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) QSKIP("pictures only");
        MainWindow window;
        window.resize(1400, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(window.openFile(QStringLiteral(CTRLEDA_EXAMPLES "/drony/openesc-20x20.ctrlboard")));
        QTest::qWait(500);
        picture(&window, "board-bar.png");
        if (auto* bar = window.findChild<QToolBar*>(QStringLiteral("mainBar"))) picture(bar, "board-bar-top.png");
        window.session().board.tracks.clear();
        window.session().board.vias.clear();
        window.session().notify();
        QElapsedTimer clock;
        clock.start();
        bool taken = false;
        QTimer watch;
        QObject::connect(&watch, &QTimer::timeout, &window, [&] {
            auto* dialog = window.findChild<QProgressDialog*>(QStringLiteral("autorouteProgress"));
            if (!dialog || !dialog->isVisible()) return;
            if (!taken && clock.elapsed() > 7000 && window.session().board.tracks.size() > 10) {
                taken = true;
                picture(&window, "autoroute-live.png");
                picture(dialog, "autoroute-dialog.png");
            }
            if (taken && !dialog->wasCanceled()) dialog->cancel();
            if (clock.elapsed() > 40000 && !dialog->wasCanceled()) dialog->cancel();
        });
        watch.start(50);
        window.findChild<QAction*>(QStringLiteral("cmd:Autoroute"))->trigger();
        QVERIFY(taken);
    }

    void picturesOfEveryExample() {
        // Only for looking at: every example opened, its board and its schematic, in the window.
        if (!qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) QSKIP("pictures only");
        QDirIterator files(QStringLiteral(CTRLEDA_EXAMPLES), {QStringLiteral("*.ctrlboard")}, QDir::Files, QDirIterator::Subdirectories);
        QStringList paths;
        while (files.hasNext()) paths << files.next();
        paths.sort();
        for (const QString& path : paths) {
            MainWindow window;
            window.resize(1400, 850);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            QElapsedTimer clock;
            clock.start();
            QVERIFY2(window.openFile(path), qPrintable(path));
            const qint64 opened = clock.elapsed();
            QTest::qWait(400);
            const QString name = QFileInfo(path).completeBaseName();
            picture(&window, qPrintable(QStringLiteral("example-%1-board.png").arg(name)));
            clock.restart();
            window.showSchematic();
            QTest::qWait(400);
            const qint64 schematic = clock.elapsed();
            picture(&window, qPrintable(QStringLiteral("example-%1-schematic.png").arg(name)));
            qInfo() << name << "opened in" << opened << "ms, schematic shown in" << schematic << "ms";
        }
    }

    void theChangesOfABoardAreListedByPart() {
        Board before = sample();
        Board now = before;
        now.footprints[0].position.x += ctrleda::core::fromMm(1);
        now.footprints[0].value = "47k";
        now.footprints.pop_back();
        ctrleda::core::Footprint added = before.footprints[0];
        added.reference = "R99";
        now.footprints.push_back(added);
        now.vias.clear();
        const auto changes = MainWindow::boardChanges(before, now);
        const auto has = [&](MainWindow::BoardChange::Kind kind, const QString& reference) {
            return std::any_of(changes.begin(), changes.end(), [&](const MainWindow::BoardChange& c) { return c.kind == kind && c.reference == reference; });
        };
        QVERIFY(has(MainWindow::BoardChange::Kind::Moved, QString::fromStdString(before.footprints[0].reference)));
        QVERIFY(has(MainWindow::BoardChange::Kind::Changed, QString::fromStdString(before.footprints[0].reference)));
        QVERIFY(has(MainWindow::BoardChange::Kind::Removed, QString::fromStdString(before.footprints.back().reference)));
        QVERIFY(has(MainWindow::BoardChange::Kind::Added, QStringLiteral("R99")));
        QCOMPARE(before.vias.empty(), !has(MainWindow::BoardChange::Kind::Other, QString()));
        QVERIFY(MainWindow::boardChanges(before, before).empty());
    }

    void theSchematicIsDrawnOnceForAViewAndAnewByAnotherThreadWhenItRests() {
        // The sheet is painted for a view once: moving the mouse only shows that picture again. Zooming
        // stretches it; once the wheel rests it is drawn anew by another thread, the same as drawn straight away.
        qputenv("CTRLEDA_SMOOTH_ZOOM", "1");
        ctrleda::mcp::Session session;
        session.board = sample();
        SchematicView view(session);
        view.resize(700, 500);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTest::qWait(50);
        for (int notch = 0; notch < 3; ++notch) {
            QWheelEvent wheel(QPointF(300, 200), view.mapToGlobal(QPointF(300, 200)), {}, {0, 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(&view, &wheel);
            QTest::qWait(20);
        }
        QTest::qWait(1500);
        const QImage later = view.grab().toImage();
        qunsetenv("CTRLEDA_SMOOTH_ZOOM");
        qputenv("CTRLEDA_NO_PAINT_CACHE", "1");
        const QImage straight = view.grab().toImage();
        qunsetenv("CTRLEDA_NO_PAINT_CACHE");
        QCOMPARE(later.size(), straight.size());
        int differ = 0;
        for (int y = 0; y < later.height(); ++y)
            for (int x = 0; x < later.width(); ++x) {
                const QColor a = later.pixelColor(x, y), b = straight.pixelColor(x, y);
                if (std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue()) > 60) ++differ;
            }
        QVERIFY2(differ < later.width() * later.height() / 100, qPrintable(QString::number(differ)));
        QVERIFY(later != QImage(later.size(), later.format()));
    }

    void aBoardDroppedOnTheWindowIsOpened() {
        // As KiCad: a file dragged from the file manager onto the window is opened.
        Board saved;
        saved.name = "dropped";
        saved.setRectangularOutline(fromMm(30), fromMm(20));
        const QString path = QDir::temp().filePath(QStringLiteral("ctrleda-drop-test.ctrlboard"));
        ctrleda::io::saveBoard(saved, path.toStdString());
        MainWindow window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QMimeData data;
        data.setUrls({QUrl::fromLocalFile(path)});
        QDragEnterEvent enter(QPoint(50, 50), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&window, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(QPointF(50, 50), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&window, &drop);
        QCOMPARE(window.session().board.name, std::string("dropped"));
        // Anything else is not taken.
        QMimeData other;
        other.setUrls({QUrl::fromLocalFile(QDir::temp().filePath(QStringLiteral("notes.txt")))});
        QDragEnterEvent refused(QPoint(50, 50), Qt::CopyAction, &other, Qt::LeftButton, Qt::NoModifier);
        refused.setAccepted(false);
        QApplication::sendEvent(&window, &refused);
        QVERIFY(!refused.isAccepted());
        QFile::remove(path);
    }

    // What the checks find is told in the language of the window: every sentence of the checks is known to it.
    void whatTheChecksFindIsToldInTheLanguage() {
        QStringList unknown;
        int seen = 0;
        const auto look = [&](const std::string& message) {
            ++seen;
            if (!findings::known(message)) unknown << QString::fromStdString(message);
        };
        for (const char* file : {CTRLEDA_EXAMPLES "/ctrl32-eval/ctrl32-eval-s3.ctrlboard", CTRLEDA_EXAMPLES "/drony/openesc-20x20.ctrlboard"}) {
            Board board = ctrleda::io::loadBoard(QString::fromUtf8(file).toStdString());
            for (const SchProblem& problem : findSchematicNets(board.schematic).problems) look(problem.message);
            for (const SchProblem& problem : offGridPins(board.schematic)) look(problem.message);
            // Rules nothing can keep: the checks have much to say.
            auto& rules = board.rules;
            rules.minTrackWidth = fromMm(3);
            rules.minViaDrill = fromMm(3);
            rules.minHole = fromMm(5);
            rules.holeToHole = fromMm(2);
            rules.minAnnularRing = fromMm(2);
            rules.edgeClearance = fromMm(5);
            rules.holeClearance = fromMm(5);
            rules.clearance = fromMm(0.3);
            for (const ctrleda::drc::Violation& violation : ctrleda::drc::check(board).violations) look(violation.message);
        }
        unknown.removeDuplicates();
        QVERIFY2(unknown.isEmpty(), qPrintable(unknown.mid(0, 20).join(QLatin1Char('\n'))));
        QVERIFY(seen > 20);
        // The names and the measures come to their places, also those of a thing within the sentence.
        TableTranslator slovak;
        QVERIFY(slovak.loadLanguage(QStringLiteral("sk")));
        qApp->installTranslator(&slovak);
        const QString apart = findings::inLanguage("pad R1.2 (GND) and track 5 (+5V) are 0.100 mm apart, rule is 0.200 mm");
        const QString missing = findings::inLanguage("R1 has no footprint");
        qApp->removeTranslator(&slovak);
        QCOMPARE(apart, QStringLiteral("plôška R1.2 (GND) a spoj 5 (+5V) sú od seba 0.100 mm, pravidlo je 0.200 mm"));
        QCOMPARE(missing, QStringLiteral("R1 nemá puzdro"));
        QCOMPARE(findings::inLanguage("something of another kind"), QStringLiteral("something of another kind"));
    }

    // What is drawn follows the mouse, and the button of the tool is lit instead of the arrow.
    void theShapeBeingDrawnFollowsTheMouseAndItsToolIsLit() {
        MainWindow window;
        window.session().board = sample();
        window.session().notify();
        window.resize(1300, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        BoardView* view = window.findChild<BoardView*>();
        const auto command = [&](const char* name) { return window.findChild<QAction*>(QStringLiteral("cmd:") + QString::fromUtf8(name)); };
        const auto lit = [&](QAction* action) {
            for (QToolButton* button : window.findChildren<QToolButton*>()) {
                if (button->defaultAction() == action && button->property("atWork").toBool()) return true;
            }
            return false;
        };
        QVERIFY(command("Select")->isChecked());
        command("Draw a Rectangle")->trigger();
        QVERIFY(!command("Select")->isChecked());
        QVERIFY(lit(command("Draw a Rectangle")) && !lit(command("Draw a Line")));
        const QPoint from = view->rect().center() - QPoint(100, 80);
        QTest::mouseMove(view, from);
        QTest::mouseClick(view, Qt::LeftButton, {}, from);
        const QImage before = view->grab().toImage();
        // Only what the move itself asks for is painted: a grab() would paint anyway.
        struct Paints : QObject {
            int count = 0;
            bool eventFilter(QObject*, QEvent* event) override {
                if (event->type() == QEvent::Paint) ++count;
                return false;
            }
        } paints;
        QTest::qWait(100);
        view->installEventFilter(&paints);
        QTest::mouseMove(view, from + QPoint(90, 60));
        QTRY_VERIFY(paints.count > 0);
        view->removeEventFilter(&paints);
        QVERIFY(view->grab().toImage() != before);
        QTest::keyClick(view, Qt::Key_Escape);
        QTest::keyClick(view, Qt::Key_Escape);
        QVERIFY(command("Select")->isChecked());
        QVERIFY(!lit(command("Draw a Rectangle")));
        // The same on the schematic.
        SchematicView* sheet = window.findChild<SchematicView*>();
        window.findChild<QTabWidget*>()->setCurrentWidget(sheet->parentWidget());
        QTRY_VERIFY(sheet->isVisible());
        sheet->setTool(SchematicView::Tool::Rect);
        QVERIFY(!command("Select")->isChecked());
        const QPoint corner = sheet->rect().center() - QPoint(100, 80);
        QTest::mouseMove(sheet, corner);
        QTest::mouseClick(sheet, Qt::LeftButton, {}, corner);
        sheet->grab();
        QTest::qWait(100);
        paints.count = 0;
        sheet->installEventFilter(&paints);
        QTest::mouseMove(sheet, corner + QPoint(90, 60));
        QTRY_VERIFY(paints.count > 0);
        sheet->removeEventFilter(&paints);
        sheet->setTool(SchematicView::Tool::Select);
        QVERIFY(command("Select")->isChecked());
    }

    // A footprint is found by typing, comes with a free reference and hangs on the cursor until it is put down.
    void aFootprintIsChosenByTypingAndPutDownWithAClick() {
        MainWindow window;
        window.session().board.setRectangularOutline(fromMm(60), fromMm(40));
        Footprint there = basicFootprints().at("R_0603");
        there.reference = "R1";
        there.position = {fromMm(5), fromMm(5)};
        window.session().board.footprints = {there};
        window.session().notify();
        window.resize(1300, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QString offered;
        bool pictured = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>(QStringLiteral("placeFootprint"));
            if (!dialog) return;
            QTest::keyClicks(dialog->findChildren<QLineEdit*>().front(), QStringLiteral("r_0805"));
            offered = dialog->findChild<QLineEdit*>(QStringLiteral("reference"))->text();
            pictured = dialog->findChild<PartPreview*>()->hasFootprint();
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        window.findChild<QAction*>(QStringLiteral("cmd:Place Part..."))->trigger();
        QCOMPARE(offered, QStringLiteral("R2"));
        QVERIFY(pictured);
        const Board& board = window.session().board;
        QCOMPARE(board.footprints.size(), std::size_t(2));
        QCOMPARE(board.footprints[1].name, std::string("R_0805"));
        BoardView* view = window.findChild<BoardView*>();
        const QPoint at = view->rect().center() + QPoint(120, 60);
        QTest::mouseMove(view, at);
        const Point hanging = board.footprints[1].position;
        QTest::mouseClick(view, Qt::LeftButton, {}, at);
        QTest::mouseMove(view, view->rect().center());
        QCOMPARE(board.footprints[1].position.x, hanging.x);
        QVERIFY(hanging.x != fromMm(30) || hanging.y != fromMm(20));
    }

    // The pour of the button lies where its net has copper; one that stays empty says why.
    void aPourLiesWhereItsNetIsOrSaysWhyItIsEmpty() {
        for (const bool wired : {true, false}) {
            MainWindow window;
            Board& board = window.session().board;
            board = Board{};
            board.setRectangularOutline(fromMm(30), fromMm(20));
            Footprint part = basicFootprints().at("R_0603");
            part.reference = "R1";
            part.position = {fromMm(15), fromMm(10)};
            const int ground = board.addNet("GND");
            if (wired) part.pads[0].net = ground;
            board.footprints.push_back(part);
            window.session().notify();
            QTimer::singleShot(0, &window, [] {
                if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->accept();
            });
            window.findChild<QAction*>(QStringLiteral("cmd:Add Copper Pour..."))->trigger();
            QCOMPARE(board.zones.size(), std::size_t(1));
            QCOMPARE(board.zones[0].layer, wired ? 0 : 1);
            QCOMPARE(board.zones[0].fill.empty(), !wired);
            QCOMPARE(window.findChild<QMessageBox*>(QStringLiteral("emptyPour")) == nullptr, wired);
        }
    }

    // A long text under the board is as high as its letters: the board is not made small for it. And a part that is
    // selected has its fields at the top of the panel, in place of the state of the board.
    void aLongTextDoesNotShrinkTheBoardAndASelectedPartComesFirst() {
        MainWindow window;
        window.session().board = sample();
        window.session().notify();
        window.resize(1300, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        BoardView* view = window.findChild<BoardView*>();
        view->fit();
        const double before = view->toScreen({fromMm(10), 0}).x() - view->toScreen({0, 0}).x();
        FootprintGraphic note;
        note.kind = FootprintGraphic::Kind::Text;
        note.layer = DrawLayer::Comments;
        note.text = std::string(24, 'x');
        note.size = fromMm(1);
        const Point corner = window.session().board.outline.front();
        note.a = {corner.x + fromMm(12), corner.y - fromMm(1)};
        window.session().board.drawings.push_back(note);
        window.session().notify();
        view->fit();
        const double after = view->toScreen({fromMm(10), 0}).x() - view->toScreen({0, 0}).x();
        QVERIFY2(after > before * 0.85, qPrintable(QStringLiteral("%1 -> %2").arg(before).arg(after)));
        QWidget* state = window.findChild<QWidget*>(QStringLiteral("boardStatus"));
        view->select({});
        QVERIFY(!state->isHidden());
        view->select({BoardView::Selection::Kind::Footprint, 0});
        QVERIFY(state->isHidden());
        view->select({});
        QVERIFY(!state->isHidden());
    }

    // The text stands where it was clicked, the words are ready to be typed; a dimension says what it measures.
    void aTextGoesWhereItIsClickedAndADimensionSaysWhatItMeasures() {
        MainWindow window;
        window.session().board = sample();
        window.session().notify();
        window.resize(1300, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        BoardView* view = window.findChild<BoardView*>();
        view->setGrid(fromMm(1));
        window.findChild<QAction*>(QStringLiteral("cmd:Add Text or Drawing..."))->trigger();
        QCOMPARE(view->tool(), BoardView::Tool::Draw);
        bool ready = false;
        QTimer::singleShot(200, &window, [&] {
            auto* dialog = window.findChild<QDialog*>(QStringLiteral("boardDrawing"));
            if (!dialog) return;
            ready = dialog->focusWidget() == dialog->findChild<QLineEdit*>(QStringLiteral("text"));
            dialog->findChild<QLineEdit*>(QStringLiteral("text"))->setText(QStringLiteral("V1"));
            dialog->accept();
        });
        QTest::mouseClick(view, Qt::LeftButton, {}, view->toScreen({fromMm(8), fromMm(4)}).toPoint());
        QVERIFY(ready);
        QCOMPARE(window.session().board.drawings.size(), std::size_t(1));
        QCOMPARE(window.session().board.drawings[0].a, (Point{fromMm(8), fromMm(4)}));
        QCOMPARE(view->tool(), BoardView::Tool::Select);
        view->setDrawing(BoardView::DrawKind::Dimension, DrawLayer::Comments, false);
        view->setTool(BoardView::Tool::Draw);
        view->drawTo({fromMm(2), fromMm(2)});
        view->drawTo({fromMm(14), fromMm(2)});
        QTest::mouseMove(view, view->toScreen({fromMm(9), fromMm(9)}).toPoint());
        QVERIFY2(view->drawMeasure().startsWith(QStringLiteral("12 mm")), qPrintable(view->drawMeasure()));
    }

    // The letters on the screen are those that are made: they begin at their place, are squeezed, and are mirrored on the back.
    void aTextOnTheBoardIsShownAsItIsMade() {
        ctrleda::mcp::Session session;
        session.board.setRectangularOutline(fromMm(60), fromMm(40));
        FootprintGraphic text;
        text.kind = FootprintGraphic::Kind::Text;
        text.layer = DrawLayer::Silkscreen;
        text.text = "LLLL";
        text.size = fromMm(5);
        text.width = fromMm(0.6);
        text.a = {fromMm(30), fromMm(20)};
        BoardView view(session);
        view.resize(900, 600);
        view.setGridVisible(false);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        // Where the letters are in the picture, in millimetres of the board, against where their strokes are.
        const auto seen = [&](const FootprintGraphic& shown) {
            session.board.drawings = {shown};
            view.boardChanged();
            view.fit();
            const QImage with = view.grab().toImage();
            session.board.drawings.clear();
            view.boardChanged();
            const QImage without = view.grab().toImage();
            QRect room;
            for (int y = 0; y < with.height(); ++y) {
                for (int x = 0; x < with.width(); ++x) {
                    if (with.pixel(x, y) != without.pixel(x, y)) room |= QRect(x, y, 1, 1);
                }
            }
            PlacedGraphic placed;
            placed.graphic = &shown;
            placed.back = shown.back;
            placed.points = {shown.a};
            placed.rotation = shown.rotation;
            placed.text = shown.text;
            QRectF made;
            const double edge = toMm(textPenWidth(shown)) / 2;
            for (const auto& [from, to] : placedTextStrokes(placed)) {
                const QRectF one = QRectF(view.toScreen(from), view.toScreen(to)).normalized();
                const double px = edge * (view.toScreen({fromMm(1), 0}).x() - view.toScreen({0, 0}).x());
                const QRectF box = one.adjusted(-px, -px, px, px);
                made = made.isNull() ? box : made.united(box);
            }
            const double off = std::max({std::abs(room.left() - made.left()), std::abs(room.right() + 1 - made.right()),
                                         std::abs(room.top() - made.top()), std::abs(room.bottom() + 1 - made.bottom())});
            return off;
        };
        QVERIFY(seen(text) < 2.5);
        text.align = -1;
        QVERIFY(seen(text) < 2.5);
        text.stretch = 0.6;
        text.valign = 1;
        QVERIFY(seen(text) < 2.5);
        text.back = true;
        text.rotation = 30;
        QVERIFY(seen(text) < 2.5);
    }

    // R on a wired part: its connections stay as they were, whichever way it is turned; one step of undo brings all back.
    void aWiredPartIsTurnedWithoutJoiningItsWires() {
        ctrleda::mcp::Session session;
        Schematic& sheet = session.board.schematic;
        SchSymbol part = makeSchSymbol(sheet, builtinSymbols().at("R"));
        part.position = {fromMm(50.8), fromMm(50.8)};
        sheet.symbols.push_back(part);
        const Point up = pinPosition(part, part.symbol.pins[0]), down = pinPosition(part, part.symbol.pins[1]);
        sheet.wires = {{up, {up.x, up.y + fromMm(12.7)}}, {down, {down.x, down.y - fromMm(12.7)}}};
        SchematicView view(session);
        view.resize(800, 600);
        const std::vector<SchWire> wires = sheet.wires;
        view.select({SchematicView::Selection::Kind::Symbol, 0});
        for (int turn = 0; turn < 4; ++turn) {
            view.rotateSelected();
            for (const SchNet& net : findSchematicNets(session.board.schematic).nets) QVERIFY(net.pins.size() < 2);
            for (const SymbolPin& pin : session.board.schematic.symbols[0].symbol.pins) {
                const Point at = pinPosition(session.board.schematic.symbols[0], pin);
                QVERIFY(std::any_of(session.board.schematic.wires.begin(), session.board.schematic.wires.end(), [&](const SchWire& w) { return w.a == at || w.b == at; }));
            }
        }
        for (int turn = 0; turn < 4; ++turn) session.undo();
        QVERIFY(session.board.schematic.wires == wires);
    }

    // What cannot be read is told in the language of the window, with the name of the file.
    void whyAFileCannotBeReadIsToldInTheLanguage() {
        QStringList said;
        const auto reading = [&](const std::function<void()>& read) {
            try {
                read();
                said << QStringLiteral("read");
            } catch (const std::exception& error) {
                said << (findings::known(error.what()) ? QString() : QString::fromUtf8(error.what()));
            }
        };
        reading([] { (void)ctrleda::io::readBoard("{}"); });
        reading([] { (void)ctrleda::io::readBoard("[1"); });
        reading([] { (void)ctrleda::io::loadBoard("/nowhere/at/all.ctrlboard"); });
        reading([] { (void)ctrleda::io::importKicadFootprint("(module"); });
        reading([] { (void)ctrleda::io::importKicadFootprint("(kicad_pcb)"); });
        reading([] { (void)ctrleda::io::readKicadNetlist("(other)"); });
        QCOMPARE(said.join(QStringLiteral("|")), QStringLiteral("|||||"));
        TableTranslator slovak;
        QVERIFY(slovak.loadLanguage(QStringLiteral("sk")));
        qApp->installTranslator(&slovak);
        const QString told = findings::inLanguage("Cannot open /home/a b/x.ctrlboard");
        qApp->removeTranslator(&slovak);
        QCOMPARE(told, QStringLiteral("Súbor sa nedá otvoriť: /home/a b/x.ctrlboard"));
    }

    // A part without a footprint does not come to the board: the window says so before, and gives plain parts the usual one.
    void partsWithoutAFootprintAreToldBeforeTheBoardIsUpdated() {
        MainWindow window;
        Schematic& sheet = window.session().board.schematic;
        SymbolDef r = builtinSymbols().at("R");
        r.footprint.clear();
        sheet.symbols.push_back(makeSchSymbol(sheet, r));
        SymbolDef chip = r;
        chip.name = "Chip";
        chip.prefix = "U";
        sheet.symbols.push_back(makeSchSymbol(sheet, chip));
        const std::size_t before = window.session().board.footprints.size();
        const auto answer = [&](int which) {
            QString said;
            QTimer::singleShot(0, &window, [&said, which] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                said = box->text();
                for (QAbstractButton* button : box->buttons()) {
                    const QMessageBox::ButtonRole role = box->buttonRole(button);
                    if ((which == 0 && role == QMessageBox::RejectRole) || (which == 1 && role == QMessageBox::AcceptRole)) {
                        button->click();
                        return;
                    }
                }
            });
            window.findChild<QAction*>(QStringLiteral("cmd:Update from Schematic"))->trigger();
            return said;
        };
        QVERIFY(answer(0).contains(QStringLiteral("R1, U1")));
        QCOMPARE(window.session().board.footprints.size(), before);
        answer(1);
        QCOMPARE(window.session().board.footprints.size(), before + 1);
        QCOMPARE(window.session().board.footprints.back().name, std::string("R_0603"));
        QCOMPARE(window.session().board.schematic.symbols[0].footprint, std::string("R_0603"));
        QVERIFY(window.session().board.schematic.symbols[1].footprint.empty());
    }

    // Schematic > Line Widths: seen at once, kept by OK, put back by Cancel; and one wire of its own.
    void theLinesOfTheSchematicAreAsWideAsWanted() {
        const Settings kept = Settings::load();
        const ctrleda::io::DrawingStyle before = Appearance::style();
        const auto back = qScopeGuard([&] {
            kept.save();
            Appearance::apply(QString::fromStdString(before.id), QString::fromStdString(before.font));
        });
        Appearance::apply(kept.drawingColours, kept.drawingFont, kept.drawingChanges);
        MainWindow window;
        window.resize(1200, 800);
        window.show();
        window.findChild<QAction*>("cmd:Go to the Schematic")->trigger();
        auto* view = window.findChild<SchematicView*>();
        view->sheet().wires = {{{0, 0}, {fromMm(25.4), 0}}, {{0, fromMm(12.7)}, {fromMm(25.4), fromMm(12.7)}}};
        window.session().notify();
        const auto within = [&](const std::function<void(QDialog&)>& work, bool keep) {
            QTimer::singleShot(0, &window, [&window, work, keep] {
                auto* dialog = window.findChild<QDialog*>("lineWidths");
                QVERIFY(dialog);
                work(*dialog);
                keep ? dialog->accept() : dialog->reject();
            });
            window.findChild<QAction*>("cmd:Line Widths...")->trigger();
        };
        const double usual = Appearance::style().wireWidth;
        within([&](QDialog& dialog) {
            dialog.findChild<QPushButton*>("thick")->click();
            QCOMPARE(Appearance::style().wireWidth, 0.4);
        }, false);
        QCOMPARE(Appearance::style().wireWidth, usual);
        within([&](QDialog& dialog) { dialog.findChild<QDoubleSpinBox*>("width:pinWidth")->setValue(0.35); dialog.findChild<QDoubleSpinBox*>("width:wireWidth")->setValue(0.5); }, true);
        QCOMPARE(Appearance::style().wireWidth, 0.5);
        QCOMPARE(Appearance::style().pinWidth, 0.35);
        QVERIFY(Settings::load().drawingChanges.contains("wireWidth"));
        within([&](QDialog& dialog) { dialog.findChild<QPushButton*>("usual")->click(); }, true);
        QCOMPARE(Appearance::style().wireWidth, usual);
        QCOMPARE(Appearance::style().pinWidth, 0.0);

        // Both wires picked: the width goes to both.
        view->selectAll();
        QTimer::singleShot(0, &window, [&window] {
            auto* dialog = window.findChild<QDialog*>("properties");
            QVERIFY(dialog);
            dialog->findChild<QDoubleSpinBox*>("width")->setValue(0.6);
            dialog->findChild<QLineEdit*>("colour")->setText("#cc0000");
            dialog->accept();
        });
        window.findChild<QAction*>("cmd:Properties...")->trigger();
        for (const auto& wire : view->sheet().wires) {
            QCOMPARE(wire.line.width, fromMm(0.6));
            QCOMPARE(wire.line.colour, std::string("#cc0000"));
        }
    }

    // No button of a window is narrower than its own text, whatever the language.
    void noButtonIsNarrowerThanItsText() {
        QDialog dialog;
        auto* row = new QHBoxLayout(&dialog);
        for (const char* text : {"OK", "A rather long text of a button", "Another long text of a button"}) row->addWidget(new QPushButton(QString::fromLatin1(text), &dialog));
        dialog.resize(120, 40);
        dialog.show();
        QApplication::processEvents();
        for (const auto* button : dialog.findChildren<QPushButton*>()) QVERIFY2(button->width() >= button->sizeHint().width(), qPrintable(button->text()));
    }

    void aProjectOfEasyEdaIsOpened() {
        QTemporaryDir place;
        // Two boards in one project of EasyEDA Pro: which one is asked.
        const auto board = [](const char* reference) {
            return std::string("[\"POLY\",\"o1\",0,\"\",11,10,[\"R\",0,1000,2000,1000,0,0],0]\n[\"COMPONENT\",\"k1\",0,1,500,500,0,{},0]\n") +
                   "[\"ATTR\",\"n1\",0,\"k1\",3,500,600,\"Designator\",\"" + reference + "\",0,1,\"default\",45,6,0,0,3,0,0,0,0,0]\n[\"ATTR\",\"n2\",0,\"k1\",3,null,null,\"Footprint\",\"fr\",0,0,\"default\",45,6,0,0,3,0,0,0,0,0]\n";
        };
        const std::string archive = ctrleda::io::zipArchive({
            {"project.json", "{\"footprints\":{\"fr\":{\"title\":\"PAD\"}},\"pcbs\":{\"b1\":\"First\",\"b2\":\"Second\"}}"},
            {"FOOTPRINT/fr.efoo", "[\"PAD\",\"e1\",0,\"\",1,\"1\",0,0,0,null,[\"RECT\",30,40,0],[],0,0,0,1,0,2,2,0,0,0]\n"},
            {"PCB/b1.epcb", board("R1")},
            {"PCB/b2.epcb", board("R2")}});
        const auto write = [&](const QString& name, const QByteArray& bytes) {
            QFile file(place.filePath(name));
            if (file.open(QIODevice::WriteOnly)) file.write(bytes);
            return place.filePath(name);
        };
        const QString project = write(QStringLiteral("two.epro"), QByteArray::fromStdString(archive));
        MainWindow window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const auto answer = [&](int row) {
            QTimer::singleShot(0, &window, [&window, row] {
                auto* ask = window.findChild<QInputDialog*>();
                QVERIFY(ask);
                QCOMPARE(ask->comboBoxItems(), (QStringList{QStringLiteral("First"), QStringLiteral("Second")}));
                ask->setTextValue(ask->comboBoxItems().at(row));
                ask->accept();
            });
        };
        // From the tree or the start page: a file of its own beside the project.
        answer(1);
        QVERIFY(window.openForeign(project));
        QVERIFY(QFileInfo::exists(place.filePath(QStringLiteral("two - Second.ctrlboard"))));
        QCOMPARE(window.session().board.footprints[0].reference, std::string("R2"));
        // Dropped on the window; and a JSON file that is something else is not taken.
        const auto drop = [&](const QString& path) {
            QMimeData data;
            data.setUrls({QUrl::fromLocalFile(path)});
            QDragEnterEvent enter(QPoint(50, 50), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
            enter.setAccepted(false);
            QApplication::sendEvent(&window, &enter);
            if (!enter.isAccepted()) return false;
            QDropEvent event(QPointF(50, 50), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&window, &event);
            return true;
        };
        QVERIFY(!drop(write(QStringLiteral("package.json"), "{\"name\": \"x\"}")));
        const QString standard = write(QStringLiteral("PCB_x.json"), "{\"head\":{\"docType\":\"3\",\"editorVersion\":\"6.5\",\"x\":\"0\",\"y\":\"0\"},\"shape\":[\"TRACK~1~10~~0 0 100 0 100 50 0 50 0 0~a~0\",\"VIA~50~25~2.4~A~0.6~v~0\"]}");
        QTimer::singleShot(0, &window, [&window] {
            if (auto* box = window.findChild<QMessageBox*>()) box->accept();
        });
        QVERIFY(drop(standard));
        QCOMPARE(window.session().board.vias.size(), std::size_t(1));
        QCOMPARE(window.session().board.outline.size(), std::size_t(4));
    }

    void drawingSnapsToThingsAndToEighthsAndArrowsNudge() {
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(40), fromMm(30));
        Footprint part = session.library.at("R_0603");
        part.reference = "R1";
        part.position = {fromMm(20), fromMm(15)};
        board.footprints.push_back(part);
        BoardView view(session);
        view.resize(800, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.fit();
        const auto at = [&](Point p) { return view.toScreen(p).toPoint(); };
        // S1: a line drawn from near a pad starts on the pad's centre, not on the grid beside it.
        view.setDrawing(BoardView::DrawKind::Line, DrawLayer::Drawings, false);
        view.setTool(BoardView::Tool::Draw);
        const Point pad = padPosition(board.footprints[0], board.footprints[0].pads[0]);
        const std::size_t before = board.drawings.size();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(pad) + QPoint(2, 1));
        // S2: the second point keeps to 45 degrees: a slightly slanted pull gives a level line ...
        const Point far = {pad.x + fromMm(8), pad.y + fromMm(0.6)};
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(far));
        QCOMPARE(board.drawings.size(), before + 1);
        QCOMPARE(board.drawings.back().a, pad);
        QCOMPARE(board.drawings.back().b.y, pad.y);
        // ... and with Ctrl the line goes where the mouse is.
        const Point start = {fromMm(5), fromMm(5)}, slant = {fromMm(13), fromMm(6)};
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(start));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::ControlModifier, at(slant));
        QVERIFY(board.drawings.back().b.y != board.drawings.back().a.y);
        // S3: arrows move the selected footprint one step of the grid.
        view.setTool(BoardView::Tool::Select);
        view.select({BoardView::Selection::Kind::Footprint, 0});
        const Point was = board.footprints[0].position;
        QTest::keyClick(&view, Qt::Key_Right);
        QVERIFY(session.board.footprints[0].position.x > was.x);
        QCOMPARE(session.board.footprints[0].position.y, was.y);
        QTest::keyClick(&view, Qt::Key_Up);
        QVERIFY(session.board.footprints[0].position.y > was.y);
        QVERIFY(session.undo());
        QVERIFY(session.undo());
        QCOMPARE(session.board.footprints[0].position, was);
    }

    void wiresNamesAndTextsOfPartsAreMovedWithTheMouse() {
        ctrleda::mcp::Session session;
        Schematic& schematic = session.board.schematic;
        for (int i = 0; i < 2; ++i) {
            SchSymbol part = makeSchSymbol(schematic, builtinSymbols().at("R"));
            part.position = {fromMm(25.4 + 25.4 * i), fromMm(50.8)};
            schematic.symbols.push_back(part);
        }
        Point from = pinPosition(schematic.symbols[0], schematic.symbols[0].symbol.pins[0]);
        Point to = pinPosition(schematic.symbols[1], schematic.symbols[1].symbol.pins[0]);
        for (const SymbolPin& pin : schematic.symbols[0].symbol.pins) {
            if (pinPosition(schematic.symbols[0], pin).x > from.x) from = pinPosition(schematic.symbols[0], pin);
        }
        for (const SymbolPin& pin : schematic.symbols[1].symbol.pins) {
            if (pinPosition(schematic.symbols[1], pin).x < to.x) to = pinPosition(schematic.symbols[1], pin);
        }
        QCOMPARE(from.y, to.y);
        schematic.wires.push_back({from, to});
        schematic.labels.push_back({"MID", {(from.x + to.x) / 2 / kSchematicGrid * kSchematicGrid, from.y}});
        SchematicView view(session);
        view.resize(1000, 700);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto at = [&](Point p) { return view.toScreen(p).toPoint(); };
        const auto drag = [&](QPoint press, QPoint release) {
            QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, press);
            QTest::mouseMove(&view, (press + release) / 2);
            QTest::mouseMove(&view, release);
            QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, release);
        };
        const auto oneNet = [&] {
            for (const SchNet& net : findSchematicNets(schematic).nets) {
                if (net.name == "MID") return net.pins.size() == 2;
            }
            return false;
        };
        const auto square = [&] {
            return std::all_of(schematic.wires.begin(), schematic.wires.end(), [](const SchWire& w) { return w.a.x == w.b.x || w.a.y == w.b.y; });
        };
        QVERIFY(oneNet());

        // The part on the right goes up: the wire gets a step, stays square and joined.
        const Point start = schematic.symbols[1].position;
        drag(at(start), at({start.x, start.y + fromMm(7.62)}));
        QCOMPARE(schematic.symbols[1].position, (Point{start.x, start.y + fromMm(7.62)}));
        QCOMPARE(schematic.wires.size(), std::size_t{3});
        QVERIFY(square());
        QVERIFY(oneNet());
        // Turned on the spot, its wire still ends on its pin.
        view.rotateSelected();
        QVERIFY(square());
        QVERIFY(oneNet());
        // Back down and the wire is one straight piece again.
        session.undo();
        session.undo();
        view.refresh();
        QCOMPARE(schematic.wires.size(), std::size_t{1});

        // A net name is taken by its letters, not only by its place: a plain one is written just above its wire.
        const Point label = schematic.labels[0].at;
        const int runs = labelDirection(schematic, schematic.labels[0]);
        const QPoint flag = at({label.x + (runs == 180 ? -fromMm(1) : fromMm(1)), label.y + fromMm(1)});
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, flag);
        QCOMPARE(view.selection().kind, SchematicView::Selection::Kind::Label);
        drag(flag, flag + (at({label.x + kSchematicGrid, label.y}) - at(label)));
        QCOMPARE(schematic.labels[0].at, (Point{label.x + kSchematicGrid, label.y}));

        // The reference of a part is moved on its own; the part stays.
        const SymbolTexts texts = symbolTexts(schematic.symbols[0]);
        const Point where = schematic.symbols[0].position;
        const QPoint text = at({texts.reference.x + fromMm(0.8), texts.reference.y + fromMm(0.8)});
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, text);
        QCOMPARE(view.selection().kind, SchematicView::Selection::Kind::Reference);
        drag(text, text + (at({where.x + kSchematicGrid, where.y + kSchematicGrid}) - at(where)));
        QCOMPARE(schematic.symbols[0].referenceShift, (Point{kSchematicGrid, kSchematicGrid}));
        QCOMPARE(schematic.symbols[0].position, where);

        // Drawing a wire: Backspace takes the last piece back, a click on the same place ends it.
        view.setTool(SchematicView::Tool::Wire);
        const Point free = {fromMm(25.4), fromMm(25.4)};
        const std::size_t wires = schematic.wires.size();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(free));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({free.x + 4 * kSchematicGrid, free.y + 2 * kSchematicGrid}));
        QCOMPARE(schematic.wires.size(), wires + 2);
        QTest::keyClick(&view, Qt::Key_Backspace);
        QCOMPARE(schematic.wires.size(), wires);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({free.x + 4 * kSchematicGrid, free.y}));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({free.x + 8 * kSchematicGrid, free.y}));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({free.x + 8 * kSchematicGrid, free.y}));
        QCOMPARE(schematic.wires.size(), wires + 1);  // two pieces in a line became one wire
        QCOMPARE(view.tool(), SchematicView::Tool::Wire);
        // Enter finishes the wire: the next click starts a new one and lays nothing.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({free.x, free.y + 6 * kSchematicGrid}));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({free.x + 4 * kSchematicGrid, free.y + 6 * kSchematicGrid}));
        const std::size_t laid = schematic.wires.size();
        QVERIFY(laid > wires + 1);
        QVERIFY(view.switchCorner());   // while wiring the corner goes to the other side
        QVERIFY(view.switchCorner());   // and back
        QTest::keyClick(&view, Qt::Key_Return);
        QVERIFY(!view.switchCorner());
        QVERIFY(!view.stepBack());
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({free.x, free.y + 10 * kSchematicGrid}));
        QCOMPARE(schematic.wires.size(), laid);
        view.setTool(SchematicView::Tool::Select);

        // A frame that is no part of the circuit: two corners; then it is taken by its line, moved and deleted.
        view.setTool(SchematicView::Tool::Rect);
        const Point corner = {fromMm(101.6), fromMm(25.4)};
        const Point opposite = {corner.x + 8 * kSchematicGrid, corner.y + 4 * kSchematicGrid};
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(corner));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(opposite));
        QCOMPARE(schematic.drawings.size(), std::size_t{1});
        QCOMPARE(schematic.wires.size(), laid);
        view.setTool(SchematicView::Tool::Select);
        const QPoint edge = at({corner.x + 4 * kSchematicGrid, corner.y});
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, edge);
        QCOMPARE(view.selection().kind, SchematicView::Selection::Kind::Drawing);
        drag(edge, edge + (at({corner.x + kSchematicGrid, corner.y}) - at(corner)));
        QCOMPARE(schematic.drawings[0].a, (Point{corner.x + kSchematicGrid, corner.y}));
        QCOMPARE(schematic.drawings[0].b, (Point{opposite.x + kSchematicGrid, opposite.y}));
        // Its corner is pulled by itself: the opposite corner stays. The corner between the two drawn ones
        // carries one coordinate of each.
        {
            const Point a0 = schematic.drawings[0].a, b0 = schematic.drawings[0].b;
            const QPoint step = at({a0.x + kSchematicGrid, a0.y + kSchematicGrid}) - at(a0);  // one grid right and up
            drag(at(b0), at(b0) + step);
            QCOMPARE(schematic.drawings[0].a, a0);
            QCOMPARE(schematic.drawings[0].b, (Point{b0.x + kSchematicGrid, b0.y + kSchematicGrid}));
            const Point b1 = schematic.drawings[0].b;
            drag(at({a0.x, b1.y}), at({a0.x, b1.y}) + step);
            QCOMPARE(schematic.drawings[0].a, (Point{a0.x + kSchematicGrid, a0.y}));
            QCOMPARE(schematic.drawings[0].b, (Point{b1.x, b1.y + kSchematicGrid}));
            // One step back each, and the frame is as it was.
            QVERIFY(session.undo());
            QVERIFY(session.undo());
            QCOMPARE(schematic.drawings[0].a, a0);
            QCOMPARE(schematic.drawings[0].b, b0);
            // Taken by its line again, the whole frame moves.
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({a0.x + 4 * kSchematicGrid, a0.y}));
            drag(at({a0.x + 4 * kSchematicGrid, a0.y}), at({a0.x + 4 * kSchematicGrid, a0.y}) + step);
            QCOMPARE(schematic.drawings[0].a, (Point{a0.x + kSchematicGrid, a0.y + kSchematicGrid}));
            QCOMPARE(schematic.drawings[0].b, (Point{b0.x + kSchematicGrid, b0.y + kSchematicGrid}));
        }
        view.copySelected();
        view.paste();
        QCOMPARE(schematic.drawings.size(), std::size_t{2});
        view.selectAll();
        view.deleteSelected();
        QVERIFY(schematic.drawings.empty());

        // A polygon: a click for each corner, Backspace takes one back, a click on the first closes it. It is
        // taken by its line and moved whole; one corner is pulled by itself; a frame drawn around it selects it.
        {
            view.setTool(SchematicView::Tool::Polygon);
            const Point p0 = {fromMm(152.4), fromMm(25.4)};
            const auto corner = [&](int gx, int gy) { return Point{p0.x + gx * kSchematicGrid, p0.y + gy * kSchematicGrid}; };
            for (Point p : {corner(0, 0), corner(4, 0), corner(4, 3), corner(7, 7)}) QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(p));
            QTest::keyClick(&view, Qt::Key_Backspace);
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(corner(0, 3)));
            QVERIFY(schematic.drawings.empty());  // nothing until it is closed
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(corner(0, 0)));
            QCOMPARE(schematic.drawings.size(), std::size_t{1});
            QCOMPARE(schematic.drawings[0].kind, SymbolGraphic::Kind::Polygon);
            QCOMPARE(schematic.drawings[0].points.size(), std::size_t{4});
            QCOMPARE(schematic.drawings[0].points[3], corner(0, 3));
            // Two corners and Enter make nothing.
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(corner(10, 0)));
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(corner(12, 0)));
            QTest::keyClick(&view, Qt::Key_Return);
            QCOMPARE(schematic.drawings.size(), std::size_t{1});
            view.setTool(SchematicView::Tool::Select);
            // Taken by the middle of its lower side.
            const QPoint side = at(corner(2, 0));
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, side);
            QCOMPARE(view.selection().kind, SchematicView::Selection::Kind::Drawing);
            const QPoint step = at(corner(1, 1)) - at(corner(0, 0));
            drag(side, side + step);
            QCOMPARE(schematic.drawings[0].points[0], corner(1, 1));
            QCOMPARE(schematic.drawings[0].points[2], corner(5, 4));
            // One corner alone.
            drag(at(corner(5, 4)), at(corner(5, 4)) + step);
            QCOMPARE(schematic.drawings[0].points[2], corner(6, 5));
            QCOMPARE(schematic.drawings[0].points[0], corner(1, 1));
            QCOMPARE(schematic.drawings[0].points[1], corner(5, 1));
            QCOMPARE(schematic.drawings[0].points[3], corner(1, 4));
            // With Alt: a click on a side puts a corner there, a click on a corner takes it away; three stay at least.
            {
                const std::vector<Point> before = schematic.drawings[0].points;  // (1,1) (5,1) (6,5) (1,4)
                QSignalSpy told(&view, &SchematicView::hint);
                view.select({SchematicView::Selection::Kind::Drawing, 0});
                QCOMPARE(told.count(), 1);
                QTest::mouseClick(&view, Qt::LeftButton, Qt::AltModifier, at(corner(3, 1)));
                QCOMPARE(schematic.drawings[0].points.size(), std::size_t{5});
                QCOMPARE(schematic.drawings[0].points[1], corner(3, 1));
                QCOMPARE(schematic.drawings[0].points[2], before[1]);
                QVERIFY(session.undo());
                QCOMPARE(schematic.drawings[0].points, before);
                view.select({SchematicView::Selection::Kind::Drawing, 0});
                QTest::mouseClick(&view, Qt::LeftButton, Qt::AltModifier, at(corner(6, 5)));
                QCOMPARE(schematic.drawings[0].points, (std::vector<Point>{before[0], before[1], before[3]}));
                // A triangle keeps its corners; a click with Alt away from it changes nothing.
                QTest::mouseClick(&view, Qt::LeftButton, Qt::AltModifier, at(corner(1, 1)));
                QCOMPARE(schematic.drawings[0].points.size(), std::size_t{3});
                QVERIFY(session.undo());
                QCOMPARE(schematic.drawings[0].points, before);
                view.select({SchematicView::Selection::Kind::Drawing, 0});
            }
            // Turned a quarter to the left four times it is as it was; after one turn it is as tall as it was wide.
            {
                const std::vector<Point> before = schematic.drawings[0].points;
                const auto size = [&] {
                    Coord x0 = schematic.drawings[0].points[0].x, x1 = x0, y0 = schematic.drawings[0].points[0].y, y1 = y0;
                    for (Point p : schematic.drawings[0].points) x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
                    return std::pair<Coord, Coord>{x1 - x0, y1 - y0};
                };
                const auto [wide, tall] = size();
                view.rotateSelected();
                QCOMPARE(size().first, tall);
                QCOMPARE(size().second, wide);
                for (Point p : schematic.drawings[0].points) {
                    QCOMPARE(p.x % kSchematicGrid, Coord{0});
                    QCOMPARE(p.y % kSchematicGrid, Coord{0});
                }
                for (int i = 0; i < 3; ++i) view.rotateSelected();
                QCOMPARE(schematic.drawings[0].points, before);
                // Mirrored twice it is as it was; once, its corners have changed sides.
                view.mirrorSelected();
                QVERIFY(schematic.drawings[0].points != before);
                QCOMPARE(size().first, wide);
                view.mirrorSelected();
                QCOMPARE(schematic.drawings[0].points, before);
                // Each turn is one step back.
                view.rotateSelected();
                QVERIFY(session.undo());
                QCOMPARE(schematic.drawings[0].points, before);
            }
            // Copied and pasted, every corner comes along; a frame around the first selects it.
            view.copySelected();
            view.paste();
            QCOMPARE(schematic.drawings.size(), std::size_t{2});
            QCOMPARE(schematic.drawings[1].points.size(), std::size_t{4});
            QVERIFY(!(schematic.drawings[1].points[0] == schematic.drawings[0].points[0]) || schematic.drawings[1].points == schematic.drawings[0].points);
            // It comes back from the file as it is.
            Board kept;
            kept.schematic = session.board.schematic;
            QCOMPARE(ctrleda::io::readBoard(ctrleda::io::writeBoard(kept)).schematic.drawings[0].points, schematic.drawings[0].points);
            view.selectAll();
            view.deleteSelected();
            QVERIFY(schematic.drawings.empty());
        }

        // A circle: the middle and a point on it. An arc: the start, the end, a point it goes through.
        view.setTool(SchematicView::Tool::Circle);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(corner));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({corner.x + 4 * kSchematicGrid, corner.y}));
        QCOMPARE(schematic.drawings.size(), std::size_t{1});
        QCOMPARE(schematic.drawings[0].kind, SymbolGraphic::Kind::Circle);
        QCOMPARE(schematic.drawings[0].radius, 4 * kSchematicGrid);
        view.setTool(SchematicView::Tool::Arc);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(corner));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({corner.x + 8 * kSchematicGrid, corner.y}));
        QCOMPARE(schematic.drawings.size(), std::size_t{1});  // the bow is still to come
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({corner.x + 4 * kSchematicGrid, corner.y + 2 * kSchematicGrid}));
        QCOMPARE(schematic.drawings.size(), std::size_t{2});
        QCOMPARE(schematic.drawings[1].kind, SymbolGraphic::Kind::Arc);
        QCOMPARE(schematic.drawings[1].radius, 2 * kSchematicGrid);
        // The arc is turned and mirrored too: mirrored it bows the other way, four turns bring it back, and
        // its ends stay on the grid. A circle is left as it is.
        {
            const SymbolGraphic before = schematic.drawings[1];
            view.setTool(SchematicView::Tool::Select);
            view.select({SchematicView::Selection::Kind::Drawing, 1});
            view.mirrorSelected();
            QCOMPARE(schematic.drawings[1].radius, -before.radius);
            QCOMPARE(schematic.drawings[1].a, before.b);
            QCOMPARE(schematic.drawings[1].b, before.a);
            view.mirrorSelected();
            QCOMPARE(schematic.drawings[1].a, before.a);
            QCOMPARE(schematic.drawings[1].radius, before.radius);
            view.rotateSelected();
            QCOMPARE(schematic.drawings[1].a.x, schematic.drawings[1].b.x);  // it stands now
            QCOMPARE(schematic.drawings[1].a.y % kSchematicGrid, Coord{0});
            for (int i = 0; i < 3; ++i) view.rotateSelected();
            QCOMPARE(schematic.drawings[1].a, before.a);
            QCOMPARE(schematic.drawings[1].b, before.b);
            const SymbolGraphic circle = schematic.drawings[0];
            view.select({SchematicView::Selection::Kind::Drawing, 0});
            view.rotateSelected();
            QCOMPARE(schematic.drawings[0].a, circle.a);
            QCOMPARE(schematic.drawings[0].radius, circle.radius);
        }
        // Both together turn as one: the circle goes round with the arc, the room they take keeps its lower left
        // corner, everything stays on the grid and four turns bring both back.
        {
            const std::vector<SymbolGraphic> before = schematic.drawings;
            view.selectAll();
            QCOMPARE(view.selected().size(), std::size_t{2});
            const auto box = [&] {
                std::pair<Point, Point> all = SchematicView::drawingBox(schematic.drawings[0]);
                const auto other = SchematicView::drawingBox(schematic.drawings[1]);
                all.first = {std::min(all.first.x, other.first.x), std::min(all.first.y, other.first.y)};
                return all.first;
            };
            const Point low = box();
            view.rotateSelected();
            QCOMPARE(box(), low);
            // The arc stands now, turned about the room of both: its ends are where the turn of both puts them.
            QCOMPARE(schematic.drawings[1].a.x, schematic.drawings[1].b.x);
            QCOMPARE(schematic.drawings[0].a.x % kSchematicGrid, Coord{0});
            QCOMPARE(schematic.drawings[1].b.y % kSchematicGrid, Coord{0});
            for (int i = 0; i < 3; ++i) view.rotateSelected();
            QCOMPARE(schematic.drawings[0].a, before[0].a);
            QCOMPARE(schematic.drawings[1].a, before[1].a);
            QCOMPARE(schematic.drawings[1].b, before[1].b);
            // Mirrored together: within the room of both, twice back to the start.
            view.mirrorSelected();
            QVERIFY(!(schematic.drawings[0].a == before[0].a));  // the circle goes over with the arc
            view.mirrorSelected();
            QCOMPARE(schematic.drawings[0].a, before[0].a);
            QCOMPARE(schematic.drawings[1].radius, before[1].radius);
        }
    }

    void theSchematicIsDrawnWithTheMouse() {
        ctrleda::mcp::Session session;
        Schematic& schematic = session.board.schematic;
        SchematicView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto at = [&](Point p) { return view.toScreen(p).toPoint(); };
        const auto joined = [&](const char* first, const char* second) {
            for (const SchNet& net : findSchematicNets(schematic).nets) {
                int found = 0;
                for (const auto& [reference, pin] : net.pins) {
                    found += (reference + "." + pin == first) + (reference + "." + pin == second);
                }
                if (found == 2) {
                    return QString::fromStdString(net.name);
                }
            }
            return QString();
        };

        // Two resistors from the library, one click each; the second one turned.
        view.startPlacing(builtinSymbols().at("R"));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({fromMm(25.4), fromMm(50.8)}));
        view.rotateSelected();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({fromMm(50.8), fromMm(40.64)}));
        QTest::keyClick(&view, Qt::Key_Escape);
        QCOMPARE(view.tool(), SchematicView::Tool::Select);
        QCOMPARE(schematic.symbols.size(), std::size_t{2});
        QCOMPARE(QString::fromStdString(schematic.symbols[1].reference), QString("R2"));
        QCOMPARE(schematic.symbols[0].position, (Point{fromMm(25.4), fromMm(50.8)}));
        QCOMPARE(schematic.symbols[1].rotation, 90);
        QVERIFY(joined("R1.2", "R2.1").isEmpty());

        // A wire from pin to pin: two clicks, the corner is made by itself and the wire ends on the pin.
        const Point from = pinPosition(schematic.symbols[0], schematic.symbols[0].symbol.pins[1]);
        const Point to = pinPosition(schematic.symbols[1], schematic.symbols[1].symbol.pins[0]);
        QVERIFY(from.x != to.x && from.y != to.y);
        view.setTool(SchematicView::Tool::Wire);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(from));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(to));
        QCOMPARE(schematic.wires.size(), std::size_t{2});
        QVERIFY(joined("R1.2", "R2.1").startsWith("Net-("));
        const std::size_t steps = session.undoStack.size();
        QCOMPARE(steps, std::size_t{3});  // two parts and one wire

        // A net name, asked for where the Label tool is clicked.
        QSignalSpy asked(&view, &SchematicView::labelRequested);
        view.setTool(SchematicView::Tool::Label);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(from));
        QCOMPARE(asked.count(), 1);
        view.addLabel(from, "MID");
        QCOMPARE(joined("R1.2", "R2.1"), QString("MID"));
        // The global and the hierarchical name tools ask the same way.
        for (SchematicView::Tool kind : {SchematicView::Tool::GlobalLabel, SchematicView::Tool::HierLabel}) {
            view.setTool(kind);
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(from));
        }
        QCOMPARE(asked.count(), 3);
        // R turns a selected name a quarter to the left, X turns it round; undo brings it back.
        {
            view.setTool(SchematicView::Tool::Select);
            const int index = static_cast<int>(schematic.labels.size()) - 1;
            const int before = labelDirection(schematic, schematic.labels.back());
            view.select({SchematicView::Selection::Kind::Label, index});
            view.rotateSelected();
            QCOMPARE(schematic.labels.back().rotation, (before + 90) % 360);
            session.undo();
            view.refresh();
            QCOMPARE(schematic.labels.back().rotation, -1);
            view.select({SchematicView::Selection::Kind::Label, index});
            view.mirrorSelected();
            QCOMPARE(schematic.labels.back().rotation, before == 0 ? 180 : before == 180 ? 0 : before);
            session.undo();
            view.refresh();
        }

        // A part is dragged and its wire comes along.
        view.setTool(SchematicView::Tool::Select);
        const Point start = schematic.symbols[1].position;
        const Point target = {start.x + fromMm(7.62), start.y - fromMm(5.08)};
        const QPoint press = at(start), release = at(target);
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseMove(&view, (press + release) / 2);
        QTest::mouseMove(&view, release);
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, release);
        QCOMPARE(view.selection().kind, SchematicView::Selection::Kind::Symbol);
        QCOMPARE(schematic.symbols[1].position, target);
        QCOMPARE(joined("R1.2", "R2.1"), QString("MID"));
        view.rotateSelected();
        view.mirrorSelected();
        QCOMPARE(joined("R1.2", "R2.1"), QString("MID"));

        // A double-click on a part asks to edit it.
        QSignalSpy edit(&view, &SchematicView::symbolActivated);
        QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, at(schematic.symbols[0].position));
        QCOMPARE(edit.count(), 1);
        QCOMPARE(edit.first().first().toInt(), 0);

        // A wire is selected and deleted; undo brings it back.
        const SchWire first = schematic.wires[0];
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({(first.a.x + first.b.x) / 2, (first.a.y + first.b.y) / 2}));
        QCOMPARE(view.selection().kind, SchematicView::Selection::Kind::Wire);
        const std::size_t wiresBefore = schematic.wires.size();
        view.deleteSelected();
        QCOMPARE(schematic.wires.size(), wiresBefore - 1);
        QVERIFY(joined("R1.2", "R2.1").isEmpty());
        QVERIFY(session.undo());
        QCOMPARE(session.board.schematic.wires.size(), wiresBefore);

        // A frame drawn over empty space selects what lies inside it; all of it is copied and pasted.
        view.selectAll();
        const std::size_t everything = view.selected().size();
        QVERIFY(everything >= 4);  // two parts, the wires and the net name
        view.select({});
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        QTest::mouseMove(&view, QPoint(400, 300));
        QTest::mouseMove(&view, QPoint(895, 595));
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, QPoint(895, 595));
        QCOMPARE(view.selected().size(), everything);
        const std::size_t parts = schematic.symbols.size(), wires = schematic.wires.size();
        view.copySelected();
        view.paste();
        QCOMPARE(schematic.symbols.size(), parts * 2);
        QCOMPARE(schematic.wires.size(), wires * 2);
        QCOMPARE(QString::fromStdString(schematic.symbols[2].reference), QString("R3"));
        QCOMPARE(view.selected().size(), everything);
        QVERIFY(session.undo());
        QCOMPARE(session.board.schematic.symbols.size(), parts);

        // A note, a bus and a mark on a pin that stays free.
        view.select({});
        view.addText({fromMm(10.16), fromMm(10.16)}, "Divider");
        QCOMPARE(schematic.texts.size(), std::size_t{1});
        view.setTool(SchematicView::Tool::Bus);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({fromMm(10.16), fromMm(20.32)}));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({fromMm(20.32), fromMm(20.32)}));
        QTest::keyClick(&view, Qt::Key_Escape);  // ends the bus; the tool stays
        QVERIFY(std::any_of(schematic.wires.begin(), schematic.wires.end(), [](const SchWire& wire) { return wire.bus; }));
        // A bus entry: one click on the bus puts a short slanted wire there; R turns where it points.
        view.setTool(SchematicView::Tool::BusEntry);
        const std::size_t wiresBeforeEntry = schematic.wires.size();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({fromMm(15.24), fromMm(20.32)}));
        QCOMPARE(schematic.wires.size(), wiresBeforeEntry + 1);
        QVERIFY(!schematic.wires.back().bus);
        QCOMPARE(schematic.wires.back().a, (Point{fromMm(15.24), fromMm(20.32)}));
        QCOMPARE(schematic.wires.back().b, (Point{fromMm(17.78), fromMm(22.86)}));
        QTest::keyClick(&view, Qt::Key_R);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({fromMm(12.7), fromMm(20.32)}));
        QCOMPARE(schematic.wires.back().b, (Point{fromMm(10.16), fromMm(22.86)}));
        const Point freePin = pinPosition(schematic.symbols[0], schematic.symbols[0].symbol.pins[0]);
        view.setTool(SchematicView::Tool::NoConnect);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(freePin));
        QCOMPARE(schematic.noConnects.size(), std::size_t{1});
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(freePin));
        QVERIFY(schematic.noConnects.empty());
    }

    void aPartSelectedInTheSchematicIsSelectedOnTheBoardAndTheOtherWayRound() {
        // R1 on the top sheet, R2 on a sheet inside it; both have their footprints on the board.
        Board board = sample();
        const std::map<std::string, SymbolDef> symbols = builtinSymbols();
        SchSymbol r1;
        r1.symbol = symbols.at("R");
        r1.reference = "R1";
        r1.position = {fromMm(25.4), fromMm(50.8)};
        board.schematic.symbols.push_back(r1);
        SchSheetBox box;
        box.name = "power";
        box.position = {fromMm(80), fromMm(40)};
        board.schematic.boxes.push_back(box);
        Schematic inner;
        SchSymbol r2 = r1;
        r2.reference = "R2";
        inner.symbols.push_back(r2);
        board.schematic.children.push_back(inner);
        QTemporaryDir folder;
        const QString path = folder.filePath("probe.ctrlboard");
        ctrleda::io::saveBoard(board, path.toStdString());

        MainWindow window;
        window.resize(1280, 800);
        QVERIFY(window.openFile(path));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* schematic = window.findChild<SchematicView*>();
        auto* view = window.findChild<BoardView*>();
        QVERIFY(schematic && view);

        // From the schematic to the board.
        schematic->select({SchematicView::Selection::Kind::Symbol, 0});
        QCOMPARE(view->selectedFootprints(), std::vector<int>{0});
        // From the board to the schematic: R2 is on the inner sheet, which is opened.
        view->selectFootprints({1});
        QCOMPARE(schematic->sheetPath(), std::vector<int>{0});
        QCOMPARE(static_cast<int>(schematic->selected().size()), 1);
        QCOMPARE(schematic->selected().front().index, 0);
        QCOMPARE(window.session().board.schematic.children[0].symbols[0].reference, std::string("R2"));
        // The board keeps what was selected on it.
        QCOMPARE(view->selectedFootprints(), std::vector<int>{1});
        // A power symbol or a wire selected in the schematic leaves the board as it is.
        schematic->select({});
        QCOMPARE(view->selectedFootprints(), std::vector<int>{1});
    }

    void theSchematicTabShowsTheSchematicAndFeedsTheBoard() {
        // A schematic of two resistors in a row between +5V and GND.
        Board board = sample();
        board.footprints.clear();
        board.nets.resize(1);
        const std::map<std::string, SymbolDef> symbols = builtinSymbols();
        for (int i = 0; i < 2; ++i) {
            SchSymbol part;
            part.symbol = symbols.at("R");
            part.reference = "R" + std::to_string(i + 1);
            part.value = "10k";
            part.footprint = "R_0603";
            part.position = {fromMm(25.4), fromMm(50.8 - 7.62 * i)};
            board.schematic.symbols.push_back(part);
        }
        QTemporaryDir folder;
        const QString path = folder.filePath("divider.ctrlboard");
        ctrleda::io::saveBoard(board, path.toStdString());

        MainWindow window;
        window.resize(1280, 800);
        QVERIFY(window.openFile(path));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* tabs = window.findChild<QTabWidget*>();
        auto* schematic = window.findChild<SchematicView*>();
        QVERIFY(tabs && schematic);
        // The tab holds the schematic with its column of tools on the left.
        tabs->setCurrentWidget(schematic->parentWidget());
        QCOMPARE(tabs->currentWidget(), schematic->parentWidget());
        QVERIFY(window.findChild<QToolBar*>("schematicTools"));
        QTest::qWait(50);

        // The schematic is drawn: the picture of the tab is not one flat colour.
        const QImage picture = schematic->grab().toImage();
        bool drawn = false;
        const QRgb paper = picture.pixel(2, 2);
        for (int y = 0; y < picture.height() && !drawn; y += 3) {
            for (int x = 0; x < picture.width() && !drawn; x += 3) {
                drawn = picture.pixel(x, y) != paper;
            }
        }
        QVERIFY(drawn);

        // A part selected in the schematic is shown in the Properties panel, and a field typed there is its field.
        const Schematic& drawing = window.session().board.schematic;
        QVERIFY(!drawing.symbols.empty());
        schematic->select({SchematicView::Selection::Kind::Symbol, 0});
        QTableWidget* fields = nullptr;
        for (QTableWidget* table : window.findChildren<QTableWidget*>()) {
            if (table->columnCount() == 2 && table->isEnabled() && table->rowCount() >= 1) {
                fields = table;
            }
        }
        QVERIFY(fields);
        const int last = fields->rowCount() - 1;
        fields->item(last, 0)->setText("mpn");
        fields->item(last, 1)->setText("RC0603FR-0710KL");
        QCOMPARE(QString::fromStdString(drawing.symbols[0].fields.at("mpn")), QString("RC0603FR-0710KL"));
        QVERIFY(window.session().undo());
        QVERIFY(!window.session().board.schematic.symbols[0].fields.count("mpn"));

        const QByteArray shot = qgetenv("CTRLEDA_TEST_SHOT_SCHEMATIC");
        if (!shot.isEmpty()) {
            window.grab().save(QString::fromLocal8Bit(shot));
        }
    }

    void sheetsAreDrawnInSheets() {
        ctrleda::mcp::Session session;
        Schematic& top = session.board.schematic;
        SchematicView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto at = [&](Point p) { return view.toScreen(p).toPoint(); };
        QSignalSpy changed(&view, &SchematicView::sheetChanged);

        // A resistor on the top sheet, and a box for the sheet "filter" beside it.
        view.startPlacing(session.symbols.at("R"));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({0, 0}));
        QTest::keyClick(&view, Qt::Key_Escape);
        QSignalSpy asked(&view, &SchematicView::sheetRequested);
        view.setTool(SchematicView::Tool::Sheet);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({fromMm(10.16), fromMm(-12.7)}));
        QCOMPARE(asked.count(), 1);
        QVERIFY(view.addSheet({fromMm(10.16), fromMm(-12.7)}, "filter"));
        QVERIFY(!view.addSheet({fromMm(100), 0}, "filter"));  // the name is taken
        QCOMPARE(top.boxes.size(), std::size_t{1});
        QCOMPARE(top.children.size(), std::size_t{1});

        // A pin goes on the edge of the box, nowhere else.
        QSignalSpy pinAsked(&view, &SchematicView::sheetPinRequested);
        view.setTool(SchematicView::Tool::SheetPin);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({fromMm(20.32), fromMm(0)}));  // inside the box
        QCOMPARE(pinAsked.count(), 0);
        const Point pin = {fromMm(10.16), fromMm(-5.08)};
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(pin));
        QCOMPARE(pinAsked.count(), 1);
        QCOMPARE(pinAsked.first().first().toInt(), 0);
        QVERIFY(view.addSheetPin(0, pin, "IN"));
        QVERIFY(!view.addSheetPin(0, pin, "OTHER"));

        // A wire from the resistor ends on the pin by itself.
        view.setTool(SchematicView::Tool::Wire);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({0, fromMm(-3.81)}));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({0, fromMm(-5.08)}));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(pin));
        view.setTool(SchematicView::Tool::Select);
        QCOMPARE(top.wires.size(), std::size_t{2});

        // The box is dragged and its pin goes along.
        view.select({SchematicView::Selection::Kind::Sheet, 0});
        const Point grab = {fromMm(30.48), fromMm(5.08)};
        const QPoint press = at(grab), release = at({grab.x, grab.y + fromMm(2.54)});
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseMove(&view, (press + release) / 2);
        QTest::mouseMove(&view, release);
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, release);
        QCOMPARE(top.boxes[0].position, (Point{fromMm(10.16), fromMm(-10.16)}));
        QCOMPARE(top.boxes[0].pins[0].at, (Point{pin.x, pin.y + fromMm(2.54)}));
        QVERIFY(session.undo());
        view.refresh();

        // A double-click goes into the sheet; a part placed there is numbered after those above.
        QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, at({fromMm(30.48), fromMm(5.08)}));
        QCOMPARE(view.sheetPath(), std::vector<int>{0});
        QCOMPARE(view.sheetName(), QString("filter"));
        QCOMPARE(changed.count(), 1);
        view.startPlacing(session.symbols.at("R"));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({0, 0}));
        QTest::keyClick(&view, Qt::Key_Escape);
        QCOMPARE(top.symbols.size(), std::size_t{1});
        QCOMPARE(session.board.schematic.children[0].symbols.size(), std::size_t{1});
        QCOMPARE(QString::fromStdString(session.board.schematic.children[0].symbols[0].reference), QString("R2"));
        view.addLabel({0, fromMm(3.81)}, "IN");
        bool joined = false;
        for (const SchNet& net : findSchematicNets(session.board.schematic).nets) {
            joined = joined || (net.name == "filter/IN" && net.pins.size() == 2);
        }
        QVERIFY(joined);

        // Back up; the box is deleted with its sheet, and undo brings both back.
        view.leaveSheet();
        QVERIFY(view.sheetPath().empty());

        // A corner of the selected box is dragged: the box grows; the other way it stops at its pin,
        // and the pin on the edge that moves takes its wire along.
        {
            const auto pull = [&](Point from, Point to) {
                const QPoint press = at(from), release = at(to);
                QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, press);
                QTest::mouseMove(&view, (press + release) / 2);
                QTest::mouseMove(&view, release);
                QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, release);
            };
            Schematic& drawing = session.board.schematic;
            view.select({SchematicView::Selection::Kind::Sheet, 0});
            const SchSheetBox before = drawing.boxes[0];
            pull({before.position.x + before.width, before.position.y + before.height},
                 {before.position.x + before.width + fromMm(5.08), before.position.y + before.height + fromMm(2.54)});
            QCOMPARE(drawing.boxes[0].width, before.width + fromMm(5.08));
            QCOMPARE(drawing.boxes[0].height, before.height + fromMm(2.54));
            QCOMPARE(drawing.boxes[0].position, before.position);
            QCOMPARE(drawing.boxes[0].pins[0].at, before.pins[0].at);
            pull(before.position, {before.position.x - fromMm(2.54), before.pins[0].at.y + fromMm(2.54)});
            QCOMPARE(drawing.boxes[0].position, (Point{before.position.x - fromMm(2.54), before.pins[0].at.y - kSchematicGrid}));
            QCOMPARE(drawing.boxes[0].pins[0].at, (Point{before.pins[0].at.x - fromMm(2.54), before.pins[0].at.y}));
            bool held = false;
            for (const SchWire& wire : drawing.wires) held = held || wire.a == drawing.boxes[0].pins[0].at || wire.b == drawing.boxes[0].pins[0].at;
            QVERIFY(held);
            // The box is copied with its sheet: a sheet of its own, the parts numbered anew.
            view.copySelected();
            view.paste();
            QCOMPARE(drawing.boxes.size(), std::size_t{2});
            QCOMPARE(QString::fromStdString(drawing.boxes[1].name), QString("filter 2"));
            QCOMPARE(drawing.children[1].symbols.size(), std::size_t{1});
            QCOMPARE(QString::fromStdString(drawing.children[1].symbols[0].reference), QString("R3"));
            QVERIFY(session.undo());
            QVERIFY(session.undo());
            QVERIFY(session.undo());
            view.refresh();
            QCOMPARE(drawing.boxes.size(), std::size_t{1});
            QCOMPARE(drawing.boxes[0], before);
        }

        // The same drawing used once more: the new box has the pins of the first, its sheet the same parts
        // with references of their own, and what is drawn on it later is on the first too.
        QCOMPARE(view.sheetBoxNames(), QStringList{"filter"});
        QVERIFY(view.addSheet({fromMm(101.6), fromMm(-12.7)}, "filter 2", "filter"));
        {
            const Schematic& drawing = session.board.schematic;
            QCOMPARE(drawing.boxes[1].pins.size(), std::size_t{1});
            QCOMPARE(drawing.children[1].symbols.size(), std::size_t{1});
            QCOMPARE(QString::fromStdString(drawing.children[1].symbols[0].reference), QString("R3"));
        }
        view.openSheet({1});
        view.addLabel({0, fromMm(-3.81)}, "OUT");
        QCOMPARE(session.board.schematic.children[0].labels.size(), std::size_t{2});
        QCOMPARE(QString::fromStdString(session.board.schematic.children[0].symbols[0].reference), QString("R2"));
        view.leaveSheet();
        QVERIFY(session.undo());
        QVERIFY(session.undo());
        view.refresh();
        QCOMPARE(session.board.schematic.boxes.size(), std::size_t{1});
        view.select({SchematicView::Selection::Kind::Sheet, 0});
        view.deleteSelected();
        QVERIFY(session.board.schematic.children.empty());
        QVERIFY(session.undo());
        QCOMPARE(session.board.schematic.children.size(), std::size_t{1});

        // When the sheet that is shown goes away, the view is back on the top sheet.
        view.refresh();
        view.enterSheet(0);
        QCOMPARE(view.sheetName(), QString("filter"));
        session.board.schematic.removeSheet(0);
        view.refresh();
        QVERIFY(view.sheetPath().empty());
    }

    void theSchematicAndTheBoardGoIntoOnePdf() {
        MainWindow window;
        window.session().board = sample();
        window.session().notify();
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("board.pdf"));
        QString error;
        QVERIFY2(window.writePdf(path, &error), qPrintable(error));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray content = file.readAll();
        QVERIFY(content.startsWith("%PDF"));
        QVERIFY(content.size() > 2000);

        // Without anybody at the screen what is wrong is told, not shown in a window nobody can close.
        QFile broken(folder.filePath(QStringLiteral("broken.kicad_pcb")));
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write("nothing");
        broken.close();
        QString problem;
        QVERIFY(!window.openQuietly(broken.fileName(), &problem));
        QVERIFY(!problem.isEmpty());
        QVERIFY(!window.openQuietly(folder.filePath(QStringLiteral("none.ctrlboard")), &problem));
        // On a printer, here into a file in its place: every sheet of the schematic and the pages of the board.
        QPrinter printer(QPrinter::HighResolution);
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(folder.filePath(QStringLiteral("print.pdf")));
        printer.setPageSize(QPageSize(QPageSize::A4));
        PaperOptions sheets;
        sheets.board.clear();
        QCOMPARE(Paper(window.session().board, sheets).count(), 0);   // nothing drawn, no empty sheet
        window.session().board.schematic.wires.push_back({{0, 0}, {fromMm(20), 0}});
        const Paper onlySheets(window.session().board, sheets);
        QCOMPARE(onlySheets.print(printer), ctrleda::core::countSheets(window.session().board.schematic));
        QVERIFY(QFileInfo(folder.filePath(QStringLiteral("print.pdf"))).size() > 2000);
    }

    // What a page looks like, at `perMm` pixels for a millimetre.
    static QImage pageOf(const Paper& paper, int page, double perMm) {
        const QSizeF size = paper.size(page);
        QImage image((size * perMm).toSize(), QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.scale(perMm, perMm);
        paper.paint(painter, page, size, 10);
        return image;
    }
    // The room of everything that is not white, above the line at the foot, in millimetres.
    static QRectF inkOf(const QImage& image, double perMm) {
        int left = image.width(), right = -1, top = image.height(), bottom = -1;
        for (int y = 0; y < image.height() - static_cast<int>(17 * perMm); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (qGray(image.pixel(x, y)) > 200) continue;
                left = std::min(left, x), right = std::max(right, x), top = std::min(top, y), bottom = std::max(bottom, y);
            }
        }
        return {left / perMm, top / perMm, (right - left + 1) / perMm, (bottom - top + 1) / perMm};
    }

    void theBoardIsPrintedLayerByLayerInItsTrueSize() {
        Board board;
        board.setRectangularOutline(fromMm(60), fromMm(30));
        board.name = "Paper";
        for (int i = 0; i < 2; ++i) {
            Footprint part = ctrleda::core::basicFootprints().at("R_0603");
            part.reference = i == 0 ? "R1" : "R2";
            part.side = i == 0 ? ctrleda::core::Side::Front : ctrleda::core::Side::Back;
            part.position = {fromMm(10), fromMm(8)};
            board.footprints.push_back(part);
        }
        PaperOptions options;
        options.board = {"all", "assembly-front", "assembly-back", "F_Cu", "B_Cu", "Edge_Cuts"};
        options.scale = 1;
        options.colours = PaperOptions::Colours::Black;
        const Paper paper(board, options);
        QCOMPARE(paper.count(), 6);   // no schematic, so no sheets
        QCOMPARE(paper.size(0), QSizeF(297, 210));   // a wide board on a wide page
        // One to one: the outline is 60 x 30 mm on the paper.
        const double perMm = 8;
        const QRectF outline = inkOf(pageOf(paper, 5, perMm), perMm);
        QVERIFY2(std::abs(outline.width() - 60) < 0.5 && std::abs(outline.height() - 30) < 0.5, qPrintable(QString("%1 x %2").arg(outline.width()).arg(outline.height())));
        // The part lies left on the front, and on the back - seen from there - right.
        const auto inkLeft = [&](const Paper& of, int page) {
            const QImage image = pageOf(of, page, perMm);
            const double middle = image.width() / 2.0;
            int left = 0, right = 0;
            for (int y = static_cast<int>(outline.top() * perMm) + 8; y < outline.bottom() * perMm - 8; ++y) {
                for (int x = static_cast<int>(outline.left() * perMm) + 8; x < outline.right() * perMm - 8; ++x) (x < middle ? left : right) += qGray(image.pixel(x, y)) < 128;
            }
            return left - right;
        };
        QVERIFY(inkLeft(paper, 3) > 0);
        QVERIFY(inkLeft(paper, 4) < 0);
        QVERIFY(inkLeft(paper, 1) > 0);
        QVERIFY(inkLeft(paper, 2) < 0);
        options.mirrorBack = false;
        QVERIFY(inkLeft(Paper(board, options), 4) > 0);
        // As large as the page allows; and what does not fit is made to.
        options.scale = 0;
        QVERIFY(Paper(board, options).scaleOf(0, {277, 190}) > 4);
        options.scale = 10;
        QVERIFY(Paper(board, options).scaleOf(0, {277, 190}) < 5);
        QTemporaryDir folder;
        QString error;
        QVERIFY2(paper.writePdf(folder.filePath("layers.pdf"), &error), qPrintable(error));
        QVERIFY(!Paper(Board(), PaperOptions()).writePdf(folder.filePath("none.pdf"), &error));
        QVERIFY(!error.isEmpty());

        // The window: pages to turn, and only what is chosen.
        PaperDialog dialog(board, {}, folder.filePath("out.pdf"));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* pages = dialog.findChild<QListWidget*>("boardPages");
        QVERIFY(pages && pages->count() == 3 + 2 + 7);
        for (int i = 0; i < pages->count(); ++i) pages->item(i)->setCheckState(i < 3 ? Qt::Checked : Qt::Unchecked);
        QTRY_COMPARE(dialog.pages(), 3);
        dialog.findChild<QToolButton*>("nextPage")->click();
        QVERIFY(dialog.findChild<QLabel*>("pageTitle")->text().contains("2"));
        for (int i = 0; i < 3; ++i) pages->item(i)->setCheckState(Qt::Unchecked);
        QTRY_COMPARE(dialog.pages(), 0);
        QVERIFY(!dialog.findChild<QPushButton*>("savePdf")->isEnabled());
        pages->item(0)->setCheckState(Qt::Checked);
        pages->item(1)->setCheckState(Qt::Checked);
        pages->item(2)->setCheckState(Qt::Checked);
        QTRY_COMPARE(dialog.pages(), 3);
    }

    void aPartIsShownAsSymbolFootprintAnd3dBeforeItIsPlaced() {
        ctrleda::mcp::Session session;
        if (qEnvironmentVariableIsSet("CTRLEDA_PREVIEW_LIBRARIES")) {
            session.loadLibraries(qEnvironmentVariable("CTRLEDA_PREVIEW_LIBRARIES").toStdString());
        }
        // A symbol whose footprint is in the library: the one asked for, or the first there is.
        std::string name = qEnvironmentVariable("CTRLEDA_PREVIEW_PART").toStdString();
        for (const auto& [candidate, definition] : session.symbols) {
            if (name.empty() && session.library.count(definition.footprint)) {
                name = candidate;
            }
        }
        QVERIFY(session.symbols.count(name));
        const ctrleda::core::SymbolDef& symbol = session.symbols.at(name);
        const auto footprint = session.library.find(symbol.footprint);
        QVERIFY(footprint != session.library.end());

        PartPreview preview;
        preview.resize(720, 240);
        const auto model = footprint->second.model ? footprint->second.model : session.findModel(footprint->second.modelName);
        preview.show(&symbol, &footprint->second, model);
        preview.QWidget::show();
        QVERIFY(QTest::qWaitForWindowExposed(&preview));
        QVERIFY(preview.hasSymbol());
        QVERIFY(preview.hasFootprint());
        QCOMPARE(preview.has3d(), model != nullptr);
        if (qEnvironmentVariableIsSet("CTRLEDA_PREVIEW_SHOT")) {
            preview.grab().save(qEnvironmentVariable("CTRLEDA_PREVIEW_SHOT"));
        }

        // Nothing chosen: the three panes say so instead of showing a stale picture.
        preview.show(nullptr, nullptr);
        QVERIFY(!preview.hasSymbol() && !preview.hasFootprint() && !preview.has3d());
    }

    void theModelOfAFootprintIsMovedTurnedAndScaledInTheLibraryEditor() {
        // As in KiCad: offset, rotation and scale along X, Y and Z, seen at once in the 3D picture, kept with the part.
        QTemporaryDir folder;
        qputenv("CTRLEDA_USER_LIBRARY", folder.filePath("own.ctrllib").toLocal8Bit());
        ctrleda::mcp::Session session;
        LibraryEditor editor(session);
        editor.resize(1300, 700);
        editor.show();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));
        editor.startNew("MY_SLAB");
        PadPattern pattern;
        pattern.kind = PadPattern::Kind::TwoRows;
        pattern.pins = 2;
        editor.addPads(pattern);
        const auto box = [&](const char* name) { return editor.findChild<QDoubleSpinBox*>(QString::fromLatin1(name)); };
        QVERIFY(box("model_offset_x") && box("model_rotate_z") && box("model_scale_y"));
        QVERIFY(!box("model_offset_x")->isEnabled());   // nothing to place yet

        Mesh3 mesh;   // a slab 4 x 2 x 1 mm
        const float c[8][3] = {{0, 0, 0}, {4, 0, 0}, {4, 2, 0}, {0, 2, 0}, {0, 0, 1}, {4, 0, 1}, {4, 2, 1}, {0, 2, 1}};
        const int faces[12][3] = {{0, 1, 2}, {0, 2, 3}, {4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4}, {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}};
        for (const auto& face : faces) {
            for (int corner : face) mesh.vertices.insert(mesh.vertices.end(), {c[corner][0], c[corner][1], c[corner][2]});
        }
        mesh.source = "slab.step";
        editor.setModel(ctrleda::core::finishMesh(std::move(mesh)));
        QVERIFY(box("model_offset_x")->isEnabled());
        QCOMPARE(box("model_scale_x")->value(), 1.0);
        const QImage asRead = editor.preview()->grab().toImage();

        box("model_offset_x")->setValue(-2);          // its middle over the middle of the footprint
        box("model_offset_y")->setValue(-1);
        QCOMPARE(editor.footprint().model->min[0], -2.0f);
        QCOMPARE(editor.footprint().model->max[1], 1.0f);
        const QImage moved = editor.preview()->grab().toImage();
        QVERIFY(moved != asRead);

        box("model_rotate_z")->setValue(90);          // turned: 2 wide, 4 deep
        QVERIFY(qAbs(editor.footprint().model->max[0] - editor.footprint().model->min[0] - 2.0f) < 1e-4f);
        QVERIFY(qAbs(editor.footprint().model->max[1] - editor.footprint().model->min[1] - 4.0f) < 1e-4f);
        box("model_scale_z")->setValue(2.5);          // and taller
        QVERIFY(qAbs(editor.footprint().model->max[2] - 2.5f) < 1e-4f);
        QVERIFY(editor.preview()->grab().toImage() != moved);
        QCOMPARE(editor.footprint().modelPlacement.rotate[2], 90.0);

        // A number changed twice does not add up: the model is always placed from what it was.
        box("model_scale_z")->setValue(1);
        box("model_scale_z")->setValue(2.5);
        QVERIFY(qAbs(editor.footprint().model->max[2] - 2.5f) < 1e-4f);

        // The view the part is looked at from stays while the numbers are changed.
        const QPoint middle = editor.preview()->solidPane().center().toPoint();
        QTest::mousePress(editor.preview(), Qt::LeftButton, Qt::NoModifier, middle);
        QTest::mouseMove(editor.preview(), middle + QPoint(60, 0));
        QTest::mouseRelease(editor.preview(), Qt::LeftButton, Qt::NoModifier, middle + QPoint(60, 0));
        const double yaw = editor.preview()->viewYaw();
        QVERIFY(yaw != -35.0);
        box("model_offset_z")->setValue(0.3);
        QCOMPARE(editor.preview()->viewYaw(), yaw);

        // Saved and opened again: the same numbers in the fields, the same model on the footprint.
        const std::vector<float> placed = editor.footprint().model->vertices;
        QVERIFY(editor.save());
        editor.startNew("OTHER");
        QVERIFY(!box("model_offset_x")->isEnabled());
        QCOMPARE(box("model_rotate_z")->value(), 0.0);
        QVERIFY(editor.open("MY_SLAB"));
        QCOMPARE(box("model_offset_x")->value(), -2.0);
        QCOMPARE(box("model_rotate_z")->value(), 90.0);
        QCOMPARE(box("model_scale_z")->value(), 2.5);
        QCOMPARE(box("model_offset_z")->value(), 0.3);
        QVERIFY(editor.footprint().model);
        QCOMPARE(editor.footprint().model->vertices.size(), placed.size());
        // Turned back to nothing, the model is the slab as it was read.
        for (const char* name : {"model_offset_x", "model_offset_y", "model_offset_z", "model_rotate_z"}) box(name)->setValue(0);
        box("model_scale_z")->setValue(1);
        QVERIFY(qAbs(editor.footprint().model->max[0] - 4.0f) < 1e-3f);
        QVERIFY(qAbs(editor.footprint().model->max[1] - 2.0f) < 1e-3f);
        QVERIFY(qAbs(editor.footprint().model->max[2] - 1.0f) < 1e-3f);
        QVERIFY(qAbs(editor.footprint().model->min[0]) < 1e-3f);
        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) {
            box("model_rotate_z")->setValue(90);
            editor.grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/library-placement.png"));
        }
    }

    void theLibraryShowsTheSymbolAFootprintIsUsedWith() {
        // A footprint has no symbol of its own; beside it is shown the one it is placed with.
        ctrleda::mcp::Session session;
        ctrleda::core::Footprint resistor = session.library.at("R_0402");
        const ctrleda::core::SymbolDef* symbol = session.symbolFor(resistor);
        QVERIFY(symbol);
        QCOMPARE(symbol->name, std::string("R"));                   // by how the footprint is named
        ctrleda::core::Footprint odd = resistor;
        odd.name = "R_ARRAY";
        odd.pads.push_back(odd.pads.front());
        odd.pads.back().name = "3";
        QVERIFY(!session.symbolFor(odd));                           // three pads: not the plain resistor
        odd.name = "XYZ_123";
        QVERIFY(!session.symbolFor(odd));
        // A symbol that names the footprint wins, one of the user's own before one of a library.
        ctrleda::core::SymbolDef library = session.symbols.at("R");
        library.name = "R_US";
        library.footprint = "Resistor_SMD:R_0402";
        session.symbols[library.name] = library;
        QCOMPARE(session.symbolFor(resistor)->name, std::string("R_US"));
        ctrleda::core::SymbolDef own = library;
        own.name = "MY_R";
        session.symbols[own.name] = own;
        session.ownSymbols.insert(own.name);
        QCOMPARE(session.symbolFor(resistor)->name, std::string("MY_R"));
        // A symbol of the same name as the footprint, as a module.
        ctrleda::core::SymbolDef module = session.symbols.at("R");
        module.name = "XYZ_123";
        session.symbols[module.name] = module;
        QCOMPARE(session.symbolFor(odd)->name, std::string("XYZ_123"));

        // In the library editor the picture of the symbol is there for the footprint.
        ctrleda::mcp::Session fresh;
        LibraryEditor editor(fresh);
        editor.resize(1300, 700);
        editor.show();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));
        QVERIFY(editor.open("R_0402"));
        QVERIFY(editor.preview()->hasSymbol());
    }

    void the3dPictureOfAPartIsTurnedMovedAndZoomed() {
        // In the library the model of a part is looked at from every side: the left button turns it, the
        // right one moves it, the wheel brings it nearer and a double click shows it as at first.
        Board board = sample();
        ctrleda::core::Footprint part = board.footprints.front();
        Mesh3 mesh;
        // a wedge, so that every side looks different
        mesh.vertices = {-1, -1, 0, 1, -1, 0, 0, 1, 0,   -1, -1, 0, 1, -1, 0, 0, 0, 2,   1, -1, 0, 0, 1, 0, 0, 0, 2,   0, 1, 0, -1, -1, 0, 0, 0, 2};
        mesh.colours = {0xd04040, 0x40d040, 0x4040d0, 0xd0d040};
        part.model = ctrleda::core::finishMesh(std::move(mesh));
        PartPreview preview;
        preview.resize(720, 240);
        preview.show(nullptr, &part);
        preview.QWidget::show();
        QVERIFY(QTest::qWaitForWindowExposed(&preview));
        QVERIFY(preview.has3d());
        const QPoint middle = preview.solidPane().center().toPoint();
        const QImage first = preview.grab().toImage();

        QTest::mousePress(&preview, Qt::LeftButton, Qt::NoModifier, middle);
        QTest::mouseMove(&preview, middle + QPoint(40, 0));
        QTest::mouseMove(&preview, middle + QPoint(80, -30));
        QTest::mouseRelease(&preview, Qt::LeftButton, Qt::NoModifier, middle + QPoint(80, -30));
        QVERIFY(preview.viewYaw() > -35 + 30);       // turned round the vertical
        QVERIFY(preview.viewPitch() < 40 - 10);      // and tilted
        const QImage turned = preview.grab().toImage();
        QVERIFY(turned != first);

        QWheelEvent wheel(QPointF(middle), preview.mapToGlobal(QPointF(middle)), QPoint(), QPoint(0, 240), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(&preview, &wheel);
        QVERIFY(preview.viewZoom() > 1.4);
        QVERIFY(wheel.isAccepted());
        const QImage near = preview.grab().toImage();
        QVERIFY(near != turned);

        QTest::mousePress(&preview, Qt::RightButton, Qt::NoModifier, middle);
        QTest::mouseMove(&preview, middle + QPoint(25, 20));
        QTest::mouseRelease(&preview, Qt::RightButton, Qt::NoModifier, middle + QPoint(25, 20));
        QVERIFY(preview.grab().toImage() != near);

        // The other two panes do not answer: a drag over the footprint turns nothing.
        const double yaw = preview.viewYaw();
        const QPoint onFootprint(preview.width() / 2, preview.height() / 2);
        QTest::mousePress(&preview, Qt::LeftButton, Qt::NoModifier, onFootprint);
        QTest::mouseMove(&preview, onFootprint + QPoint(30, 0));
        QTest::mouseRelease(&preview, Qt::LeftButton, Qt::NoModifier, onFootprint + QPoint(30, 0));
        QCOMPARE(preview.viewYaw(), yaw);

        QTest::mouseDClick(&preview, Qt::LeftButton, Qt::NoModifier, middle);
        QCOMPARE(preview.viewYaw(), -35.0);
        QCOMPARE(preview.viewPitch(), 40.0);
        QCOMPARE(preview.viewZoom(), 1.0);
        QCOMPARE(preview.grab().toImage(), first);
        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) {
            turned.save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/preview-turned.png"));
        }
    }

    void aNewSchematicStartsOnAnA4Sheet() {
        MainWindow window;
        QCOMPARE(QString::fromStdString(window.session().board.schematic.sheet.paper), QStringLiteral("A4"));
        // A file written before sheets had a paper keeps growing with its drawing.
        QCOMPARE(QString::fromStdString(ctrleda::io::readBoard(ctrleda::io::writeBoard(sample())).schematic.sheet.paper), QStringLiteral("auto"));
    }

    void everythingHasAWindowWithItsProperties() {
        ctrleda::mcp::Session session;
        Schematic& schematic = session.board.schematic;
        SchSymbol part = makeSchSymbol(schematic, builtinSymbols().at("R"));
        part.position = {fromMm(25.4), fromMm(50.8)};
        schematic.symbols.push_back(part);
        schematic.labels.push_back({"OLD", {fromMm(50.8), fromMm(50.8)}});
        schematic.texts.push_back({"note", {fromMm(50.8), fromMm(25.4)}});
        schematic.wires.push_back({{0, 0}, {kSchematicGrid, 0}});
        // The window is filled in and accepted as soon as it is up.
        const auto fill = [](std::function<void(QDialog*)> edit) {
            QTimer::singleShot(0, [edit] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                QCOMPARE(dialog->objectName(), QStringLiteral("properties"));
                edit(dialog);
                dialog->accept();
            });
        };

        fill([](QDialog* dialog) {
            QCOMPARE(dialog->findChild<QTabWidget*>(QStringLiteral("propertyTabs"))->count(), 5);
            QCOMPARE(dialog->findChild<QTabWidget*>(QStringLiteral("propertyTabs"))->currentIndex(), int(properties::Texts));
            dialog->findChild<QLineEdit*>(QStringLiteral("value"))->setText(QStringLiteral("4k7"));
            dialog->findChild<IconChoice*>(QStringLiteral("rotation"))->setCurrentIndex(1);
            if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) {
                auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("propertyTabs"));
                const int was = tabs->currentIndex();
                for (int tab = 0; tab < tabs->count(); ++tab) {
                    tabs->setCurrentIndex(tab);
                    picture(dialog, qPrintable(QStringLiteral("part-properties-%1.png").arg(tab)));
                }
                tabs->setCurrentIndex(was);
            }
            dialog->findChild<QCheckBox*>(QStringLiteral("showReference"))->setChecked(false);
            dialog->findChild<QDoubleSpinBox*>(QStringLiteral("valueX"))->setValue(2.54);
            auto* fields = dialog->findChild<QTableWidget*>(QStringLiteral("fields"));
            const int last = fields->rowCount() - 1;
            fields->item(last, 0)->setText(QStringLiteral("mpn"));
            fields->item(last, 1)->setText(QStringLiteral("RC0402FR-074K7L"));
            QCOMPARE(fields->rowCount(), last + 2);  // a new empty row to go on with
            auto* pins = dialog->findChild<QTableWidget*>(QStringLiteral("pins"));
            QCOMPARE(pins->rowCount(), 2);
            qobject_cast<QComboBox*>(pins->cellWidget(0, 2))->setCurrentIndex(1);
        });
        QVERIFY(properties::editSymbol(nullptr, session, schematic, 0, properties::Texts));
        QCOMPARE(QString::fromStdString(schematic.symbols[0].value), QStringLiteral("4k7"));
        QCOMPARE(schematic.symbols[0].rotation, 90);
        QVERIFY(schematic.symbols[0].hideReference);
        QCOMPARE(schematic.symbols[0].valueShift, (Point{fromMm(2.54), 0}));
        QCOMPARE(QString::fromStdString(schematic.symbols[0].fields.at("mpn")), QStringLiteral("RC0402FR-074K7L"));
        QCOMPARE(schematic.symbols[0].symbol.pins[0].type, PinType::Input);
        QCOMPARE(session.undoStack.size(), std::size_t{1});
        // A hidden reference is not drawn.
        QVERIFY(!QString::fromStdString(ctrleda::io::renderSchematicSvg(schematic)).contains(QStringLiteral(">R1<")));

        fill([](QDialog* dialog) { dialog->findChild<QComboBox*>(QStringLiteral("net"))->setCurrentText(QStringLiteral("NEW")); });
        QVERIFY(properties::editLabel(nullptr, session, schematic, 0, {QStringLiteral("OLD")}));
        QCOMPARE(QString::fromStdString(schematic.labels[0].net), QStringLiteral("NEW"));
        // The kind, the shape and the way it runs are chosen in the same window.
        fill([](QDialog* dialog) {
            auto* kind = dialog->findChild<QComboBox*>(QStringLiteral("kind"));
            auto* shape = dialog->findChild<QComboBox*>(QStringLiteral("shape"));
            QVERIFY(!shape->isEnabled());   // a plain name has no shape
            kind->setCurrentIndex(kind->findData(2));
            QVERIFY(shape->isEnabled());
            shape->setCurrentIndex(shape->findData(static_cast<int>(LabelShape::Output)));
            auto* direction = dialog->findChild<IconChoice*>(QStringLiteral("direction"));
            QTest::mouseClick(direction->button(2), Qt::LeftButton);   // the arrow up: 90°
            picture(dialog, "label-dialog.png");
        });
        QVERIFY(properties::editLabel(nullptr, session, schematic, 0, {QStringLiteral("OLD")}));
        QVERIFY(schematic.labels[0].hierarchical);
        QVERIFY(!schematic.labels[0].global);
        QCOMPARE(schematic.labels[0].shape, LabelShape::Output);
        QCOMPARE(schematic.labels[0].rotation, 90);

        fill([](QDialog* dialog) {
            dialog->findChild<QPlainTextEdit*>(QStringLiteral("text"))->setPlainText(QStringLiteral("changed"));
            dialog->findChild<QDoubleSpinBox*>(QStringLiteral("size"))->setValue(3);
            dialog->findChild<QAbstractButton*>(QStringLiteral("upright"))->setChecked(true);
        });
        QVERIFY(properties::editText(nullptr, session, schematic, 0));
        QCOMPARE(QString::fromStdString(schematic.texts[0].text), QStringLiteral("changed"));
        QCOMPARE(schematic.texts[0].size, fromMm(3));
        QCOMPARE(schematic.texts[0].rotation, 90);

        fill([](QDialog* dialog) { dialog->findChild<QDoubleSpinBox*>(QStringLiteral("bx"))->setValue(5.08); });
        QVERIFY(properties::editWire(nullptr, session, schematic, 0));
        QCOMPARE(schematic.wires[0].b, (Point{fromMm(5.08), 0}));

        // On the board: a footprint, a track, a via.
        Board& board = session.board;
        Footprint footprint = session.library.at("R_0603");
        footprint.reference = "R1";
        board.footprints.push_back(footprint);
        const int net = board.addNet("A");
        board.tracks.push_back({net, 0, {0, 0}, {fromMm(5), 0}, fromMm(0.2)});
        board.vias.push_back({net, {fromMm(5), 0}, fromMm(0.6), fromMm(0.3)});
        fill([](QDialog* dialog) {
            QCOMPARE(dialog->findChild<QTableWidget*>(QStringLiteral("pads"))->rowCount(), 2);
            dialog->findChild<QDoubleSpinBox*>(QStringLiteral("x"))->setValue(12.5);
            dialog->findChild<QCheckBox*>(QStringLiteral("locked"))->setChecked(true);
        });
        QVERIFY(properties::editFootprint(nullptr, session, 0));
        QCOMPARE(board.footprints[0].position.x, fromMm(12.5));
        QVERIFY(board.footprints[0].locked);
        fill([](QDialog* dialog) { dialog->findChild<QDoubleSpinBox*>(QStringLiteral("width"))->setValue(0.35); });
        QVERIFY(properties::editTrack(nullptr, session, 0));
        QCOMPARE(board.tracks[0].width, fromMm(0.35));
        fill([](QDialog* dialog) { dialog->findChild<QDoubleSpinBox*>(QStringLiteral("diameter"))->setValue(0.8); });
        QVERIFY(properties::editVia(nullptr, session, 0));
        QCOMPARE(board.vias[0].diameter, fromMm(0.8));
        // On a board of four layers a via can be told the layers it joins: a blind one, and back.
        board.copperLayers = 4;
        fill([](QDialog* dialog) {
            QCOMPARE(dialog->findChild<QComboBox*>(QStringLiteral("fromLayer"))->currentIndex(), 0);
            QCOMPARE(dialog->findChild<QComboBox*>(QStringLiteral("toLayer"))->currentIndex(), 3);
            dialog->findChild<QComboBox*>(QStringLiteral("toLayer"))->setCurrentIndex(1);
        });
        QVERIFY(properties::editVia(nullptr, session, 0));
        QVERIFY(!ctrleda::core::viaIsThrough(board, board.vias[0]));
        QCOMPARE(ctrleda::core::viaLastLayer(board, board.vias[0]), 1);
        fill([](QDialog* dialog) {
            QCOMPARE(dialog->findChild<QComboBox*>(QStringLiteral("toLayer"))->currentIndex(), 1);
            dialog->findChild<QComboBox*>(QStringLiteral("toLayer"))->setCurrentIndex(0);   // one layer only: refused
        });
        QVERIFY(!properties::editVia(nullptr, session, 0));
        fill([](QDialog* dialog) { dialog->findChild<QComboBox*>(QStringLiteral("toLayer"))->setCurrentIndex(3); });
        QVERIFY(properties::editVia(nullptr, session, 0));
        QVERIFY(ctrleda::core::viaIsThrough(board, board.vias[0]));
    }

    void theBoardHasAGridThatCanBeChosen() {
        MainWindow window;
        auto* menu = window.findChild<QMenu*>(QStringLiteral("gridMenu"));
        QVERIFY(menu);
        auto* view = window.findChild<BoardView*>();
        QVERIFY(view);
        // "Show Grid", a separator and one entry for each step.
        QCOMPARE(menu->actions().size(), qsizetype(BoardView::grids().size() + 2));
        for (QAction* action : menu->actions()) {
            if (action->data().toLongLong() == 1'270'000) action->trigger();
        }
        QCOMPARE(view->grid(), Coord{1'270'000});
        for (QAction* action : menu->actions()) {
            if (action->data().toLongLong() == 50'000) action->trigger();  // back, for the tests that follow
        }
        QCOMPARE(view->grid(), Coord{50'000});
    }

    void the3dViewIsTurnedSlidAndZoomedAsInCtrl3d() {
        ctrleda::mcp::Session session;
        session.board.setRectangularOutline(fromMm(40), fromMm(30));
        BoardView view(session);
        view.resize(800, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.set3d(true);
        const auto drag = [&](Qt::MouseButton button, Qt::KeyboardModifiers keys, QPoint by) {
            const QPoint from(400, 300);
            QTest::mousePress(&view, button, keys, from);
            QMouseEvent move(QEvent::MouseMove, QPointF(from + by), QPointF(view.mapToGlobal(from + by)), Qt::NoButton, button, keys);
            QCoreApplication::sendEvent(&view, &move);
            QTest::mouseRelease(&view, button, keys, from + by);
        };
        // The middle button turns: half a degree for each pixel.
        ctrleda::io::Camera before = view.camera();
        drag(Qt::MiddleButton, Qt::NoModifier, {40, 0});
        QCOMPARE(view.camera().yaw, before.yaw + 20.0);
        QCOMPARE(view.camera().target.x, before.target.x);
        // With Ctrl it slides the picture, and so does the right button alone.
        before = view.camera();
        drag(Qt::MiddleButton, Qt::ControlModifier, {50, 0});
        QCOMPARE(view.camera().yaw, before.yaw);
        QVERIFY(view.camera().target.x != before.target.x || view.camera().target.y != before.target.y);
        before = view.camera();
        drag(Qt::RightButton, Qt::NoModifier, {0, 40});
        QVERIFY(view.camera().target.x != before.target.x || view.camera().target.y != before.target.y);
        // With Shift it zooms.
        before = view.camera();
        drag(Qt::MiddleButton, Qt::ShiftModifier, {0, -30});
        QVERIFY(view.camera().scale > before.scale);
        QCOMPARE(view.camera().yaw, before.yaw);
        // The settings give the buttons other jobs and the turning another speed.
        Settings settings;
        settings.rotate = {Qt::RightButton, Qt::AltModifier};
        settings.rotateSpeed = 1.0;
        view.setNavigation(settings);
        before = view.camera();
        drag(Qt::RightButton, Qt::AltModifier, {10, 0});
        QCOMPARE(view.camera().yaw, before.yaw + 10.0);
    }

    void the3dViewTurnsAllTheWayIsCutAndSeenThrough() {
        ctrleda::mcp::Session session;
        session.board.setRectangularOutline(fromMm(40), fromMm(30));
        BoardView view(session);
        auto* bar = new View3dBar(&view);
        view.resize(800, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(!bar->isVisible());
        view.set3d(true);
        QVERIFY(bar->isVisible());
        const auto drag = [&](Qt::MouseButton button, QPoint by) {
            const QPoint from(400, 300);
            QTest::mousePress(&view, button, Qt::NoModifier, from);
            QMouseEvent move(QEvent::MouseMove, QPointF(from + by), QPointF(view.mapToGlobal(from + by)), Qt::NoButton, button, Qt::NoModifier);
            QCoreApplication::sendEvent(&view, &move);
            QTest::mouseRelease(&view, button, Qt::NoModifier, from + by);
        };
        // Over the top and on: from 50 degrees by 60 to 110, and upside down the hand still leads the picture.
        view.setViewAngle(0, 50);
        drag(Qt::MiddleButton, {0, 120});
        QCOMPARE(view.camera().pitch, 110.0);
        drag(Qt::MiddleButton, {20, 0});
        QCOMPARE(view.camera().yaw, -10.0);
        // All the way round it comes back.
        for (int i = 0; i < 6; ++i) drag(Qt::MiddleButton, {0, 120});
        QCOMPARE(view.camera().pitch, 110.0);
        // Seen on its edge the picture slides with the mouse, by as much as the mouse goes.
        view.setViewAngle(0, 0);
        const Vec3 corner{0, 0, 0};
        const Vec3 before = view.camera().project(corner);
        drag(Qt::RightButton, {30, 40});
        const Vec3 after = view.camera().project(corner);
        QVERIFY(std::abs(after.x - before.x - 30) < 1e-6 && std::abs(after.y - before.y - 40) < 1e-6);

        // The cut: on in the middle, another axis, another place, the other side.
        auto* cut = bar->findChild<QToolButton*>("view3dSection");
        cut->click();
        QVERIFY(view.section().on);
        QCOMPARE(view.section().at, 15.0);
        bar->findChild<QToolButton*>("sectionAxisX")->click();
        QCOMPARE(view.section().axis, 0);
        QCOMPARE(view.section().at, 20.0);
        bar->findChild<QSlider*>("sectionPlace")->setValue(250);
        QVERIFY(std::abs(view.section().at - 10) < 0.1);
        bar->findChild<QDoubleSpinBox*>("sectionAt")->setValue(12.5);
        QCOMPARE(view.section().at, 12.5);
        bar->findChild<QToolButton*>("sectionFlip")->click();
        QVERIFY(view.section().flip);
        view.setViewAngle(0, 90);
        view.fit();
        const auto on3d = [&](double x, double y) {
            const Vec3 p = view.camera().project({x, y, toMm(session.board.thickness)});
            return QPoint(static_cast<int>(p.x), static_cast<int>(p.y));
        };
        const auto pixel = [&](QPoint p) { return view.grab().toImage().pixelColor(p * view.devicePixelRatioF()); };
        QCOMPARE(pixel(on3d(5, 5)), pixel(QPoint(790, 590)));   // taken away
        QVERIFY(pixel(on3d(30, 5)) != pixel(QPoint(790, 590)));
        cut->click();
        QVERIFY(!view.section().on);
        QVERIFY(pixel(on3d(5, 5)) != pixel(QPoint(790, 590)));

        // Seen through: the board all the way is gone.
        bar->findChild<QToolButton*>("view3dTransparency")->click();
        auto* board = bar->findChild<QSlider*>("throughBoard");
        QVERIFY(board->isVisible());
        board->setValue(100);
        QCOMPARE(view.opacity().board, 0.0);
        QCOMPARE(pixel(on3d(30, 5)), pixel(QPoint(790, 590)));
        board->setValue(0);
        QVERIFY(pixel(on3d(30, 5)) != pixel(QPoint(790, 590)));
        view.set3d(false);
        QVERIFY(!bar->isVisible());
    }

    void aTabIsPulledOutIntoAWindowOfItsOwn() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* tabs = window.findChild<QTabWidget*>();
        QTabBar* bar = tabs->tabBar();
        const auto pull = [&](QWidget* from, QPoint start, QPoint by) {
            const auto send = [&](QEvent::Type type, QPoint at, Qt::MouseButton button, Qt::MouseButtons held) {
                QMouseEvent event(type, QPointF(at), QPointF(from->mapToGlobal(at)), button, held, Qt::NoModifier);
                QCoreApplication::sendEvent(from, &event);
            };
            send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
            send(QEvent::MouseMove, start + by / 2, Qt::NoButton, Qt::LeftButton);
            send(QEvent::MouseMove, start + by, Qt::NoButton, Qt::LeftButton);
            send(QEvent::MouseButtonRelease, start + by, Qt::LeftButton, Qt::NoButton);
        };
        QWidget* schematic = tabs->widget(1);
        // Along the bar nothing happens; away from it the page is a window there.
        pull(bar, bar->tabRect(1).center(), {30, 5});
        QCOMPARE(tabs->count(), 3);
        pull(bar, bar->tabRect(1).center(), {60, 300});
        QCOMPARE(tabs->count(), 2);
        QVERIFY(schematic->isWindow() && schematic->isVisible());
        QVERIFY(!QGuiApplication::overrideCursor());
        schematic->close();   // and back at its place
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(tabs->widget(1), schematic);

        QCOMPARE(tabs->currentWidget(), schematic);
        // On another monitor (run with two: QT_QPA_PLATFORM=offscreen:configfile=...) it fills that one.
        if (const QList<QScreen*> screens = QGuiApplication::screens(); screens.size() > 1) {
            const QScreen* other = screens[0] == window.screen() ? screens[1] : screens[0];
            const QPoint start = bar->tabRect(1).center();
            pull(bar, start, other->geometry().center() - bar->mapToGlobal(start));
            QVERIFY(schematic->isMaximized());
            QCOMPARE(schematic->screen(), other);
            QCOMPARE(tabs->currentWidget(), tabs->widget(0));   // the board stays in the main window
            schematic->close();
        }

        // From the tree of the project: 3D.
        auto* tree = window.findChild<QTreeWidget*>("sheetTree");
        QTreeWidgetItem* solid = nullptr;
        for (QTreeWidgetItemIterator it(tree); *it; ++it) if ((*it)->text(0) == QStringLiteral("3D")) solid = *it;
        QVERIFY(solid);
        tree->scrollToItem(solid);
        pull(tree->viewport(), tree->visualItemRect(solid).center(), {500, 60});
        auto* apart = window.findChild<BoardView*>("view3dWindow");
        QVERIFY(apart && apart->isVisible() && apart->is3d());
    }

    void anEnclosureOfTheLibraryTakesMoreBoards() {
        if (!QDir(CTRLEDA_EXAMPLES "/../libraries/Enclosures/packs").exists()) QSKIP("the enclosures are not here");
        QTemporaryDir folder;
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        ctrleda::mcp::Session& session = window.session();
        session.addLibraries(ctrleda::mcp::Session::readLibraryFolder(CTRLEDA_EXAMPLES "/../libraries/Enclosures"));
        session.board.setRectangularOutline(fromMm(50), fromMm(40));
        const QString main = folder.filePath("main.ctrlboard"), front = folder.filePath("front.ctrlboard");
        ctrleda::io::saveBoard(session.board, main.toStdString());
        QVERIFY(window.openQuietly(main));

        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("insertEnclosure");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("enclosureFilter")->setText("449-360-50");
            auto* list = dialog->findChild<QTreeWidget*>("enclosureList");
            QCOMPARE(list->topLevelItemCount(), 1);
            QCOMPARE(list->currentItem()->text(0), QStringLiteral("449-360-50"));
            auto* places = dialog->findChild<QComboBox*>("enclosurePlace");
            QCOMPARE(places->count(), 10);
            places->setCurrentIndex(1);
            if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) dialog->grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + "/insert-enclosure.png");
            dialog->accept();
        });
        window.findChild<QAction*>("cmd:Insert Enclosure...")->trigger();
        QCOMPARE(session.board.footprints.size(), std::size_t{1});
        QCOMPARE(session.board.footprints[0].place, 1);
        QCOMPARE(toMm(ctrleda::core::outlineSize(session.board.outline).height()), 85.6);

        // Another board, made for PCB4 before, is put there; this one moves to PCB1.
        ctrleda::io::saveBoard(ctrleda::core::boardForPlace(session.board, 0, 4, "main.ctrlboard"), front.toStdString());
        session.board.footprints[0].neighbours.push_back({"PCB4", "front.ctrlboard", nullptr});
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("enclosureBoards");
            QVERIFY(dialog);
            auto* list = dialog->findChild<QTreeWidget*>("boardPlaces");
            QCOMPARE(list->topLevelItemCount(), 10);
            list->setCurrentItem(list->topLevelItem(0));
            QVERIFY(!dialog->findChild<QPushButton*>("boardOpen")->isEnabled());
            dialog->findChild<QPushButton*>("boardHere")->click();
            QCOMPARE(session.board.footprints[0].place, 0);
            QVERIFY(session.board.footprints[0].neighbours[0].mesh);
            QCOMPARE(list->topLevelItem(4)->text(3), QStringLiteral("front.ctrlboard"));
            if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) dialog->grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + "/enclosure-boards.png");
            list->setCurrentItem(list->topLevelItem(4));
            window.findChild<QAction*>("cmd:Save")->trigger();
            dialog->findChild<QPushButton*>("boardOpen")->click();
        });
        window.findChild<QAction*>("cmd:Boards in the Enclosure...")->trigger();
        // The other board is open now and shows the first.
        QCOMPARE(toMm(ctrleda::core::outlineSize(session.board.outline).height()), 40.6);
        QCOMPARE(session.board.footprints[0].neighbours.size(), std::size_t{1});
        QVERIFY(session.board.footprints[0].neighbours[0].mesh);
    }

    void anEnclosureIsKeptWithItsConnectors() {
        if (!QDir(CTRLEDA_EXAMPLES "/../libraries/Enclosures/packs").exists()) QSKIP("the enclosures are not here");
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        ctrleda::mcp::Session& session = window.session();
        session.addLibraries(ctrleda::mcp::Session::readLibraryFolder(CTRLEDA_EXAMPLES "/../libraries/Enclosures"));
        session.board.setRectangularOutline(fromMm(50), fromMm(40));
        const auto insert = [&](const QString& name) {
            QTimer::singleShot(0, &window, [&window, name] {
                auto* dialog = window.findChild<QDialog*>("insertEnclosure");
                QVERIFY(dialog);
                dialog->findChild<QLineEdit*>("enclosureFilter")->setText(name);
                auto* list = dialog->findChild<QTreeWidget*>("enclosureList");
                QVERIFY(list->currentItem());
                QCOMPARE(list->currentItem()->data(0, Qt::UserRole).toString(), name);
                if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) dialog->grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + "/insert-" + name + ".png");
                dialog->accept();
            });
            window.findChild<QAction*>("cmd:Insert Enclosure...")->trigger();
        };
        insert("apra_449-340-40");
        const auto header = std::find_if(session.library.begin(), session.library.end(), [](const auto& part) { return part.first.starts_with("PinHeader_1x04"); });
        QVERIFY(header != session.library.end());
        ctrleda::core::Footprint plug = header->second;
        plug.reference = "J1";
        plug.position = ctrleda::core::footprintPoint(session.board.footprints[0], {fromMm(20), fromMm(10)});
        session.board.footprints.push_back(plug);
        session.notify();
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("keepEnclosure");
            QVERIFY(dialog);
            auto* list = dialog->findChild<QTreeWidget*>("fittingParts");
            QCOMPARE(list->topLevelItemCount(), 1);
            QCOMPARE(list->topLevelItem(0)->checkState(0), Qt::Checked);
            QCOMPARE(dialog->findChild<QLineEdit*>("enclosureName")->text(), QStringLiteral("apra_449-340-40_connectors"));
            if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) dialog->grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + "/keep-enclosure.png");
            dialog->accept();
        });
        window.findChild<QAction*>("cmd:Save the Enclosure with Its Connectors...")->trigger();
        QVERIFY(session.library.count("apra_449-340-40_connectors"));
        QVERIFY(QFile::exists(LibraryEditor::ownLibraryPath()));
        // On another board the plug comes along, at the same place, and stands in the schematic.
        session.board = ctrleda::core::Board();
        session.board.setRectangularOutline(fromMm(50), fromMm(40));
        insert("apra_449-340-40_connectors");
        QCOMPARE(session.board.footprints.size(), std::size_t{2});
        QCOMPARE(session.board.footprints[1].reference, std::string("J1"));
        QVERIFY(session.board.footprints[1].locked);
        QVERIFY(session.board.footprints[1].position == ctrleda::core::footprintPoint(session.board.footprints[0], {fromMm(20), fromMm(10)}));
        QVERIFY(session.board.footprints[0].model);
        QCOMPARE(session.board.schematic.symbols.size(), std::size_t{1});
        QFile::remove(LibraryEditor::ownLibraryPath());
    }

    void theSettingsHaveChaptersForTheMouseAndTheShortcuts() {
        Settings settings;
        const std::vector<SettingsDialog::Command> commands = {{QStringLiteral("Rotate"), QStringLiteral("Rotate"), QKeySequence(Qt::Key_R)},
                                                              {QStringLiteral("Delete"), QStringLiteral("Delete"), QKeySequence(Qt::Key_Delete)}};
        SettingsDialog dialog(settings, commands);
        // Keys as in KiCad: put into the table, kept on OK only; the rest goes back to what it came with.
        {
            SettingsDialog other(settings, {{"Flip / Mirror", "Flip / Mirror", QKeySequence(Qt::Key_B)}, {"Fit", "Fit", QKeySequence(Qt::Key_F)},
                                            {"Rotate", "Rotate", QKeySequence(Qt::Key_R)}});
            auto* preset = other.findChild<QComboBox*>("preset");
            QVERIFY(preset);
            emit preset->activated(1);
            const Settings chosen = other.settings();
            QCOMPARE(chosen.shortcuts.at("Flip / Mirror"), QKeySequence(Qt::Key_F));
            QCOMPARE(chosen.shortcuts.at("Fit"), QKeySequence(Qt::Key_Home));
            QVERIFY(!chosen.shortcuts.count("Rotate"));
            QVERIFY(other.findChild<QLabel*>("clash")->text().isEmpty());
            // Altium: keys pressed one after another; EAGLE: undo and redo on F9 and F10, no clash with the checks.
            QCOMPARE(preset->count(), 5);
            emit preset->activated(2);
            const Settings altium = other.settings();
            QCOMPARE(altium.shortcuts.at("Rotate"), QKeySequence(Qt::Key_Space));
            QCOMPARE(altium.shortcuts.at("Fit"), QKeySequence(Qt::Key_V, Qt::Key_F));
            QVERIFY(other.findChild<QLabel*>("clash")->text().isEmpty());
            emit preset->activated(3);
            const Settings eagle = other.settings();
            QCOMPARE(eagle.shortcuts.at("Fit"), QKeySequence(Qt::ALT | Qt::Key_F2));
            QVERIFY(!eagle.shortcuts.count("Rotate"));
            QVERIFY(other.findChild<QLabel*>("clash")->text().isEmpty());
        }
        // Appearance and language are its third chapter; another look is told at once and kept on OK.
        {
            QSignalSpy looks(&dialog, &SettingsDialog::appearanceChosen);
            dialog.showChapter(2);
            QCOMPARE(dialog.findChild<QListWidget*>("chapters")->currentRow(), 2);
            auto* scheme = dialog.findChild<QComboBox*>("scheme");
            QVERIFY(scheme && scheme->count() >= 2);
            const int other = scheme->currentIndex() == 0 ? 1 : 0;
            scheme->setCurrentIndex(other);
            emit scheme->activated(other);
            QCOMPARE(looks.count(), 1);
            QCOMPARE(dialog.settings().scheme, scheme->itemData(other).toString());
            QVERIFY(dialog.findChild<QComboBox*>("language")->count() >= 2);
            scheme->setCurrentIndex(scheme->findData(settings.scheme));
            dialog.showChapter(0);
        }
        QCOMPARE(dialog.findChild<QListWidget*>(QStringLiteral("chapters"))->count(), 6);
        // Saving: the copies of unsaved work every two minutes as it comes; 0 is never, and it is kept.
        {
            auto* autosave = dialog.findChild<QSpinBox*>(QStringLiteral("autosaveMinutes"));
            QVERIFY(autosave);
            QCOMPARE(autosave->value(), Settings{}.autosaveMinutes);
            QCOMPARE(Settings{}.autosaveMinutes, 2);
            autosave->setValue(0);
            QCOMPARE(dialog.settings().autosaveMinutes, 0);
            Settings copy;
            QVERIFY(Settings::fromJson(dialog.settings().toJson(), copy) && copy.autosaveMinutes == 0);
            autosave->setValue(settings.autosaveMinutes);
        }
        // Nothing touched: nothing to keep.
        QVERIFY(dialog.settings().shortcuts.empty());
        QVERIFY(dialog.settings().rotate == settings.rotate);
        auto* keys = dialog.findChild<QTableWidget*>(QStringLiteral("shortcuts"));
        qobject_cast<QKeySequenceEdit*>(keys->cellWidget(0, 1))->setKeySequence(QKeySequence(Qt::Key_Delete));
        // The same keys twice are pointed out.
        QVERIFY(!dialog.findChild<QLabel*>(QStringLiteral("clash"))->text().isEmpty());
        dialog.findChild<QComboBox*>(QStringLiteral("modifier0"))->setCurrentIndex(3);
        dialog.findChild<QSpinBox*>(QStringLiteral("wheelStep"))->setValue(25);
        const Settings changed = dialog.settings();
        QCOMPARE(changed.shortcuts.size(), std::size_t{1});
        QCOMPARE(changed.shortcuts.at(QStringLiteral("Rotate")), QKeySequence(Qt::Key_Delete));
        QCOMPARE(changed.rotate.modifier, Qt::AltModifier);
        QCOMPARE(changed.wheelStep, 25);

        // Every command of the menus can be given keys.
        MainWindow window;
        int named = 0;
        for (QAction* action : window.findChildren<QAction*>()) named += action->objectName().startsWith(QStringLiteral("cmd:")) ? 1 : 0;
        QVERIFY(named >= 45);
        QVERIFY(window.findChild<QAction*>(QStringLiteral("cmd:Settings...")));
    }

    void pagesGoIntoWindowsOfTheirOwnAndBack() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* tabs = window.findChild<QTabWidget*>();
        QCOMPARE(tabs->count(), 3);
        auto* schematic = window.findChild<SchematicView*>();
        QWidget* page = schematic->parentWidget();
        window.findChild<QAction*>(QStringLiteral("cmd:Schematic in Its Own Window"))->trigger();
        QCOMPARE(tabs->count(), 2);
        QVERIFY(page->isWindow());
        QVERIFY(page->isVisible());
        // The commands of the menus are there too, so their keys work in that window.
        QVERIFY(page->actions().contains(window.findChild<QAction*>(QStringLiteral("cmd:Rotate"))));
        // Closing the window puts the page back where it was, between the board and the library.
        page->close();
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(tabs->indexOf(page), 1);
        QVERIFY(!page->isWindow());

        // The 3D picture in a window of its own follows the board.
        window.findChild<QAction*>(QStringLiteral("cmd:3D in Its Own Window"))->trigger();
        auto* solid = window.findChild<BoardView*>(QStringLiteral("view3dWindow"));
        QVERIFY(solid);
        QVERIFY(solid->isWindow());
        QVERIFY(solid->is3d());
        // The commands answer to their keys in that window and work on what is selected there.
        QAction* rotate = window.findChild<QAction*>(QStringLiteral("cmd:Rotate"));
        QVERIFY(solid->actions().contains(rotate));
        {
            Footprint part = window.session().library.at("R_0603");
            part.reference = "R77";
            part.position = {fromMm(5), fromMm(5)};
            window.session().board.footprints.push_back(part);
            window.session().notify();
            const std::size_t index = window.session().board.footprints.size() - 1;
            window.boardView()->select({});
            solid->select({BoardView::Selection::Kind::Footprint, static_cast<int>(index)});
            // The window gets the keys (told here by hand: the test screen does not hand windows the keys).
            QEvent gotKeys(QEvent::WindowActivate);
            QApplication::sendEvent(solid, &gotKeys);
            rotate->trigger();
            QCOMPARE(window.session().board.footprints[index].rotation, 90.0);
            // Back in the main window the same key works on the selection there: nothing is selected, nothing turns.
            QEvent lostKeys(QEvent::WindowDeactivate);
            QApplication::sendEvent(solid, &lostKeys);
            rotate->trigger();
            QCOMPARE(window.session().board.footprints[index].rotation, 90.0);
        }
        window.findChild<QAction*>(QStringLiteral("cmd:All Windows Back into One"))->trigger();
        QVERIFY(!solid->isVisible());
    }

    void theUnitsOfAPartArePlacedOneAfterTheOther() {
        ctrleda::mcp::Session session;
        Schematic& schematic = session.board.schematic;
        // Two gates in one package: pins 1, 2 and 3, 4.
        SymbolDef gates;
        gates.name = "GATES";
        gates.units = 2;
        for (int unit = 1; unit <= 2; ++unit) {
            SymbolPin in, out;
            in.number = std::to_string(2 * unit - 1);
            in.at = {-2 * kSchematicGrid, 0};
            in.unit = unit;
            out.number = std::to_string(2 * unit);
            out.at = {2 * kSchematicGrid, 0};
            out.angle = 180;
            out.unit = unit;
            gates.pins.push_back(in);
            gates.pins.push_back(out);
        }
        SchematicView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.startPlacing(gates);
        for (int i = 0; i < 3; ++i) {
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(200 + 200 * i, 300));
        }
        QCOMPARE(schematic.symbols.size(), std::size_t{3});
        // U1A, U1B, and with the package full a new one: U2A.
        QCOMPARE(QString::fromStdString(referenceText(schematic.symbols[0])), QStringLiteral("U1A"));
        QCOMPARE(QString::fromStdString(referenceText(schematic.symbols[1])), QStringLiteral("U1B"));
        QCOMPARE(QString::fromStdString(referenceText(schematic.symbols[2])), QStringLiteral("U2A"));
        QCOMPARE(schematic.symbols[1].symbol.pins.size(), std::size_t{2});
        QCOMPARE(QString::fromStdString(schematic.symbols[1].symbol.pins[0].number), QStringLiteral("3"));
        for (const SchProblem& problem : findSchematicNets(schematic).problems) {
            QVERIFY(problem.type != "duplicate_reference");
        }
    }

    void everyDrawingLayerHasARowOfItsOwn() {
        const std::vector<BoardView::DrawRow>& rows = BoardView::drawRows();
        QStringList names;
        for (const BoardView::DrawRow& row : rows) names << BoardView::drawRowName(row);
        for (const char* name : {"F.SilkS", "B.SilkS", "F.Fab", "B.Fab", "F.CrtYd", "B.CrtYd", "F.Adhes", "B.Adhes", "F.Paste", "B.Paste",
                                 "F.Mask", "B.Mask", "Dwgs.User", "Cmts.User", "Eco1.User", "Eco2.User", "Edge.Cuts", "Margin"}) {
            QVERIFY2(names.contains(QString::fromLatin1(name)), name);
        }
        ctrleda::mcp::Session session;
        BoardView view(session);
        // Paste and mask openings would cover the pads: off until asked for; the rest is shown.
        QVERIFY(!view.drawRowVisible(names.indexOf(QStringLiteral("F.Paste"))));
        QVERIFY(!view.drawRowVisible(names.indexOf(QStringLiteral("B.Mask"))));
        QVERIFY(view.drawRowVisible(names.indexOf(QStringLiteral("Cmts.User"))));
        view.setDrawRowVisible(names.indexOf(QStringLiteral("F.Paste")), true);
        QVERIFY(view.drawRowVisible(names.indexOf(QStringLiteral("F.Paste"))));
        QVERIFY(!view.drawRowVisible(names.indexOf(QStringLiteral("B.Paste"))));
        // With the mask layer on, the openings around the pads are drawn: the picture changes around a pad.
        {
            ctrleda::mcp::Session drawn;
            drawn.board = sample();
            BoardView shown(drawn);
            shown.resize(900, 600);
            shown.show();
            QVERIFY(QTest::qWaitForWindowExposed(&shown));
            const QImage without = shown.grab().toImage();
            shown.setDrawRowVisible(names.indexOf(QStringLiteral("F.Mask")), true);
            const QImage with = shown.grab().toImage();
            QVERIFY(without != with);
            // A pad that says "no paste" has no opening on the paste layer: the picture with paste on is as without.
            for (Footprint& footprint : drawn.board.footprints) {
                for (Pad& pad : footprint.pads) pad.noPaste = true;
            }
            shown.setDrawRowVisible(names.indexOf(QStringLiteral("F.Mask")), false);
            shown.setDrawRowVisible(names.indexOf(QStringLiteral("F.Paste")), true);
            shown.boardChanged();
            QVERIFY(shown.grab().toImage() == without);
        }
    }

    void aTrackDrawnByHandGoesAroundWhatIsInItsWay() {
        ctrleda::mcp::Session session;
        session.board = sample();
        Board& board = session.board;
        // A track of another net stands across the way from R1 pad 2 (8.8, 10) to R2 pad 1 (21.2, 10).
        const int other = board.addNet("OTHER");
        board.tracks.push_back({other, 0, {fromMm(15), fromMm(7)}, {fromMm(15), fromMm(13)}, fromMm(0.3)});
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.setTool(BoardView::Tool::Route);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8.8, 10));
        QTest::mouseMove(&view, at(view, 21.2, 10));
        // One click on the pad at the other side: the track is laid around the one in its way.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 21.2, 10));
        QVERIFY(board.tracks.size() >= 4);
        QCOMPARE(board.tracks.back().b, (Point{fromMm(21.2), fromMm(10)}));
        QVERIFY(findAirwires(board).empty());
        for (const ctrleda::drc::Violation& violation : ctrleda::drc::check(board).violations) {
            QVERIFY2(violation.type != "clearance" && violation.type != "short", violation.message.c_str());
        }
        QCOMPARE(session.undoStack.size(), std::size_t{1});  // one step to take back

        // Switched off, the track goes straight as it is drawn, rules or not.
        session.undo();
        view.boardChanged();
        view.setWalkAround(false);
        const std::size_t before = session.board.tracks.size();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8.8, 10));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 21.2, 10));
        QCOMPARE(session.board.tracks.size(), before + 1);
    }

    void aDifferentialPairIsRoutedFromItsPadsByTheProgram() {
        MainWindow window;
        Board board;
        board.setRectangularOutline(fromMm(40), fromMm(20));
        const int plus = board.addNet("CLK_P"), minus = board.addNet("CLK_N");
        board.rules.diffPairGap = fromMm(0.2);
        for (const auto& [name, x] : std::vector<std::pair<std::string, double>>{{"J1", 6}, {"J2", 34}}) {
            Footprint part;
            part.reference = name;
            part.position = {fromMm(x), fromMm(10)};
            for (int i = 0; i < 2; ++i) {
                Pad pad;
                pad.name = std::to_string(i + 1);
                pad.offset = {0, fromMm(i == 0 ? 0.4 : -0.4)};
                pad.width = pad.height = fromMm(0.35);
                pad.net = i == 0 ? plus : minus;
                part.pads.push_back(pad);
            }
            board.footprints.push_back(part);
        }
        window.session().board = board;
        window.session().notify();
        window.resize(1300, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QAction* action = window.findChild<QAction*>("cmd:Route Differential Pair Automatically...");
        QVERIFY(action);
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("autoroutePair");
            QVERIFY(dialog);
            QCOMPARE(dialog->findChild<QComboBox*>("pair")->currentText(), QStringLiteral("CLK"));
            dialog->accept();
        });
        action->trigger();
        const Board& routed = window.session().board;
        QVERIFY(routed.tracks.size() >= 2);
        QVERIFY(findAirwires(routed).empty());
        // One step back takes all of it away.
        QVERIFY(window.session().undo());
        QVERIFY(window.session().board.tracks.empty());
    }

    void stairsOfTracksAreStraightened() {
        MainWindow window;
        Board board;
        board.setRectangularOutline(fromMm(30), fromMm(20));
        const int net = board.addNet("A");
        // A stair from (2, 2) to (20, 11): little steps of 1 mm across and 0.5 mm up.
        Point at{fromMm(2), fromMm(2)};
        for (int k = 0; k < 18; ++k) {
            const Point across{at.x + fromMm(1), at.y};
            const Point up{across.x, across.y + fromMm(0.5)};
            board.tracks.push_back({net, 0, at, across, fromMm(0.25)});
            board.tracks.push_back({net, 0, across, up, fromMm(0.25)});
            at = up;
        }
        window.session().board = board;
        window.session().notify();
        window.findChild<QAction*>("cmd:Straighten Tracks")->trigger();
        QVERIFY(window.session().board.tracks.size() < 4);
        // The ends stay where they were.
        const auto has = [&](Point p) {
            return std::any_of(window.session().board.tracks.begin(), window.session().board.tracks.end(), [&](const Track& t) { return t.a == p || t.b == p; });
        };
        QVERIFY(has({fromMm(2), fromMm(2)}));
        QVERIFY(has({fromMm(20), fromMm(11)}));
        // Once more: nothing left to do, and the board stays.
        const std::size_t now = window.session().board.tracks.size();
        window.findChild<QAction*>("cmd:Straighten Tracks")->trigger();
        QCOMPARE(window.session().board.tracks.size(), now);
    }

    void theSelectedPartIsFannedOut() {
        MainWindow window;
        Board board;
        board.setRectangularOutline(fromMm(20), fromMm(20));
        board.rules.clearance = fromMm(0.1);
        board.rules.viaDiameter = fromMm(0.4);
        board.rules.viaDrill = fromMm(0.2);
        Footprint bga;
        bga.reference = "U1";
        bga.position = {fromMm(10), fromMm(10)};
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                Pad pad;
                pad.name = std::to_string(i * 4 + j + 1);
                pad.shape = PadShape::Circle;
                pad.width = pad.height = fromMm(0.4);
                pad.offset = {fromMm((i - 1.5) * 0.8), fromMm((j - 1.5) * 0.8)};
                pad.net = board.addNet("N" + pad.name);
                bga.pads.push_back(pad);
            }
        }
        board.footprints.push_back(bga);
        window.session().board = board;
        window.session().notify();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QAction* action = window.findChild<QAction*>("cmd:Fan Out Selected Part");
        QVERIFY(action);
        action->trigger();   // nothing selected: nothing happens
        QVERIFY(window.session().board.vias.empty());
        window.boardView()->select({BoardView::Selection::Kind::Footprint, 0});
        // The window asks how: as it comes, dog bones for the inner 2 x 2.
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog && dialog->objectName() == "fanout");
            QCOMPARE(dialog->findChild<QSpinBox*>("outerRings")->value(), 1);
            QVERIFY(!dialog->findChild<QCheckBox*>("microVias")->isEnabled());   // two layers, no micro vias in the rules
            dialog->accept();
        });
        action->trigger();
        QCOMPARE(window.session().board.vias.size(), std::size_t{4});   // the inner 2 x 2
        QCOMPARE(window.session().board.tracks.size(), std::size_t{4});
        QVERIFY(window.session().undo());
        QVERIFY(window.session().board.vias.empty());
        // Every ball with a via in it: sixteen vias, no tracks.
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QSpinBox*>("outerRings")->setValue(0);
            dialog->findChild<QCheckBox*>("viaInPad")->setChecked(true);
            dialog->accept();
        });
        action->trigger();
        QCOMPARE(window.session().board.vias.size(), std::size_t{16});
        QVERIFY(window.session().board.tracks.empty());
        // Cancel lays nothing.
        QVERIFY(window.session().undo());
        QTimer::singleShot(0, [] { qobject_cast<QDialog*>(QApplication::activeModalWidget())->reject(); });
        action->trigger();
        QVERIFY(window.session().board.vias.empty());
    }

    void aLaidTrackIsDraggedAcrossItselfWithTheMouse() {
        MainWindow window;
        Board board;
        board.setRectangularOutline(fromMm(40), fromMm(30));
        const int a = board.addNet("A");
        for (const auto& [name, x] : std::vector<std::pair<std::string, double>>{{"TP1", 5}, {"TP2", 30}}) {
            Footprint point;
            point.reference = name;
            point.position = {fromMm(x), fromMm(10)};
            Pad pad;
            pad.name = "1";
            pad.width = pad.height = fromMm(0.6);
            pad.net = a;
            point.pads.push_back(pad);
            board.footprints.push_back(point);
        }
        board.tracks.push_back({a, 0, {fromMm(5), fromMm(10)}, {fromMm(30), fromMm(10)}, fromMm(0.25)});
        window.session().board = board;
        window.session().notify();
        window.resize(1300, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        BoardView& view = *window.boardView();
        view.fit();
        // The drag goes by whole pixels: zoomed in until a pixel is far less than the 0.05 mm grid, so that
        // 3 mm in pixels is 3 mm on the board, whatever size the window takes on this system.
        const auto pixelsPerMm = [&] { return view.toScreen({fromMm(17), fromMm(10)}).y() - view.toScreen({fromMm(17), fromMm(11)}).y(); };
        for (int i = 0; i < 40 && pixelsPerMm() < 60; ++i) {
            const QPointF middle = view.toScreen({fromMm(17), fromMm(11.5)});
            QWheelEvent wheel(middle, view.mapToGlobal(middle), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(&view, &wheel);
        }
        QVERIFY(pixelsPerMm() >= 60);
        const QPoint press = at(view, 17, 10);
        const int up = static_cast<int>(std::lround(3 * pixelsPerMm()));
        QTest::mousePress(&view, Qt::LeftButton, {}, press);
        QTest::mouseMove(&view, press - QPoint(0, up / 3));
        QTest::mouseMove(&view, press - QPoint(0, up));
        QTest::mouseRelease(&view, Qt::LeftButton, {}, press - QPoint(0, up));
        const Board& after = window.session().board;
        // Up by 3 mm, with a bend at each pad; still one net with nothing open.
        QCOMPARE(after.tracks.size(), std::size_t{3});
        QCOMPARE(after.tracks.back().a.y, fromMm(13));
        QCOMPARE(after.tracks.back().b.y, fromMm(13));
        QVERIFY(findAirwires(after).empty());
        QVERIFY(window.session().undo());
        QCOMPARE(window.session().board.tracks.size(), std::size_t{1});
    }

    void aTrackDrawnByHandPushesOtherTracksAside() {
        ctrleda::mcp::Session session;
        session.board = sample();
        Board& board = session.board;
        // A track of another net hangs down into the way right of R1 pad 2 (8.8, 10): along it a little above.
        const int other = board.addNet("OTHER");
        board.tracks.push_back({other, 0, {fromMm(12), fromMm(16)}, {fromMm(12), fromMm(10.35)}, fromMm(0.25)});
        board.tracks.push_back({other, 0, {fromMm(12), fromMm(10.35)}, {fromMm(18), fromMm(10.35)}, fromMm(0.25)});
        board.tracks.push_back({other, 0, {fromMm(18), fromMm(10.35)}, {fromMm(18), fromMm(16)}, fromMm(0.25)});
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(view.shoveTracks());   // on unless switched off
        view.setTool(BoardView::Tool::Route);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8.8, 10));
        QTest::mouseMove(&view, at(view, 15, 10));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 15, 10));
        // The new track goes straight; OTHER is bent up out of its way, in one piece from end to end.
        QCOMPARE(board.tracks.back().a, (Point{fromMm(8.8), fromMm(10)}));
        QCOMPARE(board.tracks.back().b, (Point{fromMm(15), fromMm(10)}));
        int pieces = 0;
        for (const Track& t : board.tracks) {
            if (t.net != other) continue;
            ++pieces;
            QVERIFY(std::min(t.a.y, t.b.y) >= fromMm(10.35) - 10);
        }
        QVERIFY(pieces > 3);
        for (const ctrleda::drc::Violation& violation : ctrleda::drc::check(board).violations) {
            QVERIFY2(violation.type != "clearance" && violation.type != "short", violation.message.c_str());
        }
        QCOMPARE(session.undoStack.size(), std::size_t{1});   // the push and the track are one step back
        session.undo();
        QCOMPARE(session.board.tracks.size(), std::size_t{3});
    }

    void aPairPushesTracksAsideAndACornerIsDragged() {
        // The pair of aDifferentialPairIsLaidInOneStroke, with a track of another net bent down close above its way.
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(40), fromMm(20));
        const int p = board.addNet("USB_DP"), n = board.addNet("USB_DM"), other = board.addNet("OTHER");
        board.rules.clearance = fromMm(0.15);
        board.rules.diffPairGap = fromMm(0.15);
        board.rules.trackWidth = fromMm(0.2);
        Footprint footprint;
        footprint.reference = "J1";
        footprint.position = {fromMm(8), fromMm(6)};
        Pad plus;
        plus.name = "1";
        plus.offset = {0, fromMm(0.5)};
        plus.width = plus.height = fromMm(0.5);
        plus.net = p;
        Pad minus = plus;
        minus.name = "2";
        minus.offset = {0, -fromMm(0.5)};
        minus.net = n;
        footprint.pads = {plus, minus};
        board.footprints.push_back(footprint);
        board.tracks.push_back({other, 0, {fromMm(11), fromMm(14)}, {fromMm(11), fromMm(6.45)}, fromMm(0.2)});
        board.tracks.push_back({other, 0, {fromMm(11), fromMm(6.45)}, {fromMm(14), fromMm(6.45)}, fromMm(0.2)});
        board.tracks.push_back({other, 0, {fromMm(14), fromMm(6.45)}, {fromMm(14), fromMm(14)}, fromMm(0.2)});
        const std::vector<Track> before = board.tracks;
        BoardView view(session);
        view.resize(1000, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.activateWindow();
        view.setFocus();
        view.setTool(BoardView::Tool::Pair);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 6.5));
        QVERIFY(view.layingPair());
        QTest::mouseMove(&view, at(view, 18, 6));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(view, 18, 6));
        // OTHER went up out of the way of both tracks; nothing breaks the clearance.
        Coord lowest = fromMm(100);
        for (const Track& t : board.tracks) {
            if (t.net == other) lowest = std::min({lowest, t.a.y, t.b.y});
        }
        QVERIFY(lowest > fromMm(6.5));
        QVERIFY(std::count_if(board.tracks.begin(), board.tracks.end(), [&](const Track& t) { return t.net == p || t.net == n; }) == 4);
        for (const ctrleda::drc::Violation& violation : ctrleda::drc::check(board).violations) {
            QVERIFY2(violation.type != "clearance" && violation.type != "short", violation.message.c_str());
        }
        // The corner taken back: OTHER is where it was.
        QTest::keyClick(&view, Qt::Key_Backspace);
        QCOMPARE(board.tracks.size(), before.size());
        for (std::size_t i = 0; i < before.size(); ++i) QCOMPARE(board.tracks[i].b, before[i].b);
        QTest::keyClick(&view, Qt::Key_Escape);
        QVERIFY(!view.layingPair());

        // OTHER's lower left corner is taken and dragged 2 mm right and 2 mm up: both its tracks follow,
        // along the eight directions, in one step back.
        view.setTool(BoardView::Tool::Select);
        const std::size_t steps = session.undoStack.size();
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, at(view, 11, 6.45));
        QTest::mouseMove(&view, at(view, 12, 7.5));
        QTest::mouseMove(&view, at(view, 13, 8.45));
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at(view, 13, 8.45));
        bool atCorner = false;
        int pieces = 0;
        for (const Track& t : board.tracks) {
            if (t.net != other) continue;
            ++pieces;
            const Coord dx = std::abs(t.b.x - t.a.x), dy = std::abs(t.b.y - t.a.y);
            QVERIFY(dx == 0 || dy == 0 || std::abs(dx - dy) < 10);
            atCorner = atCorner || std::abs(t.b.x - fromMm(13)) < fromMm(0.06) && std::abs(t.b.y - fromMm(8.45)) < fromMm(0.06);
        }
        QVERIFY(atCorner);
        QVERIFY(pieces >= 4);
        QCOMPARE(session.undoStack.size(), steps + 1);
    }

    void blindViasAreNamedInTheBoardSetup() {
        Board board;
        board.copperLayers = 4;
        board.rules.viaSpans = {{0, 1}};
        BoardSetup setup(board);
        auto* spans = setup.findChild<QLineEdit*>("via_spans");
        QVERIFY(spans);
        QCOMPARE(spans->text(), QStringLiteral("1-2"));
        spans->setText(QStringLiteral("1-2, 3-2 ,2-3"));
        QString problem;
        Rules rules = setup.rules(&problem);
        QVERIFY(problem.isEmpty());
        QVERIFY((rules.viaSpans == std::vector<std::pair<int, int>>{{0, 1}, {1, 2}}));
        spans->setText(QStringLiteral("1-4"));   // a through via
        setup.rules(&problem);
        QVERIFY(!problem.isEmpty());
        problem.clear();
        spans->setText(QStringLiteral("2-5"));   // beyond the board
        setup.rules(&problem);
        QVERIFY(!problem.isEmpty());
        problem.clear();
        spans->clear();
        rules = setup.rules(&problem);
        QVERIFY(problem.isEmpty() && rules.viaSpans.empty());
    }

    void aUnitIsSwitchedAndTextsAreTurnedInTheProperties() {
        ctrleda::mcp::Session session;
        Schematic& schematic = session.board.schematic;
        SymbolDef gates;
        gates.name = "GATES2";
        gates.units = 2;
        for (int unit = 1; unit <= 2; ++unit) {
            SymbolPin pin;
            pin.number = std::to_string(unit);
            pin.unit = unit;
            gates.pins.push_back(pin);
        }
        session.symbols["GATES2"] = gates;
        SchSymbol part = makeSchSymbol(schematic, gates, 1);
        part.position = {fromMm(25.4), fromMm(25.4)};
        schematic.symbols.push_back(part);
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto* unit = dialog->findChild<QComboBox*>(QStringLiteral("unit"));
            QVERIFY(unit->isEnabled());
            QCOMPARE(unit->count(), 2);
            QCOMPARE(unit->itemText(1), QStringLiteral("U1B"));
            unit->setCurrentIndex(1);
            dialog->findChild<QCheckBox*>(QStringLiteral("valueUpright"))->setChecked(true);
            dialog->accept();
        });
        QVERIFY(properties::editSymbol(nullptr, session, schematic, 0));
        QCOMPARE(schematic.symbols[0].unit, 2);
        QCOMPARE(QString::fromStdString(schematic.symbols[0].symbol.pins[0].number), QStringLiteral("2"));
        QVERIFY(schematic.symbols[0].valueUpright);

        // R turns a selected reference upwards; it is drawn turned and kept in the file.
        schematic.symbols[0].value = "74HC00";
        SchematicView view(session);
        view.select({SchematicView::Selection::Kind::Reference, 0});
        view.rotateSelected();
        QVERIFY(schematic.symbols[0].referenceUpright);
        QVERIFY(QString::fromStdString(ctrleda::io::renderSchematicSvg(schematic)).contains(QStringLiteral("rotate(-90")));
        const Board back = ctrleda::io::readBoard(ctrleda::io::writeBoard(session.board));
        QVERIFY(back.schematic.symbols[0].referenceUpright);
        QVERIFY(back.schematic.symbols[0].valueUpright);
    }

    void theCursorPlaceIsShownInTheChosenUnit() {
        MainWindow window;
        window.setUnits("mm");
        auto* view = window.findChild<BoardView*>();
        QVERIFY(view);
        emit view->cursorMoved(25.4, 2.54);
        QCOMPARE(window.positionLabel()->text(), QString("X 25.40  Y 2.54 mm"));
        window.setUnits("mil");
        emit view->cursorMoved(25.4, 2.54);
        QCOMPARE(window.positionLabel()->text(), QString("X 1000.0  Y 100.0 mil"));
        window.setUnits("in");
        emit view->cursorMoved(25.4, 2.54);
        QCOMPARE(window.positionLabel()->text(), QString("X 1.0000  Y 0.1000 in"));
        auto* menu = window.findChild<QMenu*>("unitsMenu");
        QVERIFY(menu);
        QVERIFY(menu->actions()[2]->isChecked());
        window.setUnits("mm");
    }

    // The keys are those of KiCad from the start: F to the other side, Home the whole board, F the rest of a track.
    void theKeysAreThoseOfKicadFromTheStart() {
        const Settings before = Settings::load();
        Settings plain = before;
        plain.shortcuts.clear();
        plain.save();
        const auto restore = qScopeGuard([&] { before.save(); });
        MainWindow window;
        Board& board = window.session().board;
        board = Board{};
        board.setRectangularOutline(fromMm(40), fromMm(30));
        const int net = board.addNet("A");
        for (int i = 0; i < 2; ++i) {
            Footprint part = basicFootprints().at("R_0603");
            part.reference = "R" + std::to_string(i + 1);
            part.position = {fromMm(10 + 15 * i), fromMm(15)};
            part.pads[static_cast<std::size_t>(1 - i)].net = net;
            board.footprints.push_back(part);
        }
        window.session().notify();
        window.resize(1300, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.activateWindow();
        BoardView* view = window.findChild<BoardView*>();
        view->setFocus();
        QTRY_VERIFY(view->hasFocus());
        view->select({BoardView::Selection::Kind::Footprint, 0});
        QTest::keyClick(view, Qt::Key_F);
        QCOMPARE(board.footprints[0].side, Side::Back);
        QTest::keyClick(view, Qt::Key_F);
        QCOMPARE(board.footprints[0].side, Side::Front);
        const auto key = [&](const char* name) { return window.findChild<QAction*>(QStringLiteral("cmd:") + QString::fromUtf8(name))->shortcut(); };
        QCOMPARE(key("Fit"), QKeySequence(Qt::Key_Home));
        QCOMPARE(key("3D"), QKeySequence(Qt::ALT | Qt::Key_3));
        // While a track is drawn F lays the rest of it and turns nothing over.
        view->select({});
        view->setTool(BoardView::Tool::Route);
        const Point from = padPosition(board.footprints[0], board.footprints[0].pads[1]);
        const QPoint at = view->toScreen(from).toPoint();
        QTest::mouseClick(view, Qt::LeftButton, {}, at);
        QVERIFY(view->isRouting());
        QTest::mouseMove(view, at + QPoint(30, 0));
        QTest::keyClick(view, Qt::Key_F);
        QVERIFY(!view->isRouting());
        QVERIFY(!board.tracks.empty());
        QVERIFY(findAirwires(board).empty());
        QCOMPARE(board.footprints[0].side, Side::Front);
    }

    void theKeysOfTheSchematicToolsCanBeChanged() {
        MainWindow window;
        QAction* bus = window.findChild<QAction*>("cmd:Schematic tool: sch-bus");
        QVERIFY(bus);
        QCOMPARE(bus->shortcut(), QKeySequence(Qt::Key_B));
        QCOMPARE(bus->property("defaultShortcuts").value<QList<QKeySequence>>().value(0), QKeySequence(Qt::Key_B));
        Settings settings = Settings::load();
        const Settings before = settings;
        settings.shortcuts[QStringLiteral("Schematic tool: sch-bus")] = QKeySequence(Qt::Key_U);
        settings.save();
        window.applySettings();
        QCOMPARE(bus->shortcut(), QKeySequence(Qt::Key_U));
        before.save();
        window.applySettings();
        QCOMPARE(bus->shortcut(), QKeySequence(Qt::Key_B));
    }

    void theAutorouterRunsBesideTheWindow() {
        MainWindow window;
        window.session().board = sample();
        window.session().board.tracks.clear();
        window.session().board.vias.clear();
        window.session().notify();
        QVERIFY(!ctrleda::core::findAirwires(window.session().board).empty());
        QAction* route = window.findChild<QAction*>("cmd:Autoroute");
        QVERIFY(route);
        route->trigger();  // comes back when the thread of the router is done
        QVERIFY(ctrleda::core::findAirwires(window.session().board).empty());
        QVERIFY(!window.session().board.tracks.empty());
        QVERIFY(window.session().undo());
        QVERIFY(window.session().board.tracks.empty());
    }

    void theAutorouterShowsItsTracksAndHowFarItIsAsItGoes() {
        // As Eagle did: while the router works, the tracks it has laid are on the board and the window says
        // how many of the connections are made, in per cent. Stopped, it keeps what it has; undone, all goes.
        MainWindow window;
        window.resize(1200, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(window.openFile(QStringLiteral(CTRLEDA_EXAMPLES "/drony/openesc-20x20.ctrlboard")));
        window.session().board.tracks.clear();
        window.session().board.vias.clear();
        window.session().notify();
        std::size_t seen = 0;
        QString label;
        QElapsedTimer clock, stopped;
        clock.start();
        QTimer watch;
        QObject::connect(&watch, &QTimer::timeout, &window, [&] {
            if (auto* dialog = window.findChild<QProgressDialog*>(QStringLiteral("autorouteProgress")); dialog && dialog->isVisible()) {
                seen = std::max(seen, window.session().board.tracks.size());
                if (dialog->labelText().contains(QLatin1Char('%'))) label = dialog->labelText();
                // Stop: what is routed stays. Asked once some tracks are seen, on a slow machine later.
                if ((clock.elapsed() > 4000 && seen > 0) || clock.elapsed() > 20000) {
                    if (!dialog->wasCanceled()) {
                        stopped.start();
                        dialog->cancel();
                    }
                }
            }
        });
        watch.start(10);
        window.findChild<QAction*>(QStringLiteral("cmd:Autoroute"))->trigger();
        watch.stop();
        QVERIFY2(stopped.isValid() && stopped.elapsed() < 8000, "Stop was not felt soon");
        QVERIFY2(seen > 0, "no tracks were shown while routing");
        QVERIFY2(label.contains(QLatin1Char('%')), qPrintable(label));
        QVERIFY(!window.session().board.tracks.empty());
        QVERIFY(window.session().undo());
        QVERIFY(window.session().board.tracks.empty());
    }

    void theBoardHasItsToolsDownTheLeftSide() {
        MainWindow window;
        auto* bar = window.findChild<QToolBar*>(QStringLiteral("boardTools"));
        QVERIFY(bar);
        QCOMPARE(bar->orientation(), Qt::Vertical);
        int tools = 0;
        for (QAction* action : bar->actions()) tools += action->isSeparator() ? 0 : 1;
        QCOMPARE(tools, 20);  // the keepout tool took the place of the keepout dialog; tuning length with the mouse; currents and heat
    }

    void everyColourAndSizeOfTheDrawingsIsSetAndKeptInProfiles() {
        // Colours and Lines: every colour and size of the schematic and the board, seen at once in a picture,
        // kept as the changes to the drawing colours chosen.
        QTemporaryDir folder;
        qputenv("CTRLEDA_PROFILES", folder.filePath("profiles").toLocal8Bit());
        Settings settings;
        SettingsDialog dialog(settings, {});
        dialog.resize(1000, 700);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        dialog.showChapter(3);
        auto* preview = dialog.findChild<QLabel*>("colourPreview");
        QVERIFY(preview && !preview->pixmap().isNull());
        // A button for every colour and a field for every size io knows of.
        for (const ctrleda::io::StyleSetting& setting : ctrleda::io::styleSettings()) {
            const QString key = QString::fromLatin1(setting.key);
            QVERIFY2(dialog.findChild<QPushButton*>("colour:" + key) || dialog.findChild<QDoubleSpinBox*>("size:" + key), setting.key);
        }
        QCOMPARE(dialog.colour("wire"), QColor(QString::fromStdString(ctrleda::io::drawingStyle(Settings{}.drawingColours.toStdString()).wire)));
        QSignalSpy looks(&dialog, &SettingsDialog::appearanceChosen);
        const QImage before = preview->pixmap().toImage();
        dialog.setColour("symbolFill", QColor("#ff00ff"));
        QCOMPARE(looks.count(), 1);
        QVERIFY(looks.last().at(3).toString().contains("#ff00ff"));       // the window is told at once
        QVERIFY(preview->pixmap().toImage() != before);                    // and the picture shows it
        QCOMPARE(dialog.findChild<QPushButton*>("colour:symbolFill")->text(), QStringLiteral("#ff00ff"));
        dialog.findChild<QDoubleSpinBox*>("size:wireWidth")->setValue(0.5);
        dialog.setColour("inner2", QColor("#123456"));
        Settings chosen = dialog.settings();
        ctrleda::io::DrawingStyle style = Appearance::styleOf(chosen.drawingColours, chosen.drawingChanges);
        QCOMPARE(style.symbolFill, std::string("#ff00ff"));
        QCOMPARE(style.wireWidth, 0.5);
        QCOMPARE(style.inner[1], std::string("#123456"));
        QCOMPARE(style.wire, ctrleda::io::drawingStyle(Settings{}.drawingColours.toStdString()).wire);   // what was not touched stays
        // A colour that falls back on another shows the one it is drawn with.
        QCOMPARE(dialog.colour("junction"), QColor(QString::fromStdString(style.junction)));

        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) {
            QTest::qWait(50);
            dialog.grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/settings-colours.png"));
        }
        // Profiles: the settings under a name, used again, carried in a file.
        dialog.showChapter(4);
        QVERIFY(dialog.saveProfile("Office"));
        QVERIFY(Settings::profileNames().contains("Office"));
        dialog.resetColours();                       // back to the colours as they come
        QVERIFY(dialog.settings().drawingChanges.isEmpty());
        dialog.findChild<QComboBox*>("drawingColours")->setCurrentIndex(dialog.findChild<QComboBox*>("drawingColours")->findData("kicad"));
        emit dialog.findChild<QComboBox*>("drawingColours")->activated(1);
        QCOMPARE(dialog.settings().drawingColours, QStringLiteral("kicad"));
        QVERIFY(dialog.useProfile("Office"));        // everything as it was kept
        chosen = dialog.settings();
        QCOMPARE(chosen.drawingColours, Settings{}.drawingColours);
        style = Appearance::styleOf(chosen.drawingColours, chosen.drawingChanges);
        QCOMPARE(style.symbolFill, std::string("#ff00ff"));
        QCOMPARE(style.wireWidth, 0.5);
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("size:wireWidth")->value(), 0.5);   // the fields show it
        QCOMPARE(dialog.findChild<QListWidget*>("profiles")->currentItem()->text(), QStringLiteral("Office"));
        // Exported to a file of its own, and brought in again on another computer under the name of the file.
        const QString file = folder.filePath("Palo at home.ctrlprofile");
        QVERIFY(dialog.exportProfile("Office", file));
        QVERIFY(dialog.removeProfile("Office"));
        QVERIFY(!Settings::profileNames().contains("Office"));
        QCOMPARE(dialog.importProfile(file), QStringLiteral("Palo at home"));
        QVERIFY(Settings::profileNames().contains("Palo at home"));
        QCOMPARE(Appearance::styleOf(dialog.settings().drawingColours, dialog.settings().drawingChanges).symbolFill, std::string("#ff00ff"));
        // A file that is not a profile is not taken.
        QFile other(folder.filePath("notes.ctrlprofile"));
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.write("{\"something\": 1}");
        other.close();
        QVERIFY(dialog.importProfile(other.fileName()).isEmpty());
        // Every setting goes into a profile and comes out of it as it was.
        Settings full;
        full.scheme = "light";
        full.language = "de";
        full.drawingColours = "kicad";
        full.drawingFont = "KiCad";
        full.drawingChanges = R"({"wire":"#00ff00"})";
        full.rotate = {Qt::RightButton, Qt::AltModifier};
        full.rotateSpeed = 0.8;
        full.wheelStep = 30;
        full.invertWheel = true;
        full.zoomToCursor = false;
        full.shortcuts["Fit"] = QKeySequence(Qt::Key_F5);
        full.libraryFolders = {"libraries", "C:/parts"};
        full.mcpPort = 9000;
        full.mcpEnabled = false;
        Settings read;
        QVERIFY(Settings::fromJson(full.toJson(), read));
        QCOMPARE(read.toJson(), full.toJson());
        QCOMPARE(read.shortcuts.at("Fit"), QKeySequence(Qt::Key_F5));
        QCOMPARE(read.rotate.button, Qt::RightButton);
        qunsetenv("CTRLEDA_PROFILES");
    }

    void eachPageShowsOnlyItsOwnMenusCommandsAndPanels() {
        // As in KiCad, where the schematic, the board and the library editor each have their own menus.
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const auto menu = [&](const QString& title) -> QAction* {
            for (QAction* action : window.menuBar()->actions()) {
                if (action->text() == title) return action;
            }
            return nullptr;
        };
        const auto command = [&](const char* name) { return window.findChild<QAction*>(QStringLiteral("cmd:") + QString::fromUtf8(name)); };
        QVERIFY(menu("Board") && menu("Schematic") && menu("3D") && menu("Tools") && menu("File") && menu("Edit") && menu("View") && menu("Help"));
        QDockWidget *layers = nullptr, *sheets = nullptr, *nets = nullptr, *properties = nullptr;
        for (QDockWidget* dock : window.findChildren<QDockWidget*>()) {
            if (dock->windowTitle() == QStringLiteral("Layers")) layers = dock;
            if (dock->windowTitle() == QStringLiteral("Project")) sheets = dock;
            if (dock->windowTitle() == QStringLiteral("Nets")) nets = dock;
            if (dock->windowTitle() == QStringLiteral("Properties")) properties = dock;
        }
        QVERIFY(layers && sheets && nets && properties);

        // The board.
        QVERIFY(menu("Board")->isVisible() && menu("3D")->isVisible() && menu("Tools")->isVisible());
        QVERIFY(!menu("Schematic")->isVisible());
        for (const char* name : {"Fabrication Files...", "Gerber Viewer...", "Lock / Unlock", "Create Array...", "3D", "Autoroute", "Update from Schematic", "Check Rules"}) {
            QVERIFY2(command(name)->isVisible(), name);
        }
        for (const char* name : {"Net Name", "Bus Aliases...", "Sheet and Frame...", "Export SPICE Netlist..."}) {
            QVERIFY2(!command(name)->isVisible(), name);
        }
        QVERIFY(layers->isVisible() && nets->isVisible() && properties->isVisible() && sheets->isVisible());  // the project panel is on every page

        // The schematic: its own menu, no board, no 3D, the sheets instead of the layers.
        window.showSchematic();
        QVERIFY(menu("Schematic")->isVisible() && menu("Tools")->isVisible());
        QVERIFY(!menu("Board")->isVisible() && !menu("3D")->isVisible());
        for (const char* name : {"Net Name", "Bus Aliases...", "Sheet and Frame...", "Update from Schematic", "Check Rules",
                                 "Place Part...", "Number New Parts", "Export PDF...", "Rotate", "Find..."}) {
            QVERIFY2(command(name)->isVisible(), name);
        }
        for (const char* name : {"Fabrication Files...", "Gerber Viewer...", "Lock / Unlock", "Create Array...", "3D", "2D", "Autoroute", "Make a Panel...",
                                 "Import Tracks of an External Router (SES)..."}) {
            QVERIFY2(!command(name)->isVisible(), name);
        }
        QVERIFY(sheets->isVisible() && properties->isVisible() && !layers->isVisible() && !nets->isVisible());
        // The properties of a symbol: no 3D model and no side of the board there.
        QPushButton* modelButton = nullptr;
        for (QPushButton* button : properties->findChildren<QPushButton*>()) {
            if (button->text() == QStringLiteral("3D Model (STEP)...")) modelButton = button;
        }
        QVERIFY(modelButton && !modelButton->isVisible());
        // The schematic's menu holds what is done with a schematic.
        QMenu* schematicMenu = menu("Schematic")->menu();
        QVERIFY(schematicMenu->actions().contains(command("Sheet and Frame...")));
        QVERIFY(schematicMenu->actions().contains(command("Update from Schematic")));
        // L is the net name on the schematic; the lock of the board, which has the same key, is not there to take it.
        QVERIFY(command("Net Name")->shortcut() == QKeySequence(Qt::Key_L));
        QVERIFY(!command("Lock / Unlock")->isVisible());

        // The library: neither the board's nor the schematic's menus, and no panels.
        window.showLibrary(QString());
        QVERIFY(!menu("Board")->isVisible() && !menu("Schematic")->isVisible() && !menu("3D")->isVisible() && !menu("Tools")->isVisible());
        QVERIFY(menu("File")->isVisible() && menu("Edit")->isVisible() && menu("View")->isVisible());
        QVERIFY(command("Fit")->isVisible() && command("Undo")->isVisible() && !command("Find...")->isVisible());
        QVERIFY(!layers->isVisible() && sheets->isVisible() && !properties->isVisible());  // the project stays at hand

        // And back on the board, all of it as it was.
        window.showBoard();
        QVERIFY(menu("Board")->isVisible() && !menu("Schematic")->isVisible());
        QVERIFY(command("Lock / Unlock")->isVisible() && !command("Net Name")->isVisible());
        QVERIFY(layers->isVisible() && sheets->isVisible());
        QVERIFY(modelButton->isVisible());
    }

    void aClickOnTheFrameOfTheSheetOpensItsSettings() {
        // A new project: an A4 sheet with a title block as KiCad has it. A click on the title block, or on the
        // border, asks for the sheet: title, date, revision, company, nine comments, paper and frame.
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.showSchematic();
        QTest::qWait(30);
        ctrleda::core::Schematic& schematic = window.session().board.schematic;
        QCOMPARE(schematic.sheet.paper, std::string("A4"));
        QCOMPARE(schematic.frame.name, std::string("Standard"));
        auto* view = window.findChild<SchematicView*>();
        view->fit();
        const ctrleda::io::SchematicFrame block = ctrleda::io::titleBlockArea(schematic);
        QVERIFY(block.maxX > block.minX);
        const QPoint inBlock = view->toScreen({static_cast<Coord>((block.minX + block.maxX) / 2), static_cast<Coord>((block.minY + block.maxY) / 2)}).toPoint();

        bool asked = false;
        QTimer::singleShot(0, [&] {
            auto* editor = qobject_cast<FrameEditor*>(QApplication::activeModalWidget());
            if (!editor) return;
            asked = true;
            for (const char* field : {"title", "number", "revision", "date", "author", "company", "comment1", "comment5", "comment9"}) {
                QVERIFY2(editor->field(QString::fromLatin1(field)), field);
            }
            QCOMPARE(editor->paperChoice()->currentData().toString(), QStringLiteral("A4"));
            QVERIFY(editor->paperChoice()->findData(QStringLiteral("User")) >= 0);
            QVERIFY(editor->paperChoice()->findData(QStringLiteral("D")) >= 0);
            editor->field(QStringLiteral("title"))->setText(QStringLiteral("Power supply"));
            editor->field(QStringLiteral("comment1"))->setText(QStringLiteral("Checked by Palo"));
            editor->paperChoice()->setCurrentIndex(editor->paperChoice()->findData(QStringLiteral("A3")));
            editor->accept();
        });
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, inBlock);
        QVERIFY(asked);
        QCOMPARE(schematic.sheet.title, std::string("Power supply"));
        QCOMPARE(schematic.sheet.comments[0], std::string("Checked by Palo"));
        QCOMPARE(schematic.sheet.paper, std::string("A3"));
        QVERIFY(window.session().undo());   // one step takes it back
        QCOMPARE(schematic.sheet.paper, std::string("A4"));

        // A drag that starts on the frame selects, as anywhere else; it does not ask for the sheet.
        asked = false;
        view->fit();
        const ctrleda::io::SchematicFrame again = ctrleda::io::titleBlockArea(schematic);
        const QPoint from = view->toScreen({static_cast<Coord>((again.minX + again.maxX) / 2), static_cast<Coord>((again.minY + again.maxY) / 2)}).toPoint();
        QTimer::singleShot(0, [&] {
            if (auto* editor = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                asked = true;
                editor->reject();
            }
        });
        QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(view, from - QPoint(60, 40));
        QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, from - QPoint(60, 40));
        QTest::qWait(20);
        QVERIFY(!asked);
        // Nor does a click in the middle of the sheet.
        const ctrleda::io::SchematicFrame paper = ctrleda::io::schematicFrame(schematic);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier,
                          view->toScreen({static_cast<Coord>((paper.minX + paper.maxX) / 2), static_cast<Coord>((paper.minY + paper.maxY) / 2)}).toPoint());
        QTest::qWait(20);
        QVERIFY(!asked);

        // "For all sheets": every sheet gets the paper and the title block, each keeps its own title.
        ctrleda::core::SchSheetBox box;
        box.name = "power";
        schematic.addSheet(box);
        window.session().notify();
        QTimer::singleShot(0, [&] {
            auto* editor = qobject_cast<FrameEditor*>(QApplication::activeModalWidget());
            if (!editor) return;
            editor->field(QStringLiteral("company"))->setText(QStringLiteral("inovaea"));
            editor->paperChoice()->setCurrentIndex(editor->paperChoice()->findData(QStringLiteral("A3")));
            editor->findChild<QCheckBox*>(QStringLiteral("allSheets"))->setChecked(true);
            editor->accept();
        });
        window.findChild<QAction*>(QStringLiteral("cmd:Sheet and Frame..."))->trigger();
        QCOMPARE(schematic.children[0].sheet.company, std::string("inovaea"));
        QCOMPARE(schematic.children[0].sheet.paper, std::string("A3"));
        QCOMPARE(schematic.children[0].sheet.title, std::string("power"));
        QCOMPARE(schematic.sheet.company, std::string("inovaea"));
    }

    void theSheetsAreATreeOnTheLeftAndTheLayersAreOnTheRight() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        ctrleda::core::Schematic& top = window.session().board.schematic;
        ctrleda::core::SchSheetBox box;
        box.name = "power";
        const int power = top.addSheet(box);
        box.name = "filter";
        top.children[power].addSheet(box);
        window.session().notify();

        auto* tree = window.findChild<QTreeWidget*>(QStringLiteral("sheetTree"));
        QVERIFY(tree);
        // As Altium's Projects panel: the project, its schematic with the sheets inside one another, the board,
        // 3D, the library and the outputs.
        QCOMPARE(tree->topLevelItemCount(), 1);  // not saved: no folder to list
        QTreeWidgetItem* project = tree->topLevelItem(0);
        QStringList parts;
        for (int i = 0; i < project->childCount(); ++i) parts << project->child(i)->text(0);
        QCOMPARE(parts, (QStringList{"Schematic", "Board", "3D", "Library", "Outputs"}));
        QTreeWidgetItem* topSheet = project->child(0)->child(0);
        QTreeWidgetItem* powerItem = topSheet->child(0);
        QCOMPARE(powerItem->text(0), QStringLiteral("power"));
        QCOMPARE(powerItem->child(0)->text(0), QStringLiteral("filter"));

        // The panel is there on every page; what is open is in bold.
        QVERIFY(!tree->parentWidget()->isHidden());
        QVERIFY(project->child(1)->font(0).bold());
        window.showSchematic();
        QVERIFY(!tree->parentWidget()->isHidden());
        // A click opens the sheet, and the tree shows where one is.
        QCoreApplication::processEvents();
        powerItem = tree->topLevelItem(0)->child(0)->child(0)->child(0);
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, tree->visualItemRect(powerItem->child(0)).center());
        auto* schematic = window.findChild<SchematicView*>();
        QCOMPARE(schematic->sheetPath(), (std::vector<int>{0, 0}));
        QCOMPARE(tree->currentItem()->text(0), QStringLiteral("filter"));
        QVERIFY(tree->currentItem()->font(0).bold());
        // A click on the board opens the board.
        QTreeWidgetItem* boardItem = tree->topLevelItem(0)->child(1);
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, tree->visualItemRect(boardItem).center());
        QVERIFY(!window.findChild<SchematicView*>()->isVisible());
        QVERIFY(tree->topLevelItem(0)->child(1)->font(0).bold());
        QVERIFY(!tree->parentWidget()->isHidden());

        // The panels: sheets on the left, layers on the right.
        QCOMPARE(window.dockWidgetArea(qobject_cast<QDockWidget*>(tree->parentWidget())), Qt::LeftDockWidgetArea);
        QDockWidget* layers = nullptr;
        for (QDockWidget* dock : window.findChildren<QDockWidget*>()) {
            if (dock->windowTitle() == QStringLiteral("Layers")) {
                layers = dock;
            }
        }
        QVERIFY(layers);
        QCOMPARE(window.dockWidgetArea(layers), Qt::RightDockWidgetArea);
        QVERIFY(!layers->isHidden());   // the board is shown after the click on it: its layers are there
        window.showSchematic();
        QVERIFY(layers->isHidden());   // the layers are of the board
    }

    void theLimitsOfABoardMakerFillTheRulesAndAFindingCanBeLeftOut() {
        Board board = sample();
        BoardSetup setup(board);
        auto* profile = setup.findChild<QComboBox*>("profile");
        QVERIFY(profile);
        const int jlc = profile->findData("jlcpcb");
        QVERIFY(jlc > 0);
        profile->setCurrentIndex(jlc);
        emit profile->activated(jlc);
        QCOMPARE(setup.findChild<QDoubleSpinBox*>("clearance")->value(), 0.1);
        QCOMPARE(setup.findChild<QDoubleSpinBox*>("edge_clearance")->value(), 0.2);
        QCOMPARE(setup.findChild<QDoubleSpinBox*>("mask_expansion")->value(), 0.0);
        setup.findChild<QDoubleSpinBox*>("paste_shrink")->setValue(0.03);
        QString problem;
        const Rules rules = setup.rules(&problem);
        QVERIFY(problem.isEmpty());
        QCOMPARE(rules.minAnnularRing, fromMm(0.15));
        QCOMPARE(rules.pasteShrink, fromMm(0.03));

        // In the window: a finding is marked as in order and the check leaves it out.
        MainWindow window;
        window.session().board = sample();
        window.session().board.rules.severity["missing_mpn"] = Severity::Warning;
        window.session().notify();
        window.checkRules();
        auto* problems = window.findChild<QListWidget*>();
        QVERIFY(problems);
        const int found = problems->count();
        QVERIFY(found >= 1);
        window.excludeFinding(0);
        QCOMPARE(problems->count(), found - 1);
        QCOMPARE(window.session().board.rules.excluded.size(), std::size_t{1});
        QVERIFY(window.session().undo());
        QVERIFY(window.session().board.rules.excluded.empty());
    }

    void theBuildOfTheBoardIsSetAndTheCalculatorTakesIt() {
        MainWindow window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        Board& board = window.session().board;
        board = sample();
        board.copperLayers = 4;
        board.thickness = fromMm(1.6);
        window.session().notify();
        {
            BoardSetup setup(board);
            QTableWidget* stack = setup.stackTable();
            QCOMPARE(stack->rowCount(), 7);
            QCOMPARE(stack->item(0, 0)->text(), QString("F.Cu"));
            QCOMPARE(stack->item(1, 2)->text(), QString("0.2"));
            QCOMPARE(stack->item(1, 3)->text(), QString("4.5"));
            QVERIFY(!(stack->item(0, 0)->flags() & Qt::ItemIsEditable));   // a copper layer keeps its name
            QVERIFY(stack->item(1, 0)->flags() & Qt::ItemIsEditable);
            QVERIFY(setup.stackup().empty());                              // nothing touched: the usual build stays
            QVERIFY(setup.findChild<QLabel*>("stackTotal")->text().contains("1.6"));
            // A thinner prepreg with another permittivity, typed with a comma.
            stack->item(1, 2)->setText("0,11");
            stack->item(1, 3)->setText("4,2");
            stack->item(1, 0)->setText("2116");
            QVERIFY(setup.findChild<QLabel*>("stackTotal")->text().contains("1.51"));
            QString problem;
            const std::vector<Board::StackLayer> own = setup.stackup(&problem);
            QVERIFY(problem.isEmpty());
            QCOMPARE(own.size(), std::size_t(7));
            QCOMPARE(own[1].thickness, fromMm(0.11));
            QCOMPARE(own[1].epsilon, 4.2);
            QCOMPARE(own[1].name, std::string("2116"));
            ctrleda::core::setStackup(board, own);
            // What cannot be: no thickness, a permittivity under one.
            stack->item(3, 2)->setText("");
            setup.stackup(&problem);
            QVERIFY(!problem.isEmpty());
            stack->item(3, 2)->setText("0.9");
            problem.clear();
            stack->item(3, 3)->setText("0.5");
            setup.stackup(&problem);
            QVERIFY(!problem.isEmpty());
            // Back to the usual build.
            setup.usualStack();
            problem.clear();
            QVERIFY(setup.stackup(&problem).empty());
            QVERIFY(problem.isEmpty());
            QCOMPARE(stack->item(1, 2)->text(), QString("0.2"));
        }
        QCOMPARE(board.thickness, fromMm(1.51));
        {
            // The window opened on a board with a build of its own shows it and changes nothing by itself.
            BoardSetup setup(board);
            QCOMPARE(setup.stackTable()->item(1, 0)->text(), QString("2116"));
            QCOMPARE(setup.stackup(), board.stackup);
            QCOMPARE(setup.rules(), board.rules);
        }
        // The calculators start from the copper of this board: 70 um on its faces now.
        {
            std::vector<Board::StackLayer> heavy = board.stackup;
            heavy.front().thickness = fromMm(0.07);
            heavy.back().thickness = fromMm(0.07);
            ctrleda::core::setStackup(board, heavy);
        }
        // The impedance calculator takes a layer of this board.
        window.findChild<QAction*>("cmd:Calculators...")->trigger();
        auto* dialog = window.findChild<QDialog*>("calculators");
        QVERIFY(dialog);
        QCOMPARE(dialog->findChild<QDoubleSpinBox*>("copper")->value(), 70.0);
        QCOMPARE(dialog->findChild<QDoubleSpinBox*>("zcopper")->value(), 70.0);
        auto* from = dialog->findChild<QComboBox*>("fromLayer");
        QVERIFY(from);
        QCOMPARE(from->count(), 5);
        from->setCurrentIndex(1);   // F.Cu: over the thin prepreg
        QCOMPARE(dialog->findChild<QComboBox*>("kind")->currentIndex(), 0);
        QCOMPARE(dialog->findChild<QDoubleSpinBox*>("height")->value(), 0.11);
        QCOMPARE(dialog->findChild<QDoubleSpinBox*>("zcopper")->value(), 70.0);
        QCOMPARE(dialog->findChild<QDoubleSpinBox*>("er")->value(), 4.2);
        from->setCurrentIndex(2);   // In1.Cu: between the front and In2
        QCOMPARE(dialog->findChild<QComboBox*>("kind")->currentIndex(), 1);
        QVERIFY(dialog->findChild<QDoubleSpinBox*>("height")->value() > 1.0);
        // It lies near the front, not in the middle: counted so, the impedance is lower.
        auto* nearer = dialog->findChild<QDoubleSpinBox*>("nearer");
        QVERIFY(nearer->isEnabled());
        QCOMPARE(nearer->value(), 0.11);
        const QString offMiddle = dialog->findChild<QLabel*>("impedanceResult")->text();
        nearer->setValue(0);
        QVERIFY(dialog->findChild<QLabel*>("impedanceResult")->text() != offMiddle);
        from->setCurrentIndex(1);
        QVERIFY(!nearer->isEnabled());
        QCOMPARE(nearer->value(), 0.0);
        // The other way round: the width for 50 ohm on this layer, and that width gives 50 ohm.
        auto* widthFor = dialog->findChild<QLabel*>("widthForImpedance");
        QVERIFY(widthFor->text().contains("50"));
        const QString first = widthFor->text();
        dialog->findChild<QDoubleSpinBox*>("wanted")->setValue(75);
        QVERIFY(widthFor->text() != first);
        dialog->findChild<QDoubleSpinBox*>("wanted")->setValue(499);
        QVERIFY(widthFor->text() != first);
        dialog->findChild<QDoubleSpinBox*>("wanted")->setValue(50);
        QCOMPARE(widthFor->text(), first);
        // Ground poured beside the track: less impedance, so a narrower track for 50 ohm; the choice stays when the layer changes.
        auto* ground = dialog->findChild<QDoubleSpinBox*>("coplanarGap");
        QVERIFY(ground && !ground->isEnabled());
        dialog->findChild<QComboBox*>("kind")->setCurrentIndex(2);
        QVERIFY(ground->isEnabled());
        ground->setValue(0.1);
        QVERIFY(widthFor->text() != first);
        from->setCurrentIndex(4);
        QCOMPARE(dialog->findChild<QComboBox*>("kind")->currentIndex(), 2);
        dialog->close();
    }

    void theRulesOfTheBoardAreSetInOnePlace() {
        Board board = sample();
        board.addNet("+24V");
        BoardSetup setup(board);
        setup.show();
        QVERIFY(QTest::qWaitForWindowExposed(&setup));
        QCOMPARE(setup.rules(), board.rules);  // nothing touched, nothing changed
        // What a layer is for: the back for vertical tracks.
        setup.findChild<QComboBox*>("layer_use_1")->setCurrentIndex(2);
        QCOMPARE(setup.rules().layerUse.size(), std::size_t(board.copperLayers));
        QCOMPARE(setup.rules().layerUse[1], ctrleda::core::LayerUse::Vertical);
        setup.findChild<QComboBox*>("layer_use_1")->setCurrentIndex(0);
        QCOMPARE(setup.rules(), board.rules);

        setup.length("clearance")->setValue(0.15);
        setup.length("min_annular_ring")->setValue(0.13);
        setup.addClass();
        QTableWidget* classes = setup.classesTable();
        classes->item(0, 0)->setText("Power");
        classes->item(0, 1)->setText("+24V, GND*");
        classes->item(0, 3)->setText("0,8");
        setup.weightOf("silk_over_pad")->setCurrentIndex(2);   // ignore
        setup.weightOf("dangling_track")->setCurrentIndex(0);  // error
        QString problem;
        const Rules rules = setup.rules(&problem);
        QVERIFY(problem.isEmpty());
        QCOMPARE(rules.clearance, fromMm(0.15));
        QCOMPARE(rules.minAnnularRing, fromMm(0.13));
        QCOMPARE(rules.classes.size(), std::size_t{1});
        QCOMPARE(rules.classes[0].patterns, (std::vector<std::string>{"+24V", "GND*"}));
        QCOMPARE(rules.classes[0].trackWidth, fromMm(0.8));
        QCOMPARE(rules.classes[0].clearance, Coord{0});
        QCOMPARE(rules.severity.at("silk_over_pad"), Severity::Ignore);
        QCOMPARE(rules.severity.at("dangling_track"), Severity::Error);
        QCOMPARE(rules.severity.size(), std::size_t{2});
        board.rules = rules;
        QCOMPARE(board.trackWidthOf(board.findNet("+24V")), fromMm(0.8));

        // What cannot be is said.
        setup.length("via_drill")->setValue(2.0);
        setup.rules(&problem);
        QVERIFY(!problem.isEmpty());
        const QByteArray shot = qgetenv("CTRLEDA_TEST_SHOT_SETUP");
        if (!shot.isEmpty()) {
            setup.grab().save(QString::fromLocal8Bit(shot));
        }
    }

    void drawingLayersOfTheBoardAreSwitchedOnAndOff() {
        ctrleda::mcp::Session session;
        session.board = sample();
        FootprintGraphic line;
        line.layer = DrawLayer::Courtyard;
        line.a = {fromMm(-2), fromMm(-1.2)};
        line.b = {fromMm(2), fromMm(-1.2)};
        line.width = fromMm(0.3);
        session.board.footprints[0].graphics.push_back(line);
        BoardView view(session);
        view.resize(800, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const QRgb wanted = Appearance::colour(Appearance::style().courtyard).rgb();
        const auto seen = [&] {
            const QImage picture = view.grab().toImage();
            for (int y = 0; y < picture.height(); ++y) {
                for (int x = 0; x < picture.width(); ++x) {
                    if (picture.pixel(x, y) == wanted) return true;
                }
            }
            return false;
        };
        QVERIFY(seen());
        // The row of the front courtyard hides it; the others leave it alone.
        const std::vector<BoardView::DrawRow>& rows = BoardView::drawRows();
        int courtyard = -1;
        for (std::size_t row = 0; row < rows.size(); ++row) {
            if (!rows[row].other && rows[row].layer == DrawLayer::Courtyard && !rows[row].back) courtyard = static_cast<int>(row);
        }
        QVERIFY(courtyard >= 0);
        QCOMPARE(BoardView::drawRowName(rows[static_cast<std::size_t>(courtyard)]), QString("F.CrtYd"));
        view.setDrawRowVisible(0, false);  // the silkscreen
        QVERIFY(seen());
        view.setDrawRowVisible(courtyard, false);
        QVERIFY(!view.drawRowVisible(courtyard));
        QVERIFY(!seen());
        view.setDrawRowVisible(courtyard, true);
        QVERIFY(seen());
    }

    void theLayersOfAFootprintAreDrawnInTheEditor() {
        QTemporaryDir folder;
        qputenv("CTRLEDA_USER_LIBRARY", folder.filePath("own.ctrllib").toLocal8Bit());
        ctrleda::mcp::Session session;
        LibraryEditor editor(session);
        editor.resize(1400, 760);
        editor.show();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));
        editor.startNew("MY_0805");
        PadPattern pattern;
        pattern.kind = PadPattern::Kind::Row;
        pattern.pins = 2;
        pattern.pitch = fromMm(1.9);
        pattern.padLength = fromMm(1.3);
        pattern.padWidth = fromMm(1.0);
        editor.addPads(pattern);
        QTableWidget* table = editor.graphicsTable();
        QCOMPARE(table->rowCount(), 0);

        // A line on the silkscreen, then a rectangle (four lines) and a circle on the layer that is marked.
        editor.addDrawing(LibraryEditor::Drawing::Line);
        QCOMPARE(editor.footprint().graphics.size(), std::size_t{1});
        QCOMPARE(table->item(0, 0)->text(), QString("F.SilkS"));
        table->item(0, 0)->setText("F.Fab");
        QCOMPARE(editor.footprint().graphics[0].layer, DrawLayer::Fabrication);
        table->setCurrentCell(0, 0);
        editor.addDrawing(LibraryEditor::Drawing::Rectangle);
        QCOMPARE(editor.footprint().graphics.size(), std::size_t{5});
        QCOMPARE(editor.footprint().graphics[4].layer, DrawLayer::Fabrication);
        // A value typed into the table is the drawing.
        table->item(0, 4)->setText("2,5");
        QCOMPARE(editor.footprint().graphics[0].b.x, fromMm(2.5));
        table->item(0, 7)->setText("0.2");
        QCOMPARE(editor.footprint().graphics[0].width, fromMm(0.2));

        // The reference as a text on the silkscreen; on the back when its layer says so.
        table->setCurrentCell(-1, -1);
        editor.addDrawing(LibraryEditor::Drawing::Text);
        const int text = table->rowCount() - 1;
        QCOMPARE(editor.footprint().graphics[text].kind, FootprintGraphic::Kind::Text);
        QCOMPARE(table->item(text, 8)->text(), QString("${REFERENCE}"));
        table->item(text, 9)->setText("0.8");
        QCOMPARE(editor.footprint().graphics[text].size, fromMm(0.8));
        table->item(text, 0)->setText("B.SilkS");
        QVERIFY(editor.footprint().graphics[text].back);
        table->item(text, 0)->setText("F.SilkS");

        // The courtyard is drawn around pads and body by itself, and drawn anew when asked again.
        editor.makeCourtyard();
        const auto courtyard = [&] {
            int lines = 0;
            for (const FootprintGraphic& graphic : editor.footprint().graphics) {
                lines += graphic.layer == DrawLayer::Courtyard;
            }
            return lines;
        };
        QCOMPARE(courtyard(), 4);
        editor.makeCourtyard();
        QCOMPARE(courtyard(), 4);
        Coord right = 0;
        for (const FootprintGraphic& graphic : editor.footprint().graphics) {
            if (graphic.layer == DrawLayer::Courtyard) right = std::max({right, graphic.a.x, graphic.b.x});
        }
        QVERIFY(right >= fromMm(2.5) + fromMm(0.25));  // beyond the line that was made longer
        QCOMPARE(right % 50'000, Coord{0});

        // The drawing is seen: the picture has the colour of the courtyard in it.
        QVERIFY(editor.save());
        const Footprint& saved = session.library.at("MY_0805");
        QCOMPARE(saved.graphics.size(), editor.footprint().graphics.size());
        const QImage picture = editor.canvas()->grab().toImage();
        const QRgb wanted = Appearance::colour(Appearance::style().courtyard).rgb();
        bool seen = false;
        for (int y = 0; y < picture.height() && !seen; ++y) {
            for (int x = 0; x < picture.width() && !seen; ++x) {
                seen = picture.pixel(x, y) == wanted;
            }
        }
        QVERIFY(seen);
        const QByteArray shot = qgetenv("CTRLEDA_TEST_SHOT_FOOTPRINT");
        if (!shot.isEmpty()) {
            editor.grab().save(QString::fromLocal8Bit(shot));
        }
        qunsetenv("CTRLEDA_USER_LIBRARY");
    }

    void theLibraryIsLookedThroughByCategory() {
        ctrleda::mcp::Session session;
        LibraryEditor editor(session);
        editor.resize(1300, 700);
        editor.show();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));
        QTreeWidget* tree = editor.tree();
        const auto group = [&](const QString& name) -> QTreeWidgetItem* {
            for (int i = 0; i < tree->topLevelItemCount(); ++i) {
                if (tree->topLevelItem(i)->data(0, Qt::UserRole + 1).toString() == name) {
                    return tree->topLevelItem(i);
                }
            }
            return nullptr;
        };

        // Footprints by category: the resistor packages are together, each a part to open.
        QCOMPARE(editor.grouping(), LibraryEditor::Grouping::Category);
        QTreeWidgetItem* resistors = group("Resistors");
        QVERIFY(resistors && resistors->childCount() >= 3);
        QVERIFY(group("IC packages"));
        QVERIFY(group("Connectors"));
        bool found = false;
        for (int i = 0; i < resistors->childCount(); ++i) {
            found = found || resistors->child(i)->data(0, Qt::UserRole).toString() == "R_0603";
        }
        QVERIFY(found);
        // By library: what comes with the program is under its name.
        editor.setGrouping(LibraryEditor::Grouping::Library);
        QVERIFY(group("ctrlEDA"));
        QVERIFY(!group("Resistors"));
        editor.setGrouping(LibraryEditor::Grouping::None);
        QCOMPARE(tree->topLevelItemCount(), static_cast<int>(session.library.size()));
        editor.setGrouping(LibraryEditor::Grouping::Category);

        // The 3D models: only footprints that have one are listed.
        Footprint withModel = session.library.at("R_0603");
        withModel.name = "R_WITH_MODEL";
        withModel.modelName = "R_0603.step";
        session.library["R_WITH_MODEL"] = withModel;
        editor.setModelsOnly(true);
        int listed = 0;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            listed += tree->topLevelItem(i)->childCount();
        }
        int withModels = 0;
        for (const auto& [name, part] : session.library) {
            withModels += hasModel(part);
        }
        QCOMPARE(listed, withModels);
        QVERIFY(withModels >= 1);
        editor.setModelsOnly(false);

        // Symbols by category, and a symbol seen as a whole part: footprint, fit, 3D model.
        editor.setKind(LibraryEditor::Kind::Symbol);
        QVERIFY(group("Resistors"));
        QVERIFY(group("Power symbols"));
        editor.startNew("AMP");
        editor.makeBox({{"1", "IN", "left"}, {"2", "OUT", "right"}, {"9", "NC", "bottom"}});
        QVERIFY(editor.partState().contains("no footprint"));
        SymbolDef amp = editor.symbol();
        amp.footprint = "R_WITH_MODEL";
        amp.fields["category"] = "Amplifiers";
        session.symbols["AMP"] = amp;
        QVERIFY(editor.open("AMP"));
        QVERIFY(editor.partState().contains("Amplifiers"));
        QVERIFY(editor.partState().contains("Pins without a pad: 9"));
        QVERIFY(editor.partState().contains("3D model: yes"));
        editor.refreshList();
        QVERIFY(group("Amplifiers"));
        const QByteArray shot = qgetenv("CTRLEDA_TEST_SHOT_LIBRARY");
        if (!shot.isEmpty()) {
            // With the libraries that come with the program, when the test is told where they are.
            if (qEnvironmentVariableIsSet("CTRLEDA_TEST_LIBRARIES")) {
                session.loadLibraries(qgetenv("CTRLEDA_TEST_LIBRARIES").toStdString());
                editor.refreshList();
                editor.open("AMP");
            }
            editor.grab().save(QString::fromLocal8Bit(shot));
        }
    }

    void libraryFoldersAreKeptRelativeToTheProgram() {
        const QString program = QCoreApplication::applicationDirPath();
        // A folder inside the program's own folder is kept relative and found again from there.
        QCOMPARE(Settings::libraryFolderEntry(program + "/libraries"), QString("libraries"));
        QCOMPARE(Settings::libraryFolderEntry(program + "/packs/wurth/"), QString("packs/wurth"));
        QCOMPARE(Settings::libraryFolderPath("libraries"), QDir::cleanPath(program + "/libraries"));
        // A folder elsewhere keeps its full path.
        const QString elsewhere = QDir::cleanPath(QDir::tempPath() + "/my-parts");
        QCOMPARE(Settings::libraryFolderEntry(elsewhere), elsewhere);
        QCOMPARE(Settings::libraryFolderPath(elsewhere), elsewhere);
        QCOMPARE(Settings{}.libraryFolders, QStringList{"libraries"});
    }

    void theFontOfTheDrawingsComesWithTheProgram() {
        // No installation: the font is built in, and the drawings are written with it.
        QVERIFY(Appearance::fontAvailable());
        QCOMPARE(QString::fromStdString(Appearance::style().font), QString("osifont"));
        // It writes every letter of the languages of the program and the signs of electronics in itself,
        // with nothing taken from another font.
        const QFontMetricsF metrics(Appearance::font(20));
        for (const QChar letter : QStringLiteral("čďĺľňŕťšžýáíéóúäôČĎĽŇŤŠŽÝÁÍÉÓÚÄÔěřůĚŘŮąęłńśźżĄĘŁŃŚŹŻäöüßÄÖÜàâçèêëîïœùûÿñ¿¡іїєґІЇЄҐΩµ±°×÷≤≥≈√∞Δπ←→↑↓")) {
            QVERIFY2(metrics.inFontUcs4(letter.unicode()), qPrintable(QString(letter)));
        }
    }

    void theSheetAndItsFrameAreEdited() {
        QTemporaryDir folder;
        qputenv("CTRLEDA_USER_LIBRARY", folder.filePath("own.ctrllib").toLocal8Bit());
        SheetInfo sheet;
        sheet.title = "Divider";
        FrameEditor editor(sheet, builtinFrame("ctrlEDA"), "project");
        editor.resize(1080, 720);
        editor.show();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));
        QVERIFY(editor.preview().contains(">Divider<"));
        QCOMPARE(editor.frame(), builtinFrame("ctrlEDA"));

        // The fields of the title block and the paper.
        editor.field("number")->setText("E-7");
        editor.field("revision")->setText("B");
        editor.paperChoice()->setCurrentIndex(editor.paperChoice()->findData("A4"));
        QCOMPARE(QString::fromStdString(editor.sheet().paper), QString("A4"));
        QVERIFY(editor.preview().contains("viewBox=\"0 0 297 210\""));

        // The full frame is chosen and a text of one's own is added to it.
        const int full = editor.frameChoice()->findText("ctrlEDA full");
        QVERIFY(full >= 0);
        editor.frameChoice()->setCurrentIndex(full);
        emit editor.frameChoice()->activated(full);
        QCOMPARE(editor.frame(), builtinFrame("ctrlEDA full"));
        QVERIFY(editor.preview().contains(">E-7<"));
        const int rows = editor.textsTable()->rowCount();
        editor.textsTable()->insertRow(rows);
        editor.textsTable()->setItem(rows, 0, new QTableWidgetItem("90"));
        editor.textsTable()->setItem(rows, 1, new QTableWidgetItem("3"));
        editor.textsTable()->setItem(rows, 3, new QTableWidgetItem("2"));
        editor.textsTable()->setItem(rows, 2, new QTableWidgetItem("Checked ${REV}"));
        QVERIFY(editor.preview().contains(">Checked B<"));
        editor.linesTable()->item(0, 4)->setText("0.5");
        QCOMPARE(editor.frame().lines[0].width, 0.5);

        // A logo: a picture from a file goes into the title block with its proportions, and into the drawing.
        {
            QImage logo(60, 20, QImage::Format_ARGB32);
            logo.fill(QColor(200, 30, 30));
            const QString logoPath = folder.filePath("logo.png");
            QVERIFY(logo.save(logoPath));
            QVERIFY(!editor.addImage(folder.filePath("missing.png")));
            QVERIFY(editor.addImage(logoPath));
            QCOMPARE(editor.imagesTable()->rowCount(), 1);
            const FrameTemplate withLogo = editor.frame();
            QCOMPARE(withLogo.images.size(), std::size_t{1});
            QCOMPARE(withLogo.images[0].width, withLogo.images[0].height * 3);
            QCOMPARE(QString::fromStdString(withLogo.images[0].name), QString("logo.png"));
            QVERIFY(editor.preview().contains("data:image/png;base64,"));
            QSvgRenderer drawn(editor.preview().toUtf8());
            QVERIFY(drawn.isValid());
            QImage page(1188, 840, QImage::Format_ARGB32);
            page.fill(Qt::white);
            QPainter painter(&page);
            drawn.render(&painter);
            painter.end();
            bool red = false;
            for (int y = 0; y < page.height() && !red; y += 2) {
                for (int x = 0; x < page.width() && !red; x += 2) {
                    const QColor c = page.pixelColor(x, y);
                    red = c.red() > 180 && c.green() < 60 && c.blue() < 60;
                }
            }
            QVERIFY(red);
        }

        // It is kept as a frame of the user and found again; then removed.
        QVERIFY(editor.saveOwn("Mine"));
        QVERIFY(QFile::exists(folder.filePath("frames/Mine.ctrlframe")));
        const std::vector<FrameTemplate> own = FrameEditor::ownFrames();
        QCOMPARE(own.size(), std::size_t{1});
        QCOMPARE(own[0], editor.frame());
        QVERIFY(editor.frameChoice()->findText("Mine") >= 0);
        const QByteArray shot = qgetenv("CTRLEDA_TEST_SHOT_FRAME");
        if (!shot.isEmpty()) {
            editor.grab().save(QString::fromLocal8Bit(shot));
        }
        QVERIFY(!editor.removeOwn("ctrlEDA"));
        QVERIFY(editor.removeOwn("Mine"));
        QVERIFY(FrameEditor::ownFrames().empty());
        qunsetenv("CTRLEDA_USER_LIBRARY");
    }

    void aPartIsFoundOnTheBoard() {
        MainWindow window;
        window.resize(1200, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        Board& board = window.session().board;
        board.setRectangularOutline(fromMm(40), fromMm(30));
        for (int i = 0; i < 3; ++i) {
            Footprint part = window.session().library.at("R_0603");
            part.reference = "R" + std::to_string(i + 1);
            part.value = i == 1 ? "4k7" : "10k";
            part.position = {fromMm(8 + 10 * i), fromMm(15)};
            board.footprints.push_back(part);
        }
        board.footprints[2].fields["mpn"] = "RC0603FR-0710KL";
        window.session().notify();

        QAction* find = window.findChild<QAction*>("cmd:Find...");
        QVERIFY(find);
        find->trigger();
        auto* dialog = window.findChild<QDialog*>("findOnBoard");
        QVERIFY(dialog);
        auto* results = dialog->findChild<QTreeWidget*>("results");
        dialog->findChild<QLineEdit*>("what")->setText("10k");
        QCOMPARE(results->topLevelItemCount(), 2);
        // The only part with that part number is selected on the board at once.
        dialog->findChild<QLineEdit*>("what")->setText("0710kl");
        QCOMPARE(results->topLevelItemCount(), 1);
        auto* view = window.findChild<BoardView*>();
        QVERIFY(view);
        QCOMPARE(view->selection().kind, BoardView::Selection::Kind::Footprint);
        QCOMPARE(view->selection().index, 2);
        // Vias are found by their net, drawings by what they are, and a text of the board gets another text.
        {
            const std::string net = "ZZ_PROBE";
            board.vias.push_back({board.addNet(net), {fromMm(33), fromMm(27)}, fromMm(0.6), fromMm(0.3)});
            FootprintGraphic arc;
            arc.kind = FootprintGraphic::Kind::Arc;
            arc.layer = DrawLayer::Drawings;
            arc.a = {fromMm(1), fromMm(28)};
            arc.b = {fromMm(4), fromMm(28)};
            arc.radius = fromMm(1);
            FootprintGraphic note;
            note.kind = FootprintGraphic::Kind::Text;
            note.layer = DrawLayer::Silkscreen;
            note.text = "ZZ-REV-A";
            note.a = {fromMm(10), fromMm(28)};
            note.size = fromMm(1);
            board.drawings.push_back(arc);
            board.drawings.push_back(note);
            const int arcIndex = static_cast<int>(board.drawings.size()) - 2;
            auto* what = dialog->findChild<QLineEdit*>("what");
            const auto rowOf = [&](const QString& kind) -> QTreeWidgetItem* {
                for (int i = 0; i < results->topLevelItemCount(); ++i) {
                    if (results->topLevelItem(i)->text(1) == kind) return results->topLevelItem(i);
                }
                return nullptr;
            };
            what->setText(QString::fromStdString(net));
            QTreeWidgetItem* via = rowOf("via");
            QVERIFY(via);
            results->setCurrentItem(via);
            QCOMPARE(view->selection().kind, BoardView::Selection::Kind::Via);
            QCOMPARE(view->selection().index, static_cast<int>(board.vias.size()) - 1);
            // The tracks of the net: one row for the route of two pieces, its first one selected.
            board.tracks.push_back({board.vias.back().net, 0, {fromMm(33), fromMm(27)}, {fromMm(36), fromMm(27)}, fromMm(0.2)});
            board.tracks.push_back({board.vias.back().net, 0, {fromMm(36), fromMm(27)}, {fromMm(36), fromMm(28)}, fromMm(0.2)});
            what->setText(QString());
            what->setText(QString::fromStdString(net));
            QTreeWidgetItem* route = rowOf(QStringLiteral("tracks"));
            QVERIFY(route);
            QVERIFY(route->text(2).startsWith(QStringLiteral("4.00 mm")));
            results->setCurrentItem(route);
            QCOMPARE(view->selection().kind, BoardView::Selection::Kind::Track);
            QCOMPARE(view->selection().index, static_cast<int>(board.tracks.size()) - 2);
            board.tracks.resize(board.tracks.size() - 2);
            what->setText("Dwgs.User");
            QTreeWidgetItem* drawing = rowOf("drawing");
            QVERIFY(drawing);
            results->setCurrentItem(drawing);
            QCOMPARE(view->selection().kind, BoardView::Selection::Kind::Drawing);
            QVERIFY(view->selection().index <= arcIndex);
            what->setText("ZZ-REV-A");
            QCOMPARE(results->topLevelItemCount(), 1);
            dialog->findChild<QLineEdit*>("with")->setText("ZZ-REV-B");
            dialog->findChild<QPushButton*>("replaceAll")->click();
            QCOMPARE(board.drawings.back().text, std::string("ZZ-REV-B"));
            QVERIFY(dialog->findChild<QLabel*>("count")->text().contains("1"));
            QVERIFY(window.session().undo());
            QCOMPARE(window.session().board.drawings.back().text, std::string("ZZ-REV-A"));
            what->setText("0710kl");
        }
        // A dimension catches on the corner of a pad and of the outline near the cursor; far from all, on the grid.
        {
            const ctrleda::core::Shape pad = ctrleda::core::padShape(board.footprints[0], board.footprints[0].pads[0]);
            const Point corner{static_cast<Coord>(std::llround(pad.min().x)), static_cast<Coord>(std::llround(pad.min().y))};
            QCOMPARE(view->caught({corner.x - fromMm(0.03), corner.y - fromMm(0.02)}), corner);
            QCOMPARE(view->caught({fromMm(40) - fromMm(0.02), fromMm(30) - fromMm(0.02)}), (Point{fromMm(40), fromMm(30)}));
            const Point free = view->caught({fromMm(20.01), fromMm(25.02)});
            QVERIFY(free != (Point{fromMm(20.01), fromMm(25.02)}));  // on the grid, not where the cursor was
            QVERIFY(std::abs(free.x - fromMm(20)) < fromMm(3) && std::abs(free.y - fromMm(25)) < fromMm(3));
        }
        // An area closed to parts knows the selected part that stands in it.
        ctrleda::core::Keepout closed;
        closed.parts = true;
        closed.outline = {{fromMm(25), fromMm(12)}, {fromMm(32), fromMm(12)}, {fromMm(32), fromMm(18)}, {fromMm(25), fromMm(18)}};
        board.keepouts.push_back(closed);
        QCOMPARE(view->keepoutsUnderSelection().size(), std::size_t{1});  // R3 at 28, 15
        view->select({BoardView::Selection::Kind::Footprint, 0});
        QVERIFY(view->keepoutsUnderSelection().empty());
        board.keepouts.clear();
        // A net is found by its name and a text written on the board by what it says.
        const int sense = board.addNet("VSENSE");
        board.footprints[0].pads[0].net = sense;
        ctrleda::core::FootprintGraphic note;
        note.kind = ctrleda::core::FootprintGraphic::Kind::Text;
        note.text = "rev B sense";
        note.a = {fromMm(20), fromMm(5)};
        board.drawings.push_back(note);
        window.session().notify();
        dialog->findChild<QLineEdit*>("what")->setText("sense");
        QCOMPARE(results->topLevelItemCount(), 2);
        results->setCurrentItem(results->topLevelItem(1));
        QCOMPARE(view->selection().kind, BoardView::Selection::Kind::Drawing);
        dialog->close();
    }

    void setsOfBusSignalsAreNamedInAWindow() {
        ctrleda::mcp::Session session;
        session.board.schematic.busAliases = {{"OLD", "A B"}};
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto* table = dialog->findChild<QTableWidget*>("sets");
            auto* ok = dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            auto* wrong = dialog->findChild<QLabel*>("wrong");
            QCOMPARE(table->rowCount(), 2);  // the set that is there and an empty row
            QCOMPARE(table->item(0, 0)->text(), QString("OLD"));
            // A new set in the last row: another empty row comes.
            table->item(1, 0)->setText("CTRL");
            QCOMPARE(table->rowCount(), 3);
            QVERIFY(!ok->isEnabled());  // no signals yet
            QVERIFY(!wrong->text().isEmpty());
            table->item(1, 1)->setText("EN,  PG");
            QVERIFY(ok->isEnabled());
            QVERIFY(wrong->text().isEmpty());
            // A name with a space or a bracket is not taken; twice the same neither.
            table->item(2, 0)->setText("A B");
            table->item(2, 1)->setText("X");
            QVERIFY(!ok->isEnabled());
            table->item(2, 0)->setText("CTRL");
            QVERIFY(!ok->isEnabled());
            table->item(2, 0)->setText("D[0..1]");
            QVERIFY(!ok->isEnabled());
            table->item(2, 0)->setText("DATA");
            table->item(2, 1)->setText("D[0..1] CTRL");
            QVERIFY(ok->isEnabled());
            // The old one goes.
            table->setCurrentCell(0, 0);
            dialog->findChild<QPushButton*>("removeSet")->click();
            QCOMPARE(table->rowCount(), 3);
            dialog->accept();
        });
        QVERIFY(properties::editBusAliases(nullptr, session));
        const std::map<std::string, std::string> expected = {{"CTRL", "EN PG"}, {"DATA", "D[0..1] CTRL"}};
        QVERIFY(session.board.schematic.busAliases == expected);
        QVERIFY(session.undo());
        QVERIFY((session.board.schematic.busAliases == std::map<std::string, std::string>{{"OLD", "A B"}}));
        // Closed without a change: nothing to undo is added.
        QTimer::singleShot(0, [] { qobject_cast<QDialog*>(QApplication::activeModalWidget())->accept(); });
        QVERIFY(!properties::editBusAliases(nullptr, session));
        QTimer::singleShot(0, [] { qobject_cast<QDialog*>(QApplication::activeModalWidget())->reject(); });
        QVERIFY(!properties::editBusAliases(nullptr, session));
    }

    void anEnclosureGetsALidAndAnOpening() {
        ctrleda::mcp::Session session;
        session.board.setRectangularOutline(fromMm(30), fromMm(20));
        session.board.parts.push_back(ctrleda::core::makeEnclosure(session.board, "enclosure", fromMm(0.5), fromMm(2), fromMm(25), fromMm(3)));
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QCheckBox*>("lid")->setChecked(true);
            dialog->findChild<QPushButton*>("addOpening")->click();
            auto* table = dialog->findChild<QTableWidget*>("openings");
            QCOMPARE(table->rowCount(), 1);
            qobject_cast<QComboBox*>(table->cellWidget(0, 0))->setCurrentIndex(3);  // the far wall
            table->item(0, 3)->setText("12,5");
            QCOMPARE(table->item(0, 5)->checkState(), Qt::Unchecked);
            table->item(0, 5)->setCheckState(Qt::Checked);   // round
            dialog->accept();
        });
        QVERIFY(properties::editEnclosure(nullptr, session, 0));
        const ctrleda::core::MechPart& box = session.board.parts[0];
        QVERIFY(box.lid);
        QCOMPARE(box.openings.size(), std::size_t{1});
        QCOMPARE(box.openings[0].side, std::string("far"));
        QCOMPARE(box.openings[0].width, fromMm(12.5));
        QCOMPARE(box.openings[0].height, fromMm(5));
        QVERIFY(box.openings[0].round);
        // A solid block has no such window.
        session.board.parts[0].wall = 0;
        QVERIFY(!properties::editEnclosure(nullptr, session, 0));
    }

    void aLibraryPackIsFetchedCheckedAndRemoved() {
        QTemporaryDir net, home;
        const QByteArray library = "{\"footprints\":[]}\n", models = QByteArray(3000, 'm');
        const auto put = [&](const QString& name, const QByteArray& bytes) {
            QFile file(net.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(bytes);
        };
        put("Maker.ctrllib", library);
        put("Maker.ctrlmodels", models);
        const auto sum = [](const QByteArray& bytes) { return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()); };
        const auto entry = [&](const QString& id, const QString& name, const QString& file, const QByteArray& bytes, const QString& hash) {
            return QStringLiteral("{\"id\":\"%1\",\"title\":\"%1\",\"version\":\"2026.12\",\"license\":\"test\",\"files\":[{\"name\":\"%2\",\"url\":\"%3\",\"size\":%4,\"sha256\":\"%5\"}]}")
                .arg(id, name, QUrl::fromLocalFile(net.filePath(file)).toString()).arg(bytes.size()).arg(hash);
        };
        const QString good = QStringLiteral("{\"id\":\"Maker\",\"title\":\"Maker parts\",\"version\":\"2026.12\",\"license\":\"test\",\"files\":["
                                            "{\"name\":\"Maker.ctrllib\",\"url\":\"%1\",\"size\":%2,\"sha256\":\"%3\"},"
                                            "{\"name\":\"Maker.ctrlmodels\",\"url\":\"%4\",\"size\":%5,\"sha256\":\"%6\"}]}")
                                 .arg(QUrl::fromLocalFile(net.filePath("Maker.ctrllib")).toString()).arg(library.size()).arg(sum(library))
                                 .arg(QUrl::fromLocalFile(net.filePath("Maker.ctrlmodels")).toString()).arg(models.size()).arg(sum(models));
        const QString index = QStringLiteral("{\"format\":1,\"packs\":[") + good + QLatin1Char(',') +
                              entry("Tampered", "T.ctrllib", "Maker.ctrllib", library, sum(models)) + QLatin1Char(',') +
                              entry("Climber", "../own.ctrllib", "Maker.ctrllib", library, sum(library)) + QLatin1Char(',') +
                              entry("Runner", "setup.exe", "Maker.ctrllib", library, sum(library)) + QStringLiteral("]}");
        // Entries that would write outside their folder or bring a program are not offered at all.
        const std::vector<packs::Pack> offered = packs::parseIndex(index.toUtf8());
        QCOMPARE(offered.size(), std::size_t(2));
        QCOMPARE(offered[0].size(), qint64(library.size() + models.size()));
        put("index.json", index.toUtf8());
        qputenv("CTRLEDA_PACK_INDEX", net.filePath("index.json").toUtf8());
        LibraryPacksDialog dialog(home.path());
        QTRY_COMPARE(dialog.packCount(), 2);
        dialog.install(0);
        QTRY_COMPARE(packs::installedVersion(home.path(), "Maker"), QStringLiteral("2026.12"));
        QVERIFY(dialog.changed());
        QVERIFY(QFile::exists(home.filePath("Maker/Maker.ctrllib")));
        QCOMPARE(QFileInfo(home.filePath("Maker/Maker.ctrlmodels")).size(), qint64(models.size()));
        QVERIFY(!QDir(home.filePath("Maker.part")).exists());
        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) {
            dialog.show();
            QVERIFY(QTest::qWaitForWindowExposed(&dialog));
            dialog.grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/library-packs.png"));
        }
        // A file that is not the one the list promises installs nothing.
        dialog.install(1);
        QTRY_VERIFY(!dialog.busy() && dialog.message().contains("T.ctrllib"));
        QVERIFY(!QDir(home.filePath("Tampered")).exists());
        QVERIFY(!QDir(home.filePath("Tampered.part")).exists());
        // Removing takes the folder of the pack and nothing beside it.
        put("keep.txt", "x");
        QVERIFY(QFile::copy(net.filePath("keep.txt"), home.filePath("own.ctrllib")));
        QVERIFY(!packs::remove(home.path(), "Tampered"));
        dialog.removePack(0);
        QVERIFY(!QDir(home.filePath("Maker")).exists());
        QVERIFY(QFile::exists(home.filePath("own.ctrllib")));
        qunsetenv("CTRLEDA_PACK_INDEX");
    }

    void packsComeFromOwnSourcesAndAreFoundByTheirParts() {
        QTemporaryDir net, home, own;
        const auto put = [](const QString& path, const QByteArray& bytes) {
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(bytes);
        };
        const QStringList before = packs::ownSources();
        // A folder of libraries without any list: every folder in it is a pack, its parts are read from the libraries.
        const QByteArray library = "{\"footprints\":[{\"name\":\"BOX-7\",\"pads\":[],\"fields\":{\"description\":\"Housing with a window\"}},{\"name\":\"SO-X\",\"pads\":[]}],"
                                   "\"symbols\":[{\"name\":\"AMP77\",\"value\":\"AMP77\",\"footprint\":\"SO-X\",\"fields\":{\"mpn\":\"AMP77-R7\",\"manufacturer\":\"Maker\"},\"pins\":[]}]}";
        put(own.filePath("packs/Boxes/Boxes.ctrllib"), library);
        put(own.filePath("packs/Boxes/setup.exe"), "no");
        put(own.filePath("packs/Papers/readme.txt"), "no library here");
        const std::vector<packs::Pack> found = packs::readFolder(own.path());
        QCOMPARE(found.size(), std::size_t(1));
        QCOMPARE(found[0].files.size(), std::size_t(1));
        QCOMPARE(packs::partsOf(found[0]).size(), std::size_t(2));   // the footprint a symbol draws is not listed again
        // A list whose files have addresses relative to it, and the parts beside it.
        const QByteArray other = "{\"footprints\":[],\"symbols\":[]}";
        put(net.filePath("files/Net.ctrllib"), other);
        const auto listed = [&](const QString& version) {
            return QStringLiteral("{\"packs\":[{\"id\":\"Net\",\"title\":\"Net parts\",\"version\":\"%1\",\"license\":\"x\",\"files\":[{\"name\":\"Net.ctrllib\",\"url\":\"files/Net.ctrllib\",\"size\":%2,\"sha256\":\"%3\"}]}]}")
                .arg(version).arg(other.size()).arg(QString::fromLatin1(QCryptographicHash::hash(other, QCryptographicHash::Sha256).toHex())).toUtf8();
        };
        put(net.filePath("index.json"), listed("1"));
        put(net.filePath("parts.json"), "{\"format\":1,\"packs\":{\"Net\":[[\"LM317-X\",\"TO-220\",\"regulator, adjustable\"],[\"XLM317\",\"\",\"\"]]}}");
        packs::setOwnSources({own.path(), net.filePath("index.json")});
        const std::vector<QUrl> addresses = packs::indexAddresses();
        QCOMPARE(addresses.size(), std::size_t(3));   // that of ctrlEDA stays the first
        QCOMPARE(addresses[0].scheme(), QStringLiteral("https"));
        // The search: every word, the names that begin with it first.
        const std::vector<packs::Part> parts = packs::parseParts("{\"packs\":{\"Net\":[[\"XLM317\",\"\",\"\"],[\"LM317-X\",\"TO-220\",\"regulator, adjustable\"]]}}");
        QCOMPARE(packs::search(parts, "lm317", 10).size(), std::size_t(2));
        QCOMPARE(packs::search(parts, "lm317", 10)[0].name, QStringLiteral("LM317-X"));
        QCOMPARE(packs::search(parts, "regul to-220", 10).size(), std::size_t(1));
        QVERIFY(packs::search(parts, " ", 10).empty());
        const std::vector<packs::Part> values = {{"C1", "0603", QString::fromUtf8("100 nF, 50 V"), "Net"}, {"L1", "", QString::fromUtf8("4.7 µH"), "Net"}};
        QCOMPARE(packs::search(values, "100nF 50v", 10).size(), std::size_t(1));   // as values are typed
        QCOMPARE(packs::search(values, "100 nf", 10).size(), std::size_t(1));
        QCOMPARE(packs::search(values, "4.7uH", 10).size(), std::size_t(1));

        // In the window, without the net: only the list on the disk.
        qputenv("CTRLEDA_PACK_INDEX", net.filePath("index.json").toUtf8());
        LibraryPacksDialog dialog(home.path(), nullptr, "lm317");
        dialog.show();
        QTRY_COMPARE(dialog.packCount(), 1);
        auto* shown = dialog.findChild<QTreeWidget*>("packParts");
        QTRY_COMPARE(shown->topLevelItemCount(), 2);
        QVERIFY(shown->isVisible());
        dialog.install(0);
        QTRY_COMPARE(packs::installedVersion(home.path(), "Net"), QStringLiteral("1"));
        QVERIFY(packs::anyInstalled(home.path()));
        QVERIFY(!dialog.findChild<QPushButton*>("updateAll")->isEnabled());
        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) dialog.grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/pack-search.png"));
        dialog.close();
        put(net.filePath("index.json"), listed("2"));
        LibraryPacksDialog again(home.path());
        QTRY_COMPARE(again.packCount(), 1);
        QVERIFY(!again.findChild<QTreeWidget*>("packParts")->isVisibleTo(&again));
        QVERIFY(again.findChild<QPushButton*>("updateAll")->isEnabled());
        again.updateAll();
        QTRY_COMPARE(packs::installedVersion(home.path(), "Net"), QStringLiteral("2"));
        QTRY_VERIFY(!again.findChild<QPushButton*>("updateAll")->isEnabled());

        // The status bar says so at the start, unless it is not wanted.
        const QByteArray user = qgetenv("CTRLEDA_USER_LIBRARY");
        qputenv("CTRLEDA_USER_LIBRARY", home.filePath("own.ctrllib").toUtf8());
        put(net.filePath("index.json"), listed("3"));
        {
            MainWindow window;
            window.show();
            auto* news = window.findChild<QLabel*>("packNews");
            packs::setLookForUpdates(false);
            window.lookForPackUpdates(true);
            QTest::qWait(200);
            QVERIFY(news->isHidden());
            packs::setLookForUpdates(true);
            window.lookForPackUpdates(true);
            QTRY_VERIFY(!news->isHidden());
            QVERIFY(news->text().contains(QLatin1Char('1')));
        }
        if (user.isNull()) qunsetenv("CTRLEDA_USER_LIBRARY");
        else qputenv("CTRLEDA_USER_LIBRARY", user);
        qunsetenv("CTRLEDA_PACK_INDEX");
        packs::setOwnSources(before);
    }

    void modelsOfAPackAreFetchedWhenAPartNeedsThem() {
        QTemporaryDir net, home;
        Footprint part = ctrleda::core::basicFootprints().at("R_0603");
        ctrleda::core::Mesh3 mesh;
        mesh.vertices = {0, 0, 0, 2, 0, 0, 2, 1, 0, 0, 0, 0, 2, 1, 1, 0, 1, 1};
        mesh.colours = {0x808080, 0x808080};
        const auto model = ctrleda::core::finishMesh(mesh);
        part.name = "FAR_R", part.model.reset(), part.modelName = "far.step";
        const QByteArray library = QByteArray::fromStdString(ctrleda::io::writeLibrary({part}, {}, false));
        const std::string at = net.filePath("Far.ctrlmodels").toStdString();
        ctrleda::io::writeModelFile(at, {{"far.step", model}, {"other.step", model}});
        QFile written(QString::fromStdString(at));
        QVERIFY(written.open(QIODevice::ReadOnly));
        const QByteArray models = written.readAll();

        // A server that knows ranges, or not.
        bool ranges = true;
        QByteArray version = "\"one\"";
        QStringList asked;
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket* socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                const QByteArray head = socket->property("head").toByteArray() + socket->readAll();
                socket->setProperty("head", head);
                if (!head.contains("\r\n\r\n")) return;
                const bool lib = head.contains("Far.ctrllib");
                const QByteArray& file = lib ? library : models;
                const auto range = QRegularExpression(QStringLiteral("(?i)range: *bytes=(\\d+)-(\\d+)")).match(QString::fromUtf8(head));
                asked << (lib ? QStringLiteral("library") : range.hasMatch() ? range.captured(1) : QStringLiteral("whole"));
                QByteArray answer = "HTTP/1.1 200 OK\r\n", body = file;
                if (ranges && range.hasMatch()) {
                    const qsizetype from = range.captured(1).toLongLong(), to = std::min<qsizetype>(range.captured(2).toLongLong(), file.size() - 1);
                    body = file.mid(from, to - from + 1);
                    answer = "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + QByteArray::number(from) + "-" + QByteArray::number(to) + "/" + QByteArray::number(file.size()) + "\r\n";
                }
                socket->write(answer + "ETag: " + version + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });
        const QString here = QStringLiteral("http://127.0.0.1:%1/").arg(server.serverPort());
        const auto entry = [&](const char* name, const QByteArray& bytes) {
            return QStringLiteral("{\"name\":\"%1\",\"url\":\"%2%1\",\"size\":%3,\"sha256\":\"%4\"}")
                .arg(QLatin1String(name), here).arg(bytes.size()).arg(QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()));
        };
        const auto list = [&](const QString& number) {
            QFile index(net.filePath("index.json"));
            QVERIFY(index.open(QIODevice::WriteOnly));
            index.write(QStringLiteral("{\"packs\":[{\"id\":\"Far\",\"title\":\"Far\",\"version\":\"%1\",\"license\":\"x\",\"files\":[%2,%3]}]}")
                            .arg(number, entry("Far.ctrllib", library), entry("Far.ctrlmodels", models)).toUtf8());
        };
        const QStringList before = packs::ownSources();
        packs::setOwnSources({});
        const auto back = qScopeGuard([&] {
            packs::setOwnSources(before);
            packs::setModelsWhenNeeded(true);
            qunsetenv("CTRLEDA_PACK_INDEX");
        });
        list("1");
        qputenv("CTRLEDA_PACK_INDEX", net.filePath("index.json").toUtf8());
        const auto install = [&] {
            LibraryPacksDialog dialog(home.path());
            QTRY_COMPARE(dialog.packCount(), 1);
            dialog.install(0);
            QTRY_VERIFY(!dialog.busy() && !dialog.message().contains("..."));
            QVERIFY2(dialog.changed(), qPrintable(dialog.message()));
        };
        packs::setModelsWhenNeeded(true);
        install();
        QVERIFY(packs::lacksModels(home.path(), "Far"));
        QVERIFY(!QFile::exists(home.filePath("Far/Far.ctrlmodels")));
        QCOMPARE(asked, QStringList({"library", "0"}));

        // A part goes on the board: its model comes, the other one does not.
        MainWindow window;
        QTest::qWait(500);   // its own reading of the libraries is over
        auto& session = window.session();
        QCOMPARE(session.addLibraries(ctrleda::mcp::Session::readLibraryFolder(home.filePath("Far").toStdString())), 1);
        session.board.setRectangularOutline(fromMm(20), fromMm(20));
        session.board.footprints.push_back(session.library.at("FAR_R"));
        session.notify();
        QVERIFY(!session.board.footprints.back().model);
        QSignalSpy wrong(&FarModels::instance(), &FarModels::failed);
        QTRY_VERIFY2(session.board.footprints.back().model, qPrintable(asked.join(' ') + (wrong.empty() ? QString() : wrong[0][0].toString())));
        QCOMPARE(session.board.footprints.back().model->triangles(), model->triangles());
        QCOMPARE(asked.size(), 3);
        const auto here2 = [&] { return QDir(home.filePath("Far/Far.ctrlfar.d")).entryList(QDir::Files).size(); };
        QCOMPARE(here2(), 2);   // the list and one model

        // A new version of the pack with the same models keeps what was fetched.
        list("2");
        install();
        QCOMPARE(here2(), 2);
        // The file there is another one now: its models are not taken for those of the list.
        version = "\"two\"";
        QSignalSpy failed(&FarModels::instance(), &FarModels::failed);
        QVERIFY(!session.findModel("other.step"));
        QTRY_COMPARE(failed.size(), 1);
        QCOMPARE(here2(), 2);
        // A server without ranges, or the choice to have them all: the whole file comes.
        ranges = false;
        install();
        QVERIFY(!packs::lacksModels(home.path(), "Far"));
        QCOMPARE(QFileInfo(home.filePath("Far/Far.ctrlmodels")).size(), models.size());
        ranges = true;
        packs::setModelsWhenNeeded(false);
        install();
        QVERIFY(!packs::lacksModels(home.path(), "Far"));
    }

    // Only when asked for: fetches a pack from the list named by CTRLEDA_TEST_NET_INDEX over the net.
    void aLibraryPackComesFromTheNet() {
        if (!qEnvironmentVariableIsSet("CTRLEDA_TEST_NET_INDEX")) QSKIP("needs the net");
        QTemporaryDir home;
        qputenv("CTRLEDA_PACK_INDEX", qgetenv("CTRLEDA_TEST_NET_INDEX"));
        LibraryPacksDialog dialog(home.path());
        QTRY_VERIFY_WITH_TIMEOUT(!dialog.busy(), 30000);
        qInfo() << dialog.message();
        QVERIFY(dialog.packCount() >= 1);
        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) {
            dialog.resize(980, 640);
            dialog.show();
            QTest::qWait(1500);
            QElapsedTimer clock;
            clock.start();
            dialog.findChild<QLineEdit*>("packSearch")->setText("100nf 50v 0603");
            qInfo() << "search" << clock.elapsed() << "ms" << dialog.message();
            dialog.grab().save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/pack-search-all.png"));
        }
        dialog.install(0);
        QTRY_VERIFY_WITH_TIMEOUT(!dialog.busy() && !dialog.message().contains("..."), 120000);
        qInfo() << dialog.message() << QDir(home.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        QVERIFY(dialog.changed());
        // One of its models, as a part that needs it asks for it.
        FarModels::serve();
        QStringList far;
        QDirIterator notes(home.path(), {"*.ctrlfar"}, QDir::Files, QDirIterator::Subdirectories);
        while (notes.hasNext()) far << QFileInfo(notes.next()).absolutePath();
        if (!far.isEmpty()) {
            ctrleda::mcp::Session session;
            session.addLibraries(ctrleda::mcp::Session::readLibraryFolder(far[0].toStdString()));
            const auto part = std::find_if(session.library.begin(), session.library.end(), [&](const auto& one) { return session.modelComing(one.second.modelName, one.first); });
            QVERIFY(part != session.library.end());
            QElapsedTimer clock;
            clock.start();
            QTRY_VERIFY_WITH_TIMEOUT(session.findModel(part->second.modelName, part->first), 30000);
            qInfo() << QString::fromStdString(part->first) << "has its model after" << clock.elapsed() << "ms";
        }
        qunsetenv("CTRLEDA_PACK_INDEX");
    }

    void measuringInTheGerberViewerLandsOnEdges() {
        // A round pad of 2 mm at (0,0), a rectangle 4 x 2 at (10,0), an obround 4 x 2 at (20,0), a stroke 1 mm wide
        // from (0,10) to (10,10) and a filled triangle.
        GerberCanvas canvas;
        GerberCanvas::Layer layer;
        layer.name = "test";
        layer.colour = QColor(200, 120, 40);
        layer.image = ctrleda::io::readGerber("%FSLAX46Y46*%\n%MOMM*%\n%ADD10C,2*%\n%ADD11R,4X2*%\n%ADD12O,4X2*%\n%ADD13C,1*%\n"
                                                "D10*\nX0Y0D03*\nD11*\nX10000000Y0D03*\nD12*\nX20000000Y0D03*\n"
                                                "D13*\nX0Y10000000D02*\nX10000000Y10000000D01*\n"
                                                "G36*\nX20000000Y8000000D02*\nX26000000Y8000000D01*\nX20000000Y14000000D01*\nX20000000Y8000000D01*\nG37*\nM02*\n");
        canvas.setLayers({layer});
        canvas.resize(900, 600);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));
        canvas.fit();
        const auto near = [&](double x, double y, int dx, int dy) { return canvas.snapped(canvas.toScreen({fromMm(x), fromMm(y)}) + QPointF(dx, dy)); };
        const auto is = [](Point p, double x, double y) { return std::abs(toMm(p.x) - x) < 0.002 && std::abs(toMm(p.y) - y) < 0.002; };
        // Middles first, as before.
        QVERIFY(is(near(0, 0, 3, -2), 0, 0));
        // The right edge of the round pad: 1 mm from its middle, on the line to the cursor.
        QVERIFY(is(near(1, 0, 2, 0), 1, 0));
        const Point slant = near(0.7071, 0.7071, 1, -1);
        QVERIFY(std::abs(std::hypot(toMm(slant.x), toMm(slant.y)) - 1.0) < 0.002);
        // The top edge of the rectangle, and its corner.
        QVERIFY(is(near(10.7, 1, 0, 3), 10.7, 1));
        QVERIFY(is(near(12, 1, 3, -3), 12, 1));
        // The round end of the obround: 2 mm right of its middle.
        QVERIFY(is(near(22, 0, 3, 0), 22, 0));
        QVERIFY(is(near(20.5, 1, 0, -3), 20.5, 1));
        // The side of the stroke, half its width above its middle line.
        QVERIFY(is(near(5, 10.5, 0, -3), 5, 10.5));
        // A corner of the filled area, and its slanted side.
        QVERIFY(is(near(26, 8, 3, 3), 26, 8));
        const Point side = near(23, 11, 2, -2);
        QVERIFY(std::abs(toMm(side.x) + toMm(side.y) - 34.0) < 0.003);
        // Far from everything the place itself is taken.
        const Point open = near(15, 5, 0, 0);
        QVERIFY(is(open, 15, 5));
        // A hidden file takes no part.
        canvas.layers()[0].shown = false;
        const Point hidden = near(1, 0, 2, 0);
        QVERIFY(!is(hidden, 1, 0));
    }

    void theSidePanelsAreSizedByTheirEdgesOnASmallScreen() {
        // A laptop screen: the window must fit it, and every edge between the panels must follow the mouse.
        MainWindow window;
        window.resize(1280, 680);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::qWait(50);
        QCOMPARE(window.size(), QSize(1280, 680));            // nothing forces the window to be larger
        QVERIFY(window.minimumSizeHint().width() <= 1024);
        QVERIFY(window.minimumSizeHint().height() <= 600);
        QDockWidget *layers = nullptr, *properties = nullptr, *sheets = nullptr, *nets = nullptr;
        for (QDockWidget* dock : window.findChildren<QDockWidget*>()) {
            if (dock->windowTitle() == QStringLiteral("Layers")) layers = dock;
            if (dock->windowTitle() == QStringLiteral("Properties")) properties = dock;
            if (dock->windowTitle() == QStringLiteral("Project")) sheets = dock;
            if (dock->windowTitle() == QStringLiteral("Nets")) nets = dock;
        }
        QVERIFY(layers && properties && sheets && nets);
        // A press on a title does nothing to the panel: it stays in its column.
        QVERIFY(!(layers->features() & QDockWidget::DockWidgetFloatable));
        QVERIFY(!(layers->features() & QDockWidget::DockWidgetMovable));
        const auto drag = [&window](QPoint from, QPoint by) {
            QTest::mouseMove(window.windowHandle(), from);
            QTest::mousePress(window.windowHandle(), Qt::LeftButton, Qt::NoModifier, from);
            for (int step = 1; step <= 4; ++step) {
                QTest::mouseMove(window.windowHandle(), from + by * step / 4);
                QTest::qWait(10);
            }
            QTest::mouseRelease(window.windowHandle(), Qt::LeftButton, Qt::NoModifier, from + by);
            QTest::qWait(30);
        };
        // Each page has its panels: the layers and the nets beside the board, the sheets beside the schematic;
        // the properties and the problems beside both. Every edge between them follows the mouse.
        for (int page = 0; page < 2; ++page) {   // the board, then the schematic
            if (page == 1) window.showSchematic();
            QTest::qWait(30);
            QDockWidget* right = page == 0 ? layers : properties;
            QDockWidget* left = page == 0 ? nets : sheets;
            QVERIFY(right->isVisible() && left->isVisible() && properties->isVisible());
            QCOMPARE(layers->isVisible(), page == 0);
            QCOMPARE(nets->isVisible(), page == 0);
            QVERIFY(sheets->isVisible());  // the project panel: on every page
            // The right column: wider by its left edge, then narrower again.
            int before = right->width();
            drag({right->x() - 2, right->y() + 40}, {-120, 0});
            QVERIFY2(right->width() >= before + 100, qPrintable(QStringLiteral("right column %1 -> %2").arg(before).arg(right->width())));
            QVERIFY(right->isVisible() && properties->isVisible());
            before = right->width();
            drag({right->x() - 2, right->y() + 40}, {90, 0});
            QVERIFY(right->width() <= before - 70);
            QVERIFY(right->isVisible());
            // The left column, by its right edge.
            before = left->width();
            drag({left->x() + left->width() + 2, left->y() + 60}, {110, 0});
            QVERIFY2(left->width() >= before + 90, qPrintable(QStringLiteral("left column %1 -> %2").arg(before).arg(left->width())));
            before = left->width();
            drag({left->x() + left->width() + 2, left->y() + 60}, {-80, 0});
            QVERIFY(left->width() <= before - 60);
            // The upper panel on the right taller, by the edge under it; the one below gives the room and stays in sight.
            QDockWidget* below = nullptr;
            for (QDockWidget* dock : window.findChildren<QDockWidget*>()) {
                if (dock != right && dock->isVisible() && window.dockWidgetArea(dock) == Qt::RightDockWidgetArea && dock->y() > right->y()) {
                    if (!below || dock->y() < below->y()) below = dock;
                }
            }
            QVERIFY(below);
            before = right->height();
            drag({right->x() + 80, right->y() + right->height() + 2}, {0, 90});
            QVERIFY2(right->height() >= before + 70, qPrintable(QStringLiteral("upper panel %1 -> %2").arg(before).arg(right->height())));
            QVERIFY(below->isVisible() && below->height() >= 40);
            drag({right->x() + 80, right->y() + right->height() + 2}, {0, -90});
        }
        // The library: the pictures of the part are on top, in sight, and so is the button that stores it.
        window.showLibrary(QString());
        QTest::qWait(30);
        QCOMPARE(window.size(), QSize(1280, 680));
        auto* preview = window.findChild<QWidget*>(QStringLiteral("partPreview"));
        QVERIFY(preview && preview->isVisible());
        QVERIFY(preview->mapTo(&window, QPoint(0, 0)).y() < 200);
        QVERIFY(preview->mapTo(&window, QPoint(0, preview->height())).y() < 680);
    }

    void theWindowsOfTheProgramFitASmallScreen() {
        // No window may ask for more than a laptop screen gives (1280 x 680 beside the task bar).
        Board board = sample();
        board.copperLayers = 6;
        BoardSetup setup(board);
        GerberViewer viewer;
        ctrleda::core::SheetInfo sheet;
        sheet.paper = "A4";
        FrameEditor frame(sheet, ctrleda::core::builtinFrame("ctrlEDA"), QStringLiteral("sample"));
        SettingsDialog settings(Settings{}, {});
        LibraryPacksDialog packs(QDir::tempPath());
        const std::vector<std::pair<const char*, QWidget*>> windows = {{"board setup", &setup}, {"Gerber viewer", &viewer}, {"sheet and frame", &frame},
                                                                      {"settings", &settings}, {"library packs", &packs}};
        for (const auto& [name, window] : windows) {
            window->ensurePolished();
            const QSize least = window->minimumSizeHint().expandedTo(window->minimumSize());
            QVERIFY2(least.width() <= 1200 && least.height() <= 640,
                     qPrintable(QStringLiteral("%1 asks for %2 x %3").arg(QLatin1String(name)).arg(least.width()).arg(least.height())));
        }
    }

    void aDialogIsNeverLargerThanTheScreen() {
        // Whatever size a dialog asks for, it opens no larger than the screen and on it.
        MainWindow window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const QRect room = window.screen()->availableGeometry();
        QDialog dialog(&window);
        dialog.resize(room.width() + 600, room.height() + 500);
        dialog.move(room.right() - 50, room.bottom() - 50);
        dialog.show();
        QTest::qWait(50);
        QVERIFY2(dialog.width() <= room.width() && dialog.height() <= room.height(),
                 qPrintable(QStringLiteral("%1 x %2 on %3 x %4").arg(dialog.width()).arg(dialog.height()).arg(room.width()).arg(room.height())));
        QVERIFY(room.contains(dialog.frameGeometry()));
    }

    void anEmptySchematicShowsItsFrame() {
        // A new project: the sheet with its frame and title block is there before anything is drawn.
        MainWindow window;
        window.resize(1280, 680);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.showSchematic();
        QTest::qWait(50);
        auto* schematic = window.findChild<SchematicView*>();
        QVERIFY(window.session().board.schematic.empty());
        QCOMPARE(window.session().board.schematic.sheet.paper, std::string("A4"));
        const QImage picture = schematic->grab().toImage();
        const QColor paper = picture.pixelColor(2, 2);
        int drawn = 0;
        for (int y = 0; y < picture.height(); y += 2) {
            for (int x = 0; x < picture.width(); x += 2) drawn += picture.pixelColor(x, y) != paper;
        }
        QVERIFY2(drawn > 1500, qPrintable(QString::number(drawn)));   // far more than the one line of the hint
    }

    void picturesOfTheWindowForReview() {
        // Not a test: with CTRLEDA_SAVE_PICTURES set it saves the window, its menus and every icon, to be looked at.
        if (!qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) QSKIP("pictures are saved only when asked for");
        const QString folder = qEnvironmentVariable("CTRLEDA_SAVE_PICTURES");
        MainWindow window;
        window.resize(1500, 900);
        window.session().board = sample();
        window.session().board.copperLayers = 4;
        window.session().notify();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::qWait(50);
        window.grab().save(folder + QStringLiteral("/window.png"));
        for (QAction* top : window.menuBar()->actions()) {
            if (!top->menu()) continue;
            QString name = top->text();
            name.remove(QLatin1Char('&'));
            top->menu()->ensurePolished();
            top->menu()->adjustSize();
            top->menu()->grab().save(folder + QStringLiteral("/menu-") + name + QStringLiteral(".png"));
        }
        {
            // A laptop screen, the program as it starts: the board, the schematic and the library.
            MainWindow small;
            small.resize(1280, 680);
            small.show();
            QVERIFY(QTest::qWaitForWindowExposed(&small));
            QTest::qWait(50);
            qInfo() << "window minimum" << small.minimumSizeHint() << "size" << small.size()
                    << "centre minimum" << small.centralWidget()->minimumSizeHint();
            small.grab().save(folder + QStringLiteral("/small-board.png"));
            small.showSchematic();
            QTest::qWait(50);
            small.grab().save(folder + QStringLiteral("/small-schematic.png"));
            for (QAction* action : small.menuBar()->actions()) {
                if (action->text() == QStringLiteral("Schematic") && action->menu()) {
                    action->menu()->adjustSize();
                    action->menu()->grab().save(folder + QStringLiteral("/menu-schematic-page.png"));
                }
            }
            {
                FrameEditor sheetDialog(small.session().board.schematic.sheet, small.session().board.schematic.frame, QStringLiteral("demo"));
                sheetDialog.resize(1180, 760);
                sheetDialog.show();
                QTest::qWait(50);
                sheetDialog.grab().save(folder + QStringLiteral("/sheet-dialog.png"));
            }
            small.showLibrary(QStringLiteral("R_0402"));
            QTest::qWait(50);
            qInfo() << "with library: window minimum" << small.minimumSizeHint() << "size" << small.size();
            if (auto* scroll = small.findChild<QScrollArea*>(QStringLiteral("partFields"))) {
                qInfo() << "fields minimum" << scroll->widget()->minimumSizeHint() << "viewport" << scroll->viewport()->size();
                for (QWidget* child : scroll->widget()->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
                    if (child->minimumSizeHint().width() > 250) qInfo() << child->metaObject()->className() << child->objectName() << child->minimumSizeHint().width();
                }
            }
            small.grab().save(folder + QStringLiteral("/small-library.png"));
        }
        // Every icon of the program with its name, on the panel colour.
        QDir icons(QStringLiteral(":/icons"));
        const QStringList names = icons.entryList({QStringLiteral("*.svg")}, QDir::Files, QDir::Name);
        const int columns = 8, cell = 150, rows = (names.size() + columns - 1) / columns;
        QImage sheet(columns * cell, rows * 84, QImage::Format_ARGB32);
        sheet.fill(Theme::panel());
        QPainter painter(&sheet);
        painter.setPen(Theme::foreground());
        QFont small = painter.font();
        small.setPixelSize(11);
        painter.setFont(small);
        for (int i = 0; i < names.size(); ++i) {
            const QString name = names[i].chopped(4);
            const QRect place((i % columns) * cell, (i / columns) * 84, cell, 84);
            Icons::get(name).paint(&painter, QRect(place.center().x() - 24, place.top() + 6, 48, 48));
            painter.drawText(QRect(place.left(), place.top() + 58, cell, 20), Qt::AlignCenter, name);
        }
        painter.end();
        sheet.save(folder + QStringLiteral("/icons.png"));
    }

    void theGerberViewerShowsTheFilesOfTheBoard() {
        Board board = sample();
        GerberViewer viewer;
        viewer.setFiles(ctrleda::io::fabricationFiles(board, "sample"));
        viewer.show();
        QVERIFY(QTest::qWaitForWindowExposed(&viewer));
        QVERIFY(viewer.layerCount() >= 8);  // copper, mask, paste, silkscreen, outline, drills; the tables are left out
        QCOMPARE(viewer.notUnderstood(), 0);
        // Something is drawn: the picture is not all background.
        const QImage picture = viewer.canvas()->grab().toImage();
        int drawn = 0;
        for (int y = 0; y < picture.height(); y += 3) {
            for (int x = 0; x < picture.width(); x += 3) drawn += picture.pixelColor(x, y) != QColor(0x10, 0x14, 0x1b);
        }
        QVERIFY(drawn > 200);
        if (qEnvironmentVariableIsSet("CTRLEDA_SAVE_PICTURES")) picture.save(qEnvironmentVariable("CTRLEDA_SAVE_PICTURES") + QStringLiteral("/gerber-viewer.png"));
        // Measuring: two clicks near two pads land on their middles and give the length between them.
        {
            GerberCanvas* canvas = viewer.canvas();
            std::vector<Point> pads;
            for (const GerberCanvas::Layer& layer : canvas->layers()) {
                for (const auto& flash : layer.image.flashes) {
                    if (std::find(pads.begin(), pads.end(), flash.at) == pads.end()) pads.push_back(flash.at);
                }
            }
            QVERIFY(pads.size() >= 2);
            // The two that lie farthest apart, so that nothing else is nearer to the clicks.
            Point first = pads[0], second = pads[1];
            double farthest = 0;
            for (const Point& a : pads) {
                for (const Point& b : pads) {
                    const double far = std::hypot(static_cast<double>(a.x - b.x), static_cast<double>(a.y - b.y));
                    if (far > farthest) farthest = far, first = a, second = b;
                }
            }
            auto* measure = viewer.findChild<QPushButton*>("measure");
            auto* length = viewer.findChild<QLabel*>("length");
            QVERIFY(measure && length);
            measure->setChecked(true);
            QVERIFY(canvas->measuring());
            QVERIFY(!length->text().isEmpty());
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->toScreen(first).toPoint() + QPoint(3, -2));
            QCOMPARE(canvas->measurePoints(), 1);
            QCOMPARE(canvas->measuredMm(), 0.0);
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->toScreen(second).toPoint() + QPoint(-2, 3));
            QCOMPARE(canvas->measurePoints(), 2);
            QVERIFY(std::abs(canvas->measuredMm() - farthest / 1e6) < 1e-6);
            QVERIFY(length->text().contains(QString::number(farthest / 1e6, 'f', 3)));
            // Dragging the picture is no click; Esc starts anew; switched off, nothing is measured.
            QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(50, 50));
            QTest::mouseMove(canvas, QPoint(90, 70));
            QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(90, 70));
            QCOMPARE(canvas->measurePoints(), 2);
            QTest::keyClick(canvas, Qt::Key_Escape);
            QCOMPARE(canvas->measurePoints(), 0);
            measure->setChecked(false);
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(60, 60));
            QCOMPARE(canvas->measurePoints(), 0);
            QVERIFY(length->text().isEmpty());
            canvas->fit();
        }
        // A hidden file is not drawn: with all hidden the picture is empty.
        auto* list = viewer.findChild<QListWidget*>("layers");
        for (int row = 0; row < list->count(); ++row) list->item(row)->setCheckState(Qt::Unchecked);
        const QImage empty = viewer.canvas()->grab().toImage();
        QCOMPARE(empty.pixelColor(empty.width() / 2, empty.height() / 2), QColor(0x10, 0x14, 0x1b));
    }

    void theCalculatorsCount() {
        MainWindow window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QAction* open = window.findChild<QAction*>("cmd:Calculators...");
        QVERIFY(open);
        open->trigger();
        auto* dialog = window.findChild<QDialog*>("calculators");
        QVERIFY(dialog);
        // 1 A, 10 degrees, 35 um: 0.300 mm on an outer layer.
        QVERIFY(dialog->findChild<QLabel*>("widthResult")->text().contains("0.300") || dialog->findChild<QLabel*>("widthResult")->text().contains("0,300"));
        dialog->findChild<QDoubleSpinBox*>("current")->setValue(3);
        QVERIFY(!dialog->findChild<QLabel*>("widthResult")->text().contains("0.300"));
        const QString before = dialog->findChild<QLabel*>("impedanceResult")->text();
        dialog->findChild<QDoubleSpinBox*>("width")->setValue(0.35);
        QVERIFY(dialog->findChild<QLabel*>("impedanceResult")->text() != before);
        QVERIFY(dialog->findChild<QLabel*>("impedanceResult")->text().contains("50."));
        dialog->findChild<QComboBox*>("kind")->setCurrentIndex(1);
        QVERIFY(!dialog->findChild<QLabel*>("impedanceResult")->text().contains("50."));
        // A via of 0.3 mm in a board of 1.6 mm carries 1.9 A; 5 A want three of them.
        QVERIFY(dialog->findChild<QLabel*>("viaResult")->text().contains("1.90"));
        dialog->findChild<QDoubleSpinBox*>("viaCurrent")->setValue(5);
        QVERIFY(dialog->findChild<QLabel*>("viaResult")->text().contains(": 3 "));
        // A transistor at 48 V, 10 A, 500 kHz with the values of EPC2045: 0.168 W turning on, a junction that settles.
        auto* losses = dialog->findChild<QLabel*>("lossResult");
        QVERIFY(losses);
        QVERIFY(losses->text().contains("0.168"));
        QVERIFY(losses->text().contains("°C"));
        dialog->findChild<QDoubleSpinBox*>("loss:current")->setValue(20);
        QVERIFY(!losses->text().contains("0.168"));
        dialog->findChild<QLineEdit*>("loss:QGD")->clear();
        QVERIFY(losses->text().contains("QGD"));  // named as missing
        // A silicon MOSFET with the recovery charge of its body diode pays it at every hard turn-on.
        dialog->findChild<QLineEdit*>("loss:QRR")->setText(QStringLiteral("100 nC"));
        QVERIFY(losses->text().contains("2.400"));  // 100 nC * 48 V * 500 kHz
        // The inverter page: a 600 V 15 A IPM at 300 V, 10 A RMS, 10 kHz loses 67 W in all, its IGBTs at 92 °C.
        auto* inverter = dialog->findChild<QLabel*>("inverterResult");
        QVERIFY(inverter);
        QVERIFY(inverter->text().contains("67.2"));
        QVERIFY(inverter->text().contains("92.2"));
        dialog->findChild<QDoubleSpinBox*>("inverter:current")->setValue(20);  // 28 A peak
        QVERIFY(!inverter->text().contains("67.2"));
        dialog->findChild<QLineEdit*>("inverter:Eon")->clear();
        QVERIFY(inverter->text().contains("Eon"));  // named as missing
        dialog->close();
    }

    void textsAreFoundAndReplacedInTheSchematic() {
        MainWindow window;
        window.resize(1200, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        Schematic& schematic = window.session().board.schematic;
        schematic.symbols.push_back(makeSchSymbol(schematic, window.session().symbols.at("R")));
        schematic.symbols[0].value = "10k";
        schematic.labels.push_back({"SENSE", {0, fromMm(3.81)}});
        SchSheetBox box;
        box.name = "amp";
        box.position = {fromMm(50.8), 0};
        schematic.addSheet(box);
        schematic.children[0].texts.push_back({"sense amplifier", {0, 0}});
        window.session().notify();

        QAction* find = window.findChild<QAction*>("cmd:Find...");
        QVERIFY(find);
        window.findChild<QTabWidget*>()->setCurrentIndex(1);  // the schematic
        find->trigger();
        auto* dialog = window.findChild<QDialog*>("find");
        QVERIFY(dialog);
        auto* results = dialog->findChild<QTreeWidget*>("results");
        dialog->findChild<QLineEdit*>("what")->setText("sense");
        QCOMPARE(results->topLevelItemCount(), 2);
        // The row of the note shows it on its sheet.
        results->setCurrentItem(results->topLevelItem(1));
        auto* view = window.findChild<SchematicView*>();
        QVERIFY(view);
        QCOMPARE(view->sheetPath(), std::vector<int>{0});
        QCOMPARE(view->selection().kind, SchematicView::Selection::Kind::Text);
        dialog->findChild<QCheckBox*>("texts")->setChecked(false);
        QCOMPARE(results->topLevelItemCount(), 1);
        dialog->findChild<QLineEdit*>("with")->setText("MEAS");
        dialog->findChild<QPushButton*>("replaceAll")->click();
        QCOMPARE(QString::fromStdString(schematic.labels[0].net), QString("MEAS"));
        QCOMPARE(QString::fromStdString(schematic.children[0].texts[0].text), QString("sense amplifier"));
        QCOMPARE(results->topLevelItemCount(), 0);
        QVERIFY(window.session().undo());
        QCOMPARE(QString::fromStdString(schematic.labels[0].net), QString("SENSE"));
        dialog->close();
    }

    void theTableOfPlacementRotationsIsEditedInItsWindow() {
        MainWindow window;
        window.session().board = sample();
        window.session().notify();
        QAction* action = window.findChild<QAction*>("cmd:Placement Rotations...");
        QVERIFY(action);
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("placementRotations");
            QVERIFY(dialog);
            auto* table = dialog->findChild<QTableWidget*>("rotations");
            QCOMPARE(table->rowCount(), 0);
            dialog->findChild<QPushButton*>("add")->click();
            QCOMPARE(table->rowCount(), 1);
            table->item(0, 0)->setText("SOT-23*");
            table->item(0, 1)->setText("180");
            dialog->accept();
        });
        action->trigger();
        QCOMPARE(window.session().board.placementRotations.size(), std::size_t{1});
        QCOMPARE(window.session().board.placementRotations.at("SOT-23*"), 180.0);
        QVERIFY(window.session().undo());
        QVERIFY(window.session().board.placementRotations.empty());
        // JLCPCB's corrections in one click; a row typed first stays as it is.
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("placementRotations");
            QVERIFY(dialog);
            auto* table = dialog->findChild<QTableWidget*>("rotations");
            dialog->findChild<QPushButton*>("add")->click();
            table->item(0, 0)->setText("SOT-23*");
            table->item(0, 1)->setText("180");
            dialog->findChild<QPushButton*>("jlcpcb")->click();
            QVERIFY(table->rowCount() > 40);
            dialog->accept();
        });
        action->trigger();
        QCOMPARE(window.session().board.placementRotations.at("SOT-23*"), 180.0);
        QCOMPARE(window.session().board.placementRotations.at("SOIC-*"), 270.0);
        // The two rows that also move the part bring their move along, and it shows in the window again.
        QCOMPARE(window.session().board.placementOffsets.size(), std::size_t{2});
        QCOMPARE(window.session().board.placementOffsets.at("USB_C_Receptacle_XKB_U262-16XN-4BVC11*"), (Point{fromMm(1.44), 0}));
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("placementRotations");
            QVERIFY(dialog);
            auto* table = dialog->findChild<QTableWidget*>("rotations");
            bool shown = false;
            for (int r = 0; r < table->rowCount(); ++r) {
                if (table->item(r, 0)->text() == "PinHeader_2x05_P1.27mm_Vertical*") {
                    shown = table->item(r, 2)->text() == "2.54" && table->item(r, 3)->text() == "0.635";
                    table->item(r, 3)->setText("");   // an empty cell is no move
                }
            }
            QVERIFY(shown);
            dialog->accept();
        });
        action->trigger();
        QCOMPARE(window.session().board.placementOffsets.at("PinHeader_2x05_P1.27mm_Vertical*"), (Point{fromMm(2.54), 0}));
    }

    void theBoxOfASheetIsRenamedAndLosesAPinInItsWindow() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* tabs = window.findChild<QTabWidget*>();
        auto* schematic = window.findChild<SchematicView*>();
        tabs->setCurrentWidget(schematic->parentWidget());
        QVERIFY(schematic->addSheet({fromMm(10.16), fromMm(-12.7)}, "filter"));
        QVERIFY(schematic->addSheet({fromMm(60.96), fromMm(-12.7)}, "second", "filter"));
        QVERIFY(schematic->addSheetPin(0, {fromMm(10.16), fromMm(-5.08)}, "IN"));
        QVERIFY(schematic->addSheetPin(0, {fromMm(10.16), fromMm(-7.62)}, "EN"));
        const Schematic& top = schematic->sheet();
        QCOMPARE(top.boxes[1].pins.size(), std::size_t{2});  // the box that repeats has them too
        schematic->select({SchematicView::Selection::Kind::Sheet, 0});
        QAction* properties = window.findChild<QAction*>("cmd:Properties...");
        QVERIFY(properties);
        // The window waits for an answer: it is worked from a timer.
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("sheetBox");
            QVERIFY(dialog);
            auto* pins = dialog->findChild<QListWidget*>("pins");
            QCOMPARE(pins->count(), 2);
            auto* remove = dialog->findChild<QPushButton*>("removePin");
            QVERIFY(!remove->isEnabled());
            pins->setCurrentRow(1);
            QVERIFY(remove->isEnabled());
            remove->click();
            QCOMPARE(pins->count(), 1);
            dialog->findChild<QLineEdit*>("name")->setText("input filter");
            dialog->accept();
        });
        properties->trigger();
        QCOMPARE(QString::fromStdString(top.boxes[0].name), QString("input filter"));
        QCOMPARE(top.boxes[0].pins.size(), std::size_t{1});
        QCOMPARE(QString::fromStdString(top.boxes[0].pins[0].name), QString("IN"));
        QCOMPARE(top.boxes[1].pins.size(), std::size_t{1});
        QCOMPARE(QString::fromStdString(top.boxes[1].copyOf), QString("input filter"));
        // Both changes are one step back.
        QVERIFY(window.session().undo());
        QCOMPARE(QString::fromStdString(top.boxes[0].name), QString("filter"));
        QCOMPARE(top.boxes[0].pins.size(), std::size_t{2});
        QCOMPARE(top.boxes[1].pins.size(), std::size_t{2});
        // Cancelled, nothing changes and nothing is added to the history.
        schematic->select({SchematicView::Selection::Kind::Sheet, 0});
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("sheetBox");
            dialog->findChild<QListWidget*>("pins")->setCurrentRow(0);
            dialog->findChild<QPushButton*>("removePin")->click();
            dialog->reject();
        });
        properties->trigger();
        QCOMPARE(top.boxes[0].pins.size(), std::size_t{2});

        // Pins for the hierarchical names inside the sheet, brought in by a button: an output on the right edge.
        {
            Schematic& inside = window.session().board.schematic.children[0];
            SchLabel out{"OUT", {fromMm(50.8), 0}};
            out.hierarchical = true;
            out.shape = LabelShape::Output;
            SchLabel in{"IN", {0, 0}};
            in.hierarchical = true;
            in.shape = LabelShape::Input;
            inside.labels.push_back(out);
            inside.labels.push_back(in);
        }
        schematic->select({SchematicView::Selection::Kind::Sheet, 0});
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("sheetBox");
            auto* pins = dialog->findChild<QListWidget*>("pins");
            dialog->findChild<QPushButton*>("syncPins")->click();
            QCOMPARE(pins->count(), 3);
            QVERIFY(!pins->findItems("OUT", Qt::MatchExactly).isEmpty());
            dialog->accept();
        });
        properties->trigger();
        QCOMPARE(top.boxes[0].pins.size(), std::size_t{3});
        const SheetPin& added = top.boxes[0].pins.back();
        QCOMPARE(QString::fromStdString(added.name), QString("OUT"));
        QCOMPARE(added.shape, LabelShape::Output);
        QCOMPARE(added.at.x, top.boxes[0].position.x + top.boxes[0].width);   // on the right edge
        QCOMPARE(top.boxes[0].pins[0].shape, LabelShape::Input);                 // IN took the shape of its name
        QCOMPARE(top.boxes[1].pins.size(), std::size_t{3});                       // the box that repeats follows
        QVERIFY(QString::fromStdString(ctrleda::io::renderSchematicSvg(top)).contains(">OUT</title>"));
    }

    void anOpeningForTheSelectedPartIsCutIntoTheEnclosure() {
        MainWindow window;
        Board board = sample();
        // A body of 4 x 3 x 2 mm for the first part; the others have no 3D model.
        Mesh3 mesh;
        const float c[8][3] = {{-2, -1.5f, 0}, {2, -1.5f, 0}, {2, 1.5f, 0}, {-2, 1.5f, 0}, {-2, -1.5f, 2}, {2, -1.5f, 2}, {2, 1.5f, 2}, {-2, 1.5f, 2}};
        const int faces[12][3] = {{0, 1, 2}, {0, 2, 3}, {4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4}, {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}};
        for (const auto& face : faces) {
            for (int corner : face) {
                for (int k = 0; k < 3; ++k) mesh.vertices.push_back(c[corner][k]);
            }
            mesh.colours.push_back(0x202020);
        }
        board.footprints[0].model = finishMesh(std::move(mesh));
        board.footprints[1].model.reset();
        window.session().board = board;
        window.session().notify();
        QAction* cut = window.findChild<QAction*>("cmd:Opening in the Enclosure for the Selected Part");
        QVERIFY(cut);
        auto* view = window.findChild<BoardView*>();
        view->select({BoardView::Selection::Kind::Footprint, 0});
        // No enclosure yet: nothing happens.
        cut->trigger();
        QVERIFY(window.session().board.parts.empty());
        window.session().board.parts.push_back(makeEnclosure(window.session().board, "box", fromMm(0.5), fromMm(2), fromMm(20), fromMm(3)));
        window.session().notify();
        view->select({BoardView::Selection::Kind::Footprint, 0});
        cut->trigger();
        const MechPart& box = window.session().board.parts[0];
        QCOMPARE(box.openings.size(), std::size_t{1});
        QCOMPARE(box.openings[0].height, fromMm(2.6));
        QVERIFY(box.openings[0].width == fromMm(4.6) || box.openings[0].width == fromMm(3.6));
        // A part without a 3D model gets no opening and is named; one step back takes the opening away.
        view->select({BoardView::Selection::Kind::Footprint, 1});
        cut->trigger();
        QCOMPARE(window.session().board.parts[0].openings.size(), std::size_t{1});
        QVERIFY(window.statusBar()->currentMessage().contains(QString::fromStdString(window.session().board.footprints[1].reference)));
        QVERIFY(window.session().undo());
        QVERIFY(window.session().board.parts[0].openings.empty());
        // Round: a circle as wide as the larger side.
        QAction* round = window.findChild<QAction*>("cmd:Round Opening in the Enclosure for the Selected Part");
        QVERIFY(round);
        view->select({BoardView::Selection::Kind::Footprint, 0});
        round->trigger();
        QCOMPARE(window.session().board.parts[0].openings.size(), std::size_t{1});
        QVERIFY(window.session().board.parts[0].openings[0].round);
        QCOMPARE(window.session().board.parts[0].openings[0].width, window.session().board.parts[0].openings[0].height);
        QVERIFY(window.session().board.parts[0].openings[0].width >= fromMm(3.6));
    }

    void assemblyVariantsAreEditedInTheirWindow() {
        MainWindow window;
        window.session().board = sample();
        window.session().notify();
        const std::string first = window.session().board.footprints[0].reference;
        QAction* action = window.findChild<QAction*>("cmd:Assembly Variants...");
        QVERIFY(action);
        // The window waits for an answer: it is worked from a timer.
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("variants");
            QVERIFY(dialog);
            auto* table = dialog->findChild<QTableWidget*>("parts");
            QCOMPARE(table->rowCount(), 0);
            QTimer::singleShot(0, dialog, [dialog] {
                for (QWidget* top : QApplication::topLevelWidgets()) {
                    if (auto* ask = qobject_cast<QInputDialog*>(top)) {
                        ask->setTextValue("basic");
                        ask->accept();
                    }
                }
            });
            dialog->findChild<QPushButton*>("add")->click();
            QCOMPARE(table->rowCount(), static_cast<int>(window.session().board.footprints.size()));
            table->item(0, 2)->setCheckState(Qt::Unchecked);
            table->item(1, 3)->setText("47k");
            table->item(1, 4)->setText("RC0603FR-0747KL");
            table->item(1, 5)->setText("manufacturer = Yageo; lcsc=C25819");
            QVERIFY(!dialog->findChild<QLabel*>("hint")->isVisible());
            // Found by the value of the variant, and only what differs.
            auto* find = dialog->findChild<QLineEdit*>("find");
            find->setText("47k");
            QVERIFY(!table->isRowHidden(1) && table->isRowHidden(0));
            find->clear();
            auto* differing = dialog->findChild<QCheckBox*>("differing");
            differing->setChecked(true);
            QVERIFY(!table->isRowHidden(0) && !table->isRowHidden(1));
            table->item(0, 2)->setCheckState(Qt::Checked);
            differing->setChecked(false);
            differing->setChecked(true);
            QVERIFY(table->isRowHidden(0));
            differing->setChecked(false);
            // Chosen together, left out together.
            table->selectAll();
            table->item(0, 2)->setCheckState(Qt::Unchecked);
            QCOMPARE(table->item(1, 2)->checkState(), Qt::Unchecked);
            table->clearSelection();
            table->item(1, 2)->setCheckState(Qt::Checked);
            QCOMPARE(table->item(0, 2)->checkState(), Qt::Unchecked);
            dialog->findChild<QCheckBox*>("showVariant")->setChecked(true);
            dialog->accept();
        });
        action->trigger();
        const Board& board = window.session().board;
        QCOMPARE(board.variants.size(), std::size_t{1});
        QCOMPARE(QString::fromStdString(board.variants[0].name), QString("basic"));
        QVERIFY(board.variants[0].notPlaced.count(first));
        QCOMPARE(board.variants[0].values.size(), std::size_t{1});
        QVERIFY(board.withVariant("basic").footprints[0].doNotPlace);
        QVERIFY(!board.footprints[0].doNotPlace);
        // The part number of the variant, and the variant shown in the windows.
        QCOMPARE(QString::fromStdString(board.withVariant("basic").footprints[1].fields.at("mpn")), QString("RC0603FR-0747KL"));
        QCOMPARE(QString::fromStdString(board.withVariant("basic").footprints[1].fields.at("manufacturer")), QString("Yageo"));
        QCOMPARE(QString::fromStdString(board.withVariant("basic").footprints[1].fields.at("lcsc")), QString("C25819"));
        QVERIFY(!board.footprints[1].fields.count("mpn") || board.footprints[1].fields.at("mpn") != "RC0603FR-0747KL");
        QCOMPARE(QString::fromStdString(board.shownVariant), QString("basic"));
        QVERIFY(window.windowTitle().contains("basic"));
        // The toolbar has a switch for it: there while the board has variants, and one step in the history.
        auto* quick = window.findChild<QComboBox*>("shownVariant");
        QVERIFY(quick);
        QCOMPARE(quick->count(), 2);
        QCOMPARE(quick->currentText(), QString("basic"));
        quick->setCurrentIndex(0);
        emit quick->activated(0);
        QVERIFY(window.session().board.shownVariant.empty());
        QVERIFY(!window.windowTitle().contains("basic"));
        quick->setCurrentIndex(1);
        emit quick->activated(1);
        QCOMPARE(QString::fromStdString(window.session().board.shownVariant), QString("basic"));
        QVERIFY(window.session().undo());
        QVERIFY(window.session().board.shownVariant.empty());
        QVERIFY(window.session().undo());
        QVERIFY(window.session().undo());
        QVERIFY(window.session().board.variants.empty());
        window.session().notify();
        QCOMPARE(quick->count(), 1);
    }

    void theKeptPictureOfTheBoardFollowsEveryChange() {
        ctrleda::mcp::Session session;
        session.board = sample();
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const QImage first = view.grab().toImage();
        QCOMPARE(view.grab().toImage(), first);  // nothing changed: the kept picture, the same pixels
        // A line on the silkscreen of the board: no copper changes, the picture does.
        FootprintGraphic line;
        line.kind = FootprintGraphic::Kind::Line;
        line.layer = DrawLayer::Silkscreen;
        line.a = {fromMm(3), fromMm(3)};
        line.b = {fromMm(25), fromMm(17)};
        line.width = fromMm(0.3);
        session.board.drawings.push_back(line);
        const QImage drawn = view.grab().toImage();
        QVERIFY(drawn != first);
        // The same line a little further: it is drawn where it is now.
        session.board.drawings.back().b = {fromMm(25), fromMm(5)};
        const QImage moved = view.grab().toImage();
        QVERIFY(moved != drawn);
        // The outline, the grid and a hidden copper layer each change it too.
        session.board.outline[2].x += fromMm(2);
        const QImage wider = view.grab().toImage();
        QVERIFY(wider != moved);
        view.setGridVisible(!view.gridVisible());
        QVERIFY(view.grab().toImage() != wider);
        // Back as it was: the very picture of the start.
        view.setGridVisible(!view.gridVisible());
        session.board.outline[2].x -= fromMm(2);
        session.board.drawings.pop_back();
        QCOMPARE(view.grab().toImage(), first);
    }

    void aDraggedPartIsDrawnOverThePictureOfTheRest() {
        ctrleda::mcp::Session session;
        session.board = sample();
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const Footprint& r1 = session.board.footprints[0];
        // Near a corner of the pad: in its middle is its number, whose edges are drawn twice once the part is let go.
        const QPoint beside(-8, 8);
        const QPoint oldPad = view.toScreen(padPosition(r1, r1.pads[0])).toPoint() + beside;
        const QImage before = view.grab().toImage();
        // Drag R1 five millimetres to the right and three up, and look at it before letting go.
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, at(view, 8, 10));
        QTest::mouseMove(&view, at(view, 10, 11));
        QTest::mouseMove(&view, at(view, 13, 13));
        const QPoint newPad = view.toScreen(padPosition(r1, r1.pads[0])).toPoint() + beside;
        QVERIFY(newPad != oldPad);
        const QImage during = view.grab().toImage();
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at(view, 13, 13));
        const QImage after = view.grab().toImage();
        // The pad is where the part is now, and gone from where it was, while dragging as after.
        QCOMPARE(during.pixel(newPad), after.pixel(newPad));
        QVERIFY(during.pixel(newPad) != before.pixel(newPad));
        QCOMPARE(during.pixel(oldPad), after.pixel(oldPad));
        QVERIFY(during.pixel(oldPad) != before.pixel(oldPad));
        // Let go, the picture is drawn of the whole board again: as it is drawn without the kept picture.
        qputenv("CTRLEDA_NO_PAINT_CACHE", "1");
        const QImage fresh = view.grab().toImage();
        qunsetenv("CTRLEDA_NO_PAINT_CACHE");
        QCOMPARE(after, fresh);
    }

    void whilePannedOrZoomedTheKeptPictureMovesAndIsDrawnAnewWhenTheViewRests() {
        ctrleda::mcp::Session session;
        session.board = sample();
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.grab();
        const auto fresh = [&] {
            qputenv("CTRLEDA_NO_PAINT_CACHE", "1");
            const QImage image = view.grab().toImage();
            qunsetenv("CTRLEDA_NO_PAINT_CACHE");
            return image;
        };
        // Zoomed in with the wheel: the picture follows at once, roughly, and sharp once the wheel rests.
        const QPoint middle(450, 300);
        QWheelEvent wheel(middle, view.mapToGlobal(middle), QPoint(), QPoint(0, 240), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&view, &wheel);
        const QImage quick = view.grab().toImage();
        const QImage sharp = fresh();
        QCOMPARE(quick.size(), sharp.size());
        QTest::qWait(400);
        QCOMPARE(view.grab().toImage(), sharp);
        // Panned with the middle button: the same.
        QTest::mousePress(&view, Qt::MiddleButton, Qt::NoModifier, middle);
        QTest::mouseMove(&view, middle + QPoint(40, 25));
        QTest::mouseRelease(&view, Qt::MiddleButton, Qt::NoModifier, middle + QPoint(40, 25));
        const QImage panned = fresh();
        QTest::qWait(400);
        QCOMPARE(view.grab().toImage(), panned);
    }

    void the3dViewIsDrawnByTheGraphicsCardWhenThereIsOne() {
        GlRenderer card;
        if (!card.ready()) QSKIP("no OpenGL here");
        ctrleda::mcp::Session session;
        session.board = sample();
        ctrleda::io::SceneOptions options;
        options.labels = false;
        const ctrleda::io::Scene scene = ctrleda::io::buildScene(session.board, options);
        const ctrleda::io::Camera camera = ctrleda::io::fitCamera(scene, 640, 400, -30, 50);
        const QImage picture = card.render(scene, 1, camera, 0x101418);
        QVERIFY(!picture.isNull());
        QCOMPARE(picture.size(), QSize(640, 400));
        // The background at the corner, the green board in the middle, as io::render draws them.
        QCOMPARE(QColor(picture.pixel(2, 2)), QColor(0x10, 0x14, 0x18));
        const QColor middle(picture.pixel(320, 200));
        QVERIFY(middle.green() > middle.red() && middle.green() > middle.blue());
        const ctrleda::io::Frame frame = ctrleda::io::render(scene, camera, 0x101418, 1);
        const unsigned char* own = &frame.rgb[(200 * 640 + 320) * 3];
        QVERIFY(own[1] > own[0] && own[1] > own[2]);
        // A second picture of the same scene is the same; the scene is not sent again.
        QCOMPARE(card.render(scene, 1, camera, 0x101418), picture);
        // Twice as many pixels on a screen of a high resolution.
        QCOMPARE(card.render(scene, 1, camera, 0x101418, 2).size(), QSize(1280, 800));
    }

    void aNotchOfTheWheelGlidesAndKeepsThePointUnderTheMouse() {
        qputenv("CTRLEDA_SMOOTH_ZOOM", "1");
        ctrleda::mcp::Session session;
        session.board = sample();
        BoardView view(session);
        view.resize(900, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const QPoint mouse(300, 200);
        const Point under = view.toBoard(mouse);
        const double before = view.scale();
        QWheelEvent wheel(mouse, view.mapToGlobal(mouse), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&view, &wheel);
        // The first picture is part of the way, not all of it.
        const double first = view.scale();
        QVERIFY(first > before);
        QTRY_VERIFY_WITH_TIMEOUT(view.scale() > first, 1000);
        QTest::qWait(500);
        const double end = view.scale();
        const double notch = end / before;  // one notch, all of it
        QVERIFY(notch > 1.05);
        // Two notches quickly after each other go on from where the first would end.
        QCoreApplication::sendEvent(&view, &wheel);
        QCoreApplication::sendEvent(&view, &wheel);
        QTest::qWait(600);
        QVERIFY(std::abs(view.scale() / end - notch * notch) < 0.02);
        // The point under the mouse stayed there all along.
        const Point still = view.toBoard(mouse);
        QVERIFY(std::abs(toMm(still.x - under.x)) < 0.02);
        QVERIFY(std::abs(toMm(still.y - under.y)) < 0.02);
        qunsetenv("CTRLEDA_SMOOTH_ZOOM");
    }

    void aPluginIsInstalledAndWorksOnTheOpenBoard() {
        QTemporaryDir home, source;
        QVERIFY(home.isValid() && source.isValid());
        const auto put = [](const QString& path, const QByteArray& bytes) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(bytes);
        };
        // What a plugin.json must say.
        QString problem;
        QVERIFY(plugins::parseManifest("{\"id\":\"../up\",\"command\":\"x\"}", &problem).id.isEmpty());
        QVERIFY(!problem.isEmpty());
        QVERIFY(plugins::parseManifest("{\"id\":\"quiet\"}").id.isEmpty());
        QVERIFY(plugins::parseManifest("not json").id.isEmpty());
        const plugins::Plugin split = plugins::parseManifest("{\"id\":\"two\",\"command\":\"tool --fast \\\"a b\\\"\"}");
        QCOMPARE(split.command, QStringList({"tool", "--fast", "a b"}));

        // A plugin in Python that writes a text on the board.
        QString python = QStandardPaths::findExecutable(QStringLiteral("python3"));
        if (python.isEmpty()) python = QStandardPaths::findExecutable(QStringLiteral("python"));
        put(source.filePath("plugin.json"),
            QJsonDocument(QJsonObject{{"id", "writer"}, {"name", "Writer"}, {"version", "1"}, {"description", "Writes a word."},
                                      {"command", QJsonArray{python.isEmpty() ? QStringLiteral("python3") : python, "write.py"}}})
                .toJson());
        put(source.filePath("write.py"),
            "import json, sys\n"
            "def call(i, method, params):\n"
            "    sys.stdout.write(json.dumps({\"jsonrpc\": \"2.0\", \"id\": i, \"method\": method, \"params\": params}) + chr(10))\n"
            "    sys.stdout.flush()\n"
            "    return json.loads(sys.stdin.readline())\n"
            "call(1, \"initialize\", {})\n"
            "answer = call(2, \"tools/call\", {\"name\": \"drawing_add\", \"arguments\": {\"kind\": \"text\", \"text\": \"PLUGIN\", \"x1\": 5, \"y1\": 5}})\n"
            "print(\"drawn\" if \"result\" in answer else answer, file=sys.stderr)\n");
        QVERIFY(QDir().mkpath(source.filePath("data")));
        put(source.filePath("data/note.txt"), "kept with the plugin");
        const plugins::Plugin done = plugins::install(source.path(), home.path(), &problem);
        QCOMPARE(done.id, QStringLiteral("writer"));
        QVERIFY(QFile::exists(home.filePath("writer/data/note.txt")));
        QCOMPARE(plugins::installed(home.path()).size(), std::size_t(1));
        QCOMPARE(plugins::commandLine(done).last(), QDir::cleanPath(home.filePath("writer/write.py")));
        // A folder that is no plugin is neither listed nor removed.
        QVERIFY(QDir().mkpath(home.filePath("other")));
        QVERIFY(!plugins::remove(home.path(), QStringLiteral("other")));
        QVERIFY(QDir(home.filePath("other")).exists());
        QCOMPARE(plugins::installed(home.path()).size(), std::size_t(1));
        // Installed again: the new copy replaces the old one.
        put(source.filePath("data/note.txt"), "newer");
        QVERIFY(!plugins::install(source.path(), home.path()).id.isEmpty());
        QFile note(home.filePath("writer/data/note.txt"));
        QVERIFY(note.open(QIODevice::ReadOnly));
        QCOMPARE(note.readAll(), QByteArray("newer"));
        note.close();
        QVERIFY(!QDir(home.filePath("writer.new")).exists());

        ctrleda::mcp::Session session;
        session.board = sample();
        const std::size_t before = session.board.drawings.size();
        PluginsDialog dialog(session, home.path());
        QCOMPARE(dialog.pluginCount(), 1);
        if (!python.isEmpty()) {
            dialog.run(0, true);
            QTRY_VERIFY_WITH_TIMEOUT(!dialog.busy(), 30000);
            QTRY_VERIFY(dialog.log().contains(QStringLiteral("exit code 0")));
            QVERIFY(dialog.log().contains(QStringLiteral("drawn")));
            QCOMPARE(session.board.drawings.size(), before + 1);
            QCOMPARE(session.board.drawings.back().text, std::string("PLUGIN"));
        }
        // A program that is not there: the window says so.
        put(home.filePath("writer/plugin.json"), "{\"id\":\"writer\",\"name\":\"Writer\",\"command\":[\"no-such-program-ctrleda\"]}");
        PluginsDialog broken(session, home.path());
        broken.run(0, true);
        QTRY_VERIFY_WITH_TIMEOUT(broken.log().contains(QStringLiteral("could not be started")), 10000);
        broken.removePlugin(0);
        QCOMPARE(broken.pluginCount(), 0);
        QVERIFY(broken.changed());
        QVERIFY(!QDir(home.filePath("writer")).exists());
    }

    void anAgentWorksOnTheOpenBoardOverHttp() {
        ctrleda::mcp::Session session;
        session.board = sample();
        int changes = 0;
        session.onChange = [&] { ++changes; };
        McpHttpServer server(session, QStringLiteral("key"));
        QVERIFY(server.start(18765));
        const QUrl url(server.address());

        const auto post = [&](const QByteArray& body, const QByteArray& extra = {}) {
            QTcpSocket socket;
            socket.connectToHost(url.host(), static_cast<quint16>(url.port()));
            if (!socket.waitForConnected(3000)) {
                return QByteArray("no connection");
            }
            socket.write("POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nAuthorization: Bearer key\r\n" + extra +
                         "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            QByteArray answer;
            while (socket.state() != QAbstractSocket::UnconnectedState || socket.bytesAvailable() > 0) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
                answer += socket.readAll();
            }
            return answer;
        };

        QByteArray answer = post(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})");
        QVERIFY(answer.startsWith("HTTP/1.1 200 OK"));
        QVERIFY(answer.contains("\"name\":\"ctrleda\""));

        QVERIFY(post(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").startsWith("HTTP/1.1 202"));
        QVERIFY(post(R"({"jsonrpc":"2.0","id":1,"method":"ping"})", "Origin: https://example.com\r\n").startsWith("HTTP/1.1 403"));

        // A name that only begins like this computer is somebody else's; this computer itself may ask.
        QVERIFY(post(R"({"jsonrpc":"2.0","id":1,"method":"ping"})", "Origin: http://localhost.example.com\r\n").startsWith("HTTP/1.1 403"));
        QVERIFY(post(R"({"jsonrpc":"2.0","id":1,"method":"ping"})", "Origin: http://127.0.0.1.example.com:80\r\n").startsWith("HTTP/1.1 403"));
        QVERIFY(post(R"({"jsonrpc":"2.0","id":1,"method":"ping"})", "Origin: http://localhost:5173\r\n").startsWith("HTTP/1.1 200"));
        // An export that cannot be written is an answer, not the end of the program.
        answer = post(R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"export_odb","arguments":{"path":""}}})");
        QVERIFY(answer.contains("\"isError\":true"));

        // The agent routes the board that is open in the session.
        answer = post(R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"autoroute","arguments":{}}})");
        QVERIFY(answer.contains("\"isError\":false"));
        QVERIFY(!session.board.tracks.empty());
        QVERIFY(findAirwires(session.board).empty());
        QVERIFY(changes > 0);
        // ... and the person at the window can undo it.
        QVERIFY(session.undo());
        QVERIFY(session.board.tracks.empty());
    }

    void unsavedWorkIsCopiedAndRecoveredAfterACrash() {
        const QDir copies(Recovery::folder());
        const auto files = [&] { return copies.entryList({"*.ctrlboard", "*.json"}, QDir::Files).size(); };
        QTemporaryDir folder;
        const QString path = folder.filePath("doska.ctrlboard");
        ctrleda::io::saveBoard(sample(), path.toStdString());
        {
            MainWindow window;
            QVERIFY(window.openFile(path));
            // Nothing changed: no copy.
            QVERIFY(!window.keepCopy());
            QCOMPARE(files(), 0);
            // A change: a copy of the board and what it is, kept while the window lives and not offered meanwhile.
            window.boardView()->select({BoardView::Selection::Kind::Footprint, 0});
            window.boardView()->rotateSelected();
            QVERIFY(window.keepCopy());
            QCOMPARE(files(), 2);
            QVERIFY(!window.keepCopy());   // the same board again: written once
            QVERIFY(Recovery::orphans().empty());
            QCOMPARE(ctrleda::io::readBoard(Recovery::read(window.recovery().id())).footprints[0].rotation, 90.0);
            // Saved: the copy goes.
            window.findChild<QAction*>("cmd:Save")->trigger();
            QCOMPARE(files(), 0);
            QCOMPARE(ctrleda::io::loadBoard(path.toStdString()).footprints[0].rotation, 90.0);
            // Changed again and the window closed without saving, on purpose: no copy is left behind either.
            window.boardView()->rotateSelected();
            QVERIFY(window.keepCopy());
        }
        QCOMPARE(files(), 0);
        QCOMPARE(copies.entryList({"*.lock"}, QDir::Files).size(), 0);

        // A crash: the copy and its description stay, the program that held them is gone (its lock names a
        // process that does not run).
        ctrleda::core::Board lost = sample();
        lost.footprints[0].rotation = 180;
        const std::string lostText = ctrleda::io::writeBoard(lost);
        QVERIFY(QDir().mkpath(copies.path()));
        const auto leave = [&](const QString& id, const QString& name, const QString& file, const QString& made) {
            QFile board(copies.filePath(id + ".ctrlboard"));
            QVERIFY(board.open(QIODevice::WriteOnly));
            board.write(QByteArray::fromStdString(lostText));
            QFile about(copies.filePath(id + ".json"));
            QVERIFY(about.open(QIODevice::WriteOnly));
            about.write(QJsonDocument(QJsonObject{{"name", name}, {"path", file}, {"made", made}}).toJson());
        };
        leave("crash-1", "doska.ctrlboard", path, "2026-12-14T10:00:00.000Z");
        leave("crash-2", "Untitled", "", "2026-12-14T11:00:00.000Z");
        {
            QFile lock(copies.filePath("crash-2.lock"));
            QVERIFY(lock.open(QIODevice::WriteOnly));
            lock.write("2147483000\nctrlEDA-tests\n" + QSysInfo::machineHostName().toUtf8() + "\n");
        }
        // A copy of a window that runs is not offered.
        Recovery running;
        QVERIFY(running.store(lostText, "running", ""));
        std::vector<Recovery::Entry> left = Recovery::orphans();
        QCOMPARE(left.size(), std::size_t(2));
        QCOMPARE(left[0].id, QString("crash-2"));   // the newest first
        QCOMPARE(left[0].path, QString());
        QCOMPARE(left[1].path, path);
        QVERIFY(left[1].fileSaved.isValid());       // the file was saved after the copy was made: told
        QVERIFY(left[1].fileSaved > left[1].made);

        MainWindow window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        // The window offers them; Later leaves them for the next start.
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog && dialog->objectName() == "recovery");
            QCOMPARE(dialog->findChild<QListWidget*>("copies")->count(), 2);
            QVERIFY(dialog->findChild<QListWidget*>("copies")->item(1)->text().contains("doska.ctrlboard"));
            dialog->findChild<QPushButton*>("later")->click();
        });
        window.offerRecovery();
        QCOMPARE(Recovery::orphans().size(), std::size_t(2));
        // Delete Copy asks first; the copy of the board never saved goes.
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QTimer::singleShot(0, [] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                box->button(QMessageBox::Yes)->click();
            });
            dialog->findChild<QPushButton*>("delete")->click();
            // ... then Recover takes the other one.
            QCOMPARE(dialog->findChild<QListWidget*>("copies")->count(), 1);
            dialog->findChild<QPushButton*>("recover")->click();
        });
        window.offerRecovery();
        // The board of the copy, unsaved, under its file; the copy is now the window's own.
        QCOMPARE(window.session().board.footprints[0].rotation, 180.0);
        QVERIFY(window.windowTitle().startsWith("doska.ctrlboard *"));
        QVERIFY(Recovery::orphans().empty());
        QVERIFY(window.recovery().hasCopy());
        QVERIFY(!QFileInfo::exists(copies.filePath("crash-1.json")));
        QVERIFY(!QFileInfo::exists(copies.filePath("crash-2.json")));
        // Saved: it goes to its file and no copy is left.
        window.findChild<QAction*>("cmd:Save")->trigger();
        QCOMPARE(ctrleda::io::loadBoard(path.toStdString()).footprints[0].rotation, 180.0);
        QVERIFY(!window.recovery().hasCopy());
        QVERIFY(!window.windowTitle().contains('*'));
    }


    void theLibrariesAreReadBesideTheWindow() {
        QTemporaryDir folder;
        std::vector<ctrleda::core::Footprint> footprints;
        for (int i = 0; i < 6; ++i) {
            ctrleda::core::Footprint part = ctrleda::core::basicFootprints().at("R_0603");
            part.name = "Beside_" + std::to_string(i);
            footprints.push_back(part);
            ctrleda::io::writeTextFile(folder.filePath(QStringLiteral("lib%1.ctrllib").arg(i)).toStdString(),
                                         ctrleda::io::writeLibrary(footprints, {}, false));
        }
        qputenv("CTRLEDA_LIBRARIES", folder.path().toUtf8());
        {
            MainWindow window;
            QSignalSpy ready(&window, &MainWindow::librariesReady);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            // The window is up and answers while the files are read; then the parts are all there.
            QVERIFY(ready.count() == 1 || ready.wait(10000));
            QCOMPARE(window.session().library.count("Beside_5"), std::size_t(1));
            QCOMPARE(window.session().footprintLibrary.at("Beside_0"), std::string("lib5"));   // the last file wins
        }
        qputenv("CTRLEDA_LIBRARIES", "none");
    }


    void pricesComeFromFarnellTmeAndDigikey() {
        // The three suppliers' APIs stand in for themselves on this computer, answering as they do.
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QStringList asked;
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket* socket = server.nextPendingConnection();
            auto* text = new QByteArray;
            connect(socket, &QTcpSocket::readyRead, socket, [socket, text, &asked] {
                *text += socket->readAll();
                const int end = text->indexOf("\r\n\r\n");
                if (end < 0) return;
                const QByteArray head = text->left(end);
                const int length = QRegularExpression(QStringLiteral("(?i)content-length: *(\\d+)")).match(QString::fromUtf8(head)).captured(1).toInt();
                if (text->size() < end + 4 + length) return;
                const QByteArray body = text->mid(end + 4, length);
                asked << QString::fromUtf8(head + "\n" + body);
                const QString line = QString::fromUtf8(head.left(head.indexOf("\r\n")));
                QByteArray answer;
                if (line.contains(QStringLiteral("/auth/token")) || line.contains(QStringLiteral("/oauth2/token"))) {
                    answer = R"({"access_token":"granted","token_type":"Bearer","expires_in":300})";
                } else if (line.contains(QStringLiteral("/catalog/products"))) {
                    answer = R"({"manufacturerPartNumberSearchReturn":{"numberOfResults":2,"products":[
                        {"sku":"9330364","translatedManufacturerPartNumber":"RC0603FR-0710KL","translatedMinimumOrderQuality":10,
                         "prices":[{"from":10,"to":99,"cost":0.012},{"from":100,"to":999999,"cost":0.006}],"stock":{"level":9000}},
                        {"sku":"1111111","translatedManufacturerPartNumber":"RC0603FR-0710KLX","prices":[{"from":1,"to":9,"cost":0.5}],"stock":{"level":1}}]}})";
                } else if (line.contains(QStringLiteral("/products/data"))) {
                    answer = R"({"status":"OK","data":{"elements":[{"symbol":"RC0603FR-0710KL","stock_quantity":250000,
                        "prices":{"elements":[{"amount":100,"price":0.0071},{"amount":1000,"price":0.0031}],"currency":"EUR","type":"NET"}}]}})";
                } else if (line.contains(QStringLiteral("/productdetails"))) {
                    answer = R"J({"Product":{"ManufacturerProductNumber":"RC0603FR-0710KL","ProductVariations":[
                        {"DigiKeyProductNumber":"311-10.0KHRCT-ND","PackageType":{"Name":"Cut Tape (CT)"},"StandardPricing":[{"BreakQuantity":1,"UnitPrice":0.1}],
                         "QuantityAvailableforPackageType":4215,"MinimumOrderQuantity":1}]},"SearchLocaleUsed":{"Currency":"EUR"}})J";
                }
                const QByteArray status = answer.isEmpty() ? "404 Not Found" : "200 OK";
                socket->write("HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(answer.size()) +
                              "\r\nConnection: close\r\n\r\n" + answer);
                socket->disconnectFromHost();
                delete text;
            });
        });
        const QByteArray here = "http://127.0.0.1:" + QByteArray::number(server.serverPort());
        qputenv("CTRLEDA_SUPPLIER_FARNELL_URL", here);
        qputenv("CTRLEDA_SUPPLIER_TME_URL", here);
        qputenv("CTRLEDA_SUPPLIER_DIGIKEY_URL", here);
        {
            QSettings stored;
            for (const char* key : {"mouserKey", "farnellKey", "tmeToken", "tmeSecret", "digikeyId", "digikeySecret"}) stored.remove(QStringLiteral("cost/") + QLatin1String(key));
        }
        ctrleda::mcp::Session session;
        session.board.setRectangularOutline(fromMm(30), fromMm(20));
        Footprint part = ctrleda::core::basicFootprints().at("R_0603");
        part.reference = "R1";
        part.fields["mpn"] = "RC0603FR-0710KL";
        session.board.footprints.push_back(part);
        BomCostDialog dialog(session);
        dialog.findChild<QLineEdit*>("farnellKey")->setText("key-f");
        dialog.findChild<QLineEdit*>("farnellStore")->setText("sk.farnell.com");
        dialog.findChild<QLineEdit*>("tmeToken")->setText("token-t");
        dialog.findChild<QLineEdit*>("tmeSecret")->setText("secret-t");
        dialog.findChild<QLineEdit*>("digikeyId")->setText("id-d");
        dialog.findChild<QLineEdit*>("digikeySecret")->setText("secret-d");
        QCOMPARE(dialog.fetchFromSuppliers(), 3);
        std::set<std::string> suppliers;
        for (const auto& offer : session.board.offers) suppliers.insert(offer.supplier);
        QCOMPARE(suppliers, (std::set<std::string>{"Farnell", "TME", "DigiKey"}));
        // Only the part asked for, not the like-named one Farnell's search also found.
        QCOMPARE(std::count_if(session.board.offers.begin(), session.board.offers.end(), [](const auto& offer) { return offer.sku == "1111111"; }), 0L);
        // TME's offer knows the maker's number it was asked under.
        QVERIFY(std::any_of(session.board.offers.begin(), session.board.offers.end(), [](const auto& offer) { return offer.supplier == "TME" && offer.mpn == "RC0603FR-0710KL"; }));
        // What was asked: Farnell by the maker's number in the store, TME and DigiKey with their tokens.
        const QString all = asked.join(QStringLiteral("\n----\n"));
        QVERIFY2(all.contains(QStringLiteral("term=manuPartNum:RC0603FR-0710KL")) && all.contains(QStringLiteral("storeInfo.id=sk.farnell.com")), qPrintable(all));
        QVERIFY(all.contains(QStringLiteral("callInfo.apiKey=key-f")));
        QVERIFY(all.contains(QStringLiteral("Authorization: Basic ") + QString::fromLatin1(QByteArray("token-t:secret-t").toBase64())));
        QVERIFY(all.contains(QStringLiteral("grant_type=client_credentials")));
        QVERIFY(all.contains(QStringLiteral("/products/data?symbols")));
        QVERIFY(all.contains(QStringLiteral("scope")) && all.contains(QStringLiteral("country=SK")));
        QVERIFY(all.contains(QStringLiteral("client_id=id-d")));
        QVERIFY(all.contains(QStringLiteral("/products/v4/search/RC0603FR-0710KL/productdetails")));
        QVERIFY(all.contains(QStringLiteral("X-DIGIKEY-Client-Id: id-d"), Qt::CaseInsensitive));
        QVERIFY(all.contains(QStringLiteral("Authorization: Bearer granted")));
        // The cheapest of them all for 1 piece and for 1000 is worked out from these offers.
        dialog.recompute();
        QVERIFY(!dialog.findChild<QLabel*>("summary")->text().isEmpty());
        for (const char* name : {"CTRLEDA_SUPPLIER_FARNELL_URL", "CTRLEDA_SUPPLIER_TME_URL", "CTRLEDA_SUPPLIER_DIGIKEY_URL"}) qunsetenv(name);
    }

    void whatIsDrawnOnEdgeCutsIsTheBoard() {
        QSettings().setValue("board/drawLayer", "F.SilkS");
        MainWindow window;
        window.resize(1300, 850);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        Board& board = window.session().board;
        QVERIFY(board.outlineIsPreset());   // the 100 x 80 mm nobody asked for
        auto* view = window.findChild<BoardView*>();
        auto* layers = window.findChild<QTreeWidget*>("layerList");
        const auto rowOf = [&](const QString& name) {
            for (int i = 0; i < layers->topLevelItemCount(); ++i) if (layers->topLevelItem(i)->text(1) == name) return layers->topLevelItem(i);
            return static_cast<QTreeWidgetItem*>(nullptr);
        };
        // Edge.Cuts is chosen in the panel, then the line tool: it draws there, and the panel goes on saying so.
        QTest::mouseClick(layers->viewport(), Qt::LeftButton, Qt::NoModifier, [&] { layers->scrollToItem(rowOf("Edge.Cuts")); return layers->visualItemRect(rowOf("Edge.Cuts")).center(); }());
        QCOMPARE(layers->currentItem()->text(1), QString("Edge.Cuts"));
        window.findChild<QAction*>("cmd:Draw a Line")->trigger();
        QCOMPARE(view->drawingLayer(), DrawLayer::Edge);
        QCOMPARE(layers->currentItem()->text(1), QString("Edge.Cuts"));
        QCOMPARE(window.findChild<QComboBox*>("drawLayer")->currentText(), QString("Edge.Cuts"));
        // A smaller board drawn inside the preset one is the board, no opening in it.
        for (Point p : {Point{fromMm(20), fromMm(20)}, Point{fromMm(70), fromMm(20)}, Point{fromMm(70), fromMm(50)}, Point{fromMm(20), fromMm(50)}}) view->drawTo(p);
        QCOMPARE(board.drawings.size(), std::size_t{3});
        QCOMPARE(ctrleda::core::openEdgeEnds(board).size(), std::size_t{2});
        view->drawTo({fromMm(20), fromMm(20)});
        QVERIFY(board.drawings.empty());
        QVERIFY(board.cutouts.empty());
        QCOMPARE(ctrleda::core::outlineSize(board.outline).width(), fromMm(50));
        QCOMPARE(ctrleda::core::outlineSize(board.outline).height(), fromMm(30));
        QCOMPARE(view->selection().kind, BoardView::Selection::Kind::Outline);
        // A line of another layer that is put on Edge.Cuts counts as well: here a circle, now an opening.
        FootprintGraphic circle;
        circle.kind = FootprintGraphic::Kind::Circle;
        circle.layer = DrawLayer::Drawings;
        circle.a = {fromMm(40), fromMm(35)};
        circle.radius = fromMm(4);
        board.drawings.push_back(circle);
        window.session().notify();
        QCOMPARE(board.drawings.size(), std::size_t{1});
        window.session().checkpoint();
        board.drawings[0].layer = DrawLayer::Edge;
        window.session().notify();
        QCOMPARE(board.cutouts.size(), std::size_t{1});
        QCOMPARE(view->selection().kind, BoardView::Selection::Kind::Cutout);
        window.findChild<QAction*>("cmd:Make the Cutout the Outline")->trigger();
        QVERIFY(board.cutouts.empty());
        QCOMPARE(ctrleda::core::outlineSize(board.outline).width(), fromMm(8));
        QVERIFY(window.session().undo());
        QCOMPARE(board.cutouts.size(), std::size_t{1});
        // A copper layer chosen again is the one worked on.
        QTest::mouseClick(layers->viewport(), Qt::LeftButton, Qt::NoModifier, [&] { layers->scrollToItem(rowOf("B.Cu")); return layers->visualItemRect(rowOf("B.Cu")).center(); }());
        QCOMPARE(layers->currentItem()->text(1), QString("B.Cu"));
        QCOMPARE(view->activeLayer(), 1);
    }

    void theShapeOfTheBoardComesFromACadDrawing() {
        const std::string text = "0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n70\n4\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n"
                                 "0\nLWPOLYLINE\n8\nEDGE\n70\n1\n10\n100\n20\n100\n10\n160\n20\n100\n10\n160\n20\n140\n10\n100\n20\n140\n"
                                 "0\nCIRCLE\n8\nHOLES\n10\n110\n20\n110\n40\n2\n0\nLINE\n8\nNOTES\n10\n0\n20\n0\n11\n5\n21\n5\n0\nENDSEC\n0\nEOF\n";
        Board board;
        board.setRectangularOutline(fromMm(100), fromMm(80));
        CadImportDialog dialog(board, ctrleda::io::readCad(text), "case.dxf");
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* said = dialog.findChild<QLabel*>("said");
        auto* ok = dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        QVERIFY2(said->text().contains(QLocale().toString(60.0, 'f', 2)) && ok->isEnabled(), qPrintable(said->text()));
        Board made = dialog.result();
        QCOMPARE(made.cutouts.size(), std::size_t{1});
        QCOMPARE(ctrleda::core::outlineSize(made.outline).low, (Point{0, 0}));
        dialog.findChild<QComboBox*>("place")->setCurrentIndex(2);
        QTRY_COMPARE(ctrleda::core::outlineSize(dialog.shapes().loops.front()).low, (Point{fromMm(20), fromMm(20)}));
        dialog.findChild<QComboBox*>("place")->setCurrentIndex(1);
        QTRY_COMPARE(ctrleda::core::outlineSize(dialog.shapes().loops.front()).low, (Point{fromMm(100), fromMm(100)}));
        // The unit by hand, without the layer of the holes.
        auto* unit = dialog.findChild<QComboBox*>("unit");
        unit->setCurrentIndex(unit->findData(25.4));
        auto* layers = dialog.findChild<QListWidget*>("cadLayers");
        QCOMPARE(layers->count(), 3);
        layers->item(1)->setCheckState(Qt::Unchecked);   // HOLES
        QTRY_COMPARE(dialog.shapes().loops.size(), std::size_t{1});
        QCOMPARE(ctrleda::core::outlineSize(dialog.result().outline).width(), fromMm(60 * 25.4));
        // As lines on a layer: one shape and one line, nothing of the outline changes.
        dialog.findChild<QComboBox*>("target")->setCurrentIndex(1);
        QTRY_VERIFY(!dialog.shapes().open.empty());
        made = dialog.result();
        QCOMPARE(made.outline, board.outline);
        QCOMPARE(made.drawings.size(), std::size_t{2});
        for (int i = 0; i < 3; ++i) layers->item(i)->setCheckState(Qt::Unchecked);
        QTRY_VERIFY(!ok->isEnabled());
        // An outline that is 0.2 mm open round a closed hole: the outline is the board, not the hole.
        const auto line = [](const char* x0, const char* y0, const char* x1, const char* y1) {
            return std::string("0\nLINE\n8\nA\n10\n") + x0 + "\n20\n" + y0 + "\n11\n" + x1 + "\n21\n" + y1 + "\n";
        };
        const std::string open = "0\nSECTION\n2\nENTITIES\n" + line("0", "0", "50", "0") + line("50", "0", "50", "30") + line("50", "30", "0", "30") + line("0", "30", "0", "0.2") +
                                 "0\nCIRCLE\n8\nA\n10\n10\n20\n10\n40\n2\n0\nENDSEC\n0\nEOF\n";
        CadImportDialog second(board, ctrleda::io::readCad(open), "open.dxf");
        QCOMPARE(ctrleda::core::outlineSize(second.result().outline).width(), fromMm(50));
        QCOMPARE(second.result().cutouts.size(), std::size_t{1});
    }

    void partNumbersAreTypedIntoTheBillOfMaterials() {
        ctrleda::mcp::Session session;
        Board& board = session.board;
        board.setRectangularOutline(fromMm(30), fromMm(20));
        for (int i = 1; i <= 3; ++i) {
            Footprint part = ctrleda::core::basicFootprints().at("R_0603");
            part.reference = "R" + std::to_string(i);
            part.value = i < 3 ? "10k" : "1k";
            part.doNotPlace = false;
            board.footprints.push_back(part);
        }
        ctrleda::core::SchSymbol symbol;
        symbol.reference = "R2";
        symbol.value = "10k";
        ctrleda::core::Schematic inner;
        inner.symbols.push_back(symbol);
        symbol.reference = "R1";
        board.schematic.symbols.push_back(symbol);
        board.schematic.addSheet({});
        board.schematic.children[0].symbols = inner.symbols;
        BomCostDialog dialog(session);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QVERIFY(!dialog.findChild<QWidget*>("accounts")->isVisible());
        auto* lines = dialog.findChild<QTableWidget*>("lines");
        QCOMPARE(lines->rowCount(), 2);
        QVERIFY(lines->isColumnHidden(10));   // no offers: no prices to show
        QVERIFY(!lines->item(0, 1)->flags().testFlag(Qt::ItemIsEditable));
        // Typed once, it goes to both parts of the line, on the board and on whatever sheet they are.
        lines->setCurrentCell(0, 5);
        lines->setFocus();
        QTest::keyClick(lines, Qt::Key_R);   // opens the cell
        auto* cell = qobject_cast<QLineEdit*>(QApplication::focusWidget());
        QVERIFY(cell);
        cell->clear();
        QTest::keyClicks(cell, "RC0603-10K");
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);
        QTRY_COMPARE(board.footprints[0].fields["mpn"], std::string("RC0603-10K"));
        QCOMPARE(board.footprints[1].fields["mpn"], std::string("RC0603-10K"));
        QCOMPARE(board.footprints[2].fields.count("mpn"), std::size_t(0));
        QCOMPARE(board.schematic.symbols[0].fields["mpn"], std::string("RC0603-10K"));
        QCOMPARE(board.schematic.children[0].symbols[0].fields["mpn"], std::string("RC0603-10K"));
        QVERIFY(dialog.isVisible());   // Enter ended the typing, not the window
        QTRY_COMPARE(lines->currentRow(), 0);
        // Only what is still missing.
        dialog.findChild<QCheckBox*>("missingOnly")->setChecked(true);
        QVERIFY(lines->isRowHidden(0) && !lines->isRowHidden(1));
        dialog.findChild<QCheckBox*>("missingOnly")->setChecked(false);
        // Two rows from a spreadsheet, and one step to take them back.
        QApplication::clipboard()->setText("Yageo\tA1\tC1\r\nVishay\tA2\tC2\r\n");
        lines->clearSelection();
        lines->setCurrentCell(0, 4);
        QTest::keySequence(lines, QKeySequence::Paste);
        QCOMPARE(board.footprints[0].fields["manufacturer"], std::string("Yageo"));
        QCOMPARE(board.footprints[1].fields["lcsc"], std::string("C1"));
        QCOMPARE(board.footprints[2].fields["mpn"], std::string("A2"));
        QCOMPARE(lines->item(1, 6)->text(), QString("C2"));
        QTest::keySequence(lines, QKeySequence::Undo);
        QCOMPARE(board.footprints[0].fields["mpn"], std::string("RC0603-10K"));
        QCOMPARE(board.footprints[2].fields.count("lcsc"), std::size_t(0));
        QCOMPARE(lines->item(0, 5)->text(), QString("RC0603-10K"));
        // Nothing on the board yet: the parts of the schematic are listed.
        board.footprints.clear();
        dialog.recompute();
        QCOMPARE(lines->rowCount(), 1);
        QCOMPARE(lines->item(0, 0)->text(), QString("R1 R2"));
    }

    void thePartsArePricedWithQuantityDiscounts() {
        MainWindow window;
        Board board;
        board.setRectangularOutline(fromMm(30), fromMm(20));
        for (int i = 1; i <= 4; ++i) {
            Footprint part = ctrleda::core::basicFootprints().at("R_0603");
            part.reference = "R" + std::to_string(i);
            part.value = "10k";
            part.fields["mpn"] = "RC0603FR-0710KL";
            board.footprints.push_back(part);
        }
        Footprint other = ctrleda::core::basicFootprints().at("R_0603");
        other.reference = "R5";
        other.value = "1k";
        board.footprints.push_back(other);
        ctrleda::core::Offer offer;
        offer.mpn = "RC0603FR-0710KL";
        offer.supplier = "Mouser";
        offer.sku = "603-RC0603FR-0710KL";
        offer.stock = 50000;
        offer.fetched = "2026-12-14";
        offer.breaks = {{1, 0.09}, {100, 0.008}};
        board.offers = {offer};
        window.session().board = board;
        window.session().notify();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QAction* action = window.findChild<QAction*>("cmd:Bill of Materials and Prices...");
        QVERIFY(action);
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog && dialog->objectName() == "bomCost");
            dialog->findChild<QLineEdit*>("currency")->setText("EUR");
            dialog->findChild<QDoubleSpinBox*>("sparePercent")->setValue(0);
            dialog->findChild<QSpinBox*>("spareMinimum")->setValue(0);
            // 20 boards: 80 pieces; 100 at 0.008 cost less than 80 at 0.09.
            dialog->findChild<QSpinBox*>("boards")->setValue(20);
            auto* lines = dialog->findChild<QTableWidget*>("lines");
            QCOMPARE(lines->rowCount(), 2);
            QCOMPARE(lines->item(0, 0)->text(), QString("R1 R2 R3 R4"));
            QCOMPARE(lines->item(0, 3)->text(), QString("80"));
            QCOMPARE(lines->item(0, 9)->text(), QString("100"));
            QVERIFY(lines->item(0, 13)->text().contains("cost less in all"));
            QVERIFY(lines->item(1, 13)->text().contains("part number"));
            const QString summary = dialog->findChild<QLabel*>("summary")->text();
            QVERIFY(summary.contains(QLocale().toString(0.8, 'f', 4)));
            QVERIFY(summary.contains("1 lines have no price"));
            // Two boards: 8 pieces at 0.09 = 0.72 < 100 x 0.008 = 0.80.
            dialog->findChild<QSpinBox*>("boards")->setValue(2);
            QCOMPARE(lines->item(0, 9)->text(), QString("8"));
            dialog->accept();
        });
        action->trigger();
    }

    // What a program (or a web page) that reaches the port may send, and what it gets. The answer to the text sent as it
    // is, "" when the connection was closed without one.
    static QByteArray exchange(const McpHttpServer& server, const QByteArray& sent, int waitMs = 5000) {
        QTcpSocket socket;
        socket.connectToHost(QHostAddress::LocalHost, static_cast<quint16>(QUrl(server.address()).port()));
        if (!socket.waitForConnected(2000)) return "no connection";
        socket.write(sent);
        QByteArray got;
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < waitMs) {
            QTest::qWait(5);
            got += socket.readAll();
            const qsizetype end = got.indexOf("\r\n\r\n");
            if (end > 0) {
                const qsizetype at = got.indexOf("Content-Length: ");
                const qsizetype length = got.mid(at + 16, got.indexOf('\r', at) - at - 16).toLongLong();
                if (got.size() >= end + 4 + length) return got;
            }
            if (socket.state() == QAbstractSocket::UnconnectedState) break;
        }
        return got;
    }
    static int statusOf(const QByteArray& answer) { return answer.mid(9, 3).toInt(); }
    static QByteArray request(const QByteArray& body, const QByteArray& headers, const QByteArray& first = "POST /mcp HTTP/1.1") {
        return first + "\r\nHost: 127.0.0.1\r\n" + headers + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
    }

    void agentsNeedTheKeyAndComeFromThisComputer() {
        ctrleda::mcp::Session session;
        const QString key = McpHttpServer::newKey();
        QCOMPARE(key.size(), 64);
        QVERIFY(key != McpHttpServer::newKey());
        McpHttpServer server(session, key);
        QVERIFY(server.start(18765));
        const QByteArray ping = R"({"jsonrpc":"2.0","id":1,"method":"ping"})", bearer = "Authorization: Bearer " + key.toLatin1() + "\r\n";

        const QByteArray good = exchange(server, request(ping, bearer));
        QCOMPARE(statusOf(good), 200);
        QVERIFY(good.endsWith(R"("result":{}})"));
        for (const QByteArray origin : {"http://127.0.0.1:3000", "http://localhost", "https://localhost:8080", "http://[::1]:80"}) {
            QCOMPARE(statusOf(exchange(server, request(ping, bearer + "Origin: " + origin + "\r\n"))), 200);
        }
        // The key missing, wrong, nearly right, in another scheme.
        QByteArray nearly = key.toLatin1();
        nearly[63] = nearly[63] == '0' ? '1' : '0';
        for (const QByteArray wrong : {QByteArray(), QByteArray("Authorization: Bearer \r\n"), QByteArray("Authorization: Bearer x\r\n"), "Authorization: Bearer " + nearly + "\r\n",
                                       "Authorization: Bearer " + key.toLatin1() + "0\r\n", "Authorization: Basic " + key.toLatin1() + "\r\n", "Authorization: " + key.toLatin1() + "\r\n"}) {
            const QByteArray answer = exchange(server, request(ping, wrong));
            QCOMPARE(statusOf(answer), 401);
            QVERIFY(answer.contains("WWW-Authenticate: Bearer"));
            QVERIFY(!answer.contains(key.toLatin1()));
        }
        // Web pages, also those with a name that looks like this computer, and with the key.
        for (const QByteArray origin : {"http://example.com", "http://localhost.example.com", "http://127.0.0.1.example.com", "http://localhost@example.com", "null", "file://", "http://"}) {
            QCOMPARE(statusOf(exchange(server, request(ping, bearer + "Origin: " + origin + "\r\n"))), 403);
        }
        // A name that was made to lead here.
        for (const QByteArray host : {"example.com", "localhost.example.com:8765", "127.0.0.1@example.com", "", "a b"}) {
            QCOMPARE(statusOf(exchange(server, "POST /mcp HTTP/1.1\r\nHost: " + host + "\r\n" + bearer + "Content-Length: 2\r\n\r\n{}")), 403);
        }
        QCOMPARE(statusOf(exchange(server, "POST /mcp HTTP/1.1\r\n" + bearer + "Content-Length: 2\r\n\r\n{}")), 403);
        // The rest of the protocol.
        QCOMPARE(statusOf(exchange(server, request(ping, bearer, "POST /other HTTP/1.1"))), 404);
        QCOMPARE(statusOf(exchange(server, request({}, bearer, "GET /mcp HTTP/1.1"))), 405);
        QCOMPARE(statusOf(exchange(server, request({}, bearer, "DELETE /mcp HTTP/1.1"))), 200);
        QCOMPARE(statusOf(exchange(server, request(R"({"jsonrpc":"2.0","method":"notifications/initialized"})", bearer))), 202);
        // Another key: the old one is out at once.
        server.setKey(QStringLiteral("0123456789abcdef0123456789abcdef"));
        QCOMPARE(statusOf(exchange(server, request(ping, bearer))), 401);
        QCOMPARE(statusOf(exchange(server, request(ping, "Authorization: bearer 0123456789abcdef0123456789abcdef\r\n"))), 200);
        // Without a key nobody is let in, and not with an empty one.
        server.setKey({});
        QCOMPARE(statusOf(exchange(server, request(ping, "Authorization: Bearer \r\n"))), 401);
    }

    void damagedRequestsOfAgentsAreAnswered() {
        ctrleda::mcp::Session session;
        McpHttpServer server(session, QStringLiteral("key"));
        McpHttpServer::Limits limits;
        limits.body = 100'000;
        limits.headerMs = 300;
        limits.requestMs = 400;
        limits.clients = 4;
        server.setLimits(limits);
        QVERIFY(server.start(18785));
        const QByteArray ping = R"({"jsonrpc":"2.0","id":1,"method":"ping"})", bearer = "Authorization: Bearer key\r\n";
        const QByteArray head = "POST /mcp HTTP/1.1\r\nHost: localhost\r\n" + bearer;

        for (const QByteArray length : {"-1", "+5", "abc", "", "5 5", "0x10", "1e3", "5,5"}) {
            QCOMPARE(statusOf(exchange(server, head + "Content-Length: " + length + "\r\n\r\n{}")), 400);
        }
        QCOMPARE(statusOf(exchange(server, head + "Content-Length: 5\r\nContent-Length: 6\r\n\r\n{}")), 400);
        QCOMPARE(statusOf(exchange(server, head + "\r\n{}")), 411);
        QCOMPARE(statusOf(exchange(server, head + "Transfer-Encoding: chunked\r\n\r\n2\r\n{}\r\n0\r\n\r\n")), 411);
        // Too large: said from the length alone, before anything of the body is there; also a length no number holds.
        QCOMPARE(statusOf(exchange(server, head + "Content-Length: 100001\r\n\r\n")), 413);
        QCOMPARE(statusOf(exchange(server, head + "Content-Length: 99999999999999999999999999\r\n\r\n")), 413);
        QCOMPARE(statusOf(exchange(server, head + "X: " + QByteArray(20'000, 'x') + "\r\n\r\n")), 431);
        QCOMPARE(statusOf(exchange(server, QByteArray(400'000, 'x'))), 431);
        QCOMPARE(statusOf(exchange(server, "HELLO\r\n\r\n")), 400);
        QCOMPARE(statusOf(exchange(server, "\r\n\r\n")), 400);
        // A body refused for the key is answered although it is still coming.
        QCOMPARE(statusOf(exchange(server, "POST /mcp HTTP/1.1\r\nHost: localhost\r\nContent-Length: 90000\r\n\r\n" + QByteArray(50'000, 'x'))), 401);

        // JSON that is none, and messages that are none.
        for (const QByteArray body : {"", "{", "nonsense", "{\"jsonrpc\":\"2.0\","}) {
            const QByteArray answer = exchange(server, request(body, bearer));
            QCOMPARE(statusOf(answer), 400);
            QVERIFY(answer.contains("-32700"));
        }
        for (const QByteArray body : {"5", "[]", "{}", "[5]", "null"}) QVERIFY(exchange(server, request(body, bearer)).contains("-32600"));
        QVERIFY(exchange(server, request("[" + ping + "," + ping + "]", bearer)).contains("}},{") || exchange(server, request("[" + ping + "," + ping + "]", bearer)).contains("},{"));

        // In small pieces, as a slow program sends it.
        {
            QTcpSocket socket;
            socket.connectToHost(QHostAddress::LocalHost, static_cast<quint16>(QUrl(server.address()).port()));
            QVERIFY(socket.waitForConnected(2000));
            const QByteArray whole = request(ping, bearer);
            for (qsizetype i = 0; i < whole.size(); i += 20) {
                socket.write(whole.mid(i, 20));
                socket.flush();
                QTest::qWait(2);
            }
            QTRY_VERIFY(socket.bytesAvailable() > 0);
            QCOMPARE(statusOf(socket.readAll()), 200);
        }
        // The headers, or the body, never end.
        QCOMPARE(statusOf(exchange(server, "POST /mcp HTTP/1.1\r\nHost: loc")), 408);
        QCOMPARE(statusOf(exchange(server, head + "Content-Length: 50\r\n\r\n{")), 408);
        QCOMPARE(statusOf(exchange(server, {})), 408);

        // Many at once: four are served, the others are told to come later, and when they are gone there is room again.
        QTest::qWait(1200);
        {
            std::vector<std::unique_ptr<QTcpSocket>> many;
            for (int i = 0; i < 12; ++i) {
                many.push_back(std::make_unique<QTcpSocket>());
                many.back()->connectToHost(QHostAddress::LocalHost, static_cast<quint16>(QUrl(server.address()).port()));
                QVERIFY(many.back()->waitForConnected(2000));
            }
            QTest::qWait(100);
            int turnedAway = 0;
            for (const auto& socket : many) turnedAway += statusOf(socket->readAll()) == 503;
            QCOMPARE(turnedAway, 8);
        }
        // Clients that leave in the middle of it.
        for (int i = 0; i < 20; ++i) {
            QTcpSocket socket;
            socket.connectToHost(QHostAddress::LocalHost, static_cast<quint16>(QUrl(server.address()).port()));
            QVERIFY(socket.waitForConnected(2000));
            socket.write(request(ping, bearer).left(20 * i));
            socket.flush();
            socket.abort();
            QTest::qWait(2);
        }
        for (int i = 0; i < 50; ++i) QCOMPARE(statusOf(exchange(server, request(ping, bearer))), 200);
    }

    void largeRequestsAndLongNamesGoThrough() {
        ctrleda::mcp::Session session;
        McpHttpServer server(session, QStringLiteral("key"));
        QVERIFY(server.start(18805));
        // Larger than the buffer of a socket, so it comes in many pieces.
        const QByteArray body = "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"sch_find\",\"arguments\":{\"text\":\"" + QByteArray(3000000, 'a') + "\"}}}";
        const QByteArray answer = exchange(server, request(body, "Authorization: Bearer key\r\nExpect: 100-continue\r\n"), 20000);
        QVERIFY(answer.startsWith("HTTP/1.1 100 Continue"));
        // Edits made this way are the window's.
        const QByteArray made = exchange(server, request(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"board_new","arguments":{"name":"agent","width":30,"height":20}}})", "Authorization: Bearer key\r\n"));
        QCOMPARE(statusOf(made), 200);
        QCOMPARE(QString::fromStdString(session.board.name), QStringLiteral("agent"));
    }

    void agentWindowGivesAddressKeyAndCommand() {
        const QString before = Settings::agentKey();
        QCOMPARE(Settings::agentKey(), before);   // the same one each time
        QVERIFY(!Settings::load().toJson().contains(before.toLatin1()));   // a profile goes to others
        ctrleda::mcp::Session session;
        McpHttpServer server(session, before);
        QVERIFY(server.start(18825));
        AgentDialog dialog(&server);
        QCOMPARE(dialog.findChild<QLineEdit*>("agentAddress")->text(), server.address());
        QCOMPARE(dialog.findChild<QLineEdit*>("agentKey")->text(), before);
        QVERIFY(dialog.findChild<QPlainTextEdit*>("agentCommand")->toPlainText().contains(server.address()));
        QVERIFY(dialog.findChild<QPlainTextEdit*>("agentCommand")->toPlainText().contains("\"Authorization\": \"Bearer " + before + "\""));
        dialog.findChild<QPushButton*>("agentNewKey")->click();
        const QString after = Settings::agentKey();
        QVERIFY(after != before);
        QCOMPARE(dialog.findChild<QLineEdit*>("agentKey")->text(), after);
        QVERIFY(dialog.findChild<QPlainTextEdit*>("agentCommand")->toPlainText().contains(after));
        const QByteArray ping = R"({"jsonrpc":"2.0","id":1,"method":"ping"})";
        QCOMPARE(statusOf(exchange(server, request(ping, "Authorization: Bearer " + before.toLatin1() + "\r\n"))), 401);
        QCOMPARE(statusOf(exchange(server, request(ping, "Authorization: Bearer " + after.toLatin1() + "\r\n"))), 200);
        // Switched off and on again in the window: nobody is let in, then with the same key.
        {
            MainWindow window;
            QAction* action = window.findChild<QAction*>("cmd:AI Agent (MCP)...");
            QVERIFY(action);
            QTimer::singleShot(0, [&] {
                auto* open = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(open && open->objectName() == "agentDialog");
                auto* on = open->findChild<QCheckBox*>("agentOn");
                auto* address = open->findChild<QLineEdit*>("agentAddress");
                QVERIFY(on->isChecked() && !address->text().isEmpty());
                on->setChecked(false);
                QVERIFY(address->text().isEmpty());
                QVERIFY(!window.findChild<McpHttpServer*>());
                QVERIFY(!Settings::load().mcpEnabled);
                on->setChecked(true);
                QVERIFY(address->text().startsWith("http://127.0.0.1:"));
                QVERIFY(Settings::load().mcpEnabled);
                QCOMPARE(statusOf(exchange(*window.findChild<McpHttpServer*>(), request(ping, "Authorization: Bearer " + after.toLatin1() + "\r\n"))), 200);
                open->reject();
            });
            action->trigger();
        }
        // Without a server the window opens too.
        AgentDialog off(nullptr);
        QVERIFY(off.findChild<QLineEdit*>("agentAddress")->text().isEmpty());
    }

    // An agent works beside the person: not in the middle of a drag, and Esc takes back the drag, not the agent's edit.
    void anAgentWaitsForTheEndOfADrag() {
        ctrleda::mcp::Session session;
        session.board.setRectangularOutline(fromMm(50), fromMm(40));
        const int net = session.board.addNet("A");
        session.board.tracks.push_back({net, 0, {fromMm(10), fromMm(10)}, {fromMm(30), fromMm(10)}, fromMm(0.5)});
        McpHttpServer server(session, QStringLiteral("key"));
        QVERIFY(server.start(18845));
        bool busy = true;
        server.setBusy([&] { return busy; });
        McpHttpServer::Limits limits;
        limits.busyMs = 300;
        server.setLimits(limits);
        const QByteArray remove = request(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"unroute","arguments":{}}})", "Authorization: Bearer key\r\n");
        // Too long: told so, and nothing done.
        const QByteArray refused = exchange(server, remove);
        QCOMPARE(statusOf(refused), 503);
        QCOMPARE(session.board.tracks.size(), std::size_t(1));
        QVERIFY(session.undoStack.empty());
        // The end of the drag lets it go on by itself.
        QTimer::singleShot(150, [&] { busy = false; });
        QCOMPARE(statusOf(exchange(server, remove)), 200);
        QVERIFY(session.board.tracks.empty());
        // In the program itself: a dialog that is open counts, and the board in the middle of a drag.
        MainWindow window;
        window.show();
        auto* own = window.findChild<McpHttpServer*>();
        QVERIFY(own && !own->address().isEmpty());
        own->setLimits(limits);
        const QByteArray info = request(R"({"jsonrpc":"2.0","id":1,"method":"ping"})", "Authorization: Bearer " + Settings::agentKey().toLatin1() + "\r\n");
        QCOMPARE(statusOf(exchange(*own, info)), 200);
        int during = 0;
        QDialog dialog(&window);
        QTimer::singleShot(0, [&] {
            during = statusOf(exchange(*own, info));
            dialog.reject();
        });
        dialog.exec();
        QCOMPARE(during, 503);
        QCOMPARE(statusOf(exchange(*own, info)), 200);
    }

    void aDragGivenUpKeepsWhatCouldBeRedone() {
        ctrleda::mcp::Session session;
        session.board.setRectangularOutline(fromMm(50), fromMm(40));
        session.checkpoint();
        session.board.name = "one";
        session.checkpoint();
        session.board.name = "two";
        QVERIFY(session.undo());
        QCOMPARE(session.redoStack.size(), std::size_t(1));
        // A drag, given up; and a command that found nothing to do.
        session.checkpoint();
        session.board.name = "dragged";
        session.takeBack();
        QCOMPARE(session.board.name, std::string("one"));
        QCOMPARE(session.undoStack.size(), std::size_t(1));
        session.checkpoint();
        session.forgetCheckpoint();
        QVERIFY(session.redo());
        QCOMPARE(session.board.name, std::string("two"));
        // A real edit ends it.
        QVERIFY(session.undo());
        session.checkpoint();
        session.board.name = "three";
        QVERIFY(!session.redo());
    }

    // ---- the shape of the board, screw holes, the edge ----

    void theOutlineIsDrawnWithTheMouseAndShowsItsSize() {
        MainWindow window;
        window.resize(1500, 950);
        window.show();
        window.activateWindow();
        auto* view = window.findChild<BoardView*>();
        Board& board = window.session().board;
        // The drawing tools are on the bar right of the board.
        auto* bar = window.findChild<QToolBar*>("drawTools");
        QVERIFY(bar && bar->isVisible());
        QVERIFY(bar->findChild<QToolButton*>("outlineMenuButton"));
        for (const char* name : {"cmd:Draw a Line", "cmd:Draw a Circle", "cmd:Screw Holes...", "cmd:Edge Connector (PCI Express)..."}) QVERIFY(bar->actions().contains(window.findChild<QAction*>(name)));
        view->setGrid(fromMm(1));
        const auto start = [&](const char* command) { window.findChild<QAction*>(QString::fromLatin1("cmd:") + QString::fromLatin1(command))->trigger(); };

        const auto hover = [&](double x, double y) {
            const QPoint to = at(*view, x, y);
            QMouseEvent move(QEvent::MouseMove, QPointF(to), QPointF(view->mapToGlobal(to)), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(view, &move);
        };

        start("Rectangular Outline");
        QCOMPARE(view->tool(), BoardView::Tool::Draw);
        QVERIFY(view->drawMeasure().isEmpty());
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 10, 10));
        hover(60, 40);
        QCOMPARE(view->drawMeasure(), QStringLiteral("50 \u00d7 30 mm"));
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 60, 40));
        OutlineSize size = outlineSize(board.outline);
        QVERIFY(size.rectangle);
        QCOMPARE(size.width(), fromMm(50));
        QCOMPARE(size.height(), fromMm(30));
        // Drawn once: the mouse selects again, and the outline is selected with its corners.
        QCOMPARE(view->tool(), BoardView::Tool::Select);
        QCOMPARE(view->selection().kind, BoardView::Selection::Kind::Outline);
        QVERIFY(view->hasCorners());

        // A dragged corner takes its neighbours along; with Shift it goes alone.
        QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, at(*view, 60, 40));
        QTest::mouseMove(view, at(*view, 65, 45));
        QTest::mouseMove(view, at(*view, 70, 50));
        QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, at(*view, 70, 50));
        size = outlineSize(board.outline);
        QVERIFY(size.rectangle);
        QCOMPARE(size.width(), fromMm(60));
        QCOMPARE(size.height(), fromMm(40));
        // It is not deleted: a board needs one.
        window.findChild<QAction*>("cmd:Delete")->trigger();
        QCOMPARE(board.outline.size(), std::size_t(4));
        window.session().undo();
        QCOMPARE(outlineSize(board.outline).width(), fromMm(50));

        // A circle, its diameter typed: 2 is a key of the window (the 2D view) and now the start of the number.
        start("Round Outline");
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 40, 30));
        hover(50, 30);
        QCOMPARE(view->drawMeasure(), QStringLiteral("\u2300 20 mm"));
        bool asked = false;
        QTimer::singleShot(200, &window, [&] {
            auto* dialog = window.findChild<QDialog*>("exactSize");
            if (!dialog) return;
            asked = true;
            auto* field = dialog->findChild<QDoubleSpinBox*>("diameter");
            QTest::keyClick(field, Qt::Key_5);
            QTest::keyClick(field, Qt::Key_Return);
            if (dialog->isVisible()) dialog->accept();
        });
        QTest::keyClick(view, Qt::Key_2);
        QVERIFY(asked);
        QVERIFY(outlineSize(board.outline).circle);
        QCOMPARE(outlineSize(board.outline).width(), fromMm(25));
        QVERIFY(!view->hasCorners());   // a circle has none to drag

        // An own shape, closed on its first corner.
        start("Outline of an Own Shape");
        for (const auto& [x, y] : std::vector<std::pair<int, int>>{{30, 20}, {60, 20}, {60, 30}, {45, 30}, {45, 45}, {30, 45}, {30, 20}}) {
            hover(x, y);
            QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, x, y));
        }
        QCOMPARE(board.outline.size(), std::size_t(6));
        QCOMPARE(outlineSize(board.outline).height(), fromMm(25));

        // Cutouts are drawn one after another, dragged, and deleted.
        start("Round Cutout");
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 35, 25));
        hover(37, 25);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 37, 25));
        QCOMPARE(board.cutouts.size(), std::size_t(1));
        QCOMPARE(view->tool(), BoardView::Tool::Draw);
        QTest::keyClick(view, Qt::Key_Escape);
        const Point before = outlineSize(board.cutouts[0]).low;
        QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, at(*view, 37, 25));
        QTest::mouseMove(view, at(*view, 40, 25));
        QTest::mouseMove(view, at(*view, 45, 25));
        QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, at(*view, 45, 25));
        QCOMPARE(outlineSize(board.cutouts[0]).low.x - before.x, fromMm(8));
        QCOMPARE(outlineSize(board.cutouts[0]).width(), fromMm(4));
        window.findChild<QAction*>("cmd:Delete")->trigger();
        QVERIFY(board.cutouts.empty());
        QCOMPARE(board.outline.size(), std::size_t(6));
    }

    void linesOnTheEdgeLayerCloseIntoTheOutline() {
        MainWindow window;
        window.resize(1500, 950);
        window.show();
        auto* view = window.findChild<BoardView*>();
        Board& board = window.session().board;
        view->setGrid(fromMm(1));
        window.findChild<QAction*>("cmd:Draw a Line")->trigger();
        auto* strip = window.findChild<QFrame*>("drawStrip");
        QVERIFY(strip && strip->isVisible());
        auto* layer = strip->findChild<QComboBox*>("drawLayer");
        layer->setCurrentIndex(layer->findText("Edge.Cuts"));
        emit layer->activated(layer->currentIndex());
        QCOMPARE(view->drawingLayer(), DrawLayer::Edge);
        for (const auto& [x, y] : std::vector<std::pair<int, int>>{{20, 20}, {90, 20}, {90, 60}}) QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, x, y));
        QCOMPARE(board.drawings.size(), std::size_t(2));
        QCOMPARE(outlineSize(board.outline).width(), fromMm(100));
        for (const auto& [x, y] : std::vector<std::pair<int, int>>{{20, 60}, {20, 20}}) QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, x, y));
        // It takes the place of the outline a new board starts with. The next shape inside it is an opening.
        QCOMPARE(outlineSize(board.outline).width(), fromMm(70));
        QVERIFY(board.cutouts.empty() && board.drawings.empty());
        QTest::keyClick(view, Qt::Key_Escape);
        window.findChild<QAction*>("cmd:Draw a Line")->trigger();
        for (const auto& [x, y] : std::vector<std::pair<int, int>>{{40, 30}, {60, 30}, {60, 40}, {40, 30}}) QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, x, y));
        QCOMPARE(board.cutouts.size(), std::size_t(1));
        QVERIFY(board.drawings.empty());
        QCOMPARE(outlineSize(board.outline).width(), fromMm(70));
        QTest::keyClick(view, Qt::Key_Escape);
        QVERIFY(!strip->isVisible());
        QSettings().remove("board/drawLayer");
    }

    void theShapeWindowSetsTheExactSize() {
        MainWindow window;
        window.show();
        Board& board = window.session().board;
        const auto edit = [&](auto change) {
            QTimer::singleShot(0, &window, [&window, change] {
                auto* dialog = window.findChild<QDialog*>("boardShape");
                if (!dialog) return;
                change(*dialog);
                dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled() ? dialog->accept() : dialog->reject();
            });
            window.findChild<QAction*>("cmd:Size and Shape of the Board...")->trigger();
        };
        const auto set = [](QDialog& dialog, const char* name, double value) { dialog.findChild<QDoubleSpinBox*>(name)->setValue(value); };
        edit([&](QDialog& dialog) {
            QCOMPARE(dialog.findChild<QComboBox*>("shape")->currentIndex(), 0);
            QCOMPARE(dialog.findChild<QDoubleSpinBox*>("width")->value(), 100.0);
            set(dialog, "width", 72.5), set(dialog, "height", 41), set(dialog, "radius", 3);
        });
        QCOMPARE(outlineSize(board.outline).width(), fromMm(72.5));
        QCOMPARE(outlineSize(board.outline).height(), fromMm(41));
        QVERIFY(board.outline.size() > 20);
        // The round corners are recognised again.
        edit([&](QDialog& dialog) {
            QCOMPARE(dialog.findChild<QComboBox*>("shape")->currentIndex(), 0);
            QCOMPARE(dialog.findChild<QDoubleSpinBox*>("radius")->value(), 3.0);
            dialog.findChild<QComboBox*>("shape")->setCurrentIndex(1);
            set(dialog, "diameter", 60);
        });
        QVERIFY(outlineSize(board.outline).circle);
        QCOMPARE(outlineSize(board.outline).width(), fromMm(60));
        // Own corners; sides that cross are not taken.
        edit([&](QDialog& dialog) {
            QCOMPARE(dialog.findChild<QComboBox*>("shape")->currentIndex(), 1);
            dialog.findChild<QComboBox*>("shape")->setCurrentIndex(2);
            auto* corners = dialog.findChild<QTableWidget*>("corners");
            corners->setRowCount(4);
            const double places[4][2] = {{0, 0}, {40, 30}, {40, 0}, {0, 30}};
            for (int row = 0; row < 4; ++row) for (int column = 0; column < 2; ++column) corners->setItem(row, column, new QTableWidgetItem(QString::number(places[row][column])));
            QVERIFY(!dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
            corners->item(1, 1)->setText("0"), corners->item(2, 1)->setText("30");
        });
        QCOMPARE(board.outline.size(), std::size_t(4));
        QCOMPARE(outlineSize(board.outline).width(), fromMm(40));
    }

    void screwHolesGoToTheCornersOrToTheMouse() {
        MainWindow window;
        window.resize(1500, 950);
        window.show();
        auto* view = window.findChild<BoardView*>();
        Board& board = window.session().board;
        board.addNet("GND");
        const auto holes = [&](auto change) {
            QTimer::singleShot(0, &window, [&window, change] {
                auto* dialog = window.findChild<QDialog*>("screwHoles");
                if (!dialog) return;
                change(*dialog);
                dialog->accept();
            });
            window.findChild<QAction*>("cmd:Screw Holes...")->trigger();
        };
        holes([](QDialog& dialog) {
            auto* screw = dialog.findChild<QComboBox*>("screw");
            screw->setCurrentIndex(screw->findText("M4"));
            dialog.findChild<QComboBox*>("kind")->setCurrentIndex(2);
            dialog.findChild<QRadioButton*>("inCorners")->setChecked(true);
            dialog.findChild<QDoubleSpinBox*>("away")->setValue(5);
        });
        QCOMPARE(board.footprints.size(), std::size_t(4));
        QCOMPARE(board.footprints[0].name, std::string("MountingHole_4.3mm_M4_Pad_Via"));
        QCOMPARE(board.footprints[0].position, (Point{fromMm(5), fromMm(5)}));
        QCOMPARE(board.footprints[3].reference, std::string("H4"));
        QCOMPARE(board.nets[static_cast<std::size_t>(board.footprints[0].pads[0].net)].name, std::string("GND"));
        // One of an own size, put down with a click.
        holes([](QDialog& dialog) {
            auto* screw = dialog.findChild<QComboBox*>("screw");
            screw->setCurrentIndex(screw->count() - 1);
            dialog.findChild<QDoubleSpinBox*>("hole")->setValue(7.5);
            dialog.findChild<QDoubleSpinBox*>("head")->setValue(14);
            dialog.findChild<QComboBox*>("kind")->setCurrentIndex(0);
            dialog.findChild<QRadioButton*>("atMouse")->setChecked(true);
        });
        QCOMPARE(board.footprints.size(), std::size_t(5));
        QTest::mouseMove(view, at(*view, 50, 60));
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(*view, 50, 60));
        QCOMPARE(board.footprints[4].name, std::string("MountingHole_7.5mm"));
        QVERIFY(std::abs(board.footprints[4].position.x - fromMm(50)) < fromMm(2));
        QVERIFY(std::abs(board.footprints[4].position.y - fromMm(60)) < fromMm(2));
    }

    void edgeConnectorsPciExpressAndOwn() {
        MainWindow window;
        window.resize(1500, 950);
        window.show();
        auto* view = window.findChild<BoardView*>();
        Board& board = window.session().board;
        const auto edge = [&](auto change) {
            QTimer::singleShot(0, &window, [&window, change] {
                auto* dialog = window.findChild<QDialog*>("edgeConnector");
                if (!dialog) return;
                change(*dialog);
                dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled() ? dialog->accept() : dialog->reject();
            });
            window.findChild<QAction*>("cmd:Edge Connector (PCI Express)...")->trigger();
        };
        board.thickness = fromMm(1);
        edge([](QDialog& dialog) { dialog.findChild<QComboBox*>("type")->setCurrentIndex(1); });
        QCOMPARE(board.footprints.size(), std::size_t(1));
        QCOMPARE(board.footprints[0].name, std::string("PCIe_x4_CardEdge"));
        QCOMPARE(board.thickness, fromMm(1.57));
        QCOMPARE(view->selection().kind, BoardView::Selection::Kind::Footprint);
        QVERIFY(outlineSize(board.outline).height() > fromMm(80));

        // A new size of the board: the tab stays on its edge, and the window shows the board without it.
        QTimer::singleShot(0, &window, [&window] {
            auto* dialog = window.findChild<QDialog*>("boardShape");
            if (!dialog) return;
            QCOMPARE(dialog->findChild<QDoubleSpinBox*>("height")->value(), 80.0);
            dialog->findChild<QDoubleSpinBox*>("width")->setValue(150);
            dialog->accept();
        });
        window.findChild<QAction*>("cmd:Size and Shape of the Board...")->trigger();
        QCOMPARE(outlineSize(outlineWithoutTabs(board)).width(), fromMm(150));
        QVERIFY(board.footprints[0].locked);

        // One's own: one side, a key, names of the signals. It is kept in the library with its symbol.
        edge([](QDialog& dialog) {
            dialog.findChild<QComboBox*>("type")->setCurrentIndex(4);
            dialog.findChild<QLineEdit*>("name")->setText("TestBus");
            dialog.findChild<QCheckBox*>("bothSides")->setChecked(false);
            dialog.findChild<QSpinBox*>("positions")->setValue(6);
            dialog.findChild<QDoubleSpinBox*>("pitch")->setValue(4);
            dialog.findChild<QDoubleSpinBox*>("fingerWidth")->setValue(5);
            QVERIFY(!dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());   // they touch
            QVERIFY(!dialog.findChild<QLabel*>("trouble")->text().isEmpty());
            dialog.findChild<QDoubleSpinBox*>("fingerWidth")->setValue(2);
            dialog.findChild<QDoubleSpinBox*>("margin")->setValue(2);
            dialog.findChild<QSpinBox*>("keyAfter")->setValue(2);
            dialog.findChild<QDoubleSpinBox*>("keyWidth")->setValue(1.2);
            auto* signalTable = dialog.findChild<QTableWidget*>("signals");
            QCOMPARE(signalTable->rowCount(), 6);
            signalTable->item(0, 1)->setText("SDA");
            dialog.findChild<QComboBox*>("side")->setCurrentIndex(1);
        });
        QCOMPARE(board.footprints.size(), std::size_t(2));
        QCOMPARE(board.footprints[1].name, std::string("TestBus"));
        QCOMPARE(board.footprints[1].pads.size(), std::size_t(6));
        QVERIFY(window.session().library.count("TestBus"));
        QCOMPARE(window.session().symbols.at("TestBus").pins[0].name, std::string("SDA"));

        // Deleted, it takes its tab out of the outline.
        view->select({BoardView::Selection::Kind::Footprint, 1});
        window.findChild<QAction*>("cmd:Delete")->trigger();
        view->select({BoardView::Selection::Kind::Footprint, 0});
        window.findChild<QAction*>("cmd:Delete")->trigger();
        QVERIFY(board.footprints.empty());
        QVERIFY(outlineSize(board.outline).rectangle);
        QVERIFY(board.keepouts.empty());
    }

    void aConnectorIsMovedToTheEdge() {
        MainWindow window;
        window.show();
        auto* view = window.findChild<BoardView*>();
        Board& board = window.session().board;
        Footprint plug;
        plug.reference = "J1";
        plug.position = {fromMm(80), fromMm(40)};
        Pad pad;
        pad.name = "1";
        pad.width = pad.height = fromMm(1);
        pad.offset = {0, fromMm(3)};
        plug.pads = {pad};
        FootprintGraphic body;
        body.kind = FootprintGraphic::Kind::Polygon;
        body.layer = DrawLayer::Fabrication;
        body.points = {{fromMm(-4), fromMm(-4)}, {fromMm(4), fromMm(-4)}, {fromMm(4), fromMm(3)}, {fromMm(-4), fromMm(3)}};
        plug.graphics = {body};
        board.footprints = {plug};
        window.session().notify();
        view->select({BoardView::Selection::Kind::Footprint, 0});
        QTimer::singleShot(0, &window, [&window] {
            auto* dialog = window.findChild<QDialog*>("toEdge");
            if (!dialog) return;
            dialog->findChild<QDoubleSpinBox*>("over")->setValue(1);
            dialog->accept();
        });
        window.findChild<QAction*>("cmd:Move to the Board Edge...")->trigger();
        QCOMPARE(board.footprints[0].rotation, 90.0);
        QCOMPARE(board.footprints[0].position.x, fromMm(97));
        QSettings().remove("board/overEdge");
    }

    void currentsAndHeatAreWorkedOutAndLaidOverTheBoard() {
        MainWindow window;
        window.resize(1500, 950);
        window.show();
        auto* view = window.findChild<BoardView*>();
        Board& board = window.session().board;
        const int gnd = board.addNet("GND"), out = board.addNet("+3V3");
        const auto part = [&](const char* reference, double x) {
            Footprint footprint;
            footprint.reference = reference;
            footprint.position = {fromMm(x), fromMm(40)};
            for (int k = 0; k < 2; ++k) {
                Pad pad;
                pad.name = std::to_string(k + 1), pad.width = pad.height = fromMm(1.5), pad.net = k == 0 ? out : gnd, pad.offset = {0, fromMm(5.0 * k)};
                footprint.pads.push_back(pad);
            }
            return footprint;
        };
        board.footprints = {part("J1", 10), part("U1", 90), part("C1", 80)};
        const auto track = [&](int net, double y, double width) {
            Track t;
            t.net = net, t.a = {fromMm(10), fromMm(y)}, t.b = {fromMm(90), fromMm(y)}, t.width = fromMm(width);
            return t;
        };
        board.tracks = {track(out, 40, 0.2), track(gnd, 45, 2)};
        window.session().notify();
        window.findChild<QAction*>("cmd:Currents and Heat...")->trigger();
        auto* power = window.findChild<PowerWindow*>("powerWindow");
        QVERIFY(power && power->isVisible());
        QVERIFY(!power->calculate());   // nothing told yet
        QTest::mouseClick(power->findChild<QPushButton*>("findRails"), Qt::LeftButton);
        QCOMPARE(board.rails.size(), std::size_t(1));
        QCOMPARE(board.rails[0].net, std::string("+3V3"));
        QCOMPARE(power->findChild<QLineEdit*>("railSources")->text(), QString("J1"));
        auto* loads = power->findChild<QTableWidget*>("railLoads");
        QCOMPARE(loads->rowCount(), 1);
        QCOMPARE(loads->item(0, 0)->text(), QString("U1"));
        loads->item(0, 1)->setText("1,5");   // with a comma, as it is typed here
        QCOMPARE(board.rails[0].loads[0].amperes, 1.5);
        // What it draws is its heat; what is typed over it stays.
        auto* heat = power->findChild<QTableWidget*>("partHeat");
        QCOMPARE(heat->rowCount(), 1);
        QCOMPARE(heat->item(0, 1)->text(), QString("4.95"));
        QVERIFY(board.partHeat.empty());
        heat->item(0, 1)->setText("1");
        heat->item(0, 2)->setText("20");
        QCOMPARE(board.partHeat.at("U1").watts, 1.0);
        QCOMPARE(board.partHeat.at("U1").thetaJB, 20.0);

        QTest::mouseClick(power->findChild<QPushButton*>("calculate"), Qt::LeftButton);
        QVERIFY(power->hasResult());
        QVERIFY(view->powerMap());
        QCOMPARE(view->powerMap()->view, ctrleda::io::PowerView::Drop);
        auto* findings = power->findChild<QTableWidget*>("powerFindings");
        QVERIFY(findings->rowCount() >= 2);
        QCOMPARE(power->findChild<QTableWidget*>("powerLoads")->rowCount(), 1);
        // Along the thin track more and more is lost; what is under a place is told.
        double atStart = 0, atEnd = 0;
        QVERIFY(ctrleda::io::powerValueAt(*view->powerMap(), {fromMm(20), fromMm(40)}, 0, atStart));
        QVERIFY(ctrleda::io::powerValueAt(*view->powerMap(), {fromMm(85), fromMm(40)}, 0, atEnd));
        QVERIFY(atEnd > 5 * atStart);
        QVERIFY(view->powerText({fromMm(85), fromMm(40)}).contains("mV"));
        QVERIFY(view->powerText({fromMm(50), fromMm(10)}).isEmpty());
        // Its colours are on the board.
        const auto red = [&] {   // the picture may still be drawn beside, by another thread
            const QImage seen = view->grab().toImage();
            const QPoint at88 = view->toScreen({fromMm(88), fromMm(40)}).toPoint() * seen.devicePixelRatio();
            for (int dy = -3; dy <= 3; ++dy) {
                const QColor there = seen.pixelColor(at88 + QPoint(0, dy));
                if (there.red() > 180 && there.blue() < 90) return true;
            }
            return false;
        };
        QTRY_VERIFY(red());
        power->findChild<QComboBox*>("mapKind")->setCurrentIndex(2);
        QCOMPARE(view->powerMap()->view, ctrleda::io::PowerView::Temperature);
        QVERIFY(view->powerText({fromMm(50), fromMm(10)}).contains("C"));

        // The board changes: the result is no longer true and comes off. Undone, it is calculated again.
        window.session().checkpoint();
        board.tracks[0].width = fromMm(1);
        window.session().notify();
        QVERIFY(!power->hasResult());
        QVERIFY(!view->powerMap());
        QVERIFY(power->calculate());
        QVERIFY(power->report()->loads[0].dropSupply < 0.1);
        power->close();
        QVERIFY(!view->powerMap());
        QSettings().remove("folders/last");
    }

    void aPictureBecomesALogoOnTheSilkscreen() {
        MainWindow window;
        window.show();
        auto* view = window.findChild<BoardView*>();
        Board& board = window.session().board;
        QTemporaryDir folder;
        QImage image(300, 150, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        {
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setBrush(QColor(20, 90, 200));
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(10, 10, 130, 130);
            painter.drawRect(160, 10, 130, 130);
        }
        const QString path = folder.filePath("logo.png");
        QVERIFY(image.save(path));
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<LogoDialog*>("logo");
            if (!dialog) return;
            QVERIFY(!dialog->openPicture(folder.filePath("none.png")));
            QVERIFY(dialog->openPicture(path));
            dialog->findChild<QDoubleSpinBox*>("width")->setValue(28);
            QTRY_COMPARE(dialog->logo().width, fromMm(28));
            QVERIFY(std::abs(dialog->findChild<QDoubleSpinBox*>("height")->value() - 13) < 0.05);
            // The height typed: the width follows.
            dialog->findChild<QDoubleSpinBox*>("height")->setValue(26);
            QVERIFY(std::abs(dialog->findChild<QDoubleSpinBox*>("width")->value() - 56) < 0.3);
            dialog->findChild<QDoubleSpinBox*>("width")->setValue(28);
            dialog->findChild<QDoubleSpinBox*>("x")->setValue(40);
            static_cast<QDialog*>(dialog)->done(QDialog::Rejected);
        });
        window.findChild<QAction*>("cmd:Logo from a Picture...")->trigger();
        QVERIFY(board.drawings.empty());
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<LogoDialog*>("logo");
            if (!dialog) return;
            dialog->openPicture(path);
            dialog->findChild<QDoubleSpinBox*>("width")->setValue(28);
            dialog->findChild<QDoubleSpinBox*>("x")->setValue(40);
            QTest::mouseClick(dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok), Qt::LeftButton);
        });
        window.findChild<QAction*>("cmd:Logo from a Picture...")->trigger();
        QCOMPARE(board.drawings.size(), std::size_t(2));
        QCOMPARE(board.drawings[0].layer, DrawLayer::Silkscreen);
        QVERIFY(board.drawings[0].group != 0 && board.drawings[0].group == board.drawings[1].group);
        QCOMPARE(view->selection().kind, BoardView::Selection::Kind::Drawing);
        // One step of undo, and it goes whole.
        window.findChild<QAction*>("cmd:Delete")->trigger();
        QVERIFY(board.drawings.empty());
        window.session().undo();
        window.session().undo();
        QVERIFY(board.drawings.empty());
        for (const char* key : {"logo/width", "logo/layer", "logo/folder"}) QSettings().remove(key);
    }

    void thePinsOfTheMicrocontrollerAreAHeader() {
        MainWindow window;
        window.show();
        Board& board = window.session().board;
        const auto open = [&](auto look) {
            QTimer::singleShot(0, &window, [&window, look] {
                if (auto* box = window.findChild<QMessageBox*>()) return box->accept();
                auto* dialog = window.findChild<QDialog*>("pinHeader");
                if (!dialog) return;
                look(*dialog);
                dialog->reject();
            });
            window.findChild<QAction*>("cmd:Pins for the Firmware (board.h)...")->trigger();
        };
        open([](QDialog&) { QFAIL("there is no microcontroller yet"); });
        SchSymbol chip;
        chip.symbol = makeBoxSymbol("ESP32-C3-MINI-1", "U", {{"1", "IO4", "left"}, {"2", "IO5", "left"}, {"3", "GND", "right"}});
        chip.reference = "U1", chip.value = "ESP32-C3-MINI-1";
        board.schematic.symbols = {chip};
        SchLabel label;
        label.net = "LED", label.at = pinPosition(chip, chip.symbol.pins[0]);
        board.schematic.labels = {label};
        window.session().notify();
        bool seen = false;
        open([&seen](QDialog& dialog) {
            auto* text = dialog.findChild<QPlainTextEdit*>("header");
            QVERIFY(text->toPlainText().contains("GPIO_NUM_4"));
            dialog.findChild<QComboBox*>("format")->setCurrentIndex(0);
            QVERIFY(!text->toPlainText().contains("GPIO_NUM_4"));
            QVERIFY(text->toPlainText().contains("#define PIN_LED"));
            QTest::mouseClick(dialog.findChild<QPushButton*>("copy"), Qt::LeftButton);
            seen = true;
        });
        QVERIFY(seen);
    }

    // Up to 0.8.0 the program was called ctrlBOARD: its settings and the user's folders come along, once.
    void takesOverWhatItsFormerNameLeft() {
        const QString name = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName("takes-over-new");
        const QString to = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation), from = QFileInfo(to).path() + "/takes-over-old";
        const auto clean = [&] {
            QDir(to).removeRecursively();
            QDir(from).removeRecursively();
            QSettings().clear();
            QSettings("ctrl32-tests", "takes-over-old").clear();
        };
        clean();
        QVERIFY(QDir().mkpath(from + "/libraries"));
        QFile part(from + "/libraries/own.ctrllib");
        QVERIFY(part.open(QIODevice::WriteOnly) && part.write("mine") == 4);
        part.close();
        {
            QSettings former("ctrl32-tests", "takes-over-old");
            former.setValue("language", "sk");
            former.setValue("libraries/folders", QStringList{"libraries", from + "/packs", "/elsewhere"});
            former.setValue("mcp/port", 8123);
            former.setValue("git/folder", from);
        }
        Settings::takeOver("takes-over-old");
        QCOMPARE(QSettings().value("language").toString(), QString("sk"));
        QCOMPARE(QSettings().value("mcp/port").toInt(), 8123);
        QCOMPARE(QSettings().value("libraries/folders").toStringList(), (QStringList{"libraries", to + "/packs", "/elsewhere"}));
        QCOMPARE(QSettings().value("git/folder").toString(), to);
        QVERIFY(QFile::exists(to + "/libraries/own.ctrllib"));
        QVERIFY(!QFileInfo::exists(from));
        QSettings().setValue("language", "de");   // changed since: a second start leaves it
        Settings::takeOver("takes-over-old");
        QCOMPARE(QSettings().value("language").toString(), QString("de"));
        clean();
        QCoreApplication::setApplicationName(name);
    }

};

int main(int argc, char* argv[]) {
    TestApplication app(argc, argv);
    QApplication::setOrganizationName("ctrl32-tests");
    QApplication::setApplicationName("ctrlEDA-tests");
    // Copies for recovery of the windows the tests open: in a folder of their own, not among the user's.
    const QTemporaryDir recovery;
    qputenv("CTRLEDA_RECOVERY", recovery.path().toUtf8());
    Theme::apply(app, "dark");
    Appearance::loadFonts();
    Appearance::apply("ctrleda", "");
    UiTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_ui.moc"
