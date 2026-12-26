#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QLibraryInfo>
#include <QThread>
#include <QTimer>
#include <QTranslator>

#include <cstdlib>
#include <exception>

#include "Appearance.h"
#include "Application.h"
#include "BoardView.h"
#include "MainWindow.h"
#include "Settings.h"
#include "Theme.h"
#include "Translator.h"

int main(int argc, char* argv[]) {
    Application app(argc, argv);
    QApplication::setApplicationName("ctrlEDA");
    QApplication::setOrganizationName("ctrl32");
    QApplication::setApplicationVersion(CTRLEDA_VERSION);
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/app/ctrlEDA.svg")));
    // On Linux the window finds its icon and its menu entry by this name (ctrleda.desktop).
    QGuiApplication::setDesktopFileName(QStringLiteral("ctrleda"));

    Settings::takeOver();

    // The window is written in English; any other language comes from a table.
    const Settings settings = Settings::load();
    const QString language = TableTranslator::resolve(settings.language);
    TableTranslator translator;
    if (translator.loadLanguage(language)) {
        QApplication::installTranslator(&translator);
    }
    // Qt's own texts (OK, Cancel, the file dialogs), where they are installed.
    // The Windows installer keeps them as qt_xx.qm in "translations" beside the program. The words used most are in the
    // table of the program too (see Translator.cpp), for a machine without either.
    QTranslator qtTexts;
    const QString installed = QLibraryInfo::path(QLibraryInfo::TranslationsPath), beside = QCoreApplication::applicationDirPath() + QStringLiteral("/translations");
    for (const auto& [name, folder] : std::initializer_list<std::pair<QString, QString>>{
             {QStringLiteral("qtbase_") + language, installed}, {QStringLiteral("qtbase_") + language, beside}, {QStringLiteral("qt_") + language, beside}}) {
        if (language != QLatin1String("en") && qtTexts.load(name, folder)) {
            QApplication::installTranslator(&qtTexts);
            break;
        }
    }

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument("board", "A .ctrlboard file to open.");
    // For checking the window without a person in front of it.
    QCommandLineOption screenshot("screenshot", "Save a picture of the window to <file> and quit.", "file");
    parser.addOption(screenshot);
    QCommandLineOption schematic("schematic", "Start on the schematic tab.");
    parser.addOption(schematic);
    QCommandLineOption library("library", "Start in the library editor on the part <name>.", "name");
    parser.addOption(library);
    QCommandLineOption solid("3d", "Start in the 3D view.");
    parser.addOption(solid);
    QCommandLineOption pdf("pdf", "Write the schematic and the board of the opened file to the PDF <file> and quit.", "file");
    parser.addOption(pdf);
    parser.process(app);

    Theme::apply(app, settings.scheme);
    Appearance::loadFonts();
    Appearance::apply(settings.drawingColours, settings.drawingFont, settings.drawingChanges);

    MainWindow window;
    window.resize(1440, 900);
    if (!parser.isSet(screenshot) && !parser.isSet(pdf)) {
        window.restoreWindow();
    }
    QString foreign;
    if (!parser.positionalArguments().isEmpty()) {
        // A project of KiCad, EAGLE, Altium or EasyEDA is brought in once the window is up, after the question about
        // unsaved work: it tells what came with it.
        const QString file = parser.positionalArguments().first();
        const bool own = QFileInfo(file).suffix().compare(QStringLiteral("ctrlboard"), Qt::CaseInsensitive) == 0 || !QFileInfo::exists(file);
        if (parser.isSet(screenshot) || parser.isSet(pdf)) {
            QString problem;
            if (!window.openQuietly(file, &problem)) {
                qCritical("%s", qPrintable(problem));
                return 1;
            }
        } else if (own) {
            window.openFile(file);
        } else {
            foreign = file;
        }
    }
    if (parser.isSet(schematic)) {
        window.showSchematic();
    }
    window.show();
    if (parser.isSet(library)) {
        // After the libraries are read, which the window does once it is shown.
        const QString part = parser.value(library);
        QObject::connect(&window, &MainWindow::librariesReady, &window, [&window, part] { window.showLibrary(part); }, Qt::SingleShotConnection);
    }
    if (parser.isSet(solid)) {
        window.boardView()->set3d(true);
    }
    // Work left unsaved by a start that crashed: offered once the window is up. Then the windows of their
    // own as they were left, and - when no file was given to open - the start page.
    if (!parser.isSet(screenshot) && !parser.isSet(pdf)) {
        const bool fileGiven = !parser.positionalArguments().isEmpty();
        QTimer::singleShot(0, &window, [&window, fileGiven, foreign] {
            window.offerRecovery();
            if (!foreign.isEmpty()) window.openInPlace(foreign);
            window.restoreSeparateWindows();
            QTimer::singleShot(8000, &window, [&window] { window.lookForPackUpdates(); });   // when the libraries are read
            // Not over work just recovered.
            const auto& board = window.session().board;
            if (!fileGiven && board.footprints.empty() && board.tracks.empty() && board.schematic.symbols.empty()) window.showWelcome();
        });
    }

    if (parser.isSet(pdf)) {
        QString error;
        if (!window.writePdf(parser.value(pdf), &error)) {
            qCritical("%s", qPrintable(error));
            return 1;
        }
        return 0;
    }
    if (parser.isSet(screenshot)) {
        const QString file = parser.value(screenshot);
        // Once the libraries are read (the window shows its parts and models), and what they change is drawn.
        QObject::connect(&window, &MainWindow::librariesReady, &window, [&window, file] {
            QTimer::singleShot(2500, &window, [&window, file] {
                window.grab().save(file);
                QApplication::quit();
            });
        }, Qt::SingleShotConnection);
    }
    // The last resort, for an error that nothing caught: the unsaved work is kept as a copy, which the next start offers.
    static MainWindow* ending = nullptr;
    ending = &window;
    std::set_terminate([] {
        MainWindow* last = ending;
        ending = nullptr;   // once: what goes wrong here ends the program
        if (last && QThread::currentThread() == qApp->thread()) last->keepCopy();
        std::abort();
    });
    const int code = QApplication::exec();
    ending = nullptr;
    return code;
}
