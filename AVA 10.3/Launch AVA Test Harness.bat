@echo off
cd /d "%~dp0"
python ava_audio_test_gui.py
if errorlevel 1 (
    echo.
    echo Failed to launch. Make sure Python is installed and in your PATH.
    echo Required packages: pip install sounddevice soundfile numpy
    pause
)
