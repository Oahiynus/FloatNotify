using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using RadioButton = System.Windows.Controls.RadioButton;
using TextBox = System.Windows.Controls.TextBox;
using Point = System.Windows.Point;
using Path = System.Windows.Shapes.Path;

namespace FloatNotify;

// Project the sampled ink through glyph and icon brushes. Window chrome, answer
// backgrounds, selection highlights and the editable surface keep their own paint.
internal sealed class LucentInk
{
    sealed record Entry(DependencyProperty Property, object Original, ImageBrush Brush);
    FacetFills? fills;
    EditorInk? editorInk;
    readonly List<StrokeCrossings> crossings=[];
    bool paperCrossings;
    readonly Dictionary<FrameworkElement,Entry> active=new();
    readonly HashSet<FrameworkElement> visible=new();

    public void Apply(Card card, FrameworkElement panel, ImageSource source, ImageSource? textInk, ImageSource? fillMask, ImageSource? crossingMask, bool paperFrame)
    {
        visible.Clear();
        bool editorSeen=false;
        if(fillMask!=null)(fills??=new FacetFills(card)).BeginFrame(fillMask);
        if(paperCrossings!=paperFrame){ClearCrossings();paperCrossings=paperFrame;}
        if(crossingMask!=null){
            if(crossings.Count==0){
                crossings.Add(new StrokeCrossings(card,paper:paperFrame));
                if(!paperFrame)crossings.Add(new StrokeCrossings(card,deepen:true));
            }
            foreach(var layer in crossings)layer.BeginFrame(crossingMask);
        }else ClearCrossings();
        Visit(panel);
        if(!editorSeen){editorInk?.Dispose();editorInk=null;}
        foreach(var layer in crossings)layer.EndFrame();
        fills?.EndFrame();
        foreach(var element in active.Keys.Where(e=>!visible.Contains(e)).ToArray())Restore(element);

        void Visit(DependencyObject node){
            if(node is FrameworkElement e){
                if(!e.IsVisible || e.ActualWidth<=0 || e.ActualHeight<=0 ||
                    e==card.MenuBox || (fillMask==null && (e==card.ContextBox || e is RadioButton { IsChecked:true })))return;
                if(fillMask!=null && e is Border surface)fills!.Visit(surface,paperFrame);
                // The completion check sits on its own light badge.
                if(e is Border { Background:SolidColorBrush fill } && fill.Color.A>=160)return;
                DependencyProperty? property=e switch {
                    TextBlock=>TextBlock.ForegroundProperty,
                    TextBox=>System.Windows.Controls.Control.ForegroundProperty,
                    Path=>Shape.StrokeProperty,
                    _=>null
                };
                if(property!=null){
                    var ink=e is TextBlock or TextBox ? textInk??source : source;
                    var shell=card.GlassShell;
                    var pos=e.TranslatePoint(new Point(),shell);
                    if(paperFrame){
                        // Paper keeps the original title, label and selected-option colours.
                        if(e is TextBlock or TextBox)foreach(var layer in crossings)layer.Visit(e,pos);
                        return;
                    }
                    if(e is TextBox editor){
                        (editorInk??=new(editor)).Apply(shell,(BitmapSource)ink);editorSeen=true;
                        foreach(var layer in crossings)layer.Visit(editor,pos);
                        return;
                    }
                    var rect=new Rect(-pos.X,-pos.Y,shell.ActualWidth,shell.ActualHeight);
                    if(!active.TryGetValue(e,out var entry)){
                        object original=(object?)BindingOperations.GetBindingBase(e,property)??e.ReadLocalValue(property);
                        var brush=new ImageBrush(ink){Stretch=Stretch.Fill,ViewportUnits=BrushMappingMode.Absolute,Viewport=rect};
                        active[e]=entry=new Entry(property,original,brush);
                        e.SetValue(property,brush);
                    }else{
                        if(entry.Brush.ImageSource!=ink)entry.Brush.ImageSource=ink;
                        if(entry.Brush.Viewport!=rect)entry.Brush.Viewport=rect;
                    }
                    if(e is TextBlock or TextBox)foreach(var layer in crossings)layer.Visit(e,pos);
                    visible.Add(e);
                    return;
                }
            }
            for(int i=0;i<VisualTreeHelper.GetChildrenCount(node);++i)Visit(VisualTreeHelper.GetChild(node,i));
        }
    }
    void Restore(FrameworkElement element){
        var entry=active[element];
        if(entry.Original==DependencyProperty.UnsetValue)element.ClearValue(entry.Property);
        else if(entry.Original is BindingBase binding)BindingOperations.SetBinding(element,entry.Property,binding);
        else element.SetValue(entry.Property,entry.Original);
        active.Remove(element);
    }
    void ClearCrossings(){
        foreach(var layer in crossings)layer.Dispose();
        crossings.Clear();
    }
    public void Clear(){
        ClearCrossings();
        editorInk?.Dispose();editorInk=null;
        fills?.Clear();fills=null;
        foreach(var element in active.Keys.ToArray())Restore(element);
        visible.Clear();
    }
}
