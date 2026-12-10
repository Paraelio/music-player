#include "BrowserCatalog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QStandardPaths>

namespace {
struct KnownBrowser {
    const char *id;
    const char *name;
    const char *programs;
    const char *flatpakIds;
};

// Keep this table in sync with the identifiers accepted by paraelio-backend.
const KnownBrowser KnownBrowsers[] = {
    {"firefox", "Firefox", "firefox", "org.mozilla.firefox"},
    {"librewolf", "LibreWolf", "librewolf", "io.gitlab.librewolf-community"},
    {"chrome", "Google Chrome", "google-chrome google-chrome-stable", "com.google.Chrome"},
    {"chromium", "Chromium", "chromium chromium-browser", "org.chromium.Chromium"},
    {"brave", "Brave", "brave brave-browser", "com.brave.Browser"},
    {"vivaldi", "Vivaldi", "vivaldi vivaldi-stable", "com.vivaldi.Vivaldi"},
    {"edge", "Microsoft Edge", "microsoft-edge microsoft-edge-stable", "com.microsoft.Edge"},
    {"opera", "Opera", "opera", "com.opera.Opera"},
    {"zen", "Zen", "zen zen-browser", "app.zen_browser.zen"},
    {"helium", "Helium", "helium helium-browser", "net.imput.helium"},
};

using Ini = QHash<QString, QHash<QString, QString>>;

const KnownBrowser *knownById(const QString &id)
{
    for (const auto &browser : KnownBrowsers)
        if (id == QLatin1String(browser.id))
            return &browser;
    return nullptr;
}

QStringList words(const char *value)
{
    return QString::fromLatin1(value).split(' ', Qt::SkipEmptyParts);
}

const KnownBrowser *knownByProgram(const QString &program)
{
    const auto name = QFileInfo(program).fileName();
    for (const auto &browser : KnownBrowsers)
        if (words(browser.programs).contains(name))
            return &browser;
    return nullptr;
}

const KnownBrowser *knownByFlatpak(const QString &id)
{
    for (const auto &browser : KnownBrowsers)
        if (words(browser.flatpakIds).contains(id))
            return &browser;
    return nullptr;
}

Ini readIni(const QString &path)
{
    Ini result;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return result;
    QHash<QString, QString> *group = nullptr;
    while (!file.atEnd()) {
        const auto line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        if (line.startsWith('[') && line.endsWith(']')) {
            group = &result[line.mid(1, line.size() - 2)];
            continue;
        }
        if (!group)
            continue;
        const auto separator = line.indexOf('=');
        if (separator <= 0)
            continue;
        const auto key = line.left(separator).trimmed();
        if (!key.contains('['))
            group->insert(key, line.mid(separator + 1).trimmed());
    }
    return result;
}

QStringList splitExec(const QString &exec)
{
    QStringList tokens;
    QString current;
    bool quoted = false;
    bool started = false;
    for (qsizetype i = 0; i < exec.size(); ++i) {
        const auto character = exec.at(i);
        if (character == '\\' && i + 1 < exec.size()) {
            const auto escaped = exec.at(++i);
            if (quoted && escaped != '"' && escaped != '`' && escaped != '$' && escaped != '\\')
                current += '\\';
            current += escaped;
            started = true;
        } else if (character == '"') {
            quoted = !quoted;
            started = true;
        } else if (!quoted && character.isSpace()) {
            if (started) {
                tokens.append(current);
                current.clear();
                started = false;
            }
        } else {
            current += character;
            started = true;
        }
    }
    if (started)
        tokens.append(current);
    return tokens;
}

bool buildEntry(const Ini &ini, const QString &desktopId, BrowserCatalog::Entry *entry)
{
    const auto group = ini.value(QStringLiteral("Desktop Entry"));
    if (group.value(QStringLiteral("Hidden")) == QLatin1String("true")
        || group.value(QStringLiteral("NoDisplay")) == QLatin1String("true")) {
        return false;
    }
    if (group.contains(QStringLiteral("Type"))
        && group.value(QStringLiteral("Type")) != QLatin1String("Application")) {
        return false;
    }
    if (group.value(QStringLiteral("Terminal")) == QLatin1String("true"))
        return false;

    const auto tokens = splitExec(group.value(QStringLiteral("Exec")));
    if (tokens.isEmpty())
        return false;

    const auto flatpakId = group.value(QStringLiteral("X-Flatpak")).trimmed();
    const KnownBrowser *known = nullptr;
    if (!flatpakId.isEmpty()) {
        known = knownByFlatpak(flatpakId);
    } else if (const auto *program = knownByProgram(tokens.first())) {
        // Reject a native entry whose desktop id claims a browser but whose
        // command is something else.
        known = program;
    }
    if (!known)
        return false;

    entry->id = QString::fromLatin1(known->id);
    entry->name = QString::fromLatin1(known->name);
    entry->desktopId = desktopId;
    entry->program = tokens.first();
    entry->arguments = tokens.mid(1);
    entry->flatpakId = flatpakId;
    entry->available = true;
    return true;
}

QString firstDesktopId(const Ini &ini)
{
    const auto group = ini.value(QStringLiteral("Default Applications"));
    for (const auto &key : {QStringLiteral("x-scheme-handler/https"),
                            QStringLiteral("x-scheme-handler/http")}) {
        const auto value = group.value(key);
        if (value.isEmpty())
            continue;
        const auto first = value.split(QLatin1Char(';'), Qt::SkipEmptyParts).value(0).trimmed();
        if (!first.isEmpty())
            return first;
    }
    return {};
}
}

