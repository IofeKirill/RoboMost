#include "Update.h"
#include "DesktopBuildSettings.h"
#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <qt_windows.h>
using namespace studio::updates;
namespace {
void registerVersion(const QString &root) {
    auto doc=QJsonDocument::fromJson(readBounded(root+"/"+ownership,maxManifest)).object();
    const auto version=doc["version"].toString();
    if(!stable(version))throw Error("Invalid inventory");
    const auto dir=QDir::toNativeSeparators(root).toStdWString();
    const auto marker=dir+L"\\RoboMostAlpha.install.ini";
    const bool machine=GetPrivateProfileIntW(L"RoboMost Alpha",L"MachineInstall",2,marker.c_str())==1;
    const auto sub=L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RoboMostAlpha";
    HKEY h;
    if(RegOpenKeyExW(machine?HKEY_LOCAL_MACHINE:HKEY_CURRENT_USER,sub,0,KEY_WOW64_64KEY|KEY_QUERY_VALUE|KEY_SET_VALUE,&h))throw Error("Registry");
    wchar_t value[32768]={};DWORD len=sizeof(value);
    auto v=version.toStdWString();
    bool ok=RegGetValueW(h,nullptr,L"InstallLocation",RRF_RT_REG_SZ,nullptr,value,&len)==ERROR_SUCCESS &&
        !_wcsicmp(value,dir.c_str())&&RegSetValueExW(h,L"DisplayVersion",0,REG_SZ,
         reinterpret_cast<const BYTE*>(v.c_str()),DWORD((v.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
    RegCloseKey(h);
    if(!ok)throw Error("Registration");
}
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try {
        QDir dir(QCoreApplication::applicationDirPath());
        if(dir.dirName()!=".robomost-worker"||!dir.cdUp()||argc!=2)return 2;
        const auto root=dir.absolutePath();
        const auto stage=QDir::fromNativeSeparators(app.arguments().at(1));
        if(stage=="--recover")recover(root);
        else install(root,DesktopVersion,stage,pinnedKey());
        registerVersion(root);
        return 0;
    } catch(...){return 1;}
}
