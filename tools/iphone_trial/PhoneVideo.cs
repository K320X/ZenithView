// Read-only, on-demand bridge to the same pinned x64 libmpv used by ZenithView.
// The only input URI addresses a held stream, never an iPhone name or a disk path.
using System;
using System.IO;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
internal sealed class PhoneVideo:IDisposable {
    const string Library="libmpv-2.dll";
    const string Digest="0CDEA144D82472C0FA7B74E6184D30CBEA123D2BCAD9F4F8DEC9BDED4FCCB62A";
    static readonly object gate=new object();
    static IntPtr module;
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] static extern IntPtr LoadLibraryEx(string path,IntPtr file,int flags);
    public static void Prepare(){
        lock(gate){
            if(module!=IntPtr.Zero)return;
            var local=Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
#if ZV_TRIAL_TEST
            var candidates=new[]{Path.Combine(local,"ZenithView-Dev","deps","mpv"),Path.Combine(local,"ZenithView")};
#else
            var homeDir=new DirectoryInfo(AppDomain.CurrentDomain.BaseDirectory);
            var installed=Path.Combine(local,"ZenithView");
            var candidates=homeDir.Parent!=null && homeDir.Name.Equals("iPhone",StringComparison.OrdinalIgnoreCase)
                ?new[]{homeDir.FullName,homeDir.Parent.FullName,installed}
                :new[]{homeDir.FullName,installed};
#endif
            foreach(string home in candidates){
                string path=Path.Combine(home,Library);
                if(!File.Exists(path))continue;
                using(var file=File.OpenRead(path))
                using(var sha=SHA256.Create()){
                    if(BitConverter.ToString(sha.ComputeHash(file)).Replace("-","")!=Digest)continue;
                    module=LoadLibraryEx(path,IntPtr.Zero,0x800);
                    if(module!=IntPtr.Zero)return;
                }
            }
            throw new DllNotFoundException(Library);
        }
    }
    // x64 Windows has one calling convention for the mpv C ABI.
    [StructLayout(LayoutKind.Sequential)] struct StreamInfo {
        public IntPtr cookie,read,seek,size,close,cancel;
    }
    [StructLayout(LayoutKind.Sequential)] struct Param {
        public int type;
        public IntPtr data;
        public Param(int key,IntPtr value){type=key;data=value;}
    }
    delegate int OpenStream(IntPtr user,IntPtr uri,out StreamInfo info);
    delegate long ReadStream(IntPtr p,IntPtr dest,ulong count);
    delegate long SeekStream(IntPtr p,long position);
    delegate long SizeStream(IntPtr p);
    delegate void CloseStream(IntPtr p);
    [DllImport(Library)] static extern IntPtr mpv_create();
    [DllImport(Library)] static extern int mpv_initialize(IntPtr p);
    [DllImport(Library)] static extern int mpv_set_option_string(IntPtr p,string name,string value);
    [DllImport(Library)] static extern int mpv_stream_cb_add_ro(IntPtr p,string protocol,IntPtr user,OpenStream open);
    [DllImport(Library)] static extern int mpv_command_string(IntPtr p,string command);
    [DllImport(Library)] static extern IntPtr mpv_wait_event(IntPtr p,double timeout);
    [DllImport(Library)] static extern int mpv_get_property(IntPtr p,string key,int format,out double value);
    [DllImport(Library)] static extern IntPtr mpv_get_property_string(IntPtr p,string key);
    [DllImport(Library)] static extern void mpv_free(IntPtr p);
    [DllImport(Library,EntryPoint="mpv_get_property")] static extern int GetFlag(IntPtr p,string key,int format,out int value);
    [DllImport(Library)] static extern int mpv_set_property_string(IntPtr p,string key,string value);
    [DllImport(Library)] static extern int mpv_set_property(IntPtr p,string key,int format,ref double value);
    [DllImport(Library)] static extern int mpv_render_context_create(out IntPtr ctx,IntPtr p,[In] Param[] options);
    [DllImport(Library)] static extern ulong mpv_render_context_update(IntPtr ctx);
    [DllImport(Library)] static extern int mpv_render_context_render(IntPtr ctx,[In] Param[] args);
    [DllImport(Library)] static extern void mpv_render_context_free(IntPtr ctx);
    [DllImport(Library)] static extern void mpv_terminate_destroy(IntPtr p);
    readonly FileStream source;
    readonly byte[] block=new byte[128*1024];
    readonly OpenStream open;
    readonly ReadStream read;
    readonly SeekStream seek;
    readonly SizeStream size;
    readonly CloseStream close;
    readonly Stopwatch clock=Stopwatch.StartNew();
    IntPtr mpv,ctx,parameters;
    bool started,colorReady,reconfiguring,resumed;
    public bool ToneMapped {get;private set;}
    long nextPosition;
    double position;
    readonly Param[] args=new Param[6];
    public WriteableBitmap Frame {get;private set;}
    public int Rotation {get;private set;}
    public double Duration {get;private set;}
    public double Position {get{return position;}}
    public bool Paused {get;private set;}
    public bool Ended {get;private set;}
    static void Check(int result){
        if(result<0)throw new InvalidDataException("mpv "+result);
    }
    void Option(string key,string value){Check(mpv_set_option_string(mpv,key,value));}
    public PhoneVideo(FileStream input,int volume=100,bool muted=false){
        source=input;
        read=Read;seek=SeekInput;open=Open;
        size=delegate{try{return source.Length;}catch{return -1L;}};
        close=delegate{};
        try{
            mpv=mpv_create();
            if(mpv==IntPtr.Zero)throw new InvalidOperationException();
            Option("config","no");Option("load-scripts","no");Option("terminal","no");
            Option("vo","libmpv");Option("keep-open","yes");Option("osc","no");
            Option("pause","yes"); // check the decoded transfer before showing even one frame
            // Restore sound before loadfile, including the first audio sample.
            Option("volume-max","100");
            Option("volume",volume.ToString(System.Globalization.CultureInfo.InvariantCulture));
            Option("mute",muted?"yes":"no");
            Option("sub-auto","no");Option("audio-file-auto","no");Option("ytdl","no");
            Option("demuxer","lavf");Option("demuxer-lavf-format","mov");
            Option("demuxer-max-bytes","32MiB");Option("demuxer-max-back-bytes","4MiB");
#if ZV_TRIAL_TEST
            Option("ao","null");
#endif
            Check(mpv_initialize(mpv));
            Check(mpv_stream_cb_add_ro(mpv,"zvclip",IntPtr.Zero,open));
            var api=Marshal.StringToHGlobalAnsi("sw");
            try{Check(mpv_render_context_create(out ctx,mpv,new[]{new Param(1,api),new Param()}));}
            finally{Marshal.FreeHGlobal(api);}
            // int[2] size, size_t stride, int block_for_target_time, char[5] format.
            parameters=Marshal.AllocHGlobal(32);
            Marshal.WriteInt32(parameters,16,0);
            Marshal.Copy(new byte[]{98,103,114,48,0},0,IntPtr.Add(parameters,20),5);
            args[0]=new Param(17,parameters);args[1]=new Param(18,IntPtr.Add(parameters,20));
            args[2]=new Param(19,IntPtr.Add(parameters,8));args[4]=new Param(12,IntPtr.Add(parameters,16));
            Check(mpv_command_string(mpv,"loadfile zvclip://selected.mov replace"));
        }catch{Dispose();throw;}
    }
    int Open(IntPtr user,IntPtr uri,out StreamInfo info){
        info=new StreamInfo();
        try{
            if(Marshal.PtrToStringAnsi(uri)!="zvclip://selected.mov")return -13;
            source.Position=0;
            info.read=Marshal.GetFunctionPointerForDelegate(read);
            info.seek=Marshal.GetFunctionPointerForDelegate(seek);
            info.size=Marshal.GetFunctionPointerForDelegate(size);
            info.close=Marshal.GetFunctionPointerForDelegate(close);return 0;
        }catch{return -13;}
    }
    long Read(IntPtr p,IntPtr dest,ulong count){
        try{
            int n=source.Read(block,0,(int)Math.Min(count,(ulong)block.Length));
            if(n!=0)Marshal.Copy(block,0,dest,n);
            return n;
        }catch{return -1;}
    }
    long SeekInput(IntPtr p,long value){
        try{return value<0 || value>source.Length?-1:source.Seek(value,SeekOrigin.Begin);}
        catch{return -1;}
    }
    double Number(string key){
        double v;
        return mpv_get_property(mpv,key,5,out v)>=0 && v>=0 && !double.IsInfinity(v)?v:0;
    }
    bool Flag(string key){
        int v;return GetFlag(mpv,key,3,out v)>=0 && v!=0;
    }
    string Property(string key){
        IntPtr value=mpv_get_property_string(mpv,key);
        if(value==IntPtr.Zero)return "";
        try{return Marshal.PtrToStringAnsi(value);}finally{mpv_free(value);}
    }
    static bool Hdr(string transfer){
        return transfer=="hlg" || transfer=="pq" || transfer=="smpte2084" || transfer=="arib-std-b67";
    }
    bool PrepareColor(){
        // The mpv software surface is 8-bit BGR. Apply the tone/gamut map
        // upstream, while there is still 10-bit HLG/PQ detail to recover.
        if(colorReady)return true;
        if(reconfiguring){
            var output=Property("video-out-params/gamma");
            if(output.Length==0 || Hdr(output))return false;
            ToneMapped=colorReady=true;
            return true;
        }
        string transfer=Property("video-dec-params/gamma");
        if(transfer.Length==0 || transfer=="auto")transfer=Property("video-params/gamma");
        if(transfer.Length==0)return false;
        if(!Hdr(transfer)){colorReady=true;return true;}
        const string convert="lavfi=[libplacebo=colorspace=bt709:color_primaries=bt709:color_trc=bt709:range=tv:tonemapping=spline:peak_detect=0,format=yuv420p10le]";
        Check(mpv_set_property_string(mpv,"vf",convert));
        reconfiguring=true;Seek(0);return false;
    }
    public void Pause(bool pause){
        if(mpv_set_property_string(mpv,"pause",pause?"yes":"no")>=0)Paused=pause;
    }
    public bool Sound(int volume,bool muted){
        if(mpv==IntPtr.Zero || volume<0 || volume>100)return false;
        double value=volume;
        if(muted && mpv_set_property_string(mpv,"mute","yes")<0)return false;
        if(mpv_set_property(mpv,"volume",5,ref value)<0)return false;
        return muted || mpv_set_property_string(mpv,"mute","no")>=0;
    }
