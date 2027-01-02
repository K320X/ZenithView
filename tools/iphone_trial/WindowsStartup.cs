using System;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Controls;

// One optional shortcut for the Windows user. No phone profiles or USB
// commands are embedded in it. Never take over an unrelated shortcut.
internal static class WindowsStartup {
    public const string Argument="--startup";
    const string Marker="ZenithView · Backup de iPhone";
    static readonly string Exe=Assembly.GetExecutingAssembly().Location;
    static string DirectoryPath {
        get {
#if ZV_TRIAL_TEST
            return Path.GetFullPath("StartupSandbox");
#else
            return Environment.GetFolderPath(Environment.SpecialFolder.Startup);
#endif
        }
    }
    public static string Shortcut {
        get {
            string dir=DirectoryPath;
            if(String.IsNullOrEmpty(dir) || !Path.IsPathRooted(dir))throw new IOException();
            return Path.Combine(dir,"ZenithView - Backup de iPhone.lnk");
        }
    }
    static bool Inspect(string path,string createTarget=null){
        dynamic shell=Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell",true));
        dynamic link=null;
        try{
            link=shell.CreateShortcut(path);
            if(createTarget!=null){
                link.TargetPath=createTarget;link.WorkingDirectory=Path.GetDirectoryName(createTarget);
                link.Arguments=Argument;link.Description=Marker;
                link.Save();
                return true;
            }
            string target=link.TargetPath;
            if((string)link.Arguments!=Argument || (string)link.Description!=Marker ||
               !String.Equals(Path.GetFileName(target),Path.GetFileName(Exe),StringComparison.OrdinalIgnoreCase))
                throw new IOException();
            return String.Equals(target,Exe,StringComparison.OrdinalIgnoreCase);
        }finally{
            if(link!=null)Marshal.ReleaseComObject(link);
            Marshal.ReleaseComObject(shell);
        }
    }
    public enum Target { Off, Here, OtherCopy }
    public static Target State(){
        var path=Shortcut;
        if(!File.Exists(path))return Target.Off;
        if((File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0)throw new IOException();
        return Inspect(path)?Target.Here:Target.OtherCopy;
    }
#if ZV_TRIAL_TEST
    public static void OtherCopy(){
        Inspect(Shortcut,Path.Combine(Path.GetFullPath("Previous"),Path.GetFileName(Exe)));
    }
#endif
    public static void Set(bool enable){
        var path=Shortcut;
        var current=State();
        if(current==(enable?Target.Here:Target.Off))return;
        if(!enable){File.Delete(path);return;}
        Directory.CreateDirectory(Path.GetDirectoryName(path));
#if ZV_TRIAL_TEST
        string dir=Path.GetFullPath("StartupStaging");
#else
        string dir=ReaderPackage.Data;
#endif
        Directory.CreateDirectory(dir);
        var staging=Path.Combine(dir,".zv-"+Guid.NewGuid().ToString("N")+".lnk");
        try{
            Inspect(staging,Exe);
            if(!Inspect(staging))throw new IOException();
            if(current==Target.OtherCopy){
                // A portable bundle can move. Only rebind an owned shortcut
                // after the user explicitly opts in from the new location.
                if(State()!=Target.OtherCopy)throw new IOException();
                File.Replace(staging,path,null);
            }else File.Move(staging,path);
        }finally{if(File.Exists(staging))File.Delete(staging);}
    }
}

internal sealed partial class Trial {
    bool computerOnly,arrivalWhileEditing,startupError;
    WindowsStartup.Target startupBefore;
    void ReadStartup(bool offline){
        computerOnly=offline;arrivalWhileEditing=startupError=false;
        Visible("ProfileOptions",!offline);
        Part<ScrollViewer>("SettingsScroll").ScrollToHome();
        var box=Part<CheckBox>("StartWithWindows");
        box.IsEnabled=true;
        try{
            startupBefore=WindowsStartup.State();
            T("StartupNote").Text=startupBefore==WindowsStartup.Target.OtherCopy?
                "Se inicia otra copia de Backup. Guarda para usar esta versión o desactiva la opción para quitar el inicio.":
                "Se iniciará solo Backup, minimizado. Si el iPhone ya está conectado o lo conectas después, se copiarán los archivos nuevos solo si has activado la copia automática para ese iPhone.";
        }catch{
            box.IsEnabled=false;startupBefore=WindowsStartup.Target.Off;
            T("StartupNote").Text="No se ha podido comprobar el acceso directo de inicio de Windows.";
        }
        box.IsChecked=startupBefore!=WindowsStartup.Target.Off;
        if(!offline)return;
        T("ProfileTitle").Text="Ajustes";
        T("ProfileIntro").Text="Conecta un iPhone para ver también sus ajustes de copia.";
        B("Save").Content="Guardar cambios";
        T("FormNote").Text="";
    }
    bool ApplyStartup(){
        var box=Part<CheckBox>("StartWithWindows");
        bool wanted=box.IsChecked==true;
        var target=wanted?WindowsStartup.Target.Here:WindowsStartup.Target.Off;
        if(!box.IsEnabled || target==startupBefore)return true;
        try{WindowsStartup.Set(wanted);startupBefore=target;return true;}
        catch{return false;}
    }
    void StartupFailure(bool saved){
        T("FormNote").Text=(saved?"Perfil guardado. ":"")+"No se pudo cambiar el inicio con Windows.";
        T("FormNote").Foreground=ColorBrush("#FF997B");
    }
    void LeaveSettings(){
        if(computerOnly || !configured){
            bool connect=computerOnly && arrivalWhileEditing;
            Home();
            if(connect)Start("--setup");
        }else ShowGallery();
    }
}
