#pragma once
#include <commctrl.h>
#include <shellapi.h>
// Use the existing NSIS install page. Its status and progress controls are
// children of the page, not of the top-level wizard.
static HWND owner=nullptr, statusLabel=nullptr, progressBar=nullptr;
enum class Stage { Inspect, Check, Copy, Start, Migrate, Prepare, Done };
static const wchar_t* stageName(Stage stage){
    static const wchar_t* names[][5]={
      {L"Проверка версии и компонентов",L"Checking version and components",L"Праверка версіі і кампанентаў",L"Нұсқа мен құрамдастарды тексеру",L"正在检查版本和组件"},
      {L"Проверка файлов",L"Checking files",L"Праверка файлаў",L"Файлдарды тексеру",L"正在检查文件"},
      {L"Замена файлов",L"Updating files",L"Замена файлаў",L"Файлдарды жаңарту",L"正在更新文件"},
      {L"Проверка запуска",L"Checking startup",L"Праверка запуску",L"Іске қосуды тексеру",L"正在检查启动"},
      {L"Перенос настроек",L"Migrating settings",L"Перанос налад",L"Баптауларды тасымалдау",L"正在迁移设置"},
      {L"Подготовка симулятора",L"Preparing simulator",L"Падрыхтоўка сімулятара",L"Симуляторды дайындау",L"正在准备模拟器"},
      {L"Готово",L"Done",L"Гатова",L"Дайын",L"完成"}
    };
    return names[static_cast<int>(stage)][lang];
}
static BOOL CALLBACK findControls(HWND h,LPARAM){
    wchar_t kind[64]={};
    GetClassNameW(h,kind,64);
    if(GetDlgCtrlID(h)==1004 && !_wcsicmp(kind,PROGRESS_CLASSW))progressBar=h;
    if(GetDlgCtrlID(h)==1006 && !_wcsicmp(kind,L"Static"))statusLabel=h;
    return TRUE;
}
static bool attachWizard(){
    int n=0;
    auto args=CommandLineToArgvW(GetCommandLineW(),&n);
    if(!args)throw std::runtime_error("Arguments");
    const bool quick=n>=2 && wstring(args[1])==L"--quick";
    if(n>=3){
        auto h=reinterpret_cast<HWND>(static_cast<UINT_PTR>(wcstoull(args[2],nullptr,10)));
        wchar_t kind[64]={};
        if(GetClassNameW(h,kind,64) && !_wcsicmp(kind,L"#32770")){
            owner=h;
            EnumChildWindows(owner,findControls,0);
        }
    }
    LocalFree(args);
    return quick;
}
static void showStage(Stage id,int percent,const wstring& detail={}){
    if(!owner)return;
    wstring text=stageName(id);text+=detail;
    DWORD_PTR value=0;
    constexpr UINT opts=SMTO_ABORTIFHUNG|SMTO_BLOCK;
    if(!statusLabel)text=wstring(caption)+L" · "+text;
    SendMessageTimeoutW(statusLabel?statusLabel:owner,WM_SETTEXT,0,reinterpret_cast<LPARAM>(text.c_str()),opts,300,&value);
    if(progressBar && SendMessageTimeoutW(progressBar,PBM_GETRANGE,FALSE,0,opts,300,&value) && value)
        SendMessageTimeoutW(progressBar,PBM_SETPOS,value*percent/100,0,opts,300,&value);
}
static Progress counter(Stage id,int from,int to){
    return [id,from,to,last=ULONGLONG(0)](size_t n,size_t total)mutable{
        ULONGLONG now=GetTickCount64();
        if(n>0 && n<total && last && now-last<100)return;
        last=now;
        showStage(id,from+(total?int((to-from)*n/total):0),L"   "+std::to_wstring(n)+L" / "+std::to_wstring(total));
    };
}
struct Timings {
    ULONGLONG start=GetTickCount64();
    std::ostringstream data;
    void mark(const char* item){ data<<item<<" "<<(GetTickCount64()-start)<<" ms\n"; }
    void save(const fs::path& backup){
        // No project paths, device information or user data in this log.
        auto log=backup/"update-timing.txt";
        if (!fs::exists(backup)||fs::exists(log))return;
        std::ofstream out(log);
        out<<data.str();
    }
};
