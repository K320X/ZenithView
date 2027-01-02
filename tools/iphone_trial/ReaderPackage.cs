using System;
using System.IO;
using System.Diagnostics;
using System.Reflection;
using System.Security.Cryptography;

internal static class ReaderPackage {
    public static string Data {
        get {
#if ZV_TRIAL_TEST
            return Path.GetFullPath("TestData");
#else
            string local=Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            string home=Path.Combine(local,"ZenithView-iPhone");
            string previous=home+"-Prueba";
            // A profile may reference a destination by NTFS identity. Keep it
            // and its receipts together instead of moving a user's backups.
            return !File.Exists(Path.Combine(home,"perfiles.db")) &&
                File.Exists(Path.Combine(previous,"perfiles.db"))?previous:home;
#endif
        }
    }

    // The WPF executable owns its exact native USB worker. Extract only
    // that resource, with a different directory for each build. No PATH
    // lookup, executable downloads or dependency on the viewer process.
    static string DirectoryFor(string parent,string name){
        var dir=Directory.CreateDirectory(Path.Combine(parent,name));
        if((dir.Attributes&FileAttributes.ReparsePoint)!=0)throw new IOException();
        return dir.FullName;
    }
    static string Hash(Stream stream){
        using(var sha=SHA256.Create())return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-","");
    }
    internal static FileStream Pin(){
        using(var source=Assembly.GetExecutingAssembly().GetManifestResourceStream("ZenithView.Lector.exe")){
            if(source==null || source.Length==0 || source.Length>16*1024*1024)throw new IOException();
            string digest=Hash(source);
#if ZV_TRIAL_TEST
            string local=Path.GetFullPath(".");
#else
            string local=Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
#endif
            if(!Path.IsPathRooted(local))throw new IOException();
            string root=DirectoryFor(local,"ZenithView-iPhone");
            string folder=DirectoryFor(DirectoryFor(root,"Motor"),digest);
            string path=Path.Combine(folder,"ZenithView.Lector.exe");
            if(!File.Exists(path)){
                string tmp=Path.Combine(folder,Guid.NewGuid().ToString("N")+".tmp");
                using(var output=new FileStream(tmp,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
                    source.Position=0;source.CopyTo(output);output.Flush(true);
                }
                try{File.Move(tmp,path);}
                finally{if(File.Exists(tmp))File.Delete(tmp);}
            }
            if((File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0)throw new IOException();
            var pinned=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read);
            try{
                if(pinned.Length!=source.Length || Hash(pinned)!=digest)throw new IOException();
                return pinned;
            }catch{pinned.Dispose();throw;}
        }
    }
    public static void Start(Process process){
        using(var file=Pin()){
            process.StartInfo.FileName=file.Name;
            if(!process.Start())throw new IOException();
        }
    }
}
