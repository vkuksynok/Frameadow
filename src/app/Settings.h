#pragma once

#include "core/VideoFile.h"

#include <QObject>
#include <QSettings>
#include <QStringList>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

class Settings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by App")
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY themeChanged)             // system, light, dark
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged) // system or a key of App::languages()
    Q_PROPERTY(bool wheelZooms READ wheelZooms WRITE setWheelZooms NOTIFY wheelZoomsChanged)
    Q_PROPERTY(bool confirmDelete READ confirmDelete WRITE setConfirmDelete NOTIFY confirmDeleteChanged)
    Q_PROPERTY(bool enlargeSmall READ enlargeSmall WRITE setEnlargeSmall NOTIFY enlargeSmallChanged)
    Q_PROPERTY(int tileSize READ tileSize WRITE setTileSize NOTIFY tileSizeChanged)
    Q_PROPERTY(int slideshowSeconds READ slideshowSeconds WRITE setSlideshowSeconds NOTIFY slideshowSecondsChanged)
    Q_PROPERTY(bool infoPaneOpen READ infoPaneOpen WRITE setInfoPaneOpen NOTIFY infoPaneOpenChanged)
    Q_PROPERTY(qreal volume READ volume WRITE setVolume NOTIFY volumeChanged) // 0…1
    Q_PROPERTY(bool muted READ isMuted WRITE setMuted NOTIFY mutedChanged)
    Q_PROPERTY(bool repeatVideo READ repeatVideo WRITE setRepeatVideo NOTIFY repeatVideoChanged)
    Q_PROPERTY(bool videoHardware READ videoHardware WRITE setVideoHardware NOTIFY videoHardwareChanged)

public:
    explicit Settings(const QString &file, QObject *parent = nullptr);

    QString theme() const { return m_store.value("theme", "system").toString(); }
    void setTheme(const QString &value) { if (put("theme", value, theme())) emit themeChanged(); }
    QString language() const { return m_store.value("language", "system").toString(); }
    void setLanguage(const QString &value) { if (put("language", value, language())) emit languageChanged(); }
    bool wheelZooms() const { return m_store.value("wheelZooms", false).toBool(); }
    void setWheelZooms(bool value) { if (put("wheelZooms", value, wheelZooms())) emit wheelZoomsChanged(); }
    bool confirmDelete() const { return m_store.value("confirmDelete", true).toBool(); }
    void setConfirmDelete(bool value) { if (put("confirmDelete", value, confirmDelete())) emit confirmDeleteChanged(); }
    bool enlargeSmall() const { return m_store.value("enlargeSmall", false).toBool(); }
    void setEnlargeSmall(bool value) { if (put("enlargeSmall", value, enlargeSmall())) emit enlargeSmallChanged(); }
    int tileSize() const { return qBound(0, m_store.value("tileSize", 1).toInt(), 2); }
    void setTileSize(int value) { if (put("tileSize", value, tileSize())) emit tileSizeChanged(); }
    int slideshowSeconds() const { return qBound(2, m_store.value("slideshowSeconds", 5).toInt(), 60); }
    void setSlideshowSeconds(int value) { if (put("slideshowSeconds", value, slideshowSeconds())) emit slideshowSecondsChanged(); }
    bool infoPaneOpen() const { return m_store.value("infoPaneOpen", false).toBool(); }
    void setInfoPaneOpen(bool value) { if (put("infoPaneOpen", value, infoPaneOpen())) emit infoPaneOpenChanged(); }

    qreal volume() const { return qBound(0.0, m_store.value("volume", 1.0).toDouble(), 1.0); }
    void setVolume(qreal value) { if (put("volume", value, volume())) emit volumeChanged(); }
    bool isMuted() const { return m_store.value("muted", false).toBool(); }
    void setMuted(bool value) { if (put("muted", value, isMuted())) emit mutedChanged(); }
    bool repeatVideo() const { return m_store.value("repeatVideo", false).toBool(); }
    void setRepeatVideo(bool value) { if (put("repeatVideo", value, repeatVideo())) emit repeatVideoChanged(); }
    // Takes effect at the next start.
    bool videoHardware() const { return m_store.value("videoHardware", VideoFile::isHardwareReliable()).toBool(); }
    void setVideoHardware(bool value) { if (put("videoHardware", value, videoHardware())) emit videoHardwareChanged(); }

    QStringList sources() const;
    void setSources(const QStringList &folders) { m_store.setValue("sources", folders); }

    QByteArray windowPlacement() const { return m_store.value("windowPlacement").toByteArray(); }
    void setWindowPlacement(const QByteArray &placement) { m_store.setValue("windowPlacement", placement); }

signals:
    void themeChanged();
    void languageChanged();
    void wheelZoomsChanged();
    void confirmDeleteChanged();
    void enlargeSmallChanged();
    void tileSizeChanged();
    void slideshowSecondsChanged();
    void infoPaneOpenChanged();
    void volumeChanged();
    void mutedChanged();
    void repeatVideoChanged();
    void videoHardwareChanged();

private:
    bool put(const QString &key, const QVariant &value, const QVariant &current)
    {
        if (value == current)
            return false;
        m_store.setValue(key, value);
        return true;
    }

    QSettings m_store;
};
