Target amd64-unicode
; Keep per-file compression for component selection and reuse identical data.
SetCompressor lzma
SetDatablockOptimize on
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

; Keep the existing installation identity when the release channel changes.
!define APP_PROFILE "RoboMostAlpha"
!define INSTALL_FAMILY "RoboMost Alpha"
!ifdef STABLE_RELEASE
    !define APP "RoboMost"
    !define APP_SHORTCUT "RoboMost"
    !define APP_VERSION "2.0.1"
    !define APP_FILE_VERSION "2.0.1.0"
    !define APP_DESCRIPTION "Установщик RoboMost"
!else ifdef PRIVATE_BETA
    !define LEGACY_BETA_MARKER "RoboMostBeta.install.ini"
    !define LEGACY_BETA_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\RoboMostBeta"
    !define APP "RoboMost Beta"
    !define APP_SHORTCUT "RoboMost"
    !define APP_VERSION "0.8.1 Beta"
    !define APP_FILE_VERSION "0.8.1.0"
    !define APP_DESCRIPTION "Установщик RoboMost для бета-теста"
!else
    !define APP "RoboMost Alpha"
    !define APP_SHORTCUT "${INSTALL_FAMILY}"
    !define APP_VERSION "0.4.5-alpha"
    !define APP_FILE_VERSION "0.4.5.0"
    !define APP_DESCRIPTION "Установщик RoboMost для альфа-теста"
!endif
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_PROFILE}"
!ifdef STABLE_RELEASE
    !define DEFAULT_INSTALL_DIR "$LOCALAPPDATA\Programs\RoboMost"
!else
    !define DEFAULT_INSTALL_DIR "$LOCALAPPDATA\Programs\${INSTALL_FAMILY}"
!endif
!define INSTALL_MARKER "${APP_PROFILE}.install.ini"
Name "${APP}"
OutFile "${INSTALLER_FILE}"
InstallDir "${DEFAULT_INSTALL_DIR}"
AllowRootDirInstall false
VIProductVersion "${APP_FILE_VERSION}"
VIAddVersionKey /LANG=1049 "ProductName" "${APP}"
VIAddVersionKey /LANG=1049 "FileDescription" "${APP_DESCRIPTION}"
VIAddVersionKey /LANG=1049 "ProductVersion" "${APP_VERSION}"
VIAddVersionKey /LANG=1049 "FileVersion" "${APP_FILE_VERSION}"
VIAddVersionKey /LANG=1049 "LegalCopyright" "© Иофе Кирилл Дмитриевич"

!macro ReadFamilyMarker variable directory key
    ReadINIStr ${variable} "${directory}\${INSTALL_MARKER}" "${INSTALL_FAMILY}" "${key}"
    !ifdef PRIVATE_BETA
        ${If} ${variable} == ""
            ReadINIStr ${variable} "${directory}\${LEGACY_BETA_MARKER}" "RoboMost Beta" "${key}"
        ${EndIf}
    !endif
!macroend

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

!define MUI_LANGDLL_REGISTRY_ROOT "HKCU"
!define MUI_LANGDLL_REGISTRY_KEY "${UNINSTALL_KEY}"
!define MUI_LANGDLL_REGISTRY_VALUENAME "Installer Language"
!define MUI_ICON "${APP_ICON}"
!define MUI_WELCOMEPAGE_TITLE "$(RML_8656018682b9a9)"
!define MUI_WELCOMEPAGE_TEXT "$(RML_627cc37ab49f74)"
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_FUNCTION LaunchRoboMost
!define MUI_FINISHPAGE_RUN_TEXT "$(RML_b26de1f2865d28)"
!define MUI_PAGE_CUSTOMFUNCTION_PRE SkipPagesAfterElevation
!insertmacro MUI_PAGE_WELCOME
!define MUI_PAGE_CUSTOMFUNCTION_PRE SkipPagesAfterElevation
!insertmacro MUI_PAGE_LICENSE "${__FILEDIR__}/../RoboMost-LICENSE.txt"
!define MUI_PAGE_CUSTOMFUNCTION_PRE SkipPagesAfterElevation
!define MUI_COMPONENTSPAGE_TEXT_TOP "$(RML_b2ecec5dba4a04)"
!insertmacro MUI_PAGE_COMPONENTS
!ifdef WEBVIEW2_DOWNLOAD
    Page custom ShowWebView2Page
