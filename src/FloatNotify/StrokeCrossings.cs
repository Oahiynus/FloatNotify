using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Effects;
using Point = System.Windows.Point;
using Rectangle = System.Windows.Shapes.Rectangle;
using TextBox = System.Windows.Controls.TextBox;

namespace FloatNotify;

// The inner mask selects real intersections. After a short blur the outer mask
// clips the pigment back to the background stroke. The live text is drawn above.
internal sealed class StrokeCrossings : IDisposable
{
    readonly Grid parent;
    readonly Grid layer=new(){IsHitTestVisible=false,ClipToBounds=true,Opacity=.80};
    readonly Canvas letters=new();
    readonly RectangleGeometry? shellClip;
    readonly ImageBrush detail=new(){Stretch=Stretch.Fill};
    readonly Dictionary<FrameworkElement,Rectangle> runs=new();
    readonly HashSet<FrameworkElement> seen=new();
    static readonly System.Windows.Media.Brush Pigment=Card.Paint("#15283C");

    // The input is the softened intersection of two strokes. Restore its
    // low-alpha detail before clipping it back to the desktop stroke.
    sealed class CrossingCoverage : ShaderEffect
    {
        static readonly DependencyProperty InputProperty=RegisterPixelShaderSamplerProperty("Input",typeof(CrossingCoverage),0);
        static readonly DependencyProperty PaperProperty=DependencyProperty.Register("Paper",typeof(double),typeof(CrossingCoverage),
            new UIPropertyMetadata(0d,PixelShaderConstantCallback(0)));
        internal static readonly CrossingCoverage Shared=new(false), Paper=new(true);
        CrossingCoverage(bool paper){
            using var code=typeof(CrossingCoverage).Assembly.GetManifestResourceStream("FloatNotify.CrossingCoverage.ps")!;
            var shader=new PixelShader();shader.SetStreamSource(code);shader.Freeze();
            PixelShader=shader;SetValue(PaperProperty,paper?1d:0d);
            UpdateShaderValue(InputProperty);UpdateShaderValue(PaperProperty);Freeze();
        }
    }

    internal StrokeCrossings(Card card,bool deepen=false,bool paper=false){
        parent=(Grid)card.GlassShell.Parent;
        if(deepen||paper){
            // The desktop mask covers the whole shell. Give both opacity masks
            // those exact drawing bounds, even when only one short label is visible.
            letters.Background=layer.Background=System.Windows.Media.Brushes.Transparent;
            layer.Opacity=paper ? .90 : .36;
        }
        var soften=new Grid{Effect=new BlurEffect{Radius=3,KernelType=KernelType.Gaussian}};
        letters.OpacityMask=layer.OpacityMask=detail;
        soften.Children.Add(letters);
        var coverage=new Grid{Effect=paper?CrossingCoverage.Paper:CrossingCoverage.Shared};
        if(deepen||paper)coverage.Clip=shellClip=new RectangleGeometry();
        coverage.Children.Add(soften);
        layer.Children.Add(coverage);
        parent.Children.Insert(parent.Children.IndexOf(card.GlassShell)+1,layer);
    }

    internal void BeginFrame(ImageSource marks){
        seen.Clear();
        if(shellClip!=null){
            var bounds=new Rect(parent.RenderSize);
            if(shellClip.Rect!=bounds)shellClip.Rect=bounds;
        }
        if(detail.ImageSource!=marks)detail.ImageSource=marks;
    }

    internal void Visit(FrameworkElement text,Point position){
        if(text is TextBox editor && (editor.Text.Length==0 || editor.SelectionLength!=0))return;
        var bounds=new Rect(text.RenderSize);
        var visible=bounds;
        for(DependencyObject? p=VisualTreeHelper.GetParent(text);p!=null && p!=parent;p=VisualTreeHelper.GetParent(p)){
            if(p is FrameworkElement { ClipToBounds:true } clip){
                var origin=clip.TranslatePoint(new Point(),text);
                visible.Intersect(new Rect(origin,clip.RenderSize));
            }
        }
        if(visible.IsEmpty)return;
        if(!runs.TryGetValue(text,out var shape)){
            var glyphs=new VisualBrush(text){AutoLayoutContent=false,Stretch=Stretch.Fill,ViewboxUnits=BrushMappingMode.Absolute};
            runs[text]=shape=new Rectangle{Fill=Pigment,OpacityMask=glyphs};
            letters.Children.Add(shape);
        }
        seen.Add(text);
        var brush=(VisualBrush)shape.OpacityMask;
        if(brush.Viewbox!=bounds)brush.Viewbox=bounds;
        if(shape.Width!=bounds.Width)shape.Width=bounds.Width;
        if(shape.Height!=bounds.Height)shape.Height=bounds.Height;
        if(Canvas.GetLeft(shape)!=position.X)Canvas.SetLeft(shape,position.X);
        if(Canvas.GetTop(shape)!=position.Y)Canvas.SetTop(shape,position.Y);
        if(visible==bounds){if(shape.Clip!=null)shape.Clip=null;}
        else if(shape.Clip is not RectangleGeometry current || current.Rect!=visible)shape.Clip=new RectangleGeometry(visible);
        shape.Opacity=text.Opacity;
    }
    internal void EndFrame(){
        foreach(var text in runs.Keys.Where(text=>!seen.Contains(text)).ToArray()){
            var shape=runs[text];
            ((VisualBrush)shape.OpacityMask).Visual=null;
            letters.Children.Remove(shape);runs.Remove(text);
        }
    }
    public void Dispose(){
        parent.Children.Remove(layer);
        foreach(var shape in runs.Values)((VisualBrush)shape.OpacityMask).Visual=null;
        runs.Clear();seen.Clear();
    }
}
