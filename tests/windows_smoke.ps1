# Tests the resources of a built release and the same headers used by the viewer.
param(
    [Parameter(Mandatory)][string]$LlvmMingw,
    [Parameter(Mandatory)][string]$WorkDir
)
$ErrorActionPreference = 'Stop'
$work = (Resolve-Path -LiteralPath $WorkDir).ProviderPath
$build = Join-Path $work 'build'
$app = Get-Item -LiteralPath (Join-Path $build 'ZenithView.exe')
$ffmpeg = (Get-Command ffmpeg.exe -CommandType Application | Select-Object -First 1).Source
$cxx = (Get-Item -LiteralPath (Join-Path $LlvmMingw 'bin\clang++.exe')).FullName
$version = $app.VersionInfo
$identity = Get-Content -LiteralPath (Join-Path $PSScriptRoot '..\src\app_id.h') -Raw -Encoding UTF8
if ($identity -cnotmatch '(?m)^#define ZENITH_DESCRIPTION "([^"]+)"\r?$') { throw 'Missing application description' }
$comments = $Matches[1] + ' GPL-3.0-or-later.'
if ($version.ProductName -cne 'Zenith View' -or $version.OriginalFilename -cne $app.Name -or
    $version.FileDescription -cne 'ZenithView' -or $version.InternalName -cne 'ZenithView' -or
    $version.Comments -cne $comments) {
    throw 'Unexpected release identity'
}
Write-Host "OK: $($version.FileDescription) $($version.ProductVersion)"
$leaf = 'smoke-' + [Guid]::NewGuid().ToString('N')
$scratch = Join-Path $work $leaf
$null = New-Item -ItemType Directory -Path $scratch
try {
    $homeDir = Join-Path $scratch 'fresh profile'
    $null = New-Item -ItemType Directory -Path $homeDir
    $exe = Join-Path $scratch 'test.exe'
    $jpg = Join-Path $scratch '01 sample.jpg'
    $mp4 = Join-Path $scratch '02 sample.mp4'
    $mobile = Join-Path $scratch '03 mobile.mp4'
    Copy-Item -LiteralPath (Join-Path $build 'libmpv-2.dll') -Destination $scratch
    Copy-Item -LiteralPath (Join-Path $build 'vulkan') -Destination $scratch -Recurse
    # Use the release manifest for layered child windows and the same per-monitor DPI handling.
    $argsCpp = @('-std=c++20', '-O1', '-DWINVER=0x0A00', '-D_WIN32_WINNT=0x0A00', '-municode',
                 '-fms-extensions', '-static', '-I', (Join-Path $work 'deps\mpv\include'),
                 (Join-Path $PSScriptRoot 'windows_smoke.cpp'), (Join-Path $build 'ZenithView.res'),
                 '-lwindowscodecs', '-lole32',
                 '-lshell32', '-lshlwapi', '-luuid', '-ladvapi32', '-ld2d1', '-ldwrite', '-ldwmapi',
                 '-lcomdlg32', '-loleaut32', '-luser32', '-lgdi32', '-lwinspool', '-lpropsys', '-lcomctl32', '-o', $exe)
    if (Test-Path -LiteralPath (Join-Path $build 'backup-resource.h')) {
        $argsCpp += @('-DZENITH_IPHONE_PACKAGE', '-I', $build, '-lbcrypt')
    }
    & $cxx @argsCpp
    if ($LASTEXITCODE) { throw 'Failed to build tests' }
    $source = @('-nostdin', '-v', 'error', '-f', 'lavfi', '-i', 'testsrc2=size=320x180:rate=12')
    & $ffmpeg @source -frames:v 1 -q:v 3 $jpg
    if ($LASTEXITCODE) { throw 'Failed to generate JPEG' }
    foreach($ext in 'png','bmp','tiff') {
        & $ffmpeg @source -frames:v 1 -pix_fmt rgb24 (Join-Path $scratch "pixel test.$ext")
        if ($LASTEXITCODE) {throw "Failed to generate $ext"}
    }
    & $ffmpeg @source -vf 'format=rgba,colorchannelmixer=aa=0.25' -frames:v 1 (Join-Path $scratch 'pixel test alpha.png')
    if ($LASTEXITCODE) {throw 'Failed to generate transparent PNG'}
    & $ffmpeg @source -pix_fmt rgb48be -frames:v 1 (Join-Path $scratch 'pixel test 16.png')
    if ($LASTEXITCODE) {throw 'Failed to generate 16-bit PNG'}
    & $ffmpeg @source -f lavfi -i 'sine=frequency=311:sample_rate=48000' -c:a aac -c:v libx264 -pix_fmt yuv420p -t 1 $mp4
    if ($LASTEXITCODE) { throw 'Failed to generate MP4' }
    & $ffmpeg -nostdin -v error -display_rotation 90 -i $mp4 -c copy -movflags use_metadata_tags -metadata 'com.apple.quicktime.model=Zenith Test Camera' $mobile
    if ($LASTEXITCODE) { throw 'Failed to generate rotated MP4' }
    $audio = Join-Path $scratch 'audio'
    $null = New-Item -ItemType Directory -Path $audio
    $sources = @($jpg,$mp4,$mobile)
    foreach ($extension in 'MP3','wav','AIFF','flac') {
        $track = Join-Path $audio ("Sonido de prueba." + $extension)
        & $ffmpeg -nostdin -v error -f lavfi -i 'anullsrc=r=44100:cl=stereo' -t 3 -metadata 'title=Prueba' -metadata 'artist=ZenithView' $track
        if ($LASTEXITCODE) { throw "Failed to generate $extension" }
        $sources += $track
    }
    $hashes = (Get-FileHash -LiteralPath $sources).Hash
    & $exe $homeDir $jpg $mp4 $mobile
    if ($LASTEXITCODE) { throw "Windows checks failed ($LASTEXITCODE)" }
    # The MP4 fixture was rotated clockwise before pressing H. Compare the
    # decoded result with an independent reference, with autorotation off.
    $mirrored = Join-Path $scratch 'mirror.mp4'
    $raw = @('-map','0:v:0','-c:v','rawvideo','-pix_fmt','+','-fps_mode','passthrough','-f','hash','-hash','sha256','pipe:1')
    $expected = & $ffmpeg -nostdin -v error -noautorotate -i $mp4 -vf 'transpose=clock,hflip' @raw
    if ($LASTEXITCODE -or $expected -notmatch '^SHA256=[0-9a-f]{64}$') { throw 'Failed to build mirror reference' }
    $actual = & $ffmpeg -nostdin -v error -noautorotate -i $mirrored @raw
    if ($LASTEXITCODE -or $actual -cne $expected) { throw 'Baked horizontal mirror pixels did not match' }
    $legacy = Join-Path $scratch 'legacy.mp4'
    $expectedLegacy = & $ffmpeg -nostdin -v error -noautorotate -i $mp4 -vf hflip @raw
    if ($LASTEXITCODE -or $expectedLegacy -notmatch '^SHA256=[0-9a-f]{64}$') { throw 'Failed to build legacy mirror reference' }
    $fixed = & $ffmpeg -nostdin -v error -noautorotate -i $legacy @raw
    if ($LASTEXITCODE -or $fixed -cne $expectedLegacy) { throw 'Legacy mirror double flipped' }
    $sound = @('-map','0:a:0','-c:a','copy','-f','hash','-hash','sha256','pipe:1')
    $before = & $ffmpeg -nostdin -v error -i $mp4 @sound
    if ($LASTEXITCODE -or $before -notmatch '^SHA256=[0-9a-f]{64}$') { throw 'Failed to read audio reference' }
    $after = & $ffmpeg -nostdin -v error -i $mirrored @sound
    if ($LASTEXITCODE -or $after -cne $before) { throw 'Audio changed after replacing mirrored video' }
    Write-Host 'OK: exact mirror across every decoded frame without rotation metadata and identical audio'
    if (Compare-Object $hashes (Get-FileHash -LiteralPath $sources).Hash) { throw 'Source media changed' }
    Write-Host 'OK: source files intact'
} finally {
    $dir = Get-Item -LiteralPath $scratch -Force -ErrorAction SilentlyContinue
    if ($dir -and $dir.FullName -eq $scratch -and $dir.Parent.FullName -eq $work -and
        $dir.Name -eq $leaf -and -not ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        Remove-Item -LiteralPath $dir.FullName -Recurse -Force
    }
}
