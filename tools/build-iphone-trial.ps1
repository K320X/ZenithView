#requires -Version 7.4
# Test the simulated device before packaging the independent Backup application.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$LlvmMingw,
    [Parameter(Mandatory)][string]$OutDirectory,
    [string]$Evidence
)
$ErrorActionPreference='Stop'
$root=(Get-Item -LiteralPath (Join-Path $PSScriptRoot '..')).FullName
$output=[IO.Path]::GetFullPath($OutDirectory)
if(Test-Path -LiteralPath $output){throw 'Choose a new output directory'}
$kits=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Windows Kits\10'
$sdk=Get-ChildItem -LiteralPath (Join-Path $kits 'Include') -Directory | Where-Object {
    (Test-Path -LiteralPath (Join-Path $_.FullName 'um\winsqlite\winsqlite3.h')) -and
    (Test-Path -LiteralPath (Join-Path $kits ('Lib\'+$_.Name+'\um\x64\PortableDeviceGuids.lib'))) -and
    (Test-Path -LiteralPath (Join-Path $kits ('Lib\'+$_.Name+'\um\x64\winsqlite3.lib')))
} | Sort-Object Name -Descending | Select-Object -First 1
if(!$sdk){throw 'Windows SDK with WPD and WinSQLite required'}
$inc=Join-Path $sdk.FullName 'um\winsqlite'
$lib=Join-Path $kits ('Lib\'+$sdk.Name+'\um\x64')
$net=Join-Path $env:windir 'Microsoft.NET\Framework64\v4.0.30319'
$wpf=Join-Path $net 'WPF'
$csc=Join-Path $net 'csc.exe'
$compiler=Join-Path $LlvmMingw 'bin\clang++.exe'
$leaf='zv-build-'+[guid]::NewGuid().ToString('N')
$base=(Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName.TrimEnd('\')
$temp=Join-Path $base $leaf
$null=New-Item -Path $temp -ItemType Directory
Push-Location -LiteralPath $root
try {
    $ui='tools\iphone_trial'
    $audio='tools\iphone_music'
    $sources=@("$audio\Bridge.cs","$audio\Music.cs","$audio\MusicPage.cs","$ui\Trial.cs","$ui\Workspace.cs","$ui\ReaderPackage.cs",
       "$ui\MeasuredProgress.cs","$ui\WindowsStartup.cs","$ui\PhoneRemoval.cs",
       "$ui\Folders.cs","$ui\Gallery.cs","$ui\ContentTypes.cs","$ui\Preview.cs","$ui\PreviewVolume.cs","$ui\PhoneVideo.cs","$ui\Models.cs")
    $cpp=@('-std=c++20','-DWINVER=0x0A00','-D_WIN32_WINNT=0x0A00','-static','-O2',
           '-Wall','-Wextra','-Werror','-I',$inc,"$ui\reader.cpp",'-lole32','-luuid','-lshell32',
           '-lshlwapi','-lsetupapi','-lbcrypt',"$lib\PortableDeviceGuids.lib","$lib\winsqlite3.lib")
    $cs=@('/nologo','/warnaserror+','/codepage:65001','/platform:x64','/optimize+',
          '/win32icon:res\zenith.ico',"/resource:$ui\View.xaml,View.xaml",
          '/resource:res\zenith.ico,zenith.ico',"/r:$wpf\PresentationFramework.dll",
          "/r:$wpf\PresentationCore.dll","/r:$wpf\WindowsBase.dll","/r:$net\System.Xaml.dll",
          "/resource:$audio\View.xaml,Music.xaml","/r:$net\System.Web.Extensions.dll","/r:$net\Microsoft.CSharp.dll")
    $workers=@("/resource:$audio\Usb.cjs,Usb.cjs","/resource:$audio\Files.cjs,Files.cjs","/resource:$audio\Worker.cjs,Worker.cjs")
    & $compiler @cpp -DZV_TRIAL_TEST -o "$temp\TestReader.exe"
    if($LASTEXITCODE){throw 'Synthetic reader build failed'}
    & $csc @cs /target:exe /define:ZV_TRIAL_TEST "/resource:$temp\TestReader.exe,ZenithView.Lector.exe" "/out:$temp\TestGui.exe" @sources "$audio\TestMusic.cs" "$ui\TestWindow.cs"
    if($LASTEXITCODE){throw 'Test window build failed'}
    if(!$Evidence){$Evidence=$temp}
    & .\tests\iphone_trial.ps1 -Reader "$temp\TestReader.exe" -Gui "$temp\TestGui.exe" -Evidence $Evidence
    & $compiler @cpp -s -o "$temp\ZenithView.Lector.exe"
    if($LASTEXITCODE){throw 'Trial reader build failed'}
    if((Get-Content 'src/version.h' -Raw) -notmatch '(?m)^#define ZENITH_VERSION\s+"(\d+\.\d+\.\d+)"'){throw 'Missing Windows version'}
    $v=$Matches[1]
    @"
using System.Reflection;
[assembly: AssemblyCompany("K320X")]
[assembly: AssemblyProduct("ZenithView Backup")]
[assembly: AssemblyVersion("$v.0")]
[assembly: AssemblyFileVersion("$v.0")]
[assembly: AssemblyInformationalVersion("$v")]
"@ | Set-Content -LiteralPath "$temp\Version.cs" -Encoding utf8
    & $csc @cs @workers /target:winexe "/resource:$temp\ZenithView.Lector.exe,ZenithView.Lector.exe" "/out:$temp\ZenithViewBackup.exe" @sources "$temp\Version.cs"
    if($LASTEXITCODE){throw 'Trial window build failed'}
    $null=New-Item -Path $output -ItemType Directory
    [IO.File]::Copy("$temp\ZenithViewBackup.exe",(Join-Path $output 'ZenithViewBackup.exe'),$false)
    Write-Output (Join-Path $output 'ZenithViewBackup.exe')
} finally {
    Pop-Location
    $d=Get-Item -LiteralPath $temp -ErrorAction SilentlyContinue
    if($d -and $d.FullName -eq $temp -and $d.Parent.FullName -eq $base -and $d.Name -eq $leaf -and
       $leaf -match '^zv-build-[0-9a-f]{32}$' -and !($d.Attributes -band [IO.FileAttributes]::ReparsePoint)){
        Remove-Item -LiteralPath $d.FullName -Recurse -Force
    }
}
