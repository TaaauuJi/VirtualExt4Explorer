@echo off
setlocal
cd /d "%~dp0"
if exist "%USERPROFILE%\.cargo\bin\cargo.exe" set "PATH=%USERPROFILE%\.cargo\bin;%PATH%"
set "CARGO_FLAG="
if /i "%~1"=="release" set "CARGO_FLAG=--release"
if defined CARGO_FLAG (
    call ..\build.bat bridge
    if errorlevel 1 exit /b 1
    cd /d "%~dp0"
)
cargo build --locked %CARGO_FLAG%
if errorlevel 1 exit /b 1
set "PROFILE=debug"
if defined CARGO_FLAG set "PROFILE=release"
powershell.exe -NoProfile -File "%~dp0package.ps1" -Profile "%PROFILE%"
exit /b %errorlevel%
