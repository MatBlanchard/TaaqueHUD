@echo off
setlocal
pushd "%~dp0"
if not defined VSCMD_ARG_TGT_ARCH (
    for /f "usebackq delims=" %%V in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -all -products * -find VC\Auxiliary\Build\vcvars64.bat`) do (
        if not defined VSCMD_ARG_TGT_ARCH call "%%V" || exit /b 1
    )
)
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    echo Ouvrez une invite MSVC x64, ou installez les outils C++ de Visual Studio.
    exit /b 1
)
rc /nologo /fo "%TEMP%\TaaqueHud.res" hud.rc || exit /b 1
set "TAAQUE_OUTPUT=%~1"
if not defined TAAQUE_OUTPUT set "TAAQUE_OUTPUT=TaaqueHUD.exe"
cl /nologo /std:c++17 /utf-8 /EHsc /W4 /O2 /MT /Fo"%TEMP%\TaaqueHud.obj" hud.cpp /link /subsystem:windows /out:"%TAAQUE_OUTPUT%" "%TEMP%\TaaqueHud.res" user32.lib gdi32.lib shell32.lib dwmapi.lib winhttp.lib bcrypt.lib comdlg32.lib windowscodecs.lib ole32.lib msimg32.lib dinput8.lib dxguid.lib winmm.lib
exit /b %errorlevel%
