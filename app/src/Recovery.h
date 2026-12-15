#pragma once

#include <memory>
#include <string>
#include <vector>

#include <QDateTime>
#include <QString>

class QLockFile;

// Copies of unsaved work, for when the program ends without saving: it crashes, the computer loses power.
// Each running window keeps its copy under an id of its own in the recovery folder: <id>.ctrlboard (the
// board), <id>.json (which file it is a copy of, when it was made) and <id>.lock, held as long as the window
// lives. A copy whose lock nobody holds was left behind by a program that is gone: it is offered at the next
// start (see orphans).
class Recovery {
public:
    // What a copy left behind is: its id, the board's name, the file it is a copy of (empty for a board
    // never saved), when it was made, and when that file was last saved (invalid when there is none).
    struct Entry {
        QString id;
        QString name;
        QString path;
        QDateTime made;
        QDateTime fileSaved;
    };

    Recovery();
    ~Recovery();
    Recovery(const Recovery&) = delete;
    Recovery& operator=(const Recovery&) = delete;

    // Where the copies are: CTRLBOARD_RECOVERY, when set, else the folder of the program's data.
    static QString folder();

    // Keeps the text of the board as the copy of this window; false when it cannot be written.
    bool store(const std::string& board, const QString& name, const QString& path);
    // No copy any more: the board is saved, or given up on purpose.
    void clear();
    bool hasCopy() const { return m_stored; }
    QString id() const { return m_id; }

    // The copies left behind by programs that are gone, the newest first.
    static std::vector<Entry> orphans();
    // The board text of a copy left behind; empty when it cannot be read.
    static std::string read(const QString& id);
    // Deletes a copy left behind.
    static void discard(const QString& id);

private:
    QString file(const QString& extension) const;
    QString m_id;
    std::unique_ptr<QLockFile> m_lock;
    bool m_stored = false;
};
