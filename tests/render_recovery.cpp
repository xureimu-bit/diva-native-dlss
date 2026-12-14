// CPU-only control-flow fixture. Run via run_render_recovery.py, which extracts
// the production code into inputs.inc and renderer.inc in a temporary directory.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <iterator>
#include <string>
#include <unordered_map>

using UINT = unsigned;
using LONG = long;
using DXGI_FORMAT = unsigned;
using D3D11_PRIMITIVE_TOPOLOGY = unsigned;
constexpr UINT VK_F4=115, VK_F7=118;
enum : UINT {
    DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM,
    DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_R32G8X24_TYPELESS,
    DXGI_FORMAT_D32_FLOAT_S8X24_UINT, DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_D24_UNORM_S8_UINT,
    DXGI_FORMAT_R16_TYPELESS, DXGI_FORMAT_D16_UNORM, DXGI_FORMAT_R16G16_FLOAT,
    D3D11_DSV_DIMENSION_TEXTURE2D=1, D3D11_DSV_DIMENSION_TEXTURE2DMS=2,
    D3D11_RTV_DIMENSION_TEXTURE2D=1, D3D11_RTV_DIMENSION_TEXTURE2DMS=2,
    D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST=1, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP=2,
    D3D11_FORMAT_SUPPORT_MULTISAMPLE_RESOLVE=1, D3D11_CENTER_MULTISAMPLE_PATTERN=~1u
};
#define FAILED(x) ((x)<0)
#define IID_PPV_ARGS(x) x
template<class... A> void Log(A...) {}
int PollPanelHotkeys(bool*) { return 0; }

struct D3D11_VIEWPORT { float TopLeftX=0,TopLeftY=0,Width=1920,Height=1080,MinDepth=0,MaxDepth=1; };
struct D3D11_TEXTURE2D_DESC {
    UINT Width=1920,Height=1080,ArraySize=1,MipLevels=1,Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    struct { UINT Count=1,Quality=0; } SampleDesc;
};
struct D3D11_DEPTH_STENCIL_DESC { bool DepthEnable=true; };
struct D3D11_RENDER_TARGET_VIEW_DESC {
    UINT Format=DXGI_FORMAT_R8G8B8A8_UNORM,ViewDimension=1;
    struct { UINT MipSlice=0; } Texture2D;
};
using D3D11_DEPTH_STENCIL_VIEW_DESC=D3D11_RENDER_TARGET_VIEW_DESC;
struct D3D11_RECT { LONG x,y,w,h; };

// The scene target, the UI target, and the swap-chain backbuffer are separate.
struct Graphics {
    D3D11_TEXTURE2D_DESC desc{};
    D3D11_VIEWPORT vp{};
    Graphics *rt=nullptr,*depth=nullptr;
    void GetDesc(D3D11_TEXTURE2D_DESC* out) { *out=desc; }
    void GetDesc(D3D11_RENDER_TARGET_VIEW_DESC* out) { out->Format=desc.Format; }
    void GetDesc(D3D11_DEPTH_STENCIL_DESC* out) { out->DepthEnable=true; }
    void GetResource(Graphics** out) { *out=this; }
    void GetImmediateContext(Graphics** out) { *out=this; }
    void ClearState() {}
    void Flush() {}
    void RSGetViewports(UINT* n,D3D11_VIEWPORT* out) { *n=1;*out=vp; }
    void RSSetViewports(UINT,D3D11_VIEWPORT* in) { vp=*in; }
    void OMGetRenderTargets(UINT,Graphics** t,Graphics** d) { if(t)*t=rt;if(d)*d=depth; }
    void OMGetDepthStencilState(Graphics** out,void*) { *out=nullptr; }
    void IAGetPrimitiveTopology(UINT* v) { *v=D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST; }
    void CheckMultisampleQualityLevels(UINT,UINT,UINT* out) { *out=1; }
    int CheckFormatSupport(UINT,UINT* out) { *out=1;return 0; }
    int CreateRenderTargetView(Graphics* a,void*,Graphics** out) { *out=a;return 0; }
    int GetBuffer(UINT,Graphics** out) { *out=rt;return 0; }
    template<class... A> void PSSetShaderResources(A...) {}
    template<class... A> void PSSetSamplers(A...) {}
    template<class... A> void OMSetRenderTargets(A...) {}
    template<class... A> void RSSetScissorRects(A...) {}
    template<class... A> void RSSetState(A...) {}
};
template<class T> struct ComPtr {
    T* ptr;
    ComPtr(T* p=nullptr):ptr(p) {}
    T* Get() const { return ptr; }
    T* operator->() const { return ptr; }
    T** operator&() { return &ptr; }
    operator bool() const { return ptr!=nullptr; }
    bool operator!=(std::nullptr_t) const { return ptr!=nullptr; }
    void As(T** p) { *p=ptr; }
};
using ID3D11Device=Graphics;
using ID3D11DeviceContext=Graphics;
using IDXGISwapChain=Graphics;
using ID3D11RenderTargetView=Graphics;
using ID3D11Texture2D=Graphics;
using ID3D11Resource=Graphics;
using ID3D11ShaderResourceView=Graphics;
using ID3D11DepthStencilView=Graphics;
using ID3D11DepthStencilState=Graphics;
using ID3D11BlendState=Graphics;
struct PipelineState { explicit PipelineState(Graphics*) {} };
using DrawCall=void(*)(Graphics*,bool,UINT,UINT,int);
struct Surface {
    Graphics resource;
    ComPtr<Graphics> texture{&resource},srv{&resource},rtv{&resource};
};

