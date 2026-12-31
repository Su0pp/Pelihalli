#pragma once

#include "recorder.h"

#include <QObject>
#include <QQmlEngine>
#include <QSettings>

// Preferences for the interface, kept in ~/.config/pelihalli/pelihalli.conf.
class Settings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // "wallpaper" or "tokyonight"
    Q_PROPERTY(QString colorMode READ colorMode WRITE setColorMode NOTIFY changed)
    // Width of a cover in the library, in pixels
    Q_PROPERTY(int coverSize READ coverSize WRITE setCoverSize NOTIFY changed)
    // Mouse-wheel scrolling speed, 0.5×–3×
    Q_PROPERTY(double scrollSpeed READ scrollSpeed WRITE setScrollSpeed NOTIFY changed)
    Q_PROPERTY(QString order READ order WRITE setOrder NOTIFY changed)
    // Proton for Windows games that don't choose their own; see Game::proton
    Q_PROPERTY(QString defaultProton READ defaultProton WRITE setDefaultProton NOTIFY changed)
    // Whether info and pictures are looked up on the internet
    Q_PROPERTY(bool online READ online WRITE setOnline NOTIFY changed)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY changed)
    // Whether copies of a game from different stores are shown as one
    Q_PROPERTY(bool mergeCopies READ mergeCopies WRITE setMergeCopies NOTIFY changed)
    Q_PROPERTY(bool startFullscreen READ startFullscreen WRITE setStartFullscreen NOTIFY changed)
    Q_PROPERTY(bool startCouch READ startCouch WRITE setStartCouch NOTIFY changed)
    // How big things are in couch mode, 0.7–1.5
    Q_PROPERTY(double couchSize READ couchSize WRITE setCouchSize NOTIFY changed)
    Q_PROPERTY(QString couchOrder READ couchOrder WRITE setCouchOrder NOTIFY changed) // "": each shelf's own
    Q_PROPERTY(bool trayIcon READ trayIcon WRITE setTrayIcon NOTIFY changed)
    // Whether closing the window leaves Pelihalli running in the tray
    Q_PROPERTY(bool closeToTray READ closeToTray WRITE setCloseToTray NOTIFY changed)
    Q_PROPERTY(bool gogAchievements READ gogAchievements WRITE setGogAchievements NOTIFY changed)
    Q_PROPERTY(bool achievementPopups READ achievementPopups WRITE setAchievementPopups NOTIFY changed)
    Q_PROPERTY(bool achievementCards READ achievementCards WRITE setAchievementCards NOTIFY changed) // else notifications
    Q_PROPERTY(QString achievementPlace READ achievementPlace WRITE setAchievementPlace NOTIFY changed) // "top", "middle", "bottom"
    Q_PROPERTY(bool achievementSound READ achievementSound WRITE setAchievementSound NOTIFY changed)
    Q_PROPERTY(int achievementVolume READ achievementVolume WRITE setAchievementVolume NOTIFY changed) // percent
    Q_PROPERTY(QString achievementSoundFile READ achievementSoundFile WRITE setAchievementSoundFile NOTIFY changed) // "": Pelihalli's own
    // The overlay over a game: whether there's one, its key as Hyprland writes it, and Input::overlayButton
    Q_PROPERTY(bool overlay READ overlay WRITE setOverlay NOTIFY changed)
    Q_PROPERTY(bool overlayFpsShown READ overlayFpsShown WRITE setOverlayFpsShown NOTIFY changed)
    Q_PROPERTY(bool overlayFps READ overlayFps WRITE setOverlayFps NOTIFY changed)
    Q_PROPERTY(QString overlayKeys READ overlayKeys WRITE setOverlayKeys NOTIFY changed)
    Q_PROPERTY(QString overlayPad READ overlayPad WRITE setOverlayPad NOTIFY changed)
    // Recordings, see Recorder::Options
    Q_PROPERTY(int recordFps READ recordFps WRITE setRecordFps NOTIFY changed)
    Q_PROPERTY(QString recordQuality READ recordQuality WRITE setRecordQuality NOTIFY changed)
    Q_PROPERTY(QStringList recordSounds READ recordSounds WRITE setRecordSounds NOTIFY changed)
    Q_PROPERTY(bool recordTracks READ recordTracks WRITE setRecordTracks NOTIFY changed)
    Q_PROPERTY(bool replay READ replay WRITE setReplay NOTIFY changed)
    Q_PROPERTY(int replayLength READ replayLength WRITE setReplayLength NOTIFY changed) // seconds
    Q_PROPERTY(bool padCapture READ padCapture WRITE setPadCapture NOTIFY changed)
    Q_PROPERTY(bool couchPictures READ couchPictures WRITE setCouchPictures NOTIFY changed)
    Q_PROPERTY(int couchSaver READ couchSaver WRITE setCouchSaver NOTIFY changed) // minutes, 0 for never
    // Deals: DLC among the free games, notices, key shops' prices, and the country's code or "" for automatic
    Q_PROPERTY(bool freeDlc READ freeDlc WRITE setFreeDlc NOTIFY changed)
    Q_PROPERTY(bool freeNotices READ freeNotices WRITE setFreeNotices NOTIFY changed)
    Q_PROPERTY(bool wishNotices READ wishNotices WRITE setWishNotices NOTIFY changed)
    Q_PROPERTY(bool keyshops READ keyshops WRITE setKeyshops NOTIFY changed)
    Q_PROPERTY(QString dealsRegion READ dealsRegion WRITE setDealsRegion NOTIFY changed)
    // Downloads: KiB a second, 0 for no limit; while playing 0 for no difference and -1 to pause
    Q_PROPERTY(int downloadLimit READ downloadLimit WRITE setDownloadLimit NOTIFY changed)
    Q_PROPERTY(int downloadPlaying READ downloadPlaying WRITE setDownloadPlaying NOTIFY changed)
    Q_PROPERTY(bool downloadHours READ downloadHours WRITE setDownloadHours NOTIFY changed)
    Q_PROPERTY(int downloadFrom READ downloadFrom WRITE setDownloadFrom NOTIFY changed) // full hours
    Q_PROPERTY(int downloadTo READ downloadTo WRITE setDownloadTo NOTIFY changed)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
