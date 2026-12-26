#pragma once

#include <QByteArray>
#include <QDialog>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <vector>

class QLabel;
class QLineEdit;
class QNetworkAccessManager;
class QNetworkReply;
class QProgressBar;
class QPushButton;
class QTreeWidget;

// Library packs are the libraries of manufacturers that are too large to come with the program.
// A list of them is kept on the net; a pack is a handful of library files that are fetched into a
// folder of their own inside the folder of the user's libraries.
namespace packs {

struct File {
    QString name;    // a plain file name
    QUrl url;
    qint64 size = 0;
    QString sha256;  // hexadecimal
};

struct Pack {
    QString id;  // the name of its folder
    QString title;
    QString description;
    QString licence;
    QString version;
    std::vector<File> files;
    qint64 size() const;
};

// A part of a pack, known from the list of parts before the pack is installed.
struct Part {
    QString name;
    QString footprint;
    QString text;  // value, order number, maker, description
    QString pack;  // id of the pack
};

// Where the lists are read from: that of ctrlEDA and the user's own sources. The environment variable CTRLEDA_PACK_INDEX
// names another one instead of all of them.
std::vector<QUrl> indexAddresses();
// The user's own sources: the https address of a list, or a folder on the disk with packs. Kept in the settings.
QStringList ownSources();
void setOwnSources(const QStringList& sources);
// The packs of a folder on the disk: of its index.json, else every folder in it (or in its "packs") that holds libraries.
std::vector<Pack> readFolder(const QString& folder);
std::vector<Part> parseParts(const QByteArray& json);
// The parts of a folder without a list of parts, read from its libraries.
std::vector<Part> partsOf(const Pack& pack);
// Those that hold every word typed; a name that is or begins with the words comes first.
std::vector<Part> search(const std::vector<Part>& parts, const QString& typed, std::size_t limit);
// The packs of a list. Entries that could write outside their folder, or whose files have no
// checksum, are left out. Throws nothing: a broken list gives no packs and says why in problem.
// from: the address of the list. The addresses of files may be relative to it, and files that lie beside a list on the
// disk are taken from there.
std::vector<Pack> parseIndex(const QByteArray& json, QString* problem = nullptr, const QUrl& from = {});
// The version of a pack installed in the folder of libraries; empty when it is not there.
QString installedVersion(const QString& librariesFolder, const QString& id);
// Whether the bytes are the file the list promises.
bool matches(const File& file, const QByteArray& bytes);
// Writes the note that says which version of a pack the folder holds.
bool writeInstalled(const QString& librariesFolder, const Pack& pack);
bool remove(const QString& librariesFolder, const QString& id);
// Whether a pack is installed in another version than the one on offer.
bool hasUpdate(const QString& librariesFolder, const Pack& pack);
// Whether packs are installed without their 3D models, which come one by one when a part needs them (FarModels).
bool modelsWhenNeeded();
void setModelsWhenNeeded(bool on);
// Whether the installed pack is one without its models.
bool lacksModels(const QString& librariesFolder, const QString& id);
// Whether the pack came with the program: it lies among the libraries beside it.
bool comesWithProgram(const QString& id);
bool anyInstalled(const QString& librariesFolder);
// Looks for new versions of the installed packs at the start of the program, once a day; can be turned off.
bool lookForUpdates();
void setLookForUpdates(bool on);

}  // namespace packs

// Reads the lists of all sources, one after the other; says ready once, also when some could not be read.
class PackLists : public QObject {
    Q_OBJECT
public:
    explicit PackLists(QObject* parent = nullptr);
    void read(bool partsToo);
    bool busy() const { return m_reply != nullptr; }
    const std::vector<packs::Pack>& packs() const { return m_packs; }
    const std::vector<packs::Part>& parts() const { return m_parts; }
    QString trouble() const { return m_trouble; }   // why one of the lists could not be read
    QNetworkAccessManager* net() { return m_net; }

signals:
    void ready();        // the packs
    void partsReady();   // what is in them

private:
    void next();
    void nextParts();
    void take(std::vector<packs::Pack>&& found);

    QNetworkAccessManager* m_net;
    QNetworkReply* m_reply = nullptr;
    std::vector<QUrl> m_addresses;
    std::size_t m_at = 0;
    bool m_partsToo = false;
    std::vector<packs::Pack> m_packs;
    std::vector<packs::Part> m_parts;
    QString m_trouble;
};

class LibraryPacksDialog : public QDialog {
    Q_OBJECT
public:
    // wanted: a part to look for in the packs at once.
    LibraryPacksDialog(const QString& librariesFolder, QWidget* parent = nullptr, const QString& wanted = {});
    ~LibraryPacksDialog() override;
    // True when a pack was installed or removed: the libraries want reading again.
    bool changed() const { return m_changed; }
    int packCount() const { return static_cast<int>(m_packs.size()); }
    bool busy() const { return m_reply != nullptr || m_lists->busy(); }
    QString message() const;
    void install(int index);
    void removePack(int index);
    void updateAll();

private:
    void fetchIndex();
    void showPacks();
    void showFound();
    void editSources();
    void say(const QString& text);
    void fill();
    void fetchNextFile();
    void fetchModelList(qint64 bytes);
    void finishInstall(bool ok, const QString& text);
    int chosen() const;

    QString m_folder;
    PackLists* m_lists;
    QNetworkReply* m_reply = nullptr;
    std::vector<packs::Pack> m_packs;
    QLineEdit* m_search;
    QTreeWidget* m_found;   // the parts the search finds
    QTreeWidget* m_list;
    QLabel* m_message;
    QProgressBar* m_progress;
    QPushButton* m_install;
    QPushButton* m_remove;
    QPushButton* m_updateAll;
    std::vector<QString> m_waiting;   // packs to be updated after the one being fetched
    int m_installing = -1;
    bool m_far = false;      // the pack being fetched comes without its 3D models
    bool m_farRefused = false;   // its server sends no parts of a file
    std::size_t m_file = 0;
    int m_tries = 0;  // how often the file being fetched was asked for again
    qint64 m_done = 0;
    bool m_changed = false;
};
