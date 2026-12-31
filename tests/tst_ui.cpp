#include "samples.h"

#include "app/App.h"
#include "core/ImageDecoder.h"
#include "core/ImageLoader.h"
#include "core/Thumbnailer.h"
#include "edit/InkItem.h"
#include "library/PhotoGridModel.h"
#include "viewer/PhotoView.h"

#include <QAbstractNativeEventFilter>
#include <QApplication>
#include <QAudioOutput>
#include <QImageReader>
#include <QMediaMetaData>
#include <QMediaPlayer>
#include <QMimeData>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QStyleHints>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QThreadPool>
#include <QtQml/QQmlExtensionPlugin>
#include <QtTest>
#include <QtGui/qpa/qplatformdrag.h>
#include <QtGui/qpa/qwindowsysteminterface.h>

#include <windows.h>

Q_IMPORT_QML_PLUGIN(FrameadowPlugin)

// The tests run side by side. A window that opens in another one mustn't take away the keyboard in the middle
// of whatever is being tested.
struct FocusKeeper : QAbstractNativeEventFilter
{
    bool nativeEventFilter(const QByteArray &, void *message, qintptr *) override
    {
        return static_cast<const MSG *>(message)->message == WM_KILLFOCUS;
    }
};

// Drives the real window with synthetic input. Set FRAMEADOW_SHOTS to a folder to keep a picture of
// every page that the tests visit.
class UiTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();

    void collectionIsIndexed();
    void tileSizesAndScrolling();
    void searchFilters();
    void openAndBrowse();
    void zoomAndPan();
    void rotationIsSaved();
    void favoritesAndAlbums();
    void selection();
    void folders();
    void infoPaneAndRename();
    void nameFieldBelongsToItsPhoto();
    void photosOutsideTheSources();
    void gridKeepsItsPlace();
    void changesFromOtherPrograms();
    void deletingWithoutRecycleBin();
    void menusAndDialogs();
    void slideshow();
    void slideshowWithTwoPhotos();
    void unsavedEditsAreKept();
    void severalPages();
    void nativeDialogs();
    void cropAndSaveCopy();
    void filtersAndAdjustments();
    void drawing();
    void specialFiles();
    void settingsPage();
    void lightTheme();
    void smallWindow();
    void languages_data();
    void languages();
    void fullScreenAndMaximize();
    void textIsNeverMarkup();
    void turnedOnTheScreenOnly();
    void doubleClickWhileZooming();
    void deleteMovesToTheNextPhoto();
    void videoPlays();
    void videoControls();
    void videoKeys();
    void videoFilesCanBeChanged();
    void videoWithoutLength();
    void videoStandingStill();
    void brokenVideo();
    void videosAmongPhotos();
    void slideshowWithVideos();
    void videoIsTurned();
    void storeScreenshots_data();
    void storeScreenshots();
    void noWarnings();

private:
    QString photo(const QString &name) const { return QDir(m_photos.path()).filePath(name); }
    template<typename Visit>
    static void walk(QQuickItem *item, Visit visit)
    {
        if (!item->isVisible())
            return;
        visit(item);
        for (QQuickItem *child : item->childItems())
            walk(child, visit);
    }
    // Last match wins: popups are above the page in the item tree.
    QQuickItem *button(const QString &text) const
    {
        QQuickItem *found = nullptr;
        walk(m_window->contentItem()->window()->contentItem(), [&](QQuickItem *item) {
            if (item->inherits("QQuickAbstractButton") && item->isEnabled() && item->property("text") == text)
                found = item;
        });
        return found;
    }
    QList<QQuickItem *> ofType(const char *type) const
    {
        QList<QQuickItem *> result;
        walk(m_window->contentItem(), [&](QQuickItem *item) {
            if (item->inherits(type) || QByteArray(item->metaObject()->className()).startsWith(type))
                result << item;
        });
        return result;
    }
    PhotoView *view() const
    {
        for (QQuickItem *item : ofType("PhotoView")) {
            if (item->property("source") == App::instance()->viewer()->path() && item->width() > 200)
                return static_cast<PhotoView *>(item);
        }
        return nullptr;
    }
    QQuickItem *videoView() const
    {
        const QList<QQuickItem *> found = ofType("VideoView");
        return found.isEmpty() ? nullptr : found.last();
    }
    QMediaPlayer *player() const
    {
        QQuickItem *view = videoView();
        return view ? view->property("player").value<QMediaPlayer *>() : nullptr;
    }
    bool showVideo(const QString &path)
    {
        App::instance()->openFile(path);
        return QTest::qWaitFor([&] {
            return player() && player()->source() == QUrl::fromLocalFile(path)
                && player()->playbackState() == QMediaPlayer::PlayingState && player()->position() > 100;
        }, 8000);
    }
    // Which moment of a sample film is on the screen, from 0 to 1.
    double shownMoment()
    {
        const QImage window = m_window->grabWindow();
        const QPoint point = (videoView()->mapToScene({videoView()->width() / 2, videoView()->height() * 0.4})
                              * m_window->devicePixelRatio()).toPoint();
        return window.pixelColor(point).hsvHueF() * 1.5;
    }
    // A file that is being played can't be deleted, so the viewer is closed first.
    struct FilmFolder : QTemporaryDir
    {
        QQuickWindow *window;
        explicit FilmFolder(QQuickWindow *window) : window(window) {}
        ~FilmFolder() { QMetaObject::invokeMethod(window, "showShell"); }
    };
    static QPoint center(QQuickItem *item) { return item->mapToScene(item->boundingRect().center()).toPoint(); }
    void clickAt(const QPoint &position, Qt::KeyboardModifiers modifiers = {}, Qt::MouseButton which = Qt::LeftButton)
    {
        QTest::mouseMove(m_window, position);
        QTest::mouseClick(m_window, which, modifiers, position);
    }
    void nextFrame()
    {
        QEventLoop loop;
        connect(m_window, &QQuickWindow::frameSwapped, &loop, &QEventLoop::quit, Qt::QueuedConnection);
        QTimer::singleShot(200, &loop, &QEventLoop::quit);
        m_window->update();
        loop.exec();
    }
    // Waits for an item that has stopped moving, otherwise a click would land next to it. Time alone says
    // nothing about that: while the computer is busy an animation may not get any further for a while.
    QQuickItem *settled(const std::function<QQuickItem *()> &find)
    {
        QQuickItem *item = nullptr;
        QRectF last;
        int still = 0;
        const bool found = QTest::qWaitFor([&] {
            nextFrame();
            QTest::qWait(10);
            item = find();
            const QRectF place = item ? item->mapRectToScene(item->boundingRect()) : QRectF();
            still = item && place == last ? still + 1 : 0;
            last = place;
            return still >= 3;
        }, 5000);
        return found ? item : nullptr;
    }
    bool click(const QString &text)
    {
        QQuickItem *item = settled([&] { return button(text); });
        if (!item) {
            static int number = 0;
            const QString picture = QDir::temp().filePath(
                QStringLiteral("tst_ui failed %1-%2.png").arg(QCoreApplication::applicationPid()).arg(++number));
            m_window->grabWindow().save(picture);
            qWarning() << "No button" << text << "in" << picture;
            return false;
        }
        clickAt(center(item));
        QTest::qWait(30);
        return true;
    }
    // Shortcuts need an active window. Pretending that it is lets the tests run side by side, or while
    // somebody works in another program.
    void activate()
    {
        if (QGuiApplication::focusWindow() != m_window)
            QWindowSystemInterface::handleFocusWindowChanged<QWindowSystemInterface::SynchronousDelivery>(m_window);
    }
    void key(int key, Qt::KeyboardModifiers modifiers = {})
    {
        activate();
        QTest::keyClick(m_window, Qt::Key(key), modifiers);
    }
    void wheel(const QPoint &position, int delta, Qt::KeyboardModifiers modifiers = {})
    {
        QTest::wheelEvent(m_window, position, {0, delta}, {}, modifiers);
    }
    void drag(const QPoint &from, const QPoint &to)
    {
        QTest::mouseMove(m_window, from);
        QTest::mousePress(m_window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 8; ++i) {
            QTest::mouseMove(m_window, from + (to - from) * i / 8);
            QTest::qWait(8);
        }
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, to);
    }
    void shot(const QString &name)
    {
        const QString folder = qEnvironmentVariable("FRAMEADOW_SHOTS");
        if (folder.isEmpty())
            return;
        QTest::qWait(250);
        QVERIFY(m_window->grabWindow().save(QDir(folder).filePath(name + ".png")));
    }
    // Drops a file from another program onto the page; false when the page refuses it.
    bool drop(const QString &path)
    {
        QMimeData data;
        data.setUrls({QUrl::fromLocalFile(path)});
        const QPoint position = m_window->contentItem()->boundingRect().center().toPoint();
        const bool accepted = QWindowSystemInterface::handleDrag(m_window, &data, position, Qt::CopyAction,
                                                                 Qt::LeftButton, {}).isAccepted();
        if (accepted)
            QWindowSystemInterface::handleDrop(m_window, &data, position, Qt::CopyAction, Qt::LeftButton, {});
        else
            QWindowSystemInterface::handleDrag(m_window, nullptr, {}, Qt::IgnoreAction, {}, {});
        return accepted;
    }
    bool showViewer(const QString &path)
    {
        App::instance()->openFile(path);
        return QTest::qWaitFor([&] { return view() && view()->status() == PhotoView::Ready; }, 8000);
    }
    // Deletes a new file, which may still be read for its thumbnail.
    static bool removed(const QString &path)
    {
        return QTest::qWaitFor([&] { return QFile::remove(path); }, 3000);
    }
    bool saved(const std::function<bool()> &trigger)
    {
        QSignalSpy spy(App::instance()->edit(), &EditController::saved);
        QSignalSpy failure(App::instance()->edit(), &EditController::failed);
        if (!trigger() || (spy.isEmpty() && !spy.wait(10000)))
            return false;
        m_savedPath = spy.first().first().toString();
        return failure.isEmpty();
    }

    QTemporaryDir m_photos, m_data;
    std::unique_ptr<App> m_app;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    QString m_savedPath;
    static inline QStringList s_warnings;
    static inline QtMessageHandler s_previous = nullptr;
};

void UiTest::initTestCase()
{
    s_previous = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &context, const QString &text) {
        if (type != QtDebugMsg && type != QtInfoMsg && text.contains(".qml"))
            s_warnings << text;
        s_previous(type, context, text);
    });
    Samples::createCollection(m_photos.path());
    {
        QSettings settings(m_data.filePath("settings.ini"), QSettings::IniFormat);
        settings.setValue("sources", QStringList{QDir(m_photos.path()).canonicalPath()});
        settings.setValue("language", "en");
        settings.setValue("theme", "dark");
    }
    m_app = std::make_unique<App>(m_data.path());
    m_engine = std::make_unique<QQmlApplicationEngine>();
    m_app->setEngine(m_engine.get());
    m_engine->addImageProvider("thumb", new ThumbnailProvider);
    m_engine->loadFromModule("Frameadow", "Main");
    QVERIFY(!m_engine->rootObjects().isEmpty());
    m_window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().constFirst());
    m_app->chrome()->attach(m_window);
    m_app->chrome()->show({});
    QVERIFY(QTest::qWaitForWindowExposed(m_window));
    m_window->requestActivate();
    QTRY_VERIFY(m_app->library()->isReady());
}

void UiTest::cleanupTestCase()
{
    // Leaving the program with unsaved edits asks first.
    QVERIFY(showViewer(photo("IMG_1.jpg")));
    key(Qt::Key_E, Qt::ControlModifier);
    QTRY_VERIFY(!m_app->edit()->resultImage().isNull());
    m_app->edit()->setFilter(3);
    m_window->close();
    QVERIFY(m_window->isVisible());
    QVERIFY(click("Discard"));
    QTRY_VERIFY(!m_window->isVisible());

    // Work that is still running is finished before the program ends.
    m_app->resizeCopy(photo("IMG_1.jpg"), 6000, 4000, 90, photo("late.jpg"));
    m_engine.reset();
    m_app.reset();
    QCOMPARE(ImageDecoder::readSize(photo("late.jpg")), QSize(6000, 4000));
}

void UiTest::init()
{
    // Every test starts on the collection page.
    activate();
    // A failed test may leave a dialog open, which would block all the others.
    for (int i = 0; i < 4 && !ofType("QQuickPopupItem").isEmpty(); ++i) {
        key(Qt::Key_Escape);
        QTest::qWait(250);
    }
    if (m_window->property("slideshow").toBool())
        key(Qt::Key_Escape);
    if (m_window->property("editing").toBool())
        QMetaObject::invokeMethod(m_window, "closeEditor");
    if (m_window->property("viewing").toBool())
        QMetaObject::invokeMethod(m_window, "showShell");
    QTRY_VERIFY(!m_window->property("viewing").toBool());
    QVERIFY(click("Collection"));
}

void UiTest::collectionIsIndexed()
{
    QCOMPARE(m_app->library()->count(), 24);
    const QList<PhotoInfo> &photos = m_app->library()->photos();
    QCOMPARE(photos.first().name, "IMG_24.jpg"); // newest first, by capture date
    QCOMPARE(photos.last().name, "IMG_1.jpg");
    QCOMPARE(photos.last().size, QSize(1500, 1000));
    QTRY_VERIFY(ofType("PhotoTile").size() >= 8);
    QTest::qWait(600);
    shot("collection");
}

void UiTest::tileSizesAndScrolling()
{
    auto *model = m_engine->rootObjects().first()->findChild<PhotoGridModel *>();
    if (!model)
        model = ofType("PhotoGrid").first()->property("model").value<PhotoGridModel *>();
    QVERIFY(model);
    for (const auto &[name, label] : {std::pair("small", "Small"), {"large", "Large"}, {"medium", "Medium"}}) {
        QVERIFY(click(label));
        QTest::qWait(400);
        // Rows never overlap and never reach beyond the page.
        for (int row = 0; row < model->rowCount(); ++row) {
            const QVariantMap entry = model->row(row);
            QVERIFY(model->rowY(row) + entry["height"].toReal() <= model->rowY(row + 1) + 0.01);
            for (const QVariant &item : entry["items"].toList())
                QVERIFY(item.toMap()["x"].toReal() + item.toMap()["width"].toReal() <= model->width() + 0.5);
        }
        shot(QString("collection-") + name);
    }
    auto *flick = ofType("QQuickFlickable").first();
    for (int i = 0; i < 6; ++i)
        wheel(m_window->contentItem()->boundingRect().center().toPoint(), -120);
    QTRY_VERIFY(flick->property("contentY").toReal() > 300);
    QTest::qWait(400);
    QTRY_VERIFY(ofType("PhotoTile").size() >= 4);
    key(Qt::Key_Home);
    QTRY_COMPARE(flick->property("contentY").toReal(), 0.0);
}

