using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Media;
using Binding = System.Windows.Data.Binding;
using Brush = System.Windows.Media.Brush;
using Point = System.Windows.Point;
using RadioButton = System.Windows.Controls.RadioButton;

namespace FloatNotify;

// Mask the paint inside each control. The rounded border, checkmark, focus ring
// and text remain independent. The original template owns them throughout.
internal sealed class FacetFills(Card card) : IMultiValueConverter
{
    sealed record Fill(object Original, ImageBrush Mask);
    readonly Dictionary<Border,Fill> fills=new();
    readonly HashSet<Border> seen=new();
    readonly Brush normal=(Brush)card.FindResource("Lens");
    readonly Brush selected=(Brush)card.FindResource("SelectedAnswerGlass");
    readonly Brush hover=Card.Paint("#53FFFFFF");
    ImageSource? source;

    public void BeginFrame(ImageSource mask){source=mask;seen.Clear();}
    public void Visit(Border border){
        var option=border.TemplatedParent as RadioButton;
        bool row=option!=null && border.Name=="Row";
        if(!row && border!=card.EditorFrame && border!=card.ContextBox)return;
        seen.Add(border);
        var shell=card.GlassShell;
        var pos=border.TranslatePoint(new Point(),shell);
        var box=new Rect(pos.X/shell.ActualWidth,pos.Y/shell.ActualHeight,
            border.ActualWidth/shell.ActualWidth,border.ActualHeight/shell.ActualHeight);
        if(fills.TryGetValue(border,out var fill)){
            if(fill.Mask.Viewbox!=box)fill.Mask.Viewbox=box;
            if(fill.Mask.ImageSource!=source)fill.Mask.ImageSource=source;
            return;
        }
        var mask=new ImageBrush(source){Stretch=Stretch.Fill,Viewbox=box};
        var paint=new GeometryDrawing(border.Background,null,new RectangleGeometry(new Rect(0,0,1,1)));
        if(row){
            var states=new MultiBinding{Converter=this};
            states.Bindings.Add(new Binding(nameof(RadioButton.IsChecked)){Source=option});
            states.Bindings.Add(new Binding(nameof(RadioButton.IsMouseOver)){Source=option});
            BindingOperations.SetBinding(paint,GeometryDrawing.BrushProperty,states);
        }
        var layer=new DrawingGroup{OpacityMask=mask};layer.Children.Add(paint);
        fills[border]=new Fill(border.ReadLocalValue(Border.BackgroundProperty),mask);
        border.Background=new DrawingBrush(layer){Stretch=Stretch.Fill};
    }
    object IMultiValueConverter.Convert(object[] values,Type type,object parameter,CultureInfo culture)=>
        values[0] is true?selected:values[1] is true?hover:normal;
    object[] IMultiValueConverter.ConvertBack(object value,Type[] types,object parameter,CultureInfo culture)=>
        throw new NotSupportedException();

    public void EndFrame(){
        foreach(var border in fills.Keys.Where(b=>!seen.Contains(b)).ToArray())Restore(border);
    }
    void Restore(Border border){
        var original=fills[border].Original;
        if(original==DependencyProperty.UnsetValue)border.ClearValue(Border.BackgroundProperty);
        else border.SetValue(Border.BackgroundProperty,original);
        fills.Remove(border);
    }
    public void Clear(){
        foreach(var border in fills.Keys.ToArray())Restore(border);
        seen.Clear();source=null;
    }
}
