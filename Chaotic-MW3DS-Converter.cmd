@echo off
setlocal
cd /d "%~dp0"
if exist ".venv\Scripts\python.exe" (
  ".venv\Scripts\python.exe" tools\converter\app.py %*
) else (
  python tools\converter\app.py %*
)
if errorlevel 1 pause