void UiTest::searchFilters()
{
    auto *model = ofType("PhotoGrid").first()->property("model").value<PhotoGridModel *>();
    auto *search = ofType("SearchBox").first();
    search->setProperty("text", "2026");
    QTRY_VERIFY(model->count() > 0 && model->count() < 24);
    search->setProperty("text", "Trip IMG_4");
    QTRY_COMPARE(model->count(), 1);
    search->setProperty("text", "nothing like this");
    QTRY_COMPARE(model->count(), 0);
    shot("search-empty");
    search->setProperty("text", "");
    QTRY_COMPARE(model->count(), 24);
}

void UiTest::openAndBrowse()
{
    ViewerController *viewer = m_app->viewer();
    QCOMPARE(m_window->title(), QString("Frameadow"));
    clickAt(center(ofType("PhotoTile").first()));
    QTRY_VERIFY(m_window->property("viewing").toBool());
    QCOMPARE(viewer->count(), 24);
    QCOMPARE(viewer->index(), 0);
    QTRY_VERIFY(view() && view()->status() == PhotoView::Ready);
    QCOMPARE(m_window->title(), "Frameadow - " + viewer->fileName());
    QTest::qWait(300);
    shot("viewer");

    key(Qt::Key_Right);
    QCOMPARE(viewer->index(), 1);
    QTest::qWait(100);
    shot("viewer-sliding");
    const QPoint middle = m_window->contentItem()->boundingRect().center().toPoint();
    wheel(middle, -120);
    QCOMPARE(viewer->index(), 2);
    wheel(middle, 120);
    QCOMPARE(viewer->index(), 1);
    key(Qt::Key_End);
    QCOMPARE(viewer->index(), 23);
    key(Qt::Key_Right);
    QCOMPARE(viewer->index(), 23);
    key(Qt::Key_Home);
    QCOMPARE(viewer->index(), 0);
    for (int i = 0; i < 10; ++i) // faster than the animation
        key(Qt::Key_Right);
    QCOMPARE(viewer->index(), 10);
    QTRY_VERIFY(view() && view()->status() == PhotoView::Ready);
    QTRY_COMPARE(view()->x(), 0.0);
    QCOMPARE(view()->source(), viewer->path());

    // A click hides the controls, moving the mouse brings them back.
    auto *page = ofType("ViewerPage").first();
    clickAt(middle);
    QTRY_VERIFY(!page->property("barsVisible").toBool());
    shot("viewer-clean");
    QTest::mouseMove(m_window, middle + QPoint(30, 10));
    QTRY_VERIFY(page->property("barsVisible").toBool());

    // Another photo opened from here doesn't change where "back" leads.
    QVERIFY(drop(photo("IMG_3.jpg")));
    QTRY_COMPARE(viewer->path(), QDir::cleanPath(photo("IMG_3.jpg")));
    QTRY_VERIFY(view() && view()->status() == PhotoView::Ready);
    key(Qt::Key_Escape);
    QTRY_VERIFY(!m_window->property("viewing").toBool());
    QVERIFY(m_window->isVisible());
}

void UiTest::zoomAndPan()
{
    QVERIFY(showViewer(photo("IMG_1.jpg")));
    QTRY_COMPARE(m_app->viewer()->count(), 15); // the folder without its sub-folders
    PhotoView *current = view();
    const QPoint middle = center(current);
    QVERIFY(current->isFitted());
    const qreal fit = current->zoom();

    // The point under the pointer stays where it is.
    const QPointF pointer = QPointF(middle) + QPointF(120, 60);
    const auto under = [&] {
        const QRectF rect = current->paintedRect();
        const QPointF local = current->mapFromScene(pointer) - rect.topLeft();
        return QPointF(local.x() / rect.width(), local.y() / rect.height());
    };
    const QPointF before = under();
    for (int i = 0; i < 6; ++i)
        wheel(pointer.toPoint(), 120, Qt::ControlModifier);
    QTRY_VERIFY(qAbs(current->zoom() / fit - qPow(1.25, 6)) < 0.01);
    QVERIFY(QLineF(before, under()).length() < 0.01);
    QVERIFY(!current->isFitted());
    shot("viewer-zoomed");

    const QPointF corner = current->paintedRect().topLeft();
    drag(middle, middle + QPoint(80, 40));
    QTRY_VERIFY(current->paintedRect().x() - corner.x() > 70);
    for (int i = 0; i < 8; ++i)
        drag(middle - QPoint(300, 200), middle + QPoint(300, 200)); // never past the edge
    QTRY_VERIFY(qAbs(current->paintedRect().x()) < 0.01 && qAbs(current->paintedRect().y()) < 0.01);

    key(Qt::Key_0, Qt::ControlModifier);
    QTRY_VERIFY(current->isFitted() && qAbs(current->zoom() - fit) < 1e-6);
    QTest::mouseDClick(m_window, Qt::LeftButton, {}, middle);
    QTRY_VERIFY(!current->isFitted());
    QTest::qWait(250);
    QTest::mouseDClick(m_window, Qt::LeftButton, {}, middle);
    QTRY_VERIFY(current->isFitted());

    QVERIFY(click("Zoom"));
    QTest::qWait(200);
    QVERIFY(click("Zoom in"));
    QTRY_VERIFY(current->zoom() > fit * 1.2);
    shot("zoom-panel");
    key(Qt::Key_Escape);
}

void UiTest::rotationIsSaved()
{
    const QString path = photo("IMG_5.jpg"); // 2400×800
    QVERIFY(showViewer(path));
    QCOMPARE(view()->imageSize(), QSize(2400, 800));
    const QImage original = ImageDecoder::decode(path).image;
    key(Qt::Key_R, Qt::ControlModifier);
    QCOMPARE(view()->imageSize(), QSize(800, 2400));
    QTest::qWait(60);
    shot("viewer-rotating");
    QTRY_COMPARE(JpegExif::read(path).orientation, 6);
    QVERIFY(click("Rotate"));
    QTRY_COMPARE(JpegExif::read(path).orientation, 3);
    QCOMPARE(ImageDecoder::decode(path).image, original.transformed(QTransform().rotate(180)));
    QCOMPARE(view()->imageSize(), QSize(2400, 800));
    QTRY_VERIFY(m_app->library()->find(path));
    QCOMPARE(m_app->library()->find(path)->taken, QDateTime(QDate(2025, 5, 16), QTime(13, 15)).toMSecsSinceEpoch());
}

void UiTest::favoritesAndAlbums()
{
    PhotoLibrary *library = m_app->library();
    QVERIFY(showViewer(photo("IMG_2.jpg")));
    QVERIFY(click("Add to favorites"));
    QVERIFY(library->isFavorite(photo("IMG_2.jpg")));
    QVERIFY(click("Add to"));
    QTest::qWait(200);
    QVERIFY(click("New album"));
    QTest::qWait(300);
    shot("new-album");
    activate();
    for (const char letter : {'S', 'e', 'a'})
        QTest::keyClick(m_window, letter);
    key(Qt::Key_Return);
    QTRY_COMPARE(library->albumSummaries().size(), 1);
    QCOMPARE(library->albumSummaries().first().toMap()["name"].toString(), "Sea");
    QCOMPARE(library->albumSummaries().first().toMap()["count"].toInt(), 1);

    QTest::qWait(300);
    QVERIFY(click("Add to"));
    QTest::qWait(200);
    shot("add-to-menu");
    key(Qt::Key_Escape);
    QTest::qWait(150);
    QVERIFY(click("See all photos"));
    QVERIFY(click("Albums"));
    QTest::qWait(500);
    shot("albums");
    auto tiles = ofType("CoverTile");
    QCOMPARE(tiles.size(), 3); // new, favourites, "Sea"
    clickAt(center(tiles[2]));
    QTRY_COMPARE(ofType("PhotoTile").size(), 1);
    shot("album");
    QVERIFY(click("Back"));
    QTRY_COMPARE(ofType("CoverTile").size(), 3);
    clickAt(center(ofType("CoverTile")[1]));
    QTRY_COMPARE(ofType("PhotoTile").size(), 1);
}

void UiTest::selection()
{
    auto *model = ofType("PhotoGrid").first()->property("model").value<PhotoGridModel *>();
    const auto tiles = ofType("PhotoTile");
    clickAt(center(tiles[0]), Qt::ControlModifier);
    QCOMPARE(model->selectedCount(), 1);
    QVERIFY(!m_window->property("viewing").toBool());
    clickAt(center(ofType("PhotoTile")[2]), Qt::ShiftModifier);
    QCOMPARE(model->selectedCount(), 3);
    QTest::qWait(300);
    shot("selection");
    key(Qt::Key_A, Qt::ControlModifier);
    QCOMPARE(model->selectedCount(), 24);
    key(Qt::Key_Delete);
    QTest::qWait(300);
    shot("delete-many");
    QVERIFY(click("Cancel"));
    QTest::qWait(250);
    QCOMPARE(m_app->library()->count(), 24);
    key(Qt::Key_Escape);
    QTRY_COMPARE(model->selectedCount(), 0);
}

void UiTest::folders()
{
    QVERIFY(click("Folders"));
    QTRY_COMPARE(ofType("CoverTile").size(), 2);
    QTest::qWait(400);
    shot("folders");
    clickAt(center(ofType("CoverTile")[1]));
    QTRY_COMPARE(ofType("CoverTile").size(), 1); // Trip
    QTest::qWait(300);
    shot("folder");
    clickAt(center(ofType("CoverTile")[0]));
    QTRY_COMPARE(ofType("PhotoTile").size(), 6);
    QCOMPARE(ofType("CoverTile").size(), 1); // Day 2
    QVERIFY(click("Back"));
    QVERIFY(click("Back"));
    QTRY_COMPARE(ofType("PhotoTile").size(), 0);
}

void UiTest::infoPaneAndRename()
{
    ViewerController *viewer = m_app->viewer();
    QVERIFY(showViewer(photo("IMG_3.jpg")));
    key(Qt::Key_Return, Qt::AltModifier);
    QTRY_VERIFY2(m_app->settings()->infoPaneOpen(),
                 qPrintable(QDebug::toString(QGuiApplication::focusWindow()) + QDebug::toString(m_window->activeFocusItem())));
    QTRY_COMPARE(viewer->details()["baseName"].toString(), "IMG_3");
    QTRY_COMPARE(viewer->details()["dimensions"].toString(), QString::fromUtf8("1600 × 900"));
    QCOMPARE(viewer->details()["camera"].toString(), "Test Camera X1");
    QCOMPARE(viewer->details()["exposure"].toString(), "1/250 sec   1200 mm   ISO 200");
    QTest::qWait(400);
    shot("info-pane");

    m_app->library()->setFavorite({viewer->path()}, true);
    QVERIFY(viewer->rename("Renamed"));
    QCOMPARE(viewer->fileName(), "Renamed.jpg");
    QVERIFY(QFileInfo::exists(photo("Renamed.jpg")));
    QVERIFY(viewer->isFavorite()); // the mark follows the file
    QVERIFY(!viewer->rename("IMG_1")); // taken
    QVERIFY(!viewer->rename("a/b"));
    QVERIFY(!viewer->rename("con"));
    QVERIFY(viewer->rename("img_3")); // only the case changes
    QCOMPARE(QDir(m_photos.path()).entryList({"img_3.jpg"}, QDir::Files), QStringList("img_3.jpg"));
    QVERIFY(viewer->rename("IMG_3"));
    m_app->library()->setFavorite({viewer->path()}, false);
    key(Qt::Key_Return, Qt::AltModifier);
}

void UiTest::nameFieldBelongsToItsPhoto()
{
    ViewerController *viewer = m_app->viewer();
    const QString path = QDir::cleanPath(photo("IMG_6.jpg"));
    QVERIFY(showViewer(path));
    QTRY_COMPARE(viewer->count(), 15);
    m_app->settings()->setInfoPaneOpen(true);
    QTRY_COMPARE(viewer->details()["baseName"].toString(), "IMG_6");
    QQuickItem *field = settled([&] { return ofType("QQuickTextField").value(0); });
    QVERIFY(field);
    clickAt(center(field));
    QVERIFY(field->hasActiveFocus());
    activate();
    QTest::keyClick(m_window, 'x');
    QVERIFY(field->property("text").toString() != "IMG_6");
    for (const auto pressed : {Qt::Key_Up, Qt::Key_Down, Qt::Key_PageUp, Qt::Key_PageDown, Qt::Key_Home, Qt::Key_Delete})
        key(pressed);
    QTest::qWait(250);
    QCOMPARE(viewer->path(), path);
    QVERIFY(view()->isFitted());
    QVERIFY(ofType("QQuickPopupItem").isEmpty()); // "Delete" removed a letter

    // Moving on drops the text instead of offering it as a name for the next photo.
    wheel(center(view()), -120);
    const QString next = viewer->path();
    QVERIFY(next != path);
    QCOMPARE(field->property("text").toString(), QFileInfo(next).completeBaseName());
    key(Qt::Key_Return);
    QTest::qWait(100);
    QCOMPARE(viewer->path(), next);
    QVERIFY(QFileInfo::exists(path) && QFileInfo::exists(next));

    // Renaming keeps the photo on screen and hands the keyboard back to the viewer.
    QTRY_VERIFY(view() && view()->status() == PhotoView::Ready);
    QVERIFY(settled([&] { return view(); }));
    clickAt(center(field));
    key(Qt::Key_A, Qt::ControlModifier);
    activate();
    for (const char letter : {'S', 'e', 'a', 's', 'i', 'd', 'e'})
        QTest::keyClick(m_window, letter);
    key(Qt::Key_Return);
    QCOMPARE(viewer->fileName(), "Seaside.jpg");
    QVERIFY(QFileInfo::exists(photo("Seaside.jpg")));
    QVERIFY(view());
    QCOMPARE(view()->status(), PhotoView::Ready);
    QVERIFY(viewer->rename(QFileInfo(next).completeBaseName()));
    QTRY_COMPARE(viewer->paths().value(viewer->paths().indexOf(next) - 1), path); // sorted by name again
    key(Qt::Key_Left);
    QCOMPARE(viewer->path(), path);

    // So does a click on the photo.
    QVERIFY(settled([&] { return view(); })); // it slides in
    clickAt(center(field));
    QVERIFY(field->hasActiveFocus());
    clickAt(center(view()));
    QTRY_VERIFY(!field->hasActiveFocus()); // it might have been a double click
    key(Qt::Key_Right);
    QCOMPARE(viewer->path(), next);
    m_app->settings()->setInfoPaneOpen(false);
}

