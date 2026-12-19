; 共用安装与升级逻辑，使用构建时生成的产品标识和独立维护锁。
Unicode true
ManifestDPIAware true
SetCompressor /SOLID lzma
!include "${IDENTITY}"
!if "${PRODUCT_CHANNEL}" == "dev"
  !define UPDATE_PREFIX "RCODE_DEV"
!else if "${PRODUCT_CHANNEL}" == "release"
  !define UPDATE_PREFIX "RCODE"
!else
  !error "未知的产品渠道"
!endif
!ifdef SIGN
  !uninstfinalize '${SIGN} "%1"'
!endif
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"

!define UNINST "Software\Microsoft\Windows\CurrentVersion\Uninstall\${PRODUCT_STEM}"
!define RUNKEY "Software\Microsoft\Windows\CurrentVersion\Run"
!define ICON "${__FILEDIR__}/../icons/windows/AppIcon.ico"
!define MUI_ICON "${ICON}"
!define MUI_UNICON "${ICON}"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\${PRODUCT_EXE}"
Name "${PRODUCT_NAME}"
OutFile "${OUT}"
InstallDir "$LOCALAPPDATA\Programs\${PRODUCT_FOLDER}"
RequestExecutionLevel user
VIProductVersion "${PRODUCT_NUMVERSION}.0"
VIAddVersionKey "ProductName" "${PRODUCT_NAME}"
VIAddVersionKey "ProductVersion" "${PRODUCT_VERSION}"
VIAddVersionKey "FileVersion" "${PRODUCT_NUMVERSION}"
VIAddVersionKey "FileDescription" "${PRODUCT_NAME} Installer"
VIAddVersionKey "LegalCopyright" "See NOTICE.txt"

!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_COMPONENTS
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "SimpChinese"

Var PathReason
LangString WrongPath ${LANG_ENGLISH} "${PRODUCT_NAME} did not modify the installation folder: $PathReason"
LangString WrongPath ${LANG_SIMPCHINESE} "${PRODUCT_NAME} 未修改安装目录：$PathReason"
LangString PathFixed ${LANG_ENGLISH} "the destination is not the fixed per-user ${PRODUCT_NAME} folder (P1)"
LangString PathFixed ${LANG_SIMPCHINESE} "目标不是当前用户的固定 ${PRODUCT_NAME} 目录（P1）"
LangString PathUnsupported ${LANG_ENGLISH} "the drive path is unsupported (P2)"
LangString PathUnsupported ${LANG_SIMPCHINESE} "不支持此驱动器路径（P2）"
LangString PathRedirect ${LANG_ENGLISH} "a file or folder is redirected (P3)"
LangString PathRedirect ${LANG_SIMPCHINESE} "文件或目录存在重定向（P3）"
LangString PathUnreadable ${LANG_ENGLISH} "a component is inaccessible or is not a folder (P4)"
LangString PathUnreadable ${LANG_SIMPCHINESE} "路径无法访问，或其中一项不是目录（P4）"
LangString PathUnowned ${LANG_ENGLISH} "the existing folder does not have a matching ${PRODUCT_NAME} installation marker (P5)"
LangString PathUnowned ${LANG_SIMPCHINESE} "已有目录没有匹配的 ${PRODUCT_NAME} 安装标记（P5）"
LangString InUse ${LANG_ENGLISH} "Quit all ${PRODUCT_NAME} windows, the tray and any unpacked ${PRODUCT_NAME} copy, then try again. No app was stopped."
LangString InUse ${LANG_SIMPCHINESE} "请完全退出 ${PRODUCT_NAME}、托盘和正在运行的免安装 ${PRODUCT_NAME}，再试一次。安装器不会关闭程序。"
LangString StageFailed ${LANG_ENGLISH} "The new files could not be installed. The previous folder was left in place or retained beside it."
LangString StageFailed ${LANG_SIMPCHINESE} "无法安装新文件。旧安装保持原位，或保留在同一父目录下。"
LangString Forget ${LANG_ENGLISH} "Also delete ${PRODUCT_NAME} sessions and settings (optional)"
LangString Forget ${LANG_SIMPCHINESE} "同时删除 ${PRODUCT_NAME} 会话和设置（可选）"
LangString ForgetFailed ${LANG_ENGLISH} "${PRODUCT_NAME} data could not be fully removed. It may contain redirected or in-use files. Nothing outside the ${PRODUCT_NAME} profile was selected."
LangString ForgetFailed ${LANG_SIMPCHINESE} "无法清理全部 ${PRODUCT_NAME} 数据，目录可能包含重定向或占用的文件。未选择 ${PRODUCT_NAME} 数据目录以外的资料。"
LangString Desktop ${LANG_ENGLISH} "Desktop shortcut"
LangString Desktop ${LANG_SIMPCHINESE} "桌面快捷方式"

