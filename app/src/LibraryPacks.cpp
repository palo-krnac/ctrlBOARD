#include "LibraryPacks.h"

#include "ctrleda/io/ModelFile.h"

#include <algorithm>

#include <QCheckBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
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
#include <QSet>
#include <QSettings>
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
    std::vector<QUrl> addresses = {QUrl(QStringLiteral("https://raw.githubusercontent.com/ctrlEDA/ctrlEDA_library/main/index.json"))};
    for (const QString& source : ownSources()) addresses.push_back(source.contains(QStringLiteral("://")) ? QUrl(source) : QUrl::fromLocalFile(source));
    return addresses;
}

QStringList ownSources() {
    return QSettings().value(QStringLiteral("libraries/sources")).toStringList();
}

void setOwnSources(const QStringList& sources) {
    QSettings().setValue(QStringLiteral("libraries/sources"), sources);
}

std::vector<Pack> readFolder(const QString& folder) {
    QFile list(folder + QStringLiteral("/index.json"));
    if (list.open(QIODevice::ReadOnly)) return parseIndex(list.readAll(), nullptr, QUrl::fromLocalFile(list.fileName()));
    std::vector<Pack> found;
    const QDir place(QDir(folder + QStringLiteral("/packs")).exists() ? folder + QStringLiteral("/packs") : folder);
    for (const QFileInfo& inside : place.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        Pack pack;
        pack.id = pack.title = inside.fileName();
        if (!plainName(pack.id) || pack.id.contains(QLatin1Char(' '))) continue;
        QDateTime newest;
        bool libraries = false;
        for (const QFileInfo& file : QDir(inside.filePath()).entryInfoList(QDir::Files, QDir::Name)) {
            if (!plainName(file.fileName()) || !allowedKind(file.fileName()) || file.size() <= 0) continue;
            QFile bytes(file.filePath());
            QCryptographicHash sum(QCryptographicHash::Sha256);
            if (!bytes.open(QIODevice::ReadOnly) || !sum.addData(&bytes)) continue;
            pack.files.push_back({file.fileName(), QUrl::fromLocalFile(file.filePath()), file.size(), QString::fromLatin1(sum.result().toHex())});
            newest = std::max(newest, file.lastModified());
            libraries = libraries || file.fileName().endsWith(QStringLiteral(".ctrllib"), Qt::CaseInsensitive);
        }
        pack.version = newest.toString(QStringLiteral("yyyy.MM.dd HH:mm"));
        if (libraries) found.push_back(std::move(pack));
    }
    return found;
}

std::vector<Part> parseParts(const QByteArray& json) {
    std::vector<Part> parts;
    const QJsonObject packs = QJsonDocument::fromJson(json).object().value(QStringLiteral("packs")).toObject();
    for (auto pack = packs.begin(); pack != packs.end(); ++pack) {
        for (const QJsonValue& row : pack.value().toArray()) {
            const QJsonArray one = row.toArray();
            if (one.size() >= 3 && !one[0].toString().isEmpty()) parts.push_back({one[0].toString(), one[1].toString(), one[2].toString(), pack.key()});
        }
    }
    return parts;
}

std::vector<Part> partsOf(const Pack& pack) {
    std::vector<Part> parts;
    for (const File& file : pack.files) {
        QFile library(file.url.toLocalFile());
        if (!file.name.endsWith(QStringLiteral(".ctrllib"), Qt::CaseInsensitive) || !library.open(QIODevice::ReadOnly)) continue;
        const QJsonObject root = QJsonDocument::fromJson(library.readAll()).object();
        QSet<QString> drawn;
        const auto take = [&](const QJsonObject& one, const QString& footprint) {
            const QJsonObject fields = one.value(QStringLiteral("fields")).toObject();
            QStringList words;
            for (const QString& word : {one.value(QStringLiteral("value")).toString(), fields.value(QStringLiteral("mpn")).toString(),
                                        fields.value(QStringLiteral("manufacturer")).toString(), fields.value(QStringLiteral("description")).toString()}) {
                if (!word.isEmpty() && !words.contains(word)) words << word;
            }
            parts.push_back({one.value(QStringLiteral("name")).toString(), footprint, words.join(QStringLiteral(", ")), pack.id});
        };
        for (const QJsonValue& symbol : root.value(QStringLiteral("symbols")).toArray()) {
            const QString footprint = symbol.toObject().value(QStringLiteral("footprint")).toString();
            drawn.insert(footprint);
            take(symbol.toObject(), footprint);
        }
        for (const QJsonValue& footprint : root.value(QStringLiteral("footprints")).toArray()) {
            if (!drawn.contains(footprint.toObject().value(QStringLiteral("name")).toString())) take(footprint.toObject(), {});
        }
    }
    return parts;
}

