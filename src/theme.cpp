// Theme watching follows Omacut (MIT, David Heinemeier Hansson).
#include "theme.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <cmath>

Theme::Theme(const QString &directory, QObject *parent, const QString &hyprctl)
    : QObject(parent),
      m_directory(directory.isEmpty() ? QDir::homePath() + "/.local/state/omarchy/current" : directory) {
    m_translucent = QSettings().value("look/translucent", true).toBool();
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);

    // The sidebar is translucent only while Hyprland blurs what's behind the window, which themes
    // and personal overrides can both set, so ask hyprctl rather than reading its config.
    m_hyprctl = !hyprctl.isEmpty() ? hyprctl
              : directory.isEmpty() && !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE")
                  ? QStandardPaths::findExecutable("hyprctl") : QString();
    m_blurTimeout.setSingleShot(true);
    m_blurTimeout.setInterval(500);
    connect(&m_blurTimeout, &QTimer::timeout, &m_blurProcess, &QProcess::kill);
    connect(&m_blurProcess, &QProcess::errorOccurred, this, [this] { m_blurTimeout.stop(); });
    connect(&m_blurProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_blurTimeout.stop();
        const auto answer = QJsonDocument::fromJson(m_blurProcess.readAllStandardOutput()).object();
        const auto value = answer.contains("bool") ? answer.value("bool") : answer.value("int"); // (an older Hyprland says 0 or 1)
        if (code != 0 || status != QProcess::NormalExit || !(value.isDouble() || value.isBool()))
            return;
        if (value.toVariant().toBool() != m_blur) {
            m_blur = !m_blur;
            emit changed();
        }
    });
    m_blurPoll.setInterval(1000);
    connect(&m_blurPoll, &QTimer::timeout, this, &Theme::refreshBlur);
    if (!m_hyprctl.isEmpty())
        m_blurPoll.start();
    reload();
}

Theme::~Theme() {
    if (m_blurProcess.state() != QProcess::NotRunning) {
        m_blurProcess.kill();
        m_blurProcess.waitForFinished(1000);
    }
}

void Theme::setTranslucent(bool on) {
    if (on == m_translucent)
        return;
    m_translucent = on;
    QSettings().setValue("look/translucent", on);
    emit changed();
}

void Theme::setReducedMotion(bool on) {
    if (on == m_reducedMotion)
        return;
    m_reducedMotion = on;
    emit reducedMotionChanged();
}

void Theme::refreshBlur() {
    if (m_hyprctl.isEmpty() || m_blurProcess.state() != QProcess::NotRunning)
        return;
    m_blurProcess.start(m_hyprctl, {"-j", "getoption", "decoration:blur:enabled"});
    m_blurTimeout.start();
}

// Every `key = "#rrggbb"` line of colors.toml. An older theme names only its background, foreground
// and terminal colours: the rest is mixed from those, or its cards would stay dark on a light page.
QHash<QString, QString> Theme::readPalette(const QString &path) {
    QHash<QString, QString> out;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return out;
    static const QRegularExpression line(R"re(^\s*([a-z_]+\d*)\s*=\s*["'](#[0-9a-fA-F]{6})["'])re",
                                         QRegularExpression::MultilineOption);
    auto it = line.globalMatch(QString::fromUtf8(file.readAll()));
    while (it.hasNext()) {
        const auto m = it.next();
        out.insert(m.captured(1), m.captured(2));
    }
    static const std::pair<const char *, const char *> terminal[] = {{"red", "color1"}, {"green", "color2"}, {"yellow", "color3"},
                                                                     {"blue", "color4"}, {"magenta", "color5"}, {"cyan", "color6"}};
    for (const auto &[name, number] : terminal)
        if (!out.contains(name) && out.contains(number))
            out.insert(name, out.value(number));
    if (out.contains("background") && out.contains("foreground")) {
        const QColor bg(out.value("background")), fg(out.value("foreground"));
        static const std::pair<const char *, double> mixed[] = {{"lighter_background", .07}, {"dark_background", .04}, {"selection", .14},
                                                                {"muted", .3}, {"dark_foreground", .6}, {"bright_foreground", 1}};
        for (const auto &[name, part] : mixed)
            if (!out.contains(name))
                out.insert(name, QColor::fromRgbF(bg.redF() + (fg.redF() - bg.redF()) * part, bg.greenF() + (fg.greenF() - bg.greenF()) * part,
                                                  bg.blueF() + (fg.blueF() - bg.blueF()) * part).name());
    }
    return out;
}

QString Theme::readAccent(const QString &path) {
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        const QRegularExpression expression(R"re(^\s*accent\s*=\s*["'](#[0-9a-fA-F]{6})["'])re",
                                            QRegularExpression::MultilineOption);
        const auto match = expression.match(QString::fromUtf8(file.readAll()));
        if (match.hasMatch())
            return match.captured(1);
    }
    return "#FFD60A";
}

static double luminance(const QColor &c) { // (WCAG's)
    const auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    return .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
}

// Black on a light accent, white on the others: black on a mid-tone blue is legible yet looks
// dull and hard to read at small sizes, so such an accent is darkened (readableAccent) instead.
QString Theme::accentForeground() const {
    return luminance(QColor(m_accent)) > .3 ? "black" : "white";
}

// The accent, a mid-tone one just dark enough for white words to read on it (4.5:1).
static QString readableAccent(const QString &accent) {
    QColor c(accent);
    if (luminance(c) > .3)
        return accent;
    while (luminance(c) > 1.05 / 4.5 - .05)
        c = c.darker(102);
    return c.name() == QColor(accent).name() ? accent : c.name();
}

void Theme::reload() {
    refreshBlur();
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);

    // A theme switch replaces symlinks and files, so watch the parents too and
    // re-arm after every change. Watching the nearest existing ancestor means
    // installing Omarchy later works without restarting the app.
    QString ancestor = m_directory;
    while (!QFileInfo::exists(ancestor) && ancestor != "/")
        ancestor = QFileInfo(ancestor).absolutePath();
    QStringList candidates{ancestor, QFileInfo(ancestor).absolutePath(), m_directory,
                           m_directory + "/theme", m_directory + "/theme/colors.toml"};
    candidates.removeDuplicates();
    for (const auto &path : candidates)
        if (QFileInfo::exists(path))
            m_watcher.addPath(path);

    const auto accent = readableAccent(readAccent(m_directory + "/theme/colors.toml"));
    const auto palette = readPalette(m_directory + "/theme/colors.toml");
    if (accent != m_accent || palette != m_palette) {
        m_accent = accent;
        m_palette = palette;
        emit changed();
    }
}
