#include <windows.h>
#include <unknwn.h>
#include <dispatcherqueue.h>
#include <d2d1effects.h>
#include <dwmapi.h>
#pragma comment(lib,"user32.lib")
#include <windows.graphics.effects.interop.h>
#include <windows.ui.composition.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Effects.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Composition.Desktop.h>
#include <winrt/Windows.System.h>
#include <algorithm>
#include <vector>

using namespace winrt;
using namespace Windows::Foundation;
using namespace Windows::Graphics::Effects;
using namespace Windows::UI::Composition;
using namespace Windows::UI::Composition::Desktop;
namespace abiEffects = ABI::Windows::Graphics::Effects;

// Windows Composition reads this small Direct2D graph directly. The source is
// the compositor's live backdrop, so the process never captures desktop pixels.
struct Effect : implements<Effect, IGraphicsEffect, IGraphicsEffectSource, abiEffects::IGraphicsEffectD2D1Interop>
{
    GUID id;
    std::vector<IPropertyValue> properties;
    IGraphicsEffectSource input;
    hstring name;
    Effect(GUID cls, std::vector<IPropertyValue> values, IGraphicsEffectSource const& source)
        : id(cls), properties(std::move(values)), input(source) {}
    hstring Name() const { return name; }
    void Name(hstring const& value) { name=value; }
    HRESULT __stdcall GetEffectId(GUID* out) noexcept final { *out=id; return S_OK; }
    HRESULT __stdcall GetNamedPropertyMapping(LPCWSTR, UINT*, abiEffects::GRAPHICS_EFFECT_PROPERTY_MAPPING*) noexcept final { return E_INVALIDARG; }
    HRESULT __stdcall GetPropertyCount(UINT* out) noexcept final { *out=(UINT)properties.size();return S_OK; }
    HRESULT __stdcall GetProperty(UINT index,ABI::Windows::Foundation::IPropertyValue** out) noexcept final {
        *out=nullptr; if(index>=properties.size())return E_BOUNDS;
        return winrt::get_unknown(properties[index])->QueryInterface(IID_PPV_ARGS(out));
    }
    HRESULT __stdcall GetSourceCount(UINT* out) noexcept final { *out=1;return S_OK; }
    HRESULT __stdcall GetSource(UINT index,abiEffects::IGraphicsEffectSource** out) noexcept final {
        *out=nullptr; if(index!=0)return E_BOUNDS;
        return winrt::get_unknown(input)->QueryInterface(IID_PPV_ARGS(out));
    }
};
static IPropertyValue integer(unsigned v){return PropertyValue::CreateUInt32(v).as<IPropertyValue>();}
static auto& compositor(){
    // WPF/WinForms already pumps this STA. Keep its dispatcher for the resident's lifetime.
    static const auto queue=[] {
        auto q=Windows::System::DispatcherQueue::GetForCurrentThread();
        Windows::System::DispatcherQueueController controller{nullptr};
        if(!q)check_hresult(CreateDispatcherQueueController({sizeof(DispatcherQueueOptions),DQTYPE_THREAD_CURRENT,DQTAT_COM_STA},
            reinterpret_cast<ABI::Windows::System::IDispatcherQueueController**>(put_abi(controller))));
        return controller;
    }();
    static Compositor instance;return instance;
}
struct Surface {
    Compositor c{nullptr};
    DesktopWindowTarget target{nullptr};
    CompositionBackdropBrush backdrop{nullptr};
    explicit Surface(HWND hwnd): c(compositor()) {
        BOOL enable=TRUE;
        check_hresult(DwmSetWindowAttribute(hwnd,DWMWA_USE_HOSTBACKDROPBRUSH,&enable,sizeof enable));
        check_hresult(c.as<ABI::Windows::UI::Composition::Desktop::ICompositorDesktopInterop>()->CreateDesktopWindowTarget(hwnd,TRUE,
            reinterpret_cast<ABI::Windows::UI::Composition::Desktop::IDesktopWindowTarget**>(put_abi(target))));
        backdrop=c.CreateHostBackdropBrush();
    }
    CompositionBrush brush(IGraphicsEffect const& effect) {
        auto b=c.CreateEffectFactory(effect).CreateBrush();
        b.SetSourceParameter(L"desktop",backdrop);return b;
    }
    void paint(int width,int height,float dpi,float radius){
        auto root=c.CreateContainerVisual();
        CompositionEffectSourceParameter source(L"desktop");
        auto layer=[&](float inset,CompositionBrush const& brush){
            auto geometry=c.CreateRoundedRectangleGeometry();
            float r=(std::max)(1.f,radius*dpi-inset);
            geometry.Offset({inset,inset});geometry.Size({width-2*inset,height-2*inset});geometry.CornerRadius({r,r});
            auto sprite=c.CreateSpriteVisual();sprite.Size({(float)width,(float)height});
            sprite.Clip(c.CreateGeometricClip(geometry));sprite.Brush(brush);
            root.Children().InsertAtTop(sprite);
        };
        auto blur=make<Effect>(CLSID_D2D1GaussianBlur,std::vector<IPropertyValue>{
            PropertyValue::CreateSingle(12.f*dpi).as<IPropertyValue>(),integer(1),integer(1)},source);
        layer(0.f,brush(blur));
        target.Root(root);
    }
};
extern "C" __declspec(dllexport) HRESULT GlassCreate(HWND hwnd,Surface** out) noexcept {
    *out=nullptr;try{*out=new Surface(hwnd);return S_OK;}catch(...){return to_hresult();}
}
extern "C" __declspec(dllexport) HRESULT GlassDrawFrosted(Surface* s,int w,int h,float dpi,float radius) noexcept {
    try{s->paint(w,h,dpi,radius);return S_OK;}catch(...){return to_hresult();}
}
extern "C" __declspec(dllexport) void GlassDestroy(Surface* s) noexcept {delete s;}
