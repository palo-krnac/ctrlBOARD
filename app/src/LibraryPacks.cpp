#include "LibraryPacks.h"

#include <algorithm>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkProxyFactory>
#include <QNetworkReply>
#include <QTimer>
#include <QNetworkRequest>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace packs {

namespace {

// A name that stays inside its folder: letters, digits and a few signs, no path.
bool plainName(const QString& name) {
    static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9 ._+-]{0,120}$"));
    return allowed.match(name).hasMatch() && !name.contains(QStringLiteral(".."));
}

// A pack brings libraries, their models and the papers of their licence, nothing that runs.
bool allowedKind(const QString& name) {
    static const QStringList endings = {QStringLiteral(".ctrllib"), QStringLiteral(".ctrlmodels"), QStringLiteral(".pdf"),
                                        QStringLiteral(".md"), QStringLiteral(".txt")};
    for (const QString& ending : endings) {
        if (name.endsWith(ending, Qt::CaseInsensitive)) return true;
    }
    return false;
}

}  // namespace

qint64 Pack::size() const {
    qint64 sum = 0;
    for (const File& file : files) sum += file.size;
    return sum;
}

std::vector<QUrl> indexAddresses() {
    if (qEnvironmentVariableIsSet("CTRLEDA_PACK_INDEX")) {
        const QString given = qEnvironmentVariable("CTRLEDA_PACK_INDEX");
        return {given.contains(QStringLiteral("://")) ? QUrl(given) : QUrl::fromLocalFile(given)};
    }
    return {QUrl(QStringLiteral("https://raw.githubusercontent.com/ctrlEDA/ctrlEDA_library/main/index.json")),
            QUrl(QStringLiteral("https://raw.githubusercontent.com/ctrlEDA/ctrlEDA_enclosure/main/index.json"))};
}

std::vector<Pack> parseIndex(const QByteArray& json, QString* problem) {
    std::vector<Pack> found;
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (!document.isObject()) {
        if (problem) *problem = error.errorString();
        return found;
    }
    for (const QJsonValue& entry : document.object().value(QStringLiteral("packs")).toArray()) {
        const QJsonObject object = entry.toObject();
        Pack pack;
        pack.id = object.value(QStringLiteral("id")).toString();
        pack.title = object.value(QStringLiteral("title")).toString(pack.id);
        pack.description = object.value(QStringLiteral("description")).toString();
        pack.licence = object.value(QStringLiteral("license")).toString();
        pack.version = object.value(QStringLiteral("version")).toString();
        bool sound = plainName(pack.id) && !pack.id.contains(QLatin1Char(' ')) && !pack.version.isEmpty();
        for (const QJsonValue& item : object.value(QStringLiteral("files")).toArray()) {
            const QJsonObject one = item.toObject();
            File file;
            file.name = one.value(QStringLiteral("name")).toString();
            file.url = QUrl(one.value(QStringLiteral("url")).toString());
            file.size = static_cast<qint64>(one.value(QStringLiteral("size")).toDouble());
            file.sha256 = one.value(QStringLiteral("sha256")).toString().toLower();
            const bool fetched = file.url.scheme() == QLatin1String("https") || file.url.isLocalFile();
            if (!plainName(file.name) || !allowedKind(file.name) || !fetched || file.sha256.size() != 64 || file.size <= 0) {
                sound = false;
                break;
            }
            pack.files.push_back(file);
        }
        if (sound && !pack.files.empty()) found.push_back(pack);
    }
    return found;
}

QString installedVersion(const QString& librariesFolder, const QString& id) {
    QFile note(librariesFolder + QLatin1Char('/') + id + QStringLiteral("/pack.json"));
    if (!note.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(note.readAll()).object().value(QStringLiteral("version")).toString();
}

bool matches(const File& file, const QByteArray& bytes) {
    return bytes.size() == file.size &&
           QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()) == file.sha256;
}

bool writeInstalled(const QString& librariesFolder, const Pack& pack) {
    QFile note(librariesFolder + QLatin1Char('/') + pack.id + QStringLiteral("/pack.json"));
    if (!note.open(QIODevice::WriteOnly)) return false;
    QJsonObject object;
    object.insert(QStringLiteral("id"), pack.id);
    object.insert(QStringLiteral("title"), pack.title);
    object.insert(QStringLiteral("version"), pack.version);
    object.insert(QStringLiteral("license"), pack.licence);
    note.write(QJsonDocument(object).toJson());
    return true;
}

bool remove(const QString& librariesFolder, const QString& id) {
    // Only a folder a pack was installed into is taken away, never anything else in the folder of libraries.
    if (!plainName(id) || installedVersion(librariesFolder, id).isEmpty()) return false;
    return QDir(librariesFolder + QLatin1Char('/') + id).removeRecursively();
}

}  // namespace packs

