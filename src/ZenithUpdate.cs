// Optional, embedded update helper. The viewer can exit without waiting for
// the network. The only two inputs from the network are a signed manifest
// and two fixed-name packages. Neither can supply a command or a local path.
using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Collections.Generic;
using System.Net;
using System.Diagnostics;
using System.Text;
using System.Text.RegularExpressions;
using System.Security.Cryptography;
using System.Threading;
using System.IO.Pipes;
using System.Runtime.InteropServices;
using Microsoft.Win32;

// csc.exe is invoked directly, without a project file. Tell the runtime
// which framework to target so HTTPS follows Windows' TLS defaults.
[assembly: System.Runtime.Versioning.TargetFramework(".NETFramework,Version=v4.8")]

internal static class ZenithUpdate {
    const string Repo = "K320X/ZenithView";
    const string Channel = "windows-updates";
    const string PublicKey = "UlNBMQAMAAADAAAAgAEAAAAAAAAAAAAAAQAB6aanY9cT9qyWwWZUvhtEmeNwBS1BQN6ZiF2ylni2gbSXPMk09ImHRy6pWpnj3zWTd2JH4q5OGz9YRV7xDW5VBJA3F42Pxt8xpuVcuIlEt8JaV02DBi7hZjV4A46r6oz+CynEaPQtI2BB1NvBpPYQOeY0mWE53vKpLtyP21WsdiBQ7AK8zFrtHufdU9v7cgqEYdOjb8yQA25g63lEW45V6uMVjISPPqktNg/J4WVID5Ru8fQqY5pr7xTtHnZzS6LM/kCpnIBpg58cGlJ18aBI7BTjIOMWlQS26j+n6sYQLjEjKUDARxsgIIHpiwH25FMUb7Ez1UP0KCOQ7vJUMevsUzaoN3ub6x4dvPyJJWfNuSIkt9yYR9IbC43DSdgchV1YZVplWKjS4VnPD0AQc9/IqyBCwC4QWxenSyFpueu99SW3gTwTUm0R6oup477UMJAMXCBxz+Qh+jZaD0OFogoUUumy1+Mn35p5VQvJ/uOfEB5BWJWUyDoutxMP6dG581bV";
    const string Title = "Zenith View";
    internal static readonly string[] App = { "ZenithView.exe", "LICENSE.txt", "THIRD_PARTY_NOTICES.md", "LEEME.txt" };
    internal static readonly string[] Runtime = { "libmpv-2.dll", "vulkan/vulkan-1.dll", "vulkan/VulkanRT-License.txt" };
    static readonly string[] Files = App.Concat(Runtime).ToArray();

    internal static void Require(bool ok) {
        if (!ok) throw new InvalidDataException("No se pudo verificar la actualización.");
    }
    static string Hash(string file) {
        using (var stream = File.OpenRead(file))
        using (var hash = SHA256.Create())
            return BitConverter.ToString(hash.ComputeHash(stream)).Replace("-", "");
    }
    internal static string[] Verify(string manifest) {
        var lines = manifest.TrimEnd('\n').Split('\n');
        Require(lines.Length == Files.Length + 5 && lines[0] == "ZenithView/windows-x64/1");
        var data = Encoding.ASCII.GetBytes(String.Join("\n",lines.Take(lines.Length-1))+"\n");
        using (var key = CngKey.Import(Convert.FromBase64String(PublicKey),CngKeyBlobFormat.GenericPublicBlob))
        using (var rsa = new RSACng(key))
            Require(rsa.VerifyData(data,Convert.FromBase64String(lines.Last()),HashAlgorithmName.SHA256,RSASignaturePadding.Pkcs1));
        Require(Regex.IsMatch(lines[1],@"^[0-9]{1,5}\.[0-9]{1,5}\.[0-9]{1,5}$"));
        for (int i=2;i<lines.Length-1;i++) Require(Regex.IsMatch(lines[i],"^[0-9A-F]{64}$"));
        return lines;
    }