namespace {

// As values are typed: "100nF" finds "100 nF", "4.7uH" finds "4.7 µH".
QString plainText(const QString& text) {
    const QString low = text.toLower();
    QString plain;
    plain.reserve(low.size());
    for (qsizetype i = 0; i < low.size(); ++i) {
        const QChar sign = low[i];
        const bool between = sign == QLatin1Char(' ') && i > 0 && i + 1 < low.size() && low[i - 1].isDigit() && low[i + 1].isLetter();
        if (!between) plain += sign == QChar(0x00b5) || sign == QChar(0x03bc) ? QLatin1Char('u') : sign;
    }
    return plain;
}

}  // namespace

std::vector<Part> search(const std::vector<Part>& parts, const QString& typed, std::size_t limit) {
    const QStringList words = plainText(typed).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.isEmpty()) return {};
    const QString whole = words.join(QLatin1Char(' '));
    std::vector<std::pair<int, const Part*>> found;
    for (const Part& part : parts) {
        const QString name = part.name.toLower();
        const QString hay = plainText(name + QLatin1Char(' ') + part.footprint + QLatin1Char(' ') + part.text);
        if (!std::all_of(words.begin(), words.end(), [&](const QString& word) { return hay.contains(word); })) continue;
        found.emplace_back(name == whole ? 0 : name.startsWith(whole) ? 1 : name.contains(whole) ? 2 : 3, &part);
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    if (found.size() > limit) found.resize(limit);
    std::vector<Part> result;
    for (const auto& [rank, part] : found) result.push_back(*part);
    return result;
}

std::vector<Pack> parseIndex(const QByteArray& json, QString* problem, const QUrl& from) {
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
            if (file.url.isRelative() && !from.isEmpty()) file.url = from.resolved(file.url);
            if (from.isLocalFile() && plainName(pack.id) && plainName(file.name)) {
                // A copy of a repository of packs: its list has the addresses on the net, its files lie beside it.
                const QString beside = QFileInfo(from.toLocalFile()).absolutePath() + QStringLiteral("/packs/") + pack.id + QLatin1Char('/') + file.name;
                if (QFile::exists(beside)) file.url = QUrl::fromLocalFile(beside);
            }
            file.size = static_cast<qint64>(one.value(QStringLiteral("size")).toDouble());
            file.sha256 = one.value(QStringLiteral("sha256")).toString().toLower();
            // A list on the disk may also name a server on this computer (tried out before it is published).
            const bool fetched = file.url.scheme() == QLatin1String("https") || file.url.isLocalFile() ||
                                 (from.isLocalFile() && file.url.scheme() == QLatin1String("http") && file.url.host() == QLatin1String("127.0.0.1"));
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

bool hasUpdate(const QString& librariesFolder, const Pack& pack) {
    const QString have = installedVersion(librariesFolder, pack.id);
    return !have.isEmpty() && have != pack.version;
}

bool modelsWhenNeeded() {
    return QSettings().value(QStringLiteral("libraries/modelsWhenNeeded"), true).toBool();
}

void setModelsWhenNeeded(bool on) {
    QSettings().setValue(QStringLiteral("libraries/modelsWhenNeeded"), on);
}

bool lacksModels(const QString& librariesFolder, const QString& id) {
    return plainName(id) && !QDir(librariesFolder + QLatin1Char('/') + id).entryList({QStringLiteral("*.ctrlfar")}, QDir::Files).isEmpty();
}

bool comesWithProgram(const QString& id) {
    return plainName(id) && QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/libraries/ctrlLIBRARY/packs/") + id).exists();
}

bool anyInstalled(const QString& librariesFolder) {
    for (const QString& id : QDir(librariesFolder).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!installedVersion(librariesFolder, id).isEmpty()) return true;
    }
    return false;
}