void UiTest::photosOutsideTheSources()
{
    QTemporaryDir elsewhere;
    const QString outside = QDir(elsewhere.path()).filePath("Lake.jpg");
    Samples::writeJpeg(outside, Samples::landscape({600, 400}, 3), QDateTime(QDate(2025, 3, 20), QTime(12, 0)));
    PhotoLibrary *library = m_app->library();
    const QString oldest = photo("IMG_1.jpg"), newest = photo("Trip/IMG_24.jpg"), middle = photo("IMG_2.jpg");
    const auto names = [](const PhotoGridModel &model) {
        QStringList result;
        for (const QString &path : model.paths())
            result << QFileInfo(path).fileName();
        return result;
    };
    PhotoGridModel model;
    model.setWidth(800);
    model.setScope("favorites");
    library->setFavorite(library->favoritePaths(), false);
    const QStringList favorites{oldest, outside, newest};
    library->setFavorite(favorites, true);
    QCOMPARE(names(model), QStringList({"IMG_24.jpg", "Lake.jpg", "IMG_1.jpg"}));

    // Photos show up by date, whatever the order they were added in: every month appears once.
    const qint64 album = library->createAlbum("Mixed", {oldest, newest, outside, middle});
    model.setScope(QString("album:%1").arg(album));
    QCOMPARE(names(model), QStringList({"IMG_24.jpg", "IMG_2.jpg", "Lake.jpg", "IMG_1.jpg"}));
    QCOMPARE(model.timeline().size(), 2);
    model.setQuery("lake");
    QCOMPARE(names(model), QStringList("Lake.jpg"));
    model.setQuery("IMG_2");
    QCOMPARE(names(model), QStringList({"IMG_24.jpg", "IMG_2.jpg"}));
    library->deleteAlbum(album);
    library->setFavorite(favorites, false);
}

void UiTest::gridKeepsItsPlace()
{
    auto *grid = ofType("PhotoGrid").first();
    auto *model = grid->property("model").value<PhotoGridModel *>();
    auto *flick = ofType("QQuickFlickable").first();
    const auto contentY = [&] { return flick->property("contentY").toReal(); };
    QVERIFY(click("Medium"));
    for (int i = 0; i < 5; ++i)
        wheel(m_window->contentItem()->boundingRect().center().toPoint(), -120);
    QTRY_VERIFY(contentY() > 300);
    QTest::qWait(500);
    const auto positions = [&] {
        QHash<QString, qreal> result;
        for (QQuickItem *tile : ofType("PhotoTile"))
            result.insert(tile->property("path").toString(), tile->mapToScene({0, 0}).y());
        return result;
    };
    const auto before = positions();
    const QString added = photo("added.jpg");
    Samples::writeJpeg(added, Samples::landscape({600, 400}, 9), QDateTime(QDate(2026, 11, 1), QTime(12, 0)));
    m_app->library()->fileChanged(added); // a new month at the top
    QCOMPARE(model->count(), 25);
    QTest::qWait(100);
    const auto after = positions();
    int compared = 0;
    for (auto it = before.cbegin(); it != before.cend(); ++it) {
        if (!after.contains(it.key()))
            continue;
        QVERIFY2(qAbs(after[it.key()] - *it) < 1.5,
                 qPrintable(QString("%1: %2 -> %3").arg(it.key()).arg(*it).arg(after[it.key()])));
        ++compared;
    }
    QVERIFY2(compared >= 4, qPrintable(QString("%1 of %2").arg(compared).arg(before.size())));
    QVERIFY(QFile::remove(added));
    m_app->library()->filesRemoved({added});
    QTest::qWait(100);
    QCOMPARE(positions(), before);

    // Fewer photos never leave the view beyond their end.
    key(Qt::Key_End);
    QTest::qWait(100);
    QVERIFY(contentY() > 300);
    auto *search = ofType("SearchBox").first();
    search->setProperty("text", "Trip IMG_4");
    QTRY_COMPARE(ofType("PhotoTile").size(), 1);
    QCOMPARE(contentY(), 0.0);
    search->setProperty("text", "");
    QTRY_COMPARE(model->count(), 24);

    // Keys meant for the search text don't touch the selection.
    model->toggle(photo("IMG_1.jpg"));
    clickAt(center(search));
    activate();
    QTest::keyClick(m_window, 'I');
    key(Qt::Key_A, Qt::ControlModifier);
    key(Qt::Key_Delete);
    QTest::qWait(250);
    QVERIFY(ofType("QQuickPopupItem").isEmpty());
    QVERIFY(model->selectedCount() <= 1);
    search->setProperty("text", "");
    model->clearSelection();
}

void UiTest::changesFromOtherPrograms()
{
    QTemporaryDir folder;
    const QString path = QDir::cleanPath(QDir(folder.path()).filePath("a.jpg"));
    const auto returnToTheWindow = [] { emit qGuiApp->applicationStateChanged(Qt::ApplicationActive); };
    Samples::writeJpeg(path, Samples::landscape({600, 400}, 1));
    QVERIFY(showViewer(path));
    QSignalSpy replaced(m_app->viewer(), &ViewerController::contentReplaced);
    QTest::qWait(700);
    QVERIFY(replaced.isEmpty()); // opening a photo doesn't load it twice
    Samples::writeJpeg(path, Samples::landscape({500, 800}, 2));
    returnToTheWindow();
    QTRY_COMPARE(view() ? view()->imageSize() : QSize(), QSize(500, 800));

    m_app->viewer()->openList({path}, path);
    QTRY_COMPARE(view() ? view()->status() : PhotoView::Null, PhotoView::Ready);
    Samples::writeJpeg(path, Samples::landscape({300, 200}, 3));
    returnToTheWindow();
    QTRY_COMPARE(view() ? view()->imageSize() : QSize(), QSize(300, 200));
}

void UiTest::deletingWithoutRecycleBin()
{
    QTemporaryDir folder;
    QStringList local, paths;
    for (int i = 0; i < 4; ++i) {
        local << QDir(folder.path()).filePath(QString("%1.jpg").arg(i));
        Samples::writeJpeg(local.last(), Samples::landscape({300, 200}, i));
        paths << QDir::cleanPath(Samples::networkPath(local.last()));
    }
    if (!QFileInfo::exists(paths.first()))
        QSKIP("The administrative share isn't available.");
    ViewerController *viewer = m_app->viewer();
    m_app->openFile(paths.first());
    QTRY_COMPARE(viewer->count(), 4);
    QTRY_VERIFY(view() && view()->status() == PhotoView::Ready);
    key(Qt::Key_Delete);
    QTest::qWait(250);
    QVERIFY(click("Delete"));
    QTest::qWait(400);
    shot("delete-for-good");
    key(Qt::Key_Return); // pressed twice by accident, it deletes nothing
    QTest::qWait(250);
    QVERIFY(ofType("QQuickPopupItem").isEmpty());
    QVERIFY(QFileInfo::exists(local.first()));
    QCOMPARE(viewer->path(), paths.first());

    key(Qt::Key_Delete);
    QTest::qWait(250);
    QVERIFY(click("Delete"));
    QTest::qWait(400);
    QVERIFY(click("Delete"));
    QTRY_VERIFY(!QFileInfo::exists(local.first()));
    QCOMPARE(viewer->path(), paths[1]);
    QCOMPARE(viewer->count(), 3);
    QTest::qWait(300);

    // Several at once are deleted in the background.
    m_app->deletePermanently({paths[1], paths[3]});
    QTRY_COMPARE(viewer->paths(), QStringList(paths[2]));
    QCOMPARE(viewer->path(), paths[2]);
    QVERIFY(!QFileInfo::exists(local[1]) && QFileInfo::exists(local[2]) && !QFileInfo::exists(local[3]));
}

void UiTest::menusAndDialogs()
{
    QVERIFY(showViewer(photo("IMG_1.jpg")));
    QVERIFY(click("See more"));
    QTest::qWait(250);
    shot("menu-more");
    QVERIFY(click("Set as"));
    QTest::qWait(300);
    shot("menu-set-as");
    QVERIFY(button("Set as lock screen"));
    key(Qt::Key_Escape);
    key(Qt::Key_Escape);
    QTest::qWait(200);
    QVERIFY(m_window->property("viewing").toBool());

    clickAt(center(view()), {}, Qt::RightButton);
    QTest::qWait(250);
    shot("menu-context");
    QVERIFY(click("Resize"));
    QTest::qWait(300);
    shot("resize");
    QVERIFY(click("Define custom dimensions"));
    QTest::qWait(200);
    shot("resize-custom");
    QVERIFY(click("Cancel"));
    QTest::qWait(250);

    QVERIFY(click("Edit & Create"));
    QTest::qWait(250);
    shot("menu-edit");
    key(Qt::Key_Escape);
    QTest::qWait(150);
    key(Qt::Key_P, Qt::ControlModifier);
    QTest::qWait(700);
    shot("print");
    QVERIFY(click("Cancel"));
    QTest::qWait(250);
    key(Qt::Key_Delete);
    QTest::qWait(300);
    shot("delete");
    // A choice only counts once the dialog has been confirmed.
    QVERIFY(click("Don't ask me again"));
    QVERIFY(button("Don't ask me again")->property("checked").toBool());
    QVERIFY(click("Cancel"));
    QTest::qWait(250);
    QVERIFY(QFileInfo::exists(photo("IMG_1.jpg")));
    QVERIFY(m_app->settings()->confirmDelete());
    key(Qt::Key_Delete);
    QTest::qWait(300);
    QVERIFY(!button("Don't ask me again")->property("checked").toBool());
    QVERIFY(click("Cancel"));
    QTest::qWait(250);

    QSignalSpy toast(m_app.get(), &App::toast);
    m_app->resizeCopy(photo("IMG_1.jpg"), 300, 200, 90, photo("small.jpg"));
    QVERIFY(toast.wait());
    QCOMPARE(ImageDecoder::readSize(photo("small.jpg")), QSize(300, 200));
    QCOMPARE(JpegExif::read(photo("small.jpg")).taken.date(), QDate(2025, 3, 5));
    QVERIFY(QFile::remove(photo("small.jpg")));
    m_app->library()->filesRemoved({photo("small.jpg")});
}

void UiTest::slideshow()
{
    m_app->settings()->setSlideshowSeconds(2);
    QVERIFY(showViewer(photo("IMG_1.jpg")));
    QTRY_COMPARE(m_app->viewer()->count(), 15);
    const int start = m_app->viewer()->index();
    key(Qt::Key_F5);
    QTRY_VERIFY(m_window->property("slideshow").toBool());
    QTRY_COMPARE(m_window->visibility(), QWindow::FullScreen);
    auto *page = ofType("SlideshowPage").first();
    QCOMPARE(page->property("index").toInt(), start);
    QTRY_COMPARE_WITH_TIMEOUT(page->property("index").toInt(), start + 1, 5000);
    QTest::qWait(400);
    shot("slideshow");
    key(Qt::Key_Escape);
    QTRY_VERIFY(!m_window->property("slideshow").toBool());
    QTRY_VERIFY(m_window->visibility() != QWindow::FullScreen);
    QCOMPARE(m_app->viewer()->index(), start + 1); // stays on the last slide
}

void UiTest::slideshowWithTwoPhotos()
{
    QTemporaryDir folder;
    for (const char *name : {"a.jpg", "b.jpg"})
        Samples::writeJpeg(QDir(folder.path()).filePath(name), Samples::landscape({600, 400}, name[0]));
    m_app->settings()->setSlideshowSeconds(2);
    QVERIFY(showViewer(QDir(folder.path()).filePath("a.jpg")));
    QTRY_COMPARE(m_app->viewer()->count(), 2);
    key(Qt::Key_F5);
    QTRY_VERIFY(m_window->property("slideshow").toBool());
    auto *page = ofType("SlideshowPage").first();
    // The third slide is the first photo again, which is still loaded.
    for (const int index : {1, 0, 1})
        QTRY_COMPARE_WITH_TIMEOUT(page->property("index").toInt(), index, 4000);
    key(Qt::Key_Escape);
    QTRY_VERIFY(!m_window->property("slideshow").toBool());
    QTRY_VERIFY(m_window->visibility() != QWindow::FullScreen);
}

void UiTest::unsavedEditsAreKept()
{
    const QString path = QDir::cleanPath(photo("IMG_13.jpg"));
    QVERIFY(showViewer(path));
    key(Qt::Key_E, Qt::ControlModifier);
    QTRY_VERIFY(!m_app->edit()->resultImage().isNull());
    m_app->edit()->setFilter(3);
    QVERIFY(!drop(photo("IMG_1.jpg")));
    QCOMPARE(m_app->viewer()->path(), path);
    QVERIFY(m_app->edit()->isModified());

    m_window->close();
    QVERIFY(m_window->isVisible());
    QTest::qWait(300);
    QVERIFY(click("Cancel"));
    QTest::qWait(300);
    QVERIFY(m_window->isVisible());
    QVERIFY(m_window->property("editing").toBool());
    QVERIFY(m_app->edit()->isModified());
    // Without closing the window this time.
    key(Qt::Key_Escape);
    QTest::qWait(300);
    QVERIFY(click("Discard"));
    QTRY_VERIFY(!m_window->property("editing").toBool());
    QVERIFY(m_window->isVisible());
}

void UiTest::severalPages()
{
    QTemporaryDir folder;
    const QString path = QDir::cleanPath(QDir(folder.path()).filePath("scan.tif"));
    const QByteArray data = Samples::twoPageTiff(Samples::landscape({600, 400}, 4));
    const auto contents = [&] {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(data);
    }
    QVERIFY(showViewer(path));
    QSignalSpy toast(m_app.get(), &App::toast);
    QVERIFY(click("Rotate"));
    QTRY_COMPARE(toast.size(), 1); // refused with an explanation, and turned back
    QTRY_COMPARE(view() ? view()->imageSize() : QSize(), QSize(600, 400));
    QTRY_COMPARE(view()->status(), PhotoView::Ready);
    key(Qt::Key_E, Qt::ControlModifier);
    QTRY_VERIFY(!m_app->edit()->resultImage().isNull());
    QVERIFY(!m_app->edit()->isOverwritable());
    m_app->edit()->setFilter(3);
    QVERIFY(saved([&] { m_app->edit()->save(false); return true; }));
    QCOMPARE(QFileInfo(m_savedPath).fileName(), "scan (2).tif");
    QCOMPARE(contents(), data);
    // Whatever still reads the copy would keep the folder from being removed.
    QTRY_VERIFY(view() && view()->status() == PhotoView::Ready);
    QThreadPool::globalInstance()->waitForDone();
}

