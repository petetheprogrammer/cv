#include "installer.h"
#include "../../third_party/velopack/Velopack.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLibrary>
#include <QSaveFile>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
namespace apollo::updates {
namespace {
constexpr auto dllHash="3387c5f362501374b2f2d942466c3ec565ac573ec24e3d6e7679c0b8e7828b12";
bool loadLibrary(QLibrary& lib,const QString& directory) {
    const auto path=QDir(directory).absoluteFilePath("velopack_libc_win_x64_msvc.dll");
    QFile f(path);QCryptographicHash h(QCryptographicHash::Sha256);
    if(!f.open(QIODevice::ReadOnly)||!h.addData(&f)||h.result().toHex()!=dllHash)return false;
    lib.setFileName(path);lib.setLoadHints(QLibrary::PreventUnloadHint);return lib.load();
}
QString sdkError(QLibrary& lib) {
    const auto get=reinterpret_cast<decltype(&vpkc_get_last_error)>(lib.resolve("vpkc_get_last_error"));
    char error[4096]{};if(get)get(error,sizeof(error));
    return QString("The update launcher could not continue: %1").arg(QString::fromUtf8(error));
}
}
struct Installer::Impl {
    QLibrary lib;
    vpkc_update_manager_t* manager{};
    vpkc_update_info_t* info{};
#ifdef Q_OS_WIN
    HANDLE package{INVALID_HANDLE_VALUE};
#endif
    ~Impl(){
        if(info)reinterpret_cast<decltype(&vpkc_free_update_info)>(lib.resolve("vpkc_free_update_info"))(info);
        if(manager)reinterpret_cast<decltype(&vpkc_free_update_manager)>(lib.resolve("vpkc_free_update_manager"))(manager);
#ifdef Q_OS_WIN
        if(package!=INVALID_HANDLE_VALUE)CloseHandle(package);
#endif
    }
};
Installer::Installer():impl_(std::make_unique<Impl>()){}
Installer::~Installer()=default;
bool Installer::startup() {
#ifdef Q_OS_WIN
    wchar_t path[32768]{};const auto length=GetModuleFileNameW(nullptr,path,32768);
    if(!length||length>=32768)return false;
    QLibrary lib;
    if(!loadLibrary(lib,QFileInfo(QString::fromWCharArray(path,length)).absolutePath()))return false;
    const auto automatic=reinterpret_cast<decltype(&vpkc_app_set_auto_apply_on_startup)>(lib.resolve("vpkc_app_set_auto_apply_on_startup"));
    const auto run=reinterpret_cast<decltype(&vpkc_app_run)>(lib.resolve("vpkc_app_run"));
    if(!automatic||!run)return false;
    automatic(false);run(nullptr);return true;
#else
    return false;
#endif
}
bool Installer::installed(const QString& dir) {
    return QFileInfo(dir).fileName()=="current"&&QFileInfo(dir+"/sq.version").isFile()&&QFileInfo(dir+"/../Update.exe").isFile();
}
bool Installer::prepare(const QString& binary,const QString& packages,const Release& release,QString& error) {
    impl_=std::make_unique<Impl>();auto& s=*impl_;
    if(!installed(binary)){error="This is a development/ZIP copy. Install Apollo using its Setup launcher to enable updates.";return false;}
    if(!loadLibrary(s.lib,binary)){error="The verified update component is missing. Repair Apollo using its installer.";return false;}
    const auto path=QDir(packages).absoluteFilePath(release.fileName);
#ifdef Q_OS_WIN
    s.package=CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(s.package==INVALID_HANDLE_VALUE){error="The update package is unavailable or is being modified.";return false;}
#endif
    if(!verifyFile(path,release,error))return false;
    QSaveFile feed(packages+"/releases."+release.channel+".json");
    const auto bytes=QJsonDocument(QJsonObject{{"Assets",QJsonArray{release.asset()}}}).toJson(QJsonDocument::Compact);
    if(!feed.open(QIODevice::WriteOnly)||feed.write(bytes)!=bytes.size()||!feed.commit()) {error="Could not prepare the local update feed.";return false;}
    auto root=QDir(binary+"/..").absolutePath().toUtf8(),updater=(root+"/Update.exe"),
        cache=QDir(packages).absolutePath().toUtf8(),manifest=(binary+"/sq.version").toUtf8(),current=binary.toUtf8(),channel=release.channel.toUtf8();
    vpkc_locator_config_t locator{root.data(),updater.data(),cache.data(),manifest.data(),current.data(),QFileInfo(QString::fromUtf8(root)+"/.portable").exists()};
    vpkc_update_options_t options{false,channel.data(),-1};
    auto create=reinterpret_cast<decltype(&vpkc_new_update_manager)>(s.lib.resolve("vpkc_new_update_manager"));
    auto check=reinterpret_cast<decltype(&vpkc_check_for_updates)>(s.lib.resolve("vpkc_check_for_updates"));
    auto appId=reinterpret_cast<decltype(&vpkc_get_app_id)>(s.lib.resolve("vpkc_get_app_id"));
    if(!create||!check||!appId||!create(cache.constData(),&options,&locator,&s.manager)){error=sdkError(s.lib);return false;}
    char id[256]{};appId(s.manager,id,sizeof(id));
    if(QByteArray(id)!=packageId){error="The installed package identity does not match Apollo.";return false;}
    if(check(s.manager,&s.info)!=UPDATE_AVAILABLE||!s.info||!s.info->TargetFullRelease||s.info->IsDowngrade){error="This package is not a newer applicable update.";return false;}
    const auto* target=s.info->TargetFullRelease;
    if(QString::fromUtf8(target->FileName)!=release.fileName||QString::fromUtf8(target->Version)!=release.version||
       QByteArray(target->SHA256).toLower()!=release.sha256||target->Size!=quint64(release.size)) {
        error="The launcher selected an unexpected update package.";return false;
    }
    return true;
}
bool Installer::apply(QString& error) {
    auto& s=*impl_;
    if(!s.manager||!s.info){error="Download and verify the update first.";return false;}
    const auto apply=reinterpret_cast<decltype(&vpkc_wait_exit_then_apply_updates)>(s.lib.resolve("vpkc_wait_exit_then_apply_updates"));
    if(!apply||!apply(s.manager,s.info->TargetFullRelease,false,true,nullptr,0)){error=sdkError(s.lib);return false;}
    return true;
}
}
