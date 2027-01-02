# Local research only. No path to a phone or user library is accepted.
param(
    [Parameter(Mandatory)][string]$LlvmMingw,
    [switch]$Large,
    [switch]$Discover
)
$ErrorActionPreference='Stop'
# The five interrupted workers intentionally exit with 83. Check every exit code below.
$PSNativeCommandUseErrorActionPreference=$false
$root=(Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName.TrimEnd('\')
$leaf='zv-lab-'+[guid]::NewGuid().ToString('N')
$scratch=Join-Path $root $leaf
$kits=Join-Path ([Environment]::GetFolderPath("ProgramFilesX86")) 'Windows Kits\10'
$sdk=Get-ChildItem -LiteralPath (Join-Path $kits 'Include') -Directory | Where-Object {
    (Test-Path -LiteralPath (Join-Path $_.FullName 'um\winsqlite\winsqlite3.h')) -and
    (Test-Path -LiteralPath (Join-Path $kits ('Lib\'+$_.Name+'\um\x64\winsqlite3.lib')))
} | Sort-Object Name -Descending | Select-Object -First 1
if(!$sdk){throw 'Windows SDK with WinSQLite required'}
$compiler=Join-Path $LlvmMingw 'bin\clang++.exe'
$include=Join-Path $sdk.FullName 'um\winsqlite'
$lib=Join-Path $kits ('Lib\'+$sdk.Name+'\um\x64\winsqlite3.lib')
$exe=Join-Path $scratch 'study.exe'
$null=New-Item -Path $scratch -ItemType Directory
try {
    $null=New-Item -Path (Join-Path $scratch 'synthetic-only.marker') -ItemType File
    if($Discover){
        $discovery=Join-Path $scratch 'discovery.exe'
        $guids=Join-Path $kits ('Lib\'+$sdk.Name+'\um\x64\PortableDeviceGuids.lib')
        & $compiler -std=c++20 -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -static -O2 -Wall -Wextra (Join-Path $PSScriptRoot 'iphone_discovery.cpp') -lole32 $guids -o $discovery
        if($LASTEXITCODE){throw 'Discovery build failed'}
        & $discovery
        if($LASTEXITCODE){throw 'WPD discovery failed'}
    }
    & $compiler -std=c++20 -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -static -O2 -Wall -Wextra -I $include (Join-Path $PSScriptRoot 'iphone_lab.cpp') $lib -lbcrypt -lpsapi -o $exe
    if($LASTEXITCODE){throw 'Study build failed'}
    Push-Location -LiteralPath $scratch
    try {
        $steps=@('history','1','2','3','4','5','cuts','clashes','catalog')
        if($Large){
            $volume=[IO.DriveInfo]::new([IO.Path]::GetPathRoot($scratch))
            if($volume.DriveType -ne 'Fixed' -or $volume.DriveFormat -ne 'NTFS' -or $volume.AvailableFreeSpace -lt 12GB){
                throw 'Large experiment requires a local NTFS temporary directory with 12 GiB free'
            }
            $steps+='large'
        }
        foreach($step in $steps){
            $expected=if($step -match '^[1-5]$'){83}else{0}
            & $exe $step
            if($LASTEXITCODE -ne $expected){throw "Unexpected code $LASTEXITCODE for $step"}
        }
        # The same isolated NTFS test directory, a separate local engine and database.
        $engine=Join-Path $scratch 'engine.exe'
        & $compiler -std=c++20 -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -static -O2 -Wall -Wextra -Werror -I $include (Join-Path $PSScriptRoot 'iphone_engine.cpp') $lib -lbcrypt -lole32 -lpsapi -o $engine
        if($LASTEXITCODE){throw 'Backup engine build failed'}
        $runs=@('core','catalog','c0','r0','c1','r1','c2','r2','c3','r3','c4','r4','c5','r5')
        if($Large){$runs+='large'}
        foreach($run in $runs){
            $expected=if($run -match '^c[0-5]$'){84}else{0}
            & $engine $run
            if($LASTEXITCODE -ne $expected){throw "Unexpected code $LASTEXITCODE in engine $run"}
        }
    } finally { Pop-Location }
} finally {
    $dir=Get-Item -LiteralPath $scratch -Force -ErrorAction SilentlyContinue
    if($dir -and $dir.FullName -eq $scratch -and $dir.Parent.FullName -eq $root -and
        $dir.Name -eq $leaf -and $dir.Name -match '^zv-lab-[0-9a-f]{32}$' -and
        !($dir.Attributes -band [IO.FileAttributes]::ReparsePoint) -and
        (Test-Path -LiteralPath (Join-Path $scratch 'synthetic-only.marker'))){
        Remove-Item -LiteralPath $dir.FullName -Recurse -Force
    }
}
