Target amd64-unicode
SetCompressor /SOLID zlib
RequestExecutionLevel user

!include "MUI2.nsh"
!include "WinVer.nsh"
!include "FileFunc.nsh"
!include "Sections.nsh"
!include "${COMPONENT_DEFINITIONS}"
!ifndef WEBVIEW2_SETUP
    !ifndef WEBVIEW2_FIXED
        !include "nsDialogs.nsh"
        !define WEBVIEW2_DOWNLOAD "https://go.microsoft.com/fwlink/?linkid=2124701"
    !endif
!endif

!define APP "RoboMost Alpha"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\RoboMostAlpha"
!define DEFAULT_INSTALL_DIR "$LOCALAPPDATA\Programs\RoboMost Alpha"
!define INSTALL_MARKER "RoboMostAlpha.install.ini"
!define APP_VERSION "0.4.2-alpha"
Name "${APP}"
OutFile "${INSTALLER_FILE}"
InstallDir "${DEFAULT_INSTALL_DIR}"
AllowRootDirInstall false
VIProductVersion "0.4.2.0"
VIAddVersionKey /LANG=1049 "ProductName" "${APP}"
VIAddVersionKey /LANG=1049 "FileDescription" "Установщик RoboMost для альфа-теста"
VIAddVersionKey /LANG=1049 "ProductVersion" "${APP_VERSION}"
VIAddVersionKey /LANG=1049 "FileVersion" "0.4.2.0"
VIAddVersionKey /LANG=1049 "LegalCopyright" "© Иофе Кирилл Дмитриевич"

Var PreviousUserInstall
Var PreviousMachineInstall
Var PreviousInstall
Var ConfirmedDestination
Var ConfirmedInPlaceUpgrade
Var MachineInstall
Var SetupAttempt
Var IsAdmin
Var RemovedPrevious
Var UpgradeInstall
Var SelectedComponents
Var EstimatedSize

!define MUI_ICON "${APP_ICON}"
!define MUI_WELCOMEPAGE_TITLE "Установка RoboMost Alpha"
!define MUI_WELCOMEPAGE_TEXT "Тестовая сборка ${APP_VERSION}.$\r$\n$\r$\nВыбери нужные компоненты и папку для установки. Ярлыки RoboMost Alpha появятся на рабочем столе и в меню «Пуск»."
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_FUNCTION LaunchRoboMost
!define MUI_FINISHPAGE_RUN_TEXT "Запустить RoboMost Alpha"
!define MUI_PAGE_CUSTOMFUNCTION_PRE SkipPagesAfterElevation
!insertmacro MUI_PAGE_WELCOME
!define MUI_PAGE_CUSTOMFUNCTION_PRE SkipPagesAfterElevation
!define MUI_COMPONENTSPAGE_TEXT_TOP "Отметь нужные контроллеры в каждом семействе и выбери нужные режимы. Позже компоненты можно добавить, снова запустив установщик."
!insertmacro MUI_PAGE_COMPONENTS
!ifdef WEBVIEW2_DOWNLOAD
    Page custom ShowWebView2Page
!endif
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE ConfirmDestination
!define MUI_PAGE_CUSTOMFUNCTION_PRE SkipPagesAfterElevation
!define MUI_DIRECTORYPAGE_TEXT_TOP "Выбери папку для RoboMost Alpha. Для установки в Program Files Windows запросит права администратора."
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_PAGE_CUSTOMFUNCTION_SHOW ShowFinish
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Russian"

!ifdef WEBVIEW2_SETUP | WEBVIEW2_DOWNLOAD
!define WEBVIEW2_KEY "Software\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}"

Function ReadWebView2Version
    SetRegView 32
    ReadRegStr $0 HKLM "${WEBVIEW2_KEY}" "pv"
    SetRegView 64
    ${If} $MachineInstall != 1
        ${If} $0 == ""
        ${OrIf} $0 == "0.0.0.0"
            ReadRegStr $0 HKCU "${WEBVIEW2_KEY}" "pv"
        ${EndIf}
    ${EndIf}
FunctionEnd
!endif

!ifdef WEBVIEW2_SETUP
Function EnsureWebView2
    Call ReadWebView2Version
    ${If} $0 != ""
    ${AndIf} $0 != "0.0.0.0"
        Return
    ${EndIf}
    DetailPrint "Установка Microsoft Edge WebView2 для блоков и 3D…"
    InitPluginsDir
    SetOutPath "$PLUGINSDIR"
    File /oname=WebView2Setup.exe "${WEBVIEW2_SETUP}"
    ExecWait '"$PLUGINSDIR\WebView2Setup.exe" /silent /install' $1
    Delete "$PLUGINSDIR\WebView2Setup.exe"
    Call ReadWebView2Version
    ${If} $0 == ""
    ${OrIf} $0 == "0.0.0.0"
        SetErrorLevel 3
        !ifdef WEBVIEW2_OFFLINE
            MessageBox MB_OK|MB_ICONSTOP "Не удалось установить Microsoft Edge WebView2 для блоков и 3D. Перезагрузи компьютер и запусти установщик снова." /SD IDOK
        !else
            MessageBox MB_OK|MB_ICONSTOP "Для блоков и 3D нужен Microsoft Edge WebView2. Проверь подключение к интернету и запусти установщик снова." /SD IDOK
        !endif
        Abort
    ${EndIf}
