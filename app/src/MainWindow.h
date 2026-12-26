#pragma once

#include <QHash>

#include <optional>

#include "MultiEdit.h"

#include <QFileIconProvider>

#include <functional>
#include <memory>
#include <utility>
#include <vector>
#include <QDateTime>
#include <QMainWindow>
#include <QString>

#include "ctrleda/drc/Drc.h"
#include "ctrleda/mcp/Session.h"
#include "Recovery.h"

class QFrame;
class QToolBar;
#include "BoardView.h"
class SchematicView;
class LibraryEditor;
class QTabWidget;
class McpHttpServer;
class QAction;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;
class QThread;
class QTimer;
class QTreeWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    // Every sheet of the schematic and then the board, one page each, as a PDF file.
    // Puts the window where and as large as it was when the program was last closed.
    void restoreWindow();
    // The schematic, the board, the library and the 3D picture that were in windows of their own when the
    // program was closed: in their own windows again, where they were. Called once the main window is shown.
    void restoreSeparateWindows();
    // The start page: the projects from GitHub kept in the program to choose from, a new one to download,
    // a new board, a board from a file; and the folder where downloaded projects go.
    void showWelcome();
    // Where projects downloaded from git go, each in a folder of its name: kept in the settings.
    // The boards last opened or saved from the disk, the latest first (ten at most); kept in the settings.
    static QStringList recentBoards();
    static void rememberRecentBoard(const QString& path);
    static QString projectsFolder();
    static void setProjectsFolder(const QString& folder);
    void defaultPanelSizes();
    static void keepOnScreen(QWidget* window);
    bool m_panelsRestored = false;
    bool m_probing = false;  // a selection is being passed on: the views it reaches do not pass it back
    // The window of a drawing or a text of the board itself: a new one, or the one with this index.
    void editBoardDrawing(int index = -1, ctrleda::core::Point at = {5'000'000, 5'000'000});
    // The finding in this row of the Problems list is in order: the rule check leaves it out from now on.
    void excludeFinding(int row);
    void checkRules();
    // Takes the mouse, the wheel and the keys of the commands from the stored settings.
    void applySettings();
    void setUnits(const QString& units);
    QString units() const { return m_units; }
    QLabel* positionLabel() const { return m_position; }
    bool writePdf(const QString& path, QString* error = nullptr) const;
    MainWindow();
    ~MainWindow() override;

    // Keeps a copy of the board for recovery when it has changes not saved and not copied yet; true when
    // it wrote one. The timer of the settings calls it (Settings::autosaveMinutes).
    bool keepCopy();
    Recovery& recovery() { return *m_recovery; }
    // Copies left behind by a crash: offered in a window to recover, delete or leave for later.
    void offerRecovery();
    // Opens a copy left behind as the board of this window, unsaved, under the file it is a copy of.
    bool recoverCopy(const Recovery::Entry& entry);

    bool openFile(const QString& path);
    // The same for a file of any program known here: a board of ctrlEDA is opened, a project of another one brought in.
    bool openAny(const QString& path);
    // For work without anybody at the screen (--pdf, --screenshot): no question and no message box, what is wrong
    // goes to `problem`. Projects of other programs too.
    bool openQuietly(const QString& path, QString* problem = nullptr);
    bool openInPlace(const QString& path);   // asks first about what is not saved

    // Git: a repository cloned from its address into a folder; its files in the project tree; pull, and a
    // commit of everything changed pushed back. The repositories used are kept in a list.
    struct GitRepository {
        QString url, folder;
    };
    bool cloneRepository(const QString& url, const QString& folder);
    bool openRepository(const QString& folder);
    bool gitPull();
    bool gitCommitAndPush(const QString& message);
    void refreshGit();
    QString gitRoot() const { return m_gitRoot; }
    static QList<GitRepository> gitRepositories();
    // The commits of a file, newest first.
    struct GitCommit {
        QString hash, date, author, subject;
    };
    QList<GitCommit> gitHistory(const QString& path) const;
    // What differs between the open board and the board of its file at commit `revision`.
    struct BoardChange {
        enum class Kind { Added, Removed, Moved, Changed, Other };
        Kind kind = Kind::Other;
        QString reference, text;
    };
    static std::vector<BoardChange> boardChanges(const ctrleda::core::Board& before, const ctrleda::core::Board& now);
    bool boardAt(const QString& revision, ctrleda::core::Board& board) const;
    QStringList gitBranches() const;   // local first, then remote ones not yet checked out
    bool gitSwitch(const QString& branch, bool create);
    // Size, build and contents of a board, as the rows of a small table.
    static QString boardInfoText(const ctrleda::core::Board& board);
    // Opens a file of another program's project (KiCad, EAGLE, Altium, EasyEDA) as the board made from it; false when it
    // is no such file, or the user thought better of it.
    bool openForeign(const QString& path);
    void showSchematic();
    void showBoard();
    // Opens the library tab on a footprint (or, failing that, a symbol) of this name.
    void showLibrary(const QString& name);
    BoardView* boardView() const { return m_view; }
    ctrleda::mcp::Session& session() { return m_session; }

