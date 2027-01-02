// Compiled only with the synthetic reader and guarded scratch directory.
// Renders this application's visual tree, never the Windows desktop.
using System;
using System.IO;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Threading.Tasks;
internal sealed partial class Trial {
    void Check(bool ok,string detail){if(!ok)throw new Exception(detail);}
    void CheckGrid(){
        sort=1;Filter(0);view.UpdateLayout();
        var first=items[0].Tile.TranslatePoint(new Point(),tiles);
        var same=items[columns-1].Tile.TranslatePoint(new Point(),tiles);
        var next=items[columns].Tile.TranslatePoint(new Point(),tiles);
        Check(first.Y==same.Y && same.X>first.X && next.Y>first.Y && first.X==next.X,"column mismatch");
        foreach(var m in items)m.Chosen=false;
        shown=items.ToList();
        before.Clear();anchor=0;DragTo(1,1);
        Check(items.Where(m=>m.Chosen).Select(m=>m.Id).SequenceEqual(new[]{0,1,columns,columns+1}),"drag");
        items[1].Chosen=false;items[2].Chosen=true;
        before=new System.Collections.Generic.HashSet<int>(items.Where(m=>m.Chosen).Select(m=>m.Id));
        DragTo(1,1);
        Check(items.Count(m=>m.Chosen)==1 && items[2].Chosen,"erase and retain excluded area");
        DragTo(0,0);
        Check(items.Count(m=>m.Chosen)==3 && !items[0].Chosen && !items[1].Chosen,"reverse drag");
        EndDrag();
        foreach(var m in items)m.Chosen=false;
        UpdateChoice("");
    }
    void Draw(string dir,string name,int width,int height){
        view.Measure(new Size(width,height));
        view.Arrange(new Rect(0,0,width,height));view.UpdateLayout();
        var bitmap=new RenderTargetBitmap(width,height,96,96,PixelFormats.Pbgra32);
        bitmap.Render(view);
        var encoder=new PngBitmapEncoder();encoder.Frames.Add(BitmapFrame.Create(bitmap));
        using(var file=File.Create(System.IO.Path.Combine(dir,name+".png")))encoder.Save(file);
    }
    void DrawHelp(string dir){
        var host=Part<Grid>("CompareHelp");
        var info=Part<Border>("UsbInfo");
        var tip=(ToolTip)host.ToolTip;
        Check(info.IsVisible || info.Visibility==Visibility.Visible,"USB information icon");
        Check(ToolTipService.GetInitialShowDelay(host)<500 && tip!=null && tip.Template!=null,"USB help");
        tip.Measure(new Size(330,260));
        tip.Arrange(new Rect(tip.DesiredSize));tip.UpdateLayout();
        var bitmap=new RenderTargetBitmap(360,216,96,96,PixelFormats.Pbgra32);
        var visual=new DrawingVisual();
        using(var dc=visual.RenderOpen()){
            dc.DrawRectangle(ColorBrush("#141414"),null,new Rect(0,0,360,216));
            dc.DrawRectangle(new VisualBrush(host),null,new Rect(91,177,host.ActualWidth,host.ActualHeight));
            dc.DrawRectangle(new VisualBrush(tip),null,new Rect(new Point((360-tip.ActualWidth)/2,166-tip.ActualHeight),tip.RenderSize));
        }
        bitmap.Render(visual);
        var encoder=new PngBitmapEncoder();encoder.Frames.Add(BitmapFrame.Create(bitmap));
        using(var file=File.Create(System.IO.Path.Combine(dir,"ayuda-usb.png")))encoder.Save(file);
    }
    async Task WaitUntil(Func<bool> ready){
        for(int i=0;i<150 && !ready();i++)await Task.Delay(60);
        Check(ready(),"timeout "+T("Detail").Text);
    }
    void Press(string name){
        var b=B(name);
        Check(b.IsEnabled && b.Visibility==Visibility.Visible,"disabled "+name);
        b.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
    }
    async Task CheckFolders(string dir){
        string root=Directory.GetCurrentDirectory();
        string pictures=Path.Combine(root,"Imágenes");
        foreach(string label in new[]{"2026","Álbum familiar","Cámara","Excursiones","Fototeca","Viajes"})
            Directory.CreateDirectory(Path.Combine(pictures,label));
        Directory.CreateDirectory(Path.Combine(root,"Vídeos"));
        Press("PickFolder");await WaitUntil(()=>!browsingBusy);
        Check(browsing==pictures && Rows.Items.Count==6 && B("UseDirectory").IsEnabled,"directory load");

        Draw(dir,"destino",995,665);
        Address.Text=browsing;
        Rows.SelectedItem="Fototeca";OpenRow();await WaitUntil(()=>!browsingBusy);
        Check(browsing==Path.Combine(pictures,"Fototeca"),"navigate child");
        Press("NewDirectory");
        Part<TextBox>("DirectoryInput").Text="..";Press("MakeDirectory");
        Check(OpenPanel("DirectoryWarning"),"reject relative");
        Part<TextBox>("DirectoryInput").Text="Fotos nuevas";Press("MakeDirectory");await WaitUntil(()=>!browsingBusy);
        Check(browsing.EndsWith("Fotos nuevas") && Directory.Exists(browsing),"create directory");
        Press("FolderUp");await WaitUntil(()=>!browsingBusy);
        Press("FolderBack");await WaitUntil(()=>!browsingBusy);
        Check(browsing.EndsWith("Fotos nuevas"),"back");
        Address.Text=@"\\invalid\share";Press("VisitFolder");await WaitUntil(()=>!browsingBusy);
        Check(OpenPanel("DirectoryWarning") && !B("UseDirectory").IsEnabled,"refuse remote");
        Address.Text=pictures;Press("VisitFolder");await WaitUntil(()=>!browsingBusy);
        Press("UseDirectory");Check(draftFolder==pictures && folder=="","change draft only");
        Press("PickFolder");await WaitUntil(()=>!browsingBusy);Press("FolderUp");await WaitUntil(()=>!browsingBusy);
        Press("CancelFolderPicker");Check(draftFolder==pictures && !OpenPanel("FolderPicker"),"cancel browse");
        SetDraftFolder("");Press("Organize");
        Check(Part<StackPanel>("StructureList").Children.Count==4 && layouts[2]=="Año / Mes / Tipo" && layouts[3]=="Fotos y vídeos","organization choices");
        Draw(dir,"estructura",995,665);Draw(dir,"estructura-min",845,535);
        var button=(Button)Part<StackPanel>("StructureList").Children[2];
        button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(draftOrder==2 && layoutIds[draftOrder]==4 && T("Example").Text.Contains("Fotos") && savedOrder==0,"structure preview");
        draftOrder=0;ShowOrder();
    }
    static void SampleJpegs(){
        for(int i=0;i<8;i++){
            // Synthetic cards only. No desktop capture and no real photographs.
            var visual=new DrawingVisual();
            var skies=new[]{"#5C88A4","#E28F54","#89688C","#B7886A","#82A991","#6592CE","#C57380","#73778C"};
            using(var dc=visual.RenderOpen()){
                dc.DrawRectangle(new LinearGradientBrush(((SolidColorBrush)ColorBrush(skies[i])).Color,
                    Color.FromRgb(255,215,164),90),null,new Rect(0,0,240,180));
                dc.DrawEllipse(ColorBrush("#FFF1BB"),null,new Point(44+i*22,55+i%3*12),17,17);
                for(int k=0;k<3;k++){
                    var shape=new StreamGeometry();
                    using(var ctx=shape.Open()){
                        ctx.BeginFigure(new Point(0,180),true,true);
                        for(int x=0;x<=240;x+=4)ctx.LineTo(new Point(x,95+k*29+19*Math.Sin(x*.034+i*2+k)
                            +8*Math.Cos(x*.067+k)),false,false);
                        ctx.LineTo(new Point(240,180),false,false);
                    }
                    dc.DrawGeometry(ColorBrush(new[]{"#8D534B61","#D5323F52","#FF172834"}[k]),null,shape);
                }
            }
            var pic=new RenderTargetBitmap(240,180,96,96,PixelFormats.Pbgra32);
            pic.Render(visual);var encoder=new JpegBitmapEncoder();encoder.Frames.Add(TestFrame(pic,1));
            using(var output=File.Create("thumb-"+i+".jpg"))encoder.Save(output);
        }
    }
    async Task CheckReload(string dir){
        Check(B("ChooseAll").Visibility==Visibility.Visible && B("ClearSelection").Visibility==Visibility.Collapsed,"none selected");
        Toggle(items[0]);
        Check(B("ChooseAll").Visibility==Visibility.Visible && B("ClearSelection").Visibility==Visibility.Visible,"mixed buttons");
        Press("Reload");Check(IsChoosing(),"refresh confirmation");Press("Dismiss");
        Check(items[0].Chosen,"refresh cancellation");
        Press("ChooseAll");Check(B("ChooseAll").Visibility==Visibility.Collapsed && B("ClearSelection").Visibility==Visibility.Visible,"all selected");
        Press("ClearSelection");
        var oldTiles=images.Values.ToList();
        File.WriteAllText("slow-list","");SampleJpegs();Press("Reload");
        await WaitUntil(()=>streaming && items.Count>=16);
        Check(listing && OpenPanel("ScanStatus") && !B("Copy").IsEnabled && items.Count<157,"progressive gallery");
        Check(images.Count>0 && !testingThumbs && orienting<0,
            "first thumbnails arrive while listing, without opening original headers");
        Preview(items[0]);
        Check(requestDetail && detailId<0,"queue an explicit click during listing");
        Press("CancelView");
        Check(!requestDetail && preview==null,"cancel pending preview");
        int movies=items.Count(m=>m.Movie),totalRead=items.Count;
        Check(T("ScanTotal").Text==totalRead+" archivos" && T("ScanDetail").Text.Contains(movies+" vídeos") &&
            T("ScanDetail").Text.Contains((totalRead-movies)+" fotos") && !OpenPanel("FilterCount"),"live file counts");
        Press("Movies");Receive("SCAN "+totalRead+" 4");
        Check(shown.Count==movies && T("ScanTotal").Text==totalRead+" archivos" &&
            T("ScanDetail").Text.Contains("4 carpetas"),"unfiltered reading progress");
        Press("All");
        Toggle(items[0]);Toggle(items[12]);
        Check(!B("Copy").IsEnabled && shown[0]==items[0],"listing forbids copying");
        Draw(dir,"leyendo",995,665);
        await WaitUntil(()=>!listing);
        Check(images.Values.Count(x=>!oldTiles.Contains(x))>=4,"first safe thumbnail batch before ready");
        Check(items.Count==157 && items[0].Chosen && !items[12].Chosen && shown[0]==items[0] &&
            !OpenPanel("ScanStatus") && OpenPanel("FilterCount") && B("Copy").IsEnabled,"preserve order and recheck conflicts");
        Draw(dir,"terminada",995,665);
        Press("ClearSelection");Press("Reload");
        await WaitUntil(()=>streaming && items.Count>=4);
        Press("StopScan");Check(page=="Welcome" && reader==null && items.Count==0,"stop provisional list");
        File.Delete("slow-list");
        for(int i=0;i<8;i++)File.Delete("thumb-"+i+".jpg");
        Press("Connect");await WaitUntil(()=>!listing);sort=1;Filter(0);view.UpdateLayout();
    }
    void CheckStartup(string dir){
        var link=WindowsStartup.Shortcut;
        Check(window.Title=="Zenith Backup" && Path.GetFileName(link)=="Zenith Backup.lnk","Backup identity");
        Check(Path.GetDirectoryName(link)==Path.GetFullPath("StartupSandbox") && !File.Exists(link),"sandbox startup only");
        Press("GoSettings");
        var box=Part<CheckBox>("StartWithWindows");
        Check(computerOnly && !OpenPanel("ProfileOptions") && box.IsEnabled && box.IsChecked==false,"offline opt-in");
        box.IsChecked=true;Press("CancelSettings");
        Check(!File.Exists(link),"cancel startup");
        Press("GoSettings");box.IsChecked=true;Press("Save");
        Check(page=="Welcome" && WindowsStartup.State()==WindowsStartup.Target.Here && reader==null,"owned minimized shortcut without USB");
        Press("GoSettings");Check(box.IsChecked==true,"remember Windows setting");
        Draw(dir,"inicio-windows",995,665);
        box.IsChecked=false;Press("Save");
        Check(!File.Exists(link),"remove own shortcut");
        WindowsStartup.OtherCopy();Press("GoSettings");
        Check(box.IsChecked==true && startupBefore==WindowsStartup.Target.OtherCopy,"portable moved");
        Press("Save");Check(WindowsStartup.State()==WindowsStartup.Target.Here,"rebind moved copy");
        WindowsStartup.OtherCopy();Press("GoSettings");box.IsChecked=false;Press("Save");
        Check(!File.Exists(link),"disable moved copy");
        File.WriteAllText(link,"unrelated");
        Press("GoSettings");Press("Save");
        Check(File.ReadAllText(link)=="unrelated","leave conflicting file alone");
        File.Delete(link);
        Console.WriteLine("OK startup: isolated shortcut, disabled by default, cancel, save, reopen, disable and collision");
    }
    async void Verify(string dir){
        try{
            string worker;
            using(var pinned=ReaderPackage.Pin())worker=pinned.Name;
            Check(worker.StartsWith(Path.GetFullPath("ZenithView-iPhone")+Path.DirectorySeparatorChar),"isolated worker");
            using(var file=File.OpenWrite(worker))file.WriteByte(0);
            bool refused=false;
            try{using(ReaderPackage.Pin()){} }catch(IOException){refused=true;}
            Check(refused,"tampered reader must not run");
            File.Delete(worker);
            Console.WriteLine("OK embedded backup reader: pinned resource, modified worker refused");
            Draw(dir,"inicio",934,630);Draw(dir,"pequena",802,514);
            CheckStartup(dir);
            await CheckMusic(dir);
            Press("Connect");await WaitUntil(()=>!listing);
            Check(page=="Settings" && !configured && alias.Text=="iPhone de prueba" && detected==null &&
                items.Count==0 && !enabledAuto,"first use "+T("Explain").Text);
            Draw(dir,"perfil",995,665);
            await CheckFolders(dir);
            Press("ChooseModel");Part<TextBox>("Query").Text="A3101";
            Check(Part<StackPanel>("Choices").Children.Count==2,"A number");
            CloseChoices();
            Check(Catalog.Length==55 && Identify("Apple iPhone")==null && Identify("Apple iPhone 15 Pro")==Identify("A3101") &&
                  Catalog.SelectMany(x=>x.Codes).Distinct().Count()==Catalog.Sum(x=>x.Codes.Length),"model detection");
            foreach(var model in Catalog)foreach(var color in model.Finishes)Check(Paint(color)!="#66666E","finish "+color);
            ChoosePhone(Identify("iPhone 15 Pro"));draftColor="Titanio azul";DrawColors();alias.Text="Muestra";
            Draw(dir,"configurado",995,665);Draw(dir,"perfil-min",844,535);
            Press("Save");await WaitUntil(()=>!saving && !listing);
            Check(items.Count==157 && configured && !enabledAuto && savedColor=="Titanio azul","listing "+T("Explain").Text);
            Check(items[100].Kind=="GIF" && items[101].Kind=="WebP" && items[100].Eligible && items[101].Eligible,"GIF and WebP");
            sort=1;Filter(0);
            Draw(dir,"galeria",934,630);
            CheckGrid();
            await WaitUntil(()=>items[0].Requested);
            Check(realized.Count<items.Count && realized.Count>columns,"virtualization");
            Preview(items[0]);await WaitUntil(()=>T("ViewTitle").Text=="Vista previa no disponible");
            Check(preview==items[0] && items.All(x=>!x.Chosen),"invalid image fallback");
            Press("CancelView");await WaitUntil(()=>detailId<0 && !testingThumbs);
            Check(!realized.Any(x=>x.Picture.Source!=null),"thumb fallback");
            scroll.ScrollToEnd();view.UpdateLayout();await Task.Delay(150);
            Check(realized.Last()==shown.Last() && items[0].Tile==null,"scroll end");
            scroll.ScrollToHome();view.UpdateLayout();await Task.Delay(150);
            Check(realized.First()==shown.First(),"scroll home");
            using(var jpeg=new MemoryStream()){
                var art=BitmapSource.Create(120,80,96,96,PixelFormats.Bgr24,null,
                    Enumerable.Range(0,120*80*3).Select(i=>(byte)(i*11)).ToArray(),360);
                var encoder=new JpegBitmapEncoder();
                encoder.Frames.Add(BitmapFrame.Create(art));encoder.Save(jpeg);
                Receive("THUMB 1 "+BitConverter.ToString(jpeg.ToArray()).Replace("-",""));
            }
            Draw(dir,"imagen",934,630);Preview(items[1]);
            Check(Part<Grid>("Overlay").Visibility==Visibility.Visible && items.All(x=>!x.Chosen),"preview opened without selecting");
            Press("ClosePreview");
            Check(Part<Grid>("Overlay").Visibility==Visibility.Collapsed,"closed preview");
            await WaitUntil(()=>detailId<0);
            Press("Movies");Check(tiles.Children.Count>0 && tiles.Children.Count<64,"filter");
            Press("All");
            Press("Filters");Draw(dir,"filtros",934,630);Press("Dismiss");
            sort=4;Filter(0);Check(shown[0].Id==15 && shown[0].Eligible,"size order");
            kindFilter="MOV";Filter(0);Check(shown.All(x=>x.Movie),"extension");
            Press("Reset");sort=1;Filter(0);view.UpdateLayout();
            await CheckReload(dir);
            Press("ChooseAll");Check(items.Count(x=>x.Chosen)==154,"select all eligible");Press("ClearSelection");
            for(int i=0;i<5;i++)items[i].Tile.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            Check(items.Count(x=>x.Chosen)==5,"expanded selection");
            Draw(dir,"seleccion",802,514);
            CheckGrid();
            for(int i=0;i<4;i++)Toggle(items[i]);
            Press("Movies");Check(!B("Copy").IsEnabled,"hidden rows");Press("All");
            Press("Copy");await WaitUntil(()=>!copying);
            Check(completed && finished==4 && existing==0 && Directory.GetFiles(folder).Length==4,"confirmation "+T("Detail").Text);
            Draw(dir,"verificado",934,630);
            await WaitUntil(()=>!listing);Press("Action");Press("CloseDevice");Press("Connect");await WaitUntil(()=>!listing);sort=1;Filter(0);
            Check(savedName=="Muestra" && savedModel==Identify("A3101") && savedColor=="Titanio azul","remember profile");
            Press("GoDashboard");Draw(dir,"resumen",995,665);Draw(dir,"resumen-min",845,535);
            Press("GoHistory");Draw(dir,"historial",995,665);
            Press("GoMusic");await WaitUntil(()=>!music.Locked);
            Check(page=="MusicPage" && reader==null && music.Connected,"leave WPD before audio");
            Press("GoHistory");await WaitUntil(()=>!listing);
            Check(page=="History" && reader!=null,"return to photo history");
            Check(Part<StackPanel>("Events").Children.Count==4,"events");
            Press("GoSettings");Draw(dir,"ajustes",995,665);
            Check(!computerOnly && OpenPanel("ProfileOptions"),"phone settings restored");
            Part<CheckBox>("StartWithWindows").IsChecked=true;Press("Save");
            Check(WindowsStartup.State()==WindowsStartup.Target.Here && !enabledAuto && !listing && !saving,"Windows startup independent of USB");
            Press("GoSettings");Part<CheckBox>("StartWithWindows").IsChecked=false;
            Press("Save");Check(WindowsStartup.State()==WindowsStartup.Target.Off,"disable from profile");
            Draw(dir,"guardado",934,630);
            stateFilter=2;Filter(0);Check(shown.Count==4,"status filter");Press("Reset");
            Check(items.Count(m=>m.Match==Hint.Present)==4,"receipt badges");
            foreach(var m in items.Take(4)){m.Match=Hint.Legacy;}
            Filter(0);
            foreach(var m in items.Take(4))Toggle(m);
            Check(T("Summary").Text.Contains("4 copias anteriores") && (string)B("Copy").Content=="Comparar por USB","legacy label");
            Draw(dir,"anteriores",802,514);
            foreach(var m in items.Take(4)){m.Chosen=false;m.Match=Hint.Present;}
            Filter(0);
            for(int i=0;i<4;i++)Toggle(items[i]);
            Check((string)B("Copy").Content=="Comprobar en el PC","local label");
            DrawHelp(dir);
            Draw(dir,"repetida",934,630);Draw(dir,"repetida-min",802,514);
            Press("Copy");await WaitUntil(()=>!copying);
            Check(completed && existing==4 && localOnly==4 && Directory.GetFiles(folder).Length==4 &&
                  T("Phase").Text=="Ya estaban en el PC" && T("Outcome").Text.Contains("0 B copiados"),"repeat");
            Draw(dir,"ya-presentes",934,630);
            await WaitUntil(()=>!listing);Press("Action");Press("CloseDevice");Press("Connect");await WaitUntil(()=>!listing);sort=1;Filter(0);
            strict.IsChecked=true;Toggle(items[0]);
            Check((string)B("Copy").Content=="Comparar por USB","full label");
            Press("Copy");await WaitUntil(()=>!copying);
            Check(completed && existing==1 && localOnly==0 && written==0,"forced compare");
            await WaitUntil(()=>!listing);Press("Action");Press("CloseDevice");Press("Connect");await WaitUntil(()=>!listing);sort=1;Filter(0);
            strict.IsChecked=false;
            Toggle(items[1]);Toggle(items[4]);
            Check((string)B("Copy").Content=="Revisar y copiar","mixed");
            Press("Copy");await WaitUntil(()=>!copying);
            Check(completed && existing==1 && localOnly==1 && written==items[4].Bytes,"mixed copy count");
            Draw(dir,"mixta",934,630);
            await WaitUntil(()=>!listing);
            string originalName=savedName,originalFolder=folder;
            foreach(var trigger in new[]{"--setup","--arrival"}){
                Start(trigger);await WaitUntil(()=>!listing && !copying);
                Check(page=="Gallery" && configured && !autoRun && !enabledAuto && T("Connection").Text=="Conectado" &&
                    savedName==originalName && folder==originalFolder && items.Count==157 && Directory.GetFiles(folder).Length==5,
                    "restore configured phone without copying "+trigger);
            }
            Press("CloseDevice");PhoneArrived();
            Check(reader==null && page=="Welcome","duplicate arrival after manual disconnect");
            File.WriteAllText("slow-list","");
            PhoneRemoved();PhoneArrived();
            await WaitUntil(()=>streaming && items.Count>=16);
            Check(listing && !RequestOrientation(),"do not interrupt a scan to read original headers");
            var oldSession=reader;
            PhoneRemoved();
            Check(reader==null && items.Count==0 && !listing && page=="Welcome","release stale listing");
            File.Delete("slow-list");PhoneArrived();
            await WaitUntil(()=>!listing);
            Check(reader!=null && reader!=oldSession && page=="Gallery" && !autoRun && items.Count==157,
                "reconnect during listing");
            DisconnectPhone();
            await readerClosed;
            needsReplug=true;
            Start();
            Check(reader==null && needsReplug && page=="Welcome","button cannot clear forced-exit state");
            PhoneRemoved();PhoneArrived();
            await WaitUntil(()=>!listing);
            Check(reader!=null && !needsReplug && page=="Gallery","first physical arrival clears forced exit");
            DisconnectPhone();await readerClosed;
            readerClosed=Task.Delay(500);
            Start();
            Check(listing && silence.ElapsedMilliseconds<250,"reset clock before waiting for old worker");
            await WaitUntil(()=>!listing);
            Check(reader!=null && page=="Gallery","refresh after waiting on previous session");
            File.WriteAllText("partial-list","");
            Press("Reload");await WaitUntil(()=>!listing);
            Check(scanErrors==1 && OpenPanel("PartialScan") && T("Summary").Text.Contains("parcial"),
                "partial result must stay visible over the history hint");
            Draw(dir,"parcial",845,535);
            File.Delete("partial-list");Press("Reload");await WaitUntil(()=>!listing);
            Check(!OpenPanel("PartialScan") && scanErrors==0,"fresh scan clears partial status");
            Fail("disconnected");Press("GoSettings");Press("CancelSettings");
            Check(page=="Welcome" && reader==null,"after disconnect offline settings return to welcome");
            PhoneArrived();await WaitUntil(()=>!listing && page=="Gallery" && reader!=null);
            Press("GoSettings");
            Part<CheckBox>("Automatic").IsChecked=true;
            Press("Save");await WaitUntil(()=>!saving && !listing);
            Check(enabledAuto,"automatic setting");
            Press("CloseDevice");
            File.WriteAllText("small-set","");
            Start("--setup");await WaitUntil(()=>!listing && !copying);
            Check(page=="Gallery" && enabledAuto && !autoRun && items.Count==7 && Directory.GetFiles(folder).Length==5,
                "launch reads known profile without simulating an arrival");
            Start("--arrival");await WaitUntil(()=>!listing && !copying);
            Check(completed && finished==2 && existing==0 && Directory.GetFiles(folder).Length==7,"arrival imports only new");
            Press("Action");Start("--arrival");await WaitUntil(()=>!listing && !copying);
            Check(T("Phase").Text=="Sin archivos nuevos","automatic repeat");
            Press("Action");File.Delete("small-set");
            File.WriteAllText("many-items","");
            Press("Connect");await WaitUntil(()=>!listing);
            Draw(dir,"grande",995,665);
            Check(items.Count==10003 && realized.Count<55,"large listing");
            Press("GoSettings");
            SetDraftFolder(Path.Combine(Directory.GetCurrentDirectory(),"different"));
            Check(Part<CheckBox>("Automatic").IsChecked==false,"target change resets automatic");
            Press("Save");await WaitUntil(()=>!saving && !listing);
            Check(T("FormNote").Text.Contains("NTFS") && page=="Settings","invalid target stays in settings");
            Press("CancelSettings");Press("CloseDevice");
            File.Delete("many-items");
            await CheckRecovery(dir);
            await CheckGlow();
            await CheckPhoneRemoval(dir);
            await CheckAngles(dir);
            await CheckWhileListing(dir);
            await CheckDetail(dir);
            Console.WriteLine("OK WPF: tooltip, arrival 2 new then 0, target change, 10,003 items with virtual cells");
            Console.WriteLine("OK WPF: in-window directories, layout examples, first thumbnails before ready, refresh, revalidation, stop and selection actions");
            Console.WriteLine("OK WPF: preflight, local-only, 0 B, full USB, mixed bytes");
            Console.WriteLine("OK WPF: USB file counts, single-open photo and MOV, cancel, seek, no temporary or receipt");
            Console.WriteLine("OK WPF: no thumbnails to recovery without user action, refresh, screen suggestions, RAW, pairs, portrait HEVC");
            Console.WriteLine("OK WPF: first use, 55 models, scan, virtual grid, filters, thumbnail fallback, history, repeat, alias");
            Application.Current.Shutdown(0);
        }catch(Exception e){
            Console.WriteLine(e.ToString()+" Page "+page+" "+T("Explain").Text+" "+T("Detail").Text+" "+T("ViewAmount").Text);Release();CloseDetail();Application.Current.Shutdown(1);
        }
    }
    static BitmapFrame TestFrame(BitmapSource bitmap,ushort orientation){
        if(orientation==0)return BitmapFrame.Create(bitmap);
        var metadata=new BitmapMetadata("jpg");
        metadata.SetQuery("/app1/ifd/{ushort=274}",orientation);
        return BitmapFrame.Create(bitmap,null,metadata,null);
    }
    void PhoneSizedThumb(int i,int w,int h,ushort orientation=1){
        var bitmap=new RenderTargetBitmap(w,h,96,96,PixelFormats.Pbgra32);
        var art=new DrawingVisual();
        using(var dc=art.RenderOpen()){
            dc.DrawRectangle(new LinearGradientBrush(Color.FromRgb(32,44,72),Color.FromRgb(85,53,43),80),null,new Rect(0,0,w,h));
            for(int y=15;y<h;y+=23)dc.DrawRoundedRectangle(ColorBrush("#5D6274"),null,new Rect(8,y,w-16,16),4,4);
        }
        bitmap.Render(art);var enc=new JpegBitmapEncoder();enc.Frames.Add(TestFrame(bitmap,orientation));
        using(var file=File.Create("thumb-"+i+".jpg"))enc.Save(file);
    }
    // Design preview only, compiled into the synthetic window. No USB command.
    async Task CheckGlow(){
        var bar=new ProgressBar{Width=480,Style=(Style)view.FindResource("measured")};
        var host=new Window{ShowInTaskbar=false,ShowActivated=false,WindowStyle=WindowStyle.None,ResizeMode=ResizeMode.NoResize,
            Left=-31000,Top=-31000,Width=510,Height=24,Content=bar};
        var meter=new Meter(host,bar);
        try{
            host.Show();meter.Set(800,8659);await Task.Delay(250);
            var indicator=(Border)bar.Template.FindName("PART_Indicator",bar);
            Check(indicator.ActualWidth>40 && indicator.ActualWidth<48,"glow limited to filled area");
            if(SystemParameters.ClientAreaAnimation && !SystemParameters.HighContrast){
                var gradient=indicator.Background as LinearGradientBrush;
                Check(gradient!=null,"glow visible");
                var shift=(TranslateTransform)gradient.RelativeTransform;
                double x=shift.X;await Task.Delay(200);
                Check(shift.X>x,"moving to the right");
            }
            meter.Set(8659,8659);Check(bar.Foreground is SolidColorBrush,"light stopped");
            Console.WriteLine("OK progress: 800/8659, motion policy, glow limited to fill and stopped on completion");
        }finally{host.Close();}
    }
    async Task CheckPhoneRemoval(string dir){
        File.WriteAllText("removal-test","");
        SampleJpegs();
        var choices=Part<StackPanel>("Choices");
        Func<DockPanel> actions=()=>choices.Children.OfType<DockPanel>().Single();
        Action confirm=delegate{
            var gate=choices.Children.OfType<CheckBox>().Single();
            var remove=(Button)actions().Children[0];
            Check(!remove.IsEnabled && gate.IsChecked==false && !remove.IsDefault,"off per confirmation");
            gate.IsChecked=true;
            remove.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        };
        foreach(string mode in new[]{"remove-denied","remove-other","remove-switched-id","second-denied",
                                     "still-listed","missing-result","request-denied","stop","remove-cable",
                                     "remove-ongoing","remove-close","remove-timeout","live-side-effect","live-late",
                                     "live-both","late-after-last","new-photo","ok"}){
            File.Delete("mock-requests");
            Press("Connect");await WaitUntil(()=>!listing && page=="Gallery" && images.Count>3);
            Check(!B("Remove").IsEnabled && !removing,"no removal without selection");
            if(mode=="remove-denied"){
                foreach(int blocked in new[]{5,6,7,51,52,54,55,56,96,97}){
                    Toggle(items[blocked]);Press("Remove");
                    Check(actions().Children.Count==1 && !choices.Children.OfType<CheckBox>().Any(),"unknown, protected or ambiguous file");
                    Press("Dismiss");Toggle(items[blocked]);
                }
                Toggle(items[96]);Toggle(items[97]);Press("Remove");
                Check(choices.Children.OfType<CheckBox>().Count()==1 && choices.Children.OfType<TextBlock>()
                    .Any(t=>t.Text.Contains("Live Photos")),"both parts explicitly selected");
                Press("Dismiss");Press("ClearSelection");
                Toggle(items[0]);Press("Movies");Check(!B("Remove").IsEnabled,"hidden selection");Press("All");
                Press("Remove");var cancel=(Button)actions().Children[1];
                Check(cancel.IsDefault,"cancel is the default");
                cancel.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                Check(items[0].Chosen && !removing && !IsChoosing(),"cancel preserves selection");
                Press("Remove");Press("Dismiss");Check(!removing,"dismiss confirmation");
                Press("Remove");Toggle(items[3]);confirm();Check(!removing && !IsChoosing(),"selection changed");
                Press("ClearSelection");
                Check(!File.Exists("mock-requests"),"no request before confirmation");
            }
            var selection=mode.StartsWith("live-")?new[]{96,97}:new[]{0,1};
            foreach(int id in selection)Toggle(items[id]);
            Draw(dir,"seleccion-iphone",845,535);
            Press("Remove");
            if(mode=="remove-denied"){
                Check(choices.Children.OfType<TextBlock>().Any(x=>x.Text.Contains("2 de 2 sin copia")),"count missing backups");
                Draw(dir,"eliminar-iphone",1050,670);
                Draw(dir,"eliminar-min",845,535);
                Check(((Button)actions().Children[1]).ActualWidth>((Button)actions().Children[0]).ActualWidth,"cancel is primary");
            }
            File.WriteAllText(mode,"");
            confirm();
            Check(removing && !OpenPanel("CloseDevice") && new[]{"Gallery","Dashboard","History","Settings","Music"}
                .All(name=>!B("Go"+name).IsEnabled),"navigation locked");
            int previous=readerGeneration;
            DisconnectPhone();NavigatePanel("History");ReloadGallery();OpenMusic();SaveProfile();Start();
            Check(removing && readerGeneration==previous && page=="Transfer","no session switch during removal");
            if(mode=="stop")Press("Action");
            if(mode=="remove-cable")PhoneRemoved();
            if(mode=="remove-ongoing"){
                await WaitUntil(()=>File.Exists("mock-requests"));Press("Action");
            }
            if(mode=="remove-close"){
                Check(HoldForRemoval() && stopRemoval && exitAfterRemoval,"wait for removal before closing");
                exitAfterRemoval=false; // keep the test host for the next cases
            }
            if(mode=="remove-timeout"){
                WatchRemoval(45);Check(removing,"early timeout");WatchRemoval(46);
            }
            await WaitUntil(()=>!removing && removalResult);
            await readerClosed;
            File.Delete(mode);
            var sent=File.Exists("mock-requests")?File.ReadAllLines("mock-requests"):new string[0];
            bool both=new[]{"ok","live-both","new-photo","late-after-last"}.Contains(mode);
            int expected=both?2:new[]{"second-denied","remove-ongoing","live-late"}.Contains(mode)?1:0;
            int attempts=both || mode=="second-denied"?2:
                new[]{"request-denied","still-listed","missing-result","remove-ongoing","live-side-effect","live-late"}.Contains(mode)?1:0;
            if(mode=="live-side-effect" || mode=="live-late" || mode=="late-after-last")
                Check(T("Detail").Text.Contains("otro archivo"),"report unexpected sibling change "+mode);
            if(mode=="ok" || mode=="new-photo" || mode=="live-both")
                Check(T("Phase").Text=="Eliminación confirmada","final verification "+mode);
            if(mode=="request-denied")Check(T("Detail").Text.Contains("no permiten"),"denied separate from uncertain");
            if(mode=="second-denied")Check(T("Detail").Text.Contains("IMG_3001"),"name of the unconfirmed item");
            Check(sent.Length==attempts && sent.SequenceEqual(selection.Take(attempts).Select(i=>i.ToString())) &&
                removed==expected && items.Count==0 && reader==null && page=="Transfer",
                "unexpected destructive attempt "+mode+" count="+sent.Length+" "+T("Detail").Text);
            if(mode=="second-denied")Draw(dir,"eliminar-parcial",995,665);
            Home();
        }
        File.Delete("mock-requests");
        Press("Connect");await WaitUntil(()=>!listing && page=="Gallery");
        Toggle(items[30]);Press("Copy");await WaitUntil(()=>!copying && !listing);
        Check(completed && items[30].Match==Hint.Present,"sample receipt before removal");
        Press("Action");Check(!items[30].Chosen && !OpenPanel("ClearSelection"),"copy clears selection");
        Toggle(items[30]);Press("Remove");
        Check(choices.Children.OfType<TextBlock>().Any(x=>x.Text.Contains("figura como copiado")),"one known backup");
        var fixture=Directory.GetFiles(folder,items[30].Name,SearchOption.AllDirectories).Single();
        File.Move(fixture,fixture+".held");
        try{
            confirm();await WaitUntil(()=>!removing && removalResult);await readerClosed;
            Check(T("Detail").Text.Contains("copias del PC") && !File.Exists("mock-requests"),"stale PC hint invalidates approval");
        }finally{File.Move(fixture+".held",fixture);}
        Home();File.Delete("removal-test");
        for(int i=0;i<8;i++)File.Delete("thumb-"+i+".jpg");
        Console.WriteLine("OK simulated removal only: off, cancel, filter, live pairs, edits, late losses, new photos, backup change, protected, lost device, re-used ID, partial, missing ack, navigation, stop, close, timeout and success");
    }
    async Task CheckRecovery(string dir){
        File.WriteAllText("forbid-media","");
        File.WriteAllText("stale-thumbnails","");
        SampleJpegs();PhoneSizedThumb(0,74,160);PhoneSizedThumb(1,160,74);
        PhoneSizedThumb(2,160,90);PhoneSizedThumb(3,160,48);
        Press("Connect");await WaitUntil(()=>!listing && lostInRow>=6);
        File.Delete("stale-thumbnails");
        Toggle(items[0]);
        var offset=scroll.VerticalOffset;
        await WaitUntil(()=>realized.Count>4 && realized.All(x=>!x.Eligible || x.Picture.Source!=null));
        Check(items[0].Chosen && scroll.VerticalOffset==offset && !OpenPanel("ThumbNotice"),"silent recovery and selection");
        Press("ClearSelection");
        Press("Filters");Draw(dir,"tipos",995,665);
        var choices=Part<StackPanel>("Choices");
        ((Button)choices.Children[2]).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(candidates!=null && candidates.Count>0 && OpenPanel("TypeProgress"),"known filter total");
        Check(typeMeter.Target==(double)examined/candidates.Count,"progress follows examined, not matches");
        Draw(dir,"buscando-capturas",995,665);
        var meter=Part<ProgressBar>("TypeProgress");
        var indicator=(Border)meter.Template.FindName("PART_Indicator",meter);
        Check(indicator!=null && meter.ActualWidth>300 && Math.Abs(indicator.ActualWidth-meter.ActualWidth*meter.Value)<=1,
            "shimmer limited to completed width");
        await WaitUntil(()=>candidates!=null && examined==candidates.Count && !testingThumbs);
        Check(typeMeter.Target==1,"filter reaches 100 percent");
        Check(shown.Count>0 && shown.All(m=>!m.Movie && m.ScreenShape) && !shown.Contains(items[2]),"screen shape, not 16:9");
        Draw(dir,"capturas",995,665);
        Press("Filters");((Button)choices.Children[3]).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        await WaitUntil(()=>examined==candidates.Count && !testingThumbs);
        Check(shown.Count>0 && shown.All(m=>m.Movie && m.ScreenShape),"recording candidates");
        Press("Filters");((Button)choices.Children[4]).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(shown.Count==1 && shown[0].Kind=="DNG" && !OpenPanel("TypeProgress"),"DNG without artificial progress");
        Press("Filters");((Button)choices.Children[5]).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(shown.Count==2 && shown.All(x=>x.PossibleLive),"paired files");
        Press("Reset");Check(shown.Count==items.Count,"clear content filter");
        var failed=realized.First(m=>m.Eligible);
        failed.Picture.Source=null;images.Remove(failed.Id);
        Thumb(new[]{"SKIP",failed.Id.ToString()});Check(failed.Misses>0,"new gap");
        var good=realized.First(m=>m.Eligible && m!=failed);
        var prior=good.Picture.Source;
        File.WriteAllText("locked-device","");
        Press("Reload");await WaitUntil(()=>!listing && realized.Count>4 && items[failed.Id].Misses>0);
        Check(images.ContainsKey(good.Id) && images[good.Id]==prior,"F5 retains known previews while locked");
        File.Delete("locked-device");
        await WaitUntil(()=>realized.All(x=>!x.Eligible || x.Picture.Source!=null));
        Check(items[failed.Id].Misses==0 && !Object.ReferenceEquals(items[failed.Id],failed),"refresh discards old failures");
        Press("CloseDevice");
        for(int i=0;i<8;i++)File.Delete("thumb-"+i+".jpg");
        File.Delete("forbid-media");
    }
    static byte[] TestBox(string label,params byte[][] parts){
        byte[] content=parts.SelectMany(x=>x).ToArray();
        return BitConverter.GetBytes(8+content.Length).Reverse().Concat(System.Text.Encoding.ASCII.GetBytes(label))
            .Concat(content).ToArray();
    }
    static byte[] TestHeic(){
        var boxes=TestBox("ipco",TestBox("irot",new byte[]{2}),TestBox("irot",new byte[]{1}),
            TestBox("ispe",new byte[]{0,0,0,0,0,0,1,144,0,0,1,44}));
        var links=TestBox("ipma",new byte[]{0,0,0,0,0,0,0,2,0,1,1,1,0,2,2,130,3});
        var meta=TestBox("meta",new byte[4],TestBox("pitm",new byte[]{0,0,0,0,0,2}),TestBox("iprp",boxes,links));
        return TestBox("ftyp",System.Text.Encoding.ASCII.GetBytes("heic")).Concat(meta).ToArray();
    }
    async Task CheckAngles(string dir){
        Check(ResolveTilePose(1,160,120,6,4032,3024)==6 && ResolveTilePose(0,120,160,6,4032,3024)==1 &&
              ResolveTilePose(0,120,160,6,0,0)==1 && ResolveTilePose(8,160,120,6,0,0)==8 &&
              ResolveTilePose(1,160,120,0,3024,4032)==0,"orientation needs a direction and must match thumbnail axes");
        File.WriteAllText("header-check","");
        SampleJpegs();
        PhoneSizedThumb(0,160,120,6);
        File.Copy("thumb-0.jpg","metadata-0.bin");
        PhoneSizedThumb(0,160,120,0);
        PhoneSizedThumb(2,160,120,0);
        PhoneSizedThumb(3,120,160,0);
        PhoneSizedThumb(5,160,120,6);
        PhoneSizedThumb(6,160,120,0);
        // A valid TIFF entry deliberately hidden past the 128 KiB boundary.
        var tooFar=new byte[128*1024+18];
        new byte[]{73,73,42,0,0,0,2,0}.CopyTo(tooFar,0);
        new byte[]{1,0,18,1,3,0,1,0,0,0,6,0,0,0}.CopyTo(tooFar,128*1024);
        File.WriteAllBytes("metadata-6.bin",tooFar);
        File.WriteAllBytes("metadata-2.bin",TestHeic());
        File.Copy("metadata-0.bin","metadata-3.bin");
        File.WriteAllText("small-set","");
        Press("Connect");await WaitUntil(()=>!listing && images.Count==7);
        Draw(dir,"antes-giro",995,665);DelayOrientation();
        await Task.Delay(180);
        Check(!items[0].HeaderChecked && items[0].TileOrientation==0 && images[0].PixelWidth==160,"wait for still viewport");
        await WaitUntil(()=>items[0].HeaderChecked && items[2].HeaderChecked && items[3].HeaderChecked && items[6].HeaderChecked);
        Draw(dir,"despues-giro",995,665);
        Check(items[6].TileOrientation==0 && images[6].PixelWidth==160,"128 KiB header bound");
        Check(items[0].TileOrientation==6 && items[2].TileOrientation==8 &&
            images[0].PixelHeight==160 && images[2].PixelHeight==160,"JPEG and HEIC primary only");
        Check(items[3].TileOrientation==1 && images[3].PixelHeight==160 && !items[5].HeaderChecked &&
            items[5].TileOrientation==6 && images[5].PixelHeight==160,"upright thumbnail and own EXIF");
        Check(items.All(m=>!m.Movie || (!m.HeaderChecked && m.HeaderMisses==0)),"never probe video");
        var upright=images[2];
        Press("Reload");await WaitUntil(()=>!listing && images.Count==7);
        Check(images[2]==upright && items[2].TileOrientation==8,"F5 preserves orientation");
        File.WriteAllText("fresh-date","");
        Press("Reload");await WaitUntil(()=>!listing && images.Count==7);
        Check(images[2]!=upright,"changed metadata discards old tile");
        File.Delete("fresh-date");
        Press("CloseDevice");
        Check(images.Count==0 && previousTiles.Count==0,"no persisted preview");
        File.WriteAllText("orientation-property","");
        PhoneSizedThumb(0,160,120,1);PhoneSizedThumb(2,120,160,1);
        File.WriteAllBytes("metadata-0.bin",tooFar);
        Press("Connect");await WaitUntil(()=>!listing && items[0].HeaderChecked && items[2].HeaderChecked && items[3].HeaderChecked);
        Check(items[0].Bytes>128*1024 && items[0].TileOrientation==6 && images[0].PixelHeight==160 &&
            images[2].PixelHeight==160 && images[3].PixelHeight==160,"neutral EXIF checked using properties, already upright protected");
        var saved=items[0];
        var returned=UprightTile(saved,images[2],0);
        Check(returned.PixelHeight==160 && saved.TileOrientation==1,"evicted photo returned pre-oriented by the driver");
        Press("CloseDevice");File.Delete("orientation-property");
        File.Copy("metadata-3.bin","metadata-0.bin",true);
        File.Delete("small-set");
        for(int i=0;i<8;i++){
            PhoneSizedThumb(i,160,120,0);
            if(i!=0)File.Copy("metadata-0.bin","metadata-"+i+".bin",true);
        }
        Press("Connect");await WaitUntil(()=>!listing && realized.Count>columns*2);
        Draw(dir,"orientacion",995,665);
        await WaitUntil(()=>realized.Any(m=>m.HeaderChecked) && orienting<0);
        int visibleRows=(int)Math.Ceiling(scroll.ViewportHeight/tiles.ItemHeight);
        var margin=realized.Skip(visibleRows*columns).Where(m=>!m.Movie && m.Eligible).ToList();
        Check(margin.Count>0 && margin.All(m=>!m.HeaderChecked && m.HeaderMisses==0),"no reads in prefetched margin");
        Check(items.Any(m=>!realized.Contains(m) && m.Eligible && !m.Movie) &&
            items.Where(m=>!realized.Contains(m)).All(m=>!m.HeaderChecked && m.HeaderMisses==0),"no header for offscreen row");
        Press("CloseDevice");File.Delete("header-check");
        for(int i=0;i<8;i++){File.Delete("thumb-"+i+".jpg");File.Delete("metadata-"+i+".bin");}
        Console.WriteLine("OK orientation: JPEG, HEIC, neutral EXIF, WPD axes, eviction, F5 and disconnect");
    }
    async Task CheckWhileListing(string dir){
        SampleJpegs();
        File.Copy("sample.mov","detail.mov");File.Copy("sample.jpg","detail.jpg");
        File.WriteAllText("interactive-list","");
        Press("Connect");
        await WaitUntil(()=>streaming && items.Count>=16 && images.Count>=4);
        int history=Part<StackPanel>("Events").Children.Count;
        Check(history>0 && items.Count<157 && !B("Copy").IsEnabled && !B("Remove").IsEnabled,
            "read history before inventory");
        Draw(dir,"leyendo-miniaturas",995,665);
        Press("GoMusic");Check(IsChoosing() && streaming,"warn before changing USB owner");Press("Dismiss");
        Press("Movies");Press("SelectRead");
        int marked=items.Count(m=>m.Chosen);
        Check(marked>0 && items.Where(x=>x.Chosen).All(x=>x.Movie) && !OpenPanel("SelectRead"),"select loaded videos");
        Press("ClearRead");Press("All");Toggle(items[3]);
        var current=reader;int count=items.Count;
        Preview(items[0]);
        await WaitUntil(()=>!OpenPanel("ViewStatus"));
        Check(streaming && ((BitmapSource)Part<Image>("PreviewImage").Source).PixelWidth==1920,"photo before ready");
        await WaitUntil(()=>items.Count>count);HidePreview();
        Preview(items[1]);await WaitUntil(()=>movie!=null && OpenPanel("MovieBar"));
        Check(streaming && reader==current,"video before ready");HidePreview();
        Press("GoDashboard");Draw(dir,"leyendo-resumen",995,665);
        Check(page=="Dashboard" && T("OnDisk").Text=="—" && !B("StartBatch").IsEnabled &&
            OpenPanel("ScanSidebar") && OpenPanel("CloseDevice"),"provisional dashboard");
        var was=T("Library").Text;await WaitUntil(()=>T("Library").Text!=was);
        Press("GoHistory");Check(streaming && page=="History" && Part<StackPanel>("Events").Children.Count==history,"history on demand");
        Press("GoSettings");Check(page=="Settings" && !computerOnly,"phone preferences during listing");
        string aliasBefore=savedName;alias.Text="Muestra en lectura";
        Press("Save");await WaitUntil(()=>!saving && page=="Gallery");
        Check(streaming && reader==current && savedName=="Muestra en lectura" && items[3].Chosen,"save during scan with same session");
        Press("Filters");Check(IsChoosing(),"filters during listing");Press("Dismiss");
        sort=3;Filter(0);count=items.Count;
        var firstButton=shown[0].Tile;
        await WaitUntil(()=>items.Count>count);
        Check(firstButton!=null && shown[0].Tile==firstButton,"incoming page keeps the current button");
        await WaitUntil(()=>!rowsPending);
        Check(streaming && shown[0].Name==items.OrderByDescending(x=>x.Name,StringComparer.OrdinalIgnoreCase).First().Name,"keep sorting");
        scroll.ScrollToVerticalOffset(220);await WaitUntil(()=>scroll.VerticalOffset>100);
        Press("GoSettings");alias.Text=aliasBefore;Press("GoHistory");
        Check(IsChoosing(),"protect unsaved changes");Press("Dismiss");
        Press("CloseDevice");Check(IsChoosing() && streaming,"protect unsaved changes when stopping");Press("Dismiss");
        await WaitUntil(()=>!listing);
        Check(page=="Settings" && alias.Text==aliasBefore && items.Count==157 && items[3].Chosen &&
            reader==current,"completion respects editing, selection and session");
        Press("Save");await WaitUntil(()=>!saving && !listing);
        Check(sort==3 && scroll.VerticalOffset>100 && items[3].Chosen,"save keeps the sort and position");
        Press("CloseDevice");await readerClosed;
        File.WriteAllText("locked-device","");
        Press("Connect");await WaitUntil(()=>streaming && lostInRow>=6);
        File.Delete("locked-device");
        await WaitUntil(()=>images.Count>0 && lostInRow==0);
        Check(streaming,"retry visible thumbnails during the same inventory");
        File.WriteAllText("slow-preview","");
        Preview(items[1]);await WaitUntil(()=>detailId==1);
        Press("CancelView");await WaitUntil(()=>detailId<0);
        File.Delete("slow-preview");
        Check(preview==null && streaming && Directory.GetFiles("TestData","vista-*.tmp").Length==0,
            "cancel an active video and continue inventory");
        contentType=1;Filter(0);int group=candidates.Count;
        await WaitUntil(()=>candidates.Count>group);
        Check(candidates.Count==items.Count(Candidate) && !OpenPanel("TypeProgress"),"filter includes later arrivals");
        Press("Reset");Preview(items[0]);await WaitUntil(()=>!OpenPanel("ViewStatus"));
        Check(streaming,"second photo loads before the end");
        await WaitUntil(()=>!listing);
        Check(preview==items[0] && items.Count==157 && items[156].Name=="IMG_3156.JPG" &&
            scanErrors==0 && !OpenPanel("ViewStatus"),
            "same inventory and open photo at completion");
        HidePreview();Press("CloseDevice");await readerClosed;
        File.Delete("interactive-list");
        File.Delete("detail.mov");File.Delete("detail.jpg");
        for(int i=0;i<8;i++)File.Delete("thumb-"+i+".jpg");
        Console.WriteLine("OK interactive scan: real inventory loop, 156 to 157, metadata retry, thumbnails after unlock, photo, cancelled video, dashboard, history, settings, sorting and selection");
    }
    async Task CheckDetail(string dir){
        File.Move("sample.mov","detail.mov");File.Move("sample.jpg","detail.jpg");
        Press("Connect");await WaitUntil(()=>!listing && !testingThumbs);
        int history=Part<StackPanel>("Events").Children.Count;
        Draw(dir,"antes-vista",995,665);
        Toggle(items[4]);Preview(items[0]);
        await WaitUntil(()=>!OpenPanel("ViewStatus"));
        var image=(BitmapSource)Part<Image>("PreviewImage").Source;
        Check(image.PixelWidth==1920 && image.PixelHeight==1080 && images[0].PixelWidth==480,"native JPEG with detached tile");
        Draw(dir,"detalle",995,665);Press("ClosePreview");
        await WaitUntil(()=>detailId<0 && Directory.GetFiles("TestData","vista-*.tmp").Length==0);
        Preview(items[1]);await WaitUntil(()=>OpenPanel("MovieBar") && movie!=null && movie.Position>.1);
        Check(movie.Frame.PixelWidth==480 && movie.Frame.PixelHeight==270 && movie.Duration>3.5,"movie geometry");
        Press("PlayPreview");Check(movie.Paused,"movie pause");
        view.UpdateLayout();Scrub(Part<Grid>("ViewSeek").ActualWidth*.55,true);
        await Task.Delay(350);
        Check(movie.Position>1.8 && movie.Paused,"confirmed paused seek");
        Draw(dir,"video",995,665);
        Check(movie.CheckSound(100,false) && !OpenPanel("VolumeFlyout"),"default preview volume");
        B("PreviewSpeaker").RaiseEvent(new MouseEventArgs(Mouse.PrimaryDevice,0){RoutedEvent=UIElement.MouseEnterEvent});
        await WaitUntil(()=>volumePanel.Opacity>.99);
        view.UpdateLayout();
        Check(volumeTrack.ActualHeight>=60 && volumeVisible,"volume hover");
        double pos=movie.Position;
        VolumeAt(volumeTrack.ActualHeight/2);
        Check(movie.CheckSound(50,false) && T("VolumeAmount").Text=="50%","volume track midpoint");
        for(int i=0;i<11;++i)StepVolume(10);
        Check(movie.CheckSound(50,false),"ignore incomplete touchpad step");
        StepVolume(10);Check(movie.CheckSound(55,false),"precision wheel uses one step");
        StepVolume(-240);Check(movie.CheckSound(45,false),"wheel respects multiple detents");
        StepVolume(120);
        Draw(dir,"volumen",995,665);
        Press("PreviewSpeaker");
        var saved=PreviewSound.Load();
        Check(movie.CheckSound(50,true) && saved.Level==50 && saved.Muted && saved.Audible==50,"persist silence and volume");
        Check(!B("PreviewSpeaker").IsKeyboardFocused,"speaker click leaves Space for playback");
        Draw(dir,"silencio",995,665);
        Press("PreviewSpeaker");
        Check(movie.CheckSound(50,false) && !PreviewSound.Load().Muted,"restore exact previous level");
        VolumeAt(-20);
        Check(movie.CheckSound(100,false),"top clamp");
        VolumeAt(volumeTrack.ActualHeight+15);
        Check(movie.CheckSound(0,true),"bottom clamp");
        Press("PreviewSpeaker");
        Check(movie.CheckSound(100,false),"unmute from zero");
        volumeTrack.Value=37;
        Press("PreviewSpeaker");
        Check(movie.CheckSound(37,true) && movie.Paused && Math.Abs(movie.Position-pos)<.1,
              "sound must not seek or change playback");
        ShowVolume(false);await Task.Delay(36);ShowVolume(true);await Task.Delay(215);
        Check(volumeVisible && volumePanel.Opacity>.99 && OpenPanel("VolumeFlyout"),"reverse hide on hover");
        QueueVolumeHide();
        await WaitUntil(()=>!OpenPanel("VolumeFlyout"));
        Press("ClosePreview");await WaitUntil(()=>detailId<0 && Directory.GetFiles("TestData","vista-*.tmp").Length==0);
        Check(movie==null && items[4].Chosen && items.Count(x=>x.Chosen)==1 &&
              Part<StackPanel>("Events").Children.Count==history,"close and preserve selection/history");
        Preview(items[1]);Press("CancelView");await WaitUntil(()=>detailId<0 && !testingThumbs);
        Check(!OpenPanel("Overlay") && movie==null && Directory.GetFiles("TestData","vista-*.tmp").Length==0,"cancel preview");
        Press("CloseDevice");
        File.Delete("detail.mov");File.Move("portrait.mov","detail.mov");
        Press("Connect");await WaitUntil(()=>!listing);
        Preview(items[1]);await WaitUntil(()=>movie!=null && movie.Position>.2 && OpenPanel("MovieBar"));
        Check(movie.Rotation==270 && mediaAspect<1 && images[1].PixelWidth<images[1].PixelHeight,"portrait HEVC and tile");
        Check(movie.CheckSound(37,true),"next video opens muted");
        Press("PreviewSpeaker");Check(movie.CheckSound(37,false),"next video restores audible value");
        ShowVolume(true);await WaitUntil(()=>volumePanel.Opacity>.99);
        Draw(dir,"volumen-vertical",995,665);
        ShowVolume(false);await WaitUntil(()=>!OpenPanel("VolumeFlyout"));
        Draw(dir,"vertical",995,665);
        Press("ClosePreview");Press("CloseDevice");
        var after=PreviewSound.Load();
        Check(after.Level==37 && !after.Muted && !volumeVisible,"remember audio beyond close");
        File.WriteAllBytes(PreviewSound.Location,new byte[]{1,255,255,99});
        Check(PreviewSound.Load().Level==100,"ignore invalid setting");
        Console.WriteLine("OK video volume: hover, animated reversal, mute, persisted 37%, 50%, zero, maximum and next video");
        foreach(var mode in new[]{"hlg","pq","sdr"}){
            using(var src=File.OpenRead("test-"+mode+".mov"))
            using(var player=new PhoneVideo(src)){
                await WaitUntil(delegate{player.Render();return player.Frame!=null;});
                Check(player.ToneMapped==(mode!="sdr"),mode+" transfer function");
                var row=new byte[640*4];
                for(int pass=0;pass<2;pass++){
                    player.Frame.CopyPixels(new Int32Rect(0,100,640,1),row,row.Length,0);
                    Check(Enumerable.Range(0,640).Count(x=>row[x*4]==255)<10 &&
                        row[500*4]<row[560*4] && row[560*4]<row[620*4],mode+" highlight detail");
                    if(mode=="sdr")Check(Math.Abs(row[320*4]-128)<=2,"untouched SDR centre");
                    if(pass==0)await WaitUntil(delegate{player.Render();return player.Position>.15;});
                }
            }
        }
        Console.WriteLine("OK video: first and later frames, 10-bit HEVC HLG, PQ and SDR");
    }
}
