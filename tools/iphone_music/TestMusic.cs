// Compiled instead of USB access in the WPF tests.
using System;
using System.IO;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;

internal sealed partial class Bridge {
    public string Scenario;
    public int Copies;
    Reply Simulate(string op,string phone,string id,string pc){
        if(op=="copy"){
            if(phone!="mock"||id!="1"||Path.GetExtension(pc)!=".wav")return Reply.Fail("request");
            Copies++;
            return new Reply {result="copied"};
        }
        if(op!="list")throw new Exception("unexpected operation");
        if(Scenario=="absent")return Reply.Fail("no-phone");
        if(Scenario=="error")return Reply.Fail("library-unavailable");
        var rows=new[]{
            new Track {id="0",name="Amanecer.mp3",title="Amanecer",artist="Estudio Norte",bytes=8492400},
            new Track {id="1",name="Brisa.wav",title="Brisa",artist="",bytes=56620994},
            new Track {id="2",name="Ciudad de noche.mp3",title="Ciudad de noche",artist="Punto de fuga",bytes=7310044},
            new Track {id="3",name="Dunas.mp3",title="Dunas",artist="Estudio Norte",bytes=10249999}
        };
        return new Reply {result="list",phone="mock",tracks=Scenario=="empty"?new Track[0]:rows};
    }
}

internal sealed partial class Music {
    public void CheckReadOnly(){
        long n=0;
        foreach(var s in new[]{"not a counter","ZV 5 4","ZV -1 4","ZV 0 0","ZV 2 4","ZV 2 4 5"})
            Bridge.ReadCounter(s,(done,total)=>n+=done);
        if(n!=2)throw new Exception("invalid music progress");
        if(view.AllowDrop||tracks.AllowDrop)throw new Exception("music accepts drops");
        foreach(var name in new[]{"Vault","Add","Library","Remove","Overlay","DropZone","Accept"})
            if(view.FindName(name)!=null)throw new Exception("obsolete music control "+name);
        foreach(var op in new[]{"add","remove","put","unknown"})
            if(bridge.Run(op,"mock","1","sample.wav").error!="protected")throw new Exception("unexpected bridge operation");
    }
    public bool CanCopy {get{return Btn("Copy").IsEnabled;}}
    public string EmptyLabel {get{return Text("EmptyTitle").Text;}}
    public void Select(){tracks.SelectedIndex=1;}
    public void Reload(string scenario){
        bridge.Scenario=scenario;
        Btn("Refresh").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
    }
    public async Task CheckCopy(){
        var target=Path.GetFullPath("musica-simulada.wav");
        await DownloadTo(Current,target);
        if(bridge.Copies!=1||!CanCopy||!Text("Status").Text.Contains("verificada"))
            throw new Exception("download selected WAV");
        File.WriteAllText(target,"original");
        await DownloadTo(Current,target);
        if(bridge.Copies!=1||File.ReadAllText(target)!="original")throw new Exception("overwrite");
        File.Delete(target);
    }
}
internal sealed partial class Trial {
    async Task CheckMusic(string dir){
        Press("GoMusic");await WaitUntil(()=>!music.Locked);
        Check(page=="MusicPage"&&music.Connected&&reader==null&&!music.CanCopy,"show only music files");
        music.CheckReadOnly();
        Draw(dir,"musica-inicio",995,665);
        var history=B("GoHistory");
        Check(history.TranslatePoint(new Point(0,history.ActualHeight),view).Y<=
            B("GoSettings").TranslatePoint(new Point(0,0),view).Y,"sidebar overlap");
        music.Select();Check(music.CanCopy,"selected song");
        Draw(dir,"musica",845,535);
        var copy=music.CheckCopy();
        Check(!B("GoGallery").IsEnabled,"navigation during audio");
        await copy;
        music.Reload("empty");await WaitUntil(()=>!music.Locked);
        Check(music.Connected&&!music.CanCopy&&music.EmptyLabel.Contains("MP3"),"empty library");
        music.Reload("error");await WaitUntil(()=>!music.Locked);
        Check(!music.Connected&&!music.CanCopy&&music.EmptyLabel.Contains("leer"),"failed listing");
        music.Reload("absent");await WaitUntil(()=>!music.Locked);
        Check(!music.Connected&&!music.CanCopy&&music.EmptyLabel.Contains("Conecta"),"no phone");
        Draw(dir,"musica-sin-iphone",845,535);
        music.Reload(null);await WaitUntil(()=>!music.Locked);
        Check(music.Connected&&!music.CanCopy,"refresh cleared stale selection");
        Press("CloseDevice");
        Check(page=="Welcome"&&!music.Connected,"disconnect music");
        Console.WriteLine("OK music UI: download only, no write commands, navigation, no overwrite, empty, failed, absent and reconnected.");
    }
}