    static void CopyLimited(Stream from,string file,long limit,long length=-1) {
        using (var to = new FileStream(file,FileMode.CreateNew,FileAccess.Write,FileShare.None)) {
            byte[] buf=new byte[65536];
            string name=Path.GetFileName(file);
            bool report=progress && status!=null && (name=="app.zip" || name=="runtime.zip");
            long next=0;
            int count;
            while ((count=from.Read(buf,0,buf.Length))>0) {
                Require((limit-=count)>=0);
                to.Write(buf,0,count);
                if (report && to.Position>=next) {
                    long value=length>0 ? Math.Min(100,to.Position*100/length) : (to.Position+1023)/1024;
                    report=Report(name=="app.zip" ? 'D' : 'T',(length>0 ? "%" : "K")+
                        value.ToString(System.Globalization.CultureInfo.InvariantCulture));
                    next=to.Position+Math.Max(65536,(length>0 ? length : limit+to.Position)/80);
                }
            }
        }
    }

    // Only the signed manifest moves. GitHub's raw CDN can serve different
    // ages of files on a branch, even when the query string changes.
    internal static string DownloadUrl(string name,string version) {
        const string root="https://raw.githubusercontent.com/"+Repo+"/";
        if (name=="stable.txt" && version==null) return root+Channel+"/stable.txt";
        Require((name=="app.zip" || name=="runtime.zip") && version!=null &&
                Regex.IsMatch(version,@"\A[0-9]{1,5}\.[0-9]{1,5}\.[0-9]{1,5}\z"));
        return root+"windows-x64-"+version+"/"+name;
    }

    static string Fetch(string work, string name, long limit, string version=null) {
        var req=(HttpWebRequest)WebRequest.Create(DownloadUrl(name,version));
        string file=Path.Combine(work,name);
        req.AllowAutoRedirect=false;
        req.Timeout=15000;
        req.ReadWriteTimeout=30000;
        req.UserAgent="ZenithView";
        using (var resp=(HttpWebResponse)req.GetResponse()) {
            Require(resp.StatusCode==HttpStatusCode.OK && resp.ContentLength<=limit);
            using (var input=resp.GetResponseStream()) CopyLimited(input,file,limit,resp.ContentLength);
        }
        return file;
    }

    internal static void Unpack(string zip,string stage,string expected,string[] files) {
        Require(Hash(zip)==expected);
        using (var archive=ZipFile.OpenRead(zip)) {
            Require(archive.Entries.Count==files.Length);
            foreach (string name in files) {
                var e=archive.GetEntry(name);
                Require(e!=null && e.Length>0);
                // Destination comes from the fixed list above, never the ZIP.
                using (var input=e.Open()) CopyLimited(input,Path.Combine(stage,name),256L<<20);
            }
        }
    }

    static bool Matches(string dir,string name,string[] info) {
        var path=Path.Combine(dir,name);
        return File.Exists(path) && (File.GetAttributes(path)&FileAttributes.ReparsePoint)==0 &&
               Hash(path)==info[4+Array.IndexOf(Files,name)];
    }

    static Version VersionOf(string exe) {
        var info=FileVersionInfo.GetVersionInfo(exe);
        Require(info.OriginalFilename==App[0] && info.ProductName==Title);
        return new Version(info.FileMajorPart,info.FileMinorPart,info.FileBuildPart);
    }

    static void CheckDirectory(string path) {
        Require((File.GetAttributes(path)&FileAttributes.ReparsePoint)==0);
    }

