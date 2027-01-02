// The metadata list is independent of the visible cells. Keep a small window of
// WPF elements and previews, never a bitmap or a Button for every camera item.
using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using DrawingPath=System.Windows.Shapes.Path;
internal sealed partial class Trial {
    int stateFilter,sort,columns=4,first=-1,last=-1,thumbId=-1;
    string kindFilter="",monthFilter="";
    readonly List<Media> realized=new List<Media>();
    readonly Dictionary<int,BitmapSource> images=new Dictionary<int,BitmapSource>();
    readonly Queue<int> recent=new Queue<int>();
    List<Media> shown=new List<Media>();
    Media preview;
    bool refresh;
    readonly string[] states={"Todos los estados","Sin coincidencias","En el PC","Faltan en el PC","Por comparar","No disponibles"};
    readonly string[] sorts={"Fecha · recientes primero","Fecha · antiguas primero","Nombre · A a Z","Nombre · Z a A","Tamaño · mayores primero","Tamaño · menores primero","Orden de lectura del iPhone"};
    bool streaming,interacted,indexing,rowsPending;
    long nextReorder;
    int resumeTilesAt;
    long scanBytes;
    int scanMovies;
    static string Amount(int value,string singular,string plural){
        return value.ToString("N0")+" "+(value==1?singular:plural);
    }
    void ShowScan(int folders){
        // The total always covers all rows received, regardless of the visible tab.
        T("ScanLabel").Text="Leyendo la fototeca";
        T("ScanTotal").Text=Amount(items.Count,"archivo","archivos");
        T("ScanDetail").Text=Amount(items.Count-scanMovies,"foto","fotos")+"  ·  "+
            Amount(scanMovies,"vídeo","vídeos")+"  ·  "+Amount(folders,"carpeta","carpetas");
    }
    RotateTransform Spinner(){
        return (RotateTransform)Part<DrawingPath>("Spinning").RenderTransform;
    }
    void BeginGallery(){
        streaming=true;interacted=indexing=false;scanMovies=resumeTilesAt=0;scanBytes=0;sort=6;
        Visible("PartialScan",false);
        Visible("FilterCount",false);ShowScan(0);
        if(SystemParameters.ClientAreaAnimation)Spinner().BeginAnimation(RotateTransform.AngleProperty,
            new System.Windows.Media.Animation.DoubleAnimation(0,360,TimeSpan.FromSeconds(1)){
                RepeatBehavior=System.Windows.Media.Animation.RepeatBehavior.Forever});
        Panel("Gallery");
        galleryNote="Puedes abrir y seleccionar archivos. Copiar y eliminar estarán disponibles al terminar la lectura.";
        Visible("ScanStatus",true);Visible("SelectionActions",false);
        Visible("ScanActions",true);Visible("Remove",false);Visible("Copy",false);Visible("CompareHelp",false);
        T("ScanSidebar").Text="Leyendo la fototeca…";
        T("Empty").Text="Buscando fotos y vídeos…";
        Filter(0);
        ResumePanel();
    }
    void ArrivalPage(int count,int folders){
        if(!streaming || count!=items.Count)throw new FormatException();
        ShowScan(folders);
        T("ScanSidebar").Text="Leyendo  ·  "+Amount(count,"archivo","archivos");
        if(page=="Dashboard")RefreshDashboard();
        if(sort!=6)rowsPending=true;
        if(candidates!=null)ShowSearch();
        Visible("Empty",shown.Count==0);
        T("Empty").Text="Buscando coincidencias en la fototeca…";
        T("Count").Text=shown.Count.ToString("N0");
        bool more=shown.Any(m=>m.Eligible && !m.Chosen);
        Visible("SelectRead",more);B("SelectRead").IsEnabled=more;
        Realize();
    }
    // Let the original button receive MouseUp and keep drag indices stable.
    // Rows still arrive in USB order while a different sort is pending.
    bool TileHeld(){return anchor>=0 || tiles.IsMouseCaptureWithin ||
        (tiles.IsMouseOver && Mouse.LeftButton==MouseButtonState.Pressed);}
    void ApplyPendingRows(){
        if(!rowsPending || page!="Gallery" || TileHeld() || IsChoosing())return;
        if(!streaming){Filter(filter,true);return;}
        if(retries.ElapsedMilliseconds<nextReorder)return;
        RefreshRows();Realize();UpdateChoice("");
    }
    // Exactly one reply per checkpoint. Rebuild the batch from the current
    // viewport instead of queuing stale requests as the user scrolls.
    void WhileListing(int published){
        if(!streaming || reader==null || published!=items.Count)throw new FormatException();
        if(pendingProfile!=null){SendProfile();return;}
        if(page=="Gallery" && RequestDetail())return;
        var ids=new List<int>();
        if(page=="Gallery" && published>=resumeTilesAt && preview==null &&
           !IsChoosing() && window.WindowState!=WindowState.Minimized){
            foreach(var m in NeededThumbs()){
                double top=(first+realized.IndexOf(m)/columns)*tiles.ItemHeight-scroll.VerticalOffset;
                if(top>=scroll.ViewportHeight || top+tiles.ItemHeight-9<=0)continue;
                ids.Add(m.Id);
                if(ids.Count>=(lostInRow>=6?1:4))break;
            }
            if(ids.Count==0 && retries.ElapsedMilliseconds>=holdThumbs){
                var match=NextType();
                if(match!=null)ids.Add(match.Id);
            }
        }
        Send("NEXT"+(ids.Count==0?"":" "+String.Join(" ",ids)));
    }
    void FirstThumbnails(){
        // All directories have been enumerated and ambiguous rows disabled.
        // A click made during enumeration takes precedence over thumbnails.
        if(!streaming || reader==null)throw new FormatException();
        var ids=new List<int>();
        if(page=="Gallery" && preview==null && window.WindowState!=WindowState.Minimized)
            foreach(var m in NeededThumbs().Take(lostInRow>=6?1:6))ids.Add(m.Id);
        Send("NEXT"+(ids.Count==0?"":" "+String.Join(" ",ids)));
    }
    void StopStreaming(){
        Visible("IndexProgress",false);
        streaming=indexing=false;Spinner().BeginAnimation(RotateTransform.AngleProperty,null);
        Visible("ScanSidebar",false);Visible("ScanActions",false);
        Visible("Remove",true);Visible("Copy",true);Visible("CompareHelp",true);
        Visible("ScanStatus",false);Visible("SelectionActions",true);Visible("FilterCount",true);
        B("Sort").IsEnabled=B("Filters").IsEnabled=true;
        strict.IsEnabled=true;
        T("Empty").Text="No hay elementos en este filtro.";
    }
    void FinishGallery(){
        bool keep=!streaming || interacted || filter!=0 || contentType!=0 || kindFilter!="" || monthFilter!="" || scroll.VerticalOffset>0 ||
            preview!=null || items.Any(x=>x.Chosen) || TileHeld() || tiles.IsMouseOver;
        bool stay=page=="History" || page=="Dashboard" || page=="Settings";
        StopStreaming();
        Visible("PartialScan",scanErrors>0);
        if(preview!=null && !preview.Eligible)HidePreview();
        Panel(stay?page:items.Count==0?"Dashboard":"Gallery");
        if(!keep)sort=0;
        bool dropped=false;
        foreach(var row in items)if(!row.Eligible && row.Chosen){
            row.Chosen=false;before.Remove(row.Id);dropped=true;
        }
        if(!TileHeld())Filter(filter,keep);
        else rowsPending=true;
        UpdateChoice(dropped?
            "Se han desmarcado elementos que el iPhone no permite identificar de forma inequívoca.":"");
    }
    void ResetGallery(){
        StopStreaming();pendingProfile=null;mode=0;rowsPending=false;
        scanErrors=0;Visible("PartialScan",false);
        Recycle();images.Clear();recent.Clear();shown.Clear();thumbId=-1;sort=filter=stateFilter=0;
        kindFilter=monthFilter="";preview=null;first=last=-1;
        ResetTypes();ResetThumbs();previousTiles.Clear();orienting=-1;DelayOrientation();
    }
    void SortOptions(){
        Heading("Fecha de modificación del iPhone, nombre o tamaño");
        for(int i=0;i<sorts.Length;i++){
            int k=i;Option(sorts[i],sort==i,delegate{interacted=true;sort=k;Filter(filter);});
        }
    }
    void FilterOptions(){
        TypeOptions();
        if(!streaming){
            Heading("Estado de la copia");
            for(int i=0;i<states.Length;i++){
                int k=i;Option(states[k],stateFilter==i,delegate{stateFilter=k;Filter(filter);});
            }
        }else Heading("Los estados de copia y Live Photos se calculan al terminar.");
        Heading("Formato");
        foreach(var type in new[]{""}.Concat(items.Select(m=>m.Kind).Distinct().OrderBy(x=>x))){
            string code=type;
            Option(code==""?"Todos los formatos":code,kindFilter==code,delegate{kindFilter=code;Filter(filter);});
        }
        Heading("Mes de modificación");
        foreach(var key in new[]{""}.Concat(items.Select(Month).Distinct().OrderByDescending(x=>x))){
            string value=key;
            Option(value==""?"Cualquier mes":value=="-"?"Sin fecha":value,monthFilter==value,delegate{monthFilter=value;Filter(filter);});
        }
    }
    static string Month(Media m){return m.Date.Length>=7?m.Date.Substring(0,7):"-";}
    bool InFilter(Media m){return BaseFilter(m) && MatchesType(m);}
    bool BaseFilter(Media m){
        if(filter!=0 && (filter==2)!=m.Movie)return false;
        if(kindFilter.Length>0 && m.Kind!=kindFilter)return false;
        if(monthFilter.Length>0 && Month(m)!=monthFilter)return false;
        switch(stateFilter){
            case 1:return m.Eligible && m.Match==Hint.None;
            case 2:return m.Match==Hint.Present || m.Match==Hint.Legacy;
            case 3:return m.Match==Hint.Missing;
            case 4:return m.Match==Hint.Compare || m.Match==Hint.Legacy;
            case 5:return !m.Eligible;
            default:return true;
        }
    }
    void Filter(int value,bool preservePosition=false){
        EndDrag();DelayOrientation();filter=value;
        string[] names={"All","Photos","Movies"};
        for(int i=0;i<names.Length;i++)B(names[i]).Background=i==value?ColorBrush("#3A3A3C"):Brushes.Transparent;
        int n=(stateFilter==0?0:1)+(kindFilter.Length==0?0:1)+(monthFilter.Length==0?0:1)+(contentType==0?0:1);
        B("Filters").Content="Filtros"+(n==0?"":" · "+n);
        B("Filters").ToolTip=String.Join(" · ",new[]{states[stateFilter],contentType==0?"":typeNames[contentType],kindFilter,monthFilter}.Where(x=>x!=""));
        B("Sort").Content=new[]{"↓ Fecha","↑ Fecha","↑ Nombre","↓ Nombre","↓ Tamaño","↑ Tamaño","Orden USB"}[sort];
        B("Sort").ToolTip=sorts[sort];Visible("Reset",n>0);
        RefreshRows();
        if(!preservePosition)scroll.ScrollToHome();
        ResizeTiles();UpdateChoice("");Pump();
    }
    void RefreshRows(){
        rowsPending=false;nextReorder=retries.ElapsedMilliseconds+1000;
        var filtered=items.Where(BaseFilter);
        IOrderedEnumerable<Media> sorted;
        switch(sort){
            case 6:sorted=filtered.OrderBy(x=>x.Id);break;
            case 1:sorted=filtered.OrderBy(x=>x.Date=="").ThenBy(x=>x.Modified);break;
            case 2:sorted=filtered.OrderBy(x=>x.Name,StringComparer.OrdinalIgnoreCase);break;
            case 3:sorted=filtered.OrderByDescending(x=>x.Name,StringComparer.OrdinalIgnoreCase);break;
            case 4:sorted=filtered.OrderByDescending(x=>x.Bytes);break;
            case 5:sorted=filtered.OrderBy(x=>x.Bytes);break;
            default:sorted=filtered.OrderByDescending(x=>x.Modified);break;
        }
        SetTypes(sorted.ThenBy(x=>x.Id));
        Visible("Empty",shown.Count==0);
        T("Count").Text=shown.Count.ToString("N0");
        B("ChooseAll").IsEnabled=shown.Any(m=>m.Eligible);
        B("SelectRead").IsEnabled=B("ChooseAll").IsEnabled;
        if(first>=0 && !realized.SequenceEqual(shown.Skip(first*columns).Take(realized.Count)))first=-1;
    }
    void ResizeTiles(){
        if(page!="Gallery")return;
        double width=Math.Max(360,scroll.ActualWidth-25);
        int next=Math.Max(3,(int)(width/140));
        if(columns!=next)EndDrag();
        columns=next;
        double w=Math.Floor(width/columns);
        if(tiles.ItemWidth!=w)first=-1;
        tiles.ItemWidth=w;tiles.ItemHeight=Math.Round(w*.75)+9;Realize();
    }
    void Recycle(){
        tiles.Children.Clear();
        foreach(var m in realized){m.Tile=null;m.Frame=null;m.Tick=null;m.Mark=null;m.Picture=null;}
        realized.Clear();
    }
    void Realize(){
        if(page!="Gallery" || refresh || double.IsNaN(tiles.ItemHeight) || tiles.ItemHeight<=0)return;
        double h=tiles.ItemHeight;
        int rows=(shown.Count+columns-1)/columns;
        int start=Math.Min(rows,Math.Max(0,(int)(scroll.VerticalOffset/h)-1));
        int end=Math.Min(rows,(int)Math.Ceiling((scroll.VerticalOffset+Math.Max(1,scroll.ViewportHeight))/h)+1);
        int until=Math.Min(shown.Count,end*columns);
        if(first==start && last==end && realized.Count==until-start*columns){
            Part<Border>("BottomSpacer").Height=(rows-end)*h;
            return;
        }
        int firstVisible=first;refresh=true;first=start;last=end;
        bool extend=streaming && firstVisible==start && until>=start*columns+realized.Count;
        if(!extend)Recycle();
        Part<Border>("TopSpacer").Height=start*h;
        Part<Border>("BottomSpacer").Height=(rows-end)*h;
        for(int i=start*columns+realized.Count;i<until;i++){
            var m=shown[i];Tile(m);realized.Add(m);tiles.Children.Add(m.Tile);Mark(m);
            BitmapSource pic;
            if(images.TryGetValue(m.Id,out pic))m.Picture.Source=pic;
        }
        refresh=false;ReportThumbs();Pump();
    }
    // The integer row number belongs to one scan only. Keep at most the last
    // 96 successful tiles across F5, matched in RAM against the new inventory.
    sealed class SavedTile {
        public BitmapSource Image;
        public int Orientation;
        public int OriginalPose;
        public uint Width,Height;
        public bool Detail,Screen;
    }
    Dictionary<Tuple<int,string,string,long,long>,SavedTile> previousTiles=
        new Dictionary<Tuple<int,string,string,long,long>,SavedTile>();
    Tuple<int,string,string,long,long> TileKey(Media m){
        return Tuple.Create(folderId,m.SourceFolder,m.Name,m.Bytes,m.Modified);
    }
    bool CanReuse(Media m){return m.Eligible && folderId>0 && m.Modified!=0 && m.SourceFolder!=null;}
    Dictionary<Tuple<int,string,string,long,long>,SavedTile> SaveTiles(){
        var saved=new Dictionary<Tuple<int,string,string,long,long>,SavedTile>();
        foreach(var cached in images){
            var m=items[cached.Key];
            if(CanReuse(m))saved[TileKey(m)]=new SavedTile{Image=cached.Value,Orientation=m.TileOrientation,
                OriginalPose=m.OriginalPose,Width=m.OriginalWidth,Height=m.OriginalHeight,
                Detail=m.FromDetail,Screen=m.ScreenTag};
        }
        return saved;
    }
    void RestoreTile(Media m){
        SavedTile prior;
        if(previousTiles.Count==0 || !CanReuse(m) || !previousTiles.TryGetValue(TileKey(m),out prior))return;
        previousTiles.Remove(TileKey(m));
        m.TileOrientation=prior.Orientation;m.FromDetail=prior.Detail;m.ScreenTag=prior.Screen;
        m.OriginalPose=prior.OriginalPose;m.OriginalWidth=prior.Width;m.OriginalHeight=prior.Height;
        ClassifyShape(m,prior.Image.PixelWidth,prior.Image.PixelHeight);
        Remember(m,prior.Image);
    }
    int orienting=-1;
    long afterScroll;
    void DelayOrientation(){afterScroll=retries.ElapsedMilliseconds+450;}
    bool RequestOrientation(){
        long now=retries.ElapsedMilliseconds;
        if(listing || orienting>=0 || now<afterScroll || preview!=null || IsChoosing() || anchor>=0 || autoRun ||
           page!="Gallery" || reader==null || first<0 || window.WindowState==WindowState.Minimized ||
           scroll.ViewportHeight<=0 || !(tiles.ItemHeight>0) || OpenPanel("Overlay"))return false;
#if !ZV_TRIAL_TEST
        if(!window.IsActive)return false;
#endif
        // Realize keeps additional rows above/below the scroll viewport.
        // Never open a header for those, for a search candidate or a video.
        for(int i=0;i<realized.Count;++i){
            var m=realized[i];
            if(!m.Eligible || m.Movie || m.Kind=="GIF" || m.Kind=="WebP" || m.FromDetail ||
               m.TileOrientation!=0 || m.HeaderChecked || now<m.HeaderRetryAt || m.Picture.Source==null)continue;
            double top=(first+i/columns)*tiles.ItemHeight-scroll.VerticalOffset;
            if(top>=scroll.ViewportHeight || top+tiles.ItemHeight-9<=0)continue;
            // Picture supplies the brush. Only Frame is in the actual visual tree.
            if(m.Frame.ActualHeight<=0 || !m.Frame.IsDescendantOf(scroll))continue;
            var origin=m.Frame.TranslatePoint(new Point(),scroll);
            if(origin.Y>=scroll.ViewportHeight || origin.Y+m.Frame.ActualHeight<=0)continue;
            orienting=m.Id;
            if(!listing)testingThumbs=true;
            // A neutral tag warrants a property check only. Content filters
            // never read any originals, including those matching the search.
            Send((m.NeutralThumbnail || UsesShape?"POSE ":"ORIENT ")+m.Id);return true;
        }
        return false;
    }
    static int ResolveTilePose(int own,int width,int height,int original,uint w,uint h){
        // A non-trivial tag in the thumbnail describes its own pixels.
        // A neutral tag often describes only the generated JPEG.
        if(own>1 && own<=8)return own;
        if(original<1 || original>8)return 0;
        if(original<5)return original;
        if(width==height)return 1;
        if(w==0 || h==0 || w==h)return width>height?original:1;
        return (w>h)==(width>height)?original:1;
    }
    static BitmapSource UprightTile(Media m,BitmapSource source,int own){
        m.TileOrientation=ResolveTilePose(own,source.PixelWidth,source.PixelHeight,
            m.OriginalPose,m.OriginalWidth,m.OriginalHeight);
        return OrientPhoto(source,m.TileOrientation);
    }
    void ApplyOrientation(string[] p){
        int id=int.Parse(p[1]),angle=int.Parse(p[2]);
        if(orienting!=id || angle<0 || angle>8)throw new FormatException();
        orienting=-1;testingThumbs=false;
        var m=items[id];
        if(p[5]=="1"){
            m.HeaderChecked=true;
            BitmapSource source;
            if(angle!=0 && m.TileOrientation==0 && !m.FromDetail){
                m.OriginalPose=angle;m.OriginalWidth=uint.Parse(p[3]);m.OriginalHeight=uint.Parse(p[4]);
                if(images.TryGetValue(m.Id,out source)){
                    var pic=UprightTile(m,source,0);
                    Remember(m,pic);ClassifyShape(m,pic.PixelWidth,pic.PixelHeight);
                }
            }
        }else{
            m.HeaderMisses=Math.Min(5,m.HeaderMisses+1);
            m.HeaderRetryAt=retries.ElapsedMilliseconds+(1500<<m.HeaderMisses);
            afterScroll=retries.ElapsedMilliseconds+1000;
        }
        view.Dispatcher.BeginInvoke(new Action(Pump),DispatcherPriority.Background);
    }
    void RecoveredThumbs(){
        if(lostInRow>=6){
            foreach(var m in realized)if(Missing(m)){
                m.RetryAt=0;m.Misses=0;m.Requested=false;
            }
        }
        lostInRow=0;holdThumbs=0;
    }
    // Missing is transient. Give each visible tile a first attempt before retrying,
    // then space out requests while the phone is unavailable. Only one owner of
    // the WPD session can issue a request. During scanning it is the PAGE reply.
    readonly System.Diagnostics.Stopwatch retries=System.Diagnostics.Stopwatch.StartNew();
    long nextThumbCheck,holdThumbs;
    int lostInRow;
    void ResetThumbs(){
        nextThumbCheck=holdThumbs=lostInRow=0;
        Visible("ThumbNotice",false);
    }
    bool Missing(Media m){return m.Eligible && m.Picture!=null && m.Picture.Source==null;}
    IEnumerable<Media> NeededThumbs(){
        long now=retries.ElapsedMilliseconds;
        if(now<holdThumbs)return Enumerable.Empty<Media>();
        return realized.Where(m=>Missing(m) && m.RetryAt<=now).OrderBy(m=>m.Misses).ThenBy(m=>m.RetryAt);
    }
    void ReportThumbs(){
        // Brief misses recover silently. Avoid a shifting layout for single slow tiles.
        bool stalled=lostInRow>=6 && realized.Any(m=>Missing(m) && m.Misses!=0);
        Visible("ThumbNotice",stalled);
        if(stalled)T("ThumbNotice").Text="Reintentando las miniaturas… Si el iPhone está bloqueado, desbloquéalo.";
    }
    void CheckVisibleThumbs(){
        long now=retries.ElapsedMilliseconds;
        if(now<nextThumbCheck || now<holdThumbs || page!="Gallery" || listing || testingThumbs ||
           preview!=null || reader==null || window.WindowState==WindowState.Minimized)return;
        nextThumbCheck=now+600;Pump();
    }
    void Pump(){
        if(removalDialog || removing)return;
        if(page!="Gallery" || listing || saving || testingThumbs || copying || reader==null || !configured)return;
        if(detailId>=0 || RequestDetail() || preview!=null)return;
        if(retries.ElapsedMilliseconds<holdThumbs)return;
        Media next=NeededThumbs().FirstOrDefault();
        if(next==null && RequestOrientation())return;
        if(next==null)next=NextType();
        if(next==null)return;
        testingThumbs=true;thumbId=next.Id;
        Send("PREVIEW "+thumbId);
    }
    void Thumb(string[] p){
        int id=int.Parse(p[1]);var m=items[id];
        if(id==thumbId){testingThumbs=false;thumbId=-1;}
        bool ok=false;
        if(p[0]=="THUMB"){
            try{
                using(var stream=new MemoryStream(Hex(p[2]))){
                    int own=0;
                    var pic=DecodePhoto(stream,480,delegate(bool marked){if(marked)m.ScreenTag=true;},delegate(int v){own=v;},true);
                    if(own<=1 && p.Length>3)own=int.Parse(p[3]);
                    m.NeutralThumbnail=own==1;
                    pic=UprightTile(m,pic,own);
                    m.FromDetail=false;
                    ClassifyShape(m,pic.PixelWidth,pic.PixelHeight);
                    if(m.Tile!=null || InFilter(m))Remember(m,pic);
                    ok=true;
                }
            }catch{ok=false;}
        }
        m.CheckedShape=true;
        if(ok){
            RecoveredThumbs();m.Misses=0;m.Requested=false;m.RetryAt=0;
        }else{
            m.Requested=true;
            m.Misses=Math.Min(6,m.Misses+1);
            long now=retries.ElapsedMilliseconds;
            m.RetryAt=now+Math.Min(12000,1500<<(m.Misses-1));
            // One probe per pause during a sustained outage. When any
            // succeeds the other visible gaps become eligible immediately.
            if(++lostInRow>=6){
                holdThumbs=now+2500;
                foreach(var gap in realized)if(Missing(gap))gap.RetryAt=Math.Min(gap.RetryAt,holdThumbs);
            }
        }
        ReportThumbs();ReceivedType(m);
        view.Dispatcher.BeginInvoke(new Action(Pump),DispatcherPriority.Background);
    }
    void Tile(Media m){
        var button=new Button{Background=Brushes.Transparent,Padding=new Thickness(0),Margin=new Thickness(0,0,9,10),
            Tag=m,IsEnabled=m.Eligible,ToolTip=m.Name+"  ·  "+m.Date+"  ·  "+(m.Bytes==0?"Tamaño desconocido":Size(m.Bytes))};
        var template=new ControlTemplate(typeof(Button));
        template.VisualTree=new FrameworkElementFactory(typeof(ContentPresenter));
        button.Template=template;
        System.Windows.Automation.AutomationProperties.SetName(button,m.Name);
        var frame=new Border{BorderThickness=new Thickness(2),CornerRadius=new CornerRadius(8),
            BorderBrush=Brushes.Transparent,Background=ColorBrush("#222223"),ClipToBounds=true};
        var g=new Grid{Margin=new Thickness(6,5,6,6)};
        g.RowDefinitions.Add(new RowDefinition());
        g.RowDefinitions.Add(new RowDefinition{Height=GridLength.Auto});
        g.RowDefinitions.Add(new RowDefinition{Height=GridLength.Auto});
        var badge=new StackPanel{HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center};
        badge.Children.Add(new DrawingPath{
            Data=Geometry.Parse(m.Movie?"M2 3 H30 V23 H2 Z M13 8 L21 13 L13 18 Z":"M1 2 H31 V24 H1 Z M2 20 L11 10 L20 19 24 15 31 22 M20 8 A2 2 0 1 1 24 8 A2 2 0 1 1 20 8"),
            Stroke=Quiet,StrokeThickness=1.6,StrokeLineJoin=PenLineJoin.Round,HorizontalAlignment=HorizontalAlignment.Center});
        g.Children.Add(badge);
        var picture=new Image();
        var tick=new TextBlock{Text="✓",Foreground=Brushes.Transparent,FontSize=12,FontWeight=FontWeights.Bold,VerticalAlignment=VerticalAlignment.Center,HorizontalAlignment=HorizontalAlignment.Center};
        var mark=new Border{Child=tick,Width=18,Height=18,CornerRadius=new CornerRadius(9),BorderThickness=new Thickness(1),
            VerticalAlignment=VerticalAlignment.Top,HorizontalAlignment=HorizontalAlignment.Right};
        g.Children.Add(mark);
        var name=new TextBlock{Text=m.Name,TextTrimming=TextTrimming.CharacterEllipsis,FontWeight=FontWeights.SemiBold,Margin=new Thickness(2,2,2,2)};
        Grid.SetRow(name,1);g.Children.Add(name);
        string info=m.Eligible?m.Kind+"   ·   "+Size(m.Bytes):"Sin identificar";
        var size=new TextBlock{Text=info,FontSize=11.5,Foreground=Quiet,Margin=new Thickness(2,0,0,0)};
        if(m.Match!=Hint.None){
            string state=m.Match==Hint.Present?"En el PC":m.Match==Hint.Legacy?"Copia anterior":
                m.Match==Hint.Missing?"Falta en PC":"Revisar";
            size.Text=state+"  ·  "+Size(m.Bytes);
            size.Foreground=ColorBrush(m.Match==Hint.Present?"#69DDB2":m.Match==Hint.Legacy?"#ACCBFA":"#FFC17A");
            button.ToolTip=button.ToolTip+Environment.NewLine+(m.Match==Hint.Present?
                "Coinciden nombre, tamaño, formato y fecha del iPhone. Al continuar se comprobará el contenido del PC.":
                m.Match==Hint.Legacy?"Copia anterior. Se comparará una vez por USB.":
                m.Match==Hint.Missing?"La copia no está en la carpeta. Selecciona para recuperarla.":"Se requiere comparación por USB.");
        }
        Grid.SetRow(size,2);g.Children.Add(size);
        var art=new Grid();
        art.Children.Add(g);
        // A phone-sized thumbnail is often only 74 pixels wide. Fitting the
        // whole frame avoids magnifying and clipping its middle third.
        var imageBrush=new ImageBrush{Stretch=Stretch.Uniform};
        RenderOptions.SetBitmapScalingMode(art,BitmapScalingMode.HighQuality);
        g.SetBinding(UIElement.VisibilityProperty,new System.Windows.Data.Binding("Source"){
            Source=picture,Converter=new ImageVisibility(),ConverterParameter="fallback"});
        System.Windows.Data.BindingOperations.SetBinding(imageBrush,ImageBrush.ImageSourceProperty,
            new System.Windows.Data.Binding("Source"){Source=picture,Mode=System.Windows.Data.BindingMode.OneWay});
        art.Children.Add(new Border{Background=imageBrush,CornerRadius=new CornerRadius(7)});
        g.Children.Remove(mark);mark.Margin=new Thickness(0,7,7,0);art.Children.Add(mark);
        if(m.Movie || m.Match!=Hint.None){
            var infoBadge=new Border{VerticalAlignment=VerticalAlignment.Bottom,HorizontalAlignment=HorizontalAlignment.Left,
                Background=ColorBrush("#DA121214"),Margin=new Thickness(6),CornerRadius=new CornerRadius(5),Padding=new Thickness(5,2,5,2),
                Child=new TextBlock{Text=(m.Movie?"▶  ":"")+(m.Match==Hint.Present?"✓":m.Match==Hint.Missing?"Falta":
                       m.Match==Hint.None?m.Kind:"Revisar"),FontSize=11,Foreground=m.Match==Hint.Present?ColorBrush("#69DDB2"):Brushes.White}};
            art.Children.Add(infoBadge);
            infoBadge.SetBinding(UIElement.VisibilityProperty,new System.Windows.Data.Binding("Source"){
                Source=picture,Converter=new ImageVisibility()});
        }
        frame.Child=art;button.Content=frame;
        m.Tile=button;m.Tick=tick;m.Frame=frame;m.Mark=mark;m.Picture=picture;
        if(!m.Eligible)button.Opacity=.45;
        button.Click+=delegate{
            if(!button.IsMouseOver){Toggle(m);return;}
            Point hit=Mouse.GetPosition(mark);
            bool onCheck=hit.X>=-9 && hit.Y>=-9 && hit.X<27 && hit.Y<27;
            if(onCheck || Keyboard.Modifiers.HasFlag(ModifierKeys.Control))Toggle(m);
            else Preview(m);
        };
        button.MouseEnter+=delegate{if(!m.Chosen && m.Frame!=null)m.Frame.BorderBrush=ColorBrush("#6C6C70");};
        button.MouseLeave+=delegate{if(!m.Chosen && m.Frame!=null)m.Frame.BorderBrush=Brushes.Transparent;};
    }
    sealed class ImageVisibility:System.Windows.Data.IValueConverter {
        public object Convert(object value,Type type,object arg,System.Globalization.CultureInfo culture){
            bool picture=value is ImageSource;
            return (arg==null?picture:!picture)?Visibility.Visible:Visibility.Collapsed;
        }
        public object ConvertBack(object value,Type type,object arg,System.Globalization.CultureInfo culture){
            throw new NotSupportedException();
        }
    }
    void Toggle(Media m){
        if(!m.Eligible)return;
        if(streaming)interacted=true;
        m.Chosen=!m.Chosen;
        UpdateChoice("");
    }
    void Mark(Media m){
        m.Frame.BorderBrush=m.Chosen?Accent:Brushes.Transparent;
        m.Mark.Background=m.Chosen?Accent:ColorBrush("#A31B1B1C");
        m.Mark.BorderBrush=m.Chosen?Accent:Quiet;
        m.Tick.Foreground=m.Chosen?Brushes.Black:Brushes.Transparent;
        System.Windows.Automation.AutomationProperties.SetHelpText(m.Tile,m.Chosen?"Seleccionado":"Sin seleccionar");
    }
    void UpdateChoice(string note){
        foreach(var m in realized)Mark(m);
        var chosen=items.Where(x=>x.Chosen).ToList();
        int hidden=chosen.Count(x=>!InFilter(x));
        T("Picked").Text=chosen.Count==0?"Sin selección":
            (view.ActualWidth<940?chosen.Count.ToString():chosen.Count==1?"1 seleccionado":chosen.Count+" seleccionados")+"  ·  "+Size(chosen.Sum(x=>x.Bytes));
        T("Limit").Text=hidden>0?hidden+" fuera del filtro actual":"Ctrl + clic o arrastre en bloque";
        T("Limit").Foreground=hidden>0?ColorBrush("#FF8969"):Quiet;
        Visible("ClearSelection",chosen.Count>0);
        Visible("ClearRead",chosen.Count>0);
        Visible("SelectRead",shown.Any(x=>x.Eligible && !x.Chosen));
        Visible("ChooseAll",shown.Any(x=>x.Eligible && !x.Chosen));
        B("Copy").IsEnabled=chosen.Count>0 && hidden==0 && !listing && !streaming;
        B("Remove").IsEnabled=B("Copy").IsEnabled && !autoRun && !copying && !saving && scanErrors==0 && !removing;
        B("Remove").ToolTip=scanErrors!=0?"Actualiza la fototeca para completar la lectura.":
            hidden>0?"Hay elementos seleccionados fuera del filtro.":"Revisar la selección antes de eliminarla del iPhone";
        ToolTipService.SetShowOnDisabled(B("Remove"),true);
        if(hidden>0 && note=="")note="Hay archivos seleccionados fuera de este filtro. Quita los filtros para revisarlos antes de copiar.";
        int known=chosen.Count(x=>x.Match==Hint.Present);
        int legacy=chosen.Count(x=>x.Match==Hint.Legacy);
        int compare=chosen.Count(x=>x.Match==Hint.Compare);
        int recover=chosen.Count(x=>x.Match==Hint.Missing);
        bool strictMode=strict.IsChecked==true;
        int review=known+legacy+compare;
        string caption=galleryNote;
        if(!streaming && scanErrors==0 && chosen.Count==0 && items.Any(x=>x.Match==Hint.Present || x.Match==Hint.Legacy))
            caption="El historial reconoce "+items.Count(x=>x.Match==Hint.Present || x.Match==Hint.Legacy)+
                " de "+items.Count+" elementos. Marca con el círculo o con Ctrl y arrastre.";
        if(recover>0)caption="Tu selección incluye copias que faltan en el PC. Se recuperarán al continuar.";
        else if(strictMode && review>0)caption="Se leerán los archivos completos por USB. Las copias idénticas se conservarán sin volver a escribirlas.";
        else if(legacy>0)caption=(legacy==1?"Hay una copia anterior en el PC. La compararemos":legacy+" copias anteriores en el PC. Las compararemos")+" una vez por USB para acelerar las siguientes comprobaciones.";
        else if(compare>0)caption="Hay coincidencias dudosas. Se compararán por USB antes de decidir si hay algo que copiar.";
        else if(known>0 && known==chosen.Count)caption="El historial reconoce toda la selección. Se comprobarán las copias del PC. Activa «Comparar por USB» para leer también el iPhone.";
        else if(known>0)caption=known+(known==1?" archivo figura":" archivos figuran")+" en el PC. Se comprobarán las copias existentes y se guardará lo nuevo.";
        else if(strictMode)caption="Comparación completa activada. Se leerá el contenido del iPhone aunque haya una copia en el PC.";
        B("Copy").Content=chosen.Count==0?"Copiar selección":review==chosen.Count?
            (!strictMode && known==chosen.Count?"Comprobar en el PC":"Comparar por USB"):
            recover==chosen.Count?"Recuperar selección":review+recover>0?"Revisar y copiar":
            chosen.Count==1?"Copiar 1 archivo":"Copiar "+chosen.Count+" archivos";
        T("Summary").Text=note==""?caption:note;T("Summary").Foreground=note==""?Quiet:ColorBrush("#FF906F");
    }
    static int Clamp(int x,int a,int b){return Math.Max(a,Math.Min(b,x));}
    int anchor=-1;
    HashSet<int> before=new HashSet<int>();
    void Down(object sender,MouseButtonEventArgs e){
        if(!Keyboard.Modifiers.HasFlag(ModifierKeys.Control))return;
        var pt=e.GetPosition(tiles);
        int local=realized.FindIndex(m=>m.Eligible && new Rect(m.Tile.TranslatePoint(new Point(),tiles),m.Tile.RenderSize).Contains(pt));
        anchor=local<0?-1:local+first*columns;
        if(anchor<0)return;
        before=new HashSet<int>(items.Where(m=>m.Chosen).Select(m=>m.Id));
        e.Handled=true;
        tiles.CaptureMouse();Drag(false);
    }
    void Move(object sender,MouseEventArgs e){if(anchor>=0)Drag(false);}
    void Up(object sender,MouseButtonEventArgs e){if(anchor>=0){EndDrag();e.Handled=true;}}
    void EndDrag(){anchor=-1;if(tiles.IsMouseCaptured)tiles.ReleaseMouseCapture();}
    void Drag(bool tick){
        if(anchor<0 || !tiles.IsMouseCaptured || Mouse.LeftButton!=MouseButtonState.Pressed){EndDrag();return;}
        Point p=Mouse.GetPosition(scroll);
        if(tick){
            if(p.Y<24)scroll.ScrollToVerticalOffset(scroll.VerticalOffset-14);
            else if(p.Y>scroll.ViewportHeight-24)scroll.ScrollToVerticalOffset(scroll.VerticalOffset+14);
            else return;
        }
        int col=Clamp((int)(p.X/tiles.ItemWidth),0,columns-1);
        int row=Clamp((int)((scroll.VerticalOffset+Math.Max(0,Math.Min(scroll.ViewportHeight-1,p.Y)))/tiles.ItemHeight),0,(shown.Count-1)/columns);
        DragTo(col,row);
    }
    void DragTo(int col,int row){
        int ax=anchor%columns,ay=anchor/columns;
        bool on=!before.Contains(shown[anchor].Id);
        for(int i=0;i<shown.Count;i++){
            int x=i%columns,y=i/columns;
            bool hit=shown[i].Eligible && x>=Math.Min(col,ax) && x<=Math.Max(col,ax) && y>=Math.Min(row,ay) && y<=Math.Max(row,ay);
            shown[i].Chosen=hit?on:before.Contains(shown[i].Id);
        }
        UpdateChoice("");
    }
}