void UiTest::nativeDialogs()
{
    const auto window = HWND(m_window->winId());
    // Answers the next dialog: confirms it with the given name or cancels it. Returns its owner.
    const auto answer = [&](const QString &name, const auto &openDialog) {
        HWND owner = nullptr;
        bool named = false;
        int ticks = 0;
        QTimer timer;
        connect(&timer, &QTimer::timeout, this, [&] {
            HWND dialog = nullptr;
            while ((dialog = FindWindowExW(nullptr, dialog, L"#32770", nullptr))) {
                DWORD process = 0;
                GetWindowThreadProcessId(dialog, &process);
                if (process == GetCurrentProcessId() && IsWindowVisible(dialog))
                    break;
            }
            if (!dialog || ++ticks < 5)
                return;
            owner = GetWindow(dialog, GW_OWNER);
            if (!name.isEmpty() && !named) {
                EnumChildWindows(dialog, [](HWND child, LPARAM data) -> BOOL {
                    wchar_t type[32] = {};
                    GetClassNameW(child, type, 32);
                    if (wcscmp(type, L"Edit") || !IsWindowVisible(child))
                        return TRUE;
                    SendMessageW(child, WM_SETTEXT, 0, LPARAM(reinterpret_cast<const QString *>(data)->utf16()));
                    return FALSE;
                }, LPARAM(&name));
                named = true;
                return;
            }
            PostMessageW(dialog, WM_COMMAND, name.isEmpty() || ticks > 40 ? IDCANCEL : IDOK, 0);
        });
        timer.start(50);
        activate();
        openDialog();
        return owner;
    };
    QCOMPARE(answer({}, [&] { m_app->openFileDialog(); }), window);
    QCOMPARE(answer({}, [&] { m_app->pickFolder(); }), window);

    // The chosen file type completes a name typed without a suffix.
    QSignalSpy toast(m_app.get(), &App::toast);
    const QString typed = QDir::toNativeSeparators(photo("typed"));
    QCOMPARE(answer(typed, [&] { m_app->saveAs(photo("IMG_1.jpg")); }), window);
    QTRY_COMPARE(toast.size(), 1);
    QVERIFY2(QFileInfo::exists(typed + ".jpg"), qPrintable(toast.first().first().toString()));
    QVERIFY(removed(typed + ".jpg"));
    m_app->library()->filesRemoved({photo("typed.jpg")});

    // For a photo that has no suffix itself the first type is offered, not the last one.
    QVERIFY(QFile::copy(photo("IMG_1.jpg"), photo("plain")));
    toast.clear();
    QCOMPARE(answer(typed, [&] { m_app->saveAs(photo("plain")); }), window);
    QTRY_COMPARE(toast.size(), 1);
    QCOMPARE(QImageReader(typed + ".jpg").format(), QByteArray("jpeg"));
    QVERIFY(removed(typed + ".jpg"));
    m_app->library()->filesRemoved({photo("typed.jpg")});
    QVERIFY(removed(photo("plain")));
}

void UiTest::cropAndSaveCopy()
{
    const QString path = photo("IMG_9.jpg"); // 1200×1200
    QVERIFY(showViewer(path));
    EditController *edit = m_app->edit();
    QVERIFY(click("Crop"));
    QTRY_VERIFY(!edit->cropImage().isNull());
    QTest::qWait(300);
    shot("crop");
    QVERIFY(!edit->isModified());

    // Pull the bottom right corner inwards.
    auto *stage = ofType("CropStage").first();
    const qreal zoom = stage->property("zoom").toReal();
    const QPointF corner(stage->width() / 2 + 600 * zoom, stage->height() / 2 + 600 * zoom);
    const QPoint from = stage->mapToScene(corner).toPoint();
    // The handle comes back to the pointer after it was stopped by the edge of the picture.
    QTest::mouseMove(m_window, from);
    QTest::mousePress(m_window, Qt::LeftButton, {}, from);
    for (const int offset : {20, 60, 40, 10, -20, -50})
        QTest::mouseMove(m_window, from + QPoint(offset, offset));
    QTest::mouseRelease(m_window, Qt::LeftButton, {}, from - QPoint(50, 50));
    QVERIFY2(qAbs(edit->cropRect().width() - (1200 - 50 / zoom)) < 6, qPrintable(QString::number(edit->cropRect().width())));
    key(Qt::Key_Z, Qt::ControlModifier);
    QVERIFY(!edit->isModified());
    QTest::qWait(700);

    drag(from, from - QPoint(100, 60));
    QVERIFY(edit->isModified());
    QVERIFY(qAbs(edit->cropRect().width() - (1200 - 100 / zoom)) < 6);
    QVERIFY(qAbs(edit->cropRect().height() - (1200 - 60 / zoom)) < 6);
    QTest::qWait(800);
    shot("crop-dragged");
    const QRectF dragged = edit->cropRect();
    QTest::mouseMove(m_window, stage->mapToScene(QPointF(stage->width() / 2, stage->height() / 2)).toPoint());
    for (QQuickItem *grip : ofType("Corner"))
        QTest::mouseMove(m_window, center(grip));
    QCOMPARE(edit->cropRect(), dragged); // hovering over the corners changes nothing
    key(Qt::Key_Z, Qt::ControlModifier);
    QVERIFY(!edit->isModified()); // one drag, one step
    key(Qt::Key_Y, Qt::ControlModifier);
    QVERIFY(edit->isModified());

    edit->setAngle(9);
    QTest::qWait(300);
    shot("crop-tilted");
    const QSize expected = edit->cropRect().size().toSize();
    QVERIFY(saved([&] { return click("Save a copy"); }));
    QCOMPARE(QFileInfo(m_savedPath).fileName(), "IMG_9 (2).jpg");
    QCOMPARE(ImageDecoder::readSize(m_savedPath), expected);
    QCOMPARE(JpegExif::read(m_savedPath).taken, JpegExif::read(path).taken);
    QTRY_VERIFY(!m_window->property("editing").toBool());
    QTRY_COMPARE(m_app->viewer()->path(), m_savedPath);
    QTRY_VERIFY(view() && view()->status() == PhotoView::Ready);
    // No empty corners after straightening.
    const QImage result = ImageDecoder::decode(m_savedPath).image;
    for (const QPoint point : {QPoint(1, 1), QPoint(result.width() - 2, 1), QPoint(1, result.height() - 2)})
        QVERIFY(result.pixelColor(point).value() > 30);
    QVERIFY(removed(m_savedPath));
    m_app->library()->filesRemoved({m_savedPath});
}

void UiTest::filtersAndAdjustments()
{
    const QString path = photo("IMG_10.jpg");
    QVERIFY(showViewer(path));
    EditController *edit = m_app->edit();
    key(Qt::Key_E, Qt::ControlModifier);
    QTRY_VERIFY(edit->filters().size() > 10 && !edit->resultImage().isNull());
    QTest::qWait(300);
    shot("filters");
    edit->setFilter(6);
    QVERIFY(click("Enhance automatically"));
    QTest::qWait(300);
    shot("filters-applied");
    QVERIFY(click("Undo"));
    QVERIFY(click("Undo"));
    QVERIFY(!edit->isModified());

    QVERIFY(click("Adjustments"));
    QTest::qWait(200);
    QVERIFY(click("Show more"));
    QTest::qWait(300);
    edit->setTone("light", 0.4);
    edit->setTone("warmth", 0.5);
    edit->setTone("clarity", 0.6);
    edit->setTone("vignette", 0.7);
    QTest::qWait(300);
    shot("adjustments");
    QVERIFY(click("Spot fix"));
    QTest::qWait(100);
    clickAt(center(ofType("ResultStage").first()));
    QVERIFY(edit->canUndo());

    // Leaving with unsaved changes asks first.
    key(Qt::Key_Escape);
    QTest::qWait(300);
    shot("discard");
    QVERIFY(button("Discard"));
    clickAt(center(button("Cancel")));
    QTest::qWait(300);
    QVERIFY(m_window->property("editing").toBool());

    const QImage before = ImageDecoder::decode(path).image;
    QVERIFY(saved([&] { edit->save(false); return true; }));
    QCOMPARE(m_savedPath, path);
    const QImage after = ImageDecoder::decode(path).image;
    QCOMPARE(after.size(), before.size());
    QVERIFY(after != before);
    QTRY_VERIFY(view() && view()->status() == PhotoView::Ready);
}

void UiTest::drawing()
{
    const QString path = photo("IMG_13.jpg");
    QVERIFY(showViewer(path));
    key(Qt::Key_D, Qt::ControlModifier);
    QTRY_VERIFY(!m_app->edit()->resultImage().isNull());
    QTest::qWait(300);
    auto *ink = qobject_cast<InkItem *>(ofType("InkItem").first());
    QVERIFY(ink);
    const QPoint middle = center(ink);
    drag(middle - QPoint(150, 80), middle + QPoint(100, -60));
    QCOMPARE(ink->strokes().size(), 1);
    QVERIFY(click("Pencil"));
    drag(middle - QPoint(150, 20), middle + QPoint(100, 0));
    QVERIFY(click("Calligraphy pen"));
    drag(middle - QPoint(150, -60), middle + QPoint(100, 80));
    QCOMPARE(ink->strokes().size(), 3);
    shot("draw");
    QVERIFY(click("Eraser"));
    drag(middle + QPoint(-20, -40), middle + QPoint(-20, 25)); // across the pencil stroke only
    QCOMPARE(ink->strokes().size(), 2);
    key(Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(ink->strokes().size(), 3);
    QVERIFY(click("Ballpoint pen"));
    QVERIFY(click("Ballpoint pen"));
    QTest::qWait(250);
    shot("draw-options");
    key(Qt::Key_Escape);
    QTest::qWait(200);

    const QImage before = ImageDecoder::decode(path).image;
    QVERIFY(saved([&] { return click("Save a copy"); }));
    const QImage after = ImageDecoder::decode(m_savedPath).image;
    QCOMPARE(after.size(), before.size());
    int red = 0;
    for (int y = 0; y < after.height(); y += 2) {
        for (int x = 0; x < after.width(); x += 2) {
            const QColor color = after.pixelColor(x, y);
            red += color.red() > 200 && color.green() < 60 && color.blue() < 70;
        }
    }
    QVERIFY(red > 100);
    QVERIFY(removed(m_savedPath));
    m_app->library()->filesRemoved({m_savedPath});
}

void UiTest::specialFiles()
{
    QTemporaryDir folder;
    const QDir directory(folder.path());
    QFile gif(directory.filePath("1.gif"));
    QVERIFY(gif.open(QIODevice::WriteOnly));
    gif.write(Samples::animatedGif());
    gif.close();
    QFile broken(directory.filePath("2.jpg"));
    QVERIFY(broken.open(QIODevice::WriteOnly));
    broken.write("not a picture");
    broken.close();
    QImage transparent(300, 200, QImage::Format_ARGB32);
    transparent.fill(Qt::transparent);
    {
        QPainter painter(&transparent);
        painter.setBrush(QColor(255, 120, 0, 160));
        painter.drawEllipse(50, 30, 200, 140);
    }
    QVERIFY(transparent.save(directory.filePath("3.png")));
    QFile svg(directory.filePath("4.svg"));
    QVERIFY(svg.open(QIODevice::WriteOnly));
    svg.write("<svg xmlns='http://www.w3.org/2000/svg' width='40' height='20'><rect width='40' height='20' fill='teal'/></svg>");
    svg.close();
    QVERIFY(Samples::landscape({12000, 300}, 5).save(directory.filePath("5.png"))); // beyond the texture limit
    QImage lines(12000, 300, QImage::Format_RGB32);
    for (int y = 0; y < lines.height(); ++y) {
        for (int x = 0; x < lines.width(); ++x)
            lines.setPixel(x, y, x % 2 ? qRgb(255, 255, 255) : qRgb(0, 0, 0));
    }
    QVERIFY(lines.save(directory.filePath("6.png")));

    ViewerController *viewer = m_app->viewer();
    QVERIFY(showViewer(directory.filePath("1.gif")));
    QTRY_COMPARE(viewer->count(), 6);
    QVERIFY(view()->isAnimated());
    QSet<QRgb> colors;
    QTRY_VERIFY([&] {
        colors.insert(m_window->grabWindow().pixel(center(view()) * m_window->devicePixelRatio()));
        return colors.size() >= 3;
    }());
    key(Qt::Key_Right);
    QTRY_COMPARE(view()->status(), PhotoView::Error);
    QTest::qWait(400);
    shot("broken");
    key(Qt::Key_Right);
    QTRY_COMPARE(view()->status(), PhotoView::Ready);
    QCOMPARE(view()->zoom(), 1.0); // small pictures aren't enlarged
    QTest::qWait(400);
    shot("transparent");
    key(Qt::Key_Right);
    QTRY_COMPARE(view()->status(), PhotoView::Ready);
    key(Qt::Key_Right);
    QTRY_COMPARE(view()->status(), PhotoView::Ready);
    QCOMPARE(view()->imageSize(), QSize(12000, 300));
    view()->zoomTo(1, false);
    QTest::qWait(500);
    shot("panorama-actual-size");
    // Enlarged beyond the texture limit it is still resampled from every pixel: lines of one pixel
    // become grey instead of a black and white pattern.
    key(Qt::Key_Right);
    QTRY_COMPARE(view()->status(), PhotoView::Ready);
    view()->zoomTo(0.75, false);
    QTest::qWait(500);
    const QImage shown = m_window->grabWindow();
    for (int x = shown.width() / 4; x < shown.width() * 3 / 4; ++x) {
        const int value = shown.pixelColor(x, shown.height() / 2).value();
        QVERIFY2(value > 50 && value < 205, qPrintable(QString("%1 at %2").arg(value).arg(x)));
    }
    App::instance()->viewer()->close();
    folder.remove();
}

void UiTest::settingsPage()
{
    QVERIFY(click("See more"));
    QTest::qWait(200);
    QVERIFY(click("Settings"));
    QTest::qWait(300);
    shot("settings");
    QVERIFY(click("Zoom in and out"));
    QVERIFY(m_app->settings()->wheelZooms());
    QVERIFY(click("View next or previous item"));
    QVERIFY(!m_app->settings()->wheelZooms());
    QVERIFY(click("Back"));
}

void UiTest::lightTheme()
{
    m_app->settings()->setTheme("light");
    QTRY_VERIFY(!m_app->isDark());
    QTest::qWait(400);
    shot("light-collection");
    QVERIFY(showViewer(photo("IMG_2.jpg")));
    QTest::qWait(400);
    shot("light-viewer");
    key(Qt::Key_E, Qt::ControlModifier);
    QTRY_VERIFY(!m_app->edit()->resultImage().isNull());
    QTest::qWait(300);
    shot("light-edit");
    m_app->settings()->setTheme("dark");
    QTRY_VERIFY(m_app->isDark());
}

void UiTest::smallWindow()
{
    const QSize before = m_window->size();
    m_window->resize(m_window->minimumSize());
    QTest::qWait(300);
    shot("small-collection");
    QVERIFY(showViewer(photo("IMG_4.jpg").replace("IMG_4", "Trip/IMG_4")));
    QTest::qWait(300);
    shot("small-viewer");
    QVERIFY(click("Crop"));
    QTRY_VERIFY(!m_app->edit()->cropImage().isNull());
    auto *panel = ofType("CropPanel").first();
    auto *content = panel->property("contentItem").value<QQuickItem *>();
    QVERIFY(content->property("contentHeight").toReal() > panel->height());
    for (int i = 0; i < 12 && !content->property("atYEnd").toBool(); ++i) {
        wheel(center(panel), -120);
        QTest::qWait(150);
    }
    QTRY_VERIFY(content->property("atYEnd").toBool());
    QTRY_VERIFY(!content->property("moving").toBool());
    shot("small-crop");
    QVERIFY(click("5:4")); // the last option can be reached
    QVERIFY(qAbs(m_app->edit()->aspect() - 1.25) < 1e-6 || qAbs(m_app->edit()->aspect() - 0.8) < 1e-6);
    QMetaObject::invokeMethod(m_window, "closeEditor");
    m_window->resize(before);
}

// What a file or the user calls something is shown as it is. Taken for HTML it could even load pictures
// from the internet, which would tell a stranger that the photo is being looked at.
void UiTest::textIsNeverMarkup()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QString camera = QStringLiteral("<img src=\"http://127.0.0.1:%1/seen.png\"> X1").arg(server.serverPort());
    QTemporaryDir folder;
    const QString path = QDir(folder.path()).filePath("photo.jpg");
    Samples::writeJpeg(path, Samples::landscape({600, 400}, 1), QDateTime(QDate(2025, 5, 5), QTime(12, 0)), camera.toLatin1());
    const auto shows = [&](const QString &text) {
        bool found = false;
        walk(m_window->contentItem(), [&](QQuickItem *item) {
            found = found || (item->inherits("QQuickText") && item->property("text") == text
                              && (item->property("textFormat").toInt() == Qt::PlainText || !Qt::mightBeRichText(text)));
        });
        return found;
    };
    QVERIFY(showViewer(path));
    m_app->settings()->setInfoPaneOpen(true);
    QTRY_COMPARE(m_app->viewer()->details().value("camera").toString(), camera);
    QTest::qWait(500);
    shot("markup-info");
    QVERIFY(!server.hasPendingConnections());
    QVERIFY(shows(camera));
    m_app->settings()->setInfoPaneOpen(false);

    // Names of albums, in all the places where they appear. They may also be too long.
    const QString name = "<b>Bold</b> & <i>beautiful</i>", endless = QString("Endless ").repeated(14).trimmed();
    PhotoLibrary *library = m_app->library();
    const qint64 album = library->createAlbum(name, {path}), other = library->createAlbum(endless, {path});
    QTest::qWait(400);
    QVERIFY(click("Add to"));
    QTest::qWait(300);
    shot("markup-menu");
    QVERIFY(shows(name));
    for (QQuickItem *item : ofType("FlyoutItem")) {
        walk(item, [&](QQuickItem *part) {
            const QRectF place = item->mapRectFromItem(part, QRectF(0, 0, qMax(part->width(), part->property("contentWidth").toReal()), 1));
            QVERIFY2(place.right() <= item->width() + 1, qPrintable(item->property("text").toString()));
        });
    }
    QVERIFY(click(name));
    QTRY_VERIFY(shows("Added to \"" + name + "\"."));
    QVERIFY(click("See all photos"));
    QVERIFY(click("Albums"));
    QTRY_VERIFY(shows(name));
    clickAt(center(ofType("CoverTile")[3]));
    QTRY_VERIFY(!ofType("GridPage").isEmpty() && shows(name));
    shot("markup-album");
    ofType("SearchBox").first()->setProperty("text", "<u>nothing</u>");
    QTRY_VERIFY(shows("Nothing matches \"<u>nothing</u>\"."));
    ofType("SearchBox").first()->setProperty("text", "");
    library->deleteAlbum(album);
    library->deleteAlbum(other);
    QMetaObject::invokeMethod(m_window, "back");
    QVERIFY(click("Collection"));
}

