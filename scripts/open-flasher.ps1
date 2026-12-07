$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$python=Join-Path $root '.venv/Scripts/pythonw.exe'
if(!(Test-Path -LiteralPath $python)) {throw 'Create .venv and install tools/requirements.txt; see docs/FLASHING.md'}
Start-Process -FilePath $python -ArgumentList @('"'+(Join-Path $root 'tools/vega_flash_gui.py')+'"') -WorkingDirectory $root -WindowStyle Hidden
