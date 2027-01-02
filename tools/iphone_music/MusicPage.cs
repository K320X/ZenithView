using System;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;

internal sealed partial class Trial {
    Music music;
    string requestedPanel;

    void BindMusic(){
        music=new Music(window,(Style)view.FindResource("measured"));
        Part<Grid>("MusicPage").Children.Add(music.Root);
        music.Changed=MusicNavigation;
        B("GoMusic").Click+=delegate{OpenMusic();};
    }
    void MusicNavigation(){
        bool here=page=="MusicPage";
        Button button=B("GoMusic");
        button.Background=here?ColorBrush("#343435"):Brushes.Transparent;
        button.Foreground=here?ColorBrush("#FF7A54"):Brushes.White;
        button.IsEnabled=here?!music.Locked:
            (page=="Welcome"||page=="Gallery"||page=="Dashboard"||page=="History")
            &&!copying&&!saving&&!autoRun&&!removing;
        if(!here)return;
        foreach(var area in new[]{"Gallery","Dashboard","History","Settings","Music"})
            B("Go"+area).IsEnabled=!music.Locked;
        Visible("CloseDevice",music.Connected);
        B("CloseDevice").IsEnabled=!music.Locked;
        T("Connection").Text=music.Connected?"Conectado":music.Locked?"Conectando…":"Sin conexión";
        Part<Ellipse>("Dot").Fill=music.Connected?ColorBrush("#55D7A7"):Quiet;
        T("AutoState").Text="Solo fotos y vídeos";
    }
    void OpenMusic(){
        if(page=="MusicPage"||copying||saving||removing||autoRun||music.Locked)return;
        Action open=async delegate{
            // The USB file service and the WPD photo reader never overlap.
            Home();
            int ticket=readerGeneration;
            await readerClosed;
            if(readerGeneration!=ticket)return;
            if(needsReplug){Fail("lost-inventory");return;}
            Panel("MusicPage");
            music.Open();
        };
        bool marked=items.Any(x=>x.Chosen);
        if(!streaming && !marked){open();return;}
        Choose("Abrir Música",delegate{
            if(streaming)Heading("Música usa otra conexión USB. Al volver, la fototeca se leerá desde el principio.");
            if(marked)Heading("Al cambiar a Música se desmarcará la selección de la fototeca.");
            Option(streaming?"Seguir leyendo la fototeca":"Conservar la selección y volver",true,delegate{});
            Option(streaming?"Detener y abrir Música":"Desmarcar y abrir Música",false,open);
        },false);
    }
    void NavigatePanel(string target){
        if(removing || saving || page==target)return;
        if(page=="Settings" && configured && !computerOnly && UnsavedProfile()){
            Choose("Cambios sin guardar",delegate{
                Heading("¿Quieres salir de Ajustes sin guardar los cambios?");
                Option("Seguir editando",true,delegate{});
                Option("Descartar los cambios",false,delegate{SwitchPanel(target);});
            },false);
            return;
        }
        SwitchPanel(target);
    }
    void SwitchPanel(string target){
        if(page=="MusicPage"){
            if(music.Locked)return;
            Start();
            if(reader!=null)requestedPanel=target;
            return;
        }
        if(target=="Dashboard")ShowOverview();
        else if(target=="History"){EndDrag();Panel("History");}
        else if(target=="Settings")EditProfile();
        else ShowGallery();
    }
    void ResumePanel(){
        var target=requestedPanel;requestedPanel=null;
        if(target!=null)NavigatePanel(target);
    }
}
