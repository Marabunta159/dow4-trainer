@echo off
rem Builds dist\DoW4-Trainer.exe (single file, no console)
cd /d "%~dp0"
python -m PyInstaller --noconfirm --distpath dist --workpath build DoW4-Trainer.spec
