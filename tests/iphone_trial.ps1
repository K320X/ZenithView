param([Parameter(Mandatory)][string]$Reader,[string]$Gui,[string]$Evidence)
$ErrorActionPreference='Stop'
if((Split-Path -Leaf $Reader) -ne 'TestReader.exe'){throw 'Use the synthetic build'}
$base=(Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName.TrimEnd('\')
$scratch=Join-Path $base ('zv-trial-'+[guid]::NewGuid().ToString('N'))
$null=New-Item -Path $scratch -ItemType Directory
try {
$null=New-Item -Path (Join-Path $scratch 'trial.marker') -ItemType File
$ErrorActionPreference='Stop'
function Invoke-ReaderTrial([string]$Request,[string]$Expect,[string]$Mode='--interactive') {
    $psi=[Diagnostics.ProcessStartInfo]::new()
    $psi.FileName=$Reader
    $psi.Arguments=$Mode
    $psi.UseShellExecute=$false
    $psi.CreateNoWindow=$true
    $psi.WindowStyle='Hidden'
    $psi.WorkingDirectory=$scratch
    $psi.RedirectStandardInput=$true
    $psi.RedirectStandardOutput=$true
    $p=[Diagnostics.Process]::Start($psi)
    try{
        $data=[Text.Encoding]::ASCII.GetBytes($Request+[char]10)
        $p.StandardInput.BaseStream.Write($data,0,$data.Length)
        $p.StandardInput.Close()
        $output=$p.StandardOutput.ReadToEndAsync()
        if(!$p.WaitForExit(12000)){$p.Kill(); throw 'test timeout'}
        $result=$output.Result
        if($result -notmatch $Expect -or ($p.ExitCode -ne $(if($Expect.Contains('ERROR')){2}else{0}))){
            throw "Expected $Expect, exit $($p.ExitCode), tail $($result.Substring([Math]::Max(0,$result.Length-240)))"
        }
        return $result
    } finally { $p.Dispose() }
}
$initial=Invoke-ReaderTrial 'QUIT' 'SETUP'
if($initial -match 'ITEM|SCAN |THUMB'){throw 'media accessed before setup'}
$null=Invoke-ReaderTrial 'QUIT' 'IGNORED' '--auto'
$null=Invoke-ReaderTrial 'FAST - 0' 'ERROR setup-required'
$root=Join-Path $scratch 'TestData'
if(Test-Path -LiteralPath $root){throw 'read-only scan wrote user state'}
function ConvertTo-TrialField([string]$Value){[Convert]::ToHexString([Text.Encoding]::Unicode.GetBytes($Value))}
$name=ConvertTo-TrialField 'Perfil'
$first=Invoke-ReaderTrial "SAVE $name - - - 0 0" 'READY 0 0'
if($first -notmatch 'ITEM 156 JPEG' -or $first -notmatch 'ITEM 15 JPEG 5368709120 1'){ throw 'library metadata capped' }
$null=Invoke-ReaderTrial 'PREVIEW 1' 'SKIP 1'
$null=Invoke-ReaderTrial "VIEW 0`nCANCEL`nQUIT" '(?s)VIEWREAD 0.*VIEWEND 0 cancelled.*TEST_TOTAL 0 0'
$null=Invoke-ReaderTrial "VIEW 1`nMORE`nTAKEN`nQUIT" '(?s)VIEWREAD 0.*VIEWFILE 1 .*VIEWEND 1 ok.*TEST_TOTAL 1 '
$null=New-Item -ItemType File -Path "$scratch/slow-preview"
$null=Invoke-ReaderTrial "VIEW 4`nMORE`nCANCEL`nQUIT" '(?s)VIEWREAD 0.*VIEWREAD [1-9][0-9]*.*VIEWEND 4 cancelled.*TEST_TOTAL 1 '
Remove-Item -LiteralPath "$scratch/slow-preview"
$null=Invoke-ReaderTrial 'VIEW 0 1' 'ERROR invalid-selection'
$null=New-Item -ItemType File -Path "$scratch/wrong-kind"
$null=Invoke-ReaderTrial "VIEW 1`nMORE`nQUIT" '(?s)VIEWEND 1 format.*TEST_TOTAL 1 '
Remove-Item -LiteralPath "$scratch/wrong-kind"
function Test-ViewFault([string]$flag,[string]$status,[int]$opens,[bool]$retry=$true){
    $file=Join-Path $scratch $flag
    $null=New-Item -ItemType File -Path $file
    try{
        $answers="VIEW 0`nMORE"
        if($retry){$answers+="`n"+$(if($status -eq 'cancelled'){'CANCEL'}else{'MORE'})}
        if($status -eq 'ok'){$answers+="`nTAKEN"}
        $out=Invoke-ReaderTrial ($answers+"`nQUIT") "(?s)VIEWEND 0 $status.*TEST_TOTAL $opens "
        if(([regex]::Matches($out,'VIEWFILE ')).Count -ne [int]($status -eq 'ok') -or
           ([regex]::Matches($out,'VIEWREAD 0 retry')).Count -ne [int]$retry){throw "Unexpected preview for $flag"}
        if($flag -eq 'view-incomplete' -and !$out.Contains('0x80042007')){throw 'USB error code lost'}
    } finally {Remove-Item -LiteralPath $file}
}
Test-ViewFault 'metadata-retry' 'ok' 1
Test-ViewFault 'metadata-missing' 'metadata' 0
Test-ViewFault 'short-once' 'short' 1 $false
Test-ViewFault 'short-always' 'short' 1 $false
Test-ViewFault 'resource-size' 'size' 0 $false
Test-ViewFault 'view-busy' 'ok' 2
Test-ViewFault 'view-incomplete' 'short' 1 $false
Test-ViewFault 'view-busy' 'cancelled' 1
Test-ViewFault 'view-locked' 'locked' 1 $false
Test-ViewFault 'switch-after-open' 'device' 1 $false
Test-ViewFault 'reused-id' 'changed' 0 $false
Write-Output 'OK preview: short read, retry, cancellation, lock, switched device, partial metadata and reused ID'
# Keep the pipe open until READY. Cancel a video after USB has actually
# delivered bytes and exercise the recovery path before the next page.
function Test-GalleryRecovery([string]$Fault,[string]$Expected,[int]$Recoveries){
    $flag=Join-Path $scratch $Fault
    $null=New-Item -ItemType File -Path $flag
    $psi=[Diagnostics.ProcessStartInfo]::new($Reader,'--interactive --gallery')
    $psi.WorkingDirectory=$scratch
    $psi.UseShellExecute=$false
    $psi.CreateNoWindow=$true
    $psi.RedirectStandardInput=$true
    $psi.RedirectStandardOutput=$true
    $p=[Diagnostics.Process]::Start($psi)
    try{
        $requested=$false
        $cancelled=$false
        $recovered=0
        $rows=0
        $end=''
        for($n=0;$n -lt 1000;$n++){
            $pending=$p.StandardOutput.ReadLineAsync()
            if(!$pending.Wait(5000)){throw "Gallery timeout: $Fault"}
            $line=$pending.Result
            if($null -eq $line){break}
            if($line -match '^ITEM '){$rows++}
            elseif($line -match '^BROWSE ' -or $line -eq 'COVERS'){
                if(!$requested -and $rows -ge 2 -and $line -ne 'COVERS'){
                    $requested=$true
                    $p.StandardInput.WriteLine('VIEW 1')
                }else{$p.StandardInput.WriteLine('NEXT')}
            }elseif($line -eq 'VIEWREAD 0'){$p.StandardInput.WriteLine('MORE')}
            elseif($line -match '^VIEWREAD [1-9]'){$p.StandardInput.WriteLine('CANCEL')}
            elseif($line -match '^VIEWFILE '){throw "Video delivered despite cancellation: $Fault"}
            elseif($line -eq 'VIEWEND 1 cancelled'){$cancelled=$true}
            elseif($line -match '^TEST_RECOVERY '){$recovered++}
            elseif($line -match '^READY '){$end=$line;$p.StandardInput.WriteLine('QUIT')}
            elseif($line -match '^ERROR '){$end=$line}
        }
        if(!$p.WaitForExit(3000) -or !$cancelled -or $end -notlike $Expected -or $recovered -ne $Recoveries -or
           ($end -like 'READY *' -and ($rows -ne 157 -or $p.ExitCode -ne 0))){
            throw "Gallery after $Fault ($end, $rows rows, $recovered renewals)"
        }
    }finally{
        $p.StandardInput.Close()
        if(!$p.WaitForExit(2000)){$p.Kill()}
        $p.Dispose()
        Remove-Item -LiteralPath $flag
    }
}
$null=New-Item -ItemType File -Path "$scratch/slow-preview","$scratch/cancel-test"
foreach($fault in 'busy-once','empty-once','partial-once','reference-deleted','reference-edited'){
    Test-GalleryRecovery $fault 'READY 0 0 *' 1
}
Test-GalleryRecovery 'after-partial' 'ERROR lost-inventory' 2
Test-GalleryRecovery 'switch-after-open' 'ERROR wrong-device' 0
Test-GalleryRecovery 'after-denied' 'ERROR locked' 0
Test-GalleryRecovery 'after-unplug' 'ERROR disconnected' 0
Remove-Item -LiteralPath "$scratch/slow-preview","$scratch/cancel-test"
Write-Output 'OK gallery after video cancel: transient busy, serial, metadata, removed or changed reference, persistent outage, switch and unplug'
if(Get-ChildItem -LiteralPath $root -Filter 'vista-*.tmp'){throw 'preview temporary survived'}
if(Test-Path -LiteralPath "$root\historial.db"){throw 'preview wrote receipts'}
foreach($indices in @('1 1','12','14','157','01z')){
    $null=Invoke-ReaderTrial ('COPY - '+$indices) 'ERROR invalid-selection'
}
$null=Invoke-ReaderTrial 'COPY - 0 1 2' '(?s)OK 0 0.*OK 1 0.*OK 2 0.*DONE'
$null=Invoke-ReaderTrial 'COPY - 0 1 2' '(?s)OK 0 1.*OK 1 1.*OK 2 1.*DONE'
$copies=Join-Path $root 'Copias/iPhone-1'
if(@(Get-ChildItem -LiteralPath $copies -File).Count -ne 3){throw 'repeat changed count'}
$sample=Join-Path $copies 'IMG_3001.MOV'
$expected=[byte[]]::new(70001+19337)
[Array]::Fill[byte]($expected,38)
if(!( [Linq.Enumerable]::SequenceEqual[byte]([IO.File]::ReadAllBytes($sample),$expected))){ throw 'bytes' }
[IO.File]::WriteAllText($sample,'fixture-local-edit')
$null=Invoke-ReaderTrial 'COPY - 1' '(?s)OK 1 0.*DONE'
if([IO.File]::ReadAllText($sample) -ne 'fixture-local-edit' -or !(Test-Path -LiteralPath (Join-Path $copies 'IMG_3001 (2).MOV'))){throw 'collision'}
foreach($fault in @('changed','unplug')){
    $idx=if($fault -eq 'changed'){3}else{4}
    $f=Join-Path $scratch $fault
    $null=New-Item -Path $f -ItemType File
    $null=Invoke-ReaderTrial ('COPY - '+$idx) $(if($idx -eq 3){'ERROR integrity'}else{'ERROR disconnected'})
    Remove-Item -LiteralPath $f
    if(@(Get-ChildItem -LiteralPath $copies -File -Force).Count -ne 4){throw 'invalid partial'}
}
$null=Invoke-ReaderTrial 'COPY - 5' '(?s)OK 5 0.*DONE'
if(@(Get-ChildItem -LiteralPath $copies -File).Count -ne 5 -or (Test-Path -LiteralPath (Join-Path $copies 'IMG_3003.JPG'))){throw 'old job ran'}
$null=Invoke-ReaderTrial 'COPY - 3 4' '(?s)OK 3 0.*OK 4 0.*DONE'
if(@(Get-ChildItem -LiteralPath $copies -File).Count -ne 7){throw 'retry failed'}
function Set-TrialFlag([string]$Flag,[bool]$Enabled){
    if($Flag -notin @('large-set','forbid-media','no-date','fresh-date','new-version','legacy-fixture','another-phone','different-usb','model-known','folders','single-folder')){throw 'invalid test flag'}
    $file=Join-Path $scratch $Flag
    if($Enabled){$null=New-Item -Path $file -ItemType File}
    else{Remove-Item -LiteralPath $file}
}
Set-TrialFlag 'legacy-fixture' $true
$old=Invoke-ReaderTrial 'QUIT' 'SETUP' '--setup'
if($old -match 'ITEM|SCAN ' -or $old -notmatch 'CONFIG 1 '){throw 'legacy setup'}
Set-TrialFlag 'legacy-fixture' $false
Set-TrialFlag 'folders' $true
$migration=Invoke-ReaderTrial "SAVE $name - - - 0 0" 'READY' '--setup'
if($migration -notmatch 'ITEM 0 JPEG [0-9]+ 1 [0-9a-f]+ 1 ' -or
   ([regex]::Matches($migration,'EVENT ')).Count -ne 7){throw 'older history lost'}
foreach($trigger in @('--setup','--arrival')){
    $restored=Invoke-ReaderTrial 'QUIT' '(?s)PHONE .*CONFIG 1 .*SCAN .*READY 0 0.*TEST_TOTAL 0 0' $trigger
    if($restored -match 'IGNORED|AUTOSTART|SETUP|WRITE'){throw "Unexpected action for known phone $trigger"}
}
Set-TrialFlag 'another-phone' $true
$null=Invoke-ReaderTrial 'QUIT' 'ERROR wrong-device'
Set-TrialFlag 'different-usb' $true
$second=Invoke-ReaderTrial 'QUIT' 'SETUP' '--arrival'
if($second -notmatch 'CONFIG 0 ' -or $second -match 'EVENT '){throw 'wrong profile'}
$null=Invoke-ReaderTrial "SAVE $name - - $(ConvertTo-TrialField $copies) 0 0" 'REJECTED destination'
$null=Invoke-ReaderTrial "SAVE $name - - - 0 0" 'CONFIG 2 '
Set-TrialFlag 'different-usb' $false
Set-TrialFlag 'another-phone' $false
Write-Output 'OK migration, saved receipts, two phones with same alias, foreign destination denied'
$four='0 2 3 4'
$bytes=(0,2,3,4 | ForEach-Object {70001+19337*$_} | Measure-Object -Sum).Sum
$baseline=@(Get-ChildItem -LiteralPath $copies -File | Sort-Object Name | ForEach-Object {$_.LastWriteTimeUtc.Ticks})
$strict=Invoke-ReaderTrial ('COPY - '+$four) "TEST_TOTAL 4 $bytes"
Set-TrialFlag 'forbid-media' $true
$quick=Invoke-ReaderTrial ('FAST - '+$four) 'TEST_TOTAL 0 0'
if($strict -match 'WRITE' -or $quick -match 'READ |COMPARE |WRITE' -or
   ([regex]::Matches($quick,'OK [0-9]+ 2')).Count -ne 4 -or
   ([regex]::Matches($strict,'OK [0-9]+ 1')).Count -ne 4){throw 'misleading duplicate operation'}
$after=@(Get-ChildItem -LiteralPath $copies -File | Sort-Object Name | ForEach-Object {$_.LastWriteTimeUtc.Ticks})
if(Compare-Object $baseline $after){throw 'duplicate was rewritten'}
Write-Output "OK four duplicates: full $bytes bytes, fast 0 bytes, unchanged destination"
Set-TrialFlag 'forbid-media' $false
# An older receipt without a source stamp must be compared once.
Set-TrialFlag 'no-date' $true
$null=Invoke-ReaderTrial 'FAST - 6' '(?s)OK 6 0.*TEST_TOTAL 2 '
$null=Invoke-ReaderTrial 'FAST - 6' '(?s)COMPARE 6.*OK 6 1.*TEST_TOTAL 1 '
Set-TrialFlag 'no-date' $false
$null=Invoke-ReaderTrial 'FAST - 6' '(?s)ITEM 6 JPEG \d+ 1 [0-9a-f]+ 2.*COMPARE 6.*OK 6 1.*TEST_TOTAL 1 '
$null=Invoke-ReaderTrial 'FAST - 6 7' '(?s)OK 6 2.*OK 7 0.*TEST_TOTAL 2 '
# The local bytes must still be checked even if the size is unchanged.
$local=Join-Path $copies 'IMG_3006.JPG'
$localBytes=[IO.File]::ReadAllBytes($local)
$localBytes[1]=0
[IO.File]::WriteAllBytes($local,$localBytes)
$null=Invoke-ReaderTrial 'FAST - 6' '(?s)LOCAL 6.*COMPARE 6.*WRITE.*OK 6 0.*TEST_TOTAL 2 '
if([IO.File]::ReadAllBytes($local)[1] -ne 0){throw 'local edit overwritten'}
Set-TrialFlag 'fresh-date' $true
Set-TrialFlag 'new-version' $true
$null=Invoke-ReaderTrial 'FAST - 7' '(?s)COMPARE 7.*WRITE.*OK 7 0.*TEST_TOTAL 2 '
$null=Invoke-ReaderTrial 'FAST - 7' '(?s)COMPARE 7.*OK 7 1.*TEST_TOTAL 1 '
Set-TrialFlag 'fresh-date' $false
# Force the full USB check for bytes changed without updating the metadata.
$null=Invoke-ReaderTrial 'COPY - 2' '(?s)COMPARE 2.*WRITE.*OK 2 0.*TEST_TOTAL 2 '
Set-TrialFlag 'new-version' $false
$gone=Join-Path $copies 'IMG_3000.JPG'
Remove-Item -LiteralPath $gone
$null=Invoke-ReaderTrial 'NEW - 0' '(?s)OK 0 3.*DONE'
if(Test-Path -LiteralPath $gone){throw 'incremental recovered a deletion'}
Set-TrialFlag 'new-version' $true
$null=Invoke-ReaderTrial 'RESTORE - 0' 'ERROR changed'
if(Test-Path -LiteralPath $gone){throw 'restored wrong version'}
Set-TrialFlag 'new-version' $false
$null=Invoke-ReaderTrial 'RESTORE - 0' '(?s)ITEM 0 JPEG \d+ 1 [0-9a-f]+ 4.*WRITE.*OK 0 0.*TEST_TOTAL 2 '
Write-Output 'OK no date, old history, mixed selection, local edit, missing file, changed phone bytes and full check'
Set-TrialFlag 'large-set' $true
$null=Invoke-ReaderTrial 'FAST - 20 21 22 23' 'TEST_TOTAL 8 201326592'
$times=@{FAST=@();COPY=@()}
foreach($mode in @('COPY','FAST','FAST','COPY','COPY','FAST','FAST','COPY','COPY','FAST')){
    $clock=[Diagnostics.Stopwatch]::StartNew()
    $response=Invoke-ReaderTrial "$mode - 20 21 22 23" $(if($mode -eq 'FAST'){'TEST_TOTAL 0 0'}else{'TEST_TOTAL 4 100663296'})
    $times[$mode]+=$clock.ElapsedMilliseconds
    if($response -match 'WRITE' -or ([regex]::Matches($response,'OK [0-9]+ [12]')).Count -ne 4){
        throw 'repeated files were not checked'
    }
}
Write-Output "OK four duplicates, 96 MiB generated, median 5 runs without artificial delay: full $(($times.COPY | Sort-Object)[2]) ms, fast $(($times.FAST | Sort-Object)[2]) ms"
$null=Invoke-ReaderTrial 'COPY - 20 21 22 23 24 25' 'TEST_TOTAL 8 201326592'
Set-TrialFlag 'large-set' $false
$null=Invoke-ReaderTrial 'FAST - 100 101' '(?s)ITEM 100 GIF .*ITEM 101 WebP .*OK 100 0.*OK 101 0.*DONE'
$null=Invoke-ReaderTrial 'FAST - 100 101' 'TEST_TOTAL 0 0'
$null=Invoke-ReaderTrial 'FAST - 32 90' '(?s)OK 32 0.*OK 90 0.*DONE'
if(@(Get-ChildItem -LiteralPath $copies -Filter 'collision*').Count -ne 2){throw 'DCIM collision'}
Set-TrialFlag 'single-folder' $true
$null=Invoke-ReaderTrial 'FAST - 32' 'TEST_TOTAL 0 0'
Set-TrialFlag 'single-folder' $false
Rename-Item -LiteralPath $copies -NewName 'Original'
$null=New-Item -Path $copies -ItemType Directory
$null=Invoke-ReaderTrial 'COPY - 6' 'ERROR wrong-destination'
if(@(Get-ChildItem -LiteralPath $copies -Force).Count){throw 'foreign destination'}
$null=Invoke-ReaderTrial 'QUIT' 'IGNORED' '--auto'
$custom=Join-Path $scratch 'Fotos año prueba'
$null=New-Item -Path $custom -ItemType Directory
$customKey=ConvertTo-TrialField $custom
$model=ConvertTo-TrialField 'iPhone 15 Pro'
$color=ConvertTo-TrialField 'Titanio azul'
$null=Invoke-ReaderTrial "SAVE $name $model $color $customKey 4 1" 'CONFIG 1 [0-9a-f]+ [0-9a-f]+ [0-9a-f]+ [0-9a-f]+ 4 1 1'
$opened=Invoke-ReaderTrial 'QUIT' '(?s)CONFIG 1 .*READY 0 0.*TEST_TOTAL 0 0' '--setup'
if($opened -match 'AUTOSTART|WRITE'){throw 'Startup must not simulate a USB arrival'}
$null=Invoke-ReaderTrial 'NEW - 0 1' '(?s)OK 0 0.*OK 1 0.*DONE' '--auto'
$null=Invoke-ReaderTrial 'FAST - 0' 'ERROR invalid-selection' '--auto'
$null=Invoke-ReaderTrial 'NEW - 0 1' 'TEST_TOTAL 0 0' '--auto'
$null=Invoke-ReaderTrial 'NEW - 0 1' '(?s)AUTOSTART.*TEST_TOTAL 0 0' '--arrival'
$null=Invoke-ReaderTrial 'NEW - 0 1' '(?s)AUTOSTART.*TEST_TOTAL 0 0' '--watch'
if(@(Get-ChildItem -LiteralPath $custom -File -Recurse).Count -ne 2 -or
   !(Test-Path -LiteralPath (Join-Path $custom '2025/12/Fotos/IMG_3000.JPG'))){throw 'structure'}
$null=Invoke-ReaderTrial "SAVE $name - - $customKey 4 0" 'READY'
$null=Invoke-ReaderTrial 'QUIT' 'IGNORED' '--auto'
$null=Invoke-ReaderTrial 'QUIT' 'IGNORED' '--watch'
Write-Output 'OK reader: first profile, 157 items, 5 GiB metadata, 144 MiB batch, collisions, fault, retry, replacement, custom target, automatic opt-in/out'
if($Gui){
    if((Split-Path -Leaf $Gui) -ne 'TestGui.exe' -or !(Test-Path -LiteralPath $Evidence -PathType Container)){
        throw 'Use the synthetic GUI and an existing evidence folder'
    }
    $synthetic=Join-Path $scratch ('zv-trial-'+[guid]::NewGuid().ToString('N'))
    $null=New-Item -Path $synthetic -ItemType Directory
    $null=New-Item -Path (Join-Path $synthetic 'trial.marker') -ItemType File
    # No user media and no audio. The live application does not require FFmpeg.
    $ffmpeg=(Get-Command ffmpeg.exe -CommandType Application | Select-Object -First 1).Source
    & $ffmpeg -nostdin -loglevel error -f lavfi -i 'testsrc2=size=480x270:rate=24:duration=4' -f lavfi -i 'anullsrc=r=48000:cl=stereo' -t 4 -c:a aac -c:v libx264 -movflags +faststart -pix_fmt yuv420p (Join-Path $synthetic 'sample.mov')
    if($LASTEXITCODE){throw 'synthetic MOV'}
    & $ffmpeg -nostdin -loglevel error -f lavfi -i 'testsrc2=size=480x270:rate=24:duration=2' -an -c:v libx265 -threads 2 -x265-params 'pools=2:frame-threads=2:log-level=error' -tag:v hvc1 -pix_fmt yuv420p (Join-Path $synthetic 'wide.mov')
    if($LASTEXITCODE){throw 'synthetic HEVC'}
    & $ffmpeg -nostdin -loglevel error -display_rotation 90 -i (Join-Path $synthetic 'wide.mov') -c copy (Join-Path $synthetic 'portrait.mov')
    if($LASTEXITCODE){throw 'synthetic portrait metadata'}
    foreach($s in 'hlg','pq','sdr'){
    $g=@{hlg='arib-std-b67';pq='smpte2084';sdr='bt709'}[$s]
    $prim=if($s -eq 'sdr'){'bt709'}else{'bt2020'}
    $mat=if($s -eq 'sdr'){'bt709'}else{'bt2020nc'}
    & $ffmpeg -nostdin -loglevel error -f lavfi -i "nullsrc=s=640x360:r=10:d=2,format=yuv420p10le,geq=lum='64+876*X/(W-1)':cb='512':cr='512'" -an -c:v libx265 -threads 2 -x265-params 'lossless=1:pools=2:frame-threads=2:log-level=error' -tag:v hvc1 -color_range tv -colorspace $mat -color_trc $g -color_primaries $prim -y "$synthetic/test-$s.mov";if($LASTEXITCODE){throw 'synthetic 10-bit MOV'}
}
    & $ffmpeg -nostdin -loglevel error -f lavfi -i 'testsrc2=size=1920x1080:rate=1' -frames:v 1 -q:v 2 (Join-Path $synthetic 'sample.jpg')
    if($LASTEXITCODE){throw 'synthetic JPEG'}
    $psi=[Diagnostics.ProcessStartInfo]::new()
    $psi.FileName=$Gui
    $psi.ArgumentList.Add($Evidence)
    $psi.UseShellExecute=$false
    $psi.WorkingDirectory=$synthetic
    $psi.CreateNoWindow=$true
    $psi.WindowStyle='Hidden'
    $psi.RedirectStandardOutput=$true
    $psi.RedirectStandardError=$true
    $p=[Diagnostics.Process]::Start($psi)
    try {
        $out=$p.StandardOutput.ReadToEndAsync()
        $err=$p.StandardError.ReadToEndAsync()
        # Two slow inventories exercise delayed USB I/O and the 2.5 s backoff.
        # Each state transition still has its own 9 s deadline.
        if(!$p.WaitForExit(65000)){$p.Kill();throw 'GUI timeout'}
        $out.Result
        if($p.ExitCode){throw "UI failed $($p.ExitCode) $($err.Result)"}
    } finally { $p.Dispose() }
}

} finally {
    $d=Get-Item -LiteralPath $scratch -ErrorAction SilentlyContinue
    if($d -and $d.FullName -eq $scratch -and $d.Parent.FullName -eq $base -and
       $d.Name -match '^zv-trial-[0-9a-f]{32}$' -and !($d.Attributes -band [IO.FileAttributes]::ReparsePoint) -and
       (Test-Path -LiteralPath (Join-Path $scratch 'trial.marker'))){
        Remove-Item -LiteralPath $d.FullName -Recurse -Force
    }
}
