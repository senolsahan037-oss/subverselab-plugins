; ELEK Windows installer (3 Dec 2026, owner: Windows buyers on MuseHub get the standalone app too, not only the VST3).
; One file for both uses:
;   MuseHub: launch_desk/musehub_2026-12-03_elek_win/build.sh passes the musedrm-protected ELEK.exe + ELEK.vst3 (built on the Mac).
;   CI (subverselab-plugins, elek-windows): the same script on the unprotected build, silently installed, tested and uninstalled.
; makensis -DPAYLOAD=<folder holding ELEK.exe and ELEK.vst3> -DOUTFILE=<setup .exe> [-DVERSION=x.y.z] ELEK.nsi
; The DLL and the three models are packed ONCE (inside ELEK.vst3\Contents\x86_64-win) and copied beside ELEK.exe at install time.
; MuseHub runs it silently (/S). App ID for the portal's "Application ID" field: SubverseLab_ELEK (the uninstall key).
; On the Mac, makensis 3.13 aborts (bad_alloc, "Generating language tables") when LANG/LC_ALL are empty: set en_US.UTF-8.
Unicode true
!ifndef VERSION
  !define VERSION "2.0.0"
!endif
!ifndef PAYLOAD
  !error "pass -DPAYLOAD=<folder with ELEK.exe and ELEK.vst3>"
!endif
!ifndef OUTFILE
  !define OUTFILE "ELEK-${VERSION}-Windows-Setup.exe"
!endif
!define APPID "SubverseLab_ELEK"
!define UNKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPID}"

Name "ELEK ${VERSION}"
OutFile "${OUTFILE}"
InstallDir "$PROGRAMFILES64\SubverseLab\ELEK"
RequestExecutionLevel admin
; the models are float weights and barely compress
SetCompressor zlib
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "ELEK"
VIAddVersionKey "CompanyName" "SubverseLab"
VIAddVersionKey "FileDescription" "ELEK installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "SubverseLab"

!include "x64.nsh"
Page directory
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "ELEK needs 64-bit Windows." /SD IDOK
    Abort
  ${EndIf}
  SetRegView 64
FunctionEnd

Section "ELEK"
  SetShellVarContext all
  ; VST3 first (replace any older bundle; DLL and models sit inside Contents\x86_64-win)
  RMDir /r "$COMMONFILES64\VST3\ELEK.vst3"
  SetOutPath "$COMMONFILES64\VST3"
  File /r "${PAYLOAD}\ELEK.vst3"
  ; app: ELEK.exe looks for onnxruntime.dll and the models beside itself; copied from the VST3 just installed
  SetOutPath "$INSTDIR"
  File "${PAYLOAD}\ELEK.exe"
  !define VD "$COMMONFILES64\VST3\ELEK.vst3\Contents\x86_64-win"
  CopyFiles /SILENT "${VD}\onnxruntime.dll" "$INSTDIR"
  CopyFiles /SILENT "${VD}\htdemucs.onnx" "$INSTDIR"
  CopyFiles /SILENT "${VD}\htdemucs_6s.onnx" "$INSTDIR"
  CopyFiles /SILENT "${VD}\drumsep.onnx" "$INSTDIR"
  IfFileExists "$INSTDIR\drumsep.onnx" +3 0
    MessageBox MB_OK|MB_ICONSTOP "ELEK: the models could not be copied to $INSTDIR." /SD IDOK
    Abort
  WriteUninstaller "$INSTDIR\Uninstall ELEK.exe"
  CreateDirectory "$SMPROGRAMS\SubverseLab"
  CreateShortcut "$SMPROGRAMS\SubverseLab\ELEK.lnk" "$INSTDIR\ELEK.exe"
  ; uninstall entry (MuseHub reads it to update / uninstall)
  WriteRegStr HKLM "${UNKEY}" "DisplayName" "ELEK"
  WriteRegStr HKLM "${UNKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNKEY}" "Publisher" "SubverseLab"
  WriteRegStr HKLM "${UNKEY}" "DisplayIcon" "$INSTDIR\ELEK.exe"
  WriteRegStr HKLM "${UNKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNKEY}" "UninstallString" '"$INSTDIR\Uninstall ELEK.exe"'
  WriteRegStr HKLM "${UNKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall ELEK.exe" /S'
  WriteRegDWORD HKLM "${UNKEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNKEY}" "NoRepair" 1
SectionEnd

Function un.onInit
  SetRegView 64
FunctionEnd

Section "Uninstall"
  SetShellVarContext all
  Delete "$SMPROGRAMS\SubverseLab\ELEK.lnk"
  RMDir "$SMPROGRAMS\SubverseLab"
  RMDir /r "$COMMONFILES64\VST3\ELEK.vst3"
  Delete "$INSTDIR\ELEK.exe"
  Delete "$INSTDIR\onnxruntime.dll"
  Delete "$INSTDIR\htdemucs.onnx"
  Delete "$INSTDIR\htdemucs_6s.onnx"
  Delete "$INSTDIR\drumsep.onnx"
  Delete "$INSTDIR\Uninstall ELEK.exe"
  RMDir "$INSTDIR"
  RMDir "$PROGRAMFILES64\SubverseLab"
  DeleteRegKey HKLM "${UNKEY}"
SectionEnd
