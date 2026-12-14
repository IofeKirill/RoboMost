// Fixed, statically linked bootstrap. The unelevated instance owns the restart.
// Never execute anything from the download directory, even for per-user installs.
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include <cwctype>
#include <stdexcept>
namespace {
using Str=std::wstring;
const wchar_t *reg=L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RoboMostAlpha";
const wchar_t *files[]={L"Qt6Core.dll",L"libgcc_s_seh-1.dll",L"libstdc++-6.dll",L"libwinpthread-1.dll",L"RoboMostUpdate.exe"};
void need(bool x){if(!x)throw std::runtime_error("maintenance");}
Str join(const Str &a,const Str &b){return a+L"\\"+b;}
Str quote(const Str &arg){return L"\""+arg+L"\"";}
bool same(const Str&a,const Str&b){return !_wcsicmp(a.c_str(),b.c_str());}
bool exists(const Str&p){return GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES;}
void safe(const Str &p,bool dir){
    need(p.size()>3 && iswalpha(p[0]) && p[1]==':' && p[2]=='\\' && p.find_first_of(L"\"/:",2)==Str::npos);
    for(size_t i=3;i<p.size();){
        auto end=p.find(L'\\',i);
        auto part=p.substr(i,end-i);
        need(!part.empty() && part.back()!=L'.' && part.back()!=' ');
        auto attr=GetFileAttributesW(p.substr(0,end).c_str());
        need(attr!=INVALID_FILE_ATTRIBUTES && !(attr&FILE_ATTRIBUTE_REPARSE_POINT));
        if(end==Str::npos){need(bool(attr&FILE_ATTRIBUTE_DIRECTORY)==dir);return;}
        i=end+1;
    }
    need(false);
}
bool elevated(){
    TOKEN_ELEVATION info{};DWORD len=0;HANDLE h;
    need(OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&h));
    bool ok=GetTokenInformation(h,TokenElevation,&info,sizeof(info),&len);
    CloseHandle(h);need(ok);return info.TokenIsElevated;
}
bool systemRoot(const Str &root){
    wchar_t pf[MAX_PATH]={};
    for(int id:{CSIDL_PROGRAM_FILES,CSIDL_PROGRAM_FILESX86}){
        if(SUCCEEDED(SHGetFolderPathW(nullptr,id,nullptr,SHGFP_TYPE_CURRENT,pf))){
            const auto prefix=Str(pf)+L"\\";
            if(same(root.substr(0,prefix.size()),prefix))return true;
        }
    }
    return false;
}
void registered(const Str &root,bool machine){
    wchar_t value[32768]={};DWORD len=sizeof(value);
    need(RegGetValueW(machine?HKEY_LOCAL_MACHINE:HKEY_CURRENT_USER,reg,L"InstallLocation",RRF_RT_REG_SZ|RRF_SUBKEY_WOW6464KEY,
        nullptr,value,&len)==ERROR_SUCCESS && same(value,root));
    need(systemRoot(root)==machine);
}
bool run(const Str &exe,const Str &args,const Str &dir,bool admin,bool wait){
    safe(exe,false);
    SHELLEXECUTEINFOW sh{sizeof(sh)};
    sh.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;
    sh.lpVerb=admin?L"runas":L"open";sh.lpFile=exe.c_str();sh.lpParameters=args.c_str();
    sh.lpDirectory=dir.c_str();sh.nShow=SW_SHOWNORMAL;
    if(!ShellExecuteExW(&sh)||!sh.hProcess)return false;
    DWORD result=0;
    bool ok=!wait||(WaitForSingleObject(sh.hProcess,INFINITE)==WAIT_OBJECT_0 &&
        GetExitCodeProcess(sh.hProcess,&result) && result==0);
    CloseHandle(sh.hProcess);return ok;
}
void cleanStage(const Str &stage){
    safe(stage,true);
    WIN32_FIND_DATAW f{};
    HANDLE h=FindFirstFileW(join(stage,L"*").c_str(),&f);
    if(h==INVALID_HANDLE_VALUE)return;
    do{
        Str name=f.cFileName;
        if(f.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))continue;
        if(name==L"release.json" || (name.size()==64 && name.find_first_not_of(L"0123456789abcdef")==Str::npos))
            DeleteFileW(join(stage,name).c_str());
    }while(FindNextFileW(h,&f));
    FindClose(h); RemoveDirectoryW(stage.c_str());
}
void startWorker(const Str &root,const Str &stage,bool machine){
    need(machine==elevated());
    registered(root,machine);
    const auto temp=join(root,L".robomost-worker");
    const auto repair=join(root,L".robomost-repair");
    const bool restoring=exists(repair);
    if(!restoring)need(!stage.empty());
    if(!CreateDirectoryW(temp.c_str(),nullptr))need(GetLastError()==ERROR_ALREADY_EXISTS);
    safe(temp,true);
    for(auto f:files){
        auto copy=join(temp,f);
        if(!restoring || !exists(copy)){
            auto src=join(root,f);
            safe(src,false);
            if(exists(copy)){safe(copy,false);need(DeleteFileW(copy.c_str()));}
            need(CopyFileW(src.c_str(),copy.c_str(),TRUE));
        }
        safe(copy,false);
    }
    auto exe=join(temp,files[4]);
    Str cmd=quote(exe)+L" "+(restoring?L"--recover":quote(stage));
    STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
    need(CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,temp.c_str(),&si,&pi));
    CloseHandle(pi.hThread);
    DWORD code=1;
    bool ok=WaitForSingleObject(pi.hProcess,INFINITE)==WAIT_OBJECT_0 && GetExitCodeProcess(pi.hProcess,&code) && code==0;
    CloseHandle(pi.hProcess);
    if(!exists(repair)){
        for(auto f:files)DeleteFileW(join(temp,f).c_str());
        RemoveDirectoryW(temp.c_str());
    }
    need(ok);
}
void warning(const Str &marker){
    wchar_t lang[32]={};
    GetPrivateProfileStringW(L"Localization",L"Language",L"ru",lang,32,marker.c_str());
    const wchar_t *msg=L"Не удалось завершить обновление. Если RoboMost не открывается, запустите RoboMostMaintenance.exe из папки программы.";
    if(same(lang,L"en"))msg=L"Update incomplete. If RoboMost cannot start, run RoboMostMaintenance.exe in the application folder.";
    if(same(lang,L"be"))msg=L"Абнаўленне не завершана. Калі RoboMost не адкрываецца, запусціце RoboMostMaintenance.exe з папкі праграмы.";
    if(same(lang,L"kk"))msg=L"Жаңарту аяқталмады. RoboMost ашылмаса, бағдарлама қалтасынан RoboMostMaintenance.exe файлын іске қосыңыз.";
    if(same(lang,L"zh-Hans"))msg=L"未能完成更新。如果无法启动 RoboMost，请从程序文件夹中运行 RoboMostMaintenance.exe。";
    MessageBoxW(nullptr,msg,L"RoboMost",MB_OK|MB_ICONWARNING);
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,LPWSTR,int){
    SetDllDirectoryW(L"");
    wchar_t path[32768]={};auto n=GetModuleFileNameW(nullptr,path,32768);
    if(!n||n>=32768)return 1;
    const auto root=Str(path).substr(0,Str(path).rfind(L'\\'));
    const auto marker=join(root,L"RoboMostAlpha.install.ini");
    bool bootstrap=false;
    try{
        int argc=0;auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);need(argv && argc>0);
        std::vector<Str> a(argv,argv+argc);LocalFree(argv);
        bootstrap=argc==3 && a[1]==L"--bootstrap";
        need(bootstrap || argc==1 || (argc==4 && a[1]==L"--wait"));
        safe(path,false);safe(marker,false);
        need(same(path,join(root,L"RoboMostMaintenance.exe")));
        const auto mode=GetPrivateProfileIntW(L"RoboMost Alpha",L"MachineInstall",2,marker.c_str());
        need(mode<2);registered(root,mode==1);
        Str stage=argc==1?L"":a.back();
        if(stage==L"--recover")stage.clear();
        if(!stage.empty()){
            safe(stage,true);
            auto name=stage.substr(stage.rfind(L'\\')+1);
            need(name.size()==21 && name.substr(0,9)==L"RoboMost-" &&
                name.find_first_not_of(L"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ",9)==Str::npos);
        }else need(exists(join(root,L".robomost-repair")));
        if(bootstrap){
            HANDLE lock=CreateMutexW(nullptr,TRUE,L"Local\\RoboMostMaintenanceLock");
            need(lock && GetLastError()!=ERROR_ALREADY_EXISTS);
            startWorker(root,stage,mode==1);
            CloseHandle(lock);return 0;
        }
        need(!elevated());
        if(argc==4){
            auto pid=wcstoul(a[2].c_str(),nullptr,10);need(pid!=0);
            auto process=OpenProcess(SYNCHRONIZE,FALSE,pid);
            if(process){
                auto result=WaitForSingleObject(process,90000);
                CloseHandle(process);need(result==WAIT_OBJECT_0);
            }else need(GetLastError()==ERROR_INVALID_PARAMETER);
        }
        bool ok=run(path,L"--bootstrap "+(stage.empty()?L"--recover":quote(stage)),root,mode==1,true);
        if(!stage.empty())try{cleanStage(stage);}catch(...){}
        if(!ok)warning(marker);
        if(!exists(join(root,L".robomost-repair\\pending.json")))
            need(run(join(root,L"RoboMost.exe"),L"",root,false,false));
        return ok?0:1;
    } catch(...){if(!bootstrap)warning(marker);return 1;}
}