!endif
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE ConfirmDestination
!define MUI_PAGE_CUSTOMFUNCTION_PRE SkipPagesAfterElevation
!define MUI_DIRECTORYPAGE_TEXT_TOP "$(RML_7da0375bac9510)"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_PAGE_CUSTOMFUNCTION_SHOW ShowFinish
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Russian"
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "Belarusian"
!insertmacro MUI_LANGUAGEEX "${__FILEDIR__}/nsis-languages" "Kazakh"
!ifdef STABLE_RELEASE
    !include "${__FILEDIR__}/installer-stable.nsh"
!else
    !include "${__FILEDIR__}/installer-translations.nsh"
!endif
!insertmacro MUI_RESERVEFILE_LANGDLL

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
    DetailPrint "$(RML_9df92d862102eb)"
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
            MessageBox MB_OK|MB_ICONSTOP "$(RML_82ef24df91f6ac)" /SD IDOK
        !else
            MessageBox MB_OK|MB_ICONSTOP "$(RML_aa32fcbf3a0766)" /SD IDOK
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

    !insertmacro MUI_HEADER_TEXT "Microsoft Edge WebView2" "$(RML_1a90e821b83425)"
    nsDialogs::Create 1018
    Pop $0
    ${If} $0 == error
        Abort
    ${EndIf}

    ${NSD_CreateLabel} 0 0 100% 27u "$(RML_dd911c211a0f64)"
    Pop $0
    ${NSD_CreateLink} 0 36u 100% 14u "$(RML_9f4eab7f2d047b)"
    Pop $0
    ${NSD_OnClick} $0 OpenWebView2Download
    ${NSD_CreateLabel} 0 62u 100% 34u "$(RML_f055cd40de7fd6)"
    Pop $0
    nsDialogs::Show
FunctionEnd

Function OpenWebView2Download
    Pop $0
    ClearErrors
    ExecShell "open" "${WEBVIEW2_DOWNLOAD}"
    ${If} ${Errors}
        MessageBox MB_OK|MB_ICONINFORMATION "$(RML_00f2ca32fba316)"
    ${EndIf}
FunctionEnd
!endif

!macro CheckApplicationClosed directory
    ${If} ${FileExists} "${directory}\RoboMost.exe"
        ClearErrors
        FileOpen $0 "${directory}\RoboMost.exe" a
        ${If} ${Errors}
            SetErrorLevel 2
            MessageBox MB_OK|MB_ICONEXCLAMATION "$(RML_34efc46fcbb51a)" /SD IDOK
            Abort
        ${EndIf}
        FileClose $0
    ${EndIf}
!macroend

