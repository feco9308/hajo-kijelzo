param([ValidateSet('all','application','bootloader')][string]$Target='all', [string]$Version='')
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$bundles=Join-Path $env:LOCALAPPDATA 'stm32cube/bundles'
$gcc=Get-ChildItem (Join-Path $bundles 'gnu-tools-for-stm32') -Recurse -Filter arm-none-eabi-gcc.exe | Sort-Object FullName -Descending | Select-Object -First 1
$ninja=Get-ChildItem (Join-Path $bundles 'ninja') -Recurse -Filter ninja.exe | Sort-Object FullName -Descending | Select-Object -First 1
if(!$gcc -or !$ninja) {throw 'STM32 GCC/Ninja bundle missing'}
$versionArgs=@()
if($Version) {
    if($Version -notmatch '^(0x[0-9a-fA-F]{1,8}|[0-9]{1,10})$') {throw 'Invalid numeric version'}
    $versionArgs=@("-DVEGA_APP_VERSION=$Version")
}
# Unspecified version preserves CMake's existing selection instead of silently
# downgrading an explicitly selected version on the next VS Code build.
cmake -S $root -B "$root/build-can" -G Ninja "-DCMAKE_MAKE_PROGRAM=$($ninja.FullName)" "-DARM_GCC_BIN=$($gcc.DirectoryName.Replace('\','/'))" -DVEGA_CAN=ON @versionArgs
if($LASTEXITCODE) {throw 'CAN configure failed'}
$buildArgs=@('--build',"$root/build-can")
if($Target -eq 'application') {$buildArgs+=@('--target','sharp_lcd')}
if($Target -eq 'bootloader') {$buildArgs+=@('--target','vega_bootloader')}
cmake @buildArgs
if($LASTEXITCODE) {throw 'CAN build failed'}