// Files that can't be written are turned on the screen only. What is made from them looks the same way.
void UiTest::turnedOnTheScreenOnly()
{
    QTemporaryDir folder;
    const QString path = QDir(folder.path()).filePath("photo.jxr"), copy = QDir(folder.path()).filePath("copy.jpg");
    QVERIFY(Samples::writeWithWindows(path, Samples::landscape({600, 400}, 1)));
    QVERIFY(showViewer(path));
    QCOMPARE(view()->imageSize(), QSize(600, 400));
    key(Qt::Key_R, Qt::ControlModifier);
    QTRY_COMPARE(view()->imageSize(), QSize(400, 600));
    m_app->resizeCopy(path, 200, 300, 90, copy);
    QTRY_VERIFY(QFile::exists(copy));
    QTest::qWait(200);
    const QImage expected = Samples::landscape({600, 400}, 1).transformed(QTransform().rotate(90)).scaled(200, 300);
    const QImage saved(copy);
    QCOMPARE(saved.size(), expected.size());
    for (const QPoint &point : {QPoint(20, 20), QPoint(180, 20), QPoint(20, 280), QPoint(180, 280)}) {
        const QColor a = saved.pixelColor(point), b = expected.pixelColor(point);
        QVERIFY(qAbs(a.red() - b.red()) + qAbs(a.green() - b.green()) + qAbs(a.blue() - b.blue()) < 60);
    }
    QMetaObject::invokeMethod(m_window, "showShell");
}

// Two quick clicks lead back to the whole photo, also while the wheel is still zooming in.
void UiTest::doubleClickWhileZooming()
{
    QVERIFY(showViewer(photo("IMG_1.jpg")));
    QTest::qWait(300);
    PhotoView *current = view();
    current->zoomBy(1.5);
    QTRY_VERIFY(current->zoom() > current->fitZoom() * 1.05);
    current->toggleActualSize({current->width() / 2, current->height() / 2});
    QTest::qWait(400);
    QCOMPARE(current->zoom(), current->fitZoom());
    QVERIFY(current->isFitted());
}

void UiTest::languages_data()
{
    QTest::addColumn<QString>("collection");
    QTest::addColumn<QString>("december");
    const auto row = [](const char *key, const char *collection, const char *december) {
        QTest::newRow(key) << QString::fromUtf8(collection) << QString::fromUtf8(december);
    };
    row("de", "Sammlung", "Dezember 2025");
    row("es", "Colección", "Diciembre de 2025");
    row("fr", "Collection", "Décembre 2025");
    row("ja", "コレクション", "2025年12月");
    row("pt", "Coleção", "Dezembro de 2025");
    row("uk", "Колекція", "Грудень 2025");
}

void UiTest::languages()
{
    QFETCH(const QString, collection);
    QFETCH(const QString, december);
    const QString key = QTest::currentDataTag();
    const auto tr = [](const char *context, const char *text) { return QCoreApplication::translate(context, text); };
    // Takes a picture and makes sure that every caption fits in its place.
    const auto page = [&](const char *name) {
        QTest::qWait(250);
        shot(key + '-' + name);
        QStringList cut;
        walk(m_window->contentItem(), [&](QQuickItem *item) {
            if (!item->inherits("QQuickText") || item->width() <= 0)
                return;
            const QString text = item->property("text").toString();
            const bool wide = item->property("wrapMode").toInt() == 0 && item->implicitWidth() > item->width() + 1;
            if ((wide || item->property("truncated").toBool()) && !text.contains('\\') && !text.contains('.' + QString("jpg")))
                cut << text;
        });
        QVERIFY2(cut.isEmpty(), qPrintable(key + ' ' + name + ": " + cut.join(" | ")));
    };

    // The bars of the viewer hide after a while.
    const auto wake = [&] {
        for (QQuickItem *viewer : ofType("ViewerPage"))
            QMetaObject::invokeMethod(viewer, "wake");
    };
    // Longer words must not push the buttons of a bar over each other, however narrow the window is.
    const auto bars = [&](const char *name) {
        const QSize before = m_window->size();
        for (const int width : {500, 761, 861, 901, 1081}) {
            m_window->resize(width, before.height());
            QTRY_COMPARE(m_window->contentItem()->width(), width);
            wake();
            QTest::qWait(150);
            if (width == 500)
                shot(key + "-narrow-" + name);
            QList<QQuickItem *> items;
            walk(m_window->contentItem(), [&](QQuickItem *item) {
                if ((item->inherits("QQuickAbstractButton") || item->inherits("QQuickTextField")) && item->width() > 0
                    && item->mapToScene({}).y() < 100)
                    items << item;
            });
            QVERIFY(items.size() > 4);
            const auto place = [](QQuickItem *item) { return item->mapRectToScene(item->boundingRect()).adjusted(1, 1, -1, -1); };
            const auto caption = [](QQuickItem *item) { return item->property("text").toString(); };
            for (QQuickItem *item : std::as_const(items)) {
                QVERIFY2(QRectF(0, 0, width, 9999).contains(place(item)),
                         qPrintable(QStringLiteral("%1 %2 %3: %4").arg(key, name).arg(width).arg(caption(item))));
                for (QQuickItem *other : std::as_const(items)) {
                    if (other == item || item->isAncestorOf(other) || other->isAncestorOf(item))
                        continue;
                    if (place(item).intersects(place(other))) {
                        shot(key + "-overlap-" + name + QString::number(width));
                        QFAIL(qPrintable(QStringLiteral("%1 %2 %3: %4 over %5").arg(key, name).arg(width)
                                             .arg(caption(item), caption(other))));
                    }
                }
            }
        }
        m_window->resize(before);
        QTRY_COMPARE(m_window->contentItem()->width(), before.width());
    };

    // In the smallest window everything can still be seen and reached.
    QStringList outside;
    const auto smallest = [&](const char *name) {
        const QSize before = m_window->size();
        m_window->resize(m_window->minimumSize());
        QTRY_COMPARE(m_window->contentItem()->width(), m_window->minimumWidth());
        wake();
        QTest::qWait(350);
        shot(key + "-small-" + name);
        const QRectF window = m_window->contentItem()->boundingRect().adjusted(-1, -1, 1, 1);
        const std::function<void(QQuickItem *, bool)> look = [&](QQuickItem *item, bool scrolls) {
            if (!item->isVisible() || item->opacity() == 0)
                return;
            scrolls = scrolls || item->inherits("QQuickFlickable");
            const bool isText = item->inherits("QQuickText"), isButton = item->inherits("QQuickAbstractButton");
            const QString text = item->property("text").toString();
            if ((isText || isButton) && !text.isEmpty()) {
                const qreal width = isText ? item->property("contentWidth").toReal() : item->width();
                QRectF place = item->mapRectToScene(QRectF(0, 0, width, item->height()));
                if (scrolls)
                    place = QRectF(place.x(), window.y(), place.width(), 1);
                if (!window.contains(place) || item->width() < 0)
                    outside << QStringLiteral("%1 %2: %3").arg(key, name, text);
            }
            for (QQuickItem *child : item->childItems())
                look(child, scrolls);
        };
        look(m_window->contentItem(), false);
        m_window->resize(before);
        QTRY_COMPARE(m_window->contentItem()->width(), before.width());
        wake();
        QTest::qWait(150);
    };

    m_app->settings()->setLanguage(key); // applies at once, without a restart
    QCOMPARE(m_app->language(), key);
    QCOMPARE(tr("ShellPage", "Collection"), collection);
    QTRY_VERIFY(button(collection));
    page("collection");
    auto *model = ofType("PhotoGrid").first()->property("model").value<PhotoGridModel *>();
    auto *search = ofType("SearchBox").first();
    search->setProperty("text", december); // months are named, and found, the way it is usual in the language
    QTRY_VERIFY(model->count() > 0 && model->count() < 24);
    QCOMPARE(model->titleAt(0), december);
    QCOMPARE(model->timeline().value(0).toMap().value("year").toString(), "2025");
    search->setProperty("text", "");
    QTRY_COMPARE(model->count(), 24);
    bars("collection");
    smallest("collection");
    QVERIFY(click(tr("GridPage", "Select")));
    page("selecting");
    bars("selecting");
    smallest("selecting");
    QVERIFY(click(tr("GridPage", "Cancel")));
    const qint64 album = m_app->library()->createAlbum(tr("ShellPage", "Collection"), {photo("IMG_1.jpg"), photo("IMG_2.jpg")});
    QVERIFY(click(tr("ShellPage", "Albums")));
    page("albums");
    smallest("albums");
    clickAt(center(ofType("CoverTile")[2]));
    QTRY_COMPARE(ofType("PhotoTile").size(), 2);
    smallest("album");
    bars("album");
    QVERIFY(click(tr("GridPage", "Select")));
    QMetaObject::invokeMethod(ofType("PhotoGrid").first()->property("model").value<QObject *>(), "selectAll");
    page("album-selecting");
    smallest("album-selecting");
    QVERIFY(click(tr("GridPage", "Cancel")));
    m_app->library()->deleteAlbum(album);
    QVERIFY(click(tr("ShellPage", "Folders")));
    page("folders");
    QVERIFY(click(tr("ShellPage", "See more")));
    page("more");
    QVERIFY(click(tr("ShellPage", "Settings")));
    page("settings");
    smallest("settings");
    auto *flickable = ofType("QQuickFlickable").first();
    flickable->setProperty("contentY", flickable->property("contentHeight").toReal() - flickable->height());
    page("settings-end");

    QVERIFY(showViewer(photo("IMG_3.jpg")));
    m_app->settings()->setInfoPaneOpen(true);
    page("info");
    smallest("info");
    m_app->settings()->setInfoPaneOpen(false);
    QTest::qWait(400); // until it has moved out of the window
    bars("viewer");
    smallest("viewer");
    QVERIFY(click(tr("ViewerPage", "Edit & Create")));
    page("edit-menu");
    this->key(Qt::Key_Escape);
    QTest::qWait(250);
    QVERIFY(click(tr("ViewerPage", "See more")));
    page("menu");
    QVERIFY(click(tr("PhotoMenu", "Resize")));
    page("resize");
    smallest("resize");
    QVERIFY(click(tr("ResizeDialog", "Define custom dimensions")));
    page("resize-custom");
    smallest("resize-custom");
    QVERIFY(click(tr("ContentDialog", "Cancel")));
    QTest::qWait(250);
    this->key(Qt::Key_P, Qt::ControlModifier);
    QTest::qWait(500);
    page("print");
    smallest("print");
    QVERIFY(click(tr("ContentDialog", "Cancel")));
    QTest::qWait(250);
    this->key(Qt::Key_Delete);
    page("delete");
    smallest("delete");
    QVERIFY(click(tr("ContentDialog", "Cancel")));
    QTest::qWait(250);
    QVERIFY(click(tr("ViewerPage", "Crop")));
    QTRY_VERIFY(!m_app->edit()->cropImage().isNull());
    page("crop");
    bars("editor");
    smallest("crop");
    QVERIFY(click(tr("EditPage", "Filters")));
    QTRY_VERIFY(m_app->edit()->filters().size() > 10);
    page("filters");
    smallest("filters");
    QVERIFY(click(tr("EditPage", "Adjustments")));
    page("adjust");
    smallest("adjust");
    QMetaObject::invokeMethod(m_window, "closeEditor");
    this->key(Qt::Key_D, Qt::ControlModifier);
    QTRY_VERIFY(!m_app->edit()->resultImage().isNull());
    page("draw");
    smallest("draw");
    QMetaObject::invokeMethod(m_window, "closeEditor");

    const FilmFolder folder(m_window);
    const QString film = QDir(folder.path()).filePath("film.avi");
    Samples::writeFilm(film, {640, 360}, 8, 25, true);
    QVERIFY(showVideo(film));
    this->key(Qt::Key_Space);
    QVERIFY(click(tr("TransportBar", "Playback speed")));
    page("speed");
    this->key(Qt::Key_Escape);
    QTest::qWait(250);
    smallest("video");
    QMetaObject::invokeMethod(m_window, "showShell");
    m_app->settings()->setLanguage("en");
    QTRY_VERIFY(button("Collection"));
    QVERIFY2(outside.isEmpty(), qPrintable('\n' + outside.join('\n')));
}