Var Lease
Var Target
Var Stage
Var Saved
Var KeepShortcut
Var EraseData
Var Reopen

; Compare only the fixed per-user path supplied by NSIS shell variables. Walk
; the exact same absolute drive path up to its root; a bare C: is drive-relative.
; Read the Win32 error in the same System call, before the plug-in can change it.
; An absent component is safe on first install; a junction, another Win32
; error, or a non-directory ancestor is still a hard stop.
!macro CHECK_ANCESTORS PATH LEAF_CAN_BE_FILE FAILURE
  StrCpy $0 "${PATH}"
  StrCpy $3 "$0" 3
  StrCpy $2 "$3" 2 1
  ${If} $2 != ":\"
    StrCpy $PathReason "$(PathUnsupported)"
    Goto ${FAILURE}
  ${EndIf}
  StrCpy $4 "${LEAF_CAN_BE_FILE}"
  ${Do}
    System::Call 'kernel32::GetFileAttributesW(w r0)i.r1 ?e'
    Pop $2
    ${If} $1 == -1
      ${If} $0 == $3
        StrCpy $PathReason "$(PathUnreadable)"
        Goto ${FAILURE}
      ${EndIf}
      ${If} $2 != 2
      ${AndIf} $2 != 3
        StrCpy $PathReason "$(PathUnreadable)"
        Goto ${FAILURE}
      ${EndIf}
    ${Else}
      IntOp $2 $1 & 0x400
      ${If} $2 != 0
        StrCpy $PathReason "$(PathRedirect)"
        Goto ${FAILURE}
      ${EndIf}
      IntOp $2 $1 & 0x10
      ${If} $2 == 0
      ${AndIf} $4 == 0
        StrCpy $PathReason "$(PathUnreadable)"
        Goto ${FAILURE}
      ${EndIf}
    ${EndIf}
    ${If} $0 == $3
      ${ExitDo}
    ${EndIf}
    StrCpy $4 "0"
    ${GetParent} "$0" $1
    StrLen $2 "$1"
    ${If} $2 < 3
      StrCpy $0 "$3"
    ${Else}
      StrCpy $0 "$1"
    ${EndIf}
  ${Loop}
!macroend

!macro CHECK_MARKER PATH FAILURE
  !insertmacro CHECK_ANCESTORS "${PATH}\.rcode-product" 1 ${FAILURE}
  StrCpy $PathReason "$(PathUnowned)"
  ClearErrors
  FileOpen $0 "${PATH}\.rcode-product" r
  IfErrors ${FAILURE}
  FileRead $0 $1
  FileClose $0
  StrCmp $1 "${PRODUCT_ID}" +2
    Goto ${FAILURE}
!macroend

; The workbench holds a shared byte-range lock in the same file. Keep this
; exclusive lock until installer/uninstaller completion. Never taskkill.
!macro TAKE_LEASE P
Function ${P}TakeLease
  !insertmacro CHECK_ANCESTORS "$LOCALAPPDATA\${PRODUCT_STEM}.maintenance.lock" 1 busy
  System::Call 'kernel32::CreateFileW(w "$LOCALAPPDATA\${PRODUCT_STEM}.maintenance.lock", i 0xc0000000, i 3, p 0, i 4, i 0x200080, p 0) p.r0'
  StrCpy $Lease $0
  ${If} $Lease == -1
    Goto busy
  ${EndIf}
  System::Alloc 32
  Pop $1
  System::Call '*$1(i 0, i 0, i 0, i 0, i 0, i 0, i 0, i 0)'
  System::Call 'kernel32::LockFileEx(p $Lease, i 3, i 0, i 1, i 0, p r1)i.r2'
  System::Free $1
  ${If} $2 == 0
    System::Call 'kernel32::CloseHandle(p $Lease)'
    Goto busy
  ${EndIf}
  Return
  busy:
    SetErrorLevel 5
    MessageBox MB_OK|MB_ICONSTOP "$(InUse)" /SD IDOK
    Abort
