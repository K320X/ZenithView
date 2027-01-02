# Windows x64, isolated USB study. Default mode uses fabricated data only.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$LlvmMingw,
    [ValidateSet('Simulate','SimulateLarge','Inspect','Sample','Reconnect','Large','Register','Profiles','Rename','MusicCapabilities','MusicSelfTest')]
    [string]$Mode='Simulate',
    [switch]$Recent,
    [ValidateRange(1,2147483647)][int]$ProfileId
)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$chosen=$null
if($ProfileId -and ($Recent -or $Mode -in @('Simulate','SimulateLarge','Profiles','Register','MusicCapabilities','MusicSelfTest'))){
    throw 'Select exactly one profile or recent device, and a compatible mode.'
}
if($Mode -eq 'Rename' -and !$ProfileId){throw 'Rename requires ProfileId.'}
if($Mode -in @('Register','Rename') -and $PSVersionTable.PSVersion -lt [version]'7.4'){
    throw 'Register and Rename require PowerShell 7.4 or newer.'
}
if($Recent){
    if($Mode -in @('Simulate','SimulateLarge','Rename','Profiles','MusicSelfTest')){throw 'Recent is only for device tests.'}
    if($PSVersionTable.PSVersion -lt [version]'7.4'){throw 'Recent requires PowerShell 7.4 or newer.'}
    $now=Get-Date
    $candidates=@(Get-PnpDevice -Class WPD -PresentOnly | Where-Object {
        $_.InstanceId -match '^USB\\VID_05AC&' -and $_.FriendlyName -match 'iPhone'
    } | Where-Object {
        $arrival=(Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_LastArrivalDate -ErrorAction SilentlyContinue).Data
        $arrival -is [datetime] -and $arrival -le $now -and ($now-$arrival).TotalMinutes -le 15
    })
    if($candidates.Count -ne 1){throw 'Expected exactly one iPhone connected within the last 15 minutes.'}
    $chosen=$candidates[0].InstanceId
}
$root=(Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName.TrimEnd('\')
$volume=[IO.DriveInfo]::new([IO.Path]::GetPathRoot($root))
$needed=if($Mode -eq 'Large'){36GB}elseif($Mode -eq 'SimulateLarge'){12GB}else{1GB}
if($volume.DriveType -ne 'Fixed' -or $volume.DriveFormat -ne 'NTFS' -or $volume.AvailableFreeSpace -lt $needed){
    throw 'The study needs a local NTFS temporary directory and enough free space.'
}
$kits=Join-Path ([Environment]::GetFolderPath("ProgramFilesX86")) 'Windows Kits\10\Lib'
$guids=Get-ChildItem -LiteralPath $kits -Directory | Sort-Object Name -Descending |
    ForEach-Object {Join-Path $_.FullName 'um\x64\PortableDeviceGuids.lib'} |
    Where-Object {Test-Path -LiteralPath $_} | Select-Object -First 1
if(!$guids){throw 'Windows SDK with PortableDeviceGuids.lib required'}
$sdkLib=Split-Path -Parent $guids
$sdkVersion=Split-Path -Leaf (Split-Path -Parent (Split-Path -Parent $sdkLib))
$sqliteHeader=Join-Path (Split-Path -Parent $kits) ('Include\'+$sdkVersion+'\um\winsqlite')
$sqliteLib=Join-Path $sdkLib 'winsqlite3.lib'
$compiler=Join-Path $LlvmMingw 'bin\clang++.exe'
$leaf='zv-phone-'+[guid]::NewGuid().ToString('N')
$scratch=Join-Path $root $leaf
$exe=Join-Path $scratch 'study.exe'
$marker=Join-Path $scratch 'temporary-only.marker'
$log=Join-Path $scratch 'status.txt'
$errLog=Join-Path $scratch 'stderr.txt'
$src=if($Mode -in @('Simulate','SimulateLarge')){'simulated.cpp'}else{'probe.cpp'}
$source=Join-Path (Join-Path $PSScriptRoot 'iphone_probe') $src
$child=$null
$null=New-Item -Path $scratch -ItemType Directory
try {
    $null=New-Item -Path $marker -ItemType File
    & $compiler -std=c++20 -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -static -O2 -Wall -Wextra -Werror -I $sqliteHeader $source -lole32 -luuid -lpsapi -lbcrypt $guids $sqliteLib -o $exe
    if($LASTEXITCODE){throw 'Probe build failed'}
    if($Mode -eq 'Profiles'){
        & $exe profiles
        if($LASTEXITCODE){throw 'Could not list profiles in this terminal.'}
        return
    }
    # An unresponsive WPD call must not hold the caller forever. This worker owns no history.
    $start=@{FilePath=$exe;ArgumentList=$Mode.ToLowerInvariant();WorkingDirectory=$scratch;
             WindowStyle='Hidden';PassThru=$true;RedirectStandardOutput=$log;RedirectStandardError=$errLog}
    if($Recent){
        # Pass only to this child, never place a device identifier in arguments or on disk.
        $start.Environment=@{ZV_PROBE_PHONE=$chosen}
        $start.ArgumentList=@($Mode.ToLowerInvariant(),'selected')
    }
    if($ProfileId){$start.ArgumentList=@($Mode.ToLowerInvariant(),$ProfileId.ToString())}
    if($Mode -in @('Register','Rename')){
        if(!$start.Environment){$start.Environment=@{}}
        $alias=Read-Host 'Nombre local del iPhone (al registrar, en blanco usa el del dispositivo)'
        $start.Environment.ZV_PROBE_ALIAS=$alias
    }
    $child=Start-Process @start
    $normalWait=if($Mode -in @('Large','SimulateLarge')){300}else{30}
    $maxWait=$normalWait
    $clock=[Diagnostics.Stopwatch]::StartNew()
    $last=0
    while(!$child.WaitForExit(250)){
        $current=Get-Content -LiteralPath $log -Raw -ErrorAction SilentlyContinue
        if($current -and $current.Length -gt $last){
            $maxWait=if($current.TrimEnd() -match 'USB_WAIT_[^\r\n]+$'){130}else{$normalWait}
            $current.Substring($last).TrimEnd()
            $last=$current.Length
            $clock.Restart()
        }
        if($clock.Elapsed.TotalSeconds -gt $maxWait){throw 'No progress. Stopping only the study worker.'}
    }
    $child.WaitForExit()
    $current=Get-Content -LiteralPath $log -Raw
    if($current -and $current.Length -gt $last){$current.Substring($last).TrimEnd()}
    if($child.ExitCode -eq 3){throw 'No accessible media. Unlock the iPhone and check trust. An empty listing is not a successful backup.'}
    if($child.ExitCode -ne 0){throw "Study incomplete, worker exit code $($child.ExitCode)."}
    if(@(Get-ChildItem -LiteralPath $scratch -Filter '*.partial' -Force).Count){throw 'Unexpected partial after worker exit.'}
} finally {
    if($child){
        if(!$child.HasExited){$child.Kill(); $child.WaitForExit()}
        $child.Dispose()
    }
    $dir=Get-Item -LiteralPath $scratch -Force -ErrorAction SilentlyContinue
    if($dir -and $dir.FullName -eq $scratch -and $dir.Parent.FullName -eq $root -and
       $dir.Name -eq $leaf -and $dir.Name -match '^zv-phone-[0-9a-f]{32}$' -and
       !($dir.Attributes -band [IO.FileAttributes]::ReparsePoint) -and (Test-Path -LiteralPath $marker -PathType Leaf)){
        Remove-Item -LiteralPath $dir.FullName -Recurse -Force
    }
}
