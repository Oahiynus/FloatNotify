using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Effects;

namespace FloatNotify;

internal sealed class GlassInk : ShaderEffect
{
    static readonly PixelShader Shader=LoadShader();
    static readonly DependencyProperty InputProperty=RegisterPixelShaderSamplerProperty("Input",typeof(GlassInk),0);
    static readonly DependencyProperty MaskProperty=RegisterPixelShaderSamplerProperty("Mask",typeof(GlassInk),1,SamplingMode.Bilinear);

    internal GlassInk(){
        PixelShader=Shader;
        UpdateShaderValue(InputProperty);
        UpdateShaderValue(MaskProperty);
    }
    internal void SetMask(ImageBrush mask)=>SetValue(MaskProperty,mask);

    static PixelShader LoadShader(){
        using var stream=typeof(GlassInk).Assembly.GetManifestResourceStream("FloatNotify.GlassInk.ps")
            ?? throw new InvalidOperationException("缺少映境玻璃字色着色器。");
        var shader=new PixelShader();
        shader.SetStreamSource(stream);
        shader.Freeze();
        return shader;
    }
}
