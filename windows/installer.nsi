; User-scoped Windows x64 installer for the companion. Never touches the device.
Unicode true
RequestExecutionLevel user
ManifestDPIAware true
SetCompressor /SOLID lzma
!include "MUI2.nsh"
!include "nsDialogs.nsh"
!include "x64.nsh"
!include "LogicLib.nsh"

!define APP "Watcher Voice Keyboard"
!define KEY "WatcherVoiceKeyboard"
!ifdef TESTROOT
  ; Smoke tests do not register a real login item or contact a running helper.
  !define HOME "${TESTROOT}\${APP}"
  !define RUN "Software\${TESTID}\Startup"
  !define ARP "Software\${TESTID}\Uninstall"
  !define LINK "${TESTROOT}\${APP}.lnk"
  !define SIGNAL "${TESTID}"
!else
  !define HOME "$LOCALAPPDATA\Programs\${APP}"
  !define RUN "Software\Microsoft\Windows\CurrentVersion\Run"
  !define ARP "Software\Microsoft\Windows\CurrentVersion\Uninstall\${KEY}"
  !define LINK "$SMPROGRAMS\${APP}.lnk"
  !define SIGNAL "WatcherVoiceKeyboard"
!endif
!define START '"$INSTDIR\WatcherVoice.exe" --startup'
!define VERSION "2.1.1"
Name "${APP}"
OutFile "${OUTPUT}"
InstallDir "${HOME}"
BrandingText "${APP}   ${VERSION}"
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${APP}"
VIAddVersionKey "FileDescription" "Watcher Voice Keyboard Setup (Windows x64)"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "Watcher Voice Keyboard contributors"
AutoCloseWindow true
ShowInstDetails nevershow
ShowUninstDetails nevershow
!define MUI_ICON "voice.ico"
!define MUI_UNICON "voice.ico"
Page custom Welcome SaveChoice
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGEEX "${LANGDIR}" "SimpChinese"

LangString Heading ${LANG_ENGLISH} "Install Watcher Voice Keyboard"
LangString Heading ${LANG_SIMPCHINESE} "安装 Watcher 语音键盘"
LangString Scope ${LANG_ENGLISH} "For your Windows account only. No administrator access required."
LangString Scope ${LANG_SIMPCHINESE} "仅安装到当前 Windows 账户，无需管理员权限。"
LangString Description ${LANG_ENGLISH} "For first use, connect Watcher to your PC using its bottom USB port. The app starts after installation. Click a text field, hold the wheel to speak and release to insert."
LangString Description ${LANG_SIMPCHINESE} "首次使用，请用 Watcher 底部的 USB 接口连接电脑。安装完成后，助手会自动运行。点一下输入框，按住滚轮说话，松开即可输入。"
LangString Login ${LANG_ENGLISH} "Start automatically when I sign in to Windows"
LangString Login ${LANG_SIMPCHINESE} "登录 Windows 时自动启动"
LangString Hint ${LANG_ENGLISH} "Right-click the tray icon to change this setting or quit. When you start recording on Watcher, audio goes to CodeCraft for transcription."
LangString Hint ${LANG_SIMPCHINESE} "右键任务栏图标可更改自启设置或退出。只有在 Watcher 上开始录音后，语音才会发送到 CodeCraft 云端进行识别。"
LangString Requirements ${LANG_ENGLISH} "Requires x64 Windows and .NET Framework 4.8 or later."
LangString Requirements ${LANG_SIMPCHINESE} "需要 x64 版 Windows 和 .NET Framework 4.8 或更高版本。"
LangString Busy ${LANG_ENGLISH} "Finish dictation and exit Watcher Voice Keyboard from the system tray, then try again."
LangString Busy ${LANG_SIMPCHINESE} "请先结束录音，从任务栏退出 Watcher 语音键盘后重试。"
LangString InUse ${LANG_ENGLISH} "Another setup is running or an existing file or startup item belongs to another installation."
LangString InUse ${LANG_SIMPCHINESE} "安装程序已在运行，或目标位置、登录启动项已被其他程序占用。"
LangString Failed ${LANG_ENGLISH} "Setup could not finish. Check your Windows account permissions and try again."
LangString Failed ${LANG_SIMPCHINESE} "操作未完成，请检查当前账户的写入权限后重试。"
LangString OpenApp ${LANG_ENGLISH} "Open Watcher Voice Keyboard from the Windows Start menu."
LangString OpenApp ${LANG_SIMPCHINESE} "请从 Windows 开始菜单打开 Watcher Voice Keyboard。"

Var StartAtLogin
Var LoginBox
Var SetupLock

!macro Fail Response
  SetErrorLevel 1
  MessageBox MB_OK|MB_ICONEXCLAMATION "$(${Response})" /SD IDOK
  Abort
!macroend

!macro LockSetup
  SetShellVarContext current
  SetRegView 64
  System::Call 'kernel32::CreateMutexW(p 0, i 0, w "Local\${SIGNAL}.Setup") p.r0 ?e'
  Pop $1
  StrCpy $SetupLock $0
  ${If} $SetupLock == 0
  ${OrIf} $1 == 183
    !insertmacro Fail InUse
  ${EndIf}
!macroend