Function .onInit
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/ElevatedSetup=" $SetupAttempt
    ${If} ${Errors}
        StrCpy $SetupAttempt ""
    ${EndIf}
    ${If} $SetupAttempt == ""
        ; A saved preference preselects the language in the interactive dialog.
        !define MUI_LANGDLL_ALWAYSSHOW
        !define MUI_LANGDLL_ALLLANGUAGES
        !insertmacro MUI_LANGDLL_DISPLAY
        !undef MUI_LANGDLL_ALLLANGUAGES
        !undef MUI_LANGDLL_ALWAYSSHOW
    ${Else}
        ; Program Files continues the already localized wizard after elevation.
        ClearErrors
        ${GetOptions} $0 "/InstallerLanguage=" $1
        ${If} $1 == ${LANG_RUSSIAN}
        ${OrIf} $1 == ${LANG_ENGLISH}
        ${OrIf} $1 == ${LANG_SIMPCHINESE}
        ${OrIf} $1 == ${LANG_BELARUSIAN}
        ${OrIf} $1 == ${LANG_KAZAKH}
            StrCpy $LANGUAGE $1
        ${EndIf}
    ${EndIf}
    ${IfNot} ${AtLeastWin10}
        MessageBox MB_OK|MB_ICONSTOP "$(RML_113e8ab1f4f961)" /SD IDOK
        Abort
    ${EndIf}
    SetShellVarContext current
    SetRegView 64
    System::Call 'shell32::IsUserAnAdmin() i .r0'
    StrCpy $IsAdmin $0
    ${If} $SetupAttempt != ""
    ${AndIf} $IsAdmin == 0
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
    !ifdef PRIVATE_BETA
        ; Test8 used a separate installation identity. Prefer Alpha when both copies exist.
        ${If} $PreviousUserInstall == ""
        ${AndIf} $PreviousMachineInstall == ""
            ReadRegStr $PreviousUserInstall HKCU "${LEGACY_BETA_KEY}" "InstallLocation"
            ${IfNot} ${FileExists} "$PreviousUserInstall\RoboMost.exe"
                StrCpy $PreviousUserInstall ""
            ${EndIf}
            ReadRegStr $PreviousMachineInstall HKLM "${LEGACY_BETA_KEY}" "InstallLocation"
            ${IfNot} ${FileExists} "$PreviousMachineInstall\RoboMost.exe"
                StrCpy $PreviousMachineInstall ""
            ${EndIf}
        ${EndIf}
    !endif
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
            !ifdef PRIVATE_BETA
                ${If} $1 == ""
                    ReadINIStr $1 "$INSTDIR\${LEGACY_BETA_MARKER}" "Components" "Selected"
                    ReadINIStr $3 "$INSTDIR\${LEGACY_BETA_MARKER}" "Components" "Schema"
                ${EndIf}
            !endif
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
                ReadINIStr $0 "$INSTDIR\${INSTALL_MARKER}" "Components" "FormaOption"
                ${If} $0 == ""
                    IntOp $0 ${SELECTION_ALL} ^ ${SELECTION_ROBOFORMA}
                    ${If} $2 == $0
                        StrCpy $SelectedComponents ${SELECTION_ALL}
                    ${EndIf}
                ${EndIf}
                ReadINIStr $0 "$INSTDIR\${INSTALL_MARKER}" "Components" "VexOption"
                ${If} $0 == ""
                    IntOp $0 ${SELECTION_ALL} ^ ${SELECTION_VEX}
                    IntOp $0 $0 ^ ${SELECTION_ROBOFORMA}
                    ${If} $2 == $0
                        StrCpy $SelectedComponents ${SELECTION_ALL}
                    ${EndIf}
                ${EndIf}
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
        MessageBox MB_OK|MB_ICONEXCLAMATION "$(RML_ec17ce077532bd)" /SD IDOK
        Abort
    ${EndIf}
    ${GetRoot} "$1" $0
    ${If} $0 == ""
    ${OrIf} $1 == "$0"
    ${OrIf} $1 == "$0\"
        MessageBox MB_OK|MB_ICONEXCLAMATION "$(RML_0f187f9949c5ea)" /SD IDOK
        Abort
    ${EndIf}
    StrCpy $0 "$1" 1 -1
    ${If} $0 == "\"
        StrCpy $1 "$1" -1
    ${EndIf}
    StrCpy $INSTDIR "$1"
    ${If} $INSTDIR == "$PROGRAMFILES32"
    ${OrIf} $INSTDIR == "$PROGRAMFILES64"
        MessageBox MB_OK|MB_ICONEXCLAMATION "$(RML_eb4d68dc7ed112)" /SD IDOK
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
                MessageBox MB_OK|MB_ICONEXCLAMATION "$(RML_0de187ba3e3707)" /SD IDOK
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
                MessageBox MB_OK|MB_ICONEXCLAMATION "$(RML_c79e6adfa20a53)" /SD IDOK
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
    MessageBox MB_OK|MB_ICONEXCLAMATION "$(RML_7b5d83807310e3)" /SD IDOK
    Abort