FunctionEnd
!else ifdef WEBVIEW2_DOWNLOAD
Function ShowWebView2Page
    Call SkipPagesAfterElevation
    Call ReadSelectedComponents
    IntOp $0 $SelectedComponents & ${SELECTION_WEBVIEW2}
    ${If} $0 == 0
        Abort
    ${EndIf}
    Call ReadWebView2Version
    ${If} $0 != ""
    ${AndIf} $0 != "0.0.0.0"
        Abort
    ${EndIf}

    !insertmacro MUI_HEADER_TEXT "Microsoft Edge WebView2" "Компонент для блочного редактора и 3D-модели RoboMost"
    nsDialogs::Create 1018
    Pop $0
    ${If} $0 == error
        Abort
    ${EndIf}

    ${NSD_CreateLabel} 0 0 100% 27u "На этом компьютере не найден Microsoft Edge WebView2 Runtime. Для работы с блоками и 3D его нужно установить отдельно."
    Pop $0
    ${NSD_CreateLink} 0 36u 100% 14u "Скачать WebView2 Runtime x64 с сайта Microsoft"
    Pop $0
    ${NSD_OnClick} $0 OpenWebView2Download
    ${NSD_CreateLabel} 0 62u 100% 34u "Нажми «Далее», чтобы установить RoboMost. WebView2 можно установить сейчас или позже, перед работой с блоками и 3D."
    Pop $0
    nsDialogs::Show
FunctionEnd

Function OpenWebView2Download
    Pop $0
    ClearErrors
    ExecShell "open" "${WEBVIEW2_DOWNLOAD}"
    ${If} ${Errors}
        MessageBox MB_OK|MB_ICONINFORMATION "Открой эту ссылку в браузере:$\r$\n${WEBVIEW2_DOWNLOAD}"
    ${EndIf}
FunctionEnd
!endif

!macro CheckApplicationClosed directory
    ${If} ${FileExists} "${directory}\RoboMost.exe"
        ClearErrors
        FileOpen $0 "${directory}\RoboMost.exe" a
        ${If} ${Errors}
            SetErrorLevel 2
            MessageBox MB_OK|MB_ICONEXCLAMATION "Закрой RoboMost Alpha и повтори действие." /SD IDOK
            Abort
        ${EndIf}
        FileClose $0
    ${EndIf}
!macroend

Function .onInit
    ${IfNot} ${AtLeastWin10}
        MessageBox MB_OK|MB_ICONSTOP "Для RoboMost Alpha нужна Windows 10 или 11 x64." /SD IDOK
        Abort
    ${EndIf}
    SetShellVarContext current
    SetRegView 64
    System::Call 'shell32::IsUserAnAdmin() i .r0'
    StrCpy $IsAdmin $0
    ${GetParameters} $0
    ${GetOptions} $0 "/ElevatedSetup=" $SetupAttempt
    ${If} ${Errors}
        StrCpy $SetupAttempt ""
    ${ElseIf} $IsAdmin == 0
        SetErrorLevel 5
        Abort
    ${EndIf}
    ReadRegStr $PreviousUserInstall HKCU "${UNINSTALL_KEY}" "InstallLocation"
    ${IfNot} ${FileExists} "$PreviousUserInstall\RoboMost.exe"
        StrCpy $PreviousUserInstall ""
    ${EndIf}
    ReadRegStr $PreviousMachineInstall HKLM "${UNINSTALL_KEY}" "InstallLocation"
    ${IfNot} ${FileExists} "$PreviousMachineInstall\RoboMost.exe"
        StrCpy $PreviousMachineInstall ""
    ${EndIf}
    ${If} $SetupAttempt == ""
    ${AndIf} $INSTDIR == "${DEFAULT_INSTALL_DIR}"
        ${If} $PreviousUserInstall != ""
            StrCpy $INSTDIR "$PreviousUserInstall"
        ${ElseIf} $PreviousMachineInstall != ""
            StrCpy $INSTDIR "$PreviousMachineInstall"
        ${EndIf}
    ${EndIf}
    ${GetParameters} $0
    StrCpy $3 ${SELECTION_SCHEMA}
    ClearErrors
    ${GetOptions} $0 "/ComponentsV2=" $1
    ${If} ${Errors}
        ClearErrors
        ${GetOptions} $0 "/Components=" $1
        ${If} ${Errors}
            ReadINIStr $1 "$INSTDIR\${INSTALL_MARKER}" "Components" "Selected"
            ReadINIStr $3 "$INSTDIR\${INSTALL_MARKER}" "Components" "Schema"
        ${Else}
            StrCpy $3 1
        ${EndIf}
    ${EndIf}
    StrCpy $SelectedComponents ${SELECTION_ALL}
    IntFmt $2 "%d" $1
    ${If} $1 == $2
    ${AndIf} $2 >= 0
        ${If} $3 == ${SELECTION_SCHEMA}
            IntOp $0 $2 & ${SELECTION_ALL}
            ${If} $0 == $2
                StrCpy $SelectedComponents $2
            ${EndIf}
        ${ElseIf} $2 <= 15
            Call MigrateLegacyComponents
        ${EndIf}
    ${EndIf}
    Call RestoreSelectedComponents
