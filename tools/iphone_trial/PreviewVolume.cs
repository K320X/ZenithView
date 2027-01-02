using System;
using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Threading;
using DrawingPath=System.Windows.Shapes.Path;

// Only the preview player uses these three values. Never store media or
// device identifiers and never adjust the Windows mixer.
internal struct PreviewSound {
    public int Level,Audible;
    public bool Muted;

    public static string Location {
        get{
#if ZV_TRIAL_TEST
            return Path.Combine("TestData","volumen.dat");
#else
            return Path.Combine(ReaderPackage.Data,"volumen.dat");
#endif
        }
    }
    public static PreviewSound Load(){
        var fallback=new PreviewSound{Level=100,Audible=100};
        try{
            using(var f=File.OpenRead(Location)){
                if(f.Length!=4 || f.ReadByte()!=1)return fallback;
                int level=f.ReadByte(),audible=f.ReadByte(),mute=f.ReadByte();
                if(level<0 || level>100 || audible<1 || audible>100 || mute<0 || mute>1 ||
                   (level==0 ? mute!=1 : level!=audible))return fallback;
                return new PreviewSound{Level=level,Audible=audible,Muted=mute!=0};
            }
        }catch(IOException){}catch(UnauthorizedAccessException){}
        return fallback;
    }
    public bool Store(){
        string dest=Location,tmp=dest+"."+Guid.NewGuid().ToString("N")+".tmp";
        try{
            Directory.CreateDirectory(Path.GetDirectoryName(dest));
            using(var f=new FileStream(tmp,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
                f.WriteByte(1);f.WriteByte((byte)Level);f.WriteByte((byte)Audible);f.WriteByte(Muted?(byte)1:(byte)0);
            }
            if(File.Exists(dest))File.Replace(tmp,dest,null);else File.Move(tmp,dest);
            return true;
        }catch(IOException){}catch(UnauthorizedAccessException){}
        try{File.Delete(tmp);}catch(IOException){}catch(UnauthorizedAccessException){}
        return false;
    }
}

internal sealed partial class Trial {
    PreviewSound previewSound=PreviewSound.Load();
    Slider volumeTrack;
    Grid volumePanel;
    readonly DispatcherTimer leaveVolume=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(150)};
    readonly DispatcherTimer saveVolume=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(320)};
    bool paintingVolume,volumeVisible,volumeDirty,adjustingVolume;
    int wheelRemainder;
    static readonly Geometry speakerFull=Geometry.Parse("M 11,6 Q 14,9 11,12 M 13.7,3.7 Q 19,9 13.7,14.3");
    static readonly Geometry speakerLow=Geometry.Parse("M 11,6 Q 14,9 11,12");
    static readonly Geometry speakerOff=Geometry.Parse("M 11.4,6.6 L 16.2,11.4 M 16.2,6.6 L 11.4,11.4");
    void BindVolume(){
        volumeTrack=Part<Slider>("PreviewVolume");
        volumePanel=Part<Grid>("VolumeFlyout");
        var speaker=B("PreviewSpeaker");
        Part<Grid>("Zoom").SizeChanged+=delegate{
            volumePanel.Height=Math.Min(134,Math.Max(84,Part<Grid>("Zoom").ActualHeight-91));
        };
        speaker.Click+=delegate{
            if(movie==null)return;
            int level=previewSound.Level==0?previewSound.Audible:previewSound.Level;
            ChangeSound(level,!previewSound.Muted);
            SaveSound();
            // A mouse click must not repurpose the next Space as "unmute".
            // Keep the keyboard action available when tabbing to the speaker.
            if(!(InputManager.Current.MostRecentInputDevice is KeyboardDevice))B("PlayPreview").Focus();
        };
        foreach(FrameworkElement part in new FrameworkElement[]{speaker,volumePanel}){
            part.MouseEnter+=delegate{ShowVolume(true);};
            part.MouseLeave+=delegate{QueueVolumeHide();};
            part.PreviewMouseWheel+=delegate(object sender,MouseWheelEventArgs e){
                if(movie==null || e.Delta==0)return;
                StepVolume(e.Delta);
                e.Handled=true;
            };
        }
        speaker.GotKeyboardFocus+=delegate{ShowVolume(true);};
        speaker.LostKeyboardFocus+=delegate{QueueVolumeHide();};
        volumeTrack.GotKeyboardFocus+=delegate{ShowVolume(true);};
        volumeTrack.LostKeyboardFocus+=delegate{QueueVolumeHide();};
        volumeTrack.PreviewMouseLeftButtonDown+=delegate(object sender,MouseButtonEventArgs e){
            if(movie==null || !volumeTrack.CaptureMouse())return;
            adjustingVolume=true;
            VolumeAt(e.GetPosition(volumeTrack).Y);
            e.Handled=true;
        };
        volumeTrack.MouseMove+=delegate(object sender,MouseEventArgs e){
            if(adjustingVolume)VolumeAt(e.GetPosition(volumeTrack).Y);
        };
        volumeTrack.PreviewMouseLeftButtonUp+=delegate(object sender,MouseButtonEventArgs e){
            if(!adjustingVolume)return;
            VolumeAt(e.GetPosition(volumeTrack).Y);
            volumeTrack.ReleaseMouseCapture();
            e.Handled=true;
        };
        volumeTrack.LostMouseCapture+=delegate{
            adjustingVolume=false;SaveSound();QueueVolumeHide();
        };
        volumeTrack.ValueChanged+=delegate{
            if(!paintingVolume && movie!=null)ChangeSound((int)Math.Round(volumeTrack.Value),false);
        };
        leaveVolume.Tick+=delegate{
            leaveVolume.Stop();
            if(!adjustingVolume && !volumePanel.IsMouseOver && !speaker.IsMouseOver &&
               !(InputManager.Current.MostRecentInputDevice is KeyboardDevice &&
                 (volumeTrack.IsKeyboardFocused || speaker.IsKeyboardFocused)))
                ShowVolume(false);
        };
        saveVolume.Tick+=delegate{SaveSound();};
        window.Deactivated+=delegate{ResetVolumePanel();};
    }
    void QueueVolumeHide(){
        leaveVolume.Stop();
        if(volumeVisible)leaveVolume.Start();
    }
    void VolumeAt(double y){
        double p=(y-6)/Math.Max(1,volumeTrack.ActualHeight-12);
        ChangeSound((int)Math.Round(100*(1-p)),false);
    }
    void StepVolume(int delta){
        wheelRemainder+=delta;
        int ticks=wheelRemainder/Mouse.MouseWheelDeltaForOneLine;
        wheelRemainder%=Mouse.MouseWheelDeltaForOneLine;
        if(ticks!=0)ChangeSound(previewSound.Level+ticks*5,false);
    }
    void ChangeSound(int level,bool mute){
        level=Math.Max(0,Math.Min(100,level));
        if(level==0)mute=true;
        if(movie==null || (level==previewSound.Level && mute==previewSound.Muted))return;
        if(movie.Sound(level,mute)){
            previewSound.Level=level;previewSound.Muted=mute;
            if(level>0)previewSound.Audible=level;
            volumeDirty=true;
            saveVolume.Stop();saveVolume.Start();
        }
        PaintVolume();
    }
    void SaveSound(){
        saveVolume.Stop();
        if(volumeDirty && previewSound.Store())volumeDirty=false;
    }
    void PaintVolume(){
        bool muted=previewSound.Muted;
        var color=ColorBrush(muted?"#FF554D":"#F4F4F4");
        Part<DrawingPath>("SpeakerBody").Fill=color;
        var waves=Part<DrawingPath>("SpeakerWaves");
        waves.Stroke=color;
        waves.Data=muted?speakerOff:previewSound.Level<45?speakerLow:speakerFull;
        AutomationProperties.SetName(B("PreviewSpeaker"),muted?"Activar sonido del vídeo":"Silenciar vídeo");
        volumeTrack.Foreground=ColorBrush(muted?"#909094":"#FF5429");
        T("VolumeAmount").Text=previewSound.Level+"%";
        paintingVolume=true;
        volumeTrack.Value=previewSound.Level;
        paintingVolume=false;
    }
    static DoubleAnimation VolumeMotion(double to,int ms){
        return new DoubleAnimation(to,TimeSpan.FromMilliseconds(ms)){
            EasingFunction=new CubicEase{EasingMode=EasingMode.EaseOut}
        };
    }
    void ShowVolume(bool open){
        leaveVolume.Stop();
        if(open==volumeVisible || (open && movie==null))return;
        volumeVisible=open;
        if(!open)wheelRemainder=0;
        if(open)volumePanel.Visibility=Visibility.Visible;
        var fade=VolumeMotion(open?1:0,open?145:105);
        if(!open)fade.Completed+=delegate{
            if(!volumeVisible)volumePanel.Visibility=Visibility.Collapsed;
        };
        volumePanel.BeginAnimation(UIElement.OpacityProperty,fade);
        volumePanel.RenderTransform.BeginAnimation(TranslateTransform.YProperty,VolumeMotion(open?0:7,open?170:105));
    }
    void ResetVolumePanel(){
        adjustingVolume=false;volumeVisible=false;wheelRemainder=0;
        if(volumeTrack.IsMouseCaptured)volumeTrack.ReleaseMouseCapture();
        leaveVolume.Stop();SaveSound();
        volumePanel.BeginAnimation(UIElement.OpacityProperty,null);
        volumePanel.RenderTransform.BeginAnimation(TranslateTransform.YProperty,null);
        volumePanel.Visibility=Visibility.Collapsed;
    }
}
