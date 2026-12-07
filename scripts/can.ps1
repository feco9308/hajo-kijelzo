param(
    [ValidateSet('scan','status','version','update','diagnose','probe')][string]$Action='status',
    [ValidateSet('pcan','socketcan')][string]$Backend='pcan',
    [string]$Channel='', [int]$Bitrate=500000, [int]$Display=1,
    [string]$Key='provisioning/display-1/device.json'
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$python=Join-Path $root '.venv/Scripts/python.exe'
if(!(Test-Path $python)) {throw 'Create .venv and install tools/requirements.txt; see docs/FLASHING.md'}
$argsList=@("$root/tools/vega_flash.py",'--backend',$Backend,'--bitrate',"$Bitrate",'--display',"$Display")
if($Channel) {$argsList+=@('--channel',$Channel)}
if($Action -eq 'update') {$argsList+=@('--firmware',"$root/build-can/sharp_lcd.bin",'--key',(Join-Path $root $Key))}
else {$argsList+="--$Action"}
& $python @argsList
exit $LASTEXITCODE