FunctionEnd

Function CheckExistingDestination
    ${If} $INSTDIR != $PreviousInstall
        !insertmacro ReadFamilyMarker $0 "$INSTDIR" "InstallLocation"
        ${If} $0 != $INSTDIR
            FindFirst $0 $1 "$INSTDIR\*"
            ${While} $1 != ""
                ${If} $1 != "."
                ${AndIf} $1 != ".."
                    FindClose $0
                    MessageBox MB_OK|MB_ICONEXCLAMATION "$(RML_3291788971fc59)" /SD IDOK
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
        MessageBox MB_OK|MB_ICONEXCLAMATION "$(RML_f505186ac66d6f)" /SD IDOK
        Abort
    ${EndIf}
    !insertmacro ReadFamilyMarker $0 "$PreviousInstall" "InstallLocation"
    ${If} $PreviousInstall != "${DEFAULT_INSTALL_DIR}"
    ${AndIf} $0 != $PreviousInstall
        MessageBox MB_OK|MB_ICONEXCLAMATION "$(RML_f1a3058fcdd3ee)" /SD IDOK
        Abort
    ${EndIf}
    ${IfNot} ${FileExists} "$PreviousInstall\Uninstall.exe"
        MessageBox MB_OK|MB_ICONEXCLAMATION "$(RML_69a4f99be56a06)" /SD IDOK
        Abort
    ${EndIf}
    !insertmacro CheckApplicationClosed "$PreviousInstall"
    MessageBox MB_YESNO|MB_ICONQUESTION "$(RML_1c6f897ac9c529)" /SD IDNO IDYES +2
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
    !insertmacro ReadFamilyMarker $0 "$INSTDIR" "InstallLocation"
    ${If} $0 != $INSTDIR
    ${OrIf} $PreviousInstall != $INSTDIR
    ${OrIfNot} ${FileExists} "$INSTDIR\Uninstall.exe"
    ${OrIfNot} ${FileExists} "$INSTDIR\distribution-manifest.json"
        SetErrorLevel 4
        MessageBox MB_OK|MB_ICONSTOP "$(RML_92cc5d3ba6fb9d)" /SD IDOK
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
        MessageBox MB_YESNO|MB_DEFBUTTON1|MB_ICONQUESTION "$(RML_178f665208f2ac)" /SD IDNO IDYES in_place_upgrade_confirmed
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
    DetailPrint "$(RML_36e41b9ea9c0d5)"
    SetShellVarContext current
    StrCpy $2 "$DOCUMENTS\RoboMost\Update backups"
    ${If} $MachineInstall == 1
        SetShellVarContext all
    ${EndIf}
    nsExec::ExecToLog '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$PLUGINSDIR\install-components.ps1" -Mode BackupProjects -Directory "$INSTDIR" -Selection $SelectedComponents -BackupDirectory "$2"'
    Pop $0
    ${If} $0 != 0
        SetErrorLevel 4
        MessageBox MB_OK|MB_ICONSTOP "$(RML_7b134538e08a11)" /SD IDOK
        Abort
    ${EndIf}
    DetailPrint "$(RML_2bb333a6fa5c26)"
    SetOutPath "$TEMP"
    ClearErrors
    ExecWait '"$INSTDIR\Uninstall.exe" /S _?=$INSTDIR' $0
    ${If} ${Errors}
    ${OrIf} $0 != 0
    ${OrIf} ${FileExists} "$INSTDIR\RoboMost.exe"
        SetErrorLevel 4
        MessageBox MB_OK|MB_ICONSTOP "$(RML_b5303987b611c2)" /SD IDOK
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
    MessageBox MB_YESNO|MB_ICONQUESTION "$(RML_a89a7303c33869)" IDYES +2
    Abort

    ; Only remove the old per-user copy after the elevated process registers success.
    System::Call 'kernel32::GetCurrentProcessId() i .r0'
    System::Call 'kernel32::GetTickCount64() l .r1'
    StrCpy $3 "$0-$1"
    Call ReadSelectedComponents
    SetOutPath "$WINDIR"
    HideWindow
    ClearErrors
    ExecShellWait "runas" "$EXEPATH" "/ElevatedSetup=$3 /InstallerLanguage=$LANGUAGE /ComponentsV2=$SelectedComponents /D=$INSTDIR" SW_SHOWNORMAL
    ${If} ${Errors}
        BringToFront
        MessageBox MB_OK|MB_ICONINFORMATION "$(RML_e46d1618d1ceef)" /SD IDOK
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
        Delete "$SMPROGRAMS\${APP_SHORTCUT}.lnk"
        Delete "$DESKTOP\${APP_SHORTCUT}.lnk"
        DeleteRegKey HKCU "${UNINSTALL_KEY}"
    ${Else}
        Call RemovePreviousInstall
        ${If} $RemovedPrevious == 0
            BringToFront
            MessageBox MB_OK|MB_ICONEXCLAMATION "$(RML_67ef2f55b39c0e)" /SD IDOK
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
    GetTempFileName $R8 "$TEMP"
    FileOpen $R9 "$R8" w
    FileWrite $R9 "RoboMost ${mode} - PowerShell did not complete. See installer details.$\r$\n"
    FileClose $R9
    nsExec::ExecToLog '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$PLUGINSDIR\install-components.ps1" -Mode ${mode} -Directory "$INSTDIR" -Selection $SelectedComponents -DiagnosticFile "$R8"' 
    Pop $0
    ${If} $0 != 0
        SetErrorLevel 5
        FileOpen $R9 "$R8" a
        FileSeek $R9 0 END
        FileWrite $R9 "$\r$\n${mode} - PowerShell exit: $0$\r$\n"
        FileClose $R9
        DetailPrint "RoboMost ${mode} - $0 - $R8"
        MessageBox MB_YESNO|MB_ICONSTOP "$(RML_4874dc301f1264)$\r$\n${mode} ($0)$\r$\n$R8$\r$\n$\r$\nОткрыть журнал? / Open log?" /SD IDNO IDNO +2
        Exec '"$SYSDIR\notepad.exe" "$R8"' 
        Abort
    ${EndIf}
    Delete "$R8"
