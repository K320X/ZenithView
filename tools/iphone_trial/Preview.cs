// Only an explicit click requests a full preview. Gallery orientation probes
// return a transform, never the original or its header.
using System;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Input;
using System.Windows.Threading;
using System.Threading.Tasks;
internal sealed partial class Trial {
    int detailId=-1,viewGeneration;
    bool requestDetail,cancelDetail,seeking,wasPlaying;
    double mediaAspect;
    PhoneVideo movie;
    readonly DispatcherTimer frames=new DispatcherTimer(DispatcherPriority.Background);
    static bool IsScreenTag(BitmapMetadata tags){
        if(tags==null)return false;
        foreach(string key in new[]{"/app1/ifd/exif/{ushort=37510}","/ifd/exif/{ushort=37510}","/eXIf/ifd/exif/{ushort=37510}"}){
            try{
                object value=tags.GetQuery(key);
                var bytes=value as byte[];
                if(value is BitmapMetadataBlob)bytes=((BitmapMetadataBlob)value).GetBlobValue();
                string text=value as string;
                if(bytes!=null && bytes.Length<=128)text=System.Text.Encoding.ASCII.GetString(bytes).Replace("\0","");
                if(text=="Screenshot" || text=="ASCIIScreenshot")return true;
            }catch(Exception){}
        }
        return false;
    }
    static BitmapSource DecodePhoto(Stream source,int edge,Action<bool> tag=null,Action<int> pose=null,bool thumbnail=false){
        var info=BitmapFrame.Create(source,BitmapCreateOptions.DelayCreation,BitmapCacheOption.None);
        int width=info.PixelWidth,height=info.PixelHeight,orientation=0;
        if(width<1 || height<1 || (long)width*height>200000000)throw new FormatException();
        try{
            var tags=info.Metadata as BitmapMetadata;
            if(tag!=null)tag(IsScreenTag(tags));
            if(tags!=null)foreach(string query in new[]{"/app1/ifd/{ushort=274}","/ifd/{ushort=274}","/eXIf/ifd/{ushort=274}"}){
                try{
                    int o=Convert.ToInt32(tags.GetQuery(query));
                    if(o>0 && o<=8){orientation=o;break;}
                }catch(Exception){}
            }
        }catch(Exception){}
        source.Position=0;
        var image=new BitmapImage();
        image.BeginInit();image.CacheOption=BitmapCacheOption.OnLoad;
        if(Math.Max(width,height)>edge){
            if(width>height)image.DecodePixelWidth=edge;else image.DecodePixelHeight=edge;
        }
        image.StreamSource=source;image.EndInit();
        if(Math.Max(image.PixelWidth,image.PixelHeight)>edge)throw new FormatException();
        image.Freeze();
        if(pose!=null)pose(orientation);
        return thumbnail?image:OrientPhoto(image,orientation);
    }
    static BitmapSource OrientPhoto(BitmapSource image,int orientation){
        if(orientation<2 || orientation>8)return image;
        var transform=new TransformGroup();
        if(orientation==2 || orientation==5 || orientation==7)transform.Children.Add(new ScaleTransform(-1,1));
        if(orientation==4)transform.Children.Add(new ScaleTransform(1,-1));
        int angle=orientation==3?180:(orientation==5 || orientation==8)?270:
            (orientation==6 || orientation==7)?90:0;
        if(angle!=0)transform.Children.Add(new RotateTransform(angle));
        var rotated=new TransformedBitmap(image,transform);
        rotated.Freeze();return rotated;
    }
    void Remember(Media m,BitmapSource src){
        if(!images.ContainsKey(m.Id))recent.Enqueue(m.Id);
        images[m.Id]=src;m.Requested=false;m.Misses=0;m.RetryAt=0;
        while(recent.Count>96)images.Remove(recent.Dequeue());
        if(m.Picture!=null)m.Picture.Source=src;
    }
    void RememberDetail(Media m,BitmapSource source){
        // Draw into a detached small surface. A TransformedBitmap would pin
        // the larger photo (or a changing movie surface) for each cached tile.
        if(!items.Contains(m))return;
        double scale=Math.Min(1,480.0/Math.Max(source.PixelWidth,source.PixelHeight));
        int w=Math.Max(1,(int)Math.Round(source.PixelWidth*scale)),h=Math.Max(1,(int)Math.Round(source.PixelHeight*scale));
        var visual=new DrawingVisual();
        RenderOptions.SetBitmapScalingMode(visual,BitmapScalingMode.HighQuality);
        using(var dc=visual.RenderOpen())dc.DrawImage(source,new Rect(0,0,w,h));
        var thumb=new RenderTargetBitmap(w,h,96,96,PixelFormats.Pbgra32);
        thumb.Render(visual);thumb.Freeze();m.FromDetail=true;Remember(m,thumb);
        RecoveredThumbs();
        ClassifyShape(m,source.PixelWidth,source.PixelHeight);
        ReportThumbs();
    }
    void BindPreview(){
        BindVolume();
        B("CancelView").Click+=delegate{HidePreview();};
        view.SizeChanged+=delegate{FitPreview();};
        B("PlayPreview").Click+=delegate{ToggleVideo();};
        Part<Image>("PreviewImage").MouseLeftButtonUp+=delegate{ToggleVideo();};
        window.PreviewKeyDown+=delegate(object sender,KeyEventArgs e){
            if(movie!=null && e.Key==Key.Space && !B("PreviewSpeaker").IsKeyboardFocused){
                if(!e.IsRepeat)ToggleVideo();e.Handled=true;
            }
        };
        var seek=Part<Grid>("ViewSeek");
        seek.MouseLeftButtonDown+=delegate(object sender,MouseButtonEventArgs e){
            if(movie==null || movie.Duration<=0 || !seek.CaptureMouse())return;
            seeking=true;wasPlaying=!movie.Paused;movie.Pause(true);
            Scrub(e.GetPosition(seek).X,false);e.Handled=true;
        };
        seek.MouseMove+=delegate(object sender,MouseEventArgs e){
            if(seeking)Scrub(e.GetPosition(seek).X,false);
        };
        seek.MouseLeftButtonUp+=delegate(object sender,MouseButtonEventArgs e){
            if(!seeking)return;
            Scrub(e.GetPosition(seek).X,true);seek.ReleaseMouseCapture();e.Handled=true;
        };
        seek.LostMouseCapture+=delegate{
            if(seeking && wasPlaying && movie!=null)movie.Pause(false);
            seeking=false;
        };
        frames.Interval=TimeSpan.FromMilliseconds(16);
        frames.Tick+=delegate{UpdateFrame();};
    }
    void FitPreview(){
        if(mediaAspect<=0 || view.ActualWidth<=40 || view.ActualHeight<=40)return;
        var zoom=Part<Grid>("Zoom");
        double w=Math.Min(view.ActualWidth-40,(view.ActualHeight-40)*mediaAspect);
        zoom.Width=Math.Floor(w);zoom.Height=Math.Floor(w/mediaAspect);
    }
    void Preview(Media m){
        if(page!="Gallery" || !m.Eligible || preview!=null || reader==null || copying || saving)return;
        if(streaming)interacted=true;
        ++viewGeneration;
        preview=m;requestDetail=true;
        Visible("Overlay",true);
        Part<Grid>("WorkspaceRoot").IsEnabled=false;
        mediaAspect=0;
        var zoom=Part<Grid>("Zoom");zoom.Width=zoom.Height=Double.NaN;
        Visible("ViewStatus",true);Visible("ViewProgress",true);Visible("MovieBar",false);
        B("ClosePreview").Opacity=1;
        T("ViewTitle").Text=m.Movie?"Abriendo el vídeo":"Abriendo la foto";
        T("ViewAmount").ToolTip=null;
        T("ViewAmount").Text=indexing?"Comprobando el historial…":"Leyendo por USB  ·  "+Size(m.Bytes);
        B("CancelView").Content="Cancelar";B("CancelView").Focus();
        viewMeter.Set(0,m.Bytes,true);
        Pump();
    }
    bool RequestDetail(){
        if(!requestDetail || preview==null || detailId>=0 || reader==null)return false;
        detailId=preview.Id;requestDetail=false;cancelDetail=false;
        T("ViewAmount").Text="Leyendo por USB  ·  "+Size(preview.Bytes);
        Send("VIEW "+detailId);return true;
    }
    void DetailResponse(string[] p){
        if(detailId<0)throw new FormatException();
        bool active=!cancelDetail && preview!=null && preview.Id==detailId;
        if(p[0]=="VIEWREAD"){
            if(!active){Send("CANCEL");return;}
            long read=long.Parse(p[1]);
            if(read<0 || read>preview.Bytes)throw new FormatException();
            viewMeter.Set(read,preview.Bytes);
            T("ViewAmount").Text=p.Length>2 && p[2]=="retry"?"Reintentando la lectura por USB…":
                Size(read)+" de "+Size(preview.Bytes)+"  ·  USB";
            Send("MORE");return;
        }
        if(int.Parse(p[1])!=detailId)throw new FormatException();
        if(p[0]=="VIEWFILE"){
            Guid token;
            if(!active || !Guid.TryParseExact(p[2],"B",out token)){Send("CANCEL");return;}
#if ZV_TRIAL_TEST
            var root=Path.Combine(Directory.GetCurrentDirectory(),"TestData");
#else
            var root=ReaderPackage.Data;
#endif
            var path=Path.Combine(root,"vista-"+token.ToString("B").ToUpperInvariant()+".tmp");
            FileStream source=null;
            try{
                source=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete,65536,FileOptions.RandomAccess);
                if(source.Length!=preview.Bytes)throw new InvalidDataException();
            }catch{
                if(source!=null)source.Dispose();
                Send("CANCEL");ViewError("No se pudo leer el archivo temporal.");return;
            }
            Send("TAKEN");
            if(preview==null){source.Dispose();return;}
            Visible("ViewProgress",false);T("ViewAmount").Text="Preparando la vista previa…";
            LoadDetail(source,preview,viewGeneration);return;
        }
        detailId=-1;
        if(active && p[2]!="ok" && p[2]!="cancelled"){
            ViewError(DetailReason(p[2]));
            if(p.Length>3)T("ViewAmount").ToolTip="USB  ·  "+p[3];
        }
        if(preview==null)Part<Grid>("WorkspaceRoot").IsEnabled=true;
        Pump();
    }
    static string DetailReason(string code){
        switch(code){
            case "space":return "No hay suficiente espacio temporal en el PC.";
            case "local":return "No se pudo preparar la vista en el PC. Comprueba el espacio y los permisos.";
            case "locked":return "Desbloquea el iPhone y permite el acceso a las fotos.";
            case "busy":return "El iPhone está ocupado. Espera un momento antes de abrir el archivo.";
            case "device":case "disconnected":return "Se perdió la conexión con este iPhone. Vuelve a conectarlo desbloqueado.";
            case "changed":return "El archivo ya no coincide con la lista. Actualiza la fototeca.";
            case "size":return "El tamaño recibido no coincide con el que indica el iPhone.";
            case "format":return "El iPhone entregó un formato distinto del anunciado. Se descartó la vista.";
            case "metadata":return "No se pudieron confirmar los datos del archivo. Desbloquea el iPhone y vuelve a intentarlo.";
            case "short":return "Solo llegó una parte del archivo. Vuelve a abrirlo con el iPhone desbloqueado.";
            case "open":return "No se pudo abrir este archivo por USB. Comprueba el acceso en el iPhone.";
            default:return "Se interrumpió la lectura por USB. Comprueba el cable y el acceso al iPhone.";
        }
    }
    async void LoadDetail(FileStream source,Media m,int ticket){
        try{
            if(!m.Movie){
                bool tagged=false;int sourcePose=0;
                var picture=await Task.Run(delegate{using(source)return DecodePhoto(source,3072,
                    delegate(bool value){tagged=value;},delegate(int value){sourcePose=value;});});
                if(ticket!=viewGeneration)return;
                if(sourcePose!=0){
                    // Remember encoded axes, not a transform to apply blindly
                    // to the next thumbnail returned after cache eviction.
                    m.OriginalPose=sourcePose;
                    m.OriginalWidth=(uint)(sourcePose>=5?picture.PixelHeight:picture.PixelWidth);
                    m.OriginalHeight=(uint)(sourcePose>=5?picture.PixelWidth:picture.PixelHeight);
                }
                m.ScreenTag=tagged;
                mediaAspect=(double)picture.PixelWidth/picture.PixelHeight;FitPreview();
                Part<Image>("PreviewImage").Source=picture;
                RememberDetail(m,picture);Visible("ViewStatus",false);
                B("ClosePreview").Opacity=Part<Grid>("Zoom").IsMouseOver?1:0;B("ClosePreview").Focus();
            }else{
                await Task.Run((Action)PhoneVideo.Prepare);
                if(ticket!=viewGeneration){source.Dispose();return;}
                movie=new PhoneVideo(source,previewSound.Level,previewSound.Muted);
                PaintVolume();frames.Start();
            }
        }catch{
            source.Dispose();
            if(ticket==viewGeneration)ViewError(m.Movie?"No se pudo decodificar este vídeo con el reproductor de ZenithView.":
                "Windows no pudo decodificar esta imagen. Comprueba que admite su formato.");
        }
    }
    void ViewError(string message){
        StopMovie();
        Visible("ViewProgress",false);Visible("ViewStatus",true);
        T("ViewTitle").Text="Vista previa no disponible";
        T("ViewAmount").Text=message;B("CancelView").Content="Cerrar";
    }
    void StopMovie(){
        frames.Stop();seeking=false;
        ResetVolumePanel();
        if(Part<Grid>("ViewSeek").IsMouseCaptured)Part<Grid>("ViewSeek").ReleaseMouseCapture();
        Visible("MovieBar",false);
        if(movie!=null){movie.Dispose();movie=null;}
    }
    void CloseDetail(){
        ++viewGeneration;cancelDetail=true;requestDetail=false;mediaAspect=0;
        StopMovie();preview=null;
        Part<Image>("PreviewImage").Source=null;
        Part<Image>("PreviewImage").LayoutTransform=Transform.Identity;
        Part<Grid>("WorkspaceRoot").IsEnabled=detailId<0;
    }
    void HidePreview(){
        CloseDetail();Visible("Overlay",false);B("ClosePreview").Opacity=0;
        if(items.Count>0 && reader!=null){UpdateChoice("");Pump();}
    }
    void ToggleVideo(){
        if(movie==null || seeking)return;
        if(movie.Ended){movie.Seek(0);movie.Pause(false);}
        else movie.Pause(!movie.Paused);
    }
    static string Elapsed(double t){
        if(!(t>=0) || t>31536000)return "0:00";
        int n=(int)t;
        return (n>=3600?(n/3600)+":"+((n/60)%60).ToString("00"):(n/60).ToString())+":"+(n%60).ToString("00");
    }
    void Scrub(double x,bool apply){
        if(movie==null)return;
        double t=Math.Max(0,Math.Min(1,x/Math.Max(1,Part<Grid>("ViewSeek").ActualWidth)))*movie.Duration;
        ShowPosition(t);
        if(apply)movie.Seek(t);
    }
    void ShowPosition(double seconds){
        double duration=movie.Duration;
        Part<Border>("ViewElapsed").Width=duration>0?Part<Grid>("ViewSeek").ActualWidth*Math.Max(0,Math.Min(1,seconds/duration)):0;
        T("ViewClock").Text=Elapsed(seconds)+" / "+Elapsed(duration);
    }
    void UpdateFrame(){
        if(movie==null)return;
        try{
            movie.Render();
            if(movie.Frame==null)return;
            if(Part<Image>("PreviewImage").Source!=movie.Frame){
                var rotation=new RotateTransform(movie.Rotation);
                rotation.Freeze();
                var image=Part<Image>("PreviewImage");
                image.LayoutTransform=rotation;
                mediaAspect=(double)movie.Frame.PixelWidth/movie.Frame.PixelHeight;
                if(movie.Rotation==90 || movie.Rotation==270)mediaAspect=1/mediaAspect;
                FitPreview();image.Source=movie.Frame;
                RememberDetail(preview,movie.Rotation==0?(BitmapSource)movie.Frame:new TransformedBitmap(movie.Frame,rotation));
                Visible("ViewStatus",false);Visible("MovieBar",true);
                B("ClosePreview").Opacity=Part<Grid>("Zoom").IsMouseOver?1:0;B("ClosePreview").Focus();
            }
            bool paused=movie.Paused || movie.Ended;
            B("PlayPreview").Content=paused?"\uE768":"\uE769";
            B("PlayPreview").ToolTip=paused?"Reproducir":"Pausar";
            if(!seeking)ShowPosition(movie.Position);
        }catch{ViewError("No se pudo reproducir este vídeo.");}
    }
}
