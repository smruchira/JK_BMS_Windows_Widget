@echo off
setlocal
cd /d "%~dp0"
where cl.exe >nul 2>&1
if errorlevel 1 (
 echo Open the x64 Native Tools Command Prompt for VS 2022, then run this batch file.
 pause
 exit /b 1
)
cl /nologo /std:c++17 /EHsc /O2 /MT /DUNICODE /D_UNICODE /I"%WindowsSdkDir%Include\%WindowsSDKVersion%cppwinrt" JK_BMS_WinRT.cpp /Fe:JK_BMS_WinRT_x64.exe /link /SUBSYSTEM:WINDOWS windowsapp.lib user32.lib gdi32.lib
if errorlevel 1 (
 echo Build failed. Install Desktop development with C++ and a recent Windows SDK.
) else (
 echo Built JK_BMS_WinRT_x64.exe
)
pause
