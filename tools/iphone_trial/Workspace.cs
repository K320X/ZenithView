// Profile setup, device arrival notifications, transfer modes and local history.
using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
internal sealed partial class Trial {
    Handset detected,savedModel,draftModel;
    string savedColor="",draftColor="",draftFolder="",savedName="";
    int savedOrder,draftOrder,battery,mode;
    long capacity,freeBytes;
    bool enabledAuto;
    string pendingProfile;
    readonly string[] layouts={"Una sola carpeta","Año / Mes","Año / Mes / Tipo","Fotos y vídeos"};
    // Persisted values predate the current menu order. Never reinterpret 3 or 4.
    static readonly int[] layoutIds={0,1,4,3};
    static string Space(long bytes){return (bytes/1000000000.0).ToString("0.#")+" GB";}
    string HardwareText(){
        string text=capacity>0?Space(freeBytes)+" libres de "+Space(capacity):"";
        if(battery>=0)text+=(text==""?"":"   ·   ")+"Batería al "+battery+" %";
        return text;
    }
    void BindWorkspace(){
        B("GoDashboard").Click+=delegate{NavigatePanel("Dashboard");};
        B("GoHistory").Click+=delegate{NavigatePanel("History");};
        B("GoGallery").Click+=delegate{NavigatePanel("Gallery");};
        B("GoSettings").Click+=delegate{
            if(page=="Welcome" || (page=="MusicPage" && !music.Connected && !music.Locked)){
                if(page=="MusicPage")Home();
                EditProfile(true);
            }else NavigatePanel("Settings");
        };
        B("Browse").Click+=delegate{ShowGallery();};
        B("Reload").Click+=delegate{ReloadGallery();};
        B("ReloadDashboard").Click+=delegate{ReloadGallery();};
        B("Save").Click+=delegate{SaveProfile();};
        B("CancelSettings").Click+=delegate{LeaveSettings();};
        BindFolders();
        B("ChooseModel").Click+=delegate{Choose("Modelo de iPhone",ShowModels,true);};
        B("Organize").Click+=delegate{ShowStructure();};
        B("Dismiss").Click+=delegate{CloseChoices();};
        Part<TextBox>("Query").TextChanged+=delegate{if(IsChoosing())ShowModels();};
        B("Sort").Click+=delegate{Choose("Ordenar por",SortOptions,false);};
        B("Filters").Click+=delegate{Choose("Filtrar la fototeca",FilterOptions,false);};
        B("Reset").Click+=delegate{stateFilter=0;kindFilter=monthFilter="";ResetTypes();Filter(0);};
        RoutedEventHandler select=delegate{
            if(streaming)interacted=true;
            foreach(var m in shown)if(m.Eligible)m.Chosen=true;
            UpdateChoice("");
        };
        RoutedEventHandler clear=delegate{foreach(var m in items)m.Chosen=false;UpdateChoice("");};
        B("ChooseAll").Click+=select;B("SelectRead").Click+=select;
        B("ClearSelection").Click+=clear;B("ClearRead").Click+=clear;
        B("OnlyNew").Click+=delegate{SetMode(0);};
        B("Restore").Click+=delegate{SetMode(1);};
        B("Full").Click+=delegate{SetMode(2);};
        B("StartBatch").Click+=delegate{Batch(mode);};
        Part<Grid>("Storage").SizeChanged+=delegate{StorageBar();};
        KeyboardNavigation.SetTabNavigation(Part<Grid>("Chooser"),KeyboardNavigationMode.Cycle);
        Part<Grid>("Chooser").MouseLeftButtonDown+=delegate(object sender,MouseButtonEventArgs e){
            if(e.OriginalSource==sender)CloseChoices();
        };
    }
    bool IsChoosing(){return Part<Grid>("Chooser").Visibility==Visibility.Visible;}
    void CloseChoices(){
        Visible("Chooser",false);Part<StackPanel>("Choices").Children.Clear();
        if(removalDialog){
            removalDialog=false;Part<Grid>("WorkspaceRoot").IsEnabled=true;
            view.Dispatcher.BeginInvoke(new Action(Pump),DispatcherPriority.Background);
        }
    }
    void Choose(string title,Action populate,bool search){
        CloseChoices();
        T("PickerTitle").Text=title;
        var q=Part<TextBox>("Query");q.Text="";Visible("Query",search);
        q.ToolTip="Escribe el modelo, año o número A del iPhone.";
        Visible("Chooser",true);populate();
        Part<ScrollViewer>("ChoicesScroll").ScrollToHome();
        if(search)q.Focus();else B("Dismiss").Focus();
    }
    void Heading(string label){
        Part<StackPanel>("Choices").Children.Add(new TextBlock{Text=label,Foreground=Quiet,
            Margin=new Thickness(9,12,0,6),FontSize=12});
    }
    void Option(string text,bool chosen,Action action){
        var b=new Button{Content=new TextBlock{Text=text,Width=307,TextTrimming=TextTrimming.CharacterEllipsis},
            Background=chosen?ColorBrush("#493029"):ColorBrush("#28282A"),Foreground=chosen?ColorBrush("#FF8C6C"):Brushes.White,
            Margin=new Thickness(0,1,0,2),Padding=new Thickness(9,9,9,9)};
        b.Click+=delegate{CloseChoices();action();};
        Part<StackPanel>("Choices").Children.Add(b);
    }
    void ShowModels(){
        Part<StackPanel>("Choices").Children.Clear();
        string term=Part<TextBox>("Query").Text.Trim();
        if(term.Length==0){
            Heading("Busca por modelo, año o número A");
            Option("Sin especificar",draftModel==null,delegate{ChoosePhone(null);});
        }
        int last=0;
        foreach(var entry in Catalog){
            var model=entry;
            if((entry.Name+" "+entry.Year+" "+String.Join(" ",entry.Codes)).IndexOf(term,StringComparison.OrdinalIgnoreCase)<0)continue;
            if(entry.Year!=last){last=entry.Year;Heading(last.ToString());}
            Option(entry.Name,entry==draftModel,delegate{ChoosePhone(model);});
        }
        if(last==0)Heading("Ningún modelo coincide.");
        Part<ScrollViewer>("ChoicesScroll").ScrollToHome();
    }
    void ChoosePhone(Handset model){
        if(model!=draftModel)draftColor="";
        draftModel=model;
        B("ChooseModel").Content=(model==null?"Elegir modelo":model.Name+"   ·   "+model.Year)+"     ⌄";
        T("ModelHint").Text=model==null?"Sin identificar por USB":detected==model?"Detectado por USB":"Elección manual";
        DrawColors();
    }
    void DrawColors(){
        var panel=Part<WrapPanel>("Colors");panel.Children.Clear();
        if(draftModel==null){
            panel.Children.Add(new TextBlock{Text="Elige un modelo para ver sus colores.",Foreground=Quiet,VerticalAlignment=VerticalAlignment.Center});
        }else foreach(string finish in new[]{""}.Concat(draftModel.Finishes)){
            string value=finish;
            var chip=new Border{BorderBrush=value==draftColor?Accent:Brushes.Transparent,BorderThickness=new Thickness(2),
                Width=31,Height=31,CornerRadius=new CornerRadius(17),Padding=new Thickness(3)};
            if(value=="")chip.Child=new TextBlock{Text="–",FontSize=14,HorizontalAlignment=HorizontalAlignment.Center,
                VerticalAlignment=VerticalAlignment.Center,Foreground=Quiet};
            else chip.Child=new System.Windows.Shapes.Ellipse{Fill=ColorBrush(Paint(value)),Stroke=ColorBrush("#66FFFFFF")};
            string name=value==""?"Sin especificar":value;
            var button=new Button{Padding=new Thickness(0),Margin=new Thickness(0,0,6,0),Content=chip,ToolTip=name,Background=Brushes.Transparent};
            System.Windows.Automation.AutomationProperties.SetName(button,name);
            button.Click+=delegate{draftColor=value;DrawColors();};
            panel.Children.Add(button);
        }
        T("FinishLabel").Text=draftColor==""?"Sin especificar":draftColor;
        DrawPhone(Part<Canvas>("Illustration"),draftModel,draftColor);
    }
    void Configure(string[] p){
        folderId=int.Parse(p[1]);savedName=Decode(p[2]);folder=Decode(p[3]);
        savedModel=Identify(Decode(p[4]));savedColor=Decode(p[5]);
        savedOrder=Array.IndexOf(layoutIds,int.Parse(p[6]));
        if(savedOrder<0)savedOrder=1;enabledAuto=p[7]=="1";configured=p[8]=="1";
        if(!configured)savedModel=detected;
        T("DeviceName").Text=savedName;T("DeviceName").ToolTip=savedName;
        T("AutoState").Text=enabledAuto?"Activa al conectar":"Desactivada";
        T("AutoState").Foreground=enabledAuto?ColorBrush("#67DBAC"):Quiet;
        DrawPhone(Part<Canvas>("MiniPhone"),savedModel,savedColor);
        DrawPhone(Part<Canvas>("OverviewPhone"),savedModel,savedColor);
        T("Where").Text=DisplayFolder(folder);T("Where").ToolTip=folder;
        if(saving){
            startupError=!ApplyStartup();
            if(streaming){
                saving=false;EditEnabled(true);
                if(startupError){startupError=false;Panel("Settings");StartupFailure(true);}
                else LeaveSettings();
                return;
            }
            saving=false;listing=true;Panel("Transfer");B("Action").IsEnabled=true;
            Visible("Progress",false);Visible("ShowFiles",false);
            Phase("Actualizando la fototeca","Consultando el historial de este destino.");
            T("Outcome").Text="";
        }
    }
    void EditEnabled(bool enabled){
        Part<Grid>("Settings").IsEnabled=enabled;
    }
    void EditProfile(bool localOnlySettings=false){
        EndDrag();completed=false;Panel("Settings");EditEnabled(true);
        if(!configured || localOnlySettings)
            foreach(var section in new[]{"Gallery","Dashboard","History","Settings"})B("Go"+section).IsEnabled=false;
        ReadStartup(localOnlySettings);
        if(localOnlySettings)return;
        T("ProfileTitle").Text=configured?"Ajustes":folderId==0?"Crear perfil":"Completar perfil";
        T("ProfileIntro").Text=configured?"Personaliza este iPhone y elige dónde guardar las próximas copias.":
            folderId==0?"Hemos detectado un iPhone nuevo. Guarda el perfil para abrir su fototeca.":
            "Hemos reconocido tu iPhone. Se conservan las copias y el historial de la carpeta anterior.";
        alias.Text=savedName;draftOrder=savedOrder;draftModel=savedModel;draftColor=savedColor;
        T("Hardware").Text=HardwareText();Visible("Hardware",T("Hardware").Text!="");
        Part<CheckBox>("Automatic").IsChecked=enabledAuto;
        ChoosePhone(draftModel);SetDraftFolder(folder);ShowOrder();
        B("Save").Content=configured?"Guardar cambios":"Guardar y continuar";
        T("FormNote").Foreground=Quiet;
        T("FormNote").Text="El nombre solo cambia en este PC. El modelo y el color son opcionales.";
    }
    static string DisplayFolder(string path){
        if(path=="")return "Carpeta local propia para este iPhone";
        var local=Path.Combine(ReaderPackage.Data,"Copias");
        if(String.Equals(Path.GetDirectoryName(path),local,StringComparison.OrdinalIgnoreCase))
            return "Carpeta local   ›   Copias   ›   "+Path.GetFileName(path);
        return path;
    }
    void SetDraftFolder(string path){
        if(path!=folder)Part<CheckBox>("Automatic").IsChecked=false;
        draftFolder=path;
        T("Target").Text=DisplayFolder(path);
        T("Target").ToolTip=path.Length>0?path:"Se crea en los datos locales de ZenithView.";
        if(path!=folder && folder!="")T("FormNote").Text="Las copias anteriores se quedan donde están. El nuevo destino tiene su propio historial.";
    }
    void ShowOrder(){
        B("Organize").Content=layouts[draftOrder]+"    ⌄";
        T("Example").Text=StructureExample(draftOrder);
        B("Organize").ToolTip=StructureDetails[draftOrder];
    }
    void SaveProfile(){
        if(removing)return;
        if(computerOnly){
            if(ApplyStartup())LeaveSettings();else StartupFailure(false);
            return;
        }
        string name=alias.Text.Trim();
        if(String.IsNullOrWhiteSpace(name)){T("FormNote").Text="Escribe un nombre para este iPhone.";alias.Focus();return;}
        if(reader==null || saving || copying)return;
        if(configured && name==savedName && draftModel==savedModel && draftColor==savedColor &&
            draftFolder==folder && draftOrder==savedOrder && (Part<CheckBox>("Automatic").IsChecked==true)==enabledAuto){
            if(ApplyStartup())LeaveSettings();else StartupFailure(false);
            return;
        }
        saving=true;EditEnabled(false);Panel("Settings");
        pendingProfile="SAVE "+Encode(name)+" "+Encode(draftModel==null?"":draftModel.Name)+" "+Encode(draftColor)+" "+
            Encode(draftFolder)+" "+layoutIds[draftOrder]+" "+(Part<CheckBox>("Automatic").IsChecked==true?1:0);
        if(!streaming)SendProfile();
        else T("FormNote").Text="Guardando ajustes…";
    }
    void SendProfile(){
        string command=pendingProfile;pendingProfile=null;
        Send(command);
    }
    bool UnsavedProfile(){
        return alias.Text.Trim()!=savedName || draftModel!=savedModel || draftColor!=savedColor ||
            draftFolder!=folder || draftOrder!=savedOrder || (Part<CheckBox>("Automatic").IsChecked==true)!=enabledAuto ||
            (Part<CheckBox>("StartWithWindows").IsChecked==true)!=(startupBefore!=WindowsStartup.Target.Off);
    }
    void AddEvent(long seconds,string name,long bytes){
        var when=new DateTime(1970,1,1,0,0,0,DateTimeKind.Utc).AddSeconds(seconds).ToLocalTime();
        Visible("NoEvents",false);
        var row=new DockPanel{Margin=new Thickness(10,11,10,11)};
        var right=new TextBlock{Text=Size(bytes)+"      "+when.ToString("dd MMM yyyy   HH:mm"),Foreground=Quiet,Margin=new Thickness(16,0,0,0)};
        DockPanel.SetDock(right,Dock.Right);row.Children.Add(right);
        row.Children.Add(new TextBlock{Text=name,ToolTip=name,TextTrimming=TextTrimming.CharacterEllipsis});
        Part<StackPanel>("Events").Children.Add(new Border{Background=ColorBrush("#212122"),CornerRadius=new CornerRadius(7),
            Margin=new Thickness(0,0,0,5),Child=row});
    }
    void ReloadGallery(){
        if((page!="Gallery" && page!="Dashboard") || reader==null || copying || saving || removing || listing ||
           IsChoosing() || OpenPanel("Overlay") || anchor>=0)return;
        Action reload=delegate{
            bool compare=strict.IsChecked==true;
            var carry=scanErrors==0?SaveTiles():null;
            Start();strict.IsChecked=compare;
            if(reader!=null && carry!=null)previousTiles=carry;
        };
        int n=items.Count(m=>m.Chosen);
        if(n==0){reload();return;}
        Choose("Actualizar la fototeca",delegate{
            Heading(n==1?"Hay un elemento marcado. Al actualizar se desmarcará.":
                "Se desmarcarán "+n.ToString("N0")+" elementos al actualizar.");
            Option("Conservar la selección y volver",false,delegate{});
            Option("Desmarcar y volver a leer el iPhone",true,reload);
        },false);
    }
    void ShowOverview(){EndDrag();completed=false;Panel("Dashboard");RefreshDashboard();}
    void ShowGallery(){
        EndDrag();completed=false;Panel("Gallery");
        if(streaming){ResizeTiles();UpdateChoice("");}
        else Filter(filter,true);
    }
    void CountGroup(string key,IEnumerable<Media> rows){
        T(key).Text=rows.Count().ToString("N0");
        T(key+"Bytes").Text=Size(rows.Sum(x=>x.Bytes));
    }
    void StorageBar(){
        Part<Border>("Used").Width=capacity>0?Part<Grid>("Storage").ActualWidth*(1.0-freeBytes/(double)capacity):0;
    }
    void RefreshDashboard(){
        T("OverviewModel").Text=savedName;
        T("DeviceInfo").Text=(savedModel==null?"iPhone":savedModel.Name)+(savedColor==""?"":"   ·   "+savedColor);
        T("FreeSpace").Text=HardwareText();Visible("Storage",capacity>0);StorageBar();
        B("ReloadDashboard").IsEnabled=!listing;
        if(listing && streaming){
            T("Library").Text=items.Count.ToString("N0");
            T("LibraryBytes").Text=Size(scanBytes);
            foreach(string k in new[]{"OnDisk","ToCheck"}){T(k).Text="—";T(k+"Bytes").Text="Pendiente";}
            T("DateRange").Text=(indexing?"Comprobando el historial":"Leyendo la fototeca")+"  ·  "+
                Amount(items.Count-scanMovies,"foto","fotos")+" y "+Amount(scanMovies,"vídeo","vídeos")+" por ahora.";
            Visible("DateRange",true);Visible("Unavailable",false);
            SetMode(mode);return;
        }
        CountGroup("Library",items);
        int films=items.Count(m=>m.Movie),photos=items.Count-films;
        string latest=items.Where(m=>m.Modified>0).Select(m=>m.Date).DefaultIfEmpty("").Max();
        DateTime date;
        string detail=photos.ToString("N0")+(photos==1?" foto":" fotos")+" y "+films.ToString("N0")+(films==1?" vídeo":" vídeos");
        if(DateTime.TryParseExact(latest,"yyyy-MM-dd",System.Globalization.CultureInfo.InvariantCulture,
            System.Globalization.DateTimeStyles.None,out date))detail+="   ·   Última modificación el "+date.ToString("dd MMM yyyy");
        T("DateRange").Text=detail+". Se cuentan los archivos que el iPhone muestra por USB.";
        T("Count").ToolTip=T("DateRange").Text;
        Visible("DateRange",items.Count>0);
        CountGroup("OnDisk",items.Where(m=>m.Match==Hint.Present || m.Match==Hint.Legacy));
        CountGroup("ToCheck",items.Where(m=>m.Eligible && m.Match!=Hint.Present && m.Match!=Hint.Missing));
        var unavailable=items.Count(m=>!m.Eligible);
        var missing=items.Count(m=>m.Match==Hint.Missing);
        string info=items.Count==0?"No se han encontrado fotos ni vídeos. Desbloquea el iPhone y vuelve a conectar.":
            (unavailable>0?unavailable+" no disponibles. ":"")+(missing>0?missing+" copias ausentes en el PC. ":"");
        if(scanErrors>0)info+="Lectura parcial. Vuelve a conectar para revisar los elementos pendientes.";
        T("Unavailable").Text=info;Visible("Unavailable",info.Length>0);
        SetMode(mode);
    }
    IEnumerable<Media> Candidates(int value){
        return items.Where(m=>m.Eligible && (value==0?m.Match!=Hint.Present:value==1?m.Match==Hint.Missing:true));
    }
    void SetMode(int value){
        mode=value;
        string[] ids={"OnlyNew","Restore","Full"};
        for(int i=0;i<ids.Length;++i){
            B(ids[i]).Background=i==value?ColorBrush("#513026"):ColorBrush("#303031");
            B(ids[i]).Foreground=i==value?ColorBrush("#FF9979"):Brushes.White;
        }
        if(listing && streaming){
            T("ModeNote").Text="Puedes preparar la selección en Fototeca. La copia estará disponible al terminar la lectura.";
            B("StartBatch").Content="Leyendo…";B("StartBatch").IsEnabled=false;
            return;
        }
        var batch=Candidates(value).ToList();
        T("ModeNote").Text=new[]{
            "Importa lo nuevo. Las copias que hayas borrado del PC no se restaurarán.",
            "Vuelve a copiar los archivos que faltan en este destino.",
            "Compara todos los archivos por USB y completa el destino. Conserva los archivos idénticos."}[value]+
            (batch.Count>0?"   "+batch.Count+" por revisar · "+Size(batch.Sum(m=>m.Bytes))+".":"");
        B("StartBatch").Content=batch.Count==0?"Nada pendiente":new[]{"Copiar nuevos","Recuperar archivos","Comprobar y copiar"}[value];
        B("StartBatch").IsEnabled=batch.Count>0;
    }
    bool Batch(int value){
        if(listing || streaming || copying || saving || removing)return false;
        var chosen=Candidates(value).ToList();
        if(chosen.Count==0)return false;
        foreach(var m in items)m.Chosen=false;
        foreach(var m in chosen)m.Chosen=true;
        BeginCopy(chosen,value==0?"NEW":value==1?"RESTORE":"COPY",true);
        return true;
    }