    internal static void Apply(string target,string stage,string[] info) {
        var exe=Path.Combine(target,App[0]);
        var release=new Version(info[1]);
        Require(VersionOf(exe)<release && VersionOf(Path.Combine(stage,App[0]))==release);
        CheckDirectory(target);
        CheckDirectory(Path.Combine(target,"vulkan"));
        // A missing installation (including an uninstall while we waited)
        // is not an invitation to install it again.
        Require(Runtime.All(n=>File.Exists(Path.Combine(target,n))));
        Require(Files.All(n=>Matches(stage,n,info)));
        string backup=Path.Combine(stage,"previous");
        Directory.CreateDirectory(Path.Combine(backup,"vulkan"));
        var changed=new Stack<string>();
        // Replace the viewer last. Keep the previous files until verification
        // succeeds, rolling back earlier replacements on a sharing violation.
        try {
            foreach (var name in Files.Reverse()) {
                string dest=Path.Combine(target,name);
                if (Matches(target,name,info)) continue;
                string src=Path.Combine(stage,name);
                if (File.Exists(dest)) {
                    Require((File.GetAttributes(dest)&FileAttributes.ReparsePoint)==0);
                    File.Replace(src,dest,Path.Combine(backup,name));
                } else File.Move(src,dest);
                changed.Push(name);
            }
            Require(Files.All(n=>Matches(target,n,info)));
        } catch {
            while (changed.Count>0) {
                var name=changed.Pop();
                var dest=Path.Combine(target,name);
                var old=Path.Combine(backup,name);
                if (File.Exists(old)) File.Replace(old,dest,null);
                else File.Delete(dest);
            }
            throw;
        }
        try {
            var installed=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"ZenithView");
            if (String.Equals(installed,target,StringComparison.OrdinalIgnoreCase))
                using (var k=Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Uninstall\ZenithView",true))
                    if (k!=null) k.SetValue("DisplayVersion",info[1]);
        } catch { /* The application files have already been verified. */ }
    }

    static bool Running(string exe) {
        foreach (var p in Process.GetProcessesByName("ZenithView")) {
            using (p) {
                try { if (String.Equals(p.MainModule.FileName,exe,StringComparison.OrdinalIgnoreCase)) return true; }
                catch { if (!p.HasExited) return true; }
            }
        }
        return false;
    }

    // The local anonymous return pipe is the only source of restart state.
    // The network cannot supply a path or a command. Relaunch the same verified
    // target, even when it is a portable copy.
    internal static ProcessStartInfo ReadRestart(Stream stream,string exe) {
        if (stream.ReadByte()!='R') return null;
        var reader=new BinaryReader(stream,Encoding.Unicode,true);
        int paused=reader.ReadByte();
        long ms=reader.ReadInt64();
        int count=reader.ReadUInt16();
        Require(paused<=1 && ms>=0 && ms<=8640000000L && count<=32760);
        var text=reader.ReadBytes(count*2);
        Require(text.Length==count*2);
        var path=Encoding.Unicode.GetString(text);
        Require(path.Length==0 || (Path.IsPathRooted(path) && path.IndexOf('\0')<0));
        var start=new ProcessStartInfo(exe,"--reanudar");
        start.WorkingDirectory=Path.GetDirectoryName(exe);
        start.UseShellExecute=false;
        start.EnvironmentVariables["ZENITH_REOPEN_FILE"]=path;
        start.EnvironmentVariables["ZENITH_REOPEN_MS"]=ms.ToString(System.Globalization.CultureInfo.InvariantCulture);
        start.EnvironmentVariables["ZENITH_REOPEN_PAUSED"]=paused==1 ? "1" : "0";
        return start;
    }
    static bool progress;
    static AnonymousPipeClientStream status, answer;
    static bool Report(char state,string value="") {
        if (status==null) return false;
        try {
            var bytes=new byte[20]; // see Updates::Channel
            bytes[0]=(byte)state;
            Encoding.ASCII.GetBytes(value,0,value.Length,bytes,1);
            status.Write(bytes,0,bytes.Length);
            return true;
        } catch (IOException) { return false; } // panel already dismissed
    }

