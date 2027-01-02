// The destination picker and layout guide share the main WPF window.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

internal sealed partial class Trial {
    static readonly string[] StructureDetails={
        "Todas las fotos y los vídeos se guardan juntos en el destino.",
        "Cada año tiene una carpeta con los meses que contienen archivos.",
        "Cada mes tiene sus propias carpetas de fotos y vídeos.",
        "Las fotos van a «Fotos» y los vídeos a «Vídeos», sin agrupar por fecha."
    };
    static string StructureExample(int order){
        return new[]{"Destino  ›  IMG_001.jpg","Destino  ›  2026  ›  07  ›  IMG_001.jpg",
            "Destino  ›  2026  ›  07  ›  Fotos  ›  IMG_001.jpg","Destino  ›  Fotos  ›  IMG_001.jpg"}[order];
    }
    void ShowStructure(){
        var options=Part<StackPanel>("StructureList");options.Children.Clear();
        for(int i=0;i<layouts.Length;i++){
            int index=i;
            bool selected=draftOrder==i;
            var content=new StackPanel{Width=460};
            var label=new DockPanel();
            var mark=new TextBlock{Text=selected?"✓":"",Foreground=Accent,FontWeight=FontWeights.Bold};
            DockPanel.SetDock(mark,Dock.Right);label.Children.Add(mark);
            label.Children.Add(new TextBlock{Text=layouts[i],Foreground=selected?ColorBrush("#FF916E"):Brushes.White,
                FontSize=13,FontWeight=FontWeights.SemiBold});
            content.Children.Add(label);
            content.Children.Add(new TextBlock{Text=StructureDetails[i],FontWeight=FontWeights.Normal,
                FontSize=12,Foreground=ColorBrush("#D0CFD2"),Margin=new Thickness(0,2,0,2),TextWrapping=TextWrapping.Wrap});
            content.Children.Add(new TextBlock{Text=StructureExample(i),Foreground=ColorBrush("#FFAA89"),FontSize=12});
            var action=new Button{Content=content,Background=ColorBrush(selected?"#412A24":"#29292C"),
                Margin=new Thickness(0,0,0,5),Padding=new Thickness(10,9,10,9)};
            System.Windows.Automation.AutomationProperties.SetName(action,layouts[i]+" · "+StructureDetails[i]);
            action.Click+=delegate{draftOrder=index;ShowOrder();CloseFolders();B("Organize").Focus();};
            options.Children.Add(action);
        }
        Visible("Structure",true);
        Part<ScrollViewer>("StructureScroll").ScrollToHome();
        B("CloseStructure").Focus();
    }
    string browsing="";
    string defaultPlace="";
    readonly Stack<string> backList=new Stack<string>();
    CancellationTokenSource browseRequest;
    bool browsingBusy;
    TextBox Address{get{return Part<TextBox>("Address");}}
    ListBox Rows{get{return Part<ListBox>("DirectoryRows");}}
    bool OpenPanel(string name){return Part<UIElement>(name).Visibility==Visibility.Visible;}
    void BindFolders(){
        B("CloseStructure").Click+=delegate{CloseFolders();};
        B("PickFolder").Click+=delegate{ChooseDirectory();};
        foreach(string name in new[]{"CloseFolderPicker","CancelFolderPicker"})
            B(name).Click+=delegate{CloseFolders();B("PickFolder").Focus();};
        foreach(string name in new[]{"FolderPicker","Structure"})
            Part<Grid>(name).MouseLeftButtonDown+=delegate(object sender,MouseButtonEventArgs e){
                if(e.OriginalSource==sender)CloseFolders();
            };
        B("VisitFolder").Click+=delegate{Navigate(Address.Text);};
        B("FolderBack").Click+=delegate{BackDirectory();};
        B("FolderUp").Click+=delegate{UpDirectory();};
        B("UseDirectory").Click+=delegate{
            if(browsingBusy || !AddressMatches() || !CanSelect())return;
            SetDraftFolder(browsing);CloseFolders();B("PickFolder").Focus();
        };
        Address.TextChanged+=delegate{DirectoryControls();};
        Address.GotKeyboardFocus+=delegate{Address.SelectAll();};
        Rows.PreviewMouseLeftButtonUp+=delegate(object sender,MouseButtonEventArgs e){
            var row=ItemsControl.ContainerFromElement(Rows,e.OriginalSource as DependencyObject) as ListBoxItem;
            if(row!=null && row.Content as string==Rows.SelectedItem as string && row.IsMouseOver){
                e.Handled=true;OpenRow();
            }
        };
        Rows.KeyDown+=delegate(object sender,KeyEventArgs e){
            if(e.Key==Key.Enter){e.Handled=true;OpenRow();}
        };
        B("NewDirectory").Click+=delegate{
            Visible("NewDirectoryPanel",true);DirectoryControls();DirectoryMessage("");
            var input=Part<TextBox>("DirectoryInput");input.Text="";input.Focus();
        };
        B("CancelDirectory").Click+=delegate{Visible("NewDirectoryPanel",false);DirectoryControls();DirectoryMessage("");};
        B("MakeDirectory").Click+=delegate{MakeFolder();};
    }
    bool FolderKey(KeyEventArgs e){
        if(OpenPanel("Structure") && e.Key==Key.Escape){CloseFolders();e.Handled=true;return true;}
        if(!OpenPanel("FolderPicker"))return false;
        if(e.Key==Key.Escape){
            if(OpenPanel("NewDirectoryPanel")){Visible("NewDirectoryPanel",false);DirectoryControls();DirectoryMessage("");}
            else CloseFolders();
        }else if(e.Key==Key.Enter && Address.IsKeyboardFocusWithin)Navigate(Address.Text);
        else if(e.Key==Key.Enter && Part<TextBox>("DirectoryInput").IsKeyboardFocusWithin)MakeFolder();
        else if(e.SystemKey==Key.Up)UpDirectory();
        else if(e.SystemKey==Key.Left)BackDirectory();
        else if(e.Key==Key.L && Keyboard.Modifiers.HasFlag(ModifierKeys.Control)){Address.Focus();Address.SelectAll();}
        else return false;
        e.Handled=true;return true;
    }
    void CloseFolders(){
        if(browseRequest!=null){browseRequest.Cancel();browseRequest.Dispose();browseRequest=null;}
        Visible("Structure",false);Visible("FolderPicker",false);
        Visible("NewDirectoryPanel",false);Rows.ItemsSource=null;
        Part<StackPanel>("Places").Children.Clear();
        backList.Clear();browsing=defaultPlace="";browsingBusy=false;
    }
    void AddPlace(string label,string icon,string path){
        if(String.IsNullOrEmpty(path) || path.Length<3 || path[1]!=':')return;
        if(defaultPlace.Length==0)defaultPlace=path;
        var panel=new StackPanel{Orientation=Orientation.Horizontal,Width=140};
        panel.Children.Add(new TextBlock{Text=icon,FontFamily=new FontFamily("Segoe MDL2 Assets"),
            Foreground=ColorBrush("#E5B099"),FontSize=15,VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(0,0,10,0)});
        panel.Children.Add(new TextBlock{Text=label,MaxWidth=112,TextTrimming=TextTrimming.CharacterEllipsis,FontSize=12});
        var button=new Button{Content=panel,Padding=new Thickness(7,8,7,8),ToolTip=path,Tag=path,
            Background=Brushes.Transparent,Margin=new Thickness(0,1,0,1)};
        button.Click+=delegate{Navigate(path);};
        System.Windows.Automation.AutomationProperties.SetName(button,label);
        Part<StackPanel>("Places").Children.Add(button);
    }
    void PlaceHeading(string text){
        Part<StackPanel>("Places").Children.Add(new TextBlock{Text=text,Foreground=Quiet,
            Margin=new Thickness(10,7,0,6),FontSize=11,FontWeight=FontWeights.SemiBold});
    }
    void ChooseDirectory(){
        CloseFolders();
        Visible("FolderPicker",true);
        PlaceHeading("Accesos rápidos");
        AddPlace("Destino actual","\uE8B7",draftFolder);
#if ZV_TRIAL_TEST
        AddPlace("Imágenes","\uEB9F",Path.Combine(Directory.GetCurrentDirectory(),"Imágenes"));
        AddPlace("Vídeos","\uE714",Path.Combine(Directory.GetCurrentDirectory(),"Vídeos"));
        PlaceHeading("Este equipo");
        AddPlace("Disco local (C:)","\uEDA2",Directory.GetCurrentDirectory());
#else
        AddPlace("Imágenes","\uEB9F",Environment.GetFolderPath(Environment.SpecialFolder.MyPictures));
        AddPlace("Vídeos","\uE714",Environment.GetFolderPath(Environment.SpecialFolder.MyVideos));
        AddPlace("Escritorio","\uE7F4",Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory));
        AddPlace("Documentos","\uE8A5",Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments));
        PlaceHeading("Este equipo");
        foreach(var drive in DriveInfo.GetDrives()){
            try{
                if(drive.DriveType!=DriveType.Fixed || !drive.IsReady || drive.DriveFormat!="NTFS")continue;
                AddPlace("Disco local ("+drive.Name.Substring(0,2)+")","\uEDA2",drive.Name);
            }catch(IOException){}catch(UnauthorizedAccessException){}
        }