BrowserCatalog BrowserCatalog::fromEnvironment()
{
    const auto home = QDir::homePath();
    const auto dataHome = qEnvironmentVariable("XDG_DATA_HOME", home + "/.local/share");
    const auto dataEnv = qEnvironmentVariable(
        "XDG_DATA_DIRS", QStringLiteral("/usr/local/share:/usr/share"));
    const auto configHome = qEnvironmentVariable("XDG_CONFIG_HOME", home + "/.config");
    const auto configEnv = qEnvironmentVariable("XDG_CONFIG_DIRS", QStringLiteral("/etc/xdg"));

    BrowserCatalog catalog;
    catalog.m_dataDirs = QStringList{dataHome}
        + dataEnv.split(QLatin1Char(':'), Qt::SkipEmptyParts)
        + QStringList{dataHome + "/flatpak/exports/share",
                      QStringLiteral("/var/lib/flatpak/exports/share")};
    catalog.m_configDirs = QStringList{configHome}
        + configEnv.split(QLatin1Char(':'), Qt::SkipEmptyParts);
    catalog.scan();
    catalog.addPathEntries();
    catalog.resolveDefault();
    return catalog;
}

BrowserCatalog BrowserCatalog::fromDirectories(const QStringList &dataDirs,
                                               const QStringList &configDirs)
{
    BrowserCatalog catalog;
    catalog.m_dataDirs = dataDirs;
    catalog.m_configDirs = configDirs;
    catalog.scan();
    catalog.resolveDefault();
    return catalog;
}

void BrowserCatalog::scan()
{
    QHash<QString, Entry> found;
    for (const auto &dir : m_dataDirs) {
        QDir applications(QDir(dir).filePath(QStringLiteral("applications")));
        if (!applications.exists())
            continue;
        const auto files = applications.entryList({QStringLiteral("*.desktop")}, QDir::Files,
                                                  QDir::Name);
        for (const auto &file : files) {
            Entry entry;
            if (!buildEntry(readIni(applications.filePath(file)), file, &entry))
                continue;
            if (!found.contains(entry.id))
                found.insert(entry.id, entry);
        }
    }

    m_entries.clear();
    for (const auto &browser : KnownBrowsers)
        if (found.contains(QString::fromLatin1(browser.id)))
            m_entries.append(found.value(QString::fromLatin1(browser.id)));
}

