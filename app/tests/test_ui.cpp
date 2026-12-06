// Tests of the window. They move the mouse and press keys the way a person
// does and then look at the board.

#include <cmath>

#include <QApplication>
#include <QDoubleSpinBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QTabWidget>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include "Appearance.h"
#include "BoardView.h"
#include "MainWindow.h"
#include "McpHttpServer.h"
#include "SchematicView.h"
#include "Theme.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Model3d.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/mcp/Session.h"

using namespace ctrlboard::core;

namespace {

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

class UiTest : public QObject {
    Q_OBJECT

private slots:
    void aPartIsSelectedMovedTurnedAndFlipped() {
        ctrlboard::mcp::Session session;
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

    void aTrackIsDrawnFromPadToPadWithAVia() {
        ctrlboard::mcp::Session session;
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
        ctrlboard::mcp::Session session;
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
        const std::string before = ctrlboard::io::writeBoard(board);
        const double yaw = view.camera().yaw;
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        QTest::mouseMove(&view, QPoint(45, 5));
        QTest::mouseMove(&view, QPoint(85, 5));
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, QPoint(85, 5));
        QVERIFY(std::abs(view.camera().yaw - yaw) > 10);
        QCOMPARE(ctrlboard::io::writeBoard(board), before);

        // A dimension is given a value and the part goes there.
        QSignalSpy asked(&view, &BoardView::dimensionActivated);
        view.repaint();
        const ctrlboard::io::DimensionDrawing drawing = ctrlboard::io::dimensionDrawing(board, 0);
        const Vec3 label = view.camera().project({(drawing.from.x + drawing.to.x) / 2, drawing.from.y, drawing.from.z});
        QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(static_cast<int>(label.x), static_cast<int>(label.y)));
        QCOMPARE(asked.count(), 1);
        QCOMPARE(asked.first().first().toInt(), 0);
        QVERIFY(view.setDimensionValue(0, 17.25));
        QCOMPARE(board.footprints[1].position.x, fromMm(17.25));
        QVERIFY(session.undo());
        QCOMPARE(session.board.footprints[1].position.x, fromMm(22));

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
        ctrlboard::io::saveBoard(sample(), path.toStdString());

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

        const QByteArray shot = qgetenv("CTRLBOARD_TEST_SHOT");
        if (!shot.isEmpty()) {
            window.grab().save(QString::fromLocal8Bit(shot));
        }
        // Leave without the "unsaved changes" question.
        view->deleteSelected();
        QVERIFY(window.openFile(path));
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
        ctrlboard::io::saveBoard(board, path.toStdString());

        MainWindow window;
        window.resize(1280, 800);
        QVERIFY(window.openFile(path));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* tabs = window.findChild<QTabWidget*>();
        auto* schematic = window.findChild<SchematicView*>();
        QVERIFY(tabs && schematic);
        tabs->setCurrentWidget(schematic);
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
        const QByteArray shot = qgetenv("CTRLBOARD_TEST_SHOT_SCHEMATIC");
        if (!shot.isEmpty()) {
            window.grab().save(QString::fromLocal8Bit(shot));
        }
    }

    void anAgentWorksOnTheOpenBoardOverHttp() {
        ctrlboard::mcp::Session session;
        session.board = sample();
        int changes = 0;
        session.onChange = [&] { ++changes; };
        McpHttpServer server(session);
        QVERIFY(server.start(18765));
        const QUrl url(server.address());

        const auto post = [&](const QByteArray& body, const QByteArray& extra = {}) {
            QTcpSocket socket;
            socket.connectToHost(url.host(), static_cast<quint16>(url.port()));
            if (!socket.waitForConnected(3000)) {
                return QByteArray("no connection");
            }
            socket.write("POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n" + extra +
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
        QVERIFY(answer.contains("\"name\":\"ctrlboard\""));

        QVERIFY(post(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").startsWith("HTTP/1.1 202"));
        QVERIFY(post(R"({"jsonrpc":"2.0","id":1,"method":"ping"})", "Origin: https://example.com\r\n").startsWith("HTTP/1.1 403"));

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
};

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName("ctrl32-tests");
    QApplication::setApplicationName("ctrlBOARD-tests");
    Theme::apply(app, "dark");
    Appearance::apply("ctrlboard", "");
    UiTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_ui.moc"
