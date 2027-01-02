using System;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Markup;
using System.Windows.Media;
using Ellipse=System.Windows.Shapes.Ellipse;
using Microsoft.Win32;

internal sealed partial class Music {
    readonly Grid view;
    readonly Window window;
    readonly Bridge bridge=new Bridge();
    readonly ListBox tracks;
    bool working;
    string phone;
    Track Current { get {return tracks.SelectedItem as Track;} }
    T Get<T>(string name) where T:class {return (T)view.FindName(name);}
    TextBlock Text(string name){return Get<TextBlock>(name);}
    Button Btn(string name){return Get<Button>(name);}
    static Brush Color(string hex){return (Brush)new BrushConverter().ConvertFromString(hex);}
    public Grid Root { get {return view;} }
    public bool Locked { get {return working;} }
    public bool Connected { get {return phone!=null;} }
    public Action Changed=delegate{};

    readonly Trial.Meter meter;
    int operation;
    Action<long,long> BeginProgress(){
        int current=++operation;
        meter.Set(0,1,true);
        Get<ProgressBar>("Progress").Visibility=Visibility.Hidden;
        return (done,total)=>view.Dispatcher.BeginInvoke(new Action(delegate{
            if(current!=operation || !working)return;
            Get<ProgressBar>("Progress").Visibility=Visibility.Visible;
            meter.Set(done,total);
        }));
    }
    public Music(Window host,Style barStyle){
        window=host;
        using(var stream=Bridge.Resource("Music.xaml"))view=(Grid)XamlReader.Load(stream);
        var bar=Get<ProgressBar>("Progress");
        bar.Style=barStyle;meter=new Trial.Meter(host,bar);
        tracks=Get<ListBox>("Tracks");
        tracks.SelectionChanged+=delegate{
            if(!working&&Connected)Status(Current==null?"Selecciona una canción para descargarla.":"El original se conserva en el iPhone.");
            Controls();
        };
        Btn("Refresh").Click+=delegate{Open();};
        Btn("Copy").Click+=delegate{Download();};
        window.PreviewKeyDown+=(s,e)=>{
            if(view.IsVisible&&!working&&!e.Handled&&e.Key==Key.F5){e.Handled=true;Open();}
        };
        window.Closing+=(s,e)=>{
            if(working){e.Cancel=true;Status("Espera a que termine la operación USB antes de cerrar.",true);}
        };
        Controls();
    }
    void Controls(){
        Btn("Refresh").IsEnabled=!working;
        Btn("Copy").IsEnabled=!working&&Connected&&Current!=null;
        tracks.IsHitTestVisible=!working;
        tracks.Focusable=!working;
        if(!working)Get<ProgressBar>("Progress").Visibility=Visibility.Hidden;
        Changed();
    }
    void Status(string message,bool warning=false){
        Text("Status").Text=message;
        Text("Status").Foreground=Color(warning?"#FF906D":"#C5C5C8");
    }
    void Empty(string title,string body){
        Text("EmptyTitle").Text=title;
        Text("EmptyText").Text=body;
        Get<StackPanel>("Empty").Visibility=Visibility.Visible;
    }
    void Device(string label,string color){
        Text("Device").Text=label;
        Get<Ellipse>("Dot").Fill=Color(color);
    }
    public void Disconnect(){
        if(working)return;
        phone=null;
        tracks.ItemsSource=null;
        Text("Count").Text="";
        Device("Sin conexión","#A0A0A4");
        Empty("Conecta el iPhone por USB","Desbloquéalo y pulsa Actualizar.");
        Status("");
        Controls();
    }
    public async void Open(){
        if(working)return;
        working=true;
        phone=null;
        tracks.ItemsSource=null;
        Text("Count").Text="";
        Device("Buscando el iPhone…","#FF754C");
        Empty("Leyendo la música…","Buscando archivos MP3 y WAV en el iPhone.");
        Status("");
        Controls();
        var progress=BeginProgress();
        var response=await Task.Run(()=>bridge.Run("list",progress:progress));
        working=false;
        if(response.result!="list"||response.tracks==null||String.IsNullOrEmpty(response.phone)){
            Disconnect();
            if(response.error!="no-phone")Empty("No se pudo leer la música",Explain(response.error));
            return;
        }
        phone=response.phone;
        var rows=response.tracks.OrderBy(t=>t.title,StringComparer.CurrentCultureIgnoreCase).ToArray();
        Device("iPhone conectado por USB","#69D3A4");
        tracks.ItemsSource=rows;
        Text("Count").Text="   ·   "+(rows.Length==1?"1 archivo":rows.Length.ToString("N0")+" archivos");
        if(rows.Length==0){
            Empty("No se han encontrado MP3 ni WAV","El iPhone no muestra archivos de estos formatos por USB.");
        }else{
            Get<StackPanel>("Empty").Visibility=Visibility.Collapsed;
            Status("Selecciona una canción para guardarla en el ordenador.");
        }
        Controls();
    }
    static string Explain(string error){
        switch(error){
            case "busy":return "Cierra iTunes o el otro lector de fotos y pulsa Actualizar.";
            case "no-phone":return "Vuelve a conectar el iPhone y pulsa Actualizar.";
            case "single-phone":return "Conecta solo un iPhone por USB y desbloquéalo.";
            case "wrong-device":return "El iPhone ha cambiado. Pulsa Actualizar para leer el nuevo dispositivo.";
            case "runtime":return "No se encuentra el motor de lectura de música en el PC.";
            case "service":return "El servicio USB de Apple no está disponible. Comprueba el cable y la conexión.";
            case "trust":return "Desbloquea el iPhone y comprueba la confianza de este PC.";
            case "changed":return "El archivo cambió. Actualiza la lista antes de continuar.";
            case "verification":return "No se pudo verificar el archivo. Comprueba su estado antes de continuar.";
            case "library-unavailable":return "No se ha podido leer la carpeta de Música del iPhone.";
            case "size":return "Cada archivo puede ocupar hasta 512 MB.";
            case "full":return "Falta espacio para guardar el archivo.";
            case "exists-pc":return "Ya existe ese archivo. Elige otro nombre para conservar los dos.";
            case "destination":return "Comprueba los permisos y elige una carpeta del PC en un disco NTFS.";
            case "unsafe-folder":return "La carpeta del iPhone no se puede utilizar con seguridad.";
            default:return "Desbloquea el iPhone, comprueba el cable y pulsa Actualizar.";
        }
    }
    async void Download(){
        Track r=Current;
        if(r==null||working||!Connected)return;
        string ext=Path.GetExtension(r.name);
        var save=new SaveFileDialog { Title="Guardar una copia en el PC",FileName=r.name,Filter=ext.TrimStart('.').ToUpperInvariant()+"|*"+ext,
            DefaultExt=ext,InitialDirectory=Environment.GetFolderPath(Environment.SpecialFolder.MyMusic),OverwritePrompt=false };
        if(save.ShowDialog(window)==true)await DownloadTo(r,save.FileName);
    }
    async Task DownloadTo(Track track,string pc){
        if(working||!Connected||track==null||track!=Current)return;
        if(File.Exists(pc)){Status(Explain("exists-pc"),true);return;}
        string device=phone;
        working=true;Controls();
        Status("Descargando y verificando el archivo…");
        var progress=BeginProgress();
        var response=await Task.Run(()=>bridge.Run("copy",device,track.id,pc,progress));
        working=false;
        if(response.result=="copied")Status("Copia guardada y verificada en el ordenador.");
        else{
            if(response.error=="wrong-device"||response.error=="usb"||response.error=="interrupted"||response.error=="single-phone"||response.error=="no-phone")
                Disconnect();
            Status(Explain(response.error),true);
        }
        Controls();
    }
}
