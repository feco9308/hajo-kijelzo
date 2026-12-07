@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\open-flasher.ps1"
if errorlevel 1 pause