FunctionEnd
!macroend
!insertmacro TAKE_LEASE ""
!insertmacro TAKE_LEASE "un."

Function .onInit
  SetShellVarContext current
  ${If} $INSTDIR != "$LOCALAPPDATA\Programs\${PRODUCT_FOLDER}"
    StrCpy $PathReason "$(PathFixed)"
    Goto wrong
  ${EndIf}
  !insertmacro CHECK_ANCESTORS "$INSTDIR" 0 wrong
  ; 仅应用发起的静默升级等待父进程，不关闭其他工作台或后台任务。
  ${If} ${Silent}
    ReadEnvStr $0 "${UPDATE_PREFIX}_UPDATE_PARENT"
    ${If} $0 != ""
      ReadEnvStr $Reopen "${UPDATE_PREFIX}_REOPEN"
      System::Call 'kernel32::OpenProcess(i 0x100000, i 0, i r0)p.r1'
      ${If} $1 != 0
        System::Call 'kernel32::WaitForSingleObject(p r1, i 30000)i.r2'
        System::Call 'kernel32::CloseHandle(p r1)'
        ${If} $2 != 0
          SetErrorLevel 5
          Abort
        ${EndIf}
      ${EndIf}
      System::Call 'kernel32::SetEnvironmentVariableW(w "${UPDATE_PREFIX}_UPDATE_PARENT", p 0)'
      System::Call 'kernel32::SetEnvironmentVariableW(w "${UPDATE_PREFIX}_REOPEN", p 0)'
    ${EndIf}
    ClearErrors
  ${EndIf}
  Call TakeLease
  System::Call 'kernel32::GetFileAttributesW(w "$INSTDIR")i.r0'
  ${If} $0 != -1
    !insertmacro CHECK_MARKER "$INSTDIR" wrong
  ${EndIf}
  Return
  wrong:
    SetErrorLevel 6
    MessageBox MB_OK|MB_ICONSTOP "$(WrongPath)" /SD IDOK
    Abort
FunctionEnd

