#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QProcess>
#include <QTimer>

// Follows the Omarchy theme live: the accent plus the full palette from
// colors.toml, so the app sits in the desktop's own colours, and whether
// Hyprland blurs what shows through a translucent window as `blur` (false while the user
// has translucency off).
class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString accent READ accent NOTIFY changed)
    Q_PROPERTY(QString accentForeground READ accentForeground NOTIFY changed)
    Q_PROPERTY(bool blur READ blur NOTIFY changed)
    Q_PROPERTY(bool blurs READ blurs NOTIFY changed) // Hyprland's answer alone
    Q_PROPERTY(bool translucent READ translucent WRITE setTranslucent NOTIFY changed) // the user's setting
    Q_PROPERTY(QString background READ background NOTIFY changed)
    Q_PROPERTY(QString surface READ surface NOTIFY changed)
    Q_PROPERTY(QString sunken READ sunken NOTIFY changed)
    Q_PROPERTY(QString selection READ selection NOTIFY changed)
    Q_PROPERTY(QString line READ line NOTIFY changed)
    Q_PROPERTY(QString foreground READ foreground NOTIFY changed)
    Q_PROPERTY(QString strong READ strong NOTIFY changed)
    Q_PROPERTY(QString muted READ muted NOTIFY changed)
    Q_PROPERTY(QString red READ red NOTIFY changed)
    Q_PROPERTY(QString green READ green NOTIFY changed)
    Q_PROPERTY(QString yellow READ yellow NOTIFY changed)
    Q_PROPERTY(QString cyan READ cyan NOTIFY changed)
    Q_PROPERTY(QString magenta READ magenta NOTIFY changed)
    Q_PROPERTY(bool reducedMotion READ reducedMotion NOTIFY reducedMotionChanged) // the desktop's (MotionPreference)

public:
    explicit Theme(const QString &currentDirectory = {}, QObject *parent = nullptr, const QString &hyprctl = {});
    ~Theme() override;

    QString accent() const { return m_accent; }
    QString accentForeground() const;
    bool blur() const { return m_blur && m_translucent; }
    bool blurs() const { return m_blur; }
    bool translucent() const { return m_translucent; }
    void setTranslucent(bool on);
    bool reducedMotion() const { return m_reducedMotion; }
    void setReducedMotion(bool on);
    QString background() const { return color("background", "#1a1b26"); }
    QString surface() const { return color("lighter_background", "#24283b"); }
    QString sunken() const { return color("dark_background", "#13141c"); }
    QString selection() const { return color("selection", "#292e42"); }
    QString line() const { return color("muted", "#414868"); }
    QString foreground() const { return color("foreground", "#a9b1d6"); }
    QString strong() const { return color("bright_foreground", "#c0caf5"); }
    QString muted() const { return color("dark_foreground", "#565f89"); }
    QString red() const { return color("red", "#f7768e"); }
    QString green() const { return color("green", "#9ece6a"); }
    QString yellow() const { return color("yellow", "#e0af68"); }
    QString cyan() const { return color("cyan", "#449dab"); }
    QString magenta() const { return color("magenta", "#ad8ee6"); }
    QString blue() const { return color("blue", "#7aa2f7"); }
    QString orange() const { return color("orange", yellow()); }

    static QString readAccent(const QString &path);
    static QHash<QString, QString> readPalette(const QString &path);

signals:
    void changed();
    void reducedMotionChanged();

private:
    QString color(const QString &key, const QString &fallback) const { return m_palette.value(key, fallback); }
    void reload();
    void refreshBlur();

    QString m_directory;
    QString m_accent = "#FFD60A";
    QHash<QString, QString> m_palette;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QString m_hyprctl;
    bool m_blur = false;
    bool m_translucent = true;
    bool m_reducedMotion = false;
    QProcess m_blurProcess;
    QTimer m_blurPoll, m_blurTimeout;
};
