// The WinRT headers come first: Qt's "emit" and "slots" macros would break them.
#include <windows.h>
#include <appmodel.h>
#include <shellapi.h>
#include <shlobj_core.h>
#include <shobjidl_core.h>

#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.UserProfile.h>

#include <wrl/client.h>

#include "Shell.h"
#include "core/Formats.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QThread>

using Microsoft::WRL::ComPtr;
using namespace winrt::Windows::ApplicationModel::DataTransfer;
using namespace winrt::Windows::Storage;

namespace {

std::wstring native(const QString &path) { return QDir::toNativeSeparators(path).toStdWString(); }

HWND handle(QWindow *window) { return window ? reinterpret_cast<HWND>(window->winId()) : nullptr; }

bool isPackaged()
{
    UINT32 length = 0;
    return GetCurrentPackageFullName(&length, nullptr) != APPMODEL_ERROR_NO_PACKAGE;
}

winrt::fire_and_forget supplyFiles(DataRequest request, std::vector<winrt::hstring> paths, winrt::hstring title)
{
    const auto deferral = request.GetDeferral();
    try {
        request.Data().Properties().Title(title);
        auto items = winrt::single_threaded_vector<IStorageItem>();
        for (const auto &path : paths)
            items.Append(co_await StorageFile::GetFileFromPathAsync(path));
        request.Data().SetStorageItems(items);
    } catch (const winrt::hresult_error &error) {
        request.FailWithDisplayText(error.message());
    }
    deferral.Complete();
}

} // namespace

QColor WindowsShell::accentColor()
{
    const QSettings dwm("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\DWM", QSettings::NativeFormat);
    const QVariant value = dwm.value("AccentColor"); // ABGR
    if (!value.isValid())
        return QColor(0, 120, 215);
    const quint32 abgr = value.toUInt();
    return QColor(int(abgr & 0xFF), int(abgr >> 8 & 0xFF), int(abgr >> 16 & 0xFF));
}

bool WindowsShell::share(QWindow *window, const QStringList &paths, const QString &title)
{
    // Never destroyed: at the end of the program COM is gone before the static objects are.
    struct Sharing
    {
        DataTransferManager manager{nullptr};
        winrt::event_token token;
    };
    static auto &[manager, token] = *new Sharing;
    try {
        const auto interop = winrt::get_activation_factory<DataTransferManager, IDataTransferManagerInterop>();
        const HWND hwnd = handle(window);
        if (manager)
            manager.DataRequested(token);
        manager = nullptr;
        winrt::check_hresult(interop->GetForWindow(hwnd, winrt::guid_of<DataTransferManager>(),
                                                   winrt::put_abi(manager)));
        std::vector<winrt::hstring> files;
        for (const QString &path : paths)
            files.emplace_back(native(path));
        token = manager.DataRequested(
            [files, name = winrt::hstring(title.toStdWString())](const auto &, const DataRequestedEventArgs &args) {
                supplyFiles(args.Request(), files, name);
            });
        winrt::check_hresult(interop->ShowShareUIForWindow(hwnd));
        return true;
    } catch (const winrt::hresult_error &) {
        return false;
    }
}

bool WindowsShell::openWith(QWindow *window, const QString &path)
{
    const std::wstring file = native(path);
    const OPENASINFO info{file.c_str(), nullptr, OAIF_EXEC | OAIF_HIDE_REGISTRATION};
    const HRESULT result = SHOpenWithDialog(handle(window), &info);
    return SUCCEEDED(result) || result == HRESULT_FROM_WIN32(ERROR_CANCELLED);
}

bool WindowsShell::showInFolder(const QString &path)
{
    PIDLIST_ABSOLUTE item = nullptr;
    if (FAILED(SHParseDisplayName(native(path).c_str(), nullptr, &item, 0, nullptr)))
        return false;
    const HRESULT result = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
    ILFree(item);
    return SUCCEEDED(result);
}