FunctionEnd

!macro MigrateComponent previousBit currentBits
    IntOp $0 $2 & ${previousBit}
    ${If} $0 != 0
        IntOp $SelectedComponents $SelectedComponents | ${currentBits}
    ${EndIf}
!macroend

Function MigrateLegacyComponents
    StrCpy $SelectedComponents 0
    !insertmacro MigrateComponent 1 ${SELECTION_LEGO}
    !insertmacro MigrateComponent 2 ${SELECTION_ZMROBO}
    !insertmacro MigrateComponent 4 ${SELECTION_ARDUINO}
    !insertmacro MigrateComponent 8 ${SELECTION_SPATIAL}
FunctionEnd

Function SkipPagesAfterElevation
    ${If} $SetupAttempt != ""
        Abort
    ${EndIf}
FunctionEnd

Function ShowFinish
    ${If} $IsAdmin != 0
        ShowWindow $mui.FinishPage.Run ${SW_HIDE}
    ${EndIf}
FunctionEnd

Function LaunchRoboMost
    ${If} $IsAdmin == 0
        Exec '"$INSTDIR\RoboMost.exe"'
    ${EndIf}
FunctionEnd

Function NormalizeDestination
    System::Call 'kernel32::GetFullPathNameW(w "$INSTDIR", i ${NSIS_MAX_STRLEN}, w .r1, p 0) i .r0'
    ${If} $0 == 0
    ${OrIf} $0 >= ${NSIS_MAX_STRLEN}
        MessageBox MB_OK|MB_ICONEXCLAMATION "Проверь путь к папке для RoboMost Alpha." /SD IDOK
        Abort
    ${EndIf}
    ${GetRoot} "$1" $0
    ${If} $0 == ""
    ${OrIf} $1 == "$0"
    ${OrIf} $1 == "$0\"
        MessageBox MB_OK|MB_ICONEXCLAMATION "Выбери отдельную папку для RoboMost Alpha." /SD IDOK
        Abort
    ${EndIf}
    StrCpy $0 "$1" 1 -1
    ${If} $0 == "\"
        StrCpy $1 "$1" -1
    ${EndIf}
    StrCpy $INSTDIR "$1"
    ${If} $INSTDIR == "$PROGRAMFILES32"
    ${OrIf} $INSTDIR == "$PROGRAMFILES64"
        MessageBox MB_OK|MB_ICONEXCLAMATION "Выбери отдельную папку для RoboMost Alpha внутри Program Files." /SD IDOK
        Abort
    ${EndIf}
FunctionEnd

Function SelectInstallScope
    StrCpy $MachineInstall 0
    StrLen $0 "$PROGRAMFILES64\"
    StrCpy $1 "$INSTDIR" $0
    StrLen $0 "$PROGRAMFILES32\"
    StrCpy $2 "$INSTDIR" $0
    ${If} $1 == "$PROGRAMFILES64\"
    ${OrIf} $2 == "$PROGRAMFILES32\"
        StrCpy $MachineInstall 1
        StrCpy $PreviousInstall "$PreviousMachineInstall"
    ${Else}
        StrCpy $PreviousInstall "$PreviousUserInstall"
    ${EndIf}
    ${If} $SetupAttempt != ""
    ${AndIf} $MachineInstall == 0
        SetErrorLevel 5
        Abort
    ${EndIf}
FunctionEnd

Function CheckSystemPath
    ; Do not follow junctions when copying files with elevated privileges.
    StrCpy $2 "$INSTDIR"
    ${Do}
        System::Call 'kernel32::GetFileAttributesW(w r2) i .r0'
        ${If} $0 != -1
            IntOp $1 $0 & 0x400
            ${If} $1 != 0
                MessageBox MB_OK|MB_ICONEXCLAMATION "Выбери папку Program Files без символических ссылок и точек соединения." /SD IDOK
                Abort
            ${EndIf}
        ${EndIf}
        ${If} $2 == "$PROGRAMFILES64"
        ${OrIf} $2 == "$PROGRAMFILES32"
            Return
        ${EndIf}
        ${GetParent} "$2" $2
    ${LoopWhile} $2 != ""
    SetErrorLevel 5
    Abort
FunctionEnd