public:
    explicit Settings(QObject *parent = nullptr) : QObject(parent) {}

    QString colorMode() const { return get("colorMode", QStringLiteral("wallpaper")).toString(); }
    void setColorMode(const QString &v) { set("colorMode", v); }
    int coverSize() const { return qBound(120, get("coverSize", 180).toInt(), 320); }
    void setCoverSize(int v) { set("coverSize", v); }
    double scrollSpeed() const { return qBound(0.5, get("scrollSpeed", 1.5).toDouble(), 3.0); }
    void setScrollSpeed(double v) { set("scrollSpeed", v); }
    QString order() const { return get("order", QStringLiteral("recent")).toString(); }
    void setOrder(const QString &v) { set("order", v); }
    QString defaultProton() const { return get("defaultProton", QString()).toString(); }
    void setDefaultProton(const QString &v) { set("defaultProton", v); }
    bool online() const { return get("online", true).toBool(); }
    void setOnline(bool v) { set("online", v); }
    bool showHidden() const { return get("showHidden", false).toBool(); }
    void setShowHidden(bool v) { set("showHidden", v); }
    bool mergeCopies() const { return get("mergeCopies", true).toBool(); }
    void setMergeCopies(bool v) { set("mergeCopies", v); }
    bool startFullscreen() const { return get("startFullscreen", false).toBool(); }
    void setStartFullscreen(bool v) { set("startFullscreen", v); }
    bool startCouch() const { return get("startCouch", false).toBool(); }
    void setStartCouch(bool v) { set("startCouch", v); }
    double couchSize() const { return qBound(0.7, get("couchSize", 1.0).toDouble(), 1.5); }
    void setCouchSize(double v) { set("couchSize", v); }
    QString couchOrder() const { return get("couchOrder", QString()).toString(); }
    void setCouchOrder(const QString &v) { set("couchOrder", v); }
    bool trayIcon() const { return get("trayIcon", true).toBool(); }
    void setTrayIcon(bool v) { set("trayIcon", v); }
    bool closeToTray() const { return get("closeToTray", true).toBool(); }
    void setCloseToTray(bool v) { set("closeToTray", v); }
    bool gogAchievements() const { return get("gogAchievements", true).toBool(); }
    void setGogAchievements(bool v) { set("gogAchievements", v); }
    bool achievementPopups() const { return get("achievementPopups", true).toBool(); }
    void setAchievementPopups(bool v) { set("achievementPopups", v); }
    bool achievementCards() const { return get("achievementCards", true).toBool(); }
    void setAchievementCards(bool v) { set("achievementCards", v); }
    QString achievementPlace() const { return get("achievementPlace", QStringLiteral("top")).toString(); }
    void setAchievementPlace(const QString &v) { set("achievementPlace", v); }
    bool achievementSound() const { return get("achievementSound", true).toBool(); }
    void setAchievementSound(bool v) { set("achievementSound", v); }
    int achievementVolume() const { return qBound(0, get("achievementVolume", 60).toInt(), 100); }
    void setAchievementVolume(int v) { set("achievementVolume", v); }
    QString achievementSoundFile() const { return get("achievementSoundFile", QString()).toString(); }
    void setAchievementSoundFile(const QString &v) { set("achievementSoundFile", v); }
    bool overlay() const { return get("overlay", true).toBool(); }
    void setOverlay(bool v) { set("overlay", v); }
    bool overlayFpsShown() const { return get("overlayFpsShown", false).toBool(); }
    void setOverlayFpsShown(bool v) { set("overlayFpsShown", v); }
    bool overlayFps() const { return get("overlayFps", false).toBool(); }
    void setOverlayFps(bool v) { set("overlayFps", v); }
    QString overlayKeys() const { return get("overlayKeys", QStringLiteral("CTRL + SHIFT + Tab")).toString(); }
    void setOverlayKeys(const QString &v) { set("overlayKeys", v); }
    QString overlayPad() const { return get("overlayPad", QStringLiteral("hold")).toString(); }
    void setOverlayPad(const QString &v) { set("overlayPad", v); }
    int recordFps() const { return get("recordFps", 60).toInt(); }
    void setRecordFps(int v) { set("recordFps", v); }
    QString recordQuality() const { return get("recordQuality", QStringLiteral("very_high")).toString(); }
    void setRecordQuality(const QString &v) { set("recordQuality", v); }
    QStringList recordSounds() const { return Recorder::sounds(); }
    void setRecordSounds(const QStringList &v) { set("recordSounds", v); }
    bool recordTracks() const { return get("recordTracks", false).toBool(); }
    void setRecordTracks(bool v) { set("recordTracks", v); }
    bool replay() const { return get("replay", false).toBool(); }
    void setReplay(bool v) { set("replay", v); }
    int replayLength() const { return get("replayLength", 30).toInt(); }
    void setReplayLength(int v) { set("replayLength", v); }
    bool padCapture() const { return get("padCapture", true).toBool(); }
    void setPadCapture(bool v) { set("padCapture", v); }
    bool couchPictures() const { return get("couchPictures", true).toBool(); }
    void setCouchPictures(bool v) { set("couchPictures", v); }
    int downloadLimit() const { return qBound(0, get("downloadLimit", 0).toInt(), 10 * 1024 * 1024); }
    void setDownloadLimit(int v) { set("downloadLimit", v); }
    int downloadPlaying() const { return qBound(-1, get("downloadPlaying", 0).toInt(), 10 * 1024 * 1024); }
    void setDownloadPlaying(int v) { set("downloadPlaying", v); }
    bool downloadHours() const { return get("downloadHours", false).toBool(); }
    void setDownloadHours(bool v) { set("downloadHours", v); }
    int downloadFrom() const { return qBound(0, get("downloadFrom", 1).toInt(), 23); }
    void setDownloadFrom(int v) { set("downloadFrom", v); }
    int downloadTo() const { return qBound(0, get("downloadTo", 7).toInt(), 23); }
    void setDownloadTo(int v) { set("downloadTo", v); }
    int couchSaver() const { return qBound(0, get("couchSaver", 5).toInt(), 60); }
    void setCouchSaver(int v) { set("couchSaver", v); }
    bool freeDlc() const { return get("freeDlc", false).toBool(); }
    void setFreeDlc(bool v) { set("freeDlc", v); }
    bool freeNotices() const { return get("freeNotices", true).toBool(); }
    void setFreeNotices(bool v) { set("freeNotices", v); }
    bool wishNotices() const { return get("wishNotices", true).toBool(); }
    void setWishNotices(bool v) { set("wishNotices", v); }
    bool keyshops() const { return get("keyshops", false).toBool(); }
    void setKeyshops(bool v) { set("keyshops", v); }
    QString dealsRegion() const { return get("dealsRegion", QString()).toString(); }
    void setDealsRegion(const QString &v) { set("dealsRegion", v); }
    QString version() const { return QStringLiteral(PROJECT_VERSION_STRING); }
    QString qtVersion() const { return QString::fromLatin1(qVersion()); }

signals:
    void changed();

private:
    QVariant get(const char *key, const QVariant &fallback) const { return m_settings.value(QLatin1String(key), fallback); }
    void set(const char *key, const QVariant &v)
    {
        if (m_settings.value(QLatin1String(key)) == v)
            return;
        m_settings.setValue(QLatin1String(key), v);
        emit changed();
    }
    QSettings m_settings;
};