bool lookForUpdates() {
    return QSettings().value(QStringLiteral("libraries/lookForUpdates"), true).toBool();
}

void setLookForUpdates(bool on) {
    QSettings().setValue(QStringLiteral("libraries/lookForUpdates"), on);
}

}  // namespace packs

PackLists::PackLists(QObject* parent) : QObject(parent), m_net(new QNetworkAccessManager(this)) {
    QNetworkProxyFactory::setUseSystemConfiguration(true);  // offices reach the net through a proxy
}

void PackLists::read(bool partsToo) {
    if (m_reply) return;
    m_addresses = packs::indexAddresses();
    m_at = 0;
    m_partsToo = partsToo;
    m_packs.clear();
    m_parts.clear();
    m_trouble.clear();
    next();
}

// A pack of a later list does not take the place of one of the same name.
void PackLists::take(std::vector<packs::Pack>&& found) {
    for (packs::Pack& pack : found) {
        if (std::none_of(m_packs.begin(), m_packs.end(), [&](const packs::Pack& other) { return other.id == pack.id; })) m_packs.push_back(std::move(pack));
    }
}

void PackLists::next() {
    while (m_at < m_addresses.size() && m_addresses[m_at].isLocalFile() && QFileInfo(m_addresses[m_at].toLocalFile()).isDir()) {
        std::vector<packs::Pack> found = packs::readFolder(m_addresses[m_at].toLocalFile());
        if (found.empty()) m_trouble = tr("No packs in the folder %1.").arg(QDir::toNativeSeparators(m_addresses[m_at].toLocalFile()));
        take(std::move(found));
        ++m_at;
    }
    if (m_at >= m_addresses.size()) {
        m_at = 0;
        emit ready();
        if (m_partsToo) nextParts();
        return;
    }
    QNetworkRequest request(m_addresses[m_at]);
    request.setTransferTimeout(20000);
    m_reply = m_net->get(request);
    connect(m_reply, &QNetworkReply::finished, this, [this] {
        QNetworkReply* reply = m_reply;
        m_reply = nullptr;
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            m_trouble = tr("The list of packs cannot be read: %1").arg(reply->errorString());
        } else {
            QString problem;
            take(packs::parseIndex(reply->readAll(), &problem, m_addresses[m_at]));
            if (!problem.isEmpty()) m_trouble = tr("The list holds no packs.") + QLatin1Char(' ') + problem;
        }
        ++m_at;
        next();
    });
}

// What the packs hold stands in parts.json beside each list. Without it a pack is only not found by its parts.
void PackLists::nextParts() {
    while (m_at < m_addresses.size() && m_addresses[m_at].isLocalFile() && QFileInfo(m_addresses[m_at].toLocalFile()).isDir()) {
        const QString folder = m_addresses[m_at].toLocalFile();
        QFile list(folder + QStringLiteral("/parts.json"));
        std::vector<packs::Part> found;
        if (list.open(QIODevice::ReadOnly)) {
            found = packs::parseParts(list.readAll());
        } else {
            for (const packs::Pack& pack : m_packs) {
                if (!pack.files.empty() && pack.files[0].url.toLocalFile().startsWith(folder + QLatin1Char('/'))) {
                    for (packs::Part& part : packs::partsOf(pack)) found.push_back(std::move(part));
                }
            }
        }
        m_parts.insert(m_parts.end(), found.begin(), found.end());
        ++m_at;
    }
    if (m_at >= m_addresses.size()) {
        emit partsReady();
        return;
    }
    QNetworkRequest request(m_addresses[m_at].resolved(QUrl(QStringLiteral("parts.json"))));
    request.setTransferTimeout(30000);
    QNetworkReply* reply = m_net->get(request);   // beside everything else: a pack can be installed meanwhile
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply->error() == QNetworkReply::NoError) {
            const std::vector<packs::Part> found = packs::parseParts(reply->readAll());
            m_parts.insert(m_parts.end(), found.begin(), found.end());
        }
        ++m_at;
        nextParts();
    });
}

