// Compile together with src/ZenithUpdate.cs. Only a disposable viewer
// directory is changed. The previous binary and packages are read-only.
using System;
using System.IO;
using System.Linq;
using System.Diagnostics;


internal static class UpdateChecks {
    static void Check(bool ok) { if (!ok) throw new Exception("Update check failed"); }
    static void Refuse(Action what) {
        try { what(); } catch (InvalidDataException) { return; }
        throw new Exception("Expected rejection");
    }
    static void Test(string package, string previous, string root) {
        var framework=(System.Runtime.Versioning.TargetFrameworkAttribute)Attribute.GetCustomAttribute(
            typeof(ZenithUpdate).Assembly,typeof(System.Runtime.Versioning.TargetFrameworkAttribute));
        Check(framework!=null && framework.FrameworkName==".NETFramework,Version=v4.8");
        var video=Path.Combine(root,"Vídeo de prueba & 100%.mp4");
        using (var state=new MemoryStream()) {
            Check(ZenithUpdate.ReadRestart(state,previous)==null);
            var writer=new BinaryWriter(state);
            writer.Write((byte)'R'); writer.Write(true); writer.Write(417L);
            writer.Write((ushort)video.Length); writer.Write(System.Text.Encoding.Unicode.GetBytes(video));
            state.Position=0;
            var launch=ZenithUpdate.ReadRestart(state,previous);
            Check(launch.FileName==previous && launch.Arguments=="--reanudar" && !launch.UseShellExecute &&
                  launch.EnvironmentVariables["ZENITH_REOPEN_FILE"]==video &&
                  launch.EnvironmentVariables["ZENITH_REOPEN_MS"]=="417" &&
                  launch.EnvironmentVariables["ZENITH_REOPEN_PAUSED"]=="1");
            state.Position=10; writer.Write(UInt16.MaxValue); state.Position=0;
            Refuse(()=>ZenithUpdate.ReadRestart(state,previous));
        }
        var original=File.ReadAllText(Path.Combine(package,"stable.txt"));
        var info=ZenithUpdate.Verify(original);
        const string rootUrl="https://raw.githubusercontent.com/K320X/ZenithView/";
        string versionUrl=rootUrl+"windows-x64-"+info[1]+"/";
        Check(ZenithUpdate.DownloadUrl("stable.txt",null)==rootUrl+"windows-updates/stable.txt");
        Check(ZenithUpdate.DownloadUrl("app.zip",info[1])==versionUrl+"app.zip");
        Check(ZenithUpdate.DownloadUrl("runtime.zip",info[1])==versionUrl+"runtime.zip");
        Refuse(()=>ZenithUpdate.DownloadUrl("app.zip",null));
        Refuse(()=>ZenithUpdate.DownloadUrl("app.zip",info[1]+"/../main"));
        Refuse(()=>ZenithUpdate.DownloadUrl("runtime.zip",info[1]+"?test"));
        Refuse(()=>ZenithUpdate.DownloadUrl("other.zip",info[1]));
        Refuse(()=>ZenithUpdate.Verify(original.Replace(info[1],"99.0.0")));
        var target=Path.Combine(root,"portable");
        var stage=Path.Combine(target,".stage");
        Directory.CreateDirectory(Path.Combine(stage,"vulkan"));
        Directory.CreateDirectory(Path.Combine(target,"vulkan"));
        var zip=Path.Combine(package,"app.zip");
        Refuse(()=>ZenithUpdate.Unpack(zip,stage,new string('0',64),ZenithUpdate.App));
        ZenithUpdate.Unpack(zip,stage,info[2],ZenithUpdate.App);
        ZenithUpdate.Unpack(Path.Combine(package,"runtime.zip"),stage,info[3],ZenithUpdate.Runtime);
        var exe=Path.Combine(target,"ZenithView.exe");
        File.Copy(previous,exe);
        var old=FileVersionInfo.GetVersionInfo(exe).ProductVersion;
        Check(new Version(old)<new Version(info[1]));
        var prefs=Path.Combine(target,"settings.ini");
        File.WriteAllText(prefs,"protected settings");
        foreach (var name in ZenithUpdate.Runtime) File.WriteAllText(Path.Combine(target,name),"previous");
        var readme=Path.Combine(target,"LEEME.txt");
        File.WriteAllText(readme,"old");
        var originalReadme=File.ReadAllBytes(Path.Combine(stage,"LEEME.txt"));
        File.AppendAllText(Path.Combine(stage,"LEEME.txt"),"tampered");
        Refuse(()=>ZenithUpdate.Apply(target,stage,info));
        File.WriteAllBytes(Path.Combine(stage,"LEEME.txt"),originalReadme);
        bool failed=false;
        using (File.Open(readme,FileMode.Open,FileAccess.Read,FileShare.Read)) {
            try { ZenithUpdate.Apply(target,stage,info); } catch (IOException) { failed=true; }
        }
        Check(failed && File.ReadAllText(readme)=="old" && FileVersionInfo.GetVersionInfo(exe).ProductVersion==old);
        foreach (var name in ZenithUpdate.Runtime) {
            Check(File.ReadAllText(Path.Combine(target,name))=="previous");
        }
        ZenithUpdate.Unpack(Path.Combine(package,"runtime.zip"),stage,info[3],ZenithUpdate.Runtime);
        ZenithUpdate.Apply(target,stage,info);
        Check(FileVersionInfo.GetVersionInfo(exe).ProductVersion==info[1] && File.ReadAllText(prefs)=="protected settings");
        Refuse(()=>ZenithUpdate.Apply(target,stage,info));
        Console.WriteLine("OK: signed Windows update {0} -> {1}, settings, rollback, tampering, duplicate version",old,info[1]);
    }
    public static int Main(string[] args) {
        string root=Path.Combine(Path.GetTempPath(),"ZenithUpdateTest-"+Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try {
            Test(args[0],args[1],root);
            return 0;
        } catch (Exception ex) { Console.Error.WriteLine(ex.ToString()); return 1; }
        finally { Directory.Delete(root,true); }
    }
}