public:
    // Says in the status bar when an installed library pack has a new version. now: also when it was looked for today.
    void lookForPackUpdates(bool now = false);

signals:
    // The libraries are read (at the start, after the library folders changed).
    void librariesReady();

protected:
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void buildActions();
    void buildPanels();

    // The session changed (from the window or from an agent over MCP).
    void sessionChanged();
    void refreshSheets();
    // What is open now - the board, a sheet, the 3D view, the library or a file on a tab - in bold and chosen in
    // the project tree, its folders unfolded. The tree itself stays as it is, so a click never moves it.
    void showInTree();
    void refreshLayers(bool rebuild = false);
    void refreshNets();
    void refreshProperties();
    void showBoardStatus();
    void refreshTitle();
    void applyProperties();

    void newBoard();
    void open();
    bool save();
    bool saveAs();
    bool confirmDiscard();
    void importFootprints();
    void importNetlist();
    void importSymbols();
    void updateBoardFromSchematic();
    struct PickRow;
    void fillPicker(QTreeWidget* list, QLabel* note, const QString& typed, const std::vector<PickRow>& rows);
    bool finishesOnF(const char* name);
    void markBoardTool();
    void lightTool(QAction* action);
    bool askAboutFootprints(ctrleda::core::Board& board);
    void placeFootprint();
    void addPour();
    void listPours();   // Board -> Copper Pours: every pour in a list
    void editRules();
    void editAppearance();
    void editLineWidths();
    void autoroute();
    void unrouteAll();
    void exportFabrication();
    // The Gerber viewer with the file at `path` and the other manufacturing files of its folder, or with
    // what a ZIP archive holds.
    void showManufacturingFiles(const QString& path);
    void editVariants();
    void printOrPdf();
    void addKeepout();
    bool onSchematic() const;
    // The 3D view in its own window has the keys: the commands work on its selection.
    bool in3dWindow() const;
    BoardView* activeView() const;
    bool onLibrary() const;
    void placeSymbol();
    void askLabel(ctrleda::core::Point at);
    void askText(ctrleda::core::Point at);
    void placePower();
    void editSheet();
    void workMenu(const QPoint& global);   // of the right button, on the board and in the schematic
    // What belongs to which page: a command, a menu or a panel is shown on its pages only, as in KiCad
    // where the schematic, the board and the library each have their own menus.
    // A document is the start page or a file of a project, on a tab beside them.
    enum PageMask { OnBoard = 1, OnSchematic = 2, OnLibrary = 4, OnDocument = 8, OnAll = 15 };
    // What a row of the project panel stands for.
    enum class ProjectItem { Group, Sheet, Board, View3d, Library, Output, File, Repository };
    QFileIconProvider m_fileIcons;
    int pageOfActions() const;   // the page the commands work on: the one in the window being worked in
    int pageOfPanels() const;    // the page shown beside the panels of this window
    void showPageItems();
    void keepProjectOnTop();
    void cloneDialog();
    void commitDialog();
    void historyDialog(const QString& path);
    void compareDialog(const QString& revision, const QString& title);
    void branchesDialog();
    void rememberRepository(const QString& url, const QString& folder);
    void forgetRepository(const QString& folder);
    // Asks, takes the project off the list, closes it when it is the one open, and - when asked to - moves its
    // folder to the trash. False when the user thought better of it.
    bool removeRepository(const QString& folder);
    // Projects of other programs (KiCad, EAGLE, Altium, EasyEDA): the file that stands for the project `path` belongs
    // to, or empty when it is no such file. The board made from it is kept beside it as .ctrlboard.
    static QString foreignProject(const QString& path);
    // `which` names one of several boards in a project of EasyEDA; empty when it has one.
    static QString convertedPath(const QString& project, const QString& which = {});
    static QStringList boardsOf(const QString& project);
    // Which of them the user wants; false when none.
    bool chooseBoard(const QString& project, QString& which);
    // Makes the .ctrlboard file of a project unless it is there already; returns its path, or empty with the problem.
    QString convertProject(const QString& project, QString* problem, const QString& which = {});
    void importBoard();   // asks for the file
    // Reads the 3D models the KiCad project beside a freshly converted board names, and keeps them in it.
    void modelsOfConverted();
    // ---- tabs beside the board, the schematic and the library
    class DocumentPage* openDocument(const QString& path);
    void closeTab(int index);
    void updateTabs();              // the tabs show while there is one besides the three pages
    void tabMenu(const QPoint& where);
    void showWork();                // from the start page or a file to the board (or the schematic, when there is no board yet)
    QWidget* m_start = nullptr;     // the start page
    std::function<void()> m_refreshStart;
    static QStringList boardsNearby();   // boards on the disk where projects are, the latest first
    bool gitProblem(const QString& title, const QString& what);
    QString m_gitRoot, m_gitBranch;
    QStringList m_gitFiles;
    QHash<QString, QString> m_gitStatus;
    int m_gitAhead = 0, m_gitBehind = 0;
    void refreshStatusProblems();
    void refreshBoardInfo();
    std::vector<std::pair<QAction*, int>> m_pageActions;
    std::vector<std::pair<QDockWidget*, int>> m_pagePanels;
    void readLibraries();
    // The parts read from the library folders (a list per folder, in their order) become the library.
    void librariesRead(std::vector<std::vector<ctrleda::mcp::Session::LibraryFile>>&& read, const QStringList& missing);
    int m_libraryReading = 0;
    QList<QThread*> m_libraryThreads;
    void editLibraryFolders();
    void askSheet(ctrleda::core::Point at);
    void askSheetPin(int box, ctrleda::core::Point at);
    void buildSchematicTools(QToolBar* bar);
    void editSymbol(int index);
    void editProperties();
    void findInSchematic();
    void findOnBoard();
    void updateSchematicFromBoard();
    void tuneSelectedTrack();
    void routeExternally();   // another program routes the board: out as DSN, back as SES
    void autorouteDiffPair();
    void fanoutSelectedPart();
    void straightenTracks();
    void roundTrackCorners();
    // Puts the selected track with its route, or the selected via, into a group of footprints.
    void addCopperToGroup();
    bool importKicadProject(const QString& path);
    void editSettings(int chapter = 0);
    bool pageActive(const QWidget* page) const;
    void showPage(QWidget* page);
    void detachPage(QWidget* page);
    // The same, dropped with the mouse at a place of the screen: there it opens, filling another monitor.
    void detachPageTo(QWidget* page, QPoint where);
    void detachDocument(QWidget* page, const QPoint* where = nullptr);
    void windowAt(QWidget* window, QPoint where);
    // The other boards in the enclosure of this one, read again when their files changed.
    void readNeighbours();
    void enclosureBoards();
    void keepEnclosure();
    QString startFolder() const;
    static void keepFolder(const QString& file);
    // Cross-probing, as KiCad does it: a part selected in the schematic is selected on the board (2D and the
    // 3D window) too, and one selected on the board in the schematic, on its sheet.
    void probeFromSchematic();
    void probeNetToBoard();                        // the net of the wire or net name selected lights up on the board
    void probeNetToSchematic(int net);             // a net of the board on its sheet of the schematic; 0 = none
    bool netProbing() const;                       // Highlight the Net of What Is Selected is on
    int m_probedNet = 0;                           // lit on the board from the schematic
    void probeFromBoard(BoardView* from);
    void attachPage(QWidget* page);
    void open3dWindow();
    BoardView* m_view3dWindow = nullptr;
    bool m_3dHasKeys = false;  // the 3D window is the active one
    QWidget* m_boardPage = nullptr;
    QToolBar* m_boardBar = nullptr;
    QToolBar* m_drawBar = nullptr;    // down the right side of the board: outline, cutouts, drawing, holes, edge
    QFrame* m_drawStrip = nullptr;    // the layer and the line width while something is drawn on a layer
    void startDrawing(BoardView::DrawKind kind, BoardView::DrawTarget target);
    void showDrawStrip();
    void chooseDrawLayer(int row);
    void importCad(const QString& path);
    void editOutline(int cutout);     // the window for the exact shape; -1: the board itself
    QStringList netNamesOffered() const;
    std::string m_lastLabel;  // the name given last; the next one offered is the one after it (D0, D1, ...)
    void checkSchematic();
    void checkSchematicQuietly();  // the findings again after an edit, once the schematic has been checked
    bool m_schematicChecked = false;
    std::vector<ctrleda::core::SchProblem> m_schematicProblems;
    void insertEnclosure();
    void libraryPacks(const QString& wanted = {});   // libraries of manufacturers from the net and other sources; wanted: a part to look for
    QLabel* m_packNews = nullptr;   // in the status bar: packs with a new version
    void insertStl();
    void pickModel();
    void addDimension();
    void editDimension(int index);
    void checkCollisions();
    void editThickness();
    void about();
    void showProblems(const QStringList& lines, const std::vector<ctrleda::core::Point>& places);

    ctrleda::mcp::Session m_session;
    BoardView* m_view = nullptr;
    SchematicView* m_schematic = nullptr;
    QWidget* m_schematicPage = nullptr;      // the schematic with its tools on the left
    std::vector<std::pair<int, QAction*>> m_schematicTools;  // tool of the view and its button
    LibraryEditor* m_library = nullptr;
    QTabWidget* m_tabs = nullptr;
    McpHttpServer* m_mcp = nullptr;
    McpHttpServer* serveAgents(bool on);   // starts the server for AI agents, or stops it
    QString m_path;
    std::string m_saved;   // the board as it was last saved, to tell whether it changed
    std::unique_ptr<Recovery> m_recovery;   // the copy of unsaved work of this window
    std::string m_copied;                   // the board as it was last copied for recovery
    QTimer* m_autosave = nullptr;
    // The board is as in its file (saved, opened, new): no copy for recovery is needed.
    void boardInFile();
    bool m_refreshing = false;
    int m_drawRow = -1;     // the drawing layer chosen in the panel of the layers; -1 = a copper layer
    int m_layerSeen = 0;    // the active copper layer when the panel was filled last

    QAction* m_undo = nullptr;
    QAction* m_redo = nullptr;
    QAction* m_selectTool = nullptr;
    QAction* m_routeTool = nullptr;
    QAction* m_view3d = nullptr;
    QAction* m_labelTool = nullptr;
    QAction* m_sheetUp = nullptr;
    QLabel* m_sheetPath = nullptr;           // which sheet of the schematic is shown
    QDoubleSpinBox* m_z = nullptr;
    QLabel* m_model = nullptr;
    QPushButton* m_modelPick = nullptr;
    QPushButton* m_modelDrop = nullptr;

    QTreeWidget* m_layers = nullptr;
    QDateTime m_folderStamp;   // the folder of the project as the tree last listed it
    QTreeWidget* m_sheets = nullptr;
    QTreeWidget* m_nets = nullptr;
    class LayerBar* m_layerBar = nullptr;
    QWidget* m_status = nullptr;
    class QProgressBar* m_statusBars[3] = {};
    QLabel* m_statusCounts[3] = {};
    QLabel* m_statusProblems = nullptr;
    QLabel* m_boardInfo = nullptr;
    std::vector<class QPushButton*> m_unitButtons;
    QListWidget* m_problems = nullptr;
    std::vector<ctrleda::core::Point> m_problemPlaces;
    std::vector<std::string> m_problemTypes;  // of the findings of the rule check, row by row

    QLabel* m_propertyTitle = nullptr;
    QLineEdit* m_value = nullptr;
    QDoubleSpinBox* m_x = nullptr;
    QDoubleSpinBox* m_y = nullptr;
    QDoubleSpinBox* m_rotation = nullptr;
    QComboBox* m_side = nullptr;
    class QFormLayout* m_propertyForm = nullptr;
    QWidget* m_modelButtonsRow = nullptr;   // the buttons of the 3D model, as one row of the form
    QComboBox* m_variant = nullptr;      // which assembly variant the windows show
    QAction* m_variantAction = nullptr;  // its place in the toolbar; hidden while the board has no variants
    QCheckBox* m_doNotPlace = nullptr;
    QTableWidget* m_fields = nullptr;
    std::optional<multiedit::Shared> m_multi;  // several parts selected: what they shared when the panel was filled
    bool showSeveral();    // fills the panel for several selected parts; false when there are not several
    bool applySeveral();   // writes what was changed to all of them; false when there are not several

    QLabel* m_position = nullptr;
    // The unit lengths are shown in at the cursor: "mm", "mil" or "in". Files and rules stay in millimetres.
    QString m_units = QStringLiteral("mm");
    QString positionText(double xMm, double yMm) const;
    QLabel* m_open = nullptr;
    QLabel* m_agent = nullptr;
};
