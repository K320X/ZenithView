# Create and sign the two Windows packages locally. This command never pushes.
param(
    [Parameter(Mandatory)][string]$Build,
    [Parameter(Mandatory)][string]$Output
)
$ErrorActionPreference='Stop'
$root=(Get-Item -LiteralPath $Build).FullName
$app=Get-Item -LiteralPath (Join-Path $root 'ZenithView.exe')
$version=$app.VersionInfo.ProductVersion
if ($app.VersionInfo.ProductName -cne 'Zenith View' -or $version -notmatch '^\d+\.\d+\.\d+$') {throw 'Expected a versioned Zenith View build'}
if (-not ('ZenithReleaseResource' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class ZenithReleaseResource {
    [DllImport("kernel32",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern IntPtr LoadLibraryExW(string path,IntPtr reserved,uint flags);
    [DllImport("kernel32",ExactSpelling=true)]
    static extern IntPtr FindResourceW(IntPtr image,IntPtr name,IntPtr type);
    [DllImport("kernel32")] static extern IntPtr LoadResource(IntPtr image,IntPtr resource);
    [DllImport("kernel32")] static extern IntPtr LockResource(IntPtr data);
    [DllImport("kernel32")] static extern uint SizeofResource(IntPtr image,IntPtr resource);
    [DllImport("kernel32")] static extern bool FreeLibrary(IntPtr image);
    public static byte[] Read(string path,int id) {
        var image=LoadLibraryExW(path,IntPtr.Zero,0x22); // data file and image resource only
        if(image==IntPtr.Zero) throw new InvalidOperationException("Cannot inspect the viewer");
        try {
            var entry=FindResourceW(image,(IntPtr)id,(IntPtr)10);
            if(entry==IntPtr.Zero) throw new InvalidOperationException("Missing release resource "+id);
            uint size=SizeofResource(image,entry);
            var data=LockResource(LoadResource(image,entry));
            if(size==0 || size>16*1024*1024 || data==IntPtr.Zero) throw new InvalidOperationException("Bad release resource");
            var bytes=new byte[size];
            Marshal.Copy(data,bytes,0,(int)size);
            return bytes;
        } finally { FreeLibrary(image); }
    }
}
'@
}
$backup=Get-Item -LiteralPath (Join-Path $root 'ZenithViewBackup.exe')
$sha=[Security.Cryptography.SHA256]::Create()
try {
    $payload=[ZenithReleaseResource]::Read($app.FullName,201)
    $digest=[BitConverter]::ToString($sha.ComputeHash($payload)).Replace('-','')
    if ($backup.VersionInfo.ProductVersion -cne $version -or
        $backup.VersionInfo.ProductName -cne 'ZenithView Backup' -or
        $digest -cne (Get-FileHash -LiteralPath $backup.FullName -Algorithm SHA256).Hash) {
        throw 'Embedded Backup does not match the tested standalone build'
    }
} finally { $sha.Dispose() }
$keyName='ZenithView.release.1'
if (![Security.Cryptography.CngKey]::Exists($keyName)) {throw 'No signing key available in this Windows profile'}
$key=[Security.Cryptography.CngKey]::Open($keyName)
$signer=[Security.Cryptography.RSACng]::new($key)
try {
    $public=[Convert]::ToBase64String($key.Export([Security.Cryptography.CngKeyBlobFormat]::GenericPublicBlob))
    $code=[IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\src\ZenithUpdate.cs'))
    if (!$code.Contains('"'+$public+'"')) {throw 'Signing identity does not match the verifier'}
    $outputDir=[IO.Path]::GetFullPath($Output)
    if (Test-Path -LiteralPath $outputDir) {throw 'Choose a new, empty output directory'}
    $null=New-Item -Path $outputDir -ItemType Directory
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $program=@('ZenithView.exe','LICENSE.txt','THIRD_PARTY_NOTICES.md','LEEME.txt')
    $runtime=@('libmpv-2.dll','vulkan/vulkan-1.dll','vulkan/VulkanRT-License.txt')
    $lines=@('ZenithView/windows-x64/1',$version)
    foreach($part in 'app','runtime'){
        $zip=Join-Path $outputDir ($part+'.zip')
        $archive=[IO.Compression.ZipFile]::Open($zip,[IO.Compression.ZipArchiveMode]::Create)
        try {
            $files=if($part -eq 'app'){$program}else{$runtime}
            foreach ($rel in $files) {
                $entry=$archive.CreateEntry($rel,[IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime=[DateTimeOffset]::new(2000,1,1,0,0,0,[TimeSpan]::Zero)
                $from=[IO.File]::OpenRead((Join-Path $root $rel))
                try {
                    $to=$entry.Open()
                    try { $from.CopyTo($to) } finally { $to.Dispose() }
                } finally { $from.Dispose() }
            }
        }finally{$archive.Dispose()}
        if ((Get-Item -LiteralPath $zip).Length -gt $(if($part -eq 'app'){32MB}else{96MB})) {throw "Package too large $part"}
        $lines+=(Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash
    }
    foreach($rel in ($program+$runtime)) { $lines+=(Get-FileHash -LiteralPath (Join-Path $root $rel) -Algorithm SHA256).Hash }
    $lf=[char]10
    $body=($lines -join $lf)+$lf
    $signature=$signer.SignData([Text.Encoding]::ASCII.GetBytes($body),[Security.Cryptography.HashAlgorithmName]::SHA256,[Security.Cryptography.RSASignaturePadding]::Pkcs1)
    if (!$signer.VerifyData([Text.Encoding]::ASCII.GetBytes($body),$signature,[Security.Cryptography.HashAlgorithmName]::SHA256,[Security.Cryptography.RSASignaturePadding]::Pkcs1)) {throw 'Failed signing check'}
    [IO.File]::WriteAllText((Join-Path $outputDir 'stable.txt'),$body+[Convert]::ToBase64String($signature)+$lf,[Text.Encoding]::ASCII)
    [IO.File]::WriteAllText((Join-Path $outputDir '.gitattributes'),"stable.txt -text"+$lf+"*.zip binary"+$lf,[Text.Encoding]::ASCII)
    Write-Output "Signed ZenithView $version"
} finally { $signer.Dispose(); $key.Dispose() }