Function CheckDestinationWritable
    ${GetRoot} "$INSTDIR" $5
    StrCpy $2 "$INSTDIR"
    ${Do}
        ${If} $2 == "$5"
            ${ExitDo}
        ${EndIf}
        System::Call 'kernel32::GetFileAttributesW(w r2) i .r0 ?e'
        Pop $1
        ${If} $0 != -1
            IntOp $0 $0 & 0x10
            ${If} $0 == 0
                MessageBox MB_OK|MB_ICONEXCLAMATION "По выбранному пути находится файл. Выбери папку для RoboMost Alpha." /SD IDOK
                Abort
            ${EndIf}
            ${ExitDo}
        ${EndIf}
        ${If} $1 != 2
        ${AndIf} $1 != 3
            StrCpy $2 ""
            ${ExitDo}
        ${EndIf}
        ${GetParent} "$2" $2
    ${LoopWhile} $2 != ""

    ; CREATE_NEW and FILE_FLAG_DELETE_ON_CLOSE leave the directory unchanged.
    System::Call 'ole32::CoCreateGuid(g .r3) i .r0'
    ${If} $0 == 0
    ${AndIf} $2 != ""
        System::Call 'kernel32::CreateFileW(w "$2\RoboMost-$3.tmp", i 0x40010000, i 0, p 0, i 1, i 0x04000100, p 0) p .r4'
        System::Call 'kernel32::CloseHandle(p r4) i .r0'
        ${If} $0 != 0
            Return
        ${EndIf}
    ${EndIf}
    SetErrorLevel 5
    MessageBox MB_OK|MB_ICONEXCLAMATION "В эту папку нельзя записать файлы. Выбери папку с доступом на запись, например предложенную папку в профиле Windows." /SD IDOK
    Abort
FunctionEnd

Function CheckExistingDestination
    ${If} $INSTDIR != $PreviousInstall
        ReadINIStr $0 "$INSTDIR\${INSTALL_MARKER}" "RoboMost Alpha" "InstallLocation"
        ${If} $0 != $INSTDIR
            FindFirst $0 $1 "$INSTDIR\*"
            ${While} $1 != ""
                ${If} $1 != "."
                ${AndIf} $1 != ".."
                    FindClose $0
                    MessageBox MB_OK|MB_ICONEXCLAMATION "В этой папке уже есть файлы. Выбери пустую папку или создай новую." /SD IDOK
                    Abort
                ${EndIf}
                FindNext $0 $1
            ${EndWhile}
            FindClose $0
        ${EndIf}
    ${EndIf}
FunctionEnd

Function ConfirmRelocation
    ${If} $PreviousInstall == ""
    ${OrIf} $PreviousInstall == $INSTDIR
    ${OrIf} $ConfirmedDestination == $INSTDIR
        Return
    ${EndIf}
    ${If} $MachineInstall == 0
    ${AndIf} $IsAdmin != 0
        MessageBox MB_OK|MB_ICONEXCLAMATION "Для переноса личной копии запусти мастер обычным способом из своей учётной записи." /SD IDOK
        Abort
    ${EndIf}
    ReadINIStr $0 "$PreviousInstall\${INSTALL_MARKER}" "RoboMost Alpha" "InstallLocation"
    ${If} $PreviousInstall != "${DEFAULT_INSTALL_DIR}"
    ${AndIf} $0 != $PreviousInstall
        MessageBox MB_OK|MB_ICONEXCLAMATION "Удали предыдущую копию RoboMost Alpha через параметры Windows, затем выбери новую папку." /SD IDOK
        Abort
    ${EndIf}
    ${IfNot} ${FileExists} "$PreviousInstall\Uninstall.exe"
        MessageBox MB_OK|MB_ICONEXCLAMATION "Не найден файл удаления предыдущей копии. Для обновления оставь прежнюю папку." /SD IDOK
        Abort
    ${EndIf}
    !insertmacro CheckApplicationClosed "$PreviousInstall"
    MessageBox MB_YESNO|MB_ICONQUESTION "После установки в новую папку мастер удалит файлы предыдущей копии RoboMost Alpha.$\r$\n$\r$\n$PreviousInstall$\r$\n$\r$\nТвои проекты и настройки сохранятся. Продолжить?" /SD IDNO IDYES +2
    Abort
    StrCpy $ConfirmedDestination "$INSTDIR"
FunctionEnd

Function RemovePreviousInstall
    StrCpy $RemovedPrevious 1
    ${If} $PreviousInstall == ""
    ${OrIf} $PreviousInstall == $INSTDIR
        Return
    ${EndIf}
    SetOutPath "$TEMP"
    ClearErrors
    ExecWait '"$PreviousInstall\Uninstall.exe" /S _?=$PreviousInstall' $0
    ${If} ${Errors}
    ${OrIf} $0 != 0
    ${OrIf} ${FileExists} "$PreviousInstall\RoboMost.exe"
        StrCpy $RemovedPrevious 0
        Return
    ${EndIf}
    Delete "$PreviousInstall\Uninstall.exe"
    RMDir "$PreviousInstall"
FunctionEnd

