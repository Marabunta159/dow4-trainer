@echo off
rem Builds dist\DoW4-Trainer.exe (single file, no console)
cd /d "%~dp0"
python -m PyInstaller --noconfirm --onefile --windowed --name DoW4-Trainer ^
  --add-data "%~dp0agent;agent" ^
  --exclude-module pygame --exclude-module numpy --exclude-module matplotlib ^
  --distpath dist --workpath build --specpath build trainer.py