enum class Failure { None, Init, Parameters, Create, Evaluate };
struct Calls {
    Failure failure=Failure::None;
    int init=0, alloc=0, create=0, evaluate=0, reset=-1;
    int total() const { return init+alloc+create+evaluate; }
} calls;
std::wstring GameDirectory() { return L"."; }
std::wstring ModDirectory() { return L"."; }
void CreateDirectoryW(const wchar_t*,void*) {}
struct NVSDK_NGX_FeatureCommonInfo { struct { const wchar_t** paths; int count; } PathListInfo{}; };
constexpr int NVSDK_NGX_ENGINE_TYPE_CUSTOM=0,NVSDK_NGX_Version_API=0;
struct NVSDK_NGX_Handle {} feature;
struct NVSDK_NGX_Parameter {
    template<class T> void Set(const char*,T) {}
    void Set(const char* key,int v) { if(std::strcmp("Reset",key)==0)calls.reset=v; }
} parameters;
template<class... A> int NVSDK_NGX_D3D11_Init_with_ProjectID(A...) {
    ++calls.init;
    return calls.failure!=Failure::Init;
}
int NVSDK_NGX_D3D11_AllocateParameters(NVSDK_NGX_Parameter** out) {
    ++calls.alloc;
    if(calls.failure==Failure::Parameters)return 0;
    *out=&parameters;
    return 1;
}
void NVSDK_NGX_D3D11_DestroyParameters(NVSDK_NGX_Parameter*) {}
void NVSDK_NGX_D3D11_ReleaseFeature(NVSDK_NGX_Handle*) {}
void NVSDK_NGX_D3D11_Shutdown1(Graphics*) {}
int SafeCreate(Graphics*,NVSDK_NGX_Parameter*,NVSDK_NGX_Handle** out) {
    ++calls.create;
    if(calls.failure==Failure::Create)return 0;
    *out=&feature;
    return 1;
}
int SafeEvaluate(Graphics*,NVSDK_NGX_Handle*,NVSDK_NGX_Parameter*) {
    ++calls.evaluate;
    return calls.failure!=Failure::Evaluate;
}

#include "inputs.inc"

struct NeuralRendering {
    unsigned frames=0;
    bool resetPending=true,lastReset=false,available=true;
    bool Unavailable() const { return false; }
    int StatusCode() const { return 6; }
    unsigned Frames() const { return frames; }
    void ResetHistory() { resetPending=true; }
    void EndProfile(Graphics*,bool) {}
};
struct GeometryHistory { uint64_t frame=0;size_t bytes=0; };
struct Renderer {
    ComPtr<Graphics> device,context,composePS,debugPS,composeScaledPS,gradeScaledPS,
        gradeComposePS,gradeHeldPS,heldPS,linearClamp,clippedRaster,depthCopy;
    std::unordered_map<int,GeometryHistory> history;
    std::unordered_map<int,unsigned> occurrences;
    bool previewActive=false,runtimePresent=true,colorScene=false,copyDepthOk=true;
    bool ColorReady() const { return false; }
    static bool ColorFormat(DXGI_FORMAT) { return true; }
    void BindGrade() {}
    void RecordColorFrame() {}
    void ShowToast() {}
    void PersistSetting(const wchar_t*,bool) {}
    void CheckSettings() {}
    void RenderBadge(Graphics*,DrawCall) {}
    template<class... A> bool GradeUnfilteredScene(A...) { return false; }
    bool MatchCopySurface(Surface& s,const D3D11_TEXTURE2D_DESC& desc) {
        s.texture->desc=desc;
        return true;
    }
    bool CopyDepth() { return copyDepthOk; }
    template<class... A> void CopyColor(A...) {}
    template<class... A> void PrepareInputs(A...) {}
    template<class... A> void BindFullscreen(A...) {}
    void SetRect(const SceneRect&) {}
    Graphics* ProcessNeural(Graphics* input,DrawCall) {
        if(!neural.available)return nullptr;
        ++neural.frames;
        neural.lastReset=reset||neural.resetPending;
        neural.resetPending=false;
        return input;
    }
#include "renderer.inc"
};