#endif
        Navigate(defaultPlace);B("CloseFolderPicker").Focus();
    }
    bool AddressMatches(){return String.Equals(Address.Text.Trim().Trim('"'),browsing,StringComparison.OrdinalIgnoreCase);}
    bool CanSelect(){return browsing.Length>3 && !OpenPanel("NewDirectoryPanel");}
    void DirectoryControls(){
        bool idle=!browsingBusy;
        B("FolderBack").IsEnabled=idle && backList.Count>0;
        B("FolderUp").IsEnabled=idle && browsing.Length>3;
        B("NewDirectory").IsEnabled=idle && browsing.Length>0 && AddressMatches();
        B("UseDirectory").IsEnabled=idle && CanSelect() && AddressMatches();
        B("VisitFolder").IsEnabled=idle;
        Rows.IsEnabled=idle;
    }
    void DirectoryMessage(string text){
        Visible("DirectoryWarning",text.Length>0);T("DirectoryWarning").Text=text;
    }
    static string LocalFolder(string text){
        string path=text.Trim().Trim('"').Replace('/','\\');
        if(path.Length<3 || !Char.IsLetter(path[0]) || path[1]!=':' || path[2]!='\\')
            throw new ArgumentException();
        var drive=new DriveInfo(path.Substring(0,3));
        if(drive.DriveType!=DriveType.Fixed || !drive.IsReady || drive.DriveFormat!="NTFS")throw new ArgumentException();
        path=Path.GetFullPath(path);
        if(path.Length>3)path=path.TrimEnd('\\');
#if ZV_TRIAL_TEST
        string fixture=Directory.GetCurrentDirectory();
        if(path!=fixture && !path.StartsWith(fixture+"\\",StringComparison.OrdinalIgnoreCase))throw new ArgumentException();
#endif
        for(var dir=new DirectoryInfo(path);dir!=null;dir=dir.Parent){
            var flags=File.GetAttributes(dir.FullName);
            if((flags&(FileAttributes.Directory|FileAttributes.ReparsePoint))!=FileAttributes.Directory)
                throw new ArgumentException();
        }
        return path;
    }
    void BackDirectory(){if(backList.Count>0 && !browsingBusy)Navigate(backList.Peek(),true);}
    void UpDirectory(){
        if(browsing.Length<=3 || browsingBusy)return;
        var parent=Directory.GetParent(browsing);
        if(parent!=null)Navigate(parent.FullName);
    }
    void OpenRow(){
        var row=Rows.SelectedItem as string;
        if(!browsingBusy && !String.IsNullOrEmpty(row))Navigate(Path.Combine(browsing,row));
    }
    async void Navigate(string path,bool back=false){
        if(!OpenPanel("FolderPicker"))return;
        if(browseRequest!=null){browseRequest.Cancel();browseRequest.Dispose();}
        var request=new CancellationTokenSource();
        browseRequest=request;
        var cancel=request.Token;
        DirectoryMessage("");Visible("NewDirectoryPanel",false);
        browsingBusy=true;DirectoryControls();
        T("DirectoryName").Text="Abriendo…";
        try{
            var result=await Task.Run(delegate{
                string full=LocalFolder(path);
                var dir=new DirectoryInfo(full);
                var dirs=new List<string>();
                foreach(var child in dir.EnumerateDirectories()){
                    cancel.ThrowIfCancellationRequested();
                    if((child.Attributes&(FileAttributes.ReparsePoint|FileAttributes.System|FileAttributes.Hidden))==0)
                        dirs.Add(child.Name);
                }
                dirs.Sort(StringComparer.CurrentCultureIgnoreCase);
                return new {Full=full,Title=dir.Name,Children=dirs,Free=new DriveInfo(Path.GetPathRoot(full)).AvailableFreeSpace};
            },cancel);
            if(request!=browseRequest)return;
            if(back)backList.Pop();
            else if(browsing.Length>0 && !String.Equals(result.Full,browsing,StringComparison.OrdinalIgnoreCase))backList.Push(browsing);
            browsing=result.Full;Address.Text=browsing;Address.CaretIndex=browsing.Length;
            T("DirectoryName").Text=result.Title;
            Rows.ItemsSource=result.Children;
            if(result.Children.Count>0)Rows.ScrollIntoView(result.Children[0]);
            Visible("NoFolders",result.Children.Count==0);
            T("NoFolders").Text="Esta carpeta no tiene subcarpetas visibles.";
            T("FolderSummary").Text=CanSelect()?"Destino   ›   "+result.Title:"Abre o crea una carpeta en este disco";
            T("DirectorySpace").Text=Space(result.Free)+" disponibles en el disco";
            foreach(var item in Part<StackPanel>("Places").Children.OfType<Button>())
                item.Background=String.Equals(item.Tag as string,browsing,StringComparison.OrdinalIgnoreCase)?
                    ColorBrush("#433029"):Brushes.Transparent;
        }catch(Exception e){
            if(request!=browseRequest)return;
            T("DirectoryName").Text=browsing.Length>0?new DirectoryInfo(browsing).Name:"Elige otro destino";
            DirectoryMessage(e is UnauthorizedAccessException?"Windows no permite abrir esta carpeta. Prueba otra ubicación.":
                e is ArgumentException?"Elige una carpeta de un disco local NTFS sin enlaces ni unidades de red.":
                "No se puede abrir esa carpeta. Comprueba la ruta y los permisos.");
            if(browsing.Length==0){Address.Text=path;T("FolderSummary").Text="";T("DirectorySpace").Text="";
                Visible("NoFolders",false);}
        }finally{
            if(request==browseRequest){browsingBusy=false;DirectoryControls();}
        }
    }
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern bool CreateDirectory(string path,IntPtr security);
    void MakeFolder(){
        if(!OpenPanel("FolderPicker") || browsingBusy || !AddressMatches() || browsing.Length==0)return;
        var name=Part<TextBox>("DirectoryInput").Text.Trim();
        if(name.Length==0 || name.EndsWith(".") || name.IndexOfAny(Path.GetInvalidFileNameChars())>=0 ||
            System.Text.RegularExpressions.Regex.IsMatch(name,@"^(CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|COM[1-9¹²³]|LPT[1-9¹²³]) *(\.|$)",
                System.Text.RegularExpressions.RegexOptions.IgnoreCase)){
            DirectoryMessage("Escribe un nombre de carpeta válido para Windows.");return;
        }
        try{
            string path=Path.Combine(LocalFolder(browsing),name);
            if(!CreateDirectory(path,IntPtr.Zero)){
                DirectoryMessage(Marshal.GetLastWin32Error()==183?"Ya existe una carpeta con ese nombre.":
                    "No se pudo crear la carpeta. Comprueba que tienes permiso para escribir aquí.");return;
            }
            Navigate(path);
        }catch{DirectoryMessage("La carpeta de destino ya no está disponible.");}
    }
}
