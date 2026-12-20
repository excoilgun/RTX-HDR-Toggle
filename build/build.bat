@echo off
setlocal
cd /d "%~dp0.."

pushd res
rc /nologo /fo app.res res.rc || goto :fail
popd

cl /nologo /std:c++17 /O1 /MT /EHsc /utf-8 ^
   /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
   /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 ^
   src\main.cpp res\app.res /Fe:RTX-HDR-Toggle.exe ^
   /link /SUBSYSTEM:WINDOWS /MANIFEST:NO ^
   kernel32.lib user32.lib gdi32.lib advapi32.lib ole32.lib shell32.lib ^
   crypt32.lib wintrust.lib gdiplus.lib version.lib || goto :fail

echo Built RTX-HDR-Toggle.exe
exit /b 0

:fail
echo Build failed
exit /b 1