LibraryPacksDialog::LibraryPacksDialog(const QString& librariesFolder, QWidget* parent, const QString& wanted)
    : QDialog(parent), m_folder(librariesFolder), m_lists(new PackLists(this)) {
    setWindowTitle(tr("Library Packs"));
    resize(860, wanted.isEmpty() ? 480 : 640);
    auto* layout = new QVBoxLayout(this);
    auto* about = new QLabel(tr("Libraries of manufacturers with their 3D models are too large to come with the program. "
                                "A pack is fetched from the net into the folder of your libraries."),
                             this);
    about->setWordWrap(true);
    layout->addWidget(about);
    m_search = new QLineEdit(wanted, this);
    m_search->setObjectName(QStringLiteral("packSearch"));
    m_search->setPlaceholderText(tr("Search for a part in all packs: name, value, order number, description"));
    m_search->setClearButtonEnabled(true);
    layout->addWidget(m_search);
    m_found = new QTreeWidget(this);
    m_found->setObjectName(QStringLiteral("packParts"));
    m_found->setRootIsDecorated(false);
    m_found->setUniformRowHeights(true);
    m_found->setHeaderLabels({tr("Part"), tr("Description"), tr("Pack")});
    m_found->setColumnWidth(0, 220);
    m_found->header()->setStretchLastSection(false);
    m_found->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_found->setVisible(false);
    layout->addWidget(m_found, 2);
    m_list = new QTreeWidget(this);
    m_list->setObjectName(QStringLiteral("packs"));
    m_list->setRootIsDecorated(false);
    m_list->setHeaderLabels({tr("Pack"), tr("Version"), tr("Size"), tr("Installed"), tr("Licence")});
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_list->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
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
    m_updateAll = new QPushButton(tr("Update All"), this);
    m_updateAll->setObjectName(QStringLiteral("updateAll"));
    buttons->addWidget(m_updateAll);
    auto* sources = new QPushButton(tr("Sources..."), this);
    sources->setObjectName(QStringLiteral("sources"));
    sources->setToolTip(tr("Where packs come from: more lists on the net and folders on the disk"));
    buttons->addWidget(sources);
    buttons->addStretch(1);
    buttons->addWidget(close);
    auto* look = new QCheckBox(tr("Look for new versions of the installed packs once a day"), this);
    look->setObjectName(QStringLiteral("lookForUpdates"));
    look->setChecked(packs::lookForUpdates());
    auto* later = new QCheckBox(tr("Fetch 3D models only when a part needs them"), this);
    later->setObjectName(QStringLiteral("modelsWhenNeeded"));
    later->setToolTip(tr("A pack is installed without its 3D models, which are most of it. To have them all, turn this off and install the pack again."));
    later->setChecked(packs::modelsWhenNeeded());
    layout->addWidget(later);
    connect(later, &QCheckBox::toggled, this, [this](bool on) {
        packs::setModelsWhenNeeded(on);
        if (m_installing < 0) showPacks();
    });
    layout->addWidget(look);
    layout->addLayout(buttons);
    connect(look, &QCheckBox::toggled, this, [](bool on) { packs::setLookForUpdates(on); });
    connect(sources, &QPushButton::clicked, this, [this] { editSources(); });
    connect(m_updateAll, &QPushButton::clicked, this, [this] { updateAll(); });
    connect(m_search, &QLineEdit::textChanged, this, [this] { showFound(); });
    connect(m_found, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        if (!item) return;
        for (int row = 0; row < packCount(); ++row) {
            if (m_packs[row].id == item->data(2, Qt::UserRole).toString()) m_list->setCurrentItem(m_list->topLevelItem(row));
        }
    });
    connect(m_lists, &PackLists::ready, this, [this] { showPacks(); });
    connect(m_lists, &PackLists::partsReady, this, [this] { showFound(); });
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

