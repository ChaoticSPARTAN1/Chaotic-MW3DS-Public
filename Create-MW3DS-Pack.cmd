@echo off
setlocal
cd /d "%~dp0"
if not exist ".venv\Scripts\python.exe" (
    where python >nul 2>nul
    if errorlevel 1 (
        echo Python 3.10 or newer is required. Install it from https://www.python.org/downloads/
        goto failed
    )
    python -m venv .venv
    if errorlevel 1 goto failed
)
".venv\Scripts\python.exe" -c "import numpy, PIL, miniaudio, imageio_ffmpeg" >nul 2>nul
if errorlevel 1 (
    echo Installing the local converter packages...
    ".venv\Scripts\python.exe" -m pip install -r requirements.txt
    if errorlevel 1 goto failed
)
".venv\Scripts\python.exe" "tools\convert\create_pack.py" %*
if errorlevel 1 goto failed
echo.
echo Pack creation finished. The data folder is in .tools\user-packs.
goto end
:failed
echo.
echo Pack creation failed. Read the error above.
:end
echo.
pause
