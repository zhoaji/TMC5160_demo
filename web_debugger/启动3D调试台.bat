@echo off
title MOTODRIVE 3D Web Debugger
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0start_server.ps1"
if errorlevel 1 pause
