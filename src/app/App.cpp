#include "App.h"
#include "core/Formats.h"
#include "core/ImageLoader.h"
#include "core/Thumbnailer.h"
#include "core/VideoFile.h"
#include "platform/Shell.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLibraryInfo>
#include <QMimeData>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStyleHints>

#include <algorithm>

App *App::s_instance = nullptr;

namespace {

// The name may have been typed without a suffix; it then follows the chosen file type. Nobody has
// agreed to replace a file of the completed name.
QString withSuffix(const QString &target, const QString &filter)
{
    if (target.isEmpty() || !QFileInfo(target).suffix().isEmpty())
        return target;
    static const QRegularExpression pattern(QStringLiteral(R"(\*\.(\w+))"));
    const QString suffix = pattern.match(filter).captured(1);
    if (suffix.isEmpty())
        return target;
    const QString complete = target + u'.' + suffix;
    return QFileInfo::exists(complete) ? FileOps::copyName(complete) : complete;
}

} // namespace

QString App::dataFolderIn(const QString &parent)
{
    const QString folder = parent + "/Frameadow", former = parent + "/imageView";
    const auto used = [](const QString &path) { return QFile::exists(path + "/library.db") || QFile::exists(path + "/settings.ini"); };
    if (used(folder) || !used(former))
        return folder;
    // Qt may have made a folder for its own cache already.
    QDir(folder + "/cache").removeRecursively();
    QDir().rmdir(folder);
    // Windows refuses while the former program is running. Then both share the data until the next start.
    return QDir().rename(former, folder) ? folder : former;
}

App::App(const QString &dataFolder, QObject *parent) : QObject(parent), m_dataFolder(dataFolder)
{
    s_instance = this;
    m_deleter.setMaxThreadCount(1);
    QDir().mkpath(dataFolder);
    const QDir data(dataFolder);
    m_settings = new Settings(data.filePath("settings.ini"), this);
    VideoFile::start(m_settings->videoHardware());
    applyLanguage();
    m_loader = new ImageLoader(this);
    m_library = new PhotoLibrary(data.filePath("library.db"), m_settings->sources(), this);
    m_viewer = new ViewerController(m_library, this);
    m_edit = new EditController(this);
    m_printing = new PrintService(this);
    m_chrome = new WindowChrome(this);

    connect(m_library, &PhotoLibrary::sourcesChanged, this, [this] { m_settings->setSources(m_library->sources()); });
    connect(m_settings, &Settings::themeChanged, this, &App::applyTheme);
    connect(m_settings, &Settings::languageChanged, this, &App::applyLanguage);
    connect(m_viewer, &ViewerController::failed, this, &App::toast);
    connect(m_edit, &EditController::failed, this, &App::toast);
    connect(m_edit, &EditController::saved, m_viewer, &ViewerController::showSaved);
    connect(m_printing, &PrintService::failed, this, &App::toast);
    connect(m_printing, &PrintService::finished, this, [this] { emit toast(tr("Sent to the printer.")); });
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &App::themeChanged);
    connect(m_chrome, &WindowChrome::systemColorsChanged, this, [this] {
        if (const QColor accent = WindowsShell::accentColor(); accent != m_accent) {
            m_accent = accent;
            emit themeChanged();
        }
    });
    m_accent = WindowsShell::accentColor();
    applyTheme();
}

App::~App()
{
    // Work in the background refers to the objects below.
    VideoFile::stop();
    m_deleter.waitForDone();
    QThreadPool::globalInstance()->waitForDone();
    // These use the loader and the library, so they have to go first.
    delete m_edit;
    delete m_viewer;
    delete m_library;
    s_instance = nullptr;
}

App *App::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

QString App::version() const { return QCoreApplication::applicationVersion(); }

bool App::isDark() const { return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark; }

void App::applyTheme()
{
    const QString theme = m_settings->theme();
    auto *hints = QGuiApplication::styleHints();
    if (theme == "dark")
        hints->setColorScheme(Qt::ColorScheme::Dark);
    else if (theme == "light")
        hints->setColorScheme(Qt::ColorScheme::Light);
    else
        hints->unsetColorScheme();
    emit themeChanged();
}

