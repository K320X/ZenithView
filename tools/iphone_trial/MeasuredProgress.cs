using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Animation;

internal sealed partial class Trial {
    // Animate the brush of the filled part only. WPF sizes that part from
    // Value, including when a previously hidden panel is first laid out.
    internal sealed class Meter {
        readonly ProgressBar bar;
        readonly Window owner;
        readonly TranslateTransform light=new TranslateTransform();
        readonly LinearGradientBrush glow=new LinearGradientBrush();
        readonly Brush solid;
        bool lit;
        public double Target {get;private set;}
        public Meter(Window host,ProgressBar control){
            owner=host;bar=control;solid=bar.Foreground;
            var accent=((SolidColorBrush)solid).Color;
            glow.StartPoint=new Point(0,.5);glow.EndPoint=new Point(1,.5);
            glow.GradientStops.Add(new GradientStop(accent,.27));
            glow.GradientStops.Add(new GradientStop(Color.FromRgb(255,136,83),.44));
            glow.GradientStops.Add(new GradientStop(Color.FromRgb(255,199,151),.5));
            glow.GradientStops.Add(new GradientStop(Color.FromRgb(255,136,83),.56));
            glow.GradientStops.Add(new GradientStop(accent,.73));
            glow.RelativeTransform=light;
            bar.IsVisibleChanged+=delegate{Lighting();};
            owner.StateChanged+=delegate{Lighting();};
        }
        bool Motion {get{return bar.IsVisible && owner.WindowState!=WindowState.Minimized &&
            SystemParameters.ClientAreaAnimation && !SystemParameters.HighContrast;}}
        void Lighting(){
            bool moving=Target>0 && Target<1 && Motion;
            if(lit==moving)return;
            lit=moving;
            bar.Foreground=lit?glow:solid;
            light.BeginAnimation(TranslateTransform.XProperty,lit?
                new DoubleAnimation(-.76,.76,TimeSpan.FromMilliseconds(1850)){RepeatBehavior=RepeatBehavior.Forever}:null);
        }
        public void Set(double done,double total,bool restart=false){
            double next=total>0?Math.Min(1,Math.Max(0,done/total)):0;
            if(!restart && next==Target)return;
            double from=bar.Value;
            bool slide=!restart && next>Target && Motion;
            Target=next;
            bar.Value=next;
            bar.BeginAnimation(ProgressBar.ValueProperty,slide?
                new DoubleAnimation(from,next,TimeSpan.FromMilliseconds(135)){
                    DecelerationRatio=.65,FillBehavior=FillBehavior.Stop}:null);
            Lighting();
        }
    }
    Meter typeMeter,indexMeter,copyMeter,viewMeter;
    void BindMeters(){
        typeMeter=new Meter(window,Part<ProgressBar>("TypeProgress"));
        indexMeter=new Meter(window,Part<ProgressBar>("IndexProgress"));
        copyMeter=new Meter(window,Part<ProgressBar>("Progress"));
        viewMeter=new Meter(window,Part<ProgressBar>("ViewProgress"));
    }
}
