// Standalone WPF front end. The installed viewer never starts this program.
// All interaction with WPD belongs to a private child process.
using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using Path = System.IO.Path;
using Brush = System.Windows.Media.Brush;
using DrawingPath = System.Windows.Shapes.Path;

[assembly: System.Runtime.Versioning.TargetFramework(".NETFramework,Version=v4.8")]
[assembly: AssemblyTitle("ZenithView · Backup de iPhone")]
internal sealed partial class Trial {
    enum Hint { None, Present, Legacy, Compare, Missing }
    sealed class Media {
        public int Id,RemovalGroup;
        public Hint Match;
        public string Name,Kind,Date,SourceFolder;
        public int TileOrientation,HeaderMisses;
        public int OriginalPose;
        public uint OriginalWidth,OriginalHeight;
        public bool HeaderChecked,FromDetail,NeutralThumbnail;
        public long HeaderRetryAt;
        public long Bytes,Modified;
        public bool Eligible,Chosen,Requested,Removable;
        public bool CheckedShape,KnownShape,ScreenShape,WideShape,PossibleLive,ScreenTag;
        public int Misses;
        public long RetryAt;
        public bool Movie {get{return Kind=="MOV" || Kind=="MP4" || Kind=="M4V";}}
        public Button Tile;
        public TextBlock Tick;
        public Border Mark;
        public Image Picture;
        public Border Frame;
    }
    readonly List<Media> items=new List<Media>();
    readonly Window window;
    readonly Grid view;
    readonly WrapPanel tiles;
    readonly ScrollViewer scroll;
    readonly TextBox alias;
    readonly CheckBox strict;
    readonly DispatcherTimer timer=new DispatcherTimer();
    readonly Stopwatch silence=new Stopwatch();
    Process reader;
    Task readerClosed=Task.FromResult(true);
    int readerGeneration,usbEpoch,readerEpoch;
    bool needsReplug,closing;
    int filter,selectedCount,finished,existing,localOnly,skipped,activeId,folderId,passIndex;
    bool listing,copying,testingThumbs,completed,saving,configured,autoRun;
    long total,confirmed,written;
    string folder="",galleryNote="";
    const string Arrow="M12 0 V24 M3 15 L12 24 21 15 M0 30 H24";
    const string Tick="M0 12 L9 21 28 1";
    const string Cross="M1 1 L22 22 M22 1 L1 22";
    static readonly Brush Accent=ColorBrush("#FF491F"),Quiet=ColorBrush("#B9B9BD");
    T Part<T>(string name) where T:class{return (T)view.FindName(name);}
    TextBlock T(string name){return Part<TextBlock>(name);}
    Button B(string name){return Part<Button>(name);}
    void Visible(string name,bool value){
        Part<UIElement>(name).Visibility=value?Visibility.Visible:Visibility.Collapsed;
    }
    string page;
    void Panel(string name){
        page=name;
        bool active=configured && reader!=null && (!listing || streaming) && !copying && !saving && !removing && !autoRun;
        foreach(string area in new[]{"Gallery","Dashboard","History","Settings"}){
            var nav=B("Go"+area);
            nav.IsEnabled=active || (area=="Settings" && name=="Welcome");
            nav.Background=area==page?ColorBrush("#343435"):Brushes.Transparent;
            nav.Foreground=area==page?ColorBrush("#FF7A54"):Brushes.White;
        }
        Visible("ScanSidebar",streaming && page!="Gallery");
        Visible("CloseDevice",active && (streaming?page!="Gallery":page!="Settings"));
        B("CloseDevice").Content=streaming?"Detener lectura":"Desconectar";
        B("CloseDevice").IsEnabled=active;
        foreach(var element in new[]{"Welcome","Gallery","Transfer","Dashboard","History","Settings","MusicPage"})Visible(element,element==name);
        MusicNavigation();
    }
    static Brush ColorBrush(string color){
        Brush b=(Brush)new BrushConverter().ConvertFromString(color); b.Freeze(); return b;
    }
    static string Size(long bytes){
        if(bytes==0)return "0 B";
        if(bytes>=1073741824L)return (bytes/1073741824.0).ToString("0.#")+" GiB";
        return bytes>=1048576?(bytes/1048576.0).ToString("0.#")+" MiB":
            Math.Max(1L,(bytes+1023)/1024).ToString()+" KiB";
    }
    static string Decode(string text){return text=="-"?"":Encoding.Unicode.GetString(Hex(text));}
    static int Nibble(char c){
        if(c>='0' && c<='9')return c-'0';
        if(c>='a' && c<='f')return 10+c-'a';
        if(c>='A' && c<='F')return 10+c-'A';
        throw new FormatException();
    }
    static byte[] Hex(string code){
        if(code.Length%2!=0 || code.Length>1048576)throw new FormatException();
        byte[] buffer=new byte[code.Length/2];
        for(int i=0;i<buffer.Length;++i)
            buffer[i]=(byte)((Nibble(code[2*i])<<4)|Nibble(code[2*i+1]));
        return buffer;
    }
    static string Encode(string name){
        return name.Length==0?"-":BitConverter.ToString(Encoding.Unicode.GetBytes(name)).Replace("-","");
    }
    static Stream Resource(string name){return Assembly.GetExecutingAssembly().GetManifestResourceStream(name);}
    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr hwnd,int attr,ref int value,int size);
    Trial(bool startInMusic=false,bool watchOnly=false){
        using(var stream=Resource("View.xaml"))view=(Grid)XamlReader.Load(stream);
        using(var icon=Resource("zenith.ico")){
            var frames=new IconBitmapDecoder(icon,BitmapCreateOptions.PreservePixelFormat,BitmapCacheOption.OnLoad);
            Part<Image>("Logo").Source=frames.Frames.OrderBy(f=>Math.Abs(f.PixelWidth-64)).First();
        }
        window=new Window{Title="ZenithView · Backup de iPhone",Width=1040,Height=725,MinWidth=868,
            MinHeight=593,WindowStartupLocation=WindowStartupLocation.CenterScreen,Background=ColorBrush("#141414"),
            Content=view,Icon=Part<Image>("Logo").Source};
        window.SourceInitialized+=delegate{
            WatchUsb();
            int dark=1;
            DwmSetWindowAttribute(new WindowInteropHelper(window).Handle,20,ref dark,sizeof(int));
        };
        window.Closing+=async (sender,e)=>{
            if(e.Cancel || music.Locked)return;
            if(HoldForRemoval()){e.Cancel=true;return;}
            Release();
            if(readerClosed.IsCompleted)return;
            e.Cancel=true;
            if(closing)return;
            closing=true;
            timer.Stop();arrival.Stop();window.IsEnabled=false;
            window.Title="Terminando la lectura del iPhone…";
            await readerClosed;
            await Task.Yield();
            window.Close();
        };
        window.Closed+=delegate{timer.Stop();UnwatchUsb();Release();CloseDetail();};
        tiles=Part<WrapPanel>("Tiles");
        scroll=Part<ScrollViewer>("Scroll");
        alias=Part<TextBox>("Alias");
        strict=Part<CheckBox>("Strict");
        strict.Click+=delegate{UpdateChoice("");};
        B("StopScan").Click+=delegate{DisconnectPhone();};
        B("Connect").Click+=delegate{Start();};
        B("CloseDevice").Click+=delegate{DisconnectPhone();};
        B("Folder").Click+=delegate{OpenFolder();};
        B("ShowFiles").Click+=delegate{OpenFolder();};
        B("Action").Click+=delegate{
            if(removing){StopRemoval();return;}
            if(removalResult){Start("--setup");return;}
            if(completed && reader!=null){completed=false;Panel("Gallery");Filter(filter);}
            else if(copying || listing)Stop();else Home();
        };
        BindMeters();
        BindMusic();
        BindWorkspace();
        B("Copy").Click+=delegate{Copy();};
        B("Remove").Click+=delegate{AskRemoval();};
        B("ClosePreview").Click+=delegate{HidePreview();};
        BindPreview();
        Part<Grid>("Zoom").MouseEnter+=delegate{B("ClosePreview").Opacity=1;};
        Part<Grid>("Zoom").MouseLeave+=delegate{B("ClosePreview").Opacity=0;};
        Part<Grid>("Overlay").MouseLeftButtonDown+=delegate(object sender,MouseButtonEventArgs e){
            if(e.OriginalSource==sender)HidePreview();
        };
        KeyboardNavigation.SetTabNavigation(Part<Grid>("Overlay"),KeyboardNavigationMode.Cycle);
        B("All").Click+=delegate{Filter(0);};
        B("Photos").Click+=delegate{if(contentType==2)ResetTypes();Filter(1);};
        B("Movies").Click+=delegate{if(contentType==1 || contentType==3 || contentType==5)ResetTypes();Filter(2);};
        scroll.SizeChanged+=delegate{ResizeTiles();};
        scroll.ScrollChanged+=delegate(object sender,ScrollChangedEventArgs e){
            if(e.VerticalChange!=0 || e.ViewportHeightChange!=0)DelayOrientation();
            Realize();
        };
        tiles.PreviewMouseLeftButtonDown+=Down;
        tiles.PreviewMouseMove+=Move;
        tiles.PreviewMouseLeftButtonUp+=Up;
        tiles.LostMouseCapture+=delegate{anchor=-1;};
        window.PreviewKeyDown+=delegate(object sender,KeyEventArgs e){
            if(page=="MusicPage" || FolderKey(e))return;
            if(e.Key==Key.F5){ReloadGallery();e.Handled=true;return;}
            if(e.Key==Key.Escape && IsChoosing()){CloseChoices();e.Handled=true;return;}
            if(e.Key==Key.Escape && Part<Grid>("Overlay").Visibility==Visibility.Visible){
                HidePreview();e.Handled=true;return;
            }
            if(e.Key==Key.Escape && anchor>=0){
                foreach(var m in items)m.Chosen=before.Contains(m.Id);
                EndDrag();UpdateChoice("");e.Handled=true;
            }
        };
        timer.Interval=TimeSpan.FromMilliseconds(40);
        timer.Tick+=delegate{
            if(removing){WatchRemoval(silence.Elapsed.TotalSeconds);return;}
            if(streaming && !indexing && detailId<0 && silence.Elapsed.TotalSeconds>3)
                T("ScanLabel").Text="Esperando al iPhone…";
            if((listing || copying || testingThumbs || detailId>=0 || saving) && silence.Elapsed.TotalSeconds>(listing?90:45))Fail("timeout");
            if(anchor>=0)Drag(true);
            ApplyPendingRows();
            CheckVisibleThumbs();
        };
        timer.Start();Home();
#if !ZV_TRIAL_TEST
        window.Loaded+=delegate{
            if(reader!=null || page!="Welcome")return;
            if(startInMusic)OpenMusic();
            else if(watchOnly)Start("--auto");
            else Start("--setup");
        };
        window.StateChanged+=delegate{
            if(window.WindowState==WindowState.Minimized || closing || manuallyClosed)return;
            if(reader==null && page=="Welcome")Start("--setup");
        };
#endif
    }
    void OpenFolder(){
        if(folderId<=0 || !Directory.Exists(folder))return;
        try{Process.Start(new ProcessStartInfo(folder){UseShellExecute=true,Verb="open"});}
        catch{T("Where").Text=folder;}
    }
    void Home(){
        removalResult=false;
        startupError=false;
        if(page=="MusicPage")music.Disconnect();
        requestedPanel=null;
        Release();EndDrag();items.Clear();ResetGallery();HidePreview();CloseChoices();CloseFolders();
        finished=existing=localOnly=selectedCount=activeId=skipped=0;total=confirmed=written=0;
        listing=copying=testingThumbs=completed=saving=configured=autoRun=false;
        folderId=0;folder="";strict.IsChecked=false;
        Panel("Welcome");
        T("DeviceName").Text="iPhone";T("DeviceName").ToolTip=null;alias.Text="";
        T("Connection").Text="Sin conectar";T("Connection").ToolTip=null;Part<System.Windows.Shapes.Ellipse>("Dot").Fill=Quiet;
        T("AutoState").Text="Por dispositivo";T("AutoState").Foreground=Quiet;
        DrawPhone(Part<Canvas>("MiniPhone"),null,"");
        B("Action").IsEnabled=true;B("Action").Content="Detener";
        T("Headline").Text="Backup de iPhone";
        T("Explain").Text="Conecta un iPhone por USB y desbloquéalo. Si te pide permiso, acepta el acceso a las fotos o pulsa «Confiar».";
        B("Connect").Content="Conectar iPhone";
        Visible("ShowFiles",false);
    }
    async void Start(string mode="--interactive"){
        if(closing || removing)return;
        arrival.Stop();manuallyClosed=false;
        Home();silence.Restart();listing=true;Panel("Transfer");
        T("Connection").Text="Buscando…";
        Phase("Buscando el iPhone","Comprobando la conexión USB.");
        T("Outcome").Text="";
        Visible("Progress",false);
        try{
            var p=new Process();
            reader=p;readerEpoch=usbEpoch;
            p.StartInfo=new ProcessStartInfo{Arguments=mode+" --gallery",
                UseShellExecute=false,CreateNoWindow=true,WindowStyle=ProcessWindowStyle.Hidden,
                RedirectStandardOutput=true,RedirectStandardInput=true,StandardOutputEncoding=Encoding.ASCII
            };
            await readerClosed;
            if(reader!=p)return;
            if(needsReplug){Fail("lost-inventory");return;}
            silence.Restart();
            ReaderPackage.Start(p);
            ReadLines(p);
        }catch{Fail("start");}
    }
    // Backpressure keeps a long library from flooding the WPF dispatcher.
    void ReadLines(Process p){
            Task.Run(delegate{
                try{
                    var batch=new List<string>();
                    for(;;){
                        string data=p.StandardOutput.ReadLine();
                        if(data!=null)batch.Add(data);
                        if(data!=null && (data.StartsWith("ITEM ") || data.StartsWith("BADGE ")) && batch.Count<128)continue;
                        bool current=false;
                        view.Dispatcher.Invoke(new Action(delegate{
                            if(reader!=p)return;
                            try{
                                foreach(var row in batch){if(reader!=p)return;Receive(row);}
                                if(data==null && reader==p)Fail("reader");
                                current=reader==p;
                            }catch{Fail("protocol");}
                        }),DispatcherPriority.Background);
                        if(!current || data==null)return;
                        batch.Clear();
                    }
                }catch{
                    if(!view.Dispatcher.HasShutdownStarted)view.Dispatcher.BeginInvoke(new Action(delegate{if(reader==p)Fail("reader");}));
                }
            });
    }
    void Send(string command){
        // A selected library can be larger than the pipe buffer. Never wait for
        // a writer on the UI thread while the reader is returning a thumbnail.
        if(command.Length>1024){
            var p=reader;
            silence.Restart();
            System.Threading.Tasks.Task.Run(delegate{
                try{var data=Encoding.ASCII.GetBytes(command+"\n");p.StandardInput.BaseStream.Write(data,0,data.Length);}
                catch{view.Dispatcher.BeginInvoke(new Action(delegate{if(reader==p)Fail("disconnected");}));}
            });
            return;
        }
        try{
            var b=Encoding.ASCII.GetBytes(command+"\n");
            var input=reader.StandardInput.BaseStream;
            input.Write(b,0,b.Length);input.Flush();silence.Restart();
        }catch{Fail("disconnected");}
    }
    // EOF gives the worker time to release the current stream. Do not start
    // another session until this specific worker has actually exited.
    static bool FinishReader(Process p){
        try{
            // No one will consume further replies from this generation.
            // Wake a writer waiting on a full stdout pipe before waiting for EOF.
            try{p.StandardOutput.BaseStream.Close();}catch{}
            if(p.WaitForExit(4500))return true;
            p.Kill();p.WaitForExit(1000);
        }catch{}
        finally{p.Dispose();}
        return false;
    }
    async Task WaitForReader(Process p,int epoch){
        bool clean=await Task.Run(()=>FinishReader(p));
        if(!clean && usbEpoch==epoch)needsReplug=true;
    }
    void Release(){
        ++readerGeneration;
        detailId=-1;
        var p=reader;reader=null;
        if(p==null)return;
        try{
            p.StandardInput.Close();
            if(p.WaitForExit(30)){p.Dispose();return;}
            readerClosed=WaitForReader(p,readerEpoch);
        }catch{p.Dispose();}
    }
    void Phase(string heading,string detail){
        Part<DrawingPath>("StateMark").Data=Geometry.Parse(Arrow);
        Part<System.Windows.Shapes.Ellipse>("StateCircle").Fill=Accent;
        T("Phase").Text=heading;T("Detail").Text=detail;
    }
    void Stop(){Fail("stopped");}
    void Fail(string code){
        if(removing){FinishRemoval("uncertain");return;}
        bool wasCopy=copying,unsent=pendingProfile!=null,unconfirmed=saving;
        Release();HidePreview();EndDrag();items.Clear();ResetGallery();EditEnabled(true);
        T("Connection").ToolTip=null;
        listing=copying=testingThumbs=saving=false;
        string why;
        switch(code){
            case "missing":why="Windows no detecta un iPhone. Conéctalo con un cable USB de datos y desbloquéalo.";break;
            case "not-ready":why="Windows detecta el iPhone por USB, pero aún no permite leer las fotos. Desbloquéalo y acepta el acceso. Si persiste, vuelve a conectar el cable.";break;
            case "lost-inventory":why="Windows no pudo completar la lista de archivos. Desconecta el cable, espera cinco segundos y vuelve a conectar el iPhone desbloqueado.";break;
            case "multiple":why="Hay varios dispositivos Apple. Deja conectado solo el iPhone que quieras usar.";break;
            case "empty":case "locked":why="Desbloquea el iPhone y permite el acceso a las fotos. Si sigue vacío, vuelve a conectar el cable.";break;
            case "identity":case "wrong-device":why="No se ha podido confirmar la identidad del iPhone. Vuelve a conectar el mismo teléfono.";break;
            case "changed":why="El archivo o el teléfono ha cambiado durante la lectura. Vuelve a revisar la selección.";break;
            case "no-space":why="Falta espacio en el disco local. Deja libres el tamaño del archivo y 64 MiB adicionales.";break;
            case "wrong-destination":why="La carpeta de destino no está disponible o ha cambiado. Comprueba el destino antes de reintentar.";break;
            case "start":why="No se ha podido preparar el lector USB. Comprueba los permisos y el espacio disponible en este PC.";break;
            case "integrity":why="Las lecturas no coinciden. El elemento queda sin confirmar. Reintenta la copia con el teléfono desbloqueado.";break;
            case "timeout":why="El iPhone ha dejado de responder. Comprueba el cable y el desbloqueo del iPhone.";break;
            case "disconnected":why="Se ha interrumpido la conexión USB. Vuelve a conectar el mismo iPhone y selecciona de nuevo los archivos.";break;
            case "stopped":why=wasCopy?"Puedes volver a seleccionar los archivos para comprobar lo que quedó pendiente.":"Se ha cerrado la conexión.";break;
            case "local":why="No se ha podido abrir el historial o escribir en la carpeta local. Revisa los permisos y el espacio disponible.";break;
            default:why="No se ha completado la lectura. Comprueba el cable y los permisos del teléfono antes de reintentar.";break;
        }
        if(unsent)why+=" Los cambios de Ajustes no se guardaron.";
        else if(unconfirmed)why+=" No se pudo confirmar si se guardaron los ajustes.";
        completed=false;T("Connection").Text="Sin conectar";Part<System.Windows.Shapes.Ellipse>("Dot").Fill=Quiet;
        if(code=="not-ready" || code=="locked" || code=="empty" || code=="lost-inventory"){
            T("Connection").Text="Sin acceso a fotos";
            Part<System.Windows.Shapes.Ellipse>("Dot").Fill=ColorBrush("#FFB583");
        }
        CloseChoices();CloseFolders();
        if(!wasCopy){
            Panel("Welcome");T("Headline").Text=code=="missing"?"Conecta el iPhone":"Revisa la conexión";
            B("Connect").Content="Volver a conectar";T("Explain").Text=why;
        }else{
            Panel("Transfer");Phase(code=="stopped"?"Copia detenida":"Copia interrumpida",why);
            Part<DrawingPath>("StateMark").Data=Geometry.Parse(Cross);
            Visible("Progress",false);
            T("Outcome").Text=finished+" de "+selectedCount+" confirmados en esta sesión. Las copias verificadas se conservan.";
            B("Action").Content="Volver al inicio";
            Visible("ShowFiles",folderId>0 && Directory.Exists(folder) && code!="wrong-destination");
        }
        if(code=="wrong-destination")Visible("Folder",false);
    }
    int scanErrors;
    void Receive(string line){
        string[] p=line.Split(' ');
        silence.Restart();
        switch(p[0]){
        case "REVIEWED":case "REMOVE_CHECK":case "REMOVE_BUSY":case "REMOVE_ONE":case "REMOVE_OK":case "REMOVED":
            RemovalResponse(p);break;
        case "AUTOSTART":autoRun=true;break;
        case "IGNORED":Home();break;
        case "WAITUSB":
            T("Connection").Text="Preparando USB…";
            Phase("iPhone detectado","Esperando a que Windows permita leer la fototeca.");break;
        case "PHONE":
            detected=Identify(Decode(p[1]));
            capacity=long.Parse(p[2]);freeBytes=long.Parse(p[3]);battery=int.Parse(p[4]);
            T("Connection").Text="Conectado";Part<System.Windows.Shapes.Ellipse>("Dot").Fill=ColorBrush("#55D7A7");break;
        case "CONFIG":Configure(p);break;
        case "SETUP":listing=false;EditProfile();break;
        case "REJECTED":
            saving=false;listing=streaming;EditEnabled(true);
            Panel("Settings");
            T("FormNote").Text="Elige otra carpeta local NTFS. Esta no está disponible, ha cambiado o pertenece a otro iPhone.";
            T("FormNote").Foreground=ColorBrush("#FF997B");break;
        case "SCAN":
            if(!autoRun && !streaming)BeginGallery();
            if(streaming)ShowScan(int.Parse(p[2]));
            else Phase("Leyendo la fototeca",p[1]+" elementos encontrados en "+p[2]+" carpetas");
            break;
        case "SCANRETRY":
            resumeTilesAt=items.Count+4;
            T("ScanLabel").Text="Reintentando lectura USB…";break;
        case "PAGE":ArrivalPage(int.Parse(p[1]),int.Parse(p[2]));break;
        case "BROWSE":WhileListing(int.Parse(p[1]));break;
        case "COVERS":FirstThumbnails();break;
        case "INDEX":
            indexing=true;
            T("ScanSidebar").Text="Revisando el historial…";
            if(page=="Dashboard")RefreshDashboard();
            T("ScanLabel").Text="Comprobando el historial…";
            indexMeter.Set(0,items.Count,true);Visible("IndexProgress",streaming && items.Count>0);break;
        case "MATCH":
            if(streaming){
                int processed=int.Parse(p[1]);
                T("ScanLabel").Text="Historial  ·  "+processed.ToString("N0")+" de "+items.Count.ToString("N0");
                indexMeter.Set(processed,items.Count);
            }else if(!completed && !removing){
                Phase("Consultando el historial",p[1]+" de "+p[2]+" elementos revisados");
                Visible("Progress",true);copyMeter.Set(int.Parse(p[1]),int.Parse(p[2]));
            }
            break;
        case "HISTORY":Part<StackPanel>("Events").Children.Clear();Visible("NoEvents",true);break;
        case "EVENT":AddEvent(long.Parse(p[1]),Decode(p[2]),long.Parse(p[3]));break;
        case "ITEM":
            var m=new Media{Id=int.Parse(p[1]),Kind=p[2],Bytes=long.Parse(p[3]),Eligible=p[4]=="1",
                Name=Decode(p[5]),Match=(Hint)int.Parse(p[6]),Date=Decode(p[7]),Modified=long.Parse(p[8]),
                SourceFolder=p.Length>9?p[9]:null};
            if(m.Id!=items.Count)throw new FormatException();
            items.Add(m);
            RestoreTile(m);
            if(streaming){
                if(m.Movie)scanMovies++;
                scanBytes+=m.Bytes;
                if(InFilter(m))shown.Add(m);
                if(candidates!=null && BaseFilter(m) && Candidate(m))candidates.Add(m);
            }
            break;
        case "BADGE":
            var badge=items[int.Parse(p[1])];
            badge.Match=(Hint)int.Parse(p[2]);badge.Eligible=p[3]=="1";badge.PossibleLive=p.Length>4 && p[4]=="1";
            badge.Removable=p.Length>5 && p[5]=="1";
            badge.RemovalGroup=p.Length>6?int.Parse(p[6]):0;
            if(!badge.Eligible){
                images.Remove(badge.Id);
                if(badge.Picture!=null)badge.Picture.Source=null;
                if(badge.Tile!=null){badge.Tile.IsEnabled=false;badge.Tile.Opacity=.45;}
            }
            break;
        case "READY":
            Visible("Progress",false);
            previousTiles.Clear();
            if(p.Length>4 && !autoRun){
                int yes=int.Parse(p[3]),no=int.Parse(p[4]);
                T("Connection").ToolTip="La lectura y la copia nunca borran archivos.\n"+
                    "Permisos de borrado que comunica Windows\n"+yes.ToString("N0")+" permitidos   ·   "+
                    no.ToString("N0")+" denegados   ·   "+(items.Count-yes-no).ToString("N0")+" sin información";
            }
            scanErrors=int.Parse(p[2]);
            listing=false;
            galleryNote=scanErrors>0?"Lectura parcial. Faltan archivos o carpetas. Desbloquea el iPhone y pulsa Actualizar.":
                items.Any(x=>!x.Eligible)?"Hay elementos sin tamaño o sin identidad fiable. Se muestran atenuados.":
                "Pulsa en una foto para ampliarla o usa Ctrl y arrastra para seleccionar un bloque.";
            RefreshDashboard();
            if(completed){B("Action").IsEnabled=true;Panel("Transfer");break;}
            if(autoRun){
                if(items.Count==0 || scanErrors>0){Fail(items.Count==0?"empty":"reader");break;}
                if(!Batch(0)){Release();autoRun=false;Panel("Transfer");Phase("Sin archivos nuevos","No se ha escrito ningún archivo.");
                    B("Action").Content="Volver al inicio";T("Outcome").Text=T("Unavailable").Text;}
                break;
            }
            FinishGallery();
            if(pendingProfile!=null){
                // Saved during the final history check. The worker now accepts
                // ordinary commands, not a response to a listing checkpoint.
                SendProfile();break;
            }
            if(startupError){EditProfile();StartupFailure(true);}
            else ResumePanel();
            break;
        case "THUMB":case "SKIP":Thumb(p);break;
        case "ORIENT":ApplyOrientation(p);break;
        case "VIEWREAD":case "VIEWFILE":case "VIEWEND":DetailResponse(p);break;
        case "FOLDER":if(folderId!=int.Parse(p[1]))throw new FormatException();break;
        case "LOCAL":case "READ":case "COMPARE":
            activeId=int.Parse(p[1]);
            Phase(p[0]=="LOCAL"?"Comprobando la copia del PC":p[0]=="COMPARE"?"Comparando con el iPhone":"Leyendo desde el iPhone",
                  items[activeId].Name);
            passIndex=0;
            Progress(0,passIndex);break;
        case "CHECK":T("Phase").Text="Comprobando el destino";break;
        case "WRITE":
            T("Phase").Text="Copiando al PC";passIndex=1;Progress(0,passIndex);break;
        case "BYTES":Progress(long.Parse(p[1]),passIndex);break;
        case "VERIFY":T("Phase").Text="Verificando en el disco";break;
        case "OK":
            var file=items[int.Parse(p[1])];
            if(!file.Chosen || !copying)throw new FormatException();
            file.Chosen=false;
            finished++;confirmed+=file.Bytes;
            if(p[2]=="0")written+=file.Bytes;
            else if(p[2]=="3")skipped++;
            else{existing++;if(p[2]=="2")localOnly++;}
            Progress(0,0);break;
        case "DONE":
            if(!copying || finished!=selectedCount || total!=confirmed || folderId==0)throw new FormatException();
            copying=false;completed=true;
            if(autoRun){Release();autoRun=false;}
            else listing=true;
            bool allHere=existing==finished;
            int added=finished-existing-skipped;
            string title=allHere?(finished==1?"Ya estaba en el PC":"Ya estaban en el PC"):
                added==0?"Sin archivos nuevos":"Copia verificada";
            string details=added==0?"No se ha vuelto a copiar ningún archivo.":
                added==1?"Se ha guardado un archivo nuevo.":"Se han guardado "+added+" archivos nuevos.";
            if(skipped>0)details+=" Se han respetado "+skipped+" entradas del historial sin restaurarlas.";
            if(localOnly==finished)details+=" Se comprobó el contenido en el disco sin volver a leerlo por USB.";
            else if(allHere && localOnly==0)details+=" El contenido coincide con el del iPhone.";
            if(p.Length>1 && p[1]=="1")details+=" La próxima vez se repetirá la comparación por USB.";
            if(batchCopy && items.Any(x=>!x.Eligible))details+=" Quedan archivos no disponibles.";
            if(scanErrors>0)details+=" La lectura de la fototeca fue parcial.";
            Phase(title,details);
            Part<DrawingPath>("StateMark").Data=Geometry.Parse(Tick);
            Visible("Progress",false);
            T("Outcome").Text=added+(added==1?" nuevo":" nuevos")+"  ·  "+existing+
                (existing==1?" ya presente":" ya presentes")+"  ·  "+Size(written)+" copiados";
            B("Action").Content=reader==null?"Volver al inicio":"Volver a la fototeca";
            B("Action").IsEnabled=!listing;Visible("ShowFiles",true);
            if(reader==null)T("Connection").Text="Sesión finalizada";
            break;
        case "ERROR":Fail(p[1]);break;
        default:throw new FormatException();
        }
    }
    void Progress(long bytes,int pass){
        long current=bytes;
        if(pass!=0)current+=items[activeId].Bytes;
        double fraction=(2.0*confirmed+current)/(2.0*Math.Max(1L,total));
        copyMeter.Set(Math.Max(copyMeter.Target,finished==selectedCount?1:Math.Min(.99,fraction)),1);
        T("Outcome").Text=finished+" de "+selectedCount+" procesados  ·  "+Size(total)+" en la selección";
    }
    bool batchCopy;
    void Copy(){
        if(items.Any(m=>m.Chosen && !InFilter(m)))return;
        BeginCopy(items.Where(m=>m.Chosen && m.Eligible).ToList(),strict.IsChecked==true?"COPY":"FAST",false);
    }
    void BeginCopy(List<Media> chosen,string command,bool batch){
        if(listing || copying || saving || removing || reader==null || chosen.Count==0 || detailId>=0 || preview!=null)return;
        EndDrag();preview=null;completed=false;batchCopy=batch;
        finished=existing=localOnly=skipped=0;confirmed=written=0;
        selectedCount=chosen.Count;total=chosen.Sum(m=>m.Bytes);
        copyMeter.Set(0,1,true);
        copying=true;Panel("Transfer");Visible("Progress",true);Visible("ShowFiles",false);
        Phase(command=="NEW"?"Buscando archivos nuevos":"Revisando la selección","Comprobando el destino y el historial.");
        Progress(0,0);
        B("Action").Content="Detener";B("Action").IsEnabled=true;
        Send(command+" - "+String.Join(" ",chosen.Select(m=>m.Id.ToString())));
    }
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr hwnd);
    [DllImport("user32.dll")] static extern bool ShowWindowAsync(IntPtr hwnd,int cmd);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr hwnd);
    static void ActivateBackup(){
        // The portable welcome and the desktop shortcut share one USB owner.
        using(var here=Process.GetCurrentProcess()){
            foreach(var p in Process.GetProcessesByName(here.ProcessName))using(p)try{
                if(p.Id==here.Id || p.SessionId!=here.SessionId)continue;
                var hwnd=p.MainWindowHandle;
                if(hwnd==IntPtr.Zero)continue;
                if(IsIconic(hwnd))ShowWindowAsync(hwnd,9);
                SetForegroundWindow(hwnd);
                return;
            }catch(InvalidOperationException){}catch(System.ComponentModel.Win32Exception){}
        }
    }
    [STAThread] static int Main(string[] args){
        CultureInfo.CurrentCulture=CultureInfo.GetCultureInfo("es-ES");
        var app=new Application();
        bool minimized=args.Length==1 && args[0]==WindowsStartup.Argument;
        using(var mutex=new Mutex(false,"Local\\ZenithViewIPhoneTrial"+GetSuffix())){
            try{if(!mutex.WaitOne(0)){if(!minimized)ActivateBackup();return 0;}}catch(AbandonedMutexException){}
            var ui=new Trial(args.Length==1 && args[0]=="--music",minimized);
            if(minimized)ui.window.WindowState=WindowState.Minimized;
#if ZV_TRIAL_TEST
            if(args.Length!=1 || !File.Exists("trial.marker"))return 3;
            app.ShutdownMode=ShutdownMode.OnExplicitShutdown;
            ui.view.Dispatcher.BeginInvoke(new Action(delegate{ui.Verify(args[0]);}));
            return app.Run();
#else
            return app.Run(ui.window);
#endif
        }
    }
    static string GetSuffix(){
#if ZV_TRIAL_TEST
        return ".Test."+Process.GetCurrentProcess().Id;
#else
        return "";
#endif
    }
}