LibraryPacksDialog::LibraryPacksDialog(const QString& librariesFolder, QWidget* parent)
    : QDialog(parent), m_folder(librariesFolder), m_net(new QNetworkAccessManager(this)) {
    QNetworkProxyFactory::setUseSystemConfiguration(true);  // offices reach the net through a proxy
    setWindowTitle(tr("Library Packs"));
    resize(760, 420);
    auto* layout = new QVBoxLayout(this);
    auto* about = new QLabel(tr("Libraries of manufacturers with their 3D models are too large to come with the program. "
                                "A pack is fetched from the net into the folder of your libraries."),
                             this);
    about->setWordWrap(true);
    layout->addWidget(about);
    m_list = new QTreeWidget(this);
    m_list->setObjectName(QStringLiteral("packs"));
    m_list->setRootIsDecorated(false);
    m_list->setHeaderLabels({tr("Pack"), tr("Version"), tr("Size"), tr("Installed"), tr("Licence")});
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout->addWidget(m_list, 1);
    m_message = new QLabel(this);
    m_message->setObjectName(QStringLiteral("message"));
    m_message->setWordWrap(true);
    layout->addWidget(m_message);
    m_progress = new QProgressBar(this);
    m_progress->setVisible(false);
    layout->addWidget(m_progress);
    auto* buttons = new QHBoxLayout;
    m_install = new QPushButton(tr("Install or Update"), this);
    m_remove = new QPushButton(tr("Remove"), this);
    auto* close = new QPushButton(tr("Close"), this);
    buttons->addWidget(m_install);
    buttons->addWidget(m_remove);
    buttons->addStretch(1);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    connect(m_install, &QPushButton::clicked, this, [this] { install(chosen()); });
    connect(m_remove, &QPushButton::clicked, this, [this] { removePack(chosen()); });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_list, &QTreeWidget::currentItemChanged, this, [this] { fill(); });
    fetchIndex();
}

LibraryPacksDialog::~LibraryPacksDialog() {
    // Closed in the middle of fetching: what came so far is thrown away, the installed pack stays as it was.
    if (m_installing >= 0) {
        if (m_reply) {
            m_reply->disconnect(this);
            m_reply->abort();
        }
        QDir(m_folder + QLatin1Char('/') + m_packs[m_installing].id + QStringLiteral(".part")).removeRecursively();
    }
}

QString LibraryPacksDialog::message() const {
    return m_message->text();
}

int LibraryPacksDialog::chosen() const {
    return m_list->currentItem() ? m_list->indexOfTopLevelItem(m_list->currentItem()) : -1;
}

void LibraryPacksDialog::say(const QString& text) {
    m_message->setText(text);
}

void LibraryPacksDialog::fetchIndex(std::size_t which) {
    say(tr("Reading the list of packs..."));
    const std::vector<QUrl> addresses = packs::indexAddresses();
    QNetworkRequest request(addresses[which]);
    request.setTransferTimeout(20000);
    m_reply = m_net->get(request);
    connect(m_reply, &QNetworkReply::finished, this, [this, which, last = which + 1 >= addresses.size()] {
        QNetworkReply* reply = m_reply;
        m_reply = nullptr;
        reply->deleteLater();
        QString problem;
        if (reply->error() != QNetworkReply::NoError) {
            m_trouble = tr("The list of packs cannot be read: %1").arg(reply->errorString());
        } else {
            // A pack of a later list does not take the place of one of the same name.
            for (packs::Pack& pack : packs::parseIndex(reply->readAll(), &problem)) {
                if (std::none_of(m_packs.begin(), m_packs.end(), [&](const packs::Pack& other) { return other.id == pack.id; })) m_packs.push_back(std::move(pack));
            }
            if (!problem.isEmpty()) m_trouble = tr("The list holds no packs.") + QLatin1Char(' ') + problem;
        }
        if (!last) {
            fetchIndex(which + 1);
            return;
        }
        QString text = !m_packs.empty() ? tr("Packs on offer: %1").arg(m_packs.size()) : m_trouble.isEmpty() ? tr("The list holds no packs.") : m_trouble;
        if (!m_packs.empty() && !m_trouble.isEmpty()) text += QStringLiteral(". ") + m_trouble;
        say(text);
        m_list->clear();
        for (const packs::Pack& pack : m_packs) {
            auto* item = new QTreeWidgetItem(m_list);
            item->setText(0, pack.title);
            item->setToolTip(0, pack.description);
            item->setText(1, pack.version);
            item->setText(2, QLocale().formattedDataSize(pack.size()));
            item->setText(4, pack.licence);
        }
        if (!m_packs.empty()) m_list->setCurrentItem(m_list->topLevelItem(0));
        fill();
    });
}

// The column of installed versions and what the buttons may do.
void LibraryPacksDialog::fill() {
    for (int row = 0; row < m_list->topLevelItemCount() && row < packCount(); ++row) {
        const QString have = packs::installedVersion(m_folder, m_packs[row].id);
        m_list->topLevelItem(row)->setText(3, have.isEmpty() ? tr("no") : have);
    }
    const int index = chosen();
    const bool free = !busy() && m_installing < 0 && index >= 0;
    m_install->setEnabled(free);
    m_remove->setEnabled(free && !packs::installedVersion(m_folder, m_packs[index].id).isEmpty());
}