Function ConfirmInPlaceUpgrade
    StrCpy $UpgradeInstall 0
    ${IfNot} ${FileExists} "$INSTDIR\RoboMost.exe"
        Return
    ${EndIf}
    ReadINIStr $0 "$INSTDIR\${INSTALL_MARKER}" "RoboMost Alpha" "InstallLocation"
    ${If} $0 != $INSTDIR
    ${OrIf} $PreviousInstall != $INSTDIR
    ${OrIfNot} ${FileExists} "$INSTDIR\Uninstall.exe"
    ${OrIfNot} ${FileExists} "$INSTDIR\distribution-manifest.json"
        SetErrorLevel 4
        MessageBox MB_OK|MB_ICONSTOP "Не удалось подтвердить установку RoboMost в этой папке. Удали её через параметры Windows или выбери другую папку." /SD IDOK
        Abort
    ${EndIf}
    System::Call 'kernel32::GetFileAttributesW(w "$INSTDIR\Uninstall.exe") i .r0'
    IntOp $1 $0 & 0x410
    ${If} $0 == -1
    ${OrIf} $1 != 0
        SetErrorLevel 4
        Abort
    ${EndIf}
    ${If} ${Silent}
        ${GetParameters} $0
        ClearErrors
        ${GetOptions} $0 "/Upgrade=" $1
        ${If} ${Errors}
        ${OrIf} $1 != "1"
            SetErrorLevel 4
            Abort
        ${EndIf}
    ${ElseIf} $ConfirmedInPlaceUpgrade != $INSTDIR
        MessageBox MB_YESNO|MB_DEFBUTTON1|MB_ICONQUESTION "В этой папке уже установлен RoboMost Alpha.$\r$\n$\r$\n$INSTDIR$\r$\n$\r$\nУдалить прежнюю версию и затем установить ${APP_VERSION}? Проекты и настройки сохранятся." /SD IDNO IDYES in_place_upgrade_confirmed
        SetErrorLevel 4
        Abort
    in_place_upgrade_confirmed:
        StrCpy $ConfirmedInPlaceUpgrade "$INSTDIR"
    ${EndIf}
    StrCpy $UpgradeInstall 1
FunctionEnd

Function UninstallInPlace
    ${If} $UpgradeInstall != 1
        Return
    ${EndIf}
    DetailPrint "Сохранение изменённых файлов проектов…"
    SetShellVarContext current
    StrCpy $2 "$DOCUMENTS\RoboMost\Update backups"
    ${If} $MachineInstall == 1
        SetShellVarContext all
    ${EndIf}
    nsExec::ExecToLog '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$PLUGINSDIR\install-components.ps1" -Mode BackupProjects -Directory "$INSTDIR" -Selection $SelectedComponents -BackupDirectory "$2"'
    Pop $0
    ${If} $0 != 0
        SetErrorLevel 4
        MessageBox MB_OK|MB_ICONSTOP "Не удалось сохранить изменённые файлы проектов. Удаление прежней версии отменено." /SD IDOK
        Abort
    ${EndIf}
    DetailPrint "Удаление прежней версии RoboMost Alpha…"
    SetOutPath "$TEMP"
    ClearErrors
    ExecWait '"$INSTDIR\Uninstall.exe" /S _?=$INSTDIR' $0
    ${If} ${Errors}
    ${OrIf} $0 != 0
    ${OrIf} ${FileExists} "$INSTDIR\RoboMost.exe"
        SetErrorLevel 4
        MessageBox MB_OK|MB_ICONSTOP "Не удалось удалить прежнюю версию. Установка новой версии остановлена." /SD IDOK
        Abort
    ${EndIf}
FunctionEnd

Function ElevateForProgramFiles
    ${If} ${Silent}
        SetErrorLevel 5
        Abort
    ${EndIf}
    SetShellVarContext current
    StrCpy $MachineInstall 0
    StrCpy $PreviousInstall "$PreviousUserInstall"
    Call ConfirmRelocation
    MessageBox MB_YESNO|MB_ICONQUESTION "Для выбранной папки нужны права администратора. RoboMost Alpha будет доступен всем пользователям этого компьютера.$\r$\n$\r$\nЗапросить права и продолжить установку?" IDYES +2
    Abort

    ; Only remove the old per-user copy after the elevated process registers success.
    System::Call 'kernel32::GetCurrentProcessId() i .r0'
    System::Call 'kernel32::GetTickCount64() l .r1'
    StrCpy $3 "$0-$1"
    Call ReadSelectedComponents
    SetOutPath "$WINDIR"
    HideWindow
    ClearErrors
    ExecShellWait "runas" "$EXEPATH" "/ElevatedSetup=$3 /ComponentsV2=$SelectedComponents /D=$INSTDIR" SW_SHOWNORMAL
    ${If} ${Errors}
        BringToFront
        MessageBox MB_OK|MB_ICONINFORMATION "Windows не выдала права для этой папки. Можно повторить запрос или выбрать папку с доступом на запись." /SD IDOK
        Abort
    ${EndIf}
    ReadRegStr $0 HKLM "${UNINSTALL_KEY}" "CompletedSetupAttempt"
    ReadRegStr $1 HKLM "${UNINSTALL_KEY}" "InstallLocation"
    ${If} $0 != $3
    ${OrIf} $1 != $INSTDIR
        BringToFront
        Abort
    ${EndIf}
    ${If} $PreviousUserInstall == $INSTDIR
        Delete "$SMPROGRAMS\RoboMost Alpha.lnk"
        Delete "$DESKTOP\RoboMost Alpha.lnk"
        DeleteRegKey HKCU "${UNINSTALL_KEY}"
    ${Else}
        Call RemovePreviousInstall
        ${If} $RemovedPrevious == 0
            BringToFront
            MessageBox MB_OK|MB_ICONEXCLAMATION "Новая копия установлена. Прежнюю личную копию можно удалить через параметры Windows.$\r$\n$PreviousUserInstall" /SD IDOK
        ${EndIf}
    ${EndIf}
    SetErrorLevel 0
    Quit
