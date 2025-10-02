@echo off
setlocal enabledelayedexpansion

REM ===== Config =====
set BUILD_DIR=build
set BUILD_TYPE=Release
set ARCH=x64

REM ===== Point to CMake bundled with VS2019 Build Tools =====
set CMAKE="%ProgramFiles(x86)%\Microsoft Visual Studio\2019\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

if not exist %CMAKE% (
    echo CMake not found at %CMAKE%
    exit /b 1
)

REM ===== Configure & Build =====
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"

%CMAKE% -S . -B "%BUILD_DIR%" -A %ARCH% -DCMAKE_BUILD_TYPE=%BUILD_TYPE%
if errorlevel 1 goto :error

%CMAKE% --build "%BUILD_DIR%" --config %BUILD_TYPE% -- /m
if errorlevel 1 goto :error

REM ===== Run from output dir (so kernel is found) =====
pushd "%BUILD_DIR%\%BUILD_TYPE%"
echo.
echo === Running %CD%\async_multidevice.exe ===
async_multidevice.exe
popd

echo.
echo Done.
goto :eof

:error
echo.
echo Build failed. Check messages above.
exit /b 1