void LibraryPacksDialog::install(int index) {
    if (index < 0 || index >= packCount() || busy() || m_installing >= 0) return;
    m_installing = index;
    m_file = 0;
    m_tries = 0;
    m_done = 0;
    // The files gather in a folder beside the pack's own and take its place only when all of them are right.
    const QString coming = m_folder + QLatin1Char('/') + m_packs[index].id + QStringLiteral(".part");
    QDir(coming).removeRecursively();
    if (!QDir().mkpath(coming)) {
        finishInstall(false, tr("The folder %1 cannot be made.").arg(QDir::toNativeSeparators(coming)));
        return;
    }
    m_progress->setRange(0, 1000);
    m_progress->setValue(0);
    m_progress->setVisible(true);
    fill();
    fetchNextFile();
}

void LibraryPacksDialog::fetchNextFile() {
    const packs::Pack& pack = m_packs[m_installing];
    const QString coming = m_folder + QLatin1Char('/') + pack.id + QStringLiteral(".part");
    if (m_file >= pack.files.size()) {
        const QString place = m_folder + QLatin1Char('/') + pack.id;
        QDir(place).removeRecursively();
        if (!QDir().rename(coming, place) || !packs::writeInstalled(m_folder, pack)) {
            finishInstall(false, tr("The pack cannot be written into %1.").arg(QDir::toNativeSeparators(place)));
            return;
        }
        finishInstall(true, tr("%1 %2 is installed.").arg(pack.title, pack.version));
        return;
    }
    const packs::File file = pack.files[m_file];
    say(tr("Fetching %1 (%2 of %3)...").arg(file.name).arg(m_file + 1).arg(pack.files.size()));
    // A file of a pack may have hundreds of megabytes: it goes to the disk as it comes and is summed on the way.
    auto* out = new QFile(coming + QLatin1Char('/') + file.name);
    if (!out->open(QIODevice::WriteOnly)) {
        delete out;
        finishInstall(false, tr("%1 cannot be written.").arg(file.name));
        return;
    }
    auto* sum = new QCryptographicHash(QCryptographicHash::Sha256);
    QNetworkRequest request(file.url);
    m_reply = m_net->get(request);
    out->setParent(m_reply);
    const qint64 whole = std::max<qint64>(1, pack.size());
    connect(m_reply, &QNetworkReply::readyRead, this, [this, out, sum] {
        const QByteArray bytes = m_reply->readAll();
        sum->addData(bytes);
        out->write(bytes);
        m_progress->setValue(static_cast<int>(1000 * (m_done + out->pos()) / std::max<qint64>(1, m_packs[m_installing].size())));
    });
    connect(m_reply, &QObject::destroyed, this, [sum] { delete sum; });
    connect(m_reply, &QNetworkReply::finished, this, [this, file, out, sum, whole] {
        Q_UNUSED(whole);
        QNetworkReply* reply = m_reply;
        m_reply = nullptr;
        reply->deleteLater();
        const QByteArray rest = reply->readAll();
        sum->addData(rest);
        const bool written = out->write(rest) == rest.size() && out->flush();
        const qint64 size = out->pos();
        out->close();
        if (reply->error() != QNetworkReply::NoError) {
            // A server closes a connection that has carried many files, and a line drops now and then:
            // the file is asked for again, a few times, before the whole pack is given up.
            if (reply->error() != QNetworkReply::OperationCanceledError && m_tries < 3 && m_installing >= 0) {
                ++m_tries;
                QTimer::singleShot(400 * m_tries, this, [this] {
                    if (m_installing >= 0 && !m_reply) fetchNextFile();
                });
                return;
            }
            finishInstall(false, tr("%1 cannot be fetched: %2").arg(file.name, reply->errorString()));
            return;
        }
        m_tries = 0;
        if (size != file.size || QString::fromLatin1(sum->result().toHex()) != file.sha256) {
            finishInstall(false, tr("%1 is not the file the list promises; nothing was installed.").arg(file.name));
            return;
        }
        if (!written) {
            finishInstall(false, tr("%1 cannot be written.").arg(file.name));
            return;
        }
        m_done += file.size;
        ++m_file;
        fetchNextFile();
    });
}

void LibraryPacksDialog::finishInstall(bool ok, const QString& text) {
    if (m_installing >= 0 && !ok) {
        QDir(m_folder + QLatin1Char('/') + m_packs[m_installing].id + QStringLiteral(".part")).removeRecursively();
    }
    m_changed = m_changed || ok;
    m_installing = -1;
    m_progress->setVisible(false);
    say(text);
    fill();
}

void LibraryPacksDialog::removePack(int index) {
    if (index < 0 || index >= packCount() || busy() || m_installing >= 0) return;
    const packs::Pack& pack = m_packs[index];
    if (packs::remove(m_folder, pack.id)) {
        m_changed = true;
        say(tr("%1 is removed.").arg(pack.title));
    } else {
        say(tr("%1 cannot be removed.").arg(pack.title));
    }
    fill();
}
