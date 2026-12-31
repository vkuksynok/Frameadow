#pragma once

#include <QColor>
#include <QString>
#include <QStringList>
#include <QWindow>

#include <functional>

// Actions that hand over to Windows.
namespace WindowsShell {

QColor accentColor();

bool share(QWindow *window, const QStringList &paths, const QString &title);
bool openWith(QWindow *window, const QString &path);
bool showInFolder(const QString &path);
// Where a file really is. In a package from the Microsoft Store Windows keeps what the program writes to
// %LOCALAPPDATA% in a folder of the package, and other programs don't find it under its usual path.
QString realPath(const QString &path);
// The folder for the program's own data in a package from the Microsoft Store, otherwise nothing. Under
// %LOCALAPPDATA% new files would be kept apart from those that a program installed without a package left there:
// the photo index in one folder and its journal in another.
QString packageDataFolder();
bool setWallpaper(const QString &path);
// Reports the outcome on the GUI thread.
void setLockScreen(const QString &path, std::function<void(bool)> done);

// Adds the application to "Open with" and Default apps for the current user. For a package from the Microsoft
// Store its manifest does this, and changes to the registry would have no effect.
bool registerFileTypes();
void openDefaultAppsSettings();

void keepDisplayOn(bool on);

} // namespace WindowsShell
