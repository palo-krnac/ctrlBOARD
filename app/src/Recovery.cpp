#include "Recovery.h"

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

namespace {

bool writeWhole(const QString& path, const QByteArray& bytes) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

QString inFolder(const QString& id, const QString& extension) {
    return QDir(Recovery::folder()).filePath(id + QLatin1Char('.') + extension);
}

}  // namespace

Recovery::Recovery() : m_id(QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

Recovery::~Recovery() {
    clear();
    if (m_lock) m_lock->unlock();   // takes the lock file away
}

QString Recovery::folder() {
    const QString chosen = qEnvironmentVariable("CTRLBOARD_RECOVERY");
    if (!chosen.isEmpty()) return chosen;
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(QStringLiteral("recovery"));
}

QString Recovery::file(const QString& extension) const { return inFolder(m_id, extension); }

bool Recovery::store(const std::string& board, const QString& name, const QString& path) {
    if (!QDir().mkpath(folder())) return false;
    if (!m_lock) {
        // Held while this window lives: the copy is not offered to another start of the program meanwhile.
        auto lock = std::make_unique<QLockFile>(file(QStringLiteral("lock")));
        lock->setStaleLockTime(0);
        if (!lock->tryLock(0)) return false;
        m_lock = std::move(lock);
    }
    // The board first: a description without its board is never left.
    if (!writeWhole(file(QStringLiteral("ctrlboard")), QByteArray::fromStdString(board))) return false;
    QJsonObject about;
    about[QStringLiteral("name")] = name;
    about[QStringLiteral("path")] = path;
    about[QStringLiteral("made")] = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    if (!writeWhole(file(QStringLiteral("json")), QJsonDocument(about).toJson(QJsonDocument::Compact))) return false;
    m_stored = true;
    return true;
}

void Recovery::clear() {
    QFile::remove(file(QStringLiteral("json")));
    QFile::remove(file(QStringLiteral("ctrlboard")));
    m_stored = false;
}

std::vector<Recovery::Entry> Recovery::orphans() {
    std::vector<Entry> found;
    const QDir dir(folder());
    if (!dir.exists()) return found;
    for (const QFileInfo& info : dir.entryInfoList({QStringLiteral("*.ctrlboard"), QStringLiteral("*.json")}, QDir::Files)) {
        const QString id = info.completeBaseName();
        // A copy is left behind when nobody holds its lock: the program that made it is not running.
        QLockFile lock(inFolder(id, QStringLiteral("lock")));
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0)) continue;
        lock.unlock();
        if (info.suffix() != QStringLiteral("json")) {
            if (!QFileInfo::exists(inFolder(id, QStringLiteral("json")))) QFile::remove(info.filePath());   // a board without its description
            continue;
        }
        QFile description(info.filePath());
        const QJsonObject about = description.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(description.readAll()).object() : QJsonObject();
        if (about.isEmpty() || !QFileInfo::exists(inFolder(id, QStringLiteral("ctrlboard")))) {
            discard(id);
            continue;
        }
        Entry entry;
        entry.id = id;
        entry.name = about.value(QStringLiteral("name")).toString();
        entry.path = about.value(QStringLiteral("path")).toString();
        entry.made = QDateTime::fromString(about.value(QStringLiteral("made")).toString(), Qt::ISODateWithMs).toLocalTime();
        if (!entry.path.isEmpty() && QFileInfo::exists(entry.path)) entry.fileSaved = QFileInfo(entry.path).lastModified();
        found.push_back(entry);
    }
    std::sort(found.begin(), found.end(), [](const Entry& a, const Entry& b) { return a.made > b.made; });
    return found;
}

std::string Recovery::read(const QString& id) {
    QFile file(inFolder(id, QStringLiteral("ctrlboard")));
    if (!file.open(QIODevice::ReadOnly)) return {};
    return file.readAll().toStdString();
}

void Recovery::discard(const QString& id) {
    QFile::remove(inFolder(id, QStringLiteral("json")));
    QFile::remove(inFolder(id, QStringLiteral("ctrlboard")));
    QFile::remove(inFolder(id, QStringLiteral("lock")));
}