Function .onInit
  !insertmacro LockSetup
  ${IfNot} ${IsNativeAMD64}
    !insertmacro Fail Requirements
  ${EndIf}
  ReadRegDWORD $0 HKLM "SOFTWARE\Microsoft\NET Framework Setup\NDP\v4\Full" "Release"
  ${If} $0 < 528040
    !insertmacro Fail Requirements
  ${EndIf}
  StrCpy $INSTDIR "${HOME}"
  StrCpy $StartAtLogin ${BST_CHECKED}
  ReadRegStr $0 HKCU "${RUN}" "${KEY}"
  ${If} $0 != ""
  ${AndIf} $0 != '${START}'
    !insertmacro Fail InUse
  ${EndIf}
  ReadRegStr $1 HKCU "${ARP}" "InstallLocation"
  ${If} $1 == $INSTDIR
    ; Reinstallation respects a user's previous opt-out.
    ${If} $0 == ""
      StrCpy $StartAtLogin ${BST_UNCHECKED}
    ${EndIf}
  ${ElseIf} $1 != ""
  ${OrIf} ${FileExists} "$INSTDIR\WatcherVoice.exe"
  ${OrIf} ${FileExists} "$INSTDIR\Uninstall.exe"
  ${OrIf} ${FileExists} "${LINK}"
    !insertmacro Fail InUse
  ${EndIf}
FunctionEnd

Function un.onInit
  !insertmacro LockSetup
  ReadRegStr $0 HKCU "${ARP}" "InstallLocation"
  ${If} $INSTDIR != "${HOME}"
  ${OrIf} $0 != $INSTDIR
    !insertmacro Fail InUse
  ${EndIf}
FunctionEnd

Function Welcome
  !insertmacro MUI_HEADER_TEXT "$(Heading)" "$(Scope)"
  nsDialogs::Create 1018
  Pop $0
  ${If} $0 == error
    !insertmacro Fail Failed
  ${EndIf}
  ${NSD_CreateLabel} 0 6u 100% 49u "$(Description)"
  Pop $0
  ${NSD_CreateCheckbox} 0 60u 100% 20u "$(Login)"
  Pop $LoginBox
  ${NSD_SetState} $LoginBox $StartAtLogin
  ${NSD_CreateLabel} 0 94u 100% 42u "$(Hint)"
  Pop $0
  nsDialogs::Show
FunctionEnd
Function SaveChoice
  ${NSD_GetState} $LoginBox $StartAtLogin
FunctionEnd

; A live dictation ignores the shutdown request. Never kill the helper.
!macro StopIdle
  System::Call 'kernel32::OpenEventW(i 2, i 0, w "Local\${SIGNAL}.ExitV2") p.r0'
  ${If} $0 != 0
    System::Call 'kernel32::SetEvent(p r0)'
    System::Call 'kernel32::CloseHandle(p r0)'
  ${EndIf}
  StrCpy $1 50
  ${Do}
    System::Call 'kernel32::OpenMutexW(i 0x100000, i 0, w "Local\${SIGNAL}.V1") p.r0'
    ${If} $0 == 0
      ${ExitDo}
    ${EndIf}
    System::Call 'kernel32::CloseHandle(p r0)'
    Sleep 100
    IntOp $1 $1 - 1
    ${If} $1 == 0
      !insertmacro Fail Busy
    ${EndIf}
  ${Loop}
!macroend

Section
  StrCpy $INSTDIR "${HOME}"
  !insertmacro StopIdle
  ClearErrors
  SetOutPath "$INSTDIR"
  SetOverwrite on
  File "/oname=WatcherVoice.exe" "${HELPER}"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  ${If} ${Errors}
    !insertmacro Fail Failed
  ${EndIf}
  WriteRegStr HKCU "${ARP}" "DisplayName" "${APP}"
  WriteRegStr HKCU "${ARP}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${ARP}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${ARP}" "DisplayIcon" '"$INSTDIR\WatcherVoice.exe",0'
  WriteRegStr HKCU "${ARP}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKCU "${ARP}" "NoModify" 1
  WriteRegDWORD HKCU "${ARP}" "NoRepair" 1
  CreateShortcut "${LINK}" "$INSTDIR\WatcherVoice.exe"
  ${If} ${Errors}
    !insertmacro Fail Failed
  ${EndIf}
  ${If} $StartAtLogin == ${BST_CHECKED}
    WriteRegStr HKCU "${RUN}" "${KEY}" '${START}'
    ${If} ${Errors}
      !insertmacro Fail Failed
    ${EndIf}
  ${Else}
    ReadRegStr $0 HKCU "${RUN}" "${KEY}"
    ${If} $0 == '${START}'
      DeleteRegValue HKCU "${RUN}" "${KEY}"
      ${If} ${Errors}
        !insertmacro Fail Failed
      ${EndIf}
    ${EndIf}
  ${EndIf}
  ; Normal user installs launch immediately. Automated installs start at sign-in.
  IfSilent done
  ClearErrors
  Exec '"$INSTDIR\WatcherVoice.exe"'
  ${If} ${Errors}
    MessageBox MB_OK|MB_ICONINFORMATION "$(OpenApp)"
  ${EndIf}
  done:
SectionEnd

Section "Uninstall"
  !insertmacro StopIdle
  ClearErrors
  Delete "$INSTDIR\WatcherVoice.exe"
  ${If} ${Errors}
    !insertmacro Fail Failed
  ${EndIf}
  ReadRegStr $0 HKCU "${RUN}" "${KEY}"
  ${If} $0 == '${START}'
    DeleteRegValue HKCU "${RUN}" "${KEY}"
    ${If} ${Errors}
      !insertmacro Fail Failed
    ${EndIf}
  ${EndIf}
  Delete "${LINK}"
  DeleteRegKey HKCU "${ARP}"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  ; Keep the existing per-user, protected pairing for reinstallation.
SectionEnd
