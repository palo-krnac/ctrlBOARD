#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

class QWidget;

// Git, as the program uses it: the git of the computer (Git for Windows, the git of Linux or macOS), run in
// the folder of a repository. Nothing of git is built into the program; sign-ins go through git's own
// credential helper (on Windows the Git Credential Manager opens its window), never through a terminal.
namespace git {

struct Result {
    int code = -1;
    QString out, err;
    bool ok() const { return code == 0; }
    // The last lines git wrote about what went wrong, for a message.
    QString problem() const;
};

// The git program, or empty when the computer has none.
QString executable();

// Runs git with `args` in `folder`. With `busy` given, a window with `label` shows while it runs, the
// program keeps drawing, and Cancel stops git.
Result run(const QStringList& args, const QString& folder, QWidget* busy = nullptr, const QString& label = {}, int timeoutMs = 600000);

// The top folder of the repository `path` lies in, or empty.
QString topLevel(const QString& path);
// Every file of the repository, tracked and new (what .gitignore leaves out is not), relative to its top.
QStringList files(const QString& root);
// What changed, by file relative to the top: "M" changed, "A" added, "D" deleted, "?" new, "U" in conflict.
QHash<QString, QString> status(const QString& root);
QString branch(const QString& root);
// How far the branch is from the one it follows: commits to push and to pull.
void aheadBehind(const QString& root, int& ahead, int& behind);
// The name a clone of `url` gets: "https://github.com/a/board.git" -> "board".
QString nameFromUrl(const QString& url);

}  // namespace git