QVariantList App::languages()
{
    const auto entry = [](const char *key, const char *name) { return QVariantMap{{"key", key}, {"name", QString::fromUtf8(name)}}; };
    return {entry("de", "Deutsch"), entry("en", "English"), entry("es", "Español"), entry("fr", "Français"),
            entry("pt", "Português"), entry("uk", "Українська"), entry("ja", "日本語")};
}

QString App::languageFor(const QStringList &wanted)
{
    const QVariantList known = languages();
    for (const QString &name : wanted) {
        const QString key = name.section(QRegularExpression("[-_]"), 0, 0);
        if (std::ranges::any_of(known, [&](const QVariant &language) { return language.toMap().value("key") == key; }))
            return key;
    }
    return "en";
}

void App::applyLanguage()
{
    const QLocale system = QLocale::system();
    // Formats of dates say more about the user than the language in which Windows happens to be installed.
    const QString language = languageFor(QStringList{m_settings->language(), system.name()} + system.uiLanguages());
    m_language = language;
    const QLocale usual(language);
    m_locale = system.language() != usual.language() ? usual
        : language == "en" ? system : QLocale(usual.language(), system.territory());
    QLocale::setDefault(m_locale);

    QCoreApplication::removeTranslator(&m_translator);
    QCoreApplication::removeTranslator(&m_qtTranslator);
    if (m_translator.load(QStringLiteral(":/i18n/Frameadow_%1.qm").arg(language)))
        QCoreApplication::installTranslator(&m_translator);
    if (language != "en" && m_qtTranslator.load(language == "pt" ? "qt_pt_BR" : "qt_" + language,
                                                QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        QCoreApplication::installTranslator(&m_qtTranslator);
    if (m_engine)
        m_engine->retranslate();
    emit languageChanged();
}

void App::openFile(const QString &path)
{
    const QFileInfo file(path);
    if (!file.exists()) {
        emit toast(tr("\"%1\" doesn't exist.").arg(QDir::toNativeSeparators(path)));
        return;
    }
    if (file.isDir()) {
        const QStringList images = ViewerController::imagesIn(file.absoluteFilePath());
        if (images.isEmpty()) {
            emit toast(tr("There are no photos or videos in this folder."));
            return;
        }
        m_viewer->openFile(images.first());
    } else {
        m_viewer->openFile(file.absoluteFilePath());
    }
    emit viewerRequested();
}

void App::openUrl(const QUrl &url)
{
    if (url.isLocalFile())
        openFile(url.toLocalFile());
}

bool App::isSupported(const QUrl &url) const
{
    const QString path = url.toLocalFile();
    return url.isLocalFile() && (QFileInfo(path).isDir() || Formats::isSupported(path) || Formats::opensAsVideo(path));
}

void App::openFileDialog()
{
    const QStringList pictures = Formats::nameFilters(Formats::pictures()), videos = Formats::nameFilters(Formats::videos());
    const QStringList filters{tr("Photos and videos") + " (" + (pictures + videos).join(u' ') + ")",
                              tr("Photos") + " (" + pictures.join(u' ') + ")",
                              tr("Videos") + " (" + videos.join(u' ') + ")", tr("All files") + " (*)"};
    const QString path = QFileDialog::getOpenFileName(
        nullptr, tr("Open file"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), filters.join(";;"));
    if (!path.isEmpty())
        openFile(path);
}

QString App::pickFolder()
{
    return QFileDialog::getExistingDirectory(nullptr, tr("Choose a folder"),
                                             QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
}

void App::deleteFiles(const QStringList &paths)
{
    runDeletion(paths, &FileOps::moveToTrash);
}

void App::deletePermanently(const QStringList &paths)
{
    runDeletion(paths, &FileOps::deletePermanently);
}

void App::runDeletion(const QStringList &paths, FileOps::Deletion (*remove)(const QStringList &))
{
    if (paths.isEmpty())
        return;
    m_viewer->finishWriting(); // a pending rotation would bring the file back
    m_viewer->takeFile(paths);
    // A single photo goes at once, so that the next one is there for the next key press.
    if (paths.size() == 1) {
        finishDeletion(remove(paths));
        return;
    }
    m_deleter.start([this, paths, remove] {
        const FileOps::Deletion result = remove(paths);
        QMetaObject::invokeMethod(this, [this, result] { finishDeletion(result); }, Qt::QueuedConnection);
    });
}

void App::finishDeletion(const FileOps::Deletion &result)
{
    for (const QString &path : result.removed)
        m_loader->invalidate(path);
    m_library->filesRemoved(result.removed);
    m_viewer->filesRemoved(result.removed);
    m_viewer->returnFile();
    if (result.failed.size() == 1)
        emit toast(tr("Couldn't delete \"%1\".").arg(QFileInfo(result.failed.first()).fileName()));
    else if (!result.failed.isEmpty())
        emit toast(tr("%n file(s) couldn't be deleted.", nullptr, int(result.failed.size())));
    if (!result.withoutBin.isEmpty())
        emit permanentDeletionNeeded(result.withoutBin);
}

void App::copy(const QStringList &paths)
{
    if (paths.isEmpty())
        return;
    auto *data = new QMimeData;
    QList<QUrl> urls;
    for (const QString &path : paths)
        urls << QUrl::fromLocalFile(path);
    data->setUrls(urls);
    if (paths.size() == 1) {
        // Programs that paste pictures rather than files get the decoded photo.
        if (const DecodedImage image = m_loader->cached(paths.first()); !image.isNull())
            data->setImageData(image.image);
    }
    QGuiApplication::clipboard()->setMimeData(data);
    emit toast(tr("Copied to the clipboard."));
}

void App::share(const QStringList &paths)
{
    if (paths.isEmpty())
        return;
    const QString title = paths.size() == 1 ? QFileInfo(paths.first()).fileName()
                                            : tr("%n file(s)", nullptr, int(paths.size()));
    if (!WindowsShell::share(QGuiApplication::focusWindow(), paths, title))
        emit toast(tr("Sharing isn't available."));
}

void App::openWith(const QString &path)
{
    // The dialog runs its own event loop; let the menu close first.
    QMetaObject::invokeMethod(this, [this, path] {
        if (!WindowsShell::openWith(QGuiApplication::focusWindow(), path))
            emit toast(tr("Windows couldn't open this file."));
    }, Qt::QueuedConnection);
}

void App::showInFolder(const QString &path)
{
    if (!WindowsShell::showInFolder(path))
        emit toast(tr("Windows couldn't open this folder."));
}

void App::openInMaps(const QString &coordinates)
{
    const QStringList parts = coordinates.split(QStringLiteral(", "));
    if (parts.size() == 2)
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://www.openstreetmap.org/?mlat=%1&mlon=%2#map=15/%1/%2")
                                           .arg(parts[0], parts[1])));
}

void App::showLicenses()
{
    const QString file = QCoreApplication::applicationDirPath() + "/licenses/README.txt";
    if (!QFileInfo::exists(file) || !QDesktopServices::openUrl(QUrl::fromLocalFile(file)))
        emit toast(tr("Couldn't open \"%1\".").arg(QDir::toNativeSeparators(file)));
}

std::function<QImage()> App::pictureOf(const QString &path) const
{
    return [path, shown = m_loader->cached(path).image] { return shown.isNull() ? ImageDecoder::decode(path).image : shown; };
}

void App::withCommonFormat(const QString &path, const QString &copyName, const std::function<void(const QString &)> &use)
{
    static const QSet<QString> common{"jpg", "jpeg", "jpe", "jfif", "png", "bmp"};
    if (common.contains(QFileInfo(path).suffix().toLower())) {
        use(path);
        return;
    }
    QThreadPool::globalInstance()->start([this, path, target = QDir(m_dataFolder).absoluteFilePath(copyName), use,
                                          picture = pictureOf(path)] {
        const FileOps::Result result = FileOps::save(picture(), target, path);
        QMetaObject::invokeMethod(this, [use, file = result.ok ? WindowsShell::realPath(target) : path] { use(file); },
                                  Qt::QueuedConnection);
    });
}

void App::setWallpaper(const QString &path)
{
    withCommonFormat(path, "wallpaper.jpg", [this](const QString &file) {
        emit toast(WindowsShell::setWallpaper(file) ? tr("Set as your desktop background.")
                                                    : tr("The background couldn't be changed."));
    });
}

void App::setLockScreen(const QString &path)
{
    withCommonFormat(path, "lockscreen.jpg", [this](const QString &file) {
        WindowsShell::setLockScreen(file, [this](bool ok) {
            emit toast(ok ? tr("Set as your lock screen.") : tr("The lock screen couldn't be changed."));
        });
    });
}

void App::fileWritten(const FileOps::Result &result)
{
    if (result.ok)
        m_library->fileChanged(result.path);
    emit toast(result.ok ? tr("Saved to %1").arg(QDir::toNativeSeparators(result.path)) : result.error);
}

void App::saveAs(const QString &path)
{
    const QString source = QFileInfo(path).suffix().toLower();
    const bool video = Formats::opensAsVideo(path);
    QStringList filters;
    if (!source.isEmpty() && !Formats::isWritable(path))
        filters << tr("Original format") + " (*." + source + ")";
    else if (video) // for a photo the dialog would complete a name with the suffix of the next file type
        filters << tr("All files") + " (*)";
    if (!video)
        filters << "JPEG (*.jpg *.jpeg)" << "PNG (*.png)" << "BMP (*.bmp)" << "TIFF (*.tif *.tiff)" << "WebP (*.webp)";
    QString selected = filters.value(0);
    for (const QString &filter : std::as_const(filters)) {
        if (!source.isEmpty() && filter.contains("*." + source))
            selected = filter;
    }
    const QString chosen = QFileDialog::getSaveFileName(nullptr, tr("Save as"), path, filters.join(";;"), &selected);
    const QString target = withSuffix(chosen, selected);
    if (target.isEmpty() || QFileInfo(target) == QFileInfo(path))
        return;

    const bool sameFormat = video || QFileInfo(target).suffix().compare(source, Qt::CaseInsensitive) == 0
        || (Formats::isJpeg(target) && Formats::isJpeg(path));
    QThreadPool::globalInstance()->start([this, path, target, sameFormat, picture = pictureOf(path)] {
        const FileOps::Result result = sameFormat ? FileOps::copy(path, target) : FileOps::save(picture(), target, path);
        QMetaObject::invokeMethod(this, [this, result] { fileWritten(result); }, Qt::QueuedConnection);
    });
}

void App::resizeCopy(const QString &path, int width, int height, int quality, const QString &wantedTarget)
{
    QString target = wantedTarget;
    if (target.isEmpty()) {
        const QFileInfo file(path);
        const QString suffix = Formats::isWritable(path) ? file.suffix() : QStringLiteral("jpg");
        const QString suggestion = file.dir().filePath(
            QStringLiteral("%1 (%2 × %3).%4").arg(file.completeBaseName()).arg(width).arg(height).arg(suffix));
        const QString filter = QStringLiteral("%1 (*.%2)").arg(suffix.toUpper(), suffix);
        target = withSuffix(QFileDialog::getSaveFileName(nullptr, tr("Save resized copy"), suggestion, filter), filter);
        if (target.isEmpty())
            return;
    }
    QThreadPool::globalInstance()->start([this, path, target, size = QSize(width, height), quality, picture = pictureOf(path)] {
        const QImage image = picture();
        const FileOps::Result result = image.isNull()
            ? FileOps::Result{false, {}, tr("Couldn't open \"%1\".").arg(QFileInfo(path).fileName())}
            : FileOps::save(image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation), target, path, quality);
        QMetaObject::invokeMethod(this, [this, result] { fileWritten(result); }, Qt::QueuedConnection);
    });
}

void App::registerFileTypes()
{
    if (WindowsShell::registerFileTypes())
        WindowsShell::openDefaultAppsSettings();
    else
        emit toast(tr("The file types couldn't be registered."));
}

void App::keepDisplayOn(bool on) { WindowsShell::keepDisplayOn(on); }

QString App::thumbnail(const QString &path) const
{
    return ThumbnailProvider::url(path, QFileInfo(path).lastModified().toMSecsSinceEpoch(), 288);
}

QString App::timeText(qreal milliseconds) const { return VideoFile::timeText(qint64(milliseconds)); }

void App::saveWindow() { m_settings->setWindowPlacement(m_chrome->savePlacement()); }
