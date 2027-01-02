// Model numbers, release years and available finishes from Apple's model guide.
// https://support.apple.com/es-es/108044 · swatches are illustrative, never identity keys.
using System;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;
internal sealed partial class Trial {
    sealed class Handset {
        public readonly string Name;
        public readonly int Year;
        public readonly string[] Codes,Finishes;
        public Handset(string name,int year,string codes,string colors){
            Name=name;Year=year;Codes=codes.Split(' ');Finishes=colors.Split('|');
        }
    }
    static readonly Handset[] Catalog={
        new Handset("iPhone Duo",2026,"A3447 A3719 A3721 A3720","Cielo nocturno|Blanco estelar"),
        new Handset("iPhone 18 Pro Max",2026,"A3473 A3716 A3718 A3717","Negro|Plata|Azul glacial|Burdeos"),
        new Handset("iPhone 18 Pro",2026,"A3472 A3713 A3715 A3714","Negro|Plata|Azul glacial|Burdeos"),
        new Handset("iPhone 17e",2026,"A3575 A3635 A3634","Negro|Blanco|Rosa palo"),
        new Handset("iPhone 17 Pro Max",2025,"A3257 A3525 A3527 A3526","Plata|Naranja cósmico|Azul oscuro"),
        new Handset("iPhone 17 Pro",2025,"A3256 A3522 A3524 A3523","Plata|Naranja cósmico|Azul oscuro"),
        new Handset("iPhone 17",2025,"A3258 A3519 A3521 A3520","Negro|Blanco|Azul neblina|Verde salvia|Lavanda"),
        new Handset("iPhone Air",2025,"A3260 A3516 A3518 A3517","Negro espacial|Blanco nube|Dorado claro|Azul cielo"),
        new Handset("iPhone 16e",2025,"A3212 A3408 A3410 A3409","Negro|Blanco"),
        new Handset("iPhone 16 Pro Max",2024,"A3084 A3295 A3297 A3296","Titanio negro|Titanio blanco|Titanio natural|Titanio desierto"),
        new Handset("iPhone 16 Pro",2024,"A3083 A3292 A3294 A3293","Titanio negro|Titanio blanco|Titanio natural|Titanio desierto"),
        new Handset("iPhone 16 Plus",2024,"A3082 A3289 A3291 A3290","Negro|Blanco|Rosa|Verde azulado|Azul ultramar"),
        new Handset("iPhone 16",2024,"A3081 A3286 A3288 A3287","Negro|Blanco|Rosa|Verde azulado|Azul ultramar"),
        new Handset("iPhone 15 Pro Max",2023,"A2849 A3105 A3108 A3106","Titanio negro|Titanio blanco|Titanio azul|Titanio natural"),
        new Handset("iPhone 15 Pro",2023,"A2848 A3101 A3104 A3102","Titanio negro|Titanio blanco|Titanio azul|Titanio natural"),
        new Handset("iPhone 15 Plus",2023,"A2847 A3093 A3096 A3094","Negro|Azul|Verde|Amarillo|Rosa"),
        new Handset("iPhone 15",2023,"A2846 A3089 A3092 A3090","Negro|Azul|Verde|Amarillo|Rosa"),
        new Handset("iPhone 14 Pro Max",2022,"A2651 A2893 A2896 A2895 A2894","Plata|Oro|Negro espacial|Morado oscuro"),
        new Handset("iPhone 14 Pro",2022,"A2650 A2889 A2892 A2891 A2890","Plata|Oro|Negro espacial|Morado oscuro"),
        new Handset("iPhone 14 Plus",2022,"A2632 A2885 A2888 A2887 A2886","Medianoche|Blanco estrella|(PRODUCT)RED|Azul|Morado|Amarillo"),
        new Handset("iPhone 14",2022,"A2649 A2881 A2884 A2883 A2882","Medianoche|Blanco estrella|(PRODUCT)RED|Azul|Morado|Amarillo"),
        new Handset("iPhone SE (3.ª generación)",2022,"A2595 A2782 A2784 A2785 A2783","(PRODUCT)RED|Blanco estrella|Medianoche"),
        new Handset("iPhone 13 Pro Max",2021,"A2484 A2641 A2644 A2645 A2643","Grafito|Oro|Plata|Azul sierra|Verde alpino"),
        new Handset("iPhone 13 Pro",2021,"A2483 A2636 A2639 A2640 A2638","Grafito|Oro|Plata|Azul sierra|Verde alpino"),
        new Handset("iPhone 13",2021,"A2482 A2631 A2634 A2635 A2633","(PRODUCT)RED|Blanco estrella|Medianoche|Azul|Rosa|Verde"),
        new Handset("iPhone 13 mini",2021,"A2481 A2626 A2629 A2630 A2628","(PRODUCT)RED|Blanco estrella|Medianoche|Azul|Rosa|Verde"),
        new Handset("iPhone 12 Pro Max",2020,"A2342 A2410 A2412 A2411","Plata|Grafito|Oro|Azul pacífico"),
        new Handset("iPhone 12 Pro",2020,"A2341 A2406 A2408 A2407","Plata|Grafito|Oro|Azul pacífico"),
        new Handset("iPhone 12",2020,"A2172 A2402 A2404 A2403","Negro|Blanco|(PRODUCT)RED|Verde|Azul|Morado"),
        new Handset("iPhone 12 mini",2020,"A2176 A2398 A2400 A2399","Negro|Blanco|(PRODUCT)RED|Verde|Azul|Morado"),
        new Handset("iPhone SE (2.ª generación)",2020,"A2275 A2298 A2296","Blanco|Negro|(PRODUCT)RED"),
        new Handset("iPhone 11 Pro",2019,"A2160 A2217 A2215","Plata|Gris espacial|Oro|Verde noche"),
        new Handset("iPhone 11 Pro Max",2019,"A2161 A2220 A2218","Plata|Gris espacial|Oro|Verde noche"),
        new Handset("iPhone 11",2019,"A2111 A2223 A2221","Malva|Verde|Amarillo|Negro|Blanco|(PRODUCT)RED"),
        new Handset("iPhone XS",2018,"A1920 A2097 A2098 A2099 A2100","Plata|Gris espacial|Oro"),
        new Handset("iPhone XS Max",2018,"A1921 A2101 A2102 A2103 A2104","Plata|Gris espacial|Oro"),
        new Handset("iPhone XR",2018,"A1984 A2105 A2106 A2107 A2108","Negro|Blanco|Azul|Amarillo|Coral|(PRODUCT)RED"),
        new Handset("iPhone X",2017,"A1865 A1901 A1902","Plata|Gris espacial"),
        new Handset("iPhone 8",2017,"A1863 A1905 A1906","Dorado|Plateado|Gris espacial|(PRODUCT)RED"),
        new Handset("iPhone 8 Plus",2017,"A1864 A1897 A1898","Dorado|Plateado|Gris espacial|(PRODUCT)RED"),
        new Handset("iPhone 7",2016,"A1660 A1778 A1779","Negro|Negro brillante|Oro|Oro rosa|Plateado|(PRODUCT)RED"),
        new Handset("iPhone 7 Plus",2016,"A1661 A1784 A1785","Negro|Negro brillante|Oro|Oro rosa|Plateado|(PRODUCT)RED"),
        new Handset("iPhone SE (1.ª generación)",2016,"A1723 A1662 A1724","Gris espacial|Plateado|Dorado|Oro rosa"),
        new Handset("iPhone 6s",2015,"A1633 A1688 A1700","Gris espacial|Plateado|Dorado|Oro rosa"),
        new Handset("iPhone 6s Plus",2015,"A1634 A1687 A1699","Gris espacial|Plateado|Dorado|Oro rosa"),
        new Handset("iPhone 6",2014,"A1549 A1586 A1589","Gris espacial|Plateado|Dorado"),
        new Handset("iPhone 6 Plus",2014,"A1522 A1524 A1593","Gris espacial|Plateado|Dorado"),
        new Handset("iPhone 5s",2013,"A1453 A1457 A1518 A1528","Gris espacial|Plateado|Dorado"),
        new Handset("iPhone 5c",2013,"A1456 A1507 A1516 A1529 A1532","Blanco|Azul|Rosa|Verde|Amarillo"),
        new Handset("iPhone 5",2012,"A1428 A1429 A1442","Negro|Blanco"),
        new Handset("iPhone 4s",2011,"A1431 A1387","Negro|Blanco"),
        new Handset("iPhone 4",2010,"A1349 A1332","Negro|Blanco"),
        new Handset("iPhone 3GS",2009,"A1325 A1303","Negro|Blanco"),
        new Handset("iPhone 3G",2008,"A1324 A1241","Negro|Blanco"),
        new Handset("iPhone (2007)",2007,"A1203","Plata"),
    };
    static Handset Identify(string raw){
        string name=raw.Trim();
        if(name.StartsWith("Apple ",StringComparison.OrdinalIgnoreCase))name=name.Substring(6).Trim();
        if(name.Length==0 || name.Equals("iPhone",StringComparison.OrdinalIgnoreCase))return null;
        return Catalog.FirstOrDefault(x=>x.Name.Equals(name,StringComparison.OrdinalIgnoreCase) ||
            x.Codes.Contains(name,StringComparer.OrdinalIgnoreCase));
    }
    static string Paint(string label){
        switch(label){
            case "Cielo nocturno":return "#24252E";
            case "Blanco estelar":return "#F5F0E7";
            case "Negro":return "#303133";
            case "Plata":return "#E4E3DE";
            case "Azul glacial":return "#A2BBCF";
            case "Burdeos":return "#65343D";
            case "Blanco":return "#EDEEEE";
            case "Rosa palo":return "#F0DBDA";
            case "Naranja cósmico":return "#CF6633";
            case "Azul oscuro":return "#313B52";
            case "Azul neblina":return "#BDCBD9";
            case "Verde salvia":return "#A4B29E";
            case "Lavanda":return "#C7BFDA";
            case "Negro espacial":return "#37363D";
            case "Blanco nube":return "#F4F4F2";
            case "Dorado claro":return "#F1DEBD";
            case "Azul cielo":return "#BDD5EA";
            case "Titanio negro":return "#464648";
            case "Titanio blanco":return "#E8E5DF";
            case "Titanio natural":return "#B9B0A3";
            case "Titanio desierto":return "#C6A892";
            case "Rosa":return "#E9A0C2";
            case "Verde azulado":return "#4A9093";
            case "Azul ultramar":return "#6B78C1";
            case "Titanio azul":return "#424A5D";
            case "Azul":return "#79A4C6";
            case "Verde":return "#83AB90";
            case "Amarillo":return "#F8DC86";
            case "Oro":return "#EDD6B8";
            case "Morado oscuro":return "#5A5368";
            case "Medianoche":return "#29303C";
            case "Blanco estrella":return "#F0EAE2";
            case "(PRODUCT)RED":return "#BD2032";
            case "Morado":return "#BFB1D2";
            case "Grafito":return "#555558";
            case "Azul sierra":return "#9EB5CC";
            case "Verde alpino":return "#4F6656";
            case "Azul pacífico":return "#325668";
            case "Gris espacial":return "#59595B";
            case "Verde noche":return "#505C55";
            case "Malva":return "#C6BDDA";
            case "Coral":return "#F47B6B";
            case "Dorado":return "#E6CBAE";
            case "Plateado":return "#D3D3D3";
            case "Negro brillante":return "#18191B";
            case "Oro rosa":return "#E1B1A8";
            default:return "#66666E";
        }
    }
    static void AddPart(Canvas canvas,FrameworkElement element,double x,double y){
        Canvas.SetLeft(element,x);Canvas.SetTop(element,y);canvas.Children.Add(element);
    }
    static void DrawPhone(Canvas canvas,Handset handset,string label){
        canvas.Children.Clear();
        var c=(Color)ColorConverter.ConvertFromString(Paint(label));
        var shade=new LinearGradientBrush(Color.FromRgb((byte)(c.R*.83+40),(byte)(c.G*.83+40),(byte)(c.B*.83+40)),
            Color.FromRgb((byte)(c.R*.75),(byte)(c.G*.75),(byte)(c.B*.75)),60);
        shade.GradientStops.Add(new GradientStop(c,.45));
        AddPart(canvas,new Border{CornerRadius=new CornerRadius(14),Width=78,Height=152,Background=shade,
            BorderBrush=ColorBrush("#78919196"),BorderThickness=new Thickness(1.6)},1,1);
        AddPart(canvas,new Border{CornerRadius=new CornerRadius(2),Width=2,Height=20,Background=shade},0,47);
        AddPart(canvas,new Border{CornerRadius=new CornerRadius(2),Width=2,Height=15,Background=shade},78,54);
        if(handset==null){
            AddPart(canvas,new Border{CornerRadius=new CornerRadius(12),Width=72,Height=146,
                Background=new LinearGradientBrush(Color.FromRgb(26,22,25),Color.FromRgb(197,72,33),60)},4,4);
            AddPart(canvas,new Border{CornerRadius=new CornerRadius(5),Width=25,Height=7,Background=Brushes.Black},27,8);
            return;
        }
        string model=handset.Name;
        bool triple=model.Contains(" Pro");
        bool dual=triple || model.Contains("Plus") || model=="iPhone X" || model.Contains(" XS") ||
            (handset.Year>=2019 && !model.Contains(" SE") && !model.EndsWith("e") && !model.Contains("Air"));
        bool wide=handset.Year>=2025 && (triple || model.Contains("Air"));
        bool horizontal=dual && handset.Year<2019 && model.Contains("Plus");
        bool vertical=dual && (handset.Year<=2020 || handset.Year>=2024);
        int d=handset.Year<=2018?10:17;
        double islandWidth=wide?66:triple || (dual && !vertical)?41:horizontal?31:d+5;
        AddPart(canvas,new Border{Width=islandWidth,Height=dual && !horizontal?42:d+5,CornerRadius=new CornerRadius(9),
            BorderBrush=ColorBrush("#33FFFFFF"),BorderThickness=new Thickness(1),Background=ColorBrush("#24000000")},7,7);
        for(int i=0;i<(triple?3:dual?2:1);i++){
            double x=i==2?29:i==1 && horizontal?23:i==1 && !vertical && !triple?28:10;
            double y=i==2?19:i==1 && !horizontal?29:10;
            AddPart(canvas,new Ellipse{Width=d,Height=d,Fill=ColorBrush("#16171D"),Stroke=ColorBrush("#999DA1"),StrokeThickness=1},x,y);
            AddPart(canvas,new Ellipse{Width=d*.62,Height=d*.62,Fill=ColorBrush("#262A38")},x+d*.19,y+d*.19);
            AddPart(canvas,new Ellipse{Width=d*.2,Height=d*.2,Fill=ColorBrush("#767F97")},x+d*.27,y+d*.24);
        }
        if(handset.Year>=2010)AddPart(canvas,new Ellipse{Width=5,Height=5,Fill=ColorBrush("#DFE7DDC6")},
            wide?62:triple || (dual && !vertical)?35:islandWidth+11,13);
    }
}
