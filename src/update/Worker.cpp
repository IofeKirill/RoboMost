#include "Update.h"
#include "DesktopBuildSettings.h"
#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <qt_windows.h>
#include <shlobj.h>
#include <cwchar>
#include <QElapsedTimer>
using namespace studio::updates;
namespace {
// The worker runs from an isolated copy with QtCore only. The shell dialog
// remains responsive while hashes and transactional moves run synchronously.
class InstallWindow {
    IProgressDialog *dialog=nullptr;
    HRESULT com=E_FAIL;
    QElapsedTimer clock;
    int language=0;
public:
    explicit InstallWindow(const QString &root){
        wchar_t lang[32]={};
        auto ini=QDir::toNativeSeparators(root+"/RoboMostAlpha.install.ini").toStdWString();
        GetPrivateProfileStringW(L"Localization",L"Language",L"ru",lang,32,ini.c_str());
        const wchar_t *names[]={L"ru",L"en",L"be",L"kk",L"zh-Hans"};
        for(int i=0;i<5;i++)if(!_wcsicmp(lang,names[i]))language=i;
        com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        if(FAILED(com))return;
        if(FAILED(CoCreateInstance(CLSID_ProgressDialog,nullptr,CLSCTX_INPROC_SERVER,
                                    IID_IProgressDialog,reinterpret_cast<void**>(&dialog))))return;
        dialog->SetTitle(L"RoboMost");
        dialog->StartProgressDialog(nullptr,nullptr,PROGDLG_NOTIME|PROGDLG_NOCANCEL|PROGDLG_NOMINIMIZE,nullptr);
        clock.start();
    }
    void update(Phase phase,int done,int total) noexcept {
        if(!dialog || total<=0 || (done && done<total && clock.elapsed()<75))return;
        clock.restart();
        static const wchar_t *labels[][5]={
            {L"Проверка файлов",L"Checking files",L"Праверка файлаў",L"Файлдарды тексеру",L"正在检查文件"},
            {L"Подготовка файлов",L"Preparing files",L"Падрыхтоўка файлаў",L"Файлдарды дайындау",L"正在准备文件"},
            {L"Установка файлов",L"Installing files",L"Усталяванне файлаў",L"Файлдарды орнату",L"正在安装文件"}};
        wchar_t counts[96]={};
        swprintf(counts,96,L"%d / %d    ·    %d%%",done,total,int(100LL*done/total));
        dialog->SetLine(1,labels[int(phase)][language],FALSE,nullptr);
        dialog->SetLine(2,counts,FALSE,nullptr);
        dialog->SetProgress64(done,total);
    }
    ~InstallWindow(){
        if(dialog){dialog->StopProgressDialog();dialog->Release();}
        if(SUCCEEDED(com))CoUninitialize();
    }
};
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
        InstallWindow progress(root);
        if(stage=="--recover")recover(root);
        else install(root,DesktopVersion,stage,pinnedKey(),{},
            [&](Phase phase,int n,int total){progress.update(phase,n,total);});
        registerVersion(root);
        return 0;
    } catch(const std::exception &e) {
        const auto detail=QString::fromUtf8(e.what()).toStdWString();
        MessageBoxW(nullptr,detail.c_str(),L"RoboMost Update",MB_OK|MB_ICONERROR);
        return 1;
    } catch(...){return 1;}
}