void UiTest::fullScreenAndMaximize()
{
    QVERIFY(showViewer(photo("IMG_1.jpg")));
    const QSize screen = m_window->screen()->size();
    const QRect normal = m_window->geometry();
    const QByteArray placement = m_app->chrome()->savePlacement();
    key(Qt::Key_F11);
    QTRY_COMPARE(m_window->visibility(), QWindow::FullScreen);
    QTRY_COMPARE(m_window->size(), screen);
    QCOMPARE(m_app->chrome()->savePlacement(), placement); // closed now, it comes back as it was
    QTRY_COMPARE(view()->width(), qreal(screen.width()));
    QTest::qWait(400);
    shot("full-screen");
    key(Qt::Key_F11);
    QTRY_COMPARE(m_window->visibility(), QWindow::Windowed);
    QTRY_COMPARE(m_window->geometry(), normal);

    QVERIFY(click("Maximize"));
    QTRY_COMPARE(m_window->visibility(), QWindow::Maximized);
    QTest::qWait(300);
    QVERIFY(m_app->chrome()->topInset() > 0); // the page keeps clear of the screen edge
    shot("maximized");
    key(Qt::Key_F11);
    QTRY_COMPARE(m_window->visibility(), QWindow::FullScreen);
    QTRY_COMPARE(m_window->size(), screen);
    QCOMPARE(m_app->chrome()->topInset(), 0.0);
    key(Qt::Key_F11);
    QTRY_COMPARE(m_window->visibility(), QWindow::Maximized);
    const QByteArray maximized = m_app->chrome()->savePlacement();
    QVERIFY(click("Restore"));
    QTRY_COMPARE(m_window->visibility(), QWindow::Windowed);
    QTRY_COMPARE(m_window->geometry(), normal);

    // The next start brings the window back the way it was closed.
    m_window->hide();
    m_app->chrome()->show(maximized);
    QTRY_COMPARE(m_window->visibility(), QWindow::Maximized);
    QVERIFY(QTest::qWaitForWindowExposed(m_window));
    m_window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(m_window));
    QVERIFY(click("Restore"));
    QTRY_COMPARE(m_window->visibility(), QWindow::Windowed);
    QTRY_COMPARE(m_window->geometry(), normal);
}

void UiTest::deleteMovesToTheNextPhoto()
{
    // Puts one generated picture into the Recycle Bin, so it only runs on request.
    if (!qEnvironmentVariableIsSet("FRAMEADOW_TEST_DELETE"))
        QSKIP("Set FRAMEADOW_TEST_DELETE to test deleting.");
    ViewerController *viewer = m_app->viewer();
    QVERIFY(showViewer(photo("IMG_10.jpg")));
    QTRY_COMPARE(viewer->count(), 15);
    const QString next = viewer->pathAt(viewer->index() + 1);
    key(Qt::Key_Delete);
    QTest::qWait(300);
    QVERIFY(click("Delete"));
    QTRY_VERIFY(!QFileInfo::exists(photo("IMG_10.jpg")));
    QCOMPARE(viewer->path(), next);
    QCOMPARE(viewer->count(), 14);
    QVERIFY(!m_app->library()->find(photo("IMG_10.jpg")));
}

void UiTest::videoPlays()
{
    const FilmFolder folder(m_window);
    // A name that means something in URLs.
    const QString path = QDir(folder.path()).filePath(QString::fromUtf8("Море #1 100%.avi"));
    Samples::writeFilm(path, {640, 360}, 4);
    QVERIFY(showVideo(path));
    QVERIFY(m_app->viewer()->isVideo());
    QCOMPARE(player()->duration(), 4000);
    QTRY_VERIFY(player()->position() > 1000);
    key(Qt::Key_Space);
    QTRY_COMPARE(player()->playbackState(), QMediaPlayer::PausedState);
    const qint64 paused = player()->position();
    QVERIFY(paused < 3500);
    QTest::qWait(300);
    QCOMPARE(player()->position(), paused);
    const double moment = shownMoment();
    QVERIFY2(qAbs(moment - paused / 4000.0) < 0.05, qPrintable(QString("%1 at %2").arg(moment).arg(paused)));
    shot("video-paused");

    // The controls stay for as long as the video is paused, and leave while it plays.
    QTRY_VERIFY(!ofType("TransportBar").isEmpty());
    auto *bar = ofType("TransportBar").first();
    QTest::qWait(3300);
    QVERIFY(bar->isVisible());
    m_app->settings()->setRepeatVideo(true);
    QTest::mouseMove(m_window, center(videoView()) - QPoint(0, 60));
    key(Qt::Key_Space);
    QTRY_COMPARE(player()->playbackState(), QMediaPlayer::PlayingState);
    QTRY_VERIFY_WITH_TIMEOUT(!bar->isVisible(), 6000);
    shot("video-playing");
    m_app->settings()->setRepeatVideo(false);

    // The last picture stays, and the film can be watched again.
    QTRY_COMPARE_WITH_TIMEOUT(player()->mediaStatus(), QMediaPlayer::EndOfMedia, 9000);
    QTRY_VERIFY(bar->isVisible());
    QTest::qWait(200);
    QVERIFY2(shownMoment() > 0.9, qPrintable(QString::number(shownMoment())));
    QVERIFY(click("Play"));
    QTRY_VERIFY(player()->playbackState() == QMediaPlayer::PlayingState && player()->position() > 100
                && player()->position() < 2000);

    // Leaving closes the file.
    QMetaObject::invokeMethod(m_window, "showShell");
    QTRY_VERIFY(!player());
    QVERIFY(QFile::remove(path));
}

void UiTest::videoControls()
{
    const FilmFolder folder(m_window);
    const QString path = QDir(folder.path()).filePath("a.avi");
    Samples::writeFilm(path, {640, 360}, 8);
    QVERIFY(showVideo(path));
    QVERIFY(click("Pause"));
    QTRY_COMPARE(player()->playbackState(), QMediaPlayer::PausedState);
    // Nothing that is meant for photos.
    for (const char *name : {"Zoom", "Crop", "Edit & Create", "Print"})
        QVERIFY2(!button(name), name);

    QQuickItem *seeker = nullptr;
    for (QQuickItem *slider : ofType("QQuickSlider")) {
        if (slider->width() > 200)
            seeker = slider;
    }
    QVERIFY(seeker);
    const auto at = [&](double share) { return seeker->mapToScene({seeker->width() * share, seeker->height() / 2}).toPoint(); };
    clickAt(at(0.75));
    QTRY_VERIFY2(qAbs(player()->position() - 6000) < 200, qPrintable(QString::number(player()->position())));
    QTRY_VERIFY2(qAbs(shownMoment() - 0.75) < 0.05, qPrintable(QString::number(shownMoment())));
    QCOMPARE(player()->playbackState(), QMediaPlayer::PausedState);
    drag(at(0.75), at(0.25));
    QTRY_VERIFY2(qAbs(player()->position() - 2000) < 200, qPrintable(QString::number(player()->position())));
    QTRY_VERIFY2(qAbs(shownMoment() - 0.25) < 0.05, qPrintable(QString::number(shownMoment())));
    QTest::mouseMove(m_window, at(0.6));
    QTest::qWait(200);
    shot("video-seek");
    // However quickly the jumps follow one another, the picture is that of the last one.
    for (const int target : {7000, 500, 6500, 1000, 3000})
        QMetaObject::invokeMethod(videoView(), "seek", QVariant(target));
    QTRY_VERIFY2(qAbs(shownMoment() - 3.0 / 8) < 0.02, qPrintable(QString::number(shownMoment())));
    QCOMPARE(player()->position() / 100, 30);
    // While playing it goes on from there.
    QVERIFY(click("Play"));
    drag(at(player()->position() / 8000.0), at(0.5));
    QTRY_VERIFY(player()->playbackState() == QMediaPlayer::PlayingState && player()->position() > 4100);
    QVERIFY(click("Pause"));

    QVERIFY(click("Playback speed"));
    QTest::qWait(250);
    shot("video-speed");
    QVERIFY(click("2" + QString::fromUtf8("×")));
    QTRY_COMPARE(player()->playbackRate(), 2.0);
    QVERIFY(click("Mute"));
    QVERIFY(m_app->settings()->isMuted());
    QVERIFY(player()->audioOutput()->isMuted());
    QVERIFY(click("Unmute"));
    QVERIFY(!player()->audioOutput()->isMuted());
    QVERIFY(click("Back 10 seconds"));
    QTRY_VERIFY(player()->position() < 100);

    // A click pauses, two of them switch to full screen without a pause.
    const QPoint middle = center(videoView());
    clickAt(middle);
    QTRY_COMPARE(player()->playbackState(), QMediaPlayer::PlayingState);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
    QTest::mouseDClick(m_window, Qt::LeftButton, {}, middle);
    QTRY_COMPARE(m_window->visibility(), QWindow::FullScreen);
    QCOMPARE(player()->playbackState(), QMediaPlayer::PlayingState);
    QTest::qWait(300);
    shot("video-full-screen");
    key(Qt::Key_Escape);
    QTRY_VERIFY(m_window->visibility() != QWindow::FullScreen);
    QVERIFY(m_window->property("viewing").toBool());

    const QSize before = m_window->size();
    m_window->resize(m_window->minimumSize());
    QTest::qWait(400);
    shot("video-small");
    m_window->resize(before);
    m_app->settings()->setInfoPaneOpen(true);
    QTRY_COMPARE(m_app->viewer()->details()["duration"].toString(), "0:08");
    QTest::qWait(400);
    shot("video-info");
    m_app->settings()->setInfoPaneOpen(false);
}

void UiTest::videoKeys()
{
    const FilmFolder folder(m_window);
    const QDir directory(folder.path());
    Samples::writeFilm(directory.filePath("a.avi"), {160, 90}, 100, 5);
    Samples::writeJpeg(directory.filePath("b.jpg"), Samples::landscape({600, 400}, 1));
    Samples::writeFilm(directory.filePath("c.avi"), {160, 90}, 2);
    QVERIFY(showVideo(directory.filePath("a.avi")));
    QTRY_COMPARE(m_app->viewer()->count(), 3);
    key(Qt::Key_Space);
    QTRY_COMPARE(player()->playbackState(), QMediaPlayer::PausedState);
    qint64 expected = player()->position();
    const auto arrived = [&] { return qAbs(player()->position() - expected) < 250; };
    for (const auto &[which, modifier, jump] : {std::tuple(Qt::Key_Right, Qt::ControlModifier, 60000), {Qt::Key_Right, Qt::AltModifier, 10000},
             {Qt::Key_Right, Qt::ShiftModifier, 3000}, {Qt::Key_Left, Qt::AltModifier, -10000}, {Qt::Key_Left, Qt::ShiftModifier, -3000}}) {
        key(which, modifier);
        expected += jump;
        QTRY_VERIFY2(arrived(), qPrintable(QString("%1 instead of %2").arg(player()->position()).arg(expected)));
    }
    key(Qt::Key_BracketRight);
    QTRY_COMPARE(player()->playbackRate(), 1.25);
    key(Qt::Key_BracketLeft);
    QTRY_COMPARE(player()->playbackRate(), 1.0);
    m_app->settings()->setVolume(0.5);
    key(Qt::Key_Up);
    QCOMPARE(m_app->settings()->volume(), 0.55);
    key(Qt::Key_Down);
    key(Qt::Key_Down);
    QCOMPARE(m_app->settings()->volume(), 0.45);
    key(Qt::Key_M);
    QVERIFY(m_app->settings()->isMuted());
    key(Qt::Key_M);
    QVERIFY(!m_app->settings()->isMuted());
    key(Qt::Key_L);
    QVERIFY(m_app->settings()->repeatVideo());
    key(Qt::Key_L);
    QVERIFY(!m_app->settings()->repeatVideo());

    // The same keys while another alphabet is switched on, here the Ukrainian one.
    const auto foreign = [&](int letter, quint32 place) {
        activate();
        for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent event(type, letter, {}, place, 0, 0, QString(QChar(letter)).toLower());
            QCoreApplication::sendEvent(m_window, &event);
        }
    };
    foreign(0x42c, 0x32);
    QVERIFY(m_app->settings()->isMuted());
    foreign(0x42c, 0x32);
    QVERIFY(!m_app->settings()->isMuted());
    foreign(0x407, 0x1b);
    QTRY_COMPARE(player()->playbackRate(), 1.25);
    foreign(0x425, 0x1a);
    QTRY_COMPARE(player()->playbackRate(), 1.0);
    foreign(0x424, 0x1e); // the place of the A, which does nothing
    QCOMPARE(player()->playbackState(), QMediaPlayer::PausedState);

    // Photos and videos follow one another.
    key(Qt::Key_Right);
    QTRY_VERIFY(view() && view()->status() == PhotoView::Ready);
    QTRY_VERIFY(!player()); // after the animation
    QVERIFY(button("Rotate"));
    key(Qt::Key_Right);
    QTRY_VERIFY(player() && player()->position() > 100);
    key(Qt::Key_Left);
    key(Qt::Key_Left);
    QTRY_VERIFY(player() && player()->source() == QUrl::fromLocalFile(directory.filePath("a.avi")) && player()->position() > 100);
    QTRY_COMPARE(ofType("VideoView").size(), 1);
}

