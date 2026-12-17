@echo off
rem Makes the 3DS dictionary files from the Yomitan .zip files in tools\dictionaries into tools\dictionaries\for-3ds (the SD card is left alone).
cd /d "%~dp0"
where py >nul 2>nul
if %errorlevel%==0 (
    py -3 "tools\make_dicts.py" %*
) else (
    python "tools\make_dicts.py" %*
)
echo.
pause