    static readonly string Settings=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"updates.ini");
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)]
    static extern bool WritePrivateProfileString(string section,string name,string value,string path);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)]
    static extern int GetPrivateProfileInt(string section,string name,int fallback,string path);
    static bool Enabled() {
        return GetPrivateProfileInt("Updates","Automatic",1,Settings)!=0;
    }
    static void Cleanup(string path) {
        if (path==null || !Directory.Exists(path)) return;
        try {
            CheckDirectory(path);
            foreach (string entry in Directory.EnumerateFileSystemEntries(path)) {
                var attr=File.GetAttributes(entry);
                if ((attr&FileAttributes.ReparsePoint)!=0) return;
                if ((attr&FileAttributes.Directory)!=0) Cleanup(entry);
                else { File.SetAttributes(entry,FileAttributes.Normal); File.Delete(entry); }
            }
            Directory.Delete(path);
        } catch {}
    }

    [STAThread]
    static int Main(string[] args) {
        if (args.Length!=5 || (args[1]!="auto" && args[1]!="manual") || args[2]!="public") return 1;
        bool manual=progress=args[1]=="manual", applying=false, approved=false;
        ProcessStartInfo restart=null;
        string work=null, stage=null;
        using (var gate=new Mutex(false,@"Local\ZenithView-Update")) {
            try {
                status=new AnonymousPipeClientStream(PipeDirection.Out,args[3]);
                answer=new AnonymousPipeClientStream(PipeDirection.In,args[4]);
                try { if (!gate.WaitOne(0)) { Report('B'); return 0; } } catch (AbandonedMutexException) {}
                if (!manual && !Enabled()) return 0;
                string exe;
                using (var parent=Process.GetProcessById(Int32.Parse(args[0]))) exe=parent.MainModule.FileName;
                Require(String.Equals(Path.GetFileName(exe),App[0],StringComparison.OrdinalIgnoreCase));
                string target=Path.GetDirectoryName(exe);
                CheckDirectory(target);
                var local=VersionOf(exe);
                string id=Guid.NewGuid().ToString("N");
                work=Path.Combine(Path.GetTempPath(),"ZenithView-"+id);
                Directory.CreateDirectory(work);
                var info=Verify(File.ReadAllText(Fetch(work,"stable.txt",16384),Encoding.ASCII));
                if (new Version(info[1])<=local) {
                    Report('U');
                    return 0;
                }
                if (manual) {
                    if (!Report('O',info[1]) || answer.ReadByte()!='Y') return 0;
                    approved=true;
                }
                if (!manual && !Enabled()) return 0;
                stage=Path.Combine(target,".update-"+id);
                Directory.CreateDirectory(Path.Combine(stage,"vulkan"));
                Unpack(Fetch(work,"app.zip",32L<<20,info[1]),stage,info[2],App);
                if (Runtime.All(n=>Matches(target,n,info))) {
                    foreach (var n in Runtime) File.Copy(Path.Combine(target,n),Path.Combine(stage,n));
                } else Unpack(Fetch(work,"runtime.zip",96L<<20,info[1]),stage,info[3],Runtime);
                if (manual) Report('V');
                Require(Files.All(n=>Matches(stage,n,info)) && VersionOf(Path.Combine(stage,App[0]))==new Version(info[1]));
                if (Report('R',info[1])) {
                    try { restart=ReadRestart(answer,exe); }
                    catch (IOException) { /* viewer already closed */ }
                }
                while (Running(exe)) {
                    if (!manual && restart==null && !Enabled()) return 0;
                    Thread.Sleep(350);
                }
                if (!File.Exists(exe) || (!manual && restart==null && !Enabled())) return 0;
                applying=true;
                Apply(target,stage,info);
                applying=false;
                if (restart!=null) {
                    Require(Matches(target,App[0],info));
                    using (Process.Start(restart)) {}
                }
                return 0;
            } catch {
                if (applying && stage!=null && Directory.Exists(Path.Combine(stage,"previous")) &&
                    Directory.EnumerateFiles(Path.Combine(stage,"previous"),"*",SearchOption.AllDirectories).Any()) {
                    // The last viewer has exited. Preserve the recovery location
                    // and report it inside the viewer on its next launch.
                    WritePrivateProfileString("Updates","LastFailure",Path.GetFileName(stage),Settings);
                    stage=null;
                } else if (applying || (manual && !Report('E') && approved))
                    WritePrivateProfileString("Updates","LastFailure","apply",Settings);
                return 2;
            } finally {
                if (answer!=null) answer.Dispose();
                if (status!=null) status.Dispose();
                Cleanup(work);
                Cleanup(stage);
                try { gate.ReleaseMutex(); } catch (ApplicationException) {}
            }
        }
    }
}
