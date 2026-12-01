@echo off
setlocal
cd /d "%~dp0"
title SmartPlant web server

rem --- find a REAL python (skip the Microsoft Store stub) ---
set "PY="
for %%P in (
  "C:\Espressif\tools\python\python.exe"
  "%LOCALAPPDATA%\Programs\Python\Python313\python.exe"
  "%LOCALAPPDATA%\Programs\Python\Python312\python.exe"
  "%LOCALAPPDATA%\Programs\Python\Python311\python.exe"
  "%LOCALAPPDATA%\Programs\Python\Python310\python.exe"
  "C:\Python313\python.exe"
  "C:\Python312\python.exe"
  "C:\Python311\python.exe"
) do if not defined PY if exist %%P set "PY=%%P"

if defined PY (
  echo Using Python: %PY%
  "%PY%" serve.py 5173
  goto :done
)

where node >nul 2>nul
if not errorlevel 1 (
  echo Python not found, falling back to Node.js
  node serve.js 5173
  goto :done
)

echo.
echo [ERROR] Neither Python 3 nor Node.js was found.
echo Install Python 3: https://www.python.org/downloads/
echo   (tick "Add python.exe to PATH" during setup)
pause
:done
