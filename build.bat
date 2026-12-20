@echo off
setlocal enabledelayedexpansion

if /I "%1"=="test" goto run_test
if /I "%1"=="clean" goto run_clean
if /I "%1"=="cia" goto run_cia

if not exist "c:\devkitPro\libctru\include\3ds.h" (
    echo ===================================================
    echo 3DS Headers are missing! Downloading them now...
    echo ===================================================
    c:\devkitPro\msys2\usr\bin\pacman.exe -S --noconfirm 3ds-dev
)

set DEVKITPRO=/c/devkitPro
set DEVKITARM=/c/devkitPro/devkitARM
set PATH=c:\devkitPro\msys2\usr\bin;c:\devkitPro\devkitARM\bin;c:\devkitPro\tools\bin;%PATH%

echo.
echo Starting 3DS Compilation...
make > build_log.txt 2>&1
set BUILD_RC=%ERRORLEVEL%
type build_log.txt
echo.
if %BUILD_RC% NEQ 0 (
    echo BUILD FAILED - check build_log.txt for errors
    exit /b %BUILD_RC%
)
echo BUILD SUCCESSFUL

if /I "%1"=="run" goto run_3dslink
exit /b 0

:run_cia
set DEVKITPRO=/c/devkitPro
set DEVKITARM=/c/devkitPro/devkitARM
set PATH=c:\devkitPro\msys2\usr\bin;c:\devkitPro\devkitARM\bin;c:\devkitPro\tools\bin;%PATH%
where bannertool >nul 2>&1
if %ERRORLEVEL% NEQ 0 (
    echo bannertool not found on PATH or in c:\devkitPro\tools\bin\.
    echo Install bannertool and makerom, or download the built .cia from GitHub Actions CI.
    exit /b 1
)
where makerom >nul 2>&1
if %ERRORLEVEL% NEQ 0 (
    echo makerom not found on PATH or in c:\devkitPro\tools\bin\.
    echo Install bannertool and makerom, or download the built .cia from GitHub Actions CI.
    exit /b 1
)
echo Building .3dsx and .cia...
make cia > build_log.txt 2>&1
set BUILD_RC=%ERRORLEVEL%
type build_log.txt
if %BUILD_RC% NEQ 0 (
    echo CIA BUILD FAILED - check build_log.txt for errors
    exit /b %BUILD_RC%
)
echo CIA BUILD SUCCESSFUL
exit /b 0

:run_3dslink
if "%2"=="" (
    echo Usage: build.bat run ^<3DS_IP^>
    exit /b 1
)
if not exist "c:\devkitPro\tools\bin\3dslink.exe" (
    echo 3dslink.exe not found in c:\devkitPro\tools\bin\
    exit /b 1
)
echo Pushing Miitopia_3DS_SaveEditor.3dsx to %2 via 3dslink...
c:\devkitPro\tools\bin\3dslink.exe Miitopia_3DS_SaveEditor.3dsx -a %2
exit /b %ERRORLEVEL%

:run_test
set HOST_CXX=
if exist "c:\devkitPro\msys2\mingw64\bin\g++.exe" (
    set "PATH=c:\devkitPro\msys2\mingw64\bin;%PATH%"
    set "HOST_CXX=g++"
) else if exist "c:\devkitPro\msys2\ucrt64\bin\g++.exe" (
    set "PATH=c:\devkitPro\msys2\ucrt64\bin;%PATH%"
    set "HOST_CXX=g++"
) else if exist "c:\devkitPro\msys2\usr\bin\g++.exe" (
    set "PATH=c:\devkitPro\msys2\usr\bin;%PATH%"
    set "HOST_CXX=g++"
) else (
    where g++ >nul 2>&1
    if !ERRORLEVEL! EQU 0 (
        set "HOST_CXX=g++"
    )
)

if "%HOST_CXX%"=="" (
    echo Native g++ not found. Install MSYS2 gcc or mingw64 gcc via devkitPro pacman:
    echo   c:\devkitPro\msys2\usr\bin\pacman.exe -S --noconfirm gcc
    exit /b 1
)

echo Running host unit tests with %HOST_CXX%...
%HOST_CXX% -std=gnu++17 -Wall -Wextra -Werror -O2 -DHOST_TEST -Iinclude tests\test_miitopia_save.cpp source\miitopia_save.cpp source\miitopia_grub_names.cpp source\save_backend.cpp source\sha256.cpp source\backup_manager.cpp source\ui_shell.cpp -o tests\test_runner.exe
if %ERRORLEVEL% NEQ 0 (
    echo HOST TEST COMPILE FAILED
    exit /b %ERRORLEVEL%
)
tests\test_runner.exe
exit /b %ERRORLEVEL%

:run_clean
set PATH=c:\devkitPro\msys2\usr\bin;%PATH%
make clean
exit /b %ERRORLEVEL%