FunctionEnd

Function ConfirmDestination
    Call NormalizeDestination
    Call SelectInstallScope
    ${If} $MachineInstall == 1
        Call CheckSystemPath
    ${EndIf}
    Call CheckExistingDestination
    ${If} $MachineInstall == 1
        ${If} $IsAdmin == 0
            Call ElevateForProgramFiles
        ${EndIf}
        SetShellVarContext all
    ${Else}
        SetShellVarContext current
    ${EndIf}
    Call CheckDestinationWritable
    Call ConfirmRelocation
    Call ConfirmInPlaceUpgrade
FunctionEnd

!macro RunComponentScript mode
    nsExec::ExecToLog '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$PLUGINSDIR\install-components.ps1" -Mode ${mode} -Directory "$INSTDIR" -Selection $SelectedComponents'
    Pop $0
    ${If} $0 != 0
        SetErrorLevel 5
        MessageBox MB_OK|MB_ICONSTOP "Не удалось подготовить или установить выбранные компоненты RoboMost. Подробности можно посмотреть в журнале установки." /SD IDOK
        Abort
    ${EndIf}
!macroend

!macro CheckCopyResult
    ${If} ${Errors}
        SetErrorLevel 5
        MessageBox MB_OK|MB_ICONSTOP "Не удалось записать все файлы RoboMost Alpha." /SD IDOK
        Abort
    ${EndIf}
!macroend

!macro InstallFiles module
    SetOutPath "$INSTDIR"
    ClearErrors
    File /r "${PAYLOAD_DIR}/${module}/*"
    !insertmacro CheckCopyResult
!macroend

!macro InstallComponent module
    !ifdef ONLINE_COMPONENTS
        AddSize ${COMPONENT_SIZE_${module}}
    !else
        !insertmacro InstallFiles ${module}
    !endif
!macroend

Section "Основное приложение" ComponentCore
    SectionIn RO
    Call ConfirmDestination
    !insertmacro CheckApplicationClosed "$INSTDIR"
    ${If} $PreviousInstall != ""
    ${AndIf} $PreviousInstall != $INSTDIR
        !insertmacro CheckApplicationClosed "$PreviousInstall"
    ${EndIf}
    Call ReadSelectedComponents
    !ifdef WEBVIEW2_SETUP
        IntOp $0 $SelectedComponents & ${SELECTION_WEBVIEW2}
        ${If} $0 != 0
            Call EnsureWebView2
        ${EndIf}
    !endif
    InitPluginsDir
    SetOutPath "$PLUGINSDIR"
    File /oname=ComponentPlan.json "${COMPONENT_PLAN}"
    File /oname=install-components.ps1 "${COMPONENT_SCRIPT}"
    DetailPrint "Подготовка выбранных компонентов…"
    !insertmacro RunComponentScript "Prepare"
    Call UninstallInPlace
    !insertmacro InstallFiles "core"
SectionEnd

SectionGroup /e "LEGO" ComponentLego
Section "Mindstorms EV3" ComponentEv3
    !insertmacro InstallComponent "ev3"
SectionEnd
Section "Mindstorms NXT" ComponentNxt
    !insertmacro InstallComponent "nxt"
SectionEnd
Section "SPIKE" ComponentSpike
    !insertmacro InstallComponent "spike"
SectionEnd
SectionGroupEnd

SectionGroup /e "ZMROBO" ComponentZmrobo
Section "E6" ComponentE6
SectionEnd
Section "M6" ComponentM6
SectionEnd
Section "E7" ComponentE7
SectionEnd
SectionGroupEnd

SectionGroup /e "Arduino" ComponentArduino
Section "Uno R3" ComponentUno
SectionEnd
Section "Nano" ComponentNano
SectionEnd
Section "Mega 2560" ComponentMega
SectionEnd
SectionGroupEnd

Section "3D-модель" ComponentSim3D
SectionEnd

Section "Аквароботы" ComponentAqua
    !insertmacro InstallComponent "aquarobots"
SectionEnd

!macro DependencySection module
Section "-${module}" Dependency_${module}
    !insertmacro InstallComponent ${module}
SectionEnd
!macroend

!macro ForEachDependency operation
    !insertmacro ${operation} native
    !insertmacro ${operation} python
    !insertmacro ${operation} zmrobo
    !insertmacro ${operation} arduino
    !insertmacro ${operation} node
    !insertmacro ${operation} spatial
    !insertmacro ${operation} models_ev3
    !insertmacro ${operation} models_nxt
    !insertmacro ${operation} models_spike
    !insertmacro ${operation} models_e6
    !insertmacro ${operation} models_m6
    !insertmacro ${operation} models_e7
    !insertmacro ${operation} models_uno
!macroend

!insertmacro ForEachDependency DependencySection

