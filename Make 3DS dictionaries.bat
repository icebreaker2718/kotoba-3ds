@echo off
rem Makes the 3DS dictionary files from the Yomitan .zip files in tools\dictionaries and copies them to the SD card.
cd /d "%~dp0"
where py >nul 2>nul
if %errorlevel%==0 (
    py -3 "tools\make_dicts.py" %*
) else (
    python "tools\make_dicts.py" %*
)
echo.
pause
