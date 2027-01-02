using System;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Media;
using System.Windows.Threading;

internal sealed partial class Trial {
    bool removalDialog,removing,removalResult,stopRemoval,exitAfterRemoval;
    int removalGeneration,removalEpoch,removed,reviewed;
    bool awaitingConfirmation;
    Media[] removalRows;
    string removalToken;

    bool CanReview(Media[] rows){
        return page=="Gallery" && reader!=null && configured && !copying && !saving && !autoRun &&
            !listing && !streaming && !removing && !closing && scanErrors==0 && !needsReplug &&
            readerEpoch==usbEpoch && preview==null && detailId<0 && anchor<0 && rows.Length!=0 &&
            rows.All(x=>x.Eligible && x.Chosen && InFilter(x)) && rows.SequenceEqual(items.Where(x=>x.Chosen));
    }
    void AskRemoval(){
        var rows=items.Where(m=>m.Chosen).ToArray();
        if(IsChoosing() || removing)return;
        if(!CanReview(rows)){UpdateChoice("Espera a que termine la lectura y revisa la selección.");return;}
        int generation=readerGeneration,epoch=usbEpoch;
        int videos=rows.Count(m=>m.Movie),photos=rows.Length-videos;
        int blocked=rows.Count(m=>!m.Removable);
        int missing=rows.Count(m=>m.Match!=Hint.Present);
        var paired=new System.Collections.Generic.HashSet<int>(rows.Where(m=>m.RemovalGroup!=0).Select(m=>m.RemovalGroup));
        var missingParts=items.Where(m=>paired.Contains(m.RemovalGroup) && !m.Chosen).ToArray();
        bool incomplete=missingParts.Length!=0;
        string counts=String.Join(" y ",new[]{photos>0?Amount(photos,"foto","fotos"):"",
            videos>0?Amount(videos,"vídeo","vídeos"):""}.Where(s=>s!=""));
        Choose(blocked>0 || incomplete?"Revisa la selección":"¿Seguro que quieres eliminar?",delegate{},false);
        removalDialog=true;
        Part<Grid>("WorkspaceRoot").IsEnabled=false;
        var panel=Part<StackPanel>("Choices");
        panel.Children.Add(new TextBlock{Text=savedName+"   ·   "+counts+"   ·   "+Size(rows.Sum(x=>x.Bytes)),
            TextWrapping=TextWrapping.Wrap,FontSize=14,FontWeight=FontWeights.SemiBold,Margin=new Thickness(0,0,0,10)});
        var strip=new UniformGrid{Rows=1,Columns=Math.Min(rows.Length,4),Height=71,Margin=new Thickness(0,0,-6,9)};
        foreach(var m in rows.Take(4)){
            System.Windows.Media.Imaging.BitmapSource pic;
            var frame=new Border{CornerRadius=new CornerRadius(7),Margin=new Thickness(0,0,6,0),ToolTip=m.Name};
            if(images.TryGetValue(m.Id,out pic))frame.Background=new ImageBrush(pic){Stretch=Stretch.UniformToFill};
            else{
                frame.Background=ColorBrush("#303033");
                frame.Child=new TextBlock{Text=m.Kind,VerticalAlignment=VerticalAlignment.Center,HorizontalAlignment=HorizontalAlignment.Center};
            }
            strip.Children.Add(frame);
        }
        panel.Children.Add(strip);
        var list=new ListBox{Background=Brushes.Transparent,BorderThickness=new Thickness(0),Foreground=Quiet,
            FontSize=12,MaxHeight=71,Margin=new Thickness(0,0,0,10),
            ItemsSource=rows.Select(m=>m.Name+"   ·   "+m.Date+"   ·   "+Size(m.Bytes)+"   ·   "+
                (!m.Removable?"Sin permiso o sin identificar":m.Match==Hint.Present?"En el PC":"Sin copia conocida")).ToArray()};
        ScrollViewer.SetHorizontalScrollBarVisibility(list,ScrollBarVisibility.Disabled);
        panel.Children.Add(list);
        var buttons=new DockPanel{LastChildFill=false};
        var cancel=new Button{Content="Cancelar",Style=(Style)view.FindResource("primary"),MinWidth=147,IsDefault=true,FontSize=14};
        cancel.Click+=delegate{CloseChoices();};
        if(blocked>0 || incomplete){
            panel.Children.Add(new TextBlock{Text=incomplete?
                "Hay archivos relacionados sin marcar. Puede ser una Live Photo o una versión editada. Revisa «"+
                String.Join("», «",missingParts.Take(2).Select(m=>m.Name))+"»"+(missingParts.Length>2?" y "+(missingParts.Length-2)+" más":"")+
                ". Marca todas las partes o quítalas de la selección.":
                "No se ha podido confirmar el permiso o la identidad de "+Amount(blocked,"archivo","archivos")+
                ". No se ha eliminado nada. Revisa la selección o actualiza la fototeca.",
                TextWrapping=TextWrapping.Wrap,LineHeight=19,Margin=new Thickness(0,0,0,14)});
        }else{
            string history=missing>0?(rows.Length==1?"No consta ninguna copia en este PC.":
                missing+" de "+rows.Length+" sin copia conocida en este PC."):
                rows.Length==1?"Este archivo figura como copiado en el PC.":"Los "+rows.Length+" archivos figuran como copiados en el PC.";
            panel.Children.Add(new TextBlock{Text=history,Foreground=missing>0?ColorBrush("#FFAF99"):Brushes.White,
                FontWeight=FontWeights.SemiBold,TextWrapping=TextWrapping.Wrap,Margin=new Thickness(0,0,0,6),
                ToolTip="Según el último listado y el historial de esta carpeta. No se ha comparado el contenido de los archivos."});
            string warning="El borrado del iPhone puede ser definitivo. No se hará una copia antes de eliminar. Con Fotos en iCloud, el borrado también afecta a tus otros dispositivos.";
            if(paired.Count>0)warning+=" Incluyes archivos relacionados de posibles Live Photos o versiones editadas.";
            panel.Children.Add(new TextBlock{Text=warning,Foreground=Quiet,TextWrapping=TextWrapping.Wrap,LineHeight=18,Margin=new Thickness(0,0,0,12)});
            var allow=new CheckBox{Tag="Permitir eliminar esta selección",Margin=new Thickness(0,0,0,15)};
            System.Windows.Automation.AutomationProperties.SetName(allow,"Permitir eliminar esta selección");
            panel.Children.Add(allow);
            var remove=new Button{Background=Brushes.Transparent,Padding=new Thickness(1,10,8,10),IsEnabled=false,
                Content=new TextBlock{Text="Eliminar del iPhone",TextDecorations=TextDecorations.Underline,
                    Foreground=ColorBrush("#FFAF99"),FontSize=13,FontWeight=FontWeights.Normal}};
            allow.Checked+=delegate{remove.IsEnabled=true;};
            allow.Unchecked+=delegate{remove.IsEnabled=false;};
            remove.Click+=delegate{
                if(!removalDialog || !IsChoosing() || allow.IsChecked!=true || !panel.Children.Contains(allow))return;
                if(generation!=readerGeneration || epoch!=usbEpoch || !CanReview(rows) || rows.Any(m=>!m.Removable)){
                    CloseChoices();UpdateChoice("Ha cambiado la selección o la conexión. Revisa la fototeca.");return;
                }
                CloseChoices();
                removalGeneration=generation;removalEpoch=epoch;removalRows=rows;
                removed=reviewed=0;removalToken=null;awaitingConfirmation=stopRemoval=exitAfterRemoval=false;
                removing=true;completed=false;Panel("Transfer");
                B("Action").Content="Detener";B("Action").IsEnabled=true;
                Visible("ShowFiles",false);Visible("Progress",true);copyMeter.Set(0,1,true);
                Phase("Comprobando la selección",counts+" en "+savedName);
                T("Outcome").Text="Verificando los permisos y la identidad de los archivos.";
                Send("REMOVE_SELECTION "+String.Join(" ",rows.Select(m=>m.Id)));
            };
            DockPanel.SetDock(remove,Dock.Left);buttons.Children.Add(remove);
        }
        DockPanel.SetDock(cancel,Dock.Right);buttons.Children.Add(cancel);panel.Children.Add(buttons);
        cancel.Focus();
    }
    bool HoldForRemoval(){
        if(!removing)return false;
        exitAfterRemoval=true;StopRemoval();return true;
    }
    void WatchRemoval(double idleSeconds){
        if(removing && idleSeconds>45)FinishRemoval("uncertain");
    }
    void StopRemoval(){
        stopRemoval=true;
        B("Action").IsEnabled=false;
        T("Detail").Text="Deteniendo la operación. Se espera la respuesta del iPhone.";
    }
    void RemovalResponse(string[] p){
        if(!removing || readerGeneration!=removalGeneration || removalRows==null)throw new FormatException();
        int n=removalRows.Length;
        switch(p[0]){
        case "REMOVE_BUSY":break;
        case "REVIEWED":
        case "REMOVE_CHECK":
        case "REMOVE_ONE":
            if(p.Length!=3 || awaitingConfirmation || removed>=n)throw new FormatException();
            int value=int.Parse(p[2]);
            if(p[0]=="REVIEWED"){
                if(removalToken!=null || value!=n || p[1].Length!=32 || !p[1].All(Uri.IsHexDigit))throw new FormatException();
                removalToken=p[1];
            }else if(p[1]!=removalToken)throw new FormatException();
            else if(p[0]=="REMOVE_CHECK"){
                if(value<=reviewed || value>n)throw new FormatException();
                reviewed=value;copyMeter.Set(reviewed,2*n);
                T("Outcome").Text=reviewed+" de "+n+" comprobados";
            }else{
                if(reviewed!=n || value!=removalRows[removed].Id)throw new FormatException();
            }
            if(stopRemoval || removalEpoch!=usbEpoch || closing){Send("STOP");return;}
            if(p[0]=="REMOVE_ONE"){
                awaitingConfirmation=true;
                Phase("Eliminando del iPhone",removalRows[removed].Name);
                T("Outcome").Text=removed+" de "+n+" eliminados";
            }
            Send("APPROVE "+p[0]+" "+removalToken+" "+p[2]);
            break;
        case "REMOVE_OK":
            if(!awaitingConfirmation || removed>=n || int.Parse(p[1])!=removalRows[removed].Id || int.Parse(p[2])!=removed+1)throw new FormatException();
            awaitingConfirmation=false;
            ++removed;copyMeter.Set(n+removed,2*n);
            if(removed==n){
                B("Action").IsEnabled=false;Phase("Comprobación final","Revisando las carpetas del iPhone…");
                T("Outcome").Text=removed+" de "+n+" procesados";
            }
            break;
        case "REMOVED":
            if(int.Parse(p[1])!=removed || (p[2]=="ok" && removed!=n))throw new FormatException();
            FinishRemoval(p[2]);break;
        }
    }
    void FinishRemoval(string status){
        int count=removalRows.Length;
        var pending=awaitingConfirmation && removed<count?removalRows[removed]:null;
        removing=false;removalRows=null;removalToken=null;
        Home();removalResult=true;Panel("Transfer");
        bool complete=status=="ok";
        string info=complete?"Las copias que ya tenías en el PC se conservan.":status=="stopped"?"Se ha detenido la operación.":
            status=="protected"?"El iPhone o Windows no permiten eliminar esta selección.":
            status=="related"?"También falta otro archivo de la carpeta. Revisa el iPhone antes de continuar.":
            status=="backup-changed"?"Ha cambiado el estado de las copias del PC. Vuelve a revisar la selección.":
            status=="changed"?"La selección ha cambiado. Revisa los archivos antes de continuar.":
            removed==count?"No se pudo completar la comprobación final de las carpetas. Revisa el iPhone.":
            pending==null?"No se ha podido confirmar la conexión o el permiso para continuar.":
            "Comprueba «"+pending.Name+"»"+(pending.RemovalGroup!=0?" y los archivos relacionados":"")+" en el iPhone. No se ha podido confirmar el resultado.";
        Phase(complete?"Eliminación confirmada":status=="stopped"?"Eliminación detenida":"Eliminación interrumpida",info);
        Part<System.Windows.Shapes.Path>("StateMark").Data=Geometry.Parse(complete?Tick:Cross);
        Visible("Progress",false);
        T("Outcome").Text=count==1?(removed==1?"1 eliminación confirmada":"Ninguna eliminación confirmada"):
            removed+" de "+count+" eliminaciones confirmadas";
        B("Action").Content="Volver a la fototeca";B("Action").IsEnabled=true;
        if(exitAfterRemoval)view.Dispatcher.BeginInvoke(new Action(window.Close));
    }
}
