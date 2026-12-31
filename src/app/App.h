#pragma once

#include "Settings.h"
#include "core/FileOps.h"
#include "edit/EditController.h"
#include "library/PhotoLibrary.h"
#include "platform/PrintService.h"
#include "platform/WindowChrome.h"
#include "viewer/ViewerController.h"

#include <QColor>
#include <QLocale>
#include <QObject>
#include <QThreadPool>
#include <QTranslator>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>

class ImageLoader;
class QQmlEngine;
class QJSEngine;

// Entry point for the QML side: owns the services and offers the actions shared by all pages.
class App : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(Settings *settings READ settings CONSTANT)
    Q_PROPERTY(PhotoLibrary *library READ library CONSTANT)
    Q_PROPERTY(ViewerController *viewer READ viewer CONSTANT)
    Q_PROPERTY(EditController *edit READ edit CONSTANT)
    Q_PROPERTY(PrintService *printing READ printing CONSTANT)
    Q_PROPERTY(WindowChrome *chrome READ chrome CONSTANT)
    Q_PROPERTY(bool dark READ isDark NOTIFY themeChanged)
    Q_PROPERTY(QColor accent READ accent NOTIFY themeChanged)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QVariantList languages READ languages CONSTANT) // [{key, name}]
    Q_PROPERTY(QString language READ language NOTIFY languageChanged) // key of the one in use

public:
    explicit App(const QString &dataFolder, QObject *parent = nullptr);
    // Where settings and the index belong within a folder. Takes over those from the time when the program was called imageView.
    static QString dataFolderIn(const QString &parent);
    ~App() override;

    static App *instance() { return s_instance; }
    static App *create(QQmlEngine *, QJSEngine *);

    Settings *settings() const { return m_settings; }
    PhotoLibrary *library() const { return m_library; }
    ViewerController *viewer() const { return m_viewer; }
    EditController *edit() const { return m_edit; }
    PrintService *printing() const { return m_printing; }
    WindowChrome *chrome() const { return m_chrome; }

    bool isDark() const;
    QColor accent() const { return m_accent; }
    QString version() const;
    static QVariantList languages();
    // The first of the wanted languages (such as "pt-BR" or "de") that the interface is translated into.
    static QString languageFor(const QStringList &wanted);
    QString language() const { return m_language; }
    QLocale locale() const { return m_locale; } // language of the interface
    void setEngine(QQmlEngine *engine) { m_engine = engine; }

    // Shows a photo given on the command line, dropped, or picked in a dialog.
    Q_INVOKABLE void openFile(const QString &path);
    Q_INVOKABLE void openUrl(const QUrl &url);
    Q_INVOKABLE void openFileDialog();
    Q_INVOKABLE QString pickFolder();
    Q_INVOKABLE bool isSupported(const QUrl &url) const;

    // Moves the files to the Recycle Bin; asks through permanentDeletionNeeded() where there is none.
    Q_INVOKABLE void deleteFiles(const QStringList &paths);
    Q_INVOKABLE void deletePermanently(const QStringList &paths);
    Q_INVOKABLE void copy(const QStringList &paths);
    Q_INVOKABLE void share(const QStringList &paths);
    Q_INVOKABLE void openWith(const QString &path);
    Q_INVOKABLE void showInFolder(const QString &path);
    Q_INVOKABLE void openInMaps(const QString &coordinates);
    Q_INVOKABLE void showLicenses();
    Q_INVOKABLE void setWallpaper(const QString &path);
    Q_INVOKABLE void setLockScreen(const QString &path);
    Q_INVOKABLE void saveAs(const QString &path);
    // Writes a scaled copy; asks for the name when `target` is empty.
    Q_INVOKABLE void resizeCopy(const QString &path, int width, int height, int quality, const QString &target = {});
    Q_INVOKABLE void registerFileTypes();
    Q_INVOKABLE void keepDisplayOn(bool on);
    Q_INVOKABLE QString thumbnail(const QString &path) const;
    Q_INVOKABLE QUrl fileUrl(const QString &path) const { return QUrl::fromLocalFile(path); }
    Q_INVOKABLE QString timeText(qreal milliseconds) const;
    Q_INVOKABLE void saveWindow();

signals:
    void themeChanged();
    void languageChanged();
    void viewerRequested();
    void toast(const QString &message);
    void permanentDeletionNeeded(const QStringList &paths);

private:
    void applyTheme();
    void applyLanguage();
    void runDeletion(const QStringList &paths, FileOps::Deletion (*remove)(const QStringList &));
    void finishDeletion(const FileOps::Deletion &result);
    void fileWritten(const FileOps::Result &result);
    // Calls `use` with the photo itself or, for less common formats, with a JPEG copy of it.
    // Decodes a photo in the background unless it is on the screen, where it may have been turned.
    std::function<QImage()> pictureOf(const QString &path) const;
    void withCommonFormat(const QString &path, const QString &copyName, const std::function<void(const QString &)> &use);

    static App *s_instance;

    QString m_dataFolder;
    Settings *m_settings;
    ImageLoader *m_loader;
    PhotoLibrary *m_library;
    ViewerController *m_viewer;
    EditController *m_edit;
    PrintService *m_printing;
    WindowChrome *m_chrome;
    QThreadPool m_deleter; // one thread
    QQmlEngine *m_engine = nullptr;
    QTranslator m_translator;
    QTranslator m_qtTranslator;
    QString m_language;
    QLocale m_locale;
    QColor m_accent;
};