void LibraryPacksDialog::fetchIndex() {
    say(tr("Reading the list of packs..."));
    m_lists->read(true);
}

namespace {

bool isModels(const packs::File& file) { return file.name.endsWith(QStringLiteral(".ctrlmodels"), Qt::CaseInsensitive); }

}  // namespace

void LibraryPacksDialog::showPacks() {
    m_packs = m_lists->packs();
    const QString trouble = m_lists->trouble();
    QString text = !m_packs.empty() ? tr("Packs on offer: %1").arg(m_packs.size()) : trouble.isEmpty() ? tr("The list holds no packs.") : trouble;
    if (!m_packs.empty() && !trouble.isEmpty()) text += QStringLiteral(". ") + trouble;
    say(text);
    m_list->clear();
    for (const packs::Pack& pack : m_packs) {
        auto* item = new QTreeWidgetItem(m_list);
        item->setText(0, pack.title);
        item->setToolTip(0, pack.description);
        item->setText(1, pack.version);
        qint64 models = 0;
        for (const packs::File& file : pack.files) models += isModels(file) && !file.url.isLocalFile() ? file.size : 0;
        // Without the models a pack is a tenth of itself.
        item->setText(2, packs::modelsWhenNeeded() && models > 0 ? tr("%1 (3D: %2)").arg(QLocale().formattedDataSize(pack.size() - models), QLocale().formattedDataSize(models))
                                                                  : QLocale().formattedDataSize(pack.size()));
        item->setText(4, pack.licence);
    }
    if (!m_packs.empty()) m_list->setCurrentItem(m_list->topLevelItem(0));
    fill();
    showFound();
}

void LibraryPacksDialog::showFound() {
    const QString typed = m_search->text().trimmed();
    m_found->setVisible(!typed.isEmpty());
    m_found->clear();
    if (typed.isEmpty()) return;
    constexpr std::size_t most = 500;
    const std::vector<packs::Part> found = packs::search(m_lists->parts(), typed, most);
    QList<QTreeWidgetItem*> rows;
    for (const packs::Part& part : found) {
        const auto pack = std::find_if(m_packs.begin(), m_packs.end(), [&](const packs::Pack& one) { return one.id == part.pack; });
        if (pack == m_packs.end()) continue;
        auto* item = new QTreeWidgetItem;
        item->setText(0, part.name);
        item->setText(1, part.text);
        item->setToolTip(1, part.footprint);
        const bool have = !packs::installedVersion(m_folder, pack->id).isEmpty() || packs::comesWithProgram(pack->id);
        item->setText(2, have ? tr("%1 (installed)").arg(pack->title) : pack->title);
        item->setData(2, Qt::UserRole, pack->id);
        rows << item;
    }
    m_found->addTopLevelItems(rows);
    m_found->resizeColumnToContents(2);
    if (!rows.isEmpty()) m_found->setCurrentItem(rows.first());
    if (busy() || m_installing >= 0) return;
    say(rows.isEmpty() ? tr("No pack holds this part.") : found.size() >= most ? tr("The first %1 parts are shown. Type more to narrow it down.").arg(most)
                                                                             : tr("Parts found: %1").arg(rows.size()));
}

