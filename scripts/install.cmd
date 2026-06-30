@echo off
setlocal enableextensions

REM ============================================================================
REM Preem mini-filter — install + load.
REM Administrator olarak çalıştırılmalı; testsigning açık olmalı:
REM     bcdedit /set testsigning on    (yeniden başlat)
REM
REM Kullanım:
REM     install              -> Debug x64 (varsayılan)
REM     install Release      -> Release x64
REM ============================================================================

set "_CFG=%~1"
if "%_CFG%"=="" set "_CFG=Debug"

set "_HERE=%~dp0"
REM Iki olasi OutDir: solution build (SolutionDir=preem) ya da vcxproj direkt
REM build (SolutionDir=driver). Her ikisini de dene.
set "_SYS_SLN=%_HERE%..\bin\x64\%_CFG%\Preem\Preem.sys"
set "_SYS_PRJ=%_HERE%..\driver\bin\x64\%_CFG%\Preem.sys"
if exist "%_SYS_SLN%" (
    set "_SYS=%_SYS_SLN%"
) else if exist "%_SYS_PRJ%" (
    set "_SYS=%_SYS_PRJ%"
) else (
    set "_SYS=%_SYS_SLN%"
)
set "_DST=%WinDir%\System32\drivers\Preem.sys"

net session >nul 2>nul
if errorlevel 1 (
    echo [install] HATA: Administrator olarak calistirin.
    exit /b 1
)

if not exist "%_SYS%" (
    echo [install] HATA: Preem.sys bulunamadi: %_SYS%
    echo            Once driver'i build et: build.cmd %_CFG% x64
    exit /b 1
)

echo [install] Preem.sys kopyalaniyor -^> %_DST%
copy /y "%_SYS%" "%_DST%" >nul
if errorlevel 1 exit /b 1

sc query Preem >nul 2>nul
if errorlevel 1 (
    echo [install] Servis olusturuluyor ^(filesys, altitude 385201^).
    sc create Preem type= filesys binPath= "%_DST%" start= demand DisplayName= "Preem EDR mini-filter"
    if errorlevel 1 exit /b 1
) else (
    echo [install] Servis zaten var; binPath guncelleniyor.
    sc config Preem binPath= "%_DST%" >nul
)

echo [install] fltmc load Preem
fltmc load Preem
if errorlevel 1 (
    echo [install] HATA: fltmc load basarisiz. Testsigning acik mi?
    exit /b 1
)

echo [install] Tamam. Agent'i baslat:
echo            "%_HERE%..\agent\bin\x64\%_CFG%\PreemAgent.exe"
endlocal