Section "-Finish"
    DetailPrint "Регистрация установленных компонентов…"
    !insertmacro RunComponentScript "Finish"
    !ifdef DESKTOP_RUNTIME_SCRIPT
        ${If} ${FileExists} "$INSTDIR\toolchains\desktop\bin\g++.exe"
        ${AndIf} ${FileExists} "$INSTDIR\runtime\ev3.h"
            DetailPrint "Подготовка библиотеки EV3 для 2D и 3D…"
            SetOutPath "$PLUGINSDIR"
            File /oname=prepare-desktop-runtime.ps1 "${DESKTOP_RUNTIME_SCRIPT}"
            nsExec::ExecToLog '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$PLUGINSDIR\prepare-desktop-runtime.ps1" -Bundle "$INSTDIR"'
            Pop $0
            ${If} $0 != 0
                DetailPrint "Библиотека EV3 будет собрана при запуске модели."
            ${EndIf}
        ${EndIf}
    !endif
    ClearErrors
    SetOutPath "$INSTDIR"
    WriteINIStr "$INSTDIR\${INSTALL_MARKER}" "RoboMost Alpha" "InstallLocation" "$INSTDIR"
    WriteINIStr "$INSTDIR\${INSTALL_MARKER}" "RoboMost Alpha" "MachineInstall" "$MachineInstall"
    WriteINIStr "$INSTDIR\${INSTALL_MARKER}" "Components" "Schema" "${SELECTION_SCHEMA}"
    WriteINIStr "$INSTDIR\${INSTALL_MARKER}" "Components" "Selected" "$SelectedComponents"
    ${If} ${Errors}
        SetErrorLevel 5
        MessageBox MB_OK|MB_ICONSTOP "В выбранную папку нельзя записать файлы. Выбери папку, к которой есть доступ." /SD IDOK
        Abort
    ${EndIf}
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    !insertmacro CheckCopyResult
    Call RemovePreviousInstall
    ${If} $RemovedPrevious == 0
        SetErrorLevel 4
        MessageBox MB_OK|MB_ICONSTOP "Не удалось удалить предыдущую копию. Закрой RoboMost Alpha и попробуй ещё раз." /SD IDOK
        Abort
    ${EndIf}
    SetOutPath "$INSTDIR"
    ${GetTime} "" "L" $0 $1 $2 $3 $4 $5 $6
    ClearErrors
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "DisplayName" "${APP}"
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "DisplayVersion" "${APP_VERSION}"
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "InstallDate" "$2$1$0"
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "Publisher" "Иофе Кирилл Дмитриевич"
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\RoboMost.exe"
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "UninstallString" '$\"$INSTDIR\Uninstall.exe$\"'
    WriteRegDWORD SHCTX "${UNINSTALL_KEY}" "EstimatedSize" $EstimatedSize
    WriteRegDWORD SHCTX "${UNINSTALL_KEY}" "NoModify" 1
    WriteRegDWORD SHCTX "${UNINSTALL_KEY}" "NoRepair" 1
    CreateDirectory "$SMPROGRAMS"
    CreateShortcut "$SMPROGRAMS\RoboMost Alpha.lnk" "$INSTDIR\RoboMost.exe" "" "$INSTDIR\RoboMost.exe" 0 SW_SHOWNORMAL "" "${APP}"
    CreateShortcut "$DESKTOP\RoboMost Alpha.lnk" "$INSTDIR\RoboMost.exe" "" "$INSTDIR\RoboMost.exe" 0 SW_SHOWNORMAL "" "${APP}"
    ${If} ${Errors}
        SetErrorLevel 6
        MessageBox MB_OK|MB_ICONSTOP "Файлы RoboMost Alpha скопированы, но мастер не смог зарегистрировать установку или создать ярлыки." /SD IDOK
        Abort
    ${EndIf}
    ${If} $MachineInstall == 1
        WriteRegStr HKLM "${UNINSTALL_KEY}" "CompletedSetupAttempt" "$SetupAttempt"
    ${EndIf}
    System::Call 'shell32::SHChangeNotify(i 0x00000002, i 0x0005, w "$SMPROGRAMS\RoboMost Alpha.lnk", p 0)'
    System::Call 'shell32::SHChangeNotify(i 0x00000002, i 0x0005, w "$DESKTOP\RoboMost Alpha.lnk", p 0)'
    SetErrorLevel 0
SectionEnd

!macro AccumulateSelection section bit
    SectionGetFlags ${${section}} $0
    IntOp $0 $0 & ${SF_SELECTED}
    ${If} $0 != 0
        IntOp $SelectedComponents $SelectedComponents | ${bit}
        SectionGetSize ${${section}} $0
        IntOp $EstimatedSize $EstimatedSize + $0
    ${EndIf}
!macroend

!macro ForEachSelectable operation
    !insertmacro ${operation} ComponentEv3 ${SELECTION_EV3}
    !insertmacro ${operation} ComponentNxt ${SELECTION_NXT}
    !insertmacro ${operation} ComponentSpike ${SELECTION_SPIKE}
    !insertmacro ${operation} ComponentE6 ${SELECTION_E6}
    !insertmacro ${operation} ComponentM6 ${SELECTION_M6}
    !insertmacro ${operation} ComponentE7 ${SELECTION_E7}
    !insertmacro ${operation} ComponentUno ${SELECTION_UNO}
    !insertmacro ${operation} ComponentNano ${SELECTION_NANO}
    !insertmacro ${operation} ComponentMega ${SELECTION_MEGA}
    !insertmacro ${operation} ComponentSim3D ${SELECTION_SIM3D}
    !insertmacro ${operation} ComponentAqua ${SELECTION_AQUAROBOTS}
