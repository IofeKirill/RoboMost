#define NOMINMAX
#include "apply.hpp"
#include "inventory.hpp"
#include "compatibility.hpp"
#include "delta.hpp"
#include "groups.hpp"
#include <shlobj.h>
#include <commdlg.h>
#include <tlhelp32.h>
#include <bcrypt.h>
#include <array>
#include <memory>
#include <string>
using namespace update;
using std::wstring;
static constexpr auto caption=L"RoboMost 1.0.0";
static int lang=0;
#include "progress.hpp"
static const wchar_t* message(int id){

    static const wchar_t* const table[][5]={
      {L"Выбери RoboMost.exe из установленной версии 0.8.1 / 1.0.0",L"Select the installed RoboMost 0.8.1 / 1.0.0 executable",L"Выберы RoboMost.exe версіі 0.8.1 / 1.0.0",L"Орнатылған 0.8.1 / 1.0.0 нұсқасының RoboMost.exe файлын таңдаңыз",L"选择已安装的 RoboMost 0.8.1 / 1.0.0 程序"},
      {L"Обновить RoboMost до 1.0.0? Папки проектов будут объединены в «Документы\\RoboMost». Копия заменённых файлов останется в папке программы.\n\n",L"Update RoboMost to 1.0.0? Projects will be merged into Documents\\RoboMost. Replaced files will be backed up in the application folder.\n\n",L"Абнавіць RoboMost да 1.0.0? Праекты будуць перанесены ў Дакументы\\RoboMost. Копіі замененых файлаў застануцца ў папцы праграмы.\n\n",L"RoboMost 1.0.0 нұсқасына жаңарту керек пе? Жобалар Құжаттар\\RoboMost қалтасына көшіріледі. Ауыстырылған файлдар көшірмесі бағдарлама қалтасында қалады.\n\n",L"更新到 RoboMost 1.0.0？项目将合并至文档\\RoboMost。替换的文件将备份到程序目录。\n\n"},
      {L"Закрой RoboMost и повтори попытку.",L"Close RoboMost and retry.",L"Закрый RoboMost і паўтары спробу.",L"RoboMost қолданбасын жауып, әрекетті қайталаңыз.",L"请关闭 RoboMost 后重试。"},
      {L"Эта сборка RoboMost.exe не поддерживается. Проверьте, что выбрана папка установленной версии 0.8.1 или 1.0.0. Файлы не изменены.",L"Unsupported RoboMost.exe build. Select an installed copy of 0.8.1 or 1.0.0. No files were changed.",L"Гэта зборка RoboMost.exe не падтрымліваецца. Выберыце ўсталяваную версію 0.8.1 ці 1.0.0. Файлы не зменены.",L"RoboMost.exe жинағына қолдау көрсетілмейді. Орнатылған 0.8.1 немесе 1.0.0 нұсқасын таңдаңыз. Файлдар өзгерген жоқ.",L"不支持此 RoboMost.exe。请选择已安装的 0.8.1 或 1.0.0 版本。未更改任何文件。"},
      {L"Установлен RoboMost 1.0.0.",L"RoboMost 1.0.0 is installed.",L"Усталяваны RoboMost 1.0.0.",L"RoboMost 1.0.0 орнатылды.",L"已安装 RoboMost 1.0.0。"},
      {L"Обновление не завершено. Проверь права на папку и свободное место. Резервные копии хранятся в папке программы.",L"Update failed. Check folder permissions and free space. Backups are kept in the program folder.",L"Правер правы на папку і вольнае месца. Копіі захоўваюцца ў папцы праграмы.",L"Қалта рұқсаттары мен бос орынды тексеріңіз. Көшірмелер бағдарлама қалтасында сақталады.",L"更新未完成。请检查文件夹权限和可用空间。备份保留在程序目录中。"},
      {L"Часть данных не удалось перенести. Закрой открытые файлы и перезапусти RoboMost. Не удаляй старые папки.",L"Migration is incomplete. Close open files and restart RoboMost. Keep the old folders.",L"Перанос не завершаны. Закрый файлы і перазапусці RoboMost. Не выдаляй старыя папкі.",L"Көшіру аяқталмады. Файлдарды жауып, RoboMost қолданбасын қайта іске қосыңыз. Ескі қалталарды сақтаңыз.",L"迁移未完成。请关闭文件并重新启动 RoboMost，保留原文件夹。"},
      {L"Предварительная сборка не удалась. Первый запуск программы в симуляторе может занять больше времени.",L"Precompilation failed. The first simulation may take longer.",L"Папярэдняя зборка не ўдалася. Першы запуск можа заняць больш часу.",L"Алдын ала құрастыру сәтсіз аяқталды. Алғашқы іске қосу ұзағырақ болуы мүмкін.",L"预编译失败，首次运行仿真可能需要较长时间。"},
      {L"Файлы программы изменены или отсутствуют. Обновление остановлено до замены файлов. Проверьте установку RoboMost.",L"Application files are missing or modified. The update stopped before replacing any files. Check your RoboMost installation.",L"Файлы праграмы зменены або адсутнічаюць. Абнаўленне спынена да замены файлаў. Праверце ўсталяванне RoboMost.",L"Бағдарлама файлдары өзгертілген немесе жоқ. Жаңарту файлдарды ауыстыруға дейін тоқтатылды. RoboMost орнатылымын тексеріңіз.",L"程序文件已更改或缺失。更新已在替换任何文件之前停止。请检查 RoboMost 安装。"},
      {L"Не удалось определить установленные компоненты RoboMost. Проверьте файл *.install.ini в папке программы. Файлы не изменены.",L"Could not identify installed components. Check the *.install.ini file in the application folder. No files were changed.",L"Не ўдалося вызначыць усталяваныя кампаненты RoboMost. Праверце файл *.install.ini у папцы праграмы. Файлы не зменены.",L"Орнатылған құрамдастар анықталмады. Бағдарлама қалтасындағы *.install.ini файлын тексеріңіз. Файлдар өзгерген жоқ.",L"无法确定已安装的组件。请检查程序目录中的 *.install.ini 文件。未更改任何文件。"},
      {L"Установить обновление RoboMost 1.0.0 с исправлениями симуляции? Резервная копия заменённых файлов останется в папке программы.\n\n",L"Install the RoboMost 1.0.0 simulation fixes? Replaced files will be backed up in the application folder.\n\n",L"Усталяваць выпраўленні сімуляцыі RoboMost 1.0.0? Копія замененых файлаў застанецца ў папцы праграмы.\n\n",L"RoboMost 1.0.0 симуляция түзетулерін орнату керек пе? Ауыстырылған файлдардың көшірмесі бағдарлама қалтасында сақталады.\n\n",L"安装 RoboMost 1.0.0 仿真修复？被替换的文件将备份到程序目录。\n\n"}
    };
    return table[id][lang];
}
static int prompt(int n,UINT flags=MB_OK|MB_ICONERROR){return MessageBoxW(owner,message(n),caption,flags|MB_SETFOREGROUND);}
struct HashProvider {
    BCRYPT_ALG_HANDLE handle=nullptr;
    HashProvider(){
        if(BCryptOpenAlgorithmProvider(&handle,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)
            throw std::runtime_error("SHA-256 unavailable");
    }
    ~HashProvider(){BCryptCloseAlgorithmProvider(handle,0);}
};
static std::string digest(const fs::path& file){
    std::ifstream input(file,std::ios::binary);
    if(!input) return {};
    static HashProvider alg;
    BCRYPT_HASH_HANDLE hash=nullptr;
    bool ok=BCryptCreateHash(alg.handle,&hash,nullptr,0,nullptr,0,0)>=0;
    std::array<unsigned char,32768> buf;
    while(ok && input) {
        input.read(reinterpret_cast<char*>(buf.data()),buf.size());
        if(input.gcount()) ok=BCryptHashData(hash,buf.data(),ULONG(input.gcount()),0)>=0;
    }
    ok=ok && input.eof() && BCryptFinishHash(hash,buf.data(),32,0)>=0;
    if(hash) BCryptDestroyHash(hash);
    std::string result;
    const char* digits="0123456789abcdef";
    if(ok) for(int i=0;i<32;++i){result+=digits[buf[i]>>4];result+=digits[buf[i]&15];}
    return result;
}
static bool active(){
    auto h=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(h==INVALID_HANDLE_VALUE) return true;
    PROCESSENTRY32W e{};e.dwSize=sizeof(e);bool found=false;
    for(BOOL ok=Process32FirstW(h,&e);ok;ok=Process32NextW(h,&e))
        if(!_wcsicmp(e.szExeFile,L"RoboMost.exe")){found=true;break;}
    CloseHandle(h);return found;
}
static wstring key(const wchar_t* name){
    return wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\")+name;
}
static fs::path location(HKEY hive,const wchar_t* name){
    wchar_t path[32768]={}; DWORD bytes=sizeof(path);
    if(RegGetValueW(hive,key(name).c_str(),L"InstallLocation",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,nullptr,path,&bytes)==ERROR_SUCCESS) return path;
    return {};
}
static constexpr const wchar_t* profiles[]={L"RoboMostAlpha",L"RoboMostBeta",L"RoboMost"};
static fs::path choose(bool automaticOnly){
    std::vector<fs::path> choices;
    for(auto hive:{HKEY_CURRENT_USER,HKEY_LOCAL_MACHINE}) for(auto profile:profiles){
        auto path=location(hive,profile);
        if(!path.empty() && fs::is_regular_file(path/"RoboMost.exe") &&
           std::none_of(choices.begin(),choices.end(),[&](const auto& other){return !_wcsicmp(other.c_str(),path.c_str());}))
            choices.push_back(path);
    }
    if(choices.size()==1) return choices.front();
    if(automaticOnly)return {};
    wchar_t file[32768]={};
    OPENFILENAMEW dialog{};dialog.lStructSize=sizeof(dialog);dialog.hwndOwner=owner;dialog.lpstrFile=file;dialog.nMaxFile=32768;
    dialog.lpstrFilter=L"RoboMost.exe\0RoboMost.exe\0\0"; dialog.lpstrTitle=message(0);
    dialog.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_DONTADDTORECENT;
    if(GetOpenFileNameW(&dialog)&&!_wcsicmp(fs::path(file).filename().c_str(),L"RoboMost.exe"))
        return fs::path(file).parent_path();
    return {};
}
// Only adjust the old installer description on shortcuts for this exact install.
static void refreshLinks(const fs::path& root) {
    const HRESULT init = CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if(FAILED(init) && init!=RPC_E_CHANGED_MODE) return;
    const auto target=root/L"RoboMost.exe";
    for(int id:{CSIDL_DESKTOPDIRECTORY,CSIDL_PROGRAMS,CSIDL_COMMON_DESKTOPDIRECTORY,CSIDL_COMMON_PROGRAMS}){
        wchar_t folder[MAX_PATH]={};
        if(SHGetFolderPathW(nullptr,id,nullptr,SHGFP_TYPE_CURRENT,folder)!=S_OK)continue;
        auto file=fs::path(folder)/L"RoboMost.lnk";
        const auto attr=GetFileAttributesW(file.c_str());
        if(attr==INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))continue;
        IShellLinkW* link=nullptr;
        if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link))))continue;
        IPersistFile* persist=nullptr;
        if(SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&persist)))){
            wchar_t path[32768]={},desc[1024]={};
            if(SUCCEEDED(persist->Load(file.c_str(),STGM_READWRITE)) &&
               link->GetPath(path,32768,nullptr,SLGP_RAWPATH)==S_OK && !_wcsicmp(path,target.c_str()) &&
               link->GetDescription(desc,1024)==S_OK && !wcscmp(desc,L"RoboMost Beta") &&
               SUCCEEDED(link->SetDescription(L"RoboMost")) && SUCCEEDED(persist->Save(nullptr,TRUE)))
                SHChangeNotify(SHCNE_UPDATEITEM,SHCNF_PATHW,file.c_str(),nullptr);
            persist->Release();
        }
        link->Release();
    }
    if(SUCCEEDED(init)) CoUninitialize();
}
static void displayVersion(const fs::path& root){
    refreshLinks(root);
    for(auto hive:{HKEY_CURRENT_USER,HKEY_LOCAL_MACHINE}) for(auto profile:profiles){
        auto path=location(hive,profile);
        if(path.empty()||_wcsicmp(root.c_str(),path.c_str()))continue;
        HKEY k{};
        if(RegOpenKeyExW(hive,key(profile).c_str(),0,KEY_SET_VALUE,&k)==ERROR_SUCCESS){
            const wchar_t name[]=L"RoboMost",ver[]=L"1.0.0";
            RegSetValueExW(k,L"DisplayName",0,REG_SZ,reinterpret_cast<const BYTE*>(name),sizeof(name));
            RegSetValueExW(k,L"DisplayVersion",0,REG_SZ,reinterpret_cast<const BYTE*>(ver),sizeof(ver));
            RegCloseKey(k);
        }
    }
}
static DWORD launch(const fs::path& file, const wstring& arguments,const fs::path& cwd,Stage stage,int percent){
    showStage(stage,percent);
    wstring cmd=L"\""+file.wstring()+L"\" "+arguments;
    STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
    if(!CreateProcessW(file.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,cwd.c_str(),&si,&pi))return 999;
    CloseHandle(pi.hThread);
    const auto start=GetTickCount64();
    for(;;){
        auto state=WaitForSingleObject(pi.hProcess,1000);
        if(state==WAIT_OBJECT_0)break;
        if(state!=WAIT_TIMEOUT){CloseHandle(pi.hProcess);return 999;}
        auto sec=(GetTickCount64()-start)/1000;
        showStage(stage,percent,L"   "+std::to_wstring(sec/60)+L":"+(sec%60<10?L"0":L"")+std::to_wstring(sec%60));
        // Only this read-only probe belongs to the reversible transaction.
        if(stage==Stage::Start && sec>=45){
            TerminateProcess(pi.hProcess,999);
            WaitForSingleObject(pi.hProcess,5000);
            CloseHandle(pi.hProcess);
            return 999;
        }
    }
    DWORD code=999;GetExitCodeProcess(pi.hProcess,&code); CloseHandle(pi.hProcess);
    return code;
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,LPWSTR,int){
    auto id=PRIMARYLANGID(GetUserDefaultUILanguage());
    lang=id==LANG_ENGLISH?1:id==LANG_BELARUSIAN?2:id==LANG_KAZAK?3:id==LANG_CHINESE?4:0;
    try {
        wchar_t self[32768]={};GetModuleFileNameW(nullptr,self,32768);
        auto dir=fs::path(self).parent_path();
        const bool quick=attachWizard();
        showStage(Stage::Inspect,4);
        const auto root=choose(quick);
        if(root.empty())return quick?allGroups:0;
        checkPath(root);
        auto exe=root/"RoboMost.exe";
        fs::path marker;
        unsigned mask=0;
        for(auto p:profiles) {
            const auto candidate=root/(wstring(p)+L".install.ini");
            checkPath(candidate);
            if(!fs::is_regular_file(candidate) ||
               GetPrivateProfileIntW(L"Components",L"Schema",0,candidate.c_str())!=2)continue;
            const auto selected=GetPrivateProfileIntW(L"Components",L"Selected",0,candidate.c_str());
            if(!validSelection(selected))continue;
            mask=selected;
            marker=candidate;
            break;
        }
        if(marker.empty()){prompt(9);return 1;}
        wchar_t locale[32]={};
        if(GetPrivateProfileStringW(L"Localization",L"Language",L"",locale,32,marker.c_str())){
            int n=0;for(auto code:{L"ru",L"en",L"be",L"kk",L"zh-Hans"}){if(!_wcsicmp(code,locale))lang=n;++n;}
        }
        showStage(Stage::Inspect,6);
        checkPath(exe);
        auto installed=digest(exe);
        const auto base=executableChange();
        bool refresh=false;
        if(installed==NEW_SHA){
            try {
                if(base)verifyInstalledDelta(root,true,digest,counter(Stage::Check,10,95),mask);
                displayVersion(root);
                showStage(Stage::Done,100);
                prompt(4,MB_OK|MB_ICONINFORMATION);return 0;
            } catch(const ModifiedFile&) {

                if(installed!="36d38ed8bb354e8de24f07c1bf18ea8c97291b8436f5f1dca1f86da202ccc8b2" || !(mask&2056)) throw;
                verifyInstalledDelta(root,false,digest,{},mask,true);
                refresh=true;

            }
        }
        const bool recent=base && (installed==base->before || refresh);
        if(!recent && !cumulativeBaseline(installed)){
            std::wstring info=message(3);
            if(!installed.empty())info+=L"\n\nRoboMost.exe  ·  SHA-256  "+std::wstring(installed.begin(),installed.begin()+12)+L"…";
            MessageBoxW(owner,info.c_str(),caption,MB_OK|MB_ICONERROR|MB_SETFOREGROUND);
            return 1;
        }
        const auto payload=dir/"payload";
        const auto index=dir/"install.tsv";
        const auto inventory=recent?deltaInventory(index,root,mask,INDEX_SHA,digest,refresh):std::string{};
        const bool fast=!inventory.empty();
        // Return before prompting. NSIS extracts only the requested groups, then
        // launches this helper again. No untrusted state passes between phases.
        if(quick&&!recent)return requestGroups(mask,root);
        if(MessageBoxW(owner,(wstring(message(recent?10:1))+root.wstring()).c_str(),caption,
                       MB_ICONQUESTION|MB_YESNO|MB_SETFOREGROUND)!=IDYES)return 0;
        while(active())if(prompt(2,MB_ICONWARNING|MB_RETRYCANCEL)!=IDRETRY)return 0;
        Timings timings;
        timings.mark(fast?"incremental":recent?"reindex":"cumulative");
        const auto backup=root/(L"RoboMost-backup-"+std::to_wstring(GetTickCount64()));
        auto validate=[&](){
            timings.mark("files");
            const bool ok=launch(exe,L"--check-installation",root,Stage::Start,fast?94:83)==0;
            timings.mark(ok?"startup":"startup-failed");
            return ok;
        };
        try {
            if(recent) verifyInstalledDelta(root,false,digest,counter(Stage::Check,8,fast?48:12),mask,refresh,true);
            if(fast){
                timings.mark("verified");
                applyDelta(root,payload,backup,inventory,digest,validate,counter(Stage::Copy,50,91),mask);
            }else{
                showStage(Stage::Check,12);
                // Rebuild an unavailable/unrecognised inventory from disk. For
                // recent installations use only the verified simulation changes.
                std::set<std::string> only;
                if(recent)for(const auto& item:selectedChanges(mask))only.insert(item.path);
                const auto files=buildInventory(index,root,payload,mask,INDEX_SHA,digest,
                                      counter(Stage::Check,12,65),recent?&only:nullptr);
                timings.mark("verified");
                apply(root,payload,recent?0:mask,backup,[&](){
                    if(base){try {verifyInstalledDelta(root,true,digest,{},mask);}catch(const ModifiedFile&){return false;}}
                    return digest(exe)==NEW_SHA && digest(root/ownership)==digest(payload/"core"/ownership) && validate();
                },counter(Stage::Copy,65,81),&files);
            }
        } catch(...){
            timings.mark("failed");
            throw;
        }
        displayVersion(root);
        bool migration=true,warm=true;
        if(!recent){
            migration=launch(exe,L"--migrate-profile",root,Stage::Migrate,86)==0;
            timings.mark("profile");
            if(fs::exists(root/"runtime/ev3.h") && fs::exists(root/"toolchains/desktop/bin/g++.exe")){
                if(!fs::exists(root/"runtime/desktop-prebuilt/proof.json")||!fs::exists(root/"runtime/desktop-prebuilt/runtime.a")){
                    wchar_t system[32768]={};GetSystemDirectoryW(system,32768);
                    auto shell=fs::path(system)/"WindowsPowerShell/v1.0/powershell.exe";
                    auto params=L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \""+(dir/"prepare.ps1").wstring()+L"\" -Bundle \""+root.wstring()+L"\"";
                    launch(shell,params,dir,Stage::Prepare,90);
                }
                warm=launch(exe,L"--prepare-desktop",root,Stage::Prepare,96)==0;
                timings.mark("simulator");
            }
        }
        showStage(Stage::Done,100);
        try {timings.mark("complete");timings.save(backup);}catch(...){}
        wstring info=message(4);
        if(!migration)info+=wstring(L"\n\n")+message(6);
        if(!warm)info+=wstring(L"\n\n")+message(7);
        MessageBoxW(owner,info.c_str(),caption,MB_OK|MB_SETFOREGROUND|(migration&&warm?MB_ICONINFORMATION:MB_ICONWARNING));
        return 0;
    } catch(const ModifiedFile&){prompt(8);return 1;}
      catch(...){prompt(5);return 1;}
}
