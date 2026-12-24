#include "Translator.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>

QStringList TableTranslator::available() {
    QStringList codes = {QStringLiteral("en")};
    const QStringList files = QDir(QStringLiteral(":/i18n")).entryList({QStringLiteral("*.json")});
    for (const QString& file : files) {
        codes << file.left(file.size() - 5);
    }
    codes.sort();
    return codes;
}

QString TableTranslator::nativeName(const QString& code) {
    const QLocale locale(code);
    QString name = locale.nativeLanguageName();
    if (name.isEmpty()) {
        return code;
    }
    name[0] = name[0].toUpper();
    return name;
}

QString TableTranslator::resolve(const QString& setting) {
    const QStringList codes = available();
    if (setting != QLatin1String("auto") && codes.contains(setting)) {
        return setting;
    }
    const QString system = QLocale::system().name().left(2).toLower();
    return codes.contains(system) ? system : QStringLiteral("en");
}

QHash<QString, QString> TableTranslator::read(const QString& code) {
    QHash<QString, QString> table;
    QFile file(QStringLiteral(":/i18n/%1.json").arg(code));
    if (!file.open(QIODevice::ReadOnly)) {
        return table;
    }
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = object.begin(); it != object.end(); ++it) {
        const QString text = it.value().toString();
        if (!text.isEmpty()) {
            table.insert(it.key(), text);
        }
    }
    return table;
}

bool TableTranslator::loadLanguage(const QString& code) {
    m_table.clear();
    if (code == QLatin1String("en")) {
        return false;
    }
    m_table = read(code);
    return !m_table.isEmpty();
}

QString TableTranslator::translate(const char*, const char* sourceText, const char*, int) const {
    const QString source = QString::fromUtf8(sourceText);
    const auto found = m_table.constFind(source);
    return found != m_table.constEnd() ? *found : QString();
}

// Words of Qt itself - the buttons of its dialogs, the menu of a text field - looked up here where Qt's own
// translation is not installed. Listed so that the tables are checked for them.
[[maybe_unused]] static const char* const kWordsOfQt[] = {
    QT_TRANSLATE_NOOP("QPlatformTheme", "OK"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Cancel"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "&Yes"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "&No"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Yes to &All"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "N&o to All"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Close"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Apply"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Discard"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Don't Save"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Reset"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Restore Defaults"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Help"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Abort"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Retry"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Ignore"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Save All"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Open"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "&Undo"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "&Redo"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Cu&t"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "&Copy"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "&Paste"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Select All"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "&Step up"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Step &down"),
    QT_TRANSLATE_NOOP("QPlatformTheme", "Copy &Link Location"),
};