!macroend

!macro SelectDependency module
    IntOp $0 $SelectedComponents & ${COMPONENT_ANY_${module}}
    IntOp $1 $SelectedComponents & ${COMPONENT_REQUIRED_${module}}
    ${If} $0 != 0
    ${AndIf} $1 == ${COMPONENT_REQUIRED_${module}}
        !insertmacro SelectSection ${Dependency_${module}}
        !insertmacro AccumulateSelection Dependency_${module} 0
    ${Else}
        !insertmacro UnselectSection ${Dependency_${module}}
    ${EndIf}
!macroend

Function ReadSelectedComponents
    StrCpy $SelectedComponents 0
    SectionGetSize ${ComponentCore} $EstimatedSize
    !insertmacro ForEachSelectable AccumulateSelection
    !insertmacro ForEachDependency SelectDependency
FunctionEnd

Function .onSelChange
    Call ReadSelectedComponents
FunctionEnd

!macro RestoreComponent section bit
    IntOp $0 $SelectedComponents & ${bit}
    ${If} $0 != 0
        !insertmacro SelectSection ${${section}}
    ${Else}
        !insertmacro UnselectSection ${${section}}
    ${EndIf}
!macroend

Function RestoreSelectedComponents
    !insertmacro ForEachSelectable RestoreComponent
    Call ReadSelectedComponents
FunctionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentCore} "Интерфейс RoboMost и общие файлы программы."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentLego} "Выбери контроллеры LEGO, с которыми работаешь."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentEv3} "C++, блок-схемы, подключение и модель EV3."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentNxt} "NXC, подключение и модель Mindstorms NXT."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentSpike} "Python и блоки для SPIKE Prime и Essential."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentZmrobo} "Программы, подключение и симуляция контроллеров ZMROBO."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentE6} "Python, блоки и блок-схемы для ZMROBO E6."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentM6} "Python, блоки и блок-схемы для ZMROBO M6."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentE7} "Python, блоки и блок-схемы для ZMROBO E7."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentArduino} "Выбери платы для редактора схем и компилятора Arduino."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentUno} "Arduino Uno R3 в редакторе схем и моделях роботов."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentNano} "Arduino Nano на ATmega328P в редакторе схем."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentMega} "Arduino Mega 2560 в редакторе схем."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentSim3D} "Трёхмерные поля, роботы и физика. Для программирования робота выбери также его платформу."
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentAqua} "Водные полигоны и роботы EV3, ZMROBO E6 и Arduino Uno."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Function un.onInit
    SetShellVarContext current
    SetRegView 64
    GetFullPathName $INSTDIR "$INSTDIR"
    ReadINIStr $0 "$INSTDIR\${INSTALL_MARKER}" "RoboMost Alpha" "InstallLocation"
    ${If} $0 != $INSTDIR
        MessageBox MB_OK|MB_ICONSTOP "Запусти удаление RoboMost Alpha через параметры Windows." /SD IDOK
        Abort
    ${EndIf}
    ReadINIStr $MachineInstall "$INSTDIR\${INSTALL_MARKER}" "RoboMost Alpha" "MachineInstall"
    ${If} $MachineInstall == 1
        ReadRegStr $0 HKLM "${UNINSTALL_KEY}" "InstallLocation"
        ${If} $0 != $INSTDIR
            SetErrorLevel 5
            Abort
        ${EndIf}
        System::Call 'shell32::IsUserAnAdmin() i .r0'
        ${If} $0 == 0
            ${If} ${Silent}
                SetErrorLevel 5
                Abort
            ${EndIf}
            SetOutPath "$WINDIR"
            ClearErrors
            ExecShell "runas" "$INSTDIR\Uninstall.exe"
            ${If} ${Errors}
                MessageBox MB_OK|MB_ICONINFORMATION "Для удаления общей установки нужны права администратора." /SD IDOK
                SetErrorLevel 5
            ${EndIf}
            Quit
        ${EndIf}
        SetShellVarContext all
    ${EndIf}
FunctionEnd

Section "Uninstall"
    !insertmacro CheckApplicationClosed "$INSTDIR"
    !include "${UNINSTALL_FILES}"
    Delete "$INSTDIR\runtime\desktop-prebuilt\proof.json"
    Delete "$INSTDIR\runtime\desktop-prebuilt\runtime.a"
    RMDir "$INSTDIR\runtime\desktop-prebuilt"
    RMDir "$INSTDIR\runtime"
    ReadRegStr $0 SHCTX "${UNINSTALL_KEY}" "InstallLocation"
    ${If} $0 == $INSTDIR
        Delete "$SMPROGRAMS\RoboMost Alpha.lnk"
        Delete "$DESKTOP\RoboMost Alpha.lnk"
        DeleteRegKey SHCTX "${UNINSTALL_KEY}"
    ${EndIf}
    Delete "$INSTDIR\${INSTALL_MARKER}"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"
SectionEnd
