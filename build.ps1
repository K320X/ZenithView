# -Prueba uses separate Windows IDs. -WorkDir keeps binaries and dependencies outside the checkout.
param(
    [switch]$Prueba,
    [string]$LlvmMingw,
    [string]$WorkDir,
    [string]$IPhoneDir
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$buildDir = Join-Path $root "build"
$deps = Join-Path $root "third_party"
if ($WorkDir) {
    $work = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($WorkDir)
    $buildDir = Join-Path $work "build"
    $deps = Join-Path $work "deps"
}
$name = "ZenithView"
$define = @()
if ($Prueba) {
    $buildDir = Join-Path $buildDir "prueba"
    $name = "ZenithViewPrueba"
    $define = @("-DZENITH_TEST_BUILD")
}
New-Item -ItemType Directory -Path $buildDir -Force | Out-Null
if ($IPhoneDir) {
    $from=Join-Path $IPhoneDir 'ZenithViewBackup.exe'
    $to=Join-Path $buildDir 'ZenithViewBackup.exe'
    $version=(Get-Item -LiteralPath $from).VersionInfo
    if ((Get-Content "$root\src\version.h" -Raw) -notmatch '(?m)^#define ZENITH_VERSION\s+"(\d+\.\d+\.\d+)"' -or
        $version.ProductName -cne 'ZenithView Backup' -or $version.ProductVersion -ne $Matches[1]) {
        throw 'Compila primero Backup para la misma versión de ZenithView.'
    }
    $hash=(Get-FileHash -LiteralPath $from).Hash
    Copy-Item -LiteralPath $from -Destination $to -Force
    if ((Get-FileHash -LiteralPath $to).Hash -ne $hash) { throw 'Copia incompleta de Backup' }
    $hdr='#define ZENITH_BACKUP_FILE "'+$to.Replace('\','\\')+'"'
    $hdr+=[Environment]::NewLine+'#define ZENITH_BACKUP_DIGEST L"'+$hash+'"'
    [IO.File]::WriteAllText((Join-Path $buildDir 'backup-resource.h'),$hdr+[Environment]::NewLine,[Text.UTF8Encoding]::new($false))
    $define += '-DZENITH_IPHONE_PACKAGE'
}
$binary = Join-Path $buildDir "$name.exe"
$res = Join-Path $buildDir "$name.res"

# 1. The Windows icon is tracked, so a normal build needs no icon-generation tools.
if (!(Test-Path -LiteralPath (Join-Path $root 'res\zenith.ico'))) {
    throw "Falta res\zenith.ico. Recupera el recurso de Git o ejecuta node res\make_zenith_icon.cjs."
}

# 2. Locate the compiler and resource tools.
function Find-VcVars {
    $vcvars = $null
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
        if ($vsPath) {
            $candidate = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
            if (Test-Path $candidate) { $vcvars = $candidate }
        }
    }
    if (-not $vcvars) {
        $known = @(
            "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
            "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
            "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat",
            "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
        )
        $vcvars = $known | Where-Object { Test-Path $_ } | Select-Object -First 1
    }
    return $vcvars
}
if ($LlvmMingw) {
    $bin = Join-Path (Resolve-Path -LiteralPath $LlvmMingw).ProviderPath 'bin'
    $cxx = (Get-Item -LiteralPath (Join-Path $bin 'clang++.exe')).FullName
    $kit = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots').KitsRoot10
    $rc = Get-Item -Path (Join-Path $kit 'bin\*\x64\rc.exe') |
        Sort-Object -Descending -Property { [version]$_.Directory.Parent.Name } |
        Select-Object -First 1 -ExpandProperty FullName
    if (!$rc) { throw 'Falta rc.exe del SDK de Windows.' }
} else {
    $vcvars = Find-VcVars
    if (!$vcvars) { throw 'Se requiere Visual C++ 2022 o la ruta a LLVM-MinGW con -LlvmMingw.' }
}

# 3. Dependencies: video engine (libmpv, loaded only when a video is opened) and the fallback Vulkan loader
$mpvDir = Join-Path $deps "mpv"
$vkDir = Join-Path $deps "vulkan"
& (Join-Path $root "third_party\get_deps.ps1") -Destination $deps
$include = Join-Path $mpvDir "include"

# Optional checks run outside the viewer. Embed the helper so an older
# installation automatically gets the new checker together with its viewer.
$compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$updater = Join-Path $buildDir 'ZenithView.Update.exe'
& $compiler /nologo /target:winexe /platform:x64 /optimize+ /codepage:65001 /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll "/out:$updater" (Join-Path $root 'src\ZenithUpdate.cs')
if ($LASTEXITCODE) { throw 'No se pudo compilar el actualizador' }
$updateHeader = '#define ZENITH_UPDATER_FILE "' + $updater.Replace('\','\\') + '"'
[IO.File]::WriteAllText((Join-Path $buildDir 'update-resource.h'), $updateHeader+[Environment]::NewLine, [Text.UTF8Encoding]::new($false))

# 4. Both toolchains embed the icon, version and manifest. Only the video DLL is loaded on demand.
Push-Location -LiteralPath $root
try {
    if ($LlvmMingw) {
        & $rc /nologo /c65001 /i src /i res /i $buildDir @define /fo $res 'res\zenith.rc'
        if ($LASTEXITCODE) { throw "Error de recursos ($LASTEXITCODE)" }
        $libs = @('-ld2d1', '-ldwrite', '-lwindowscodecs', '-ldwmapi', '-lshlwapi', '-lshell32',
                  '-lcomdlg32', '-lole32', '-loleaut32', '-luser32', '-lgdi32', '-lwinspool', '-ladvapi32',
                  '-lpropsys', '-luuid', '-lcomctl32')
        if ($IPhoneDir) { $libs += '-lbcrypt' }
        & $cxx -std=c++20 -O2 -DNDEBUG -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -fms-extensions -municode -mwindows -static -s @define -I $include -I $buildDir 'src\main.cpp' $res @libs -o $binary
    } else {
        $obj = Join-Path $buildDir "$name.obj"
        $cmd = "`"$vcvars`" && rc.exe /nologo /c65001 /i src /i res /i `"$buildDir`" $define /fo `"$res`" res\zenith.rc && cl.exe /nologo /utf-8 /std:c++20 /O2 /GL /EHsc /MT /W3 /DNDEBUG $define /I`"$include`" /I`"$buildDir`" /Fo`"$obj`" /Fe`"$binary`" src\main.cpp `"$res`" /link /LTCG /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF /MANIFEST:NO"
        & cmd.exe /d /c $cmd
    }
    if ($LASTEXITCODE) { throw "Error de compilacion ($LASTEXITCODE)" }
} finally {
    Pop-Location
}

# 5. Ship the dependencies next to the exe (only copied when they changed: libmpv is big)
function Copy-IfChanged($src, $dst) {
    $s = Get-Item $src
    $same = (Test-Path $dst) -and ((Get-Item $dst).Length -eq $s.Length) -and ((Get-Item $dst).LastWriteTimeUtc -eq $s.LastWriteTimeUtc)
    if (-not $same) {
        New-Item -ItemType Directory -Path (Split-Path -Parent $dst) -Force | Out-Null
        Copy-Item -Path $s.FullName -Destination $dst -Force
    }
}
Copy-IfChanged (Join-Path $mpvDir "libmpv-2.dll") (Join-Path $buildDir "libmpv-2.dll")
Copy-IfChanged (Join-Path $vkDir "vulkan-1.dll") (Join-Path $buildDir "vulkan\vulkan-1.dll")
Copy-IfChanged (Join-Path $vkDir "VulkanRT-License.txt") (Join-Path $buildDir "vulkan\VulkanRT-License.txt")

Copy-Item -LiteralPath (Join-Path $root "LICENSE") -Destination (Join-Path $buildDir "LICENSE.txt") -Force
Copy-Item -LiteralPath (Join-Path $root "THIRD_PARTY_NOTICES.md") -Destination $buildDir -Force
Copy-Item -LiteralPath (Join-Path $root "res\LEEME.txt") -Destination $buildDir -Force

$exe = Get-Item -LiteralPath $binary
Write-Host ("Compilado con exito: {0} ({1:N1} KB)" -f $exe.FullName, ($exe.Length / 1KB))