void BrowserCatalog::addPathEntries()
{
    for (const auto &browser : KnownBrowsers) {
        const auto id = QString::fromLatin1(browser.id);
        if (contains(id))
            continue;
        for (const auto &program : words(browser.programs)) {
            const auto path = QStandardPaths::findExecutable(program);
            if (path.isEmpty())
                continue;
            Entry entry;
            entry.id = id;
            entry.name = QString::fromLatin1(browser.name);
            entry.program = path;
            entry.available = true;
            m_entries.append(entry);
            break;
        }
    }
}

void BrowserCatalog::resolveDefault()
{
    QStringList files;
    for (const auto &dir : m_configDirs)
        files.append(QDir(dir).filePath(QStringLiteral("mimeapps.list")));
    for (const auto &dir : m_dataDirs)
        files.append(QDir(dir).filePath(QStringLiteral("applications/mimeapps.list")));

    for (const auto &key : {QStringLiteral("x-scheme-handler/https"),
                            QStringLiteral("x-scheme-handler/http")}) {
        for (const auto &file : files) {
            if (!QFileInfo::exists(file))
                continue;
            const auto value = readIni(file).value(QStringLiteral("Default Applications")).value(key);
            const auto first = value.split(QLatin1Char(';'), Qt::SkipEmptyParts).value(0).trimmed();
            if (!first.isEmpty()) {
                m_defaultDesktopId = first;
                break;
            }
        }
        if (!m_defaultDesktopId.isEmpty())
            break;
    }

    for (const auto &entry : m_entries) {
        if (!m_defaultDesktopId.isEmpty() && entry.desktopId == m_defaultDesktopId) {
            m_defaultId = entry.id;
            break;
        }
    }
}

BrowserCatalog::Entry BrowserCatalog::entry(const QString &id) const
{
    for (const auto &entry : m_entries)
        if (entry.id == id)
            return entry;
    return {};
}

bool BrowserCatalog::contains(const QString &id) const
{
    return !entry(id).id.isEmpty();
}

QStringList BrowserCatalog::staticIds()
{
    QStringList ids;
    for (const auto &browser : KnownBrowsers)
        ids.append(QString::fromLatin1(browser.id));
    return ids;
}

QString BrowserCatalog::staticName(const QString &id)
{
    const auto *browser = knownById(id);
    return browser ? QString::fromLatin1(browser->name) : QString();
}

QStringList BrowserCatalog::launchArguments(const Entry &entry, const QString &url)
{
    if (!entry.flatpakId.isEmpty())
        return {QStringLiteral("run"), entry.flatpakId, url};

    QStringList arguments;
    bool inserted = false;
    for (auto argument : entry.arguments) {
        argument.replace(QStringLiteral("%%"), QStringLiteral("\x01"));
        if (argument == QLatin1String("%u") || argument == QLatin1String("%U")
            || argument == QLatin1String("%f") || argument == QLatin1String("%F")) {
            if (!inserted) {
                arguments.append(url);
                inserted = true;
            }
        } else if (argument == QLatin1String("%i") || argument == QLatin1String("%c")
                   || argument == QLatin1String("%k")) {
            // Field codes without a URL or a stable value are dropped.
        } else {
            for (const auto &code : {QStringLiteral("%U"), QStringLiteral("%u"),
                                     QStringLiteral("%F"), QStringLiteral("%f")}) {
                if (argument.contains(code)) {
                    argument.replace(code, url);
                    inserted = true;
                }
            }
            argument.replace(QStringLiteral("\x01"), QStringLiteral("%"));
            arguments.append(argument);
        }
    }
    if (!inserted)
        arguments.append(url);
    return arguments;
}

bool BrowserCatalog::launch(const Entry &entry, const QString &url)
{
    QString program = entry.program;
    if (!entry.flatpakId.isEmpty())
        program = QStandardPaths::findExecutable(QStringLiteral("flatpak"));
    if (program.isEmpty())
        return false;
    return QProcess::startDetached(program, launchArguments(entry, url));
}
