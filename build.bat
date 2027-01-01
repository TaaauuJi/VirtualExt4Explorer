@echo off
setlocal enabledelayedexpansion

cd /d "%~dp0"
set OUT_DIR=build
set OBJ_DIR=%OUT_DIR%\obj

:: Check if clean is requested
if "%~1"=="clean" (
    echo Cleaning build artifacts...
    if exist "%OBJ_DIR%" rmdir /s /q "%OBJ_DIR%"
    for %%f in (LegacyExplorer.exe VirtualExt4ExplorerCLI.exe VirtualExt4Explorer.exe VirtualExt4Explorer.dll VirtualExt4Explorer.deps.json VirtualExt4Explorer.runtimeconfig.json VirtualExt4Explorer.pdb ExplorerFS.dll ExplorerFS.lib ExplorerFS.exp vhd-explorer-gpui.exe vhd-explorer-gpui-admin.exe VHD-Explorer-win-x64.zip) do (
        if exist "%OUT_DIR%\%%f" del /q "%OUT_DIR%\%%f"
    )
    exit /b 0
)

:: Ensure build directories exist
if not exist %OUT_DIR% mkdir %OUT_DIR%
if not exist %OBJ_DIR% mkdir %OBJ_DIR%

echo Building Virtual Ext4 Explorer...

:: Initialize MSVC environment if cl is not in path
where cl >nul 2>nul
if %ERRORLEVEL% neq 0 (
    echo Initializing MSVC environment...
    set "VS_PATH="
    if exist "C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe" (
        for /f "usebackq tokens=*" %%i in (`"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath`) do (
            set "VS_PATH=%%i"
        )
    )
    if defined VS_PATH (
        call "!VS_PATH!\VC\Auxiliary\Build\vcvarsall.bat" x64
    ) else (
        echo Visual Studio installation not found via vswhere. Trying default path...
        call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat" x64
    )
)

:: Re-check if MSVC tools are now in the path
where cl >nul 2>nul
if %ERRORLEVEL% neq 0 (
    echo ERROR: cl.exe not found. Please ensure Visual Studio C++ build tools are installed.
    exit /b 1
)

if "%~1"=="desktop" goto desktop
if /i "%~1"=="bridge" (
    cl /nologo /O1 /MT /std:c++17 /EHsc /D_CRT_SECURE_NO_WARNINGS /Isrc /Ilwext4\include /Ilwext4\include\generated /Ilwext4\blockdev\windows /LD desktop\Bridge.cpp src\VHDManager.cpp src\ExplorerFS.cpp src\AOWManager.cpp src\aow\flat_image.cpp src\aow\overlay_store.cpp src\aow\merged_fs.cpp lwext4\src\*.c lwext4\blockdev\windows\*.c user32.lib gdi32.lib shell32.lib d3d11.lib d3dcompiler.lib virtdisk.lib comdlg32.lib ole32.lib advapi32.lib shlwapi.lib /Fobuild\obj\ /Febuild\ExplorerFS.dll
    exit /b !errorlevel!
)
:: Compile resources
rc /nologo /fo%OBJ_DIR%\resource.res src\resource.rc
if %ERRORLEVEL% neq 0 (
    echo ERROR: Resource compilation failed.
    exit /b %ERRORLEVEL%
)

set INCLUDES=/I"src" /I"imgui" /I"lwext4/include" /I"lwext4/include/generated" /I"lwext4/blockdev/windows"
set SOURCES=src\main.cpp src\Cli.cpp src\VHDManager.cpp src\ExplorerFS.cpp src\AOWManager.cpp src\aow\flat_image.cpp src\aow\overlay_store.cpp src\aow\merged_fs.cpp imgui\imgui.cpp imgui\imgui_demo.cpp imgui\imgui_draw.cpp imgui\imgui_tables.cpp imgui\imgui_widgets.cpp imgui\misc\cpp\imgui_stdlib.cpp imgui\backends\imgui_impl_win32.cpp imgui\backends\imgui_impl_dx11.cpp lwext4\src\*.c lwext4\blockdev\windows\*.c
set LIBS=user32.lib gdi32.lib shell32.lib d3d11.lib d3dcompiler.lib virtdisk.lib comdlg32.lib ole32.lib advapi32.lib shlwapi.lib

cl /nologo /O1 /MT /std:c++17 /EHsc /D_CRT_SECURE_NO_WARNINGS %INCLUDES% %SOURCES% %OBJ_DIR%\resource.res  %LIBS% /Fe%OUT_DIR%\LegacyExplorer.exe /Fo%OBJ_DIR%\ /link /SUBSYSTEM:WINDOWS
set GUI_RC=%ERRORLEVEL%

if %GUI_RC% equ 0 (
    echo SUCCESS: LegacyExplorer.exe built.

    :: Console CLI front-end: same backends, no GUI manifest, no resource.res.
    if not exist %OBJ_DIR%\cli mkdir %OBJ_DIR%\cli
    set CLI_SOURCES=!SOURCES:src\main.cpp=src\cli_main.cpp!
    cl /nologo /O1 /MT /std:c++17 /EHsc /D_CRT_SECURE_NO_WARNINGS %INCLUDES% !CLI_SOURCES! %LIBS% /Fe%OUT_DIR%\VirtualExt4ExplorerCLI.exe /Fo%OBJ_DIR%\cli\ /link /SUBSYSTEM:CONSOLE
    if errorlevel 1 (
        echo FAILED: VirtualExt4ExplorerCLI.exe build failed.
        exit /b 1
    )
    echo SUCCESS: VirtualExt4ExplorerCLI.exe built.

    goto desktop
) else (
    echo FAILED: errorlevel %GUI_RC%
    exit /b %GUI_RC%
)
:desktop
set OBJS=
for %%f in (build\obj\ext4*.obj build\obj\file_windows.obj build\obj\VHDManager.obj build\obj\ExplorerFS.obj build\obj\AOWManager.obj build\obj\flat_image.obj build\obj\merged_fs.obj build\obj\overlay_store.obj) do set OBJS=!OBJS! "%%f"
cl /nologo /MT /std:c++17 /EHsc /LD /I"src" /I"lwext4/include" /I"lwext4/include/generated" /I"lwext4/blockdev/windows" desktop\Bridge.cpp !OBJS! user32.lib gdi32.lib shell32.lib d3d11.lib d3dcompiler.lib virtdisk.lib comdlg32.lib ole32.lib advapi32.lib shlwapi.lib /Fobuild\obj\Bridge.obj /Febuild\ExplorerFS.dll
if errorlevel 1 exit /b 1
dotnet build desktop\VirtualExt4Explorer.csproj -c Release -o build
exit /b %errorlevel%