#if ZV_TRIAL_TEST
    internal bool CheckSound(int level,bool muted){
        return Math.Abs(Number("volume")-level)<.01 && Flag("mute")==muted;
    }
#endif
    public void Seek(double t){
        if(mpv_set_property(mpv,"time-pos",5,ref t)>=0){Ended=false;position=t;}
    }
    public void Render(){
        bool changed=false;
        for(int i=0;i<64;i++){
            int ev=Marshal.ReadInt32(mpv_wait_event(mpv,0));
            if(ev==0)break;
            if(ev==7 || ev==1)throw new InvalidDataException("mpv unavailable");
            if(ev==17 || ev==21){changed=true;started=true;}
        }
        bool update=(mpv_render_context_update(ctx)&1)!=0;
        if(Frame==null && clock.ElapsedMilliseconds>12000)throw new InvalidDataException("no frame");
        if(!started || !PrepareColor())return;
        if(changed || Frame==null){
            double w=Number("dwidth"),h=Number("dheight");
            if(w<1 || h<1 || w>65536 || h>65536)return;
            // mpv's software renderer leaves the display rotation to the host.
            Rotation=(int)Number("video-out-params/rotate")%360;
            bool portrait=Rotation==90 || Rotation==270;
            double scale=Math.Min(1,Math.Min(1920/(portrait?h:w),1440/(portrait?w:h)));
            int width=Math.Max(1,(int)Math.Round(w*scale)),height=Math.Max(1,(int)Math.Round(h*scale));
            if(Frame==null || Frame.PixelWidth!=width || Frame.PixelHeight!=height){
                Frame=new WriteableBitmap(width,height,96,96,PixelFormats.Bgr32,null);
                Marshal.WriteInt32(parameters,width);Marshal.WriteInt32(parameters,4,height);
                Marshal.WriteInt64(parameters,8,Frame.BackBufferStride);
            }
            Duration=Number("duration");update=true;
        }
        if(clock.ElapsedMilliseconds>=nextPosition){
            nextPosition=clock.ElapsedMilliseconds+90;
            position=Number("time-pos");Paused=Flag("pause");Ended=Flag("eof-reached");
        }
        if(!update)return;
        Frame.Lock();
        try{
            args[3]=new Param(20,Frame.BackBuffer);
            Check(mpv_render_context_render(ctx,args));
            Frame.AddDirtyRect(new Int32Rect(0,0,Frame.PixelWidth,Frame.PixelHeight));
        }finally{Frame.Unlock();}
        if(!resumed){resumed=true;Pause(false);}
    }
    public void Dispose(){
        if(ctx!=IntPtr.Zero){mpv_render_context_free(ctx);ctx=IntPtr.Zero;}
        if(mpv!=IntPtr.Zero){mpv_terminate_destroy(mpv);mpv=IntPtr.Zero;}
        if(parameters!=IntPtr.Zero){Marshal.FreeHGlobal(parameters);parameters=IntPtr.Zero;}
        source.Dispose();Frame=null;GC.KeepAlive(this);
    }
}