void UiTest::videoFilesCanBeChanged()
{
    const FilmFolder folder(m_window);
    const QDir directory(folder.path());
    ViewerController *viewer = m_app->viewer();
    for (const char *name : {"a.avi", "b.avi", "c.avi"})
        Samples::writeFilm(directory.filePath(name), {320, 180}, 6);
    QVERIFY(showVideo(directory.filePath("a.avi")));
    QTRY_COMPARE(viewer->count(), 3);
    QTRY_VERIFY(player()->position() > 1000);
    QVERIFY(viewer->rename("aa")); // it is being played, which locks the file
    QTRY_VERIFY(player()->position() > 0);
    QVERIFY2(player()->position() >= 1000, qPrintable(QString::number(player()->position())));
    QCOMPARE(viewer->path(), QDir::cleanPath(directory.filePath("aa.avi")));
    QTRY_VERIFY(player()->playbackState() == QMediaPlayer::PlayingState && player()->position() > 1000);
    QVERIFY(player()->position() < 4000);
    QCOMPARE(player()->source(), QUrl::fromLocalFile(directory.filePath("aa.avi")));

    // A name that is taken changes nothing, neither does it interrupt a pause.
    key(Qt::Key_Space);
    QTRY_COMPARE(player()->playbackState(), QMediaPlayer::PausedState);
    const qint64 paused = player()->position();
    QVERIFY(!viewer->rename("b"));
    QTRY_VERIFY(qAbs(player()->position() - paused) < 100);
    QTest::qWait(200);
    QCOMPARE(player()->playbackState(), QMediaPlayer::PausedState);
    QVERIFY(qAbs(player()->position() - paused) < 100);
    shot("video-reopened");
    QTRY_VERIFY2(qAbs(shownMoment() - paused / 6000.0) < 0.05, qPrintable(QString("%1 at %2").arg(shownMoment()).arg(paused)));

    m_app->deletePermanently({directory.filePath("aa.avi")});
    QTRY_VERIFY(!QFileInfo::exists(directory.filePath("aa.avi")));
    QTRY_COMPARE(viewer->path(), QDir::cleanPath(directory.filePath("b.avi")));
    QTRY_VERIFY(player() && player()->position() > 100);

    // Neither has to wait until the video has been opened, or its details have been read.
    m_app->settings()->setInfoPaneOpen(true);
    int number = 0;
    for (const int delay : {0, 5, 12, 24, 60}) {
        const QString video = directory.filePath(QString("new %1.avi").arg(++number));
        const QString renamed = directory.filePath(QString("renamed %1.avi").arg(number));
        QVERIFY(QFile::copy(directory.filePath("c.avi"), video));
        m_app->openFile(video);
        QTest::qWait(delay);
        QVERIFY2(viewer->rename(QFileInfo(renamed).completeBaseName()), qPrintable(QString::number(delay)));
        QTRY_VERIFY2(player() && player()->source() == QUrl::fromLocalFile(renamed) && player()->position() > 100
                         && player()->playbackState() == QMediaPlayer::PlayingState, qPrintable(QString::number(delay)));
        QVERIFY(showVideo(directory.filePath("b.avi")));
        m_app->openFile(renamed);
        QTest::qWait(delay);
        m_app->deletePermanently({renamed});
        QTRY_VERIFY2(!QFileInfo::exists(renamed), qPrintable(QString::number(delay)));
    }
    QVERIFY(showVideo(directory.filePath("b.avi")));
    m_app->settings()->setInfoPaneOpen(false);
}

