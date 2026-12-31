#include "app/App.h"
#include "core/Thumbnailer.h"
#include "platform/Shell.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QImageReader>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(FrameadowPlugin)

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    QCoreApplication::setApplicationName("Frameadow");
    QCoreApplication::setApplicationVersion(APP_VERSION);
    QGuiApplication::setWindowIcon(QIcon(":/resources/app.ico"));
    QImageReader::setAllocationLimit(4096);
    QQuickStyle::setStyle("Universal");

    QCommandLineParser parser;
    parser.addPositionalArgument("file", "Photo or folder to open.", "[file]");
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption dataOption("data-dir", "Keep settings and the photo index in <folder>.", "folder");
    parser.addOption(dataOption);
    parser.process(application);

    QString dataFolder = parser.isSet(dataOption) ? parser.value(dataOption) : WindowsShell::packageDataFolder();
    if (dataFolder.isEmpty())
        dataFolder = App::dataFolderIn(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));

    App app(dataFolder);
    const QString file = parser.positionalArguments().value(0);
    if (!file.isEmpty())
        app.openFile(file); // first, so that the window comes up with the photo

    QQmlApplicationEngine engine;
    app.setEngine(&engine);
    engine.addImageProvider("thumb", new ThumbnailProvider);
    engine.loadFromModule("Frameadow", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;

    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    app.chrome()->attach(window);
    app.chrome()->show(app.settings()->windowPlacement());
    if (!file.isEmpty() && app.viewer()->path().isEmpty())
        app.openFile(file); // nobody could see the message about the problem before
    return application.exec();
}