void draw(Graphics*,bool,UINT,UINT,int) {}
struct Simulation {
    Graphics context,swap,back,scene,ui,depth;
    Renderer renderer;
    bool jitter=false;
    Simulation() {
        calls={};
        swap.rt=&back;
        depth.desc.Format=DXGI_FORMAT_D32_FLOAT;
        renderer.device=&context;
        renderer.context=&context;
        renderer.depthCopy=&depth;
        renderer.SetScreenExtent(1920,1080);
        renderer.configuredFlags=1;
        renderer.initialized=true;
        renderer.UseWindowKeyEvents(true);
        renderer.neuralEnabled=true;
    }
    void frame(UINT key=0,bool geometry=true) {
        if(geometry) {
            context.rt=&scene;context.depth=&depth;
            Renderer::ViewportRestore restore;
            renderer.BeforeDraw(&context,restore);
            jitter=context.vp.TopLeftX!=0||context.vp.TopLeftY!=0;
            // Substitute a successful geometry replay, not the GPU work itself.
            if(renderer.drawReady) {
                renderer.layout=renderer.drawLayout;
                renderer.nativeDraws=1;
                renderer.width=1920;renderer.height=1080;
            }
        }
        context.rt=&ui;context.depth=nullptr;
        renderer.BeginOverlay();
        renderer.ResolveBeforeUI(&context,draw);
        ++renderer.uiDraws;++renderer.totalDraws;
        renderer.EndOverlay();
        if(key)renderer.QueueKey(key);
        renderer.Present(&swap,draw);
    }
};

bool explicitRetry(Failure failure) {
    Simulation s;
    calls.failure=failure;
    s.frame();
    int failedCalls=calls.total();
    for(int i=0;i<12;++i)s.frame();
    if(!failedCalls||s.renderer.enabled||calls.total()!=failedCalls)return false;
    calls.failure=Failure::None;
    s.frame(VK_F4);
    int before=calls.evaluate;
    s.frame();
    if(!s.renderer.enabled||calls.evaluate!=before+1||calls.reset!=1)return false;
    int creates=calls.create;
    s.frame(VK_F4);s.frame(VK_F4);s.frame();
    return calls.create==creates&&s.renderer.enabled;
}

bool outputRecovery(bool rejectedTarget) {
    Simulation s;
    s.frame();
    const int before=calls.evaluate;
    if(rejectedTarget)s.ui.desc.Width=1280;
    else s.renderer.copyDepthOk=false;
    bool stable=true;
    for(int i=0;i<121;++i) {
        s.frame();
        if(i>0&&s.jitter)stable=false;
    }
    // The valid swap chain must not become an after-UI fallback.
    if(calls.evaluate!=before||s.renderer.PanelStatus()!=(rejectedTarget?14u:15u))return false;
    s.ui.desc.Width=1920;
    s.renderer.copyDepthOk=true;
    s.frame();
    if(s.jitter||calls.evaluate!=before+1||calls.reset!=1||!s.renderer.neural.lastReset)return false;
    s.frame();
    return stable&&s.jitter&&calls.evaluate==before+2&&calls.reset==0&&!s.renderer.neural.lastReset;
}

bool previewHistory() {
    Simulation s;
    s.frame();s.frame(VK_F4+1);
    const auto before=calls.evaluate;
    const auto nrBefore=s.renderer.neural.frames;
    s.frame();
    const bool preserved=s.renderer.reset&&s.renderer.neural.resetPending;
    s.frame(VK_F4+1);
    if(calls.evaluate!=before||s.renderer.neural.frames!=nrBefore)return false;
    s.frame();
    if(!preserved||calls.reset!=1||!s.renderer.neural.lastReset)return false;
    s.frame();
    return calls.evaluate==before+2&&calls.reset==0&&!s.renderer.neural.lastReset;
}

bool previewDuringRecovery() {
    Simulation s;
    s.frame();
    s.renderer.copyDepthOk=false;
    s.frame(VK_F4+1);
    s.renderer.copyDepthOk=true;
    const int before=calls.evaluate;
    s.frame();
    if(s.jitter||calls.evaluate!=before)return false;
    s.frame(VK_F4+1);
    s.frame();
    if(s.jitter||calls.evaluate!=before+1||calls.reset!=1||!s.renderer.neural.lastReset)return false;
    s.frame();
    return s.jitter&&calls.reset==0;
}

bool heldStatus(bool useNr) {
    Simulation s;
    s.renderer.neural.available=useNr;
    s.frame();
    const auto status=useNr?8u:7u;
    if(s.renderer.PanelStatus()!=status)return false;
    const auto nrFrames=s.renderer.neural.frames;
    for(int i=0;i<3;++i) {
        s.frame(0,false);
        if(s.renderer.PanelStatus()!=status||s.renderer.neural.frames!=nrFrames)return false;
    }
    s.ui.desc.Width=1280;
    s.frame(0,false);
    return s.renderer.PanelStatus()==7;
}

int main() {
    int failures=0;
    auto check=[&](const char* name,bool ok) {
        std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';
        if(!ok)++failures;
    };
    check("retry after initialization failure",explicitRetry(Failure::Init));
    check("retry after parameter failure",explicitRetry(Failure::Parameters));
    check("retry after creation failure",explicitRetry(Failure::Create));
    check("retry after evaluation failure",explicitRetry(Failure::Evaluate));
    check("rejected UI target and recovery",outputRecovery(true));
    check("failed depth copy and recovery",outputRecovery(false));
    check("motion preview resets both histories",previewHistory());
    check("motion preview during suspended jitter",previewDuringRecovery());
    check("paused NR status",heldStatus(true));
    check("paused DLAA-only status",heldStatus(false));
    return failures?1:0;
}
