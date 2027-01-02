// USB exposes files, not Photos smart albums. Never infer a destructive action,
// an exclusion from backup or a pair identity from one of these suggestions.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
internal sealed partial class Trial {
    readonly string[] typeNames={"Todos los tipos","Posibles capturas de pantalla","Posibles grabaciones de pantalla",
        "RAW (DNG)","Posibles Live Photos","Posibles panorámicas"};
    int contentType,examined,missingShape;
    List<Media> candidates;
    bool UsesShape {get{return contentType==1 || contentType==2 || contentType==5;}}
    void ResetTypes(){
        contentType=examined=missingShape=0;candidates=null;
        Visible("TypeProgress",false);
        Visible("TypeStatus",false);
    }
    void TypeOptions(){
        Heading("Tipo de contenido");
        for(int i=0;i<typeNames.Length;i++){
            if(streaming && i==4)continue;
            int k=i;
            Option(typeNames[k],contentType==k,delegate{
                ResetTypes();contentType=k;
                if(UsesShape)foreach(var m in items)if(!m.KnownShape)m.CheckedShape=false;
                Filter(0);
            });
        }
        var hint=new TextBlock{Text="Los resultados «posibles» son orientativos. Se revisan las miniaturas por USB, sin abrir los originales.",
            TextWrapping=TextWrapping.Wrap,FontSize=12,Foreground=Quiet,Margin=new Thickness(9,7,9,7)};
        Part<StackPanel>("Choices").Children.Add(hint);
    }
    static void ClassifyShape(Media m,int w,int h){
        if(w<=0 || h<=0)return;
        m.KnownShape=m.CheckedShape=true;
        // A 74 x 160 thumbnail is compatible with several tall iPhone screens.
        // Standard 16:9 video, 4:3 camera photos and square icons are ambiguous.
        double ratio=(double)Math.Min(w,h)/Math.Max(w,h);
        m.ScreenShape=ratio>=.453 && ratio<=.471 && Math.Max(w,h)>=100;
        m.WideShape=!m.Movie && w>=120 && w>2.5*h;
    }
    static bool Label(Media m){
        string s=m.Name;
        if(m.Movie)return s.StartsWith("RPReplay_",StringComparison.OrdinalIgnoreCase) ||
            s.StartsWith("ScreenRecording",StringComparison.OrdinalIgnoreCase) ||
            s.StartsWith("Screen Recording",StringComparison.OrdinalIgnoreCase) ||
            s.StartsWith("Grabación de pantalla",StringComparison.OrdinalIgnoreCase);
        return s.StartsWith("Screenshot",StringComparison.OrdinalIgnoreCase) ||
            s.StartsWith("Screen Shot",StringComparison.OrdinalIgnoreCase) ||
            s.StartsWith("Captura de pantalla",StringComparison.OrdinalIgnoreCase);
    }
    bool Candidate(Media m){
        return m.Eligible && (contentType==2?m.Movie:!m.Movie && m.Kind!="DNG");
    }
    bool MatchesType(Media m){
        switch(contentType){
            case 1:case 2:return Candidate(m) && (m.ScreenTag || m.ScreenShape || Label(m));
            case 3:return m.Kind=="DNG";
            case 4:return m.PossibleLive;
            case 5:return Candidate(m) && m.WideShape;
            default:return true;
        }
    }
    void SetTypes(IEnumerable<Media> ordered){
        var rows=ordered.ToList();
        shown=contentType==0?rows:rows.Where(MatchesType).ToList();
        candidates=UsesShape?rows.Where(Candidate).ToList():null;
        examined=missingShape=0;
        typeMeter.Set(0,1,true);
        ShowSearch();
    }
    void ShowSearch(){
        Visible("TypeStatus",contentType!=0);
        Visible("TypeProgress",!streaming && candidates!=null && candidates.Count>0);
        if(contentType==0){
            if(!streaming)T("Empty").Text="No hay elementos en este filtro.";
            return;
        }
        if(candidates!=null)while(examined<candidates.Count && candidates[examined].CheckedShape){
            if(!candidates[examined].KnownShape)++missingShape;
            ++examined;
        }
        bool pending=candidates!=null && examined<candidates.Count;
        if(candidates!=null)typeMeter.Set(examined,candidates.Count);
        string text=typeNames[contentType];
        if(candidates!=null)text+="  ·  "+examined.ToString("N0")+
            (streaming?" revisados hasta ahora":" de "+candidates.Count.ToString("N0")+" revisados");
        T("TypeTitle").Text=text;
        string why=contentType==3?"Archivos con extensión DNG, incluidos los Apple ProRAW en ese formato.":
            contentType==4?"Foto y MOV con el mismo nombre en la misma carpeta. Se muestran y se copian por separado.":
            contentType==5?"Estimación por proporción de la miniatura. Revisa los resultados.":
            "Por etiqueta, nombre o proporción de pantalla. Puede haber errores y faltar archivos.";
        if(missingShape>0)why+=" Sin miniatura en "+missingShape.ToString("N0")+".";
        T("TypeDetail").Text=why;
        T("Empty").Text=pending?"Revisando miniaturas del iPhone…":streaming?
            "Buscando coincidencias en la fototeca…":"No hay coincidencias en este filtro.";
    }
    Media NextType(){
        if(candidates==null || anchor>=0 || IsChoosing() || examined>=candidates.Count)return null;
        return candidates[examined];
    }
    void ReceivedType(Media m){
        if(candidates==null)return;
        if(page!="Gallery"){rowsPending=true;return;}
        if(InFilter(m) && !shown.Contains(m)){
            if(TileHeld()){rowsPending=true;ShowSearch();return;}
            // Preserve an ongoing Ctrl drag, scroll offset and all existing selections.
            int index=candidates.IndexOf(m);
            if(index>=0){
                int beforeIndex=0;
                for(int j=0;j<index;++j)if(MatchesType(candidates[j]))++beforeIndex;
                shown.Insert(Math.Min(beforeIndex,shown.Count),m);
                Visible("Empty",false);T("Count").Text=shown.Count.ToString("N0");
                B("ChooseAll").IsEnabled=B("SelectRead").IsEnabled=true;
                if(first>=0 && beforeIndex<first*columns+realized.Count)first=-1;
                Realize();UpdateChoice("");
            }
        }
        ShowSearch();
    }
}
