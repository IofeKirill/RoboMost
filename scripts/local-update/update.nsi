Target amd64-unicode
RequestExecutionLevel user
CRCCheck force
!ifdef ROBOMOST_FAST_PACK
SetCompressor /SOLID zlib
!else
SetCompressor /SOLID lzma
SetCompressorDictSize 32
!endif
Name "RoboMost 1.0.0"
Icon "../../resources/icons/robomost.ico"
OutFile "${OUT}"
VIProductVersion "1.0.0.0"
VIAddVersionKey "ProductName" "RoboMost"
VIAddVersionKey "ProductVersion" "1.0.0"
VIAddVersionKey "FileVersion" "1.0.0"
VIAddVersionKey "FileDescription" "RoboMost 1.0.0"
VIAddVersionKey "LegalCopyright" "RoboMost"
AutoCloseWindow true
ShowInstDetails nevershow
!include LogicLib.nsh
LoadLanguageFile "${NSISDIR}/Contrib/Language files/Russian.nlf"
LoadLanguageFile "${NSISDIR}/Contrib/Language files/English.nlf"
LoadLanguageFile "${NSISDIR}/Contrib/Language files/Belarusian.nlf"
LoadLanguageFile "../nsis-languages/Kazakh.nlf"
LoadLanguageFile "${NSISDIR}/Contrib/Language files/SimpChinese.nlf"
LangString Opening ${LANG_RUSSIAN} "Подготовка обновления"
LangString Opening ${LANG_ENGLISH} "Preparing update"
LangString Opening ${LANG_BELARUSIAN} "Падрыхтоўка абнаўлення"
LangString Opening ${LANG_KAZAKH} "Жаңартуды дайындау"
LangString Opening ${LANG_SIMPCHINESE} "正在准备更新"
LangString Unpack ${LANG_RUSSIAN} "Распаковка компонентов"
LangString Unpack ${LANG_ENGLISH} "Extracting components"
LangString Unpack ${LANG_BELARUSIAN} "Распакоўка кампанентаў"
LangString Unpack ${LANG_KAZAKH} "Құрамдастарды шығару"
LangString Unpack ${LANG_SIMPCHINESE} "正在解压组件"
Page instfiles
!macro extractIf flag group
 IntOp $1 $0 & ${flag}
 ${If} $1 != 0
    SetOutPath "$PLUGINSDIR\payload\${group}"
    File /r "${STAGE}\payload\${group}\*.*"
 ${EndIf}
!macroend
Section
 InitPluginsDir
 SetDetailsPrint textonly
 DetailPrint "$(Opening)"
 SetDetailsPrint none
 SetOutPath "$PLUGINSDIR"
 File "${STAGE}\update.exe"
 File "${STAGE}\install.tsv"
 ; Keep core FIRST in the solid stream. The fast route never reaches the SDKs.
 SetOutPath "$PLUGINSDIR\payload\core"
 File /r "${STAGE}\payload\core\*.*"
 SetOutPath "$PLUGINSDIR"
 ClearErrors
 ExecWait '"$PLUGINSDIR\update.exe" --quick $HWNDPARENT' $0
 IfErrors failed
 ${If} $0 >= 64
 ${AndIf} $0 <= 95
    SetDetailsPrint textonly
    DetailPrint "$(Unpack)"
    SetDetailsPrint none
    File "${STAGE}\prepare.ps1"
    !insertmacro extractIf 1 spatial
    !insertmacro extractIf 2 zm
    !insertmacro extractIf 4 legacy
    !insertmacro extractIf 8 arm
    !insertmacro extractIf 16 host
    SetOutPath "$PLUGINSDIR"
    ClearErrors
    ExecWait '"$PLUGINSDIR\update.exe" --full $HWNDPARENT' $0
    IfErrors failed
 ${EndIf}
 SetErrorLevel $0
 Goto done
 failed:
 SetErrorLevel 1
 Abort
 done:
SectionEnd