void UiTest::videoWithoutLength()
{
    const FilmFolder folder(m_window);
    const QString path = QDir(folder.path()).filePath("recording.webm");
    Samples::writeRecording(path, {320, 180}, 100);
    QVERIFY(showVideo(path));
    QCOMPARE(player()->duration(), 0);
    key(Qt::Key_Space);
    QTRY_COMPARE(player()->playbackState(), QMediaPlayer::PausedState);
    const auto shown = [&](const char *name) { return videoView()->property(name).toDouble(); };
    const double paused = shown("position");
    QVERIFY(paused > 100);
    QCOMPARE(shown("duration"), 0.0);
    QTest::qWait(300);
    shot("video-without-length");
    // It can be moved about in nevertheless.
    key(Qt::Key_Right, Qt::ShiftModifier);
    QTRY_VERIFY2(qAbs(shown("position") - paused - 3000) < 100, qPrintable(QString::number(shown("position"))));
    QTRY_VERIFY2(qAbs(shownMoment() - (paused + 3000) / 4000) < 0.05, qPrintable(QString::number(shownMoment())));
    QVERIFY(click("Back 10 seconds"));
    QTRY_VERIFY(shown("position") < 100);
    key(Qt::Key_Right, Qt::ShiftModifier);
    key(Qt::Key_Space);
    QTRY_VERIFY(videoView()->property("atEnd").toBool());

    // Once it has been watched as a whole it is known how long it is.
    QCOMPARE(shown("duration"), 0.0);
    key(Qt::Key_Space);
    QTRY_VERIFY(!videoView()->property("atEnd").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(videoView()->property("atEnd").toBool(), 9000);
    QVERIFY2(qAbs(shown("duration") - 4000) < 200, qPrintable(QString::number(shown("duration"))));
    QCOMPARE(shown("position"), shown("duration"));
    key(Qt::Key_Left, Qt::ShiftModifier);
    QTRY_VERIFY2(qAbs(shown("position") - 1000) < 200, qPrintable(QString::number(shown("position"))));
}

void UiTest::videoStandingStill()
{
    const FilmFolder folder(m_window);
    const QDir directory(folder.path());
    // The first picture that can be shown comes after an hour. The engine waits for it without telling anybody.
    Samples::writeRecording(directory.filePath("a.mkv"), {320, 180}, 10, 40, {}, 3600000);
    Samples::writeRecording(directory.filePath("b.webm"), {320, 180}, 10, 4000);
    m_app->openFile(directory.filePath("a.mkv"));
    QTRY_VERIFY(player());
    videoView()->setProperty("patience", 600);
    QTRY_VERIFY(videoView()->property("broken").toBool());
    QVERIFY(button("Open with another program"));
    key(Qt::Key_Space);
    QTest::qWait(300);
    QCOMPARE(player()->playbackState(), QMediaPlayer::StoppedState);
    QVERIFY(videoView()->property("broken").toBool());

    // Without any track the time would go on for ever.
    Samples::writeRecording(directory.filePath("c.mkv"), {320, 180}, 0);
    m_app->openFile(directory.filePath("c.mkv"));
    QTRY_VERIFY(player() && player()->source().fileName() == "c.mkv" && videoView()->property("broken").toBool());
    QTRY_COMPARE(player()->playbackState(), QMediaPlayer::StoppedState);

    // A recording in which nothing happens for some time is left alone.
    m_app->openFile(directory.filePath("b.webm"));
    QTRY_VERIFY(player() && player()->source().fileName() == "b.webm" && videoView()->property("shown").toBool());
    videoView()->setProperty("patience", 600);
    QTRY_VERIFY_WITH_TIMEOUT(player()->position() >= 4000, 6000);
    QCOMPARE(player()->playbackState(), QMediaPlayer::PlayingState);
}

void UiTest::brokenVideo()
{
    const FilmFolder folder(m_window);
    const QDir directory(folder.path());
    QFile broken(directory.filePath("a.mp4"));
    QVERIFY(broken.open(QIODevice::WriteOnly));
    broken.write("not a video");
    broken.close();
    Samples::writeFilm(directory.filePath("b.avi"), {320, 180}, 3);
    QVERIFY(QFile::copy(directory.filePath("b.avi"), directory.filePath("c.mkv"))); // the name is wrong
    m_app->openFile(broken.fileName());
    QTRY_VERIFY(button("Open with another program"));
    QTRY_VERIFY(ofType("TransportBar").isEmpty());
    QTRY_COMPARE(m_app->viewer()->count(), 3);
    shot("video-broken");
    key(Qt::Key_Right);
    QTRY_VERIFY(player() && player()->position() > 100);
    QVERIFY(!button("Open with another program"));
    QVERIFY(showVideo(directory.filePath("c.mkv")));
    // Going through them quickly leaves nothing behind.
    for (int i = 0; i < 12; ++i) {
        key(i % 4 < 2 ? Qt::Key_Left : Qt::Key_Right);
        QTest::qWait(i * 12);
    }
    QTRY_COMPARE(ofType("VideoView").size(), 1);
}

void UiTest::videosAmongPhotos()
{
    const FilmFolder folder(m_window);
    const QDir directory(folder.path());
    directory.mkpath("Trip films");
    Samples::writeFilm(directory.filePath("Trip films/one.avi"), {640, 360}, 65, 5);
    Samples::writeFilm(directory.filePath("Trip films/two.avi"), {360, 640}, 3);
    PhotoLibrary *library = m_app->library();
    const QStringList before = library->sources();
    const int photos = library->count();
    library->addSource(directory.path());
    QTRY_COMPARE(library->count(), photos + 2);
    QTRY_VERIFY(!library->isScanning());

    // A favourite that doesn't belong to the collection is shown at once and read afterwards.
    const QTemporaryDir elsewhere;
    const QString outside = QDir(elsewhere.path()).filePath("outside.avi");
    Samples::writeFilm(outside, {320, 180}, 7, 5);
    library->setFavorite({outside}, true);
    {
        PhotoGridModel favorites;
        favorites.setWidth(800);
        favorites.setScope("favorites");
        const auto duration = [&] {
            for (int row = 0; row < favorites.rowCount(); ++row) {
                for (const QVariant &item : favorites.row(row)["items"].toList()) {
                    if (QFileInfo(item.toMap()["path"].toString()) == QFileInfo(outside))
                        return item.toMap()["duration"].toString();
                }
            }
            return QStringLiteral("missing");
        };
        QVERIFY(duration() != "missing");
        QTRY_COMPARE(duration(), "0:07");
    }
    library->setFavorite({outside}, false);
    QCOMPARE(library->find(QDir::cleanPath(directory.filePath("Trip films/one.avi")))->duration, 65000);
    QTRY_VERIFY(button("Collection"));
    QTest::qWait(1200);
    shot("video-collection");

    PhotoGridModel model;
    model.setWidth(800);
    model.setScope("all");
    model.setQuery("Trip films");
    QCOMPARE(model.count(), 2);
    QCOMPARE(model.videoCount(), 2);
    QStringList durations;
    for (int row = 0; row < model.rowCount(); ++row) {
        for (const QVariant &item : model.row(row)["items"].toList())
            durations << item.toMap()["duration"].toString();
    }
    durations.sort();
    QCOMPARE(durations, QStringList({"0:03", "1:05"}));

    const qint64 album = library->createAlbum("Films", model.paths());
    QCOMPARE(library->albumSummaries().last().toMap()["videos"].toInt(), 2);
    QVERIFY(click("Albums"));
    QTest::qWait(600);
    shot("video-album");
    library->deleteAlbum(album);
    QVERIFY(click("Folders"));
    QTest::qWait(600);
    shot("video-folders");
    library->removeSource(library->sources().last());
    QCOMPARE(library->sources(), before);
    QTRY_COMPARE(library->count(), photos);
    QTRY_VERIFY(!library->isScanning());
}

void UiTest::slideshowWithVideos()
{
    const FilmFolder folder(m_window);
    const QDir directory(folder.path());
    Samples::writeJpeg(directory.filePath("a.jpg"), Samples::landscape({600, 400}, 1));
    Samples::writeFilm(directory.filePath("b.avi"), {320, 180}, 4);
    QFile broken(directory.filePath("c.mp4"));
    QVERIFY(broken.open(QIODevice::WriteOnly));
    broken.close();
    m_app->settings()->setSlideshowSeconds(2);
    QVERIFY(showViewer(directory.filePath("a.jpg")));
    QTRY_COMPARE(m_app->viewer()->count(), 3);
    key(Qt::Key_F5);
    QTRY_VERIFY(m_window->property("slideshow").toBool());
    auto *page = ofType("SlideshowPage").first();
    QTRY_COMPARE_WITH_TIMEOUT(page->property("index").toInt(), 1, 4000);
    QElapsedTimer timer;
    timer.start();
    QTest::qWait(1500);
    shot("video-slideshow");
    // The video is shown to its end, however long a photo stays.
    QTRY_COMPARE_WITH_TIMEOUT(page->property("index").toInt(), 2, 6000);
    QVERIFY2(timer.elapsed() > 3500, qPrintable(QString::number(timer.elapsed())));
    QTRY_COMPARE_WITH_TIMEOUT(page->property("index").toInt(), 0, 4000);
    QTRY_COMPARE_WITH_TIMEOUT(page->property("index").toInt(), 1, 4000);
    QTest::qWait(700);
    key(Qt::Key_Space);
    QTest::qWait(300);
    const qint64 paused = player()->position();
    QTest::qWait(400);
    QCOMPARE(player()->position(), paused);
    key(Qt::Key_Space);
    QTRY_VERIFY(player()->position() > paused);
    key(Qt::Key_Escape);
    QTRY_VERIFY(!m_window->property("slideshow").toBool());
    QTRY_VERIFY(m_window->visibility() != QWindow::FullScreen);
    QCOMPARE(m_app->viewer()->index(), 1);
    QTRY_VERIFY(player() && player()->position() > 100);
}

void UiTest::videoIsTurned()
{
    const FilmFolder folder(m_window);
    const QDir directory(folder.path());
    const QString path = directory.filePath("a.avi");
    Samples::writeFilm(path, {640, 360}, 6);
    Samples::writeFilm(directory.filePath("b.avi"), {320, 180}, 6);
    const auto content = [](const QString &name) {
        QFile file(name);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    const QByteArray before = content(path);
    const QDateTime modified = QFileInfo(path).lastModified();
    QVERIFY(showVideo(path));
    QTRY_VERIFY(player()->position() > 1000);
    key(Qt::Key_Space);
    QTRY_COMPARE(player()->playbackState(), QMediaPlayer::PausedState);
    const qint64 paused = player()->position();

    // Whether the white ball of the film is where it belongs after so many quarter turns, and the picture fills the view.
    const auto turned = [&](int turns) {
        const QImage window = m_window->grabWindow();
        const double t = shownMoment();
        QPointF ball(0.1 + 0.8 * t, 0.8);
        for (int i = 0; i < turns; ++i)
            ball = {1 - ball.y(), ball.x()};
        const QSizeF film = turns % 2 ? QSizeF(360, 640) : QSizeF(640, 360), all = videoView()->size();
        const QSizeF size = film.scaled(all, Qt::KeepAspectRatio);
        const auto at = [&](double x, double y) { // from 0 to 1 within the picture
            const QPointF point((all.width() - size.width()) / 2 + x * size.width(), (all.height() - size.height()) / 2 + y * size.height());
            return window.pixelColor((videoView()->mapToScene(point) * m_window->devicePixelRatio()).toPoint());
        };
        const bool inside = at(0.02, 0.5).hsvSaturation() > 150 && at(0.98, 0.5).hsvSaturation() > 150;
        const bool outside = turns % 2 == 0 || (at(-0.02, 0.5).hsvSaturation() < 60 && at(1.02, 0.5).hsvSaturation() < 60);
        return inside && outside && at(ball.x(), ball.y()).lightness() > 240 && at(1 - ball.x(), 1 - ball.y()).lightness() < 240;
    };
    QVERIFY(turned(0));
    QVERIFY(click("Rotate"));
    QTRY_VERIFY(turned(1));
    shot("video-turned");
    QCOMPARE(player()->playbackState(), QMediaPlayer::PausedState);
    QCOMPARE(player()->position(), paused);
    key(Qt::Key_R, Qt::ControlModifier);
    QTRY_VERIFY(turned(2));
    // However quickly one follows the other.
    for (int i = 0; i < 5; ++i)
        key(Qt::Key_R, Qt::ControlModifier);
    QTRY_VERIFY(turned(3));

    // It stays that way under another name and after a look at the next video, which isn't turned itself.
    QVERIFY(m_app->viewer()->rename("c"));
    const QString renamed = directory.filePath("c.avi");
    QTRY_VERIFY(player()->source() == QUrl::fromLocalFile(renamed) && videoView()->property("shown").toBool());
    QTRY_VERIFY(turned(3));
    QTRY_COMPARE(m_app->viewer()->paths().size(), 2);
    QVERIFY(showVideo(directory.filePath("b.avi")));
    QTRY_VERIFY(turned(0));
    QVERIFY(showVideo(renamed));
    QTRY_VERIFY(turned(3));

    // So it does in a slideshow, and while it is playing.
    key(Qt::Key_F5);
    QTRY_VERIFY(m_window->property("slideshow").toBool());
    QTRY_VERIFY(m_window->visibility() == QWindow::FullScreen && player() && player()->position() > 300);
    QTRY_VERIFY(turned(3));
    shot("video-turned-slideshow");
    key(Qt::Key_Escape);
    QTRY_VERIFY(!m_window->property("slideshow").toBool());
    QTRY_VERIFY(m_window->visibility() != QWindow::FullScreen);

    // Nothing of this gets into the file.
    m_app->viewer()->finishWriting();
    QVERIFY(content(renamed) == before);
    QCOMPARE(QFileInfo(renamed).lastModified(), modified);
}

// The pictures for the Microsoft Store, 1920 × 1080, in every language. This isn't a test and runs only when
// asked for: see store/README.md.
void UiTest::storeScreenshots_data()
{
    QTest::addColumn<QString>("language");
    QTest::addColumn<QStringList>("albums");
    const auto row = [](const char *locale, const char *language, const char *albums) {
        QTest::newRow(locale) << language << QString::fromUtf8(albums).split(", ");
    };
    row("en-us", "en", "Lakes, Meadows, Autumn, Dunes, Night sky, Sunsets, Winter, Mountains");
    row("uk-ua", "uk", "Озера, Луки, Осінь, Дюни, Нічне небо, Заходи сонця, Зима, Гори");
    row("de-de", "de", "Seen, Wiesen, Herbst, Dünen, Nachthimmel, Sonnenuntergänge, Winter, Berge");
    row("es-es", "es", "Lagos, Praderas, Otoño, Dunas, Cielo nocturno, Atardeceres, Invierno, Montañas");
    row("fr-fr", "fr", "Lacs, Prairies, Automne, Dunes, Ciel nocturne, Couchers de soleil, Hiver, Montagnes");
    row("pt-br", "pt", "Lagos, Campos floridos, Outono, Dunas, Céu noturno, Pôr do sol, Inverno, Montanhas");
    row("ja-jp", "ja", "湖, 花畑, 秋, 砂丘, 夜空, 夕焼け, 冬, 山");
}

void UiTest::storeScreenshots()
{
    const QDir store(qEnvironmentVariable("FRAMEADOW_STORE"));
    if (!qEnvironmentVariableIsSet("FRAMEADOW_STORE"))
        QSKIP("FRAMEADOW_STORE is not set");
    QFETCH(const QString, language);
    QFETCH(const QStringList, albums);
    const QString locale = QTest::currentDataTag();
    const auto tr = [](const char *context, const char *text) { return QCoreApplication::translate(context, text); };

    // The photos lie in store/pictures and get their dates here.
    static QTemporaryDir folder;
    const auto file = [&](int picture) { return QDir(folder.path()).filePath(QStringLiteral("IMG_%1.jpg").arg(2100 + picture * 7)); };
    const QString film = QDir(folder.path()).filePath("VID_2164.avi");
    PhotoLibrary *library = m_app->library();
    if (!QFileInfo::exists(film)) {
        const QList<std::pair<QDate, QList<int>>> months{{{2026, 10, 24}, {8, 16, 14, 12, 10, 17}},
                                                         {{2026, 8, 28}, {7, 0, 1, 3, 2, 13, 15}},
                                                         {{2025, 6, 26}, {9, 18, 4, 5, 11, 6, 19}}};
        for (const auto &[last, pictures] : months) {
            for (int i = 0; i < pictures.size(); ++i) {
                const QImage image(store.filePath(QStringLiteral("pictures/%1.jpg").arg(pictures[i], 2, 10, QChar('0'))));
                QVERIFY(!image.isNull());
                Samples::writeJpeg(file(pictures[i]), image, QDateTime(last.addDays(-3 * i), QTime(17 - i, 24)), "Camera");
            }
        }
        // A slow pan over one of the photos.
        const QImage scene(store.filePath("pictures/film.jpg"));
        QVERIFY(!scene.isNull());
        Samples::writeFilm(film, {1600, 900}, 24, 5, true, [&](const QSize &size, double t) {
            const int width = int(scene.width() * 0.9);
            return scene.copy(int((scene.width() - width) * t), scene.height() / 20, width, width * 9 / 16)
                .scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
        });
        QFile written(film);
        QVERIFY(written.open(QIODevice::ReadWrite));
        QVERIFY(written.setFileTime(QDateTime(QDate(2026, 10, 25), QTime(17, 40)), QFileDevice::FileModificationTime));
        written.close();
        library->addSource(folder.path());
        library->removeSource(m_photos.path());
        library->setFavorite({file(2), file(12), file(1)}, true);
    }
    m_window->setPosition(0, 0);
    m_window->resize(1280, 720);
    m_app->settings()->setLanguage(language);
    m_app->settings()->setTheme("dark");
    m_app->settings()->setMuted(false);
    m_app->settings()->setVolume(0.8);
    const auto take = [&](const char *name) {
        const auto loaded = [&] {
            const QList<QQuickItem *> images = ofType("QQuickImage");
            return std::all_of(images.begin(), images.end(), [](QQuickItem *image) {
                return image->property("source").toUrl().isEmpty() || image->property("status").toInt() == 1;
            });
        };
        QTRY_VERIFY_WITH_TIMEOUT(loaded(), 20000);
        QTest::mouseMove(m_window, {640, 14}); // the title bar, where nothing lights up
        for (QQuickItem *viewer : ofType("ViewerPage"))
            QMetaObject::invokeMethod(viewer, "wake");
        QTest::qWait(900); // until hints and highlights have faded
        QVERIFY(loaded());
        const QImage image = m_window->grabWindow();
        QCOMPARE(image.size(), QSize(1920, 1080));
        QVERIFY(store.mkpath("screenshots/" + locale));
        QVERIFY(image.convertToFormat(QImage::Format_RGB888)
                    .save(store.filePath(QStringLiteral("screenshots/%1/%2.png").arg(locale, name))));
    };
    const auto stroke = [&](const QPointF &middle, int steps, const std::function<QPointF(double)> &at) {
        for (int i = 0; i <= steps; ++i) {
            const QPoint point = (middle + at(double(i) / steps)).toPoint();
            QTest::mouseMove(m_window, point);
            if (i == 0)
                QTest::mousePress(m_window, Qt::LeftButton, {}, point);
            QTest::qWait(4);
        }
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, (middle + at(1)).toPoint());
    };

    QTRY_VERIFY(button(tr("ShellPage", "Collection")));
    QVERIFY(click(tr("ShellPage", "Collection")));
    auto *model = ofType("PhotoGrid").first()->property("model").value<PhotoGridModel *>();
    QTRY_COMPARE_WITH_TIMEOUT(model->count(), 21, 20000);
    QTRY_VERIFY(!library->isScanning());
    m_app->settings()->setTileSize(1);
    QTest::qWait(2500); // until the thumbnails are there
    take("01-collection");

    QVERIFY(showViewer(file(2)));
    take("02-viewer");

    QVERIFY(showViewer(file(8)));
    QVERIFY(click(tr("ViewerPage", "Crop")));
    QTRY_VERIFY(!m_app->edit()->cropImage().isNull());
    QTest::qWait(400);
    QVERIFY(click(tr("CropPanel", "Widescreen (16:9)")));
    take("04-crop");
    m_app->edit()->close();
    QMetaObject::invokeMethod(m_window, "closeEditor");

    QVERIFY(showViewer(file(7)));
    QVERIFY(click(tr("ViewerPage", "Crop")));
    QTRY_VERIFY(!m_app->edit()->cropImage().isNull());
    QVERIFY(click(tr("EditPage", "Filters")));
    QTRY_VERIFY(m_app->edit()->filters().size() > 10);
    m_app->edit()->setFilter(2);
    take("03-filters");
    m_app->edit()->close();
    QMetaObject::invokeMethod(m_window, "closeEditor");

    QVERIFY(showVideo(film));
    QTRY_VERIFY(player()->position() > 7000 || (player()->setPosition(9000), false));
    key(Qt::Key_Space);
    QTRY_COMPARE(player()->playbackState(), QMediaPlayer::PausedState);
    take("05-video");

    QMetaObject::invokeMethod(m_window, "showShell");
    const QList<QList<int>> contents{{7, 0, 3, 8, 12, 15}, {1, 13, 9}, {16, 8}, {4, 19}, {5, 17}, {3, 12, 0}, {10, 14}, {18, 2, 11}};
    QList<qint64> created;
    for (int i = 0; i < albums.size(); ++i) {
        QStringList paths;
        for (const int picture : contents[i])
            paths << file(picture);
        created << library->createAlbum(albums[i], paths);
    }
    QVERIFY(click(tr("ShellPage", "Albums")));
    QTest::qWait(1500);
    take("06-albums");
    for (const qint64 album : std::as_const(created))
        library->deleteAlbum(album);

    QVERIFY(showViewer(file(0)));
    key(Qt::Key_D, Qt::ControlModifier);
    QTRY_VERIFY(!m_app->edit()->resultImage().isNull());
    QTest::qWait(500);
    const QPointF middle = center(ofType("InkItem").first());
    constexpr double Pi = 3.14159265358979;
    stroke(middle + QPointF(-60, -55), 90, [](double t) { // a loose circle
        const double a = -2.2 + t * 2.12 * Pi;
        return QPointF((150 + 12 * t) * std::cos(a), (58 + 8 * t) * std::sin(a));
    });
    stroke(middle + QPointF(330, -165), 70, [](double t) { // a heart
        const double a = t * 2 * Pi;
        return QPointF(2.3 * 16 * std::pow(std::sin(a), 3),
                       -2.3 * (13 * std::cos(a) - 5 * std::cos(2 * a) - 2 * std::cos(3 * a) - std::cos(4 * a)));
    });
    QVERIFY(click(tr("DrawTools", "Calligraphy pen")));
    stroke(middle + QPointF(110, 100), 50, [](double t) { return QPointF(150 * (1 - t), 60 * (1 - t) * (1 - t) - 70 * t); });
    stroke(middle + QPointF(110, 30), 20, [](double t) { return t < 0.5 ? QPointF(8, 40) * (1 - 2 * t) : QPointF(42, 4) * (2 * t - 1); });
    take("07-draw");
    m_app->edit()->close();
    QMetaObject::invokeMethod(m_window, "closeEditor");
    QMetaObject::invokeMethod(m_window, "showShell");

    m_app->settings()->setTheme("light");
    QTRY_VERIFY(!m_app->isDark());
    m_app->settings()->setTileSize(2);
    QVERIFY(click(tr("ShellPage", "Collection")));
    QTest::qWait(1500);
    take("08-light");
    m_app->settings()->setTheme("dark");
    m_app->settings()->setLanguage("en");
    QTRY_VERIFY(button("Collection"));
}

void UiTest::noWarnings() { QCOMPARE(s_warnings, QStringList()); }

int main(int argc, char *argv[])
{
    // Qt draws in step with the monitor, and stops altogether when that is switched off.
    qputenv("QT_D3D_NO_VBLANK_THREAD", "1");
    QApplication application(argc, argv);
    QImageReader::setAllocationLimit(4096);
    QQuickStyle::setStyle("Universal");
    QGuiApplication::setQuitOnLastWindowClosed(false);
    FocusKeeper keeper;
    application.installNativeEventFilter(&keeper);
    UiTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_ui.moc"
