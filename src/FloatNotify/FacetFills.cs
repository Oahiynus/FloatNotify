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
    readonly Brush selected=(Brush)card.FindResource("ActiveAnswerGlass");
    readonly Brush hover=Card.Paint("#53FFFFFF");
    ImageSource? source;

    public void BeginFrame(ImageSource mask){source=mask;seen.Clear();}
    public void Visit(Border border,bool paperFrame){
        var option=border.TemplatedParent as RadioButton;
        bool row=option!=null && border.Name=="Row";
        bool tint=card.UsesDaylightAnswer && !paperFrame && border.Name=="SelectionTint";
        var night=border.Name=="NightSelection"?card.NightSelectionMask:null;
        if(!row && !tint && night==null && border!=card.EditorFrame && border!=card.ContextBox)return;
        seen.Add(border);
        var shell=card.GlassShell;
        var pos=border.TranslatePoint(new Point(),shell);
        var box=new Rect(pos.X/shell.ActualWidth,pos.Y/shell.ActualHeight,
            border.ActualWidth/shell.ActualWidth,border.ActualHeight/shell.ActualHeight);
        var image=night??source;
        if(fills.TryGetValue(border,out var fill)){
            if(fill.Mask.Viewbox!=box)fill.Mask.Viewbox=box;
            if(fill.Mask.ImageSource!=image)fill.Mask.ImageSource=image;
            return;
        }
        var mask=new ImageBrush(image){Stretch=Stretch.Fill,Viewbox=box};
        if(night!=null){
            mask.Opacity=.03;
            fills[border]=new Fill(border.ReadLocalValue(Border.BackgroundProperty),mask);
            border.Background=mask;
            return;
        }
        if(tint){
            fills[border]=new Fill(border.ReadLocalValue(Border.BackgroundProperty),mask);
            border.Background=DaylightSelection((SolidColorBrush)card.FindResource("ActiveAnswerTint"),mask);
            return;
        }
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
    // Mix the two tint colors before applying the single, uniform overlay opacity.
    // Paper uses the template tint directly, including when the paper fill is attenuated.
    static DrawingBrush DaylightSelection(SolidColorBrush daylight, ImageBrush mask)
    {
        var tile=new RectangleGeometry(new Rect(0,0,1,1));
        var blue=new DrawingGroup{OpacityMask=mask};
        blue.Children.Add(new GeometryDrawing(new SolidColorBrush(daylight.Color),null,tile));
        var glass=new DrawingGroup();
        glass.Children.Add(new GeometryDrawing(System.Windows.Media.Brushes.White,null,tile));
        glass.Children.Add(blue);
        return new DrawingBrush(glass){Opacity=daylight.Opacity};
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
