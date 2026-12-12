@echo off
title SUBWAY SUR36S builder
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0builder\build.ps1"
echo.
pause