void LibraryPacksDialog::editSources() {
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("packSources"));
    dialog.setWindowTitle(tr("Sources of Packs"));
    dialog.resize(620, 320);
    auto* layout = new QVBoxLayout(&dialog);
    auto* about = new QLabel(tr("The packs of ctrlEDA are always on offer. Add the address of another list (index.json), or a folder on "
                                "the disk: a copy of a repository of packs, or folders with libraries (.ctrllib)."), &dialog);
    about->setWordWrap(true);
    layout->addWidget(about);
    auto* list = new QListWidget(&dialog);
    list->setObjectName(QStringLiteral("sourceList"));
    list->addItems(packs::ownSources());
    layout->addWidget(list, 1);
    auto* row = new QHBoxLayout;
    auto* address = new QPushButton(tr("Add Address..."), &dialog);
    auto* folder = new QPushButton(tr("Add Folder..."), &dialog);
    auto* drop = new QPushButton(tr("Remove"), &dialog);
    drop->setObjectName(QStringLiteral("dropSource"));
    for (QPushButton* button : {address, folder, drop}) row->addWidget(button);
    row->addStretch(1);
    layout->addLayout(row);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    const auto add = [list](const QString& source) {
        if (!source.isEmpty() && list->findItems(source, Qt::MatchExactly).isEmpty()) list->addItem(source);
    };
    connect(address, &QPushButton::clicked, &dialog, [&] {
        const QString given = QInputDialog::getText(&dialog, tr("Sources of Packs"), tr("Address of the list (https://.../index.json)")).trimmed();
        if (given.isEmpty()) return;
        if (!QUrl(given).isValid() || QUrl(given).scheme() != QLatin1String("https")) {
            QMessageBox::warning(&dialog, tr("Sources of Packs"), tr("The address must begin with https://"));
            return;
        }
        add(given);
    });
    connect(folder, &QPushButton::clicked, &dialog, [&] { add(QFileDialog::getExistingDirectory(&dialog, tr("Folder with Packs"))); });
    connect(drop, &QPushButton::clicked, &dialog, [list] { delete list->currentItem(); });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    QStringList sources;
    for (int i = 0; i < list->count(); ++i) sources << list->item(i)->text();
    packs::setOwnSources(sources);
    if (!busy() && m_installing < 0) fetchIndex();
}

void LibraryPacksDialog::updateAll() {
    if (busy() || m_installing >= 0) return;
    m_waiting.clear();
    for (const packs::Pack& pack : m_packs) {
        if (packs::hasUpdate(m_folder, pack)) m_waiting.push_back(pack.id);
    }
    finishInstall(true, {});
}

