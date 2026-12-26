#pragma once

#include <QByteArray>
#include <QDialog>
#include <QString>
#include <QUrl>
#include <vector>

class QLabel;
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

// Where the lists are read from, libraries and enclosures; the environment variable CTRLEDA_PACK_INDEX names another one
// instead of them.
std::vector<QUrl> indexAddresses();
// The packs of a list. Entries that could write outside their folder, or whose files have no
// checksum, are left out. Throws nothing: a broken list gives no packs and says why in problem.
std::vector<Pack> parseIndex(const QByteArray& json, QString* problem = nullptr);
// The version of a pack installed in the folder of libraries; empty when it is not there.
QString installedVersion(const QString& librariesFolder, const QString& id);
// Whether the bytes are the file the list promises.
bool matches(const File& file, const QByteArray& bytes);
// Writes the note that says which version of a pack the folder holds.
bool writeInstalled(const QString& librariesFolder, const Pack& pack);
bool remove(const QString& librariesFolder, const QString& id);

}  // namespace packs

class LibraryPacksDialog : public QDialog {
    Q_OBJECT
public:
    LibraryPacksDialog(const QString& librariesFolder, QWidget* parent = nullptr);
    ~LibraryPacksDialog() override;
    // True when a pack was installed or removed: the libraries want reading again.
    bool changed() const { return m_changed; }
    int packCount() const { return static_cast<int>(m_packs.size()); }
    bool busy() const { return m_reply != nullptr; }
    QString message() const;
    void install(int index);
    void removePack(int index);

private:
    void fetchIndex(std::size_t which = 0);
    void say(const QString& text);
    void fill();
    void fetchNextFile();
    void finishInstall(bool ok, const QString& text);
    int chosen() const;

    QString m_folder;
    QNetworkAccessManager* m_net;
    QNetworkReply* m_reply = nullptr;
    std::vector<packs::Pack> m_packs;
    QString m_trouble;   // why one of the lists could not be read
    QTreeWidget* m_list;
    QLabel* m_message;
    QProgressBar* m_progress;
    QPushButton* m_install;
    QPushButton* m_remove;
    int m_installing = -1;
    std::size_t m_file = 0;
    int m_tries = 0;  // how often the file being fetched was asked for again
    qint64 m_done = 0;
    bool m_changed = false;
};
