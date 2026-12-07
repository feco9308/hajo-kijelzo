param(
    [ValidateSet('bootloader','application','probe')][string]$Target='application',
    [string]$ProvisionDirectory='provisioning/display-1',
    [int]$Display=1,
    [switch]$ApprovedFirstInstall,
    [switch]$CanPhysicalLayerVerified,
    [ValidateSet('igen','nem')][string]$Approval='nem',
    [ValidateSet('igen','nem')][string]$PhysicalCheck='nem'
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$cli='C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe'
$python=Join-Path $root '.venv/Scripts/python.exe'
if($Approval -eq 'igen') {$ApprovedFirstInstall=$true}
if($PhysicalCheck -eq 'igen') {$CanPhysicalLayerVerified=$true}
if(!(Test-Path $cli)) {throw 'STM32CubeProgrammer CLI missing'}
if(!$CanPhysicalLayerVerified) {throw 'Confirm transceiver/termination/BOOT0 configuration before flash: -CanPhysicalLayerVerified'}
if($Target -in @('bootloader','probe') -and !$ApprovedFirstInstall) {
    throw 'This operation replaces the working firmware. Separate user approval is required: -ApprovedFirstInstall'
}
function Invoke-CLI([string[]]$Arguments) {
    & $cli @Arguments
    if($LASTEXITCODE) {throw "STM32 programmer failed ($LASTEXITCODE)"}
}
$connection=@('-c','port=SWD','freq=1000','mode=UR')
$build=Join-Path $root 'build-can'
$boot=Join-Path $build 'vega_bootloader.bin'
$app=Join-Path $build 'sharp_lcd.bin'
$elf=Join-Path $build 'sharp_lcd.elf'
$probe=Join-Path $build 'vega_can_probe.elf'
$provision=Join-Path $root $ProvisionDirectory
if($Target -eq 'probe') {
    if(!(Test-Path $probe)) {throw 'Build CAN targets first'}
} else {
    foreach($p in @($boot,$app,$elf,"$provision/device.json","$provision/config.bin")) {
        if(!(Test-Path -LiteralPath $p)) {throw "Missing: $p"}
    }
    & $python "$root/tools/vega_flash.py" --display $Display --firmware $app --key "$provision/device.json" --config "$provision/config.bin" --prepare-metadata "$provision/metadata.bin"
    if($LASTEXITCODE) {throw 'Offline image/metadata validation failed'}
    $cfg=[IO.File]::ReadAllBytes("$provision/config.bin")
    $identity=Get-Content -Raw "$provision/device.json" | ConvertFrom-Json
    if($cfg.Length -ne 48 -or [BitConverter]::ToUInt32($cfg,4) -ne $Display -or $identity.display -ne $Display) {throw 'Identity mismatch'}
    $configKey=($cfg[8..39] | ForEach-Object {$_.ToString('x2')}) -join ''
    if($configKey -ne $identity.key) {throw 'Config/key mismatch'}
}
$backup=Join-Path (Split-Path $root -Parent) ('Kijelzo-backups/can-'+(Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Force $backup | Out-Null
# All operations until the final branch below are reads. Save full flash AND
# option bytes before every explicit ST-Link installation. Never mass erase.
Invoke-CLI ($connection+@('-u','0x08000000','0x20000',"$backup/flash.bin"))
Invoke-CLI ($connection+@('-u','0x40022020','4',"$backup/optr.bin"))
Invoke-CLI ($connection+@('-u','0x1FFF75E0','2',"$backup/flash-size.bin"))
Invoke-CLI ($connection+@('-u','0xE0042000','4',"$backup/device-id.bin"))
$size=[BitConverter]::ToUInt16([IO.File]::ReadAllBytes("$backup/flash-size.bin"),0)
$id=[BitConverter]::ToUInt32([IO.File]::ReadAllBytes("$backup/device-id.bin"),0) -band 0xFFF
if($size -ne 128 -or $id -ne 0x468) {throw 'Expected STM32G431/G441 device ID 0x468 and 128 KiB flash'}
$optr=[BitConverter]::ToUInt32([IO.File]::ReadAllBytes("$backup/optr.bin"),0)
if(($optr -band 0x04000000) -ne 0 -or ($optr -band 0x08000000) -eq 0) {
    throw 'PB8 boot configuration not compatible: require nSWBOOT0=0, nBOOT0=1. No Option Bytes were changed.'
}
if(($optr -band 0xFF) -ne 0xAA) {throw 'This workflow requires RDP level 0; no protection changes are automated'}
if($Target -eq 'application') {
    # Refuse a legacy / different bootloader installation before application erase.
    $flash=[IO.File]::ReadAllBytes("$backup/flash.bin")
    $expected=[IO.File]::ReadAllBytes($boot)
    for($i=0;$i -lt $expected.Length;$i++) {if($flash[$i] -ne $expected[$i]) {throw 'Installed bootloader differs from this build; inspect before proceeding'}}
    for($i=0;$i -lt 48;$i++) {if($flash[0x1F800+$i] -ne $cfg[$i]) {throw 'Installed identity differs; refusing overwrite'}}
}
Write-Host "Recoverable full flash backup: $backup/flash.bin"
if($Target -eq 'probe') {
    Invoke-CLI ($connection+@('-d',$probe,'-v','-rst'))
    return
}
if($Target -eq 'bootloader') {
    Invoke-CLI ($connection+@('-d',$boot,'0x08000000','-v'))
    Invoke-CLI ($connection+@('-d',"$provision/config.bin",'0x0801F800','-v'))
}
# Remove old validity BEFORE programming the application. Page erase is scoped
# to metadata; metadata's final verified image is programmed only after the app.
Invoke-CLI ($connection+@('-e','62'))
Invoke-CLI ($connection+@('-d',$elf,'-v'))
Invoke-CLI ($connection+@('-d',"$provision/metadata.bin",'0x0801F000','-v','-rst'))
Write-Host 'ST-Link write/verify completed. CAN discovery, boot, LCD and interruption tests are still required.'