QString WindowsShell::realPath(const QString &path)
{
    const HANDLE file = CreateFileW(native(path).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return path;
    std::wstring real(32768, L'\0');
    const DWORD length = GetFinalPathNameByHandleW(file, real.data(), DWORD(real.size()), FILE_NAME_NORMALIZED);
    CloseHandle(file);
    QString result = QString::fromWCharArray(real.data(), length < real.size() ? int(length) : 0);
    if (result.startsWith(QLatin1String(R"(\\?\UNC\)")))
        result.replace(0, 8, QStringLiteral(R"(\\)"));
    else if (result.startsWith(QLatin1String(R"(\\?\)")))
        result.remove(0, 4);
    return result.isEmpty() ? path : QDir::fromNativeSeparators(result);
}

QString WindowsShell::packageDataFolder()
{
    if (!isPackaged())
        return {};
    try {
        const winrt::hstring folder = ApplicationData::Current().LocalFolder().Path();
        return QDir::fromNativeSeparators(QString::fromWCharArray(folder.c_str(), folder.size()));
    } catch (const winrt::hresult_error &) {
        return {};
    }
}

bool WindowsShell::setWallpaper(const QString &path)
{
    ComPtr<IDesktopWallpaper> wallpaper;
    return SUCCEEDED(CoCreateInstance(CLSID_DesktopWallpaper, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&wallpaper)))
        && SUCCEEDED(wallpaper->SetWallpaper(nullptr, native(path).c_str()));
}

void WindowsShell::setLockScreen(const QString &path, std::function<void(bool)> done)
{
    // Waiting for WinRT operations isn't allowed on the GUI thread.
    auto *thread = QThread::create([path, done] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        bool ok = false;
        try {
            const StorageFile file = StorageFile::GetFileFromPathAsync(native(path)).get();
            winrt::Windows::System::UserProfile::LockScreen::SetImageFileAsync(file).get();
            ok = true;
        } catch (const winrt::hresult_error &) {
        }
        QMetaObject::invokeMethod(qApp, [done, ok] { done(ok); }, Qt::QueuedConnection);
    });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

bool WindowsShell::registerFileTypes()
{
    if (isPackaged())
        return true;
    const QString program = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    const QString root = "HKEY_CURRENT_USER\\Software\\";
    const QString picture = "Frameadow.Image", video = "Frameadow.Video";
    const QString capabilities = "Software\\Frameadow\\Capabilities";
    const auto set = [&](const QString &key, const QString &name, const QString &value) {
        QSettings registry(root + key, QSettings::NativeFormat);
        registry.setValue(name.isEmpty() ? QStringLiteral(".") : name, value);
        registry.sync();
        return registry.status() == QSettings::NoError;
    };

    const auto addType = [&](const QString &progId, const QString &name, const QSet<QString> &suffixes) {
        bool ok = set("Classes\\" + progId, {}, name)
            && set("Classes\\" + progId + "\\DefaultIcon", {}, QStringLiteral("\"%1\",0").arg(program))
            && set("Classes\\" + progId + "\\shell\\open\\command", {}, QStringLiteral("\"%1\" \"%2\"").arg(program, QStringLiteral("%1")));
        for (const QString &suffix : suffixes) {
            ok = ok && set("Frameadow\\Capabilities\\FileAssociations", "." + suffix, progId)
                && set("Classes\\." + suffix + "\\OpenWithProgids", progId, QString());
        }
        return ok;
    };

    const bool ok = addType(picture, QCoreApplication::translate("Shell", "Picture"), Formats::pictures())
        && addType(video, QCoreApplication::translate("Shell", "Video"), Formats::videos())
        && set("Frameadow\\Capabilities", "ApplicationName", "Frameadow")
        && set("Frameadow\\Capabilities", "ApplicationDescription",
               QCoreApplication::translate("Shell", "Photo and video viewer"))
        && set("RegisteredApplications", "Frameadow", capabilities);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return ok;
}

void WindowsShell::openDefaultAppsSettings()
{
    ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps", nullptr, nullptr, SW_SHOWNORMAL);
}

void WindowsShell::keepDisplayOn(bool on)
{
    SetThreadExecutionState(on ? ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : ES_CONTINUOUS);
}
