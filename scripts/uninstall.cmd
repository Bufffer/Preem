@echo off
setlocal enableextensions

REM ============================================================================
REM Preem mini-filter — unload + uninstall.
REM Administrator olarak çalıştırılmalı.
REM ============================================================================

net session >nul 2>nul
if errorlevel 1 (
    echo [uninstall] HATA: Administrator olarak calistirin.
    exit /b 1
)

echo [uninstall] fltmc unload Preem
fltmc unload Preem 2>nul

echo [uninstall] sc delete Preem
sc delete Preem 2>nul

set "_DST=%WinDir%\System32\drivers\Preem.sys"
if exist "%_DST%" (
    echo [uninstall] %_DST% siliniyor
    del /f "%_DST%" 2>nul
)

echo [uninstall] Bitti.
endlocal