Section "${PRODUCT_NAME}" SecApp
  SectionIn RO
  StrCpy $Target "$INSTDIR"
  StrCpy $Saved ""
  StrCpy $KeepShortcut "0"
  IfFileExists "$DESKTOP\${PRODUCT_NAME}.lnk" 0 +2
    StrCpy $KeepShortcut "1"
  !insertmacro CHECK_ANCESTORS "$Target" 0 failed
  ClearErrors
  CreateDirectory "$LOCALAPPDATA\Programs"
  IfErrors failed
  GetTempFileName $Stage "$LOCALAPPDATA\Programs"
  IfErrors failed
  Delete "$Stage"
  CreateDirectory "$Stage"
  IfErrors failed
  StrCpy $INSTDIR "$Stage"
  !include "${FILES}"
  IfErrors failed
  WriteUninstaller "$Stage\uninstall.exe"
  IfErrors failed
  FileOpen $0 "$Stage\.rcode-product" w
  IfErrors failed
  FileWrite $0 "${PRODUCT_ID}"
  FileClose $0
  IfErrors failed
  SetOutPath "$LOCALAPPDATA\Programs"
  StrCpy $INSTDIR "$Target"
  System::Call 'kernel32::GetFileAttributesW(w "$Target")i.r0'
  ${If} $0 != -1
    !insertmacro CHECK_MARKER "$Target" failed
    ClearErrors
    GetTempFileName $Saved "$LOCALAPPDATA\Programs"
    IfErrors failed
    Delete "$Saved"
    Rename "$Target" "$Saved"
    IfErrors failed
  ${EndIf}
  ClearErrors
  Rename "$Stage" "$Target"
  IfErrors restore
  CreateShortcut "$SMPROGRAMS\${PRODUCT_NAME}.lnk" "$Target\${PRODUCT_EXE}"
  ${If} $KeepShortcut == "1"
    CreateShortcut "$DESKTOP\${PRODUCT_NAME}.lnk" "$Target\${PRODUCT_EXE}"
  ${EndIf}
  WriteRegStr HKCU "${UNINST}" "DisplayName" "${PRODUCT_NAME}"
  WriteRegStr HKCU "${UNINST}" "DisplayVersion" "${PRODUCT_VERSION}"
  WriteRegStr HKCU "${UNINST}" "DisplayIcon" "$Target\${PRODUCT_EXE},0"
  WriteRegStr HKCU "${UNINST}" "InstallLocation" "$Target"
  WriteRegStr HKCU "${UNINST}" "UninstallString" '"$Target\uninstall.exe"'
  WriteRegStr HKCU "${UNINST}" "QuietUninstallString" '"$Target\uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINST}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST}" "NoRepair" 1
  Goto installed
  restore:
    ${If} $Saved != ""
      ClearErrors
      Rename "$Saved" "$Target"
    ${EndIf}
  failed:
    StrCpy $INSTDIR "$Target"
    SetErrorLevel 7
    MessageBox MB_OK|MB_ICONSTOP "$(StageFailed)" /SD IDOK
    Abort
  installed:
SectionEnd

Section /o "$(Desktop)" SecDesktop
  CreateShortcut "$DESKTOP\${PRODUCT_NAME}.lnk" "$INSTDIR\${PRODUCT_EXE}"
SectionEnd

Function .onInstSuccess
  System::Call 'kernel32::CloseHandle(p $Lease)'
  ${If} $Reopen == "1"
    SetOutPath "$INSTDIR"
    Exec '"$INSTDIR\${PRODUCT_EXE}"'
  ${EndIf}
FunctionEnd

Function un.onInit
  SetShellVarContext current
  ${If} $INSTDIR != "$LOCALAPPDATA\Programs\${PRODUCT_FOLDER}"
    StrCpy $PathReason "$(PathFixed)"
    Goto wrong
  ${EndIf}
  !insertmacro CHECK_MARKER "$INSTDIR" wrong
  Call un.TakeLease
  StrCpy $EraseData "0"
  Return
  wrong:
    SetErrorLevel 6
    MessageBox MB_OK|MB_ICONSTOP "$(WrongPath)" /SD IDOK
    Abort
FunctionEnd

; Components are selected before running; keep data on silent uninstall.
!if "${PRODUCT_CHANNEL}" == "dev"
Section /o "un.$(Forget)" UnSecData
SectionEnd
!endif

Section "un.${PRODUCT_NAME}" UnSecApp
  SectionIn RO
  !if "${PRODUCT_CHANNEL}" == "dev"
  SectionGetFlags ${UnSecData} $0
  IntOp $EraseData $0 & ${SF_SELECTED}
  ${If} $EraseData != 0
  ${AndIfNot} ${Silent}
    System::Call 'kernel32::CloseHandle(p $Lease)'
    ClearErrors
    ExecWait '"$INSTDIR\${PRODUCT_EXE}" --windows-forget-dev-profile' $0
    ${If} ${Errors}
    ${OrIf} $0 != 0
      SetErrorLevel 8
      MessageBox MB_OK|MB_ICONSTOP "$(ForgetFailed)" /SD IDOK
      Abort
    ${EndIf}
    Call un.TakeLease
  ${EndIf}
  !endif
  !include "${UNFILES}"
  Delete "$INSTDIR\.rcode-product"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\${PRODUCT_NAME}.lnk"
  Delete "$DESKTOP\${PRODUCT_NAME}.lnk"
  DeleteRegValue HKCU "${RUNKEY}" "${PRODUCT_RUN}"
  DeleteRegKey HKCU "${UNINST}"
SectionEnd
