using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Effects;
using System.Windows.Media.Imaging;
using System.Windows.Media.Media3D;
using Brush = System.Windows.Media.Brush;
using Color = System.Windows.Media.Color;
using Point = System.Windows.Point;
using TextBox = System.Windows.Controls.TextBox;

namespace FloatNotify;

// WPF's IME obtains the composition underline colour by casting the editor's
// foreground to SolidColorBrush. Apply the spatial ink only to the rendered text.
internal sealed class EditorInk(TextBox editor) : ShaderEffect, IDisposable
{
    static readonly DependencyProperty InputProperty=RegisterPixelShaderSamplerProperty("Input",typeof(EditorInk),0);
    static readonly DependencyProperty InkProperty=RegisterPixelShaderSamplerProperty("Ink",typeof(EditorInk),1,SamplingMode.Bilinear);
    static readonly DependencyProperty KeyProperty=DependencyProperty.Register("Key",typeof(Point3D),typeof(EditorInk),
        new UIPropertyMetadata(new Point3D(),PixelShaderConstantCallback(0)));
    static readonly PixelShader shader=LoadShader();
    readonly Brush original=editor.Foreground;
    readonly SolidColorBrush foreground=new();
    readonly ImageBrush ink=new(){Stretch=Stretch.Fill};
    readonly byte[] sample=new byte[4];
    FrameworkElement? textView;

    static PixelShader LoadShader(){
        using var code=typeof(EditorInk).Assembly.GetManifestResourceStream("FloatNotify.EditorInk.ps")!;
        var result=new PixelShader();result.SetStreamSource(code);result.Freeze();return result;
    }

    internal void Apply(FrameworkElement shell,BitmapSource map){
        var origin=editor.TranslatePoint(new Point(),shell);
        var caret=editor.IsKeyboardFocusWithin && editor.IsArrangeValid
            ? editor.GetRectFromCharacterIndex(editor.CaretIndex) : Rect.Empty;
        double x=origin.X+(caret.IsEmpty?editor.Padding.Left:caret.X);
        double y=origin.Y+(caret.IsEmpty?editor.Padding.Top+editor.FontSize/2:caret.Y+caret.Height/2);
        int px=Math.Clamp((int)(x*map.PixelWidth/shell.ActualWidth),0,map.PixelWidth-1);
        int py=Math.Clamp((int)(y*map.PixelHeight/shell.ActualHeight),0,map.PixelHeight-1);
        map.CopyPixels(new Int32Rect(px,py,1,1),sample,4,0);
        var color=Color.FromRgb(sample[2],sample[1],sample[0]);
        if(PixelShader==null){
            PixelShader=shader;SetValue(InkProperty,ink);
            UpdateShaderValue(InputProperty);UpdateShaderValue(InkProperty);UpdateShaderValue(KeyProperty);
        }
        if(color!=foreground.Color){
            foreground.Color=color;SetValue(KeyProperty,new Point3D(color.R/255d,color.G/255d,color.B/255d));
        }
        if(editor.Foreground!=foreground)editor.SetCurrentValue(System.Windows.Controls.Control.ForegroundProperty,foreground);
        // Keep scrollbars, selection chrome and the input method's adorner native.
        var host=editor.Template?.FindName("PART_ContentHost",editor) as ScrollViewer;
        var view=host?.Content as FrameworkElement;
        if(view!=textView){
            if(textView?.Effect==this)textView.ClearValue(UIElement.EffectProperty);
            textView=view;
        }
        if(view==null || view.ActualWidth<=0 || view.ActualHeight<=0)return;
        var pos=view.TranslatePoint(new Point(),shell);
        var box=new Rect(pos.X/shell.ActualWidth,pos.Y/shell.ActualHeight,view.ActualWidth/shell.ActualWidth,view.ActualHeight/shell.ActualHeight);
        if(ink.ImageSource!=map)ink.ImageSource=map;
        if(ink.Viewbox!=box)ink.Viewbox=box;
        if(view.Effect!=this)view.Effect=this;
    }
    public void Dispose(){
        if(textView?.Effect==this)textView.ClearValue(UIElement.EffectProperty);
        if(editor.Foreground==foreground)editor.SetCurrentValue(System.Windows.Controls.Control.ForegroundProperty,original);
        textView=null;ink.ImageSource=null;
    }
}
