using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Text;
using System.Threading.Tasks;
using System.Web.Script.Serialization;

internal sealed class Track {
    public string id { get; set; }
    public string title { get; set; }
    public string artist { get; set; }
    public string name { get; set; }
    public long bytes { get; set; }
    public string Size { get { return bytes >= 1048576 ? (bytes/1048576.0).ToString("0.#")+" MB" :
        Math.Max(1,bytes/1024).ToString()+" KB"; } }
    public string Detail { get {
        string format=Path.GetExtension(name).TrimStart('.').ToUpperInvariant();
        return String.IsNullOrWhiteSpace(artist) ? format : artist+"  ·  "+format;
    } }
}

internal sealed class Reply {
    public string result { get; set; }
    public string phone { get; set; }
    public string error { get; set; }
    public Track[] tracks { get; set; }
    public static Reply Fail(string why) { return new Reply { error=why }; }
}

internal static class Host {
    [DllImport("iphlpapi.dll")]
    static extern uint GetExtendedTcpTable(IntPtr table, ref int length, bool sort, int family, int tableClass, int reserved);
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)]
    struct FileTrust {
        public uint Size;
        [MarshalAs(UnmanagedType.LPWStr)] public string Path;
        public IntPtr Handle, Subject;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct Trust {
        public uint Size;
        public IntPtr Policy, Client;
        public uint UI, Revocation, Choice;
        public IntPtr Info;
        public uint StateAction;
        public IntPtr StateData, URL;
        public uint Flags, Context;
        public IntPtr Signature;
    }
    [DllImport("wintrust.dll", ExactSpelling=true)]
    static extern int WinVerifyTrust(IntPtr window,ref Guid action,ref Trust data);

    static bool Signed(string file,string expected) {
        FileTrust f=new FileTrust { Size=(uint)Marshal.SizeOf(typeof(FileTrust)),Path=file };
        IntPtr p=Marshal.AllocHGlobal((int)f.Size);
        Marshal.StructureToPtr(f,p,false);
        try {
            var action=new Guid("00AAC56B-CD44-11D0-8CC2-00C04FC295EE");
            Trust t=new Trust { Size=(uint)Marshal.SizeOf(typeof(Trust)),UI=2,Choice=1,Info=p,Flags=0x1000 };
            if(WinVerifyTrust(new IntPtr(-1),ref action,ref t)!=0)return false;
            using(var cert=new X509Certificate2(X509Certificate.CreateFromSignedFile(file)))
                return cert.GetNameInfo(X509NameType.SimpleName,false)==expected;
        } finally {
            Marshal.DestroyStructure(p,typeof(FileTrust));
            Marshal.FreeHGlobal(p);
        }
    }

    // TCP_TABLE_OWNER_PID_LISTENER, IPv4. Accept only Apple's local USB endpoint.
    static int Listener() {
        int length=0;
        GetExtendedTcpTable(IntPtr.Zero,ref length,false,2,3,0);
        if(length<4||length>16*1024*1024)return 0;
        IntPtr p=Marshal.AllocHGlobal(length);
        try {
            if(GetExtendedTcpTable(p,ref length,false,2,3,0)!=0)return 0;
            int n=Marshal.ReadInt32(p);
            for(int i=0;i<n&&i<(length-4)/24;i++){
                int pos=4+i*24;
                if(Marshal.ReadInt32(p,pos+4)==0x0100007f&&
                   256*Marshal.ReadByte(p,pos+8)+Marshal.ReadByte(p,pos+9)==27015)
                    return Marshal.ReadInt32(p,pos+20);
            }
            return 0;
        } finally { Marshal.FreeHGlobal(p); }
    }
    public static string Problem(string node) {
        if(Process.GetProcessesByName("iTunes").Length>0||Process.GetProcessesByName("ZenithView.Lector").Length>0)
            return "busy";
        if(!File.Exists(node)||!Signed(node,"OpenJS Foundation"))return "runtime";
        int pid=Listener();
        if(pid==0)return "service";
        using(var proc=Process.GetProcessById(pid)){
            if((proc.ProcessName!="AppleMobileDeviceProcess"&&proc.ProcessName!="AppleMobileDeviceService")||
               !Signed(proc.MainModule.FileName,"Apple Inc.")||proc.HasExited||Listener()!=pid)return "service";
        }
        return null;
    }
}

internal sealed partial class Bridge {
    readonly string salt;
    public Bridge(){
        var bytes=new byte[32];
        using(var rng=RandomNumberGenerator.Create())rng.GetBytes(bytes);
        salt=BitConverter.ToString(bytes).Replace("-","").ToLowerInvariant();
    }
    public static Stream Resource(string name){
        return Assembly.GetExecutingAssembly().GetManifestResourceStream(name);
    }
    internal static void ReadCounter(string data,Action<long,long> progress){
        if(progress==null || data==null || data.Length>48 || !data.StartsWith("ZV ",StringComparison.Ordinal))return;
        var fields=data.Split(' ');
        long done,total;
        if(fields.Length==3 && long.TryParse(fields[1],out done) && long.TryParse(fields[2],out total) &&
            done>=0 && total>0 && done<=total)progress(done,total);
    }
    public Reply Run(string op,string phone=null,string id=null,string pc=null,Action<long,long> progress=null) {
        try {
            if(op!="list"&&op!="copy")return Reply.Fail("protected");
            if(op=="copy"&&(String.IsNullOrEmpty(phone)||String.IsNullOrEmpty(id)||String.IsNullOrEmpty(pc)))
                return Reply.Fail("request");
#if ZV_TRIAL_TEST
            return Simulate(op,phone,id,pc);
#else
            var json=new JavaScriptSerializer { MaxJsonLength=32*1024*1024 };
            string request=json.Serialize(new { op,phone,id,pc,salt });
            string node=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"nodejs","node.exe");
            string error=Host.Problem(node);
            if(error!=null)return Reply.Fail(error);
            var info=new ProcessStartInfo(node,"--no-warnings --no-addons -") {
                CreateNoWindow=true,UseShellExecute=false,WorkingDirectory=Path.GetDirectoryName(node),
                RedirectStandardInput=true,RedirectStandardOutput=true,RedirectStandardError=true,
                StandardOutputEncoding=new UTF8Encoding(false)
            };
            info.EnvironmentVariables.Clear();
            info.EnvironmentVariables["SystemRoot"]=Environment.GetEnvironmentVariable("SystemRoot");
            info.EnvironmentVariables["TEMP"]=Path.GetTempPath();
            using(var p=Process.Start(info)){
                var result=p.StandardOutput.ReadToEndAsync();
                p.ErrorDataReceived+=(s,e)=>ReadCounter(e.Data,progress);
                p.BeginErrorReadLine();
                using(var input=new StreamWriter(p.StandardInput.BaseStream,new UTF8Encoding(false))){
                    input.WriteLine("const request64='"+Convert.ToBase64String(Encoding.UTF8.GetBytes(request))+"';");
                    foreach(string filename in new[]{"Usb.cjs","Files.cjs","Worker.cjs"}){
                        using(var source=new StreamReader(Resource(filename)))input.WriteLine(source.ReadToEnd());
                    }
                }
                if(!p.WaitForExit(600000)){p.Kill();return Reply.Fail("interrupted");}
                p.WaitForExit(); // drain the final progress notification
                if(p.ExitCode!=0||String.IsNullOrEmpty(result.Result))return Reply.Fail("interrupted");
                return json.Deserialize<Reply>(result.Result)??Reply.Fail("interrupted");
            }
#endif
        } catch {return Reply.Fail("interrupted");}
    }
}
