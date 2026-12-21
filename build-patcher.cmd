@echo off
setlocal enabledelayedexpansion

REM ============================================================================
REM build-patcher.cmd -- Build (and optionally test/run) the Angels95 launcher
REM                      in AngelPatcher/ without rebuilding the full game.
REM
REM Requires: a MinGW-w64 toolchain (g++, gcc, windres, make). Detects
REM           C:\raylib\w64devkit, C:\msys64\ucrt64 and C:\msys64\mingw64, or
REM           falls back to whatever is already on PATH.
REM
REM Args: fast      incremental rebuild (keep build/ objects, skip clean)
REM       debug     MODE=debug (-O0 -g)
REM       test      run unit tests + local-HTTP integration test
REM       run       launch AngelPatcher\Angels95Patcher.exe after building
REM       clean     remove build output and exit (no build)
REM       nocopy    do not copy Angels95Patcher.exe into System\ (if present)
REM   e.g.  build-patcher.cmd fast debug test
REM         build-patcher.cmd run
REM ============================================================================

REM --- Parse optional args ---
set FAST=0
set DEBUG=0
set RUNTESTS=0
set RUN=0
set CLEANONLY=0
set NOCOPY=0
:parse_args
if "%~1"=="" goto args_done
if /i "%~1"=="fast"      set FAST=1
if /i "%~1"=="-fast"     set FAST=1
if /i "%~1"=="debug"     set DEBUG=1
if /i "%~1"=="-debug"    set DEBUG=1
if /i "%~1"=="test"      set RUNTESTS=1
if /i "%~1"=="-test"     set RUNTESTS=1
if /i "%~1"=="run"       set RUN=1
if /i "%~1"=="-run"      set RUN=1
if /i "%~1"=="clean"     set CLEANONLY=1
if /i "%~1"=="-clean"    set CLEANONLY=1
if /i "%~1"=="nocopy"    set NOCOPY=1
if /i "%~1"=="-nocopy"   set NOCOPY=1
shift
goto parse_args
:args_done

set ROOT=%~dp0
set PATCHER_DIR=%ROOT%AngelPatcher
set OUT_DIR=%ROOT%System
set EXE=%PATCHER_DIR%\Angels95Patcher.exe

REM --- Pick a MinGW toolchain if it is installed in a known location ---
set TOOLBIN=
if exist "C:\raylib\w64devkit\bin\g++.exe" set "TOOLBIN=C:\raylib\w64devkit\bin"
if not defined TOOLBIN if exist "C:\msys64\ucrt64\bin\g++.exe" set "TOOLBIN=C:\msys64\ucrt64\bin"
if not defined TOOLBIN if exist "C:\msys64\mingw64\bin\g++.exe" set "TOOLBIN=C:\msys64\mingw64\bin"
if defined TOOLBIN (
    set "PATH=!TOOLBIN!;%PATH%"
    echo Toolchain: !TOOLBIN!
) else (
    echo Toolchain: using PATH
)

echo === Checking prerequisites ===
where g++ >nul 2>&1
if errorlevel 1 (
    echo ERROR: g++ not found.
    exit /b 1
)
where gcc >nul 2>&1
if errorlevel 1 (
    echo ERROR: gcc not found.
    exit /b 1
)
where windres >nul 2>&1
if errorlevel 1 (
    echo ERROR: windres not found.
    exit /b 1
)
set MAKE_CMD=
where mingw32-make >nul 2>&1
if not errorlevel 1 set "MAKE_CMD=mingw32-make"
if not defined MAKE_CMD (
    where make >nul 2>&1
    if not errorlevel 1 set "MAKE_CMD=make"
)
if not defined MAKE_CMD (
    echo ERROR: mingw32-make / make not found.
    exit /b 1
)
echo Make: %MAKE_CMD%
g++ --version | findstr /i "g++"

REM --- Ensure the AngelPatcher submodule is present ---
if not exist "%PATCHER_DIR%\Makefile" (
    echo.
    echo AngelPatcher submodule missing - fetching it...
    pushd "%ROOT%"
    git submodule update --init AngelPatcher
    if errorlevel 1 (
        echo ERROR: could not fetch the AngelPatcher submodule
        popd
        exit /b 1
    )
    popd
)
if not exist "%PATCHER_DIR%\Makefile" (
    echo ERROR: %PATCHER_DIR%\Makefile not found
    exit /b 1
)

if not defined NUMBER_OF_PROCESSORS set NUMBER_OF_PROCESSORS=4
set "MAKE_ARGS=-j%NUMBER_OF_PROCESSORS%"
if "%DEBUG%"=="1" (
    set "MAKE_ARGS=!MAKE_ARGS! MODE=debug"
    echo Build mode: debug ^(-O0 -g^)
) else (
    echo Build mode: release ^(-O2^)
)

pushd "%PATCHER_DIR%"

if "%CLEANONLY%"=="1" (
    echo.
    echo === Cleaning AngelPatcher ===
    %MAKE_CMD% clean
    set RC=!errorlevel!
    popd
    if not "!RC!"=="0" (
        echo ERROR: clean failed
        exit /b !RC!
    )
    echo AngelPatcher cleaned.
    exit /b 0
)

set "WANT_MODE=release"
if "%DEBUG%"=="1" set "WANT_MODE=debug"
set "WANT_CFG=%WANT_MODE% %TOOLBIN%"

REM `fast` keeps build/ objects, but switching between release/debug or between
REM toolchains changes the object ABI/flags; make cannot detect that, so force
REM a clean whenever the previous build's configuration differs.
if "%FAST%"=="1" (
    if exist "build\.build-config" (
        set /p PREV_CFG=<"build\.build-config"
        if not "!PREV_CFG!"=="%WANT_CFG%" (
            echo Build mode or toolchain changed - forcing a clean build.
            set FAST=0
        )
    )
)

if "%FAST%"=="1" (
    echo Incremental: keeping build/ objects
) else (
    echo.
    echo === Cleaning previous AngelPatcher build ===
    %MAKE_CMD% clean
)

echo.
echo === Building AngelPatcher ===
%MAKE_CMD% %MAKE_ARGS%
if errorlevel 1 (
    echo ERROR: AngelPatcher build failed
    if "%FAST%"=="1" echo Hint: rerun without "fast" for a clean build ^(switching toolchains requires it^).
    popd
    exit /b 1
)
if not exist "%EXE%" (
    echo ERROR: %EXE% was not produced
    popd
    exit /b 1
)
if not exist "build" mkdir "build" >nul 2>&1
> "build\.build-config" echo %WANT_CFG%
echo Angels95Patcher.exe built.

if "%RUNTESTS%"=="1" (
    echo.
    echo === Running AngelPatcher tests ===
    %MAKE_CMD% %MAKE_ARGS% test
    if errorlevel 1 (
        echo ERROR: AngelPatcher tests failed
        popd
        exit /b 1
    )
    echo AngelPatcher tests passed.
)

popd

if "%NOCOPY%"=="0" (
    if exist "%OUT_DIR%" (
        echo.
        echo === Copying to System\ ===
        copy /y "%EXE%" "%OUT_DIR%\Angels95Patcher.exe" >nul
        if errorlevel 1 (
            echo ERROR: could not copy Angels95Patcher.exe to %OUT_DIR%
            exit /b 1
        )
        echo Copied to %OUT_DIR%\Angels95Patcher.exe
    ) else (
        echo Note: System\ not found - skipping copy ^(use "nocopy" to silence^).
    )
)

if "%RUN%"=="1" (
    echo.
    echo === Launching Angels95Patcher ===
    start "" "%EXE%"
)

echo.
echo Done.
exit /b 0
