@echo off
setlocal enableextensions

REM ============================================================================
REM Preem mini-filter — convenience build wrapper.
REM
REM Kullanım:
REM     build              -> Debug x64
REM     build Release      -> Release x64
REM     build Debug ARM64  -> Debug ARM64
REM
REM Önkoşul:
REM     - EWDK: LaunchBuildEnv.cmd çağrılmış (PATH'te msbuild olmalı)
REM     - veya WDK yüklü tam VS 2019/2022
REM ============================================================================

set "_CFG=%~1"
set "_PLT=%~2"
if "%_CFG%"=="" set "_CFG=Debug"
if "%_PLT%"=="" set "_PLT=x64"

where msbuild >nul 2>nul
if errorlevel 1 (
    echo [build] HATA: msbuild PATH'te yok. EWDK icin LaunchBuildEnv.cmd calistirin,
    echo         ya da Developer Command Prompt'tan calistirin.
    exit /b 1
)

echo [build] Configuration=%_CFG% Platform=%_PLT%
msbuild "%~dp0Preem.sln" /nologo /m /v:minimal ^
        /p:Configuration=%_CFG% /p:Platform=%_PLT%

endlocal & exit /b %ERRORLEVEL%
