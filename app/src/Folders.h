#pragma once

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QString>

// Where a file dialog opens when nothing better is known: where the last board was opened or saved, else the
// documents. Not the folder the program was started in: on Windows that is where it is installed (or
// System32), where nothing can be written.
inline QString lastFolder() {
    const QString last = QSettings().value(QStringLiteral("folders/last")).toString();
    if (!last.isEmpty() && QDir(last).exists()) return last;
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}

// A file name in that folder.
inline QString inLastFolder(const QString& name) { return QDir(lastFolder()).filePath(name); }