!macroend

!macro CheckCopyResult
    ${If} ${Errors}
        SetErrorLevel 5
        MessageBox MB_OK|MB_ICONSTOP "$(RML_e08a4f94cf92db)" /SD IDOK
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

Section "$(RML_02bae754169ee4)" ComponentCore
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
    DetailPrint "$(RML_48a37ad1edd218)"
    !insertmacro RunComponentScript "Prepare"
    !ifndef STABLE_RELEASE
        Call UninstallInPlace
    !endif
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

Section "$(RML_robotDesigner)" ComponentForma
    !insertmacro InstallComponent "roboforma"
SectionEnd

Section "VEX IQ" ComponentVex
    !insertmacro InstallComponent "vex"
SectionEnd

Section "$(RML_2ec4b47400dd45)" ComponentSim3D
SectionEnd

Section "$(RML_e6553a39407dcc)" ComponentAqua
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
    !insertmacro ${operation} e6_c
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
    !insertmacro ${operation} models_vex
!macroend

!insertmacro ForEachDependency DependencySection

Section "-Finish"
    DetailPrint "$(RML_3b3bd0449136f4)"
    !insertmacro RunComponentScript "Finish"
    !ifdef WEBVIEW2_FIXED
        nsExec::ExecToLog '"$SYSDIR\icacls.exe" "$INSTDIR\web-runtime" /grant "*S-1-15-2-1:(OI)(CI)(RX)" "*S-1-15-2-2:(OI)(CI)(RX)"'
        Pop $0
    !endif
    !ifdef DESKTOP_RUNTIME_SCRIPT
        ${If} ${FileExists} "$INSTDIR\toolchains\desktop\bin\g++.exe"
        ${AndIf} ${FileExists} "$INSTDIR\runtime\ev3.h"
            DetailPrint "$(RML_48469b32b42fe6)"
            SetOutPath "$PLUGINSDIR"
            File /oname=prepare-desktop-runtime.ps1 "${DESKTOP_RUNTIME_SCRIPT}"
            nsExec::ExecToLog '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$PLUGINSDIR\prepare-desktop-runtime.ps1" -Bundle "$INSTDIR"'
            Pop $0
            ${If} $0 != 0
                DetailPrint "$(RML_c704f38ccb21dd)"
            ${EndIf}
        ${EndIf}
    !endif
    ClearErrors
    SetOutPath "$INSTDIR"
    WriteINIStr "$INSTDIR\${INSTALL_MARKER}" "${INSTALL_FAMILY}" "InstallLocation" "$INSTDIR"
    WriteINIStr "$INSTDIR\${INSTALL_MARKER}" "${INSTALL_FAMILY}" "MachineInstall" "$MachineInstall"
    StrCpy $0 "ru"
    ${If} $LANGUAGE == ${LANG_ENGLISH}
        StrCpy $0 "en"
    ${ElseIf} $LANGUAGE == ${LANG_SIMPCHINESE}
        StrCpy $0 "zh-Hans"
    ${ElseIf} $LANGUAGE == ${LANG_BELARUSIAN}
        StrCpy $0 "be"
    ${ElseIf} $LANGUAGE == ${LANG_KAZAKH}
        StrCpy $0 "kk"
    ${EndIf}
    WriteINIStr "$INSTDIR\${INSTALL_MARKER}" "Localization" "Language" "$0"
    System::Call 'ole32::CoCreateGuid(g .r1) i .r2'
    ${If} $2 == 0
        WriteINIStr "$INSTDIR\${INSTALL_MARKER}" "Localization" "InstallationId" "$1"
    ${Else}
        DeleteINIStr "$INSTDIR\${INSTALL_MARKER}" "Localization" "InstallationId"
    ${EndIf}
    WriteINIStr "$INSTDIR\${INSTALL_MARKER}" "Components" "Schema" "${SELECTION_SCHEMA}"
    WriteINIStr "$INSTDIR\${INSTALL_MARKER}" "Components" "Selected" "$SelectedComponents"
    WriteINIStr "$INSTDIR\${INSTALL_MARKER}" "Components" "VexOption" "1"
    WriteINIStr "$INSTDIR\${INSTALL_MARKER}" "Components" "FormaOption" "1"
    ${If} ${Errors}
        SetErrorLevel 5
        MessageBox MB_OK|MB_ICONSTOP "$(RML_c6f7bb87ea3cd7)" /SD IDOK
        Abort
    ${EndIf}
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    !insertmacro CheckCopyResult
    Call RemovePreviousInstall
    ${If} $RemovedPrevious == 0
        SetErrorLevel 4
        MessageBox MB_OK|MB_ICONSTOP "$(RML_bd399fb6a3aa16)" /SD IDOK
        Abort
    ${EndIf}
    SetOutPath "$INSTDIR"
    ${GetTime} "" "L" $0 $1 $2 $3 $4 $5 $6
    ClearErrors
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "DisplayName" "${APP}"
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "DisplayVersion" "${APP_VERSION}"
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "InstallDate" "$2$1$0"
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "Publisher" "$(RML_9578f8d4c09419)"
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\RoboMost.exe"
    WriteRegStr SHCTX "${UNINSTALL_KEY}" "UninstallString" '$\"$INSTDIR\Uninstall.exe$\"'
    WriteRegDWORD SHCTX "${UNINSTALL_KEY}" "EstimatedSize" $EstimatedSize
    WriteRegDWORD SHCTX "${UNINSTALL_KEY}" "NoModify" 1
    WriteRegDWORD SHCTX "${UNINSTALL_KEY}" "NoRepair" 1
    CreateDirectory "$SMPROGRAMS"
    CreateShortcut "$SMPROGRAMS\${APP_SHORTCUT}.lnk" "$INSTDIR\RoboMost.exe" "" "$INSTDIR\RoboMost.exe" 0 SW_SHOWNORMAL "" "${APP}"
    CreateShortcut "$DESKTOP\${APP_SHORTCUT}.lnk" "$INSTDIR\RoboMost.exe" "" "$INSTDIR\RoboMost.exe" 0 SW_SHOWNORMAL "" "${APP}"
    ${If} ${Errors}
        SetErrorLevel 6
        MessageBox MB_OK|MB_ICONSTOP "$(RML_38b8bad363ffde)" /SD IDOK
        Abort
    ${EndIf}
    ${If} $MachineInstall == 1
        WriteRegStr HKLM "${UNINSTALL_KEY}" "CompletedSetupAttempt" "$SetupAttempt"
    ${EndIf}
    System::Call 'shell32::SHChangeNotify(i 0x00000002, i 0x0005, w "$SMPROGRAMS\${APP_SHORTCUT}.lnk", p 0)'
    System::Call 'shell32::SHChangeNotify(i 0x00000002, i 0x0005, w "$DESKTOP\${APP_SHORTCUT}.lnk", p 0)'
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
    !insertmacro ${operation} ComponentVex ${SELECTION_VEX}
    !insertmacro ${operation} ComponentForma ${SELECTION_ROBOFORMA}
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
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentCore} "$(RML_9abddded2fd00f)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentLego} "$(RML_da1140c9e63896)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentEv3} "$(RML_40c6b0f0d6b65c)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentNxt} "$(RML_39c4ba05566e35)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentSpike} "$(RML_5d233cbe526202)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentZmrobo} "$(RML_88e0c4bfdf71e4)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentE6} "$(RML_f3d55c8cd07094)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentM6} "$(RML_c1dd41db76099e)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentE7} "$(RML_2755797bbdc9b6)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentArduino} "$(RML_1d5e97951e48bd)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentUno} "$(RML_71d37517a3300d)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentNano} "$(RML_e799f2a298ed26)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentMega} "$(RML_9ac1e3c7ce4aec)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentSim3D} "$(RML_781047d0ee0261)"
    !insertmacro MUI_DESCRIPTION_TEXT ${ComponentAqua} "$(RML_6f55c26c67d720)"
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Function un.onInit
    !insertmacro MUI_UNGETLANGUAGE
    SetShellVarContext current
    SetRegView 64
    GetFullPathName $INSTDIR "$INSTDIR"
    ReadINIStr $0 "$INSTDIR\${INSTALL_MARKER}" "${INSTALL_FAMILY}" "InstallLocation"
    ${If} $0 != $INSTDIR
        MessageBox MB_OK|MB_ICONSTOP "$(RML_415cc694fdfdb9)" /SD IDOK
        Abort
    ${EndIf}
    ReadINIStr $MachineInstall "$INSTDIR\${INSTALL_MARKER}" "${INSTALL_FAMILY}" "MachineInstall"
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
                MessageBox MB_OK|MB_ICONINFORMATION "$(RML_e25cbf8a0e68a6)" /SD IDOK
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
        Delete "$SMPROGRAMS\${APP_SHORTCUT}.lnk"
        Delete "$DESKTOP\${APP_SHORTCUT}.lnk"
        DeleteRegKey SHCTX "${UNINSTALL_KEY}"
    ${EndIf}
    Delete "$INSTDIR\${INSTALL_MARKER}"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"
SectionEnd