// The column of installed versions and what the buttons may do.
void LibraryPacksDialog::fill() {
    bool updates = false;
    for (int row = 0; row < m_list->topLevelItemCount() && row < packCount(); ++row) {
        const QString have = packs::installedVersion(m_folder, m_packs[row].id);
        const bool update = packs::hasUpdate(m_folder, m_packs[row]);
        updates = updates || update;
        m_list->topLevelItem(row)->setText(3, have.isEmpty() ? (packs::comesWithProgram(m_packs[row].id) ? tr("with the program") : tr("no")) : update ? tr("%1, new version").arg(have) : have);
        QFont font = m_list->font();
        font.setBold(update);
        m_list->topLevelItem(row)->setFont(3, font);
    }
    m_updateAll->setEnabled(updates && !busy() && m_installing < 0);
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
    m_farRefused = false;
    m_far = packs::modelsWhenNeeded();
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
    if (m_far && !m_farRefused && isModels(file) && !file.url.isLocalFile()) {
        fetchModelList(128 * 1024);
        return;
    }
    // A file of a pack may have hundreds of megabytes: it goes to the disk as it comes and is summed on the way.
    auto* out = new QFile(coming + QLatin1Char('/') + file.name);
    if (!out->open(QIODevice::WriteOnly)) {
        delete out;
        finishInstall(false, tr("%1 cannot be written.").arg(file.name));
        return;
    }
    auto* sum = new QCryptographicHash(QCryptographicHash::Sha256);
    QNetworkRequest request(file.url);
    m_reply = m_lists->net()->get(request);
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

// Of a model file on the net only the list at its beginning; the models come when they are needed.
void LibraryPacksDialog::fetchModelList(qint64 bytes) {
    const packs::File file = m_packs[m_installing].files[m_file];
    QNetworkRequest request(file.url);
    request.setTransferTimeout(60000);
    request.setRawHeader("Range", "bytes=0-" + QByteArray::number(std::min(bytes, file.size) - 1));
    request.setRawHeader("Accept-Encoding", "identity");
    m_reply = m_lists->net()->get(request);
    connect(m_reply, &QNetworkReply::metaDataChanged, this, [reply = m_reply] {
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200) reply->abort();
    });
    connect(m_reply, &QNetworkReply::finished, this, [this, file, bytes] {
        QNetworkReply* reply = m_reply;
        m_reply = nullptr;
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 200) {   // no parts of files there: the whole one, as before
            m_farRefused = true;
            fetchNextFile();
            return;
        }
        if (reply->error() != QNetworkReply::NoError || status != 206) {
            // As with a whole file: a dropped connection is tried again.
            if (reply->error() != QNetworkReply::NoError && reply->error() != QNetworkReply::OperationCanceledError && m_tries < 3 && m_installing >= 0) {
                ++m_tries;
                QTimer::singleShot(400 * m_tries, this, [this, bytes] {
                    if (m_installing >= 0 && !m_reply) fetchModelList(bytes);
                });
                return;
            }
            finishInstall(false, tr("%1 cannot be fetched: %2").arg(file.name, reply->errorString()));
            return;
        }
        if (!reply->rawHeader("Content-Range").endsWith('/' + QByteArray::number(file.size))) {
            finishInstall(false, tr("%1 is not the file the list promises; nothing was installed.").arg(file.name));
            return;
        }
        const std::string beginning = reply->readAll().toStdString();
        try {
            if (ctrleda::io::modelListSize(beginning) == 0) {
                if (bytes >= file.size) throw std::runtime_error("cut short");
                fetchModelList(bytes * 8);
                return;
            }
            const QString note = m_folder + QLatin1Char('/') + m_packs[m_installing].id + QStringLiteral(".part/") + file.name.chopped(11) + QStringLiteral(".ctrlfar");
            ctrleda::io::writeFarModelFile(note.toStdString(), file.url.toString(QUrl::FullyEncoded).toStdString(), reply->rawHeader("ETag").toStdString(),
                                           static_cast<std::uint64_t>(file.size), beginning);
            // The same file as in the version that is here: the models fetched already stay.
            const auto read = [](const QString& path) {
                QFile told(path);
                return told.open(QIODevice::ReadOnly) ? told.readAll() : QByteArray();
            };
            const QString old = m_folder + QLatin1Char('/') + m_packs[m_installing].id + QLatin1Char('/') + QFileInfo(note).fileName();
            if (!reply->rawHeader("ETag").isEmpty() && read(old) == read(note) && read(old + QStringLiteral(".d/list")) == read(note + QStringLiteral(".d/list"))) {
                const QDir had(old + QStringLiteral(".d"));
                for (const QString& model : had.entryList(QDir::Files)) QFile::copy(had.filePath(model), note + QStringLiteral(".d/") + model);
            }
        } catch (const std::exception&) {
            finishInstall(false, tr("%1 is not the file the list promises; nothing was installed.").arg(file.name));
            return;
        }
        m_tries = 0;
        m_done += file.size;
        ++m_file;
        m_progress->setValue(static_cast<int>(1000 * m_done / std::max<qint64>(1, m_packs[m_installing].size())));
        fetchNextFile();
    });
}

void LibraryPacksDialog::finishInstall(bool ok, const QString& text) {
    if (m_installing >= 0) {
        if (!ok) QDir(m_folder + QLatin1Char('/') + m_packs[m_installing].id + QStringLiteral(".part")).removeRecursively();
        m_changed = m_changed || ok;
    }
    m_installing = -1;
    m_progress->setVisible(false);
    if (!ok) m_waiting.clear();   // what stopped one pack would stop the next
    if (!text.isEmpty()) {
        showFound();
        say(text);
    }
    fill();
    if (m_waiting.empty()) return;
    const QString id = m_waiting.front();
    m_waiting.erase(m_waiting.begin());
    for (int row = 0; row < packCount(); ++row) {
        if (m_packs[row].id == id) install(row);
    }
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