    // USB notifications only while Backup is open. No periodic scan or service.
    [StructLayout(LayoutKind.Sequential)]
    struct Notification {
        public int Size,Type,Reserved;
        public Guid Class;
        public short Name;
    }
    [DllImport("user32.dll",CharSet=CharSet.Unicode)]
    static extern IntPtr RegisterDeviceNotification(IntPtr hwnd,ref Notification filter,int flags);
    [DllImport("user32.dll")] static extern bool UnregisterDeviceNotification(IntPtr id);
    IntPtr registration;
    bool manuallyClosed;
    readonly DispatcherTimer arrival=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(1300)};
    void DisconnectPhone(){
        if(removing)return;
        if(page=="Settings" && streaming && UnsavedProfile()){
            Choose("Cambios sin guardar",delegate{
                Heading("Si detienes la lectura, se perderán los cambios de Ajustes.");
                Option("Seguir editando",true,delegate{});
                Option("Descartar y detener",false,delegate{arrival.Stop();manuallyClosed=true;Home();});
            },false);
            return;
        }
        arrival.Stop();manuallyClosed=true;Home();
    }
    void PhoneArrived(){
        arrival.Stop();
        if(closing || needsReplug || removing || removalResult)return;
        if(page=="Settings" && computerOnly){arrivalWhileEditing=true;return;}
        if(page=="MusicPage" && !music.Locked){music.Open();return;}
        if(!manuallyClosed && reader==null && (page=="Welcome" || page=="Transfer"))
            Start(window.WindowState==WindowState.Minimized?"--watch":"--arrival");
    }
    void PhoneRemoved(){
        arrivalWhileEditing=false;
        manuallyClosed=false;
        if(closing)return;
        ++usbEpoch;needsReplug=false;
        if(removing){StopRemoval();return;}
        if(page=="MusicPage"){music.Disconnect();return;}
        // A live inventory cannot survive a WPD removal. Invalidate its row
        // numbers before accepting another arrival, including during VIEW.
        // A transfer owns shutdown and reporting of its own partial results.
        if(reader!=null && !copying && !saving)Home();
    }
    void WatchUsb(){
        var handle=new WindowInteropHelper(window).Handle;
        var filter=new Notification{Size=Marshal.SizeOf(typeof(Notification)),Type=5,
            Class=new Guid("6ac27878-a6fa-4155-ba85-f98f491d4f33")};
        registration=RegisterDeviceNotification(handle,ref filter,0);
        HwndSource.FromHwnd(handle).AddHook(UsbMessage);
        arrival.Tick+=delegate{PhoneArrived();};
        if(registration==IntPtr.Zero){
            T("AutoState").Text="Avisos USB no disponibles";
            Part<CheckBox>("Automatic").IsEnabled=false;
        }
    }
    void UnwatchUsb(){arrival.Stop();if(registration!=IntPtr.Zero)UnregisterDeviceNotification(registration);}
    IntPtr UsbMessage(IntPtr hwnd,int message,IntPtr code,IntPtr data,ref bool handled){
        if(message!=0x219 || data==IntPtr.Zero || (code.ToInt32()!=0x8000 && code.ToInt32()!=0x8004))return IntPtr.Zero;
        int length=Marshal.ReadInt32(data);
        if(length<32 || length>32768 || Marshal.ReadInt32(data,4)!=5)return IntPtr.Zero;
        string path=Marshal.PtrToStringUni(IntPtr.Add(data,28),(length-28)/2);
        if(path==null || !path.StartsWith(@"\\?\USB#VID_05AC&",StringComparison.OrdinalIgnoreCase))return IntPtr.Zero;
        arrival.Stop();
        if(code.ToInt32()==0x8000)arrival.Start();
        else view.Dispatcher.BeginInvoke(new Action(PhoneRemoved));
        return IntPtr.Zero;
    }
}
