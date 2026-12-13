#pragma once
#include "common.hpp"
#include "neural.hpp"
#include "color_grade.hpp"
#include "state.hpp"
#include "scene_layout.hpp"
#include "panel_link.hpp"
#include <cstdint>
#include <cstring>
#include <cmath>
#include <atomic>

inline ComPtr<ID3DBlob> Compile(const char* text,const char* entry,const char* profile) {
    ComPtr<ID3DBlob> code,error;
    HRESULT hr=D3DCompile(text,strlen(text),"DivaNativeDLSS",nullptr,nullptr,entry,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error);
    if(FAILED(hr)){Log("shader %s failed=%08X %s",entry,hr,error?static_cast<char*>(error->GetBufferPointer()):"");code.Reset();}return code;
}
struct Surface {
    ComPtr<ID3D11Texture2D> texture;ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11RenderTargetView> rtv;ComPtr<ID3D11UnorderedAccessView> uav;
    bool Create(ID3D11Device* d,UINT w,UINT h,DXGI_FORMAT f,UINT bind,UINT samples=1,UINT quality=0) {
        D3D11_TEXTURE2D_DESC desc{};desc.Width=w;desc.Height=h;desc.MipLevels=1;desc.ArraySize=1;desc.Format=f;desc.SampleDesc={samples,quality};desc.BindFlags=bind;
        HRESULT hr=d->CreateTexture2D(&desc,nullptr,&texture);
        if(SUCCEEDED(hr)&&(bind&D3D11_BIND_SHADER_RESOURCE))hr=d->CreateShaderResourceView(texture.Get(),nullptr,&srv);
        if(SUCCEEDED(hr)&&(bind&D3D11_BIND_RENDER_TARGET))hr=d->CreateRenderTargetView(texture.Get(),nullptr,&rtv);
        if(SUCCEEDED(hr)&&(bind&D3D11_BIND_UNORDERED_ACCESS))hr=d->CreateUnorderedAccessView(texture.Get(),nullptr,&uav);
        if(FAILED(hr)){Log("surface failed=%08X extent=%ux%u format=%u",hr,w,h,f);return false;}return true;
    }
};
struct DrawKey {
    uintptr_t vs=0,vb=0,ib=0,texture=0;
    UINT count=0,start=0,stride=0,offset=0,occurrence=0;
    UINT indexOffset=0,indexFormat=0,topology=0;
    INT base=0;
    bool operator==(const DrawKey& b) const {return vs==b.vs&&vb==b.vb&&ib==b.ib&&texture==b.texture&&count==b.count&&start==b.start&&stride==b.stride&&offset==b.offset&&occurrence==b.occurrence&&base==b.base&&indexOffset==b.indexOffset&&indexFormat==b.indexFormat&&topology==b.topology;}
};
struct KeyHash { size_t operator()(const DrawKey& k) const {
    size_t h=1469598103934665603ull;
    for(auto v:{k.vs,k.vb,k.ib,k.texture,uintptr_t(k.count),uintptr_t(k.start),uintptr_t(k.stride),uintptr_t(k.offset),uintptr_t(k.occurrence),uintptr_t(k.base),uintptr_t(k.indexOffset),uintptr_t(k.indexFormat),uintptr_t(k.topology)}){h^=v;h*=1099511628211ull;}return h;
} };
struct GeometryHistory {
    ComPtr<ID3D11Buffer> buffers[2];ComPtr<ID3D11ShaderResourceView> srvs[2];
    uint64_t frame=UINT64_MAX;UINT write=0;size_t bytes=0;
};
using DrawCall=void(*)(ID3D11DeviceContext*,bool,UINT,UINT,INT);
class Renderer {
    ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11GeometryShader> motionGS;ComPtr<ID3D11PixelShader> motionPS,copyPS,composePS,debugPS,heldPS,badgePS;
    ComPtr<ID3D11PixelShader> guidePS,composeScaledPS,alignPS,alignMsPS;
    ComPtr<ID3D11Buffer> alignConstants;
    ComPtr<ID3D11PixelShader> gradeOnlyPS,gradeComposePS,gradeScaledPS,gradeHeldPS;
    ComPtr<ID3D11GeometryShader> captureStream;
    ComPtr<ID3D11VertexShader> fullscreenVS;
    ComPtr<ID3D11DepthStencilState> equalDepth,noDepth;
    ComPtr<ID3D11BlendState> noBlend;
    ComPtr<ID3D11RasterizerState> fullscreenRaster,clippedRaster;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11Buffer> guideConstants;
    ComPtr<ID3D11Buffer> gradeConstants;
    ComPtr<ID3D11SamplerState> linearClamp;
    Surface motion,input,output,backCopy,pausedRaw;
    Surface sceneMotion,alignedDepth;
    SceneLayout layout{},drawLayout{};
    SceneRect heldRect{};
    SceneVotes votes{};
    bool drawReady=false;
    UINT lastUIWidth=0,lastUIHeight=0;
    unsigned missed=0,blocked=0,skipReason=0;
    bool reportedActive=false;
    bool reportedNr=false;
    UINT rejectedWidth=0,rejectedHeight=0;
    UINT sampleLevels[33]{};
    // Shared with the companion and the installer. Prefer an observed failure
    // at resolve over a rejected auxiliary pass earlier in this frame.
    enum CaptureIssue : unsigned { LayoutMismatch=11, DepthFormat=12, SampleMode=13, UiTarget=14, Processing=15, NoScene=16 };
    void Skip(CaptureIssue reason){skipReason=std::max(skipReason,unsigned(reason));}
    Surface colorCopy;
    ComPtr<ID3D11Texture2D> depthCopy,sceneDepth;
    ComPtr<ID3D11ShaderResourceView> depthSRV;
    std::unordered_map<DrawKey,GeometryHistory,KeyHash> history;
    std::unordered_map<DrawKey,UINT,KeyHash> occurrences;
    size_t historyBytes=0;size_t historyLimit=128*1024*1024;
    UINT width=0,height=0,screenWidth=0,screenHeight=0;bool initialized=false,failed=false,clear=true,reset=true;
    uint64_t frame=0;
    UINT nativeDraws=0,historyDraws=0,uiDraws=0,overlayDepth=0;
    bool resolvedBeforeUI=false,framePublished=false,frameHeld=false;
    bool jitterSuspended=false;
    uint64_t dlssFrames=0;
    UINT totalDraws=0,jitteredDraws=0;unsigned int viewportDiagnostics=0;bool traceOnly=false,captureOnly=false;
    int configuredFlags=-1;
    float jitterX=0,jitterY=0;bool cachedDisplayValid=false;
    Surface cachedDisplay;
    ComPtr<ID3D11ShaderResourceView> heldBase,heldRaw;
    bool heldWasNr=false,cachedBeforeUi=false;
    uint64_t constantsFrame=UINT64_MAX;
    float constantsJitterX=0,constantsJitterY=0;
    bool frameNr=false,lastNr=false,frameColor=false,previousColor=false;
    Surface badge;ComPtr<ID3D11BlendState> badgeBlend;
    uint64_t toastUntil=0;bool badgeDirty=true,showStatus=true;
    std::atomic<UINT> pendingKeys{0};bool windowKeyEvents=false;bool previousKeys[4]{};
    bool neuralEnabled=false;
    UINT neuralScale=100;
    Dlss dlss;
    NeuralRendering neural;
    ColorGrade colorGrade,previewGrade;
    bool previewActive=false,previewOriginal=false,runtimePresent=false;
    struct FileStamp {
        DWORD low=0,high=0,sizeLow=0,sizeHigh=0;
        bool present=false;
        bool operator==(const FileStamp& o) const {
            return present==o.present && low==o.low && high==o.high && sizeLow==o.sizeLow && sizeHigh==o.sizeHigh;
        }
    } settingsStamp,colorStamp,runtimeStamp;
    uint64_t nextMetadataCheck=0;
    bool forceSettingsRead=false;
    bool colorScene=false, colorDirty=true;
    uint64_t colorFrames=0;
    static constexpr const char* motionCode=R"(
Buffer<float4> Previous : register(t0);
cbuffer Frame : register(b0) {float2 Extent;float2 Jitter;float2 Origin;float2 PixelScale;};
struct V {float4 p:SV_Position;};
struct G {float4 p:SV_Position;float4 old:TEXCOORD0;};
[maxvertexcount(3)]void CaptureGS(triangle V v[3],inout TriangleStream<V> stream){for(uint i=0;i<3;i++)stream.Append(v[i]);}
[maxvertexcount(3)]void MotionGS(triangle V v[3],uint primitive:SV_PrimitiveID,inout TriangleStream<G> stream){
 for(uint i=0;i<3;i++){G o;o.p=v[i].p;o.old=Previous[primitive*3+i];stream.Append(o);}
}
float2 MotionPS(G v):SV_Target {
 if(v.old.w<=0.000001)return 0;
 float2 oldUV=v.old.xy/v.old.w*float2(0.5,-0.5)+0.5;
 float2 currentUV=(v.p.xy-Origin)/Extent;
 // History stores the game's unjittered clip positions. Remove this frame's
 // rasterization offset so that the motion vectors contain object motion only.
 float2 delta=(oldUV-currentUV)*Extent+Jitter;
 return all(abs(delta)<Extent*0.5)?delta*PixelScale:0;
}
)";
    static constexpr const char* fullscreenCode=R"(
Texture2D<float4> Source:register(t0);Texture2D<float4> Neural:register(t1);
Texture2D<float2> Motion:register(t3);
Texture2D<float4> PreviousSource:register(t4);
Texture2D<float> GuideDepth:register(t5);
Texture2D<float4> PreviousDisplay:register(t6);
Texture2DMS<float> DepthMS:register(t7);
Texture2DMS<float2> MotionMS:register(t8);
SamplerState LinearClamp:register(s0);
cbuffer Align:register(b2){float4 ScenePixels;float4 TargetUV;};
cbuffer GuideScale:register(b0){float2 MotionScale;};
struct V{float4 p:SV_Position;float2 uv:TEXCOORD0;};
V FullVS(uint id:SV_VertexID){V v;v.p=float4(id==2?3:-1,id==1?3:-1,0,1);v.uv=v.p.xy*float2(.5,-.5)+.5;return v;}
float4 CopyPS(V v):SV_Target{return Source.Load(int3(v.p.xy,0));}
float4 ComposePS(V v):SV_Target {return Neural.Load(int3(v.p.xy,0));}
float4 ComposeScaledPS(V v):SV_Target {return Neural.SampleLevel(LinearClamp,v.uv,0);}
struct Guides{float4 color:SV_Target0;float depth:SV_Target1;float2 motion:SV_Target2;};
// All three inputs refer to the same visible region. Motion is already
// expressed in output pixels. Never filter depth across a silhouette.
Guides AlignScene(V v, bool ms) {
 int2 p=int2(ScenePixels.xy+min(floor(v.uv*ScenePixels.zw),ScenePixels.zw-1));
 Guides g;
 g.color=Source.SampleLevel(LinearClamp,TargetUV.xy+v.uv*TargetUV.zw,0);
 if(ms) {
   g.depth=DepthMS.Load(p,0); g.motion=MotionMS.Load(p,0);
 } else {
   g.depth=GuideDepth.Load(int3(p,0)); g.motion=Motion.Load(int3(p,0));
 }
 return g;
}
Guides AlignPS(V v){return AlignScene(v,false);}
Guides AlignMsPS(V v){return AlignScene(v,true);}
Guides GuidePS(V v) {
 uint w,h;GuideDepth.GetDimensions(w,h);
 int3 p=int3(min(uint2(v.uv*float2(w,h)),uint2(w-1,h-1)),0);
 Guides guides;
 guides.color=Source.SampleLevel(LinearClamp,v.uv,0);
 // Read depth and motion from the same native pixel to preserve edge ownership.
 guides.depth=GuideDepth.Load(p);
 guides.motion=Motion.Load(p)*MotionScale;
 return guides;
}
float4 DebugPS(V v):SV_Target {float2 mv=Motion.SampleLevel(LinearClamp,v.uv,0);return float4(0.5+mv/64,0.5,1);}
float4 BadgePS(V v):SV_Target {float coverage=Source.Load(int3(int2(v.p.xy)-int2(20,20),0)).r;return float4(lerp(float3(.035,.045,.06),float3(.88,.95,1),coverage),lerp(.85,1,coverage));}
// Compare against both kinds of frozen scene. Changed menu pixels stay native.
bool MatchesFrozenScene(int2 p) {
 float rawDiff=0,displayDiff=0;
 const int2 offsets[5]={int2(0,0),int2(3,0),int2(-3,0),int2(0,3),int2(0,-3)};
 for(uint i=0;i<5;i++){
     int3 q=int3(p+offsets[i],0);float3 current=Source.Load(q).rgb;
     float3 r=abs(current-PreviousSource.Load(q).rgb),d=abs(current-PreviousDisplay.Load(q).rgb);
     rawDiff=max(rawDiff,max(r.x,max(r.y,r.z)));displayDiff=max(displayDiff,max(d.x,max(d.y,d.z)));
 }
 return min(rawDiff,displayDiff)<=1.5/255.0;
}
float4 HeldPS(V v):SV_Target {
 int2 p=int2(v.p.xy);
 return MatchesFrozenScene(p)?Neural.SampleLevel(LinearClamp,v.uv,0):Source.Load(int3(p,0));
}
)";
    void BindFullscreen(ID3D11RenderTargetView* target,ID3D11PixelShader* ps,UINT w,UINT h) {
        context->OMSetRenderTargets(1,&target,nullptr);context->OMSetDepthStencilState(noDepth.Get(),0);float blend[4]{};
        context->OMSetBlendState(noBlend.Get(),blend,0xffffffff);context->RSSetState(fullscreenRaster.Get());
        D3D11_VIEWPORT vp{0,0,float(w),float(h),0,1};context->RSSetViewports(1,&vp);
        context->IASetInputLayout(nullptr);context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(fullscreenVS.Get(),nullptr,0);context->GSSetShader(nullptr,nullptr,0);context->HSSetShader(nullptr,nullptr,0);context->DSSetShader(nullptr,nullptr,0);context->PSSetShader(ps,nullptr,0);
    }
    void SetRect(const SceneRect& r) {
        D3D11_VIEWPORT vp{float(r.x),float(r.y),float(r.w),float(r.h),0,1};
        context->RSSetViewports(1,&vp);
    }
    bool EnsureSurfaces(const SceneLayout& next) {
        if(layout==next && motion.texture)return true;
        ReleaseScene();
        layout=next;width=next.display.w;height=next.display.h;
        const UINT rt=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
        if(!motion.Create(device.Get(),width,height,DXGI_FORMAT_R16G16_FLOAT,rt)||
           !input.Create(device.Get(),width,height,DXGI_FORMAT_R8G8B8A8_UNORM,rt)||
           !output.Create(device.Get(),width,height,DXGI_FORMAT_R8G8B8A8_UNORM,D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS))return false;
        if(next.remap()&&(!sceneMotion.Create(device.Get(),next.texW,next.texH,DXGI_FORMAT_R16G16_FLOAT,rt,next.samples,next.quality)||
                          !alignedDepth.Create(device.Get(),width,height,DXGI_FORMAT_R32_FLOAT,rt)))return false;
        Log("render surfaces extent=%ux%u history_limit_mb=%zu depth=%ux%u viewport=%ux%u origin=%u,%u samples=%u",width,height,historyLimit/1024/1024,next.texW,next.texH,next.source.w,next.source.h,next.source.x,next.source.y,next.samples);
        return true;
    }
    bool ColorReady() const {
        return !previewOriginal && (previewActive?previewGrade:colorGrade).active && gradeConstants && !debug && !traceOnly && !captureOnly;
    }
    static bool ColorFormat(DXGI_FORMAT format) {
        return format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM;
    }
    void BindGrade() {
        if(colorDirty){
            context->UpdateSubresource(gradeConstants.Get(),0,nullptr,&(previewActive?previewGrade:colorGrade).values,0,0);
            colorDirty=false;
        }
        auto buffer=gradeConstants.Get();
        context->PSSetConstantBuffers(1,1,&buffer);
    }
    void RecordColorFrame() {
        ++colorFrames;
        if(previewActive)return;
        frameColor=true;
        if(!previousColor||colorFrames%7200==0)Log("DIVA color grading applied before game UI");
    }
    static void CopyColor(ID3D11DeviceContext* c,ID3D11Texture2D* dst,ID3D11Texture2D* src,const D3D11_TEXTURE2D_DESC& desc) {
        if(desc.SampleDesc.Count>1)c->ResolveSubresource(dst,0,src,0,desc.Format);
        else c->CopySubresourceRegion(dst,0,0,0,0,src,0,nullptr);
    }
    bool MatchCopySurface(Surface& surface,const D3D11_TEXTURE2D_DESC& desc) {
        D3D11_TEXTURE2D_DESC existing{};
        if(surface.texture)surface.texture->GetDesc(&existing);
        if(surface.srv && existing.Width==desc.Width && existing.Height==desc.Height && existing.Format==desc.Format)return true;
        surface={};
        return surface.Create(device.Get(),desc.Width,desc.Height,desc.Format,D3D11_BIND_SHADER_RESOURCE);
    }
    void CacheScene(ID3D11Texture2D* rendered,const D3D11_TEXTURE2D_DESC& desc,
                    ID3D11ShaderResourceView* raw,ID3D11ShaderResourceView* base,bool beforeUi,bool nr,const SceneRect& r) {
        cachedDisplayValid=MatchCopySurface(cachedDisplay,desc);
        if(!cachedDisplayValid)return;
        CopyColor(context.Get(),cachedDisplay.texture.Get(),rendered,desc);
        heldRect=r;
        heldRaw=raw;heldBase=base;cachedBeforeUi=beforeUi;heldWasNr=nr;
    }
    bool GradeUnfilteredScene(ID3D11Texture2D* color, ID3D11RenderTargetView* target,
                              const D3D11_TEXTURE2D_DESC& desc, DrawCall call,const SceneRect& r) {
        if(!MatchCopySurface(colorCopy,desc))return false;
        PipelineState original(context.Get());
        CopyColor(context.Get(),colorCopy.texture.Get(),color,desc);
        auto source=colorCopy.srv.Get();
        context->PSSetShaderResources(0,1,&source);
        const bool grade=ColorReady();
        if(grade)BindGrade();
        BindFullscreen(target,grade?gradeOnlyPS.Get():copyPS.Get(),desc.Width,desc.Height);
        SetRect(r);
        call(context.Get(),false,3,0,0);
        CacheScene(color,desc,source,source,true,false,r);
        if(grade)RecordColorFrame();
        return true;
    }
    void InitializeGrade(ID3D11Device* d) {
        std::string source=fullscreenCode;
        source+=colorGradeCode;
        constexpr const char* entries[]={"GradeOnlyPS","GradeComposePS","GradeComposeScaledPS","GradeHeldPS"};
        ComPtr<ID3D11PixelShader>* shaders[]={&gradeOnlyPS,&gradeComposePS,&gradeScaledPS,&gradeHeldPS};
        for(size_t i=0;i<std::size(entries);++i){
            auto shader=Compile(source.c_str(),entries[i],"ps_5_0");
            if(!shader||FAILED(d->CreatePixelShader(shader->GetBufferPointer(),shader->GetBufferSize(),nullptr,shaders[i]->ReleaseAndGetAddressOf())))return;
        }
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth=sizeof(ColorGrade::Parameters); desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        if(FAILED(d->CreateBuffer(&desc,nullptr,&gradeConstants)))Log("Color grading constant buffer creation failed");
    }
    bool CopyDepth() {
        if(!sceneDepth)return false;
        D3D11_TEXTURE2D_DESC desc{};sceneDepth->GetDesc(&desc);
        if(desc.Width!=layout.texW||desc.Height!=layout.texH||desc.SampleDesc.Count!=layout.samples)return false;
        DXGI_FORMAT viewFormat;
        switch(desc.Format){
        case DXGI_FORMAT_R32_TYPELESS:case DXGI_FORMAT_D32_FLOAT:desc.Format=DXGI_FORMAT_R32_TYPELESS;viewFormat=DXGI_FORMAT_R32_FLOAT;break;
        case DXGI_FORMAT_R32G8X24_TYPELESS:case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:desc.Format=DXGI_FORMAT_R32G8X24_TYPELESS;viewFormat=DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;break;
        case DXGI_FORMAT_R24G8_TYPELESS:case DXGI_FORMAT_D24_UNORM_S8_UINT:desc.Format=DXGI_FORMAT_R24G8_TYPELESS;viewFormat=DXGI_FORMAT_R24_UNORM_X8_TYPELESS;break;
        case DXGI_FORMAT_R16_TYPELESS:case DXGI_FORMAT_D16_UNORM:desc.Format=DXGI_FORMAT_R16_TYPELESS;viewFormat=DXGI_FORMAT_R16_UNORM;break;
        default:return false;
        }
        if(depthCopy){
            D3D11_TEXTURE2D_DESC old{};depthCopy->GetDesc(&old);
            if(old.Format!=desc.Format||old.MipLevels!=desc.MipLevels){depthCopy.Reset();depthSRV.Reset();reset=true;}
        }
        if(!depthCopy){desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;desc.Usage=D3D11_USAGE_DEFAULT;desc.CPUAccessFlags=0;desc.MiscFlags=0;
            HRESULT hr=device->CreateTexture2D(&desc,nullptr,&depthCopy);if(FAILED(hr))return false;
            D3D11_SHADER_RESOURCE_VIEW_DESC sd{};sd.Format=viewFormat;sd.ViewDimension=layout.samples>1?D3D11_SRV_DIMENSION_TEXTURE2DMS:D3D11_SRV_DIMENSION_TEXTURE2D;if(layout.samples==1)sd.Texture2D.MipLevels=desc.MipLevels;
            hr=device->CreateShaderResourceView(depthCopy.Get(),&sd,&depthSRV);if(FAILED(hr)){depthCopy.Reset();return false;}
        }
        context->CopyResource(depthCopy.Get(),sceneDepth.Get());return true;
    }
    // Work at the visible output resolution even if SSAA renders a 5K scene.
    // Only the motion replay needs to bind the original full-size depth buffer.
    void PrepareInputs(const SceneRect& r,const D3D11_TEXTURE2D_DESC& bd,DrawCall call){
        auto c=context.Get();
        auto raw=backCopy.srv.Get();
        c->PSSetShaderResources(0,1,&raw);
        if(!layout.remap()){
            BindFullscreen(input.rtv.Get(),copyPS.Get(),width,height);
        }else{
            BindFullscreen(input.rtv.Get(),layout.samples>1?alignMsPS.Get():alignPS.Get(),width,height);
            ID3D11RenderTargetView* outputs[]={input.rtv.Get(),alignedDepth.rtv.Get(),motion.rtv.Get()};
            c->OMSetRenderTargets(3,outputs,nullptr);
            auto d=depthSRV.Get();auto m=sceneMotion.srv.Get();
            c->PSSetShaderResources(layout.samples>1?7:5,1,&d);
            c->PSSetShaderResources(layout.samples>1?8:3,1,&m);
            const auto& src=layout.source;
            const float params[]={float(src.x),float(src.y),float(src.w),float(src.h),
                float(r.x)/bd.Width,float(r.y)/bd.Height,float(r.w)/bd.Width,float(r.h)/bd.Height};
            c->UpdateSubresource(alignConstants.Get(),0,nullptr,params,0,0);
            auto cb=alignConstants.Get();c->PSSetConstantBuffers(2,1,&cb);
            auto sampler=linearClamp.Get();c->PSSetSamplers(0,1,&sampler);
        }
        call(c,false,3,0,0);
        ID3D11ShaderResourceView* empty[9]{};c->PSSetShaderResources(0,9,empty);
        c->OMSetRenderTargets(0,nullptr,nullptr);
    }
    ID3D11ShaderResourceView* DepthView() const {return layout.remap()?alignedDepth.srv.Get():depthSRV.Get();}
    static float Halton(UINT index,UINT base){float value=0,fraction=1;while(index){fraction/=float(base);value+=fraction*float(index%base);index/=base;}return value;}
    void UpdateFrameConstants(){
        if(constantsFrame==frame&&constantsJitterX==jitterX&&constantsJitterY==jitterY)return;
        constantsFrame=frame;
        constantsJitterX=jitterX;
        constantsJitterY=jitterY;
        const auto& r=layout.source;
        const float values[]={float(r.w),float(r.h),jitterX*r.w/width,jitterY*r.h/height,
                              float(r.x),float(r.y),float(width)/r.w,float(height)/r.h};
        context->UpdateSubresource(constants.Get(),0,nullptr,values,0,0);
    }
    static FileStamp Stamp(const std::wstring& path) {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if(!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&data))return {};
        return {data.ftLastWriteTime.dwLowDateTime,data.ftLastWriteTime.dwHighDateTime,
                data.nFileSizeLow,data.nFileSizeHigh,true};
    }
    void CheckSettings() {
        const auto now=GetTickCount64();
        if(!forceSettingsRead && now<nextMetadataCheck)return;
        nextMetadataCheck=now+500;
        const auto dir=ModDirectory();
        auto settings=Stamp(dir+L"\\settings.ini"),colors=Stamp(dir+L"\\color.ini");
        auto runtime=Stamp(dir+L"\\nr-runtime\\nvngx_dlssnr.dll");
        if(forceSettingsRead || !(settings==settingsStamp) || !(colors==colorStamp) || !(runtime==runtimeStamp))ReadSettings();
        settingsStamp=settings;colorStamp=colors;runtimeStamp=runtime;forceSettingsRead=false;
    }
    void ReadSettings(){
        const auto ini=ModDirectory()+L"\\settings.ini";
        ReadPanelHotkeys(ini);
        const bool gradeChanged=colorGrade.Read();
        if(gradeChanged || configuredFlags<0){
            colorDirty=true;
            previousColor=false;
            Log("Color grading effective=%d",colorGrade.active);
        }
        showStatus=GetPrivateProfileIntW(L"DLSS",L"ShowStatus",1,ini.c_str())!=0;
        const auto runtime=ModDirectory()+L"\\nr-runtime\\nvngx_dlssnr.dll";
        const auto hasRuntime=GetFileAttributesW(runtime.c_str())!=INVALID_FILE_ATTRIBUTES;
        runtimePresent=hasRuntime;
        const bool nr=GetPrivateProfileIntW(L"DLSS",L"NeuralRendering",hasRuntime?1:0,ini.c_str())!=0;
        if(nr!=neuralEnabled){reportedNr=false;neuralEnabled=nr;neural.ResetHistory();cachedDisplayValid=false;ShowToast();Log("NR requested=%d",neuralEnabled);}
        const UINT scale=GetPrivateProfileIntW(L"DLSS",L"NeuralResolutionScale",100,ini.c_str())==85?85u:100u;
        if(scale!=neuralScale){
            neuralScale=scale;neural.ResetHistory();cachedDisplayValid=false;
            Log("NR resolution requested=%u%%",neuralScale);
        }
        neural.SetProfiling(GetPrivateProfileIntW(L"DLSS",L"NeuralProfile",0,ini.c_str())!=0);
        auto percent = [&](const wchar_t* key, int fallback, int minimum) {
            int value = static_cast<int>(GetPrivateProfileIntW(L"DLSS", key, fallback, ini.c_str()));
            return std::clamp(value, minimum, 100);
        };
        const UINT style = static_cast<UINT>(std::clamp(static_cast<int>(
            GetPrivateProfileIntW(L"DLSS", L"NeuralStyle", 2, ini.c_str())), 0, 2));
        if(neural.SetTuning({percent(L"NeuralIntensity", 100, 0), percent(L"NeuralLocalTone", 100, 0),
                            percent(L"NeuralLocalStructure", 100, 0), percent(L"NeuralSkinStructure", -100, -100), style}))
            cachedDisplayValid=false;
        int flags=(GetPrivateProfileIntW(L"DLSS",L"Enable",1,ini.c_str())?1:0)|(GetPrivateProfileIntW(L"DLSS",L"DebugMotion",0,ini.c_str())?2:0)|(GetPrivateProfileIntW(L"DLSS",L"TraceOnly",0,ini.c_str())?4:0)|(GetPrivateProfileIntW(L"DLSS",L"CaptureOnly",0,ini.c_str())?8:0);
        if(flags==configuredFlags)return;
        configuredFlags=flags;enabled=(flags&1)!=0;debug=(flags&2)!=0;traceOnly=(flags&4)!=0;captureOnly=(flags&8)!=0;
        Resize();ShowToast();Log("settings enable=%d debug=%d trace=%d capture=%d",enabled,debug,traceOnly,captureOnly);
    }
    void ShowToast(){toastUntil=GetTickCount64()+3500;badgeDirty=true;}
    void PersistSetting(const wchar_t* key,bool value){const auto ini=ModDirectory()+L"\\settings.ini";WritePrivateProfileStringW(L"DLSS",key,value?L"1":L"0",ini.c_str());}
    void RenderBadge(IDXGISwapChain* swap,DrawCall call){
        if(!showStatus||GetTickCount64()>toastUntil)return;
        PipelineState original(context.Get());
        if(badgeDirty){
            const wchar_t* message=debug?L"运动矢量预览   F5 返回":
                (!enabled||traceOnly||captureOnly)?L"DLAA 已关闭   F4 切换":
                !neuralEnabled?L"DLAA 已开启   F4 切换":
                neural.Unavailable()?L"神经渲染不可用 · DLAA 已开启":
                neural.Frames()?L"神经渲染已开启   F7 切换":L"DLAA 已开启 · 神经渲染准备中";
            HDC dc=CreateCompatibleDC(nullptr);if(!dc)return;
            HFONT font=CreateFontW(-18,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
            auto oldFont=SelectObject(dc,font);SIZE size{};GetTextExtentPoint32W(dc,message,int(wcslen(message)),&size);
            UINT w=UINT(size.cx)+28,h=40;BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=LONG(w);info.bmiHeader.biHeight=-LONG(h);info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
            void* pixels=nullptr;HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
            if(bitmap&&pixels){auto oldBitmap=SelectObject(dc,bitmap);memset(pixels,0,size_t(w)*h*4);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));TextOutW(dc,14,(int(h)-size.cy)/2,message,int(wcslen(message)));GdiFlush();
                badge={};if(badge.Create(device.Get(),w,h,DXGI_FORMAT_R8G8B8A8_UNORM,D3D11_BIND_SHADER_RESOURCE)){context->UpdateSubresource(badge.texture.Get(),0,nullptr,pixels,w*4,0);badgeDirty=false;}
                SelectObject(dc,oldBitmap);DeleteObject(bitmap);
            }
            SelectObject(dc,oldFont);DeleteObject(font);DeleteDC(dc);
        }
        if(!badge.srv)return;
        ComPtr<ID3D11Texture2D> back;swap->GetBuffer(0,IID_PPV_ARGS(&back));if(!back)return;
        ComPtr<ID3D11RenderTargetView> rt;device->CreateRenderTargetView(back.Get(),nullptr,&rt);if(!rt)return;
        D3D11_TEXTURE2D_DESC td{};badge.texture->GetDesc(&td);BindFullscreen(rt.Get(),badgePS.Get(),td.Width,td.Height);
        D3D11_VIEWPORT vp{20,20,float(td.Width),float(td.Height),0,1};context->RSSetViewports(1,&vp);float factor[4]{};context->OMSetBlendState(badgeBlend.Get(),factor,0xffffffff);
        auto text=badge.srv.Get();context->PSSetShaderResources(0,1,&text);call(context.Get(),false,3,0,0);
    }
public:
    void UseWindowKeyEvents(bool value){windowKeyEvents=value;}
    void QueueKey(UINT key){if(key>=VK_F4&&key<=VK_F7)pendingKeys.fetch_or(1u<<(key-VK_F4));}
    struct ViewportRestore {
        ID3D11DeviceContext* c=nullptr;D3D11_VIEWPORT viewport{};
        ~ViewportRestore(){if(c)c->RSSetViewports(1,&viewport);}
    };
    void BeforeDraw(ID3D11DeviceContext* c,ViewportRestore& restore){
        if(c!=context.Get())return;
        drawReady=false;
        if(!initialized||failed||traceOnly||overlayDepth||resolvedBeforeUI)return;
        if(!enabled&&!debug&&!captureOnly&&!ColorReady()&&!previewActive&&!cachedDisplayValid)return;
        UINT n=1;D3D11_VIEWPORT vp{};c->RSGetViewports(&n,&vp);
        if(n!=1||!SceneLayout::candidate(vp,screenWidth,screenHeight))return;
        ComPtr<ID3D11DepthStencilView> depth;
        ComPtr<ID3D11RenderTargetView> color;
        c->OMGetRenderTargets(1,&color,&depth);
        if(!depth||!color)return;
        ComPtr<ID3D11DepthStencilState> state;c->OMGetDepthStencilState(&state,nullptr);
        if(state){D3D11_DEPTH_STENCIL_DESC sd{};state->GetDesc(&sd);if(!sd.DepthEnable)return;}
        ComPtr<ID3D11Resource> resource;depth->GetResource(&resource);
        ComPtr<ID3D11Texture2D> texture;resource.As(&texture);if(!texture)return;
        D3D11_TEXTURE2D_DESC td{};texture->GetDesc(&td);
        SceneLayout candidate;
        if(!candidate.init(vp,screenWidth,screenHeight,td)||td.ArraySize!=1){Skip(LayoutMismatch);return;}
        D3D11_DEPTH_STENCIL_VIEW_DESC dv{};depth->GetDesc(&dv);
        if((dv.ViewDimension!=D3D11_DSV_DIMENSION_TEXTURE2DMS &&
            (dv.ViewDimension!=D3D11_DSV_DIMENSION_TEXTURE2D||dv.Texture2D.MipSlice!=0))||
           (td.Format!=DXGI_FORMAT_R32_TYPELESS&&td.Format!=DXGI_FORMAT_D32_FLOAT&&
            td.Format!=DXGI_FORMAT_R32G8X24_TYPELESS&&td.Format!=DXGI_FORMAT_D32_FLOAT_S8X24_UINT&&
            td.Format!=DXGI_FORMAT_R24G8_TYPELESS&&td.Format!=DXGI_FORMAT_D24_UNORM_S8_UINT&&
            td.Format!=DXGI_FORMAT_R16_TYPELESS&&td.Format!=DXGI_FORMAT_D16_UNORM)){Skip(DepthFormat);return;}
        D3D11_RENDER_TARGET_VIEW_DESC cv{};color->GetDesc(&cv);
        if(cv.ViewDimension!=D3D11_RTV_DIMENSION_TEXTURE2DMS &&
           (cv.ViewDimension!=D3D11_RTV_DIMENSION_TEXTURE2D||cv.Texture2D.MipSlice!=0))return;
        if(td.SampleDesc.Count>1){
            if(td.SampleDesc.Count>=std::size(sampleLevels)){Skip(SampleMode);return;}
            auto& levels=sampleLevels[td.SampleDesc.Count];
            if(!levels)device->CheckMultisampleQualityLevels(DXGI_FORMAT_R16G16_FLOAT,td.SampleDesc.Count,&levels);
            if(!levels || (td.SampleDesc.Quality>=levels && td.SampleDesc.Quality<D3D11_CENTER_MULTISAMPLE_PATTERN)){
                Skip(SampleMode);return;
            }
        }
        D3D11_PRIMITIVE_TOPOLOGY kind{};c->IAGetPrimitiveTopology(&kind);
        if(kind!=D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST&&kind!=D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP)return;
        if(!votes.accept(candidate))return;
        drawLayout=candidate;
        drawReady=true;
        colorScene=true;
        // Keep capture alive while probing for a usable target, but leave the game's
        // viewport untouched until a real DLAA frame can be published again.
        if(!enabled||captureOnly||jitterSuspended)return;
        UINT phase=UINT(frame%8)+1;jitterX=Halton(phase,2)-.5f;jitterY=Halton(phase,3)-.5f;
        restore.c=c;restore.viewport=vp;
        vp.TopLeftX+=jitterX*vp.Width/candidate.display.w;
        vp.TopLeftY+=jitterY*vp.Height/candidate.display.h;
        c->RSSetViewports(1,&vp);++jitteredDraws;
    }
    bool enabled=true,debug=false;
    void SetScreenExtent(UINT w,UINT h){screenWidth=w;screenHeight=h;}
    void Initialize(ID3D11Device* d,ID3D11DeviceContext* c) {
        if(initialized)return;device=d;context=c;
        const auto ini=ModDirectory()+L"\\settings.ini";
        forceSettingsRead=true;CheckSettings();
        historyLimit=size_t(std::clamp(GetPrivateProfileIntW(L"DLSS",L"HistoryMB",128,ini.c_str()),32u,512u))*1024*1024;
        auto gs=Compile(motionCode,"MotionGS","gs_5_0"),ps=Compile(motionCode,"MotionPS","ps_5_0"),capture=Compile(motionCode,"CaptureGS","gs_5_0");
        auto vs=Compile(fullscreenCode,"FullVS","vs_5_0"),cp=Compile(fullscreenCode,"CopyPS","ps_5_0"),np=Compile(fullscreenCode,"ComposePS","ps_5_0"),dp=Compile(fullscreenCode,"DebugPS","ps_5_0"),hp=Compile(fullscreenCode,"HeldPS","ps_5_0"),bp=Compile(fullscreenCode,"BadgePS","ps_5_0");
        auto guide=Compile(fullscreenCode,"GuidePS","ps_5_0"),scaled=Compile(fullscreenCode,"ComposeScaledPS","ps_5_0");
        auto align=Compile(fullscreenCode,"AlignPS","ps_5_0"),alignMs=Compile(fullscreenCode,"AlignMsPS","ps_5_0");
        if(!gs||!ps||!vs||!cp||!np||!dp||!capture||!hp||!bp||!guide||!scaled||!align||!alignMs){failed=true;return;}
        HRESULT hr=d->CreateGeometryShader(gs->GetBufferPointer(),gs->GetBufferSize(),nullptr,&motionGS);
        D3D11_SO_DECLARATION_ENTRY streamEntry{0,"SV_Position",0,0,4,0};UINT streamStride=16;
        if(SUCCEEDED(hr))hr=d->CreateGeometryShaderWithStreamOutput(capture->GetBufferPointer(),capture->GetBufferSize(),&streamEntry,1,&streamStride,1,D3D11_SO_NO_RASTERIZED_STREAM,nullptr,&captureStream);
        if(SUCCEEDED(hr))hr=d->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&motionPS);
        if(SUCCEEDED(hr))hr=d->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&fullscreenVS);
        if(SUCCEEDED(hr))hr=d->CreatePixelShader(cp->GetBufferPointer(),cp->GetBufferSize(),nullptr,&copyPS);
        if(SUCCEEDED(hr))hr=d->CreatePixelShader(np->GetBufferPointer(),np->GetBufferSize(),nullptr,&composePS);
        if(SUCCEEDED(hr))hr=d->CreatePixelShader(dp->GetBufferPointer(),dp->GetBufferSize(),nullptr,&debugPS);
        if(SUCCEEDED(hr))hr=d->CreatePixelShader(hp->GetBufferPointer(),hp->GetBufferSize(),nullptr,&heldPS);
        if(SUCCEEDED(hr))hr=d->CreatePixelShader(bp->GetBufferPointer(),bp->GetBufferSize(),nullptr,&badgePS);
        if(SUCCEEDED(hr))hr=d->CreatePixelShader(guide->GetBufferPointer(),guide->GetBufferSize(),nullptr,&guidePS);
        if(SUCCEEDED(hr))hr=d->CreatePixelShader(scaled->GetBufferPointer(),scaled->GetBufferSize(),nullptr,&composeScaledPS);
        if(SUCCEEDED(hr))hr=d->CreatePixelShader(align->GetBufferPointer(),align->GetBufferSize(),nullptr,&alignPS);
        if(SUCCEEDED(hr))hr=d->CreatePixelShader(alignMs->GetBufferPointer(),alignMs->GetBufferSize(),nullptr,&alignMsPS);
        D3D11_DEPTH_STENCIL_DESC ds{};ds.DepthEnable=TRUE;ds.DepthFunc=D3D11_COMPARISON_EQUAL;ds.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
        if(SUCCEEDED(hr))hr=d->CreateDepthStencilState(&ds,&equalDepth);ds.DepthEnable=FALSE;if(SUCCEEDED(hr))hr=d->CreateDepthStencilState(&ds,&noDepth);
        D3D11_BLEND_DESC bd{};bd.RenderTarget[0].RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
        if(SUCCEEDED(hr))hr=d->CreateBlendState(&bd,&noBlend);
        bd.RenderTarget[0].BlendEnable=TRUE;bd.RenderTarget[0].BlendOp=bd.RenderTarget[0].BlendOpAlpha=D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlend=D3D11_BLEND_SRC_ALPHA;bd.RenderTarget[0].DestBlend=D3D11_BLEND_INV_SRC_ALPHA;bd.RenderTarget[0].SrcBlendAlpha=D3D11_BLEND_ONE;bd.RenderTarget[0].DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA;
        if(SUCCEEDED(hr))hr=d->CreateBlendState(&bd,&badgeBlend);
        D3D11_RASTERIZER_DESC rs{};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
        if(SUCCEEDED(hr))hr=d->CreateRasterizerState(&rs,&fullscreenRaster);
        rs.ScissorEnable=TRUE;
        if(SUCCEEDED(hr))hr=d->CreateRasterizerState(&rs,&clippedRaster);
        D3D11_BUFFER_DESC cb{};cb.ByteWidth=32;cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        if(SUCCEEDED(hr))hr=d->CreateBuffer(&cb,nullptr,&constants);
        if(SUCCEEDED(hr))hr=d->CreateBuffer(&cb,nullptr,&alignConstants);
        cb.ByteWidth=16;
        if(SUCCEEDED(hr))hr=d->CreateBuffer(&cb,nullptr,&guideConstants);
        D3D11_SAMPLER_DESC sampler{};
        sampler.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.ComparisonFunc=D3D11_COMPARISON_NEVER;
        sampler.MaxLOD=D3D11_FLOAT32_MAX;
        if(SUCCEEDED(hr))hr=d->CreateSamplerState(&sampler,&linearClamp);
        if(FAILED(hr)){Log("renderer init failed=%08X",hr);failed=true;return;}
        InitializeGrade(d);
        initialized=true;Log("renderer initialized native geometry capture; configured panel hotkeys loaded");
    }
    void NotifyConfig(){forceSettingsRead=true;}
    void SetColorPreview(const int* values,unsigned int count,bool original) {
        if(values && count!=ColorGrade::Count)return;
        if(values)previewGrade.Set(values);
        previewActive=values!=nullptr;previewOriginal=original;colorDirty=true;
    }
    unsigned int PanelStatus() const {
        if(failed)return 10;
        if(!initialized)return 0;
        if(debug||traceOnly||captureOnly)return 9;
        if(!neuralEnabled)return 1;
        if(!enabled)return configuredFlags&1?10:2;
        if(!runtimePresent)return 3;
        if(neural.Unavailable())return neural.StatusCode();
        return lastNr?8:(blocked?blocked:7);
    }
    void BeginOverlay(){++overlayDepth;}
    void EndOverlay(){if(overlayDepth)--overlayDepth;}
    bool InOverlay() const {return overlayDepth!=0;}
    // The game binds its final scene target inside pass_sprite. Resolve at the
    // first real UI draw, after those bindings are applied, before any glyphs.
    void ResolveBeforeUI(ID3D11DeviceContext* c,DrawCall call){
        if(!overlayDepth||resolvedBeforeUI||c!=context.Get()||!initialized||failed||captureOnly||traceOnly||(!enabled&&!debug&&!ColorReady()&&!previewActive&&!cachedDisplayValid))return;
        ComPtr<ID3D11RenderTargetView> target;c->OMGetRenderTargets(1,&target,nullptr);if(!target)return;
        ComPtr<ID3D11Resource> resource;target->GetResource(&resource);ComPtr<ID3D11Texture2D> color;resource.As(&color);if(!color)return;
        D3D11_TEXTURE2D_DESC desc{};color->GetDesc(&desc);
        SceneRect r;
        const auto& scene=nativeDraws?layout:drawLayout;
        D3D11_RENDER_TARGET_VIEW_DESC tv{};target->GetDesc(&tv);
        desc.Format=tv.Format; // Use the typed view even on a typeless SDR texture.
        if(!OutputRect(desc,r)){
            if(nativeDraws && !rejectedWidth){
                Log("pre-UI target rejected extent=%ux%u samples=%u format=%u scene=%ux%u",desc.Width,desc.Height,desc.SampleDesc.Count,desc.Format,scene.texW,scene.texH);
                rejectedWidth=desc.Width;rejectedHeight=desc.Height;
            }
            return;
        }
        if(tv.ViewDimension!=D3D11_RTV_DIMENSION_TEXTURE2DMS &&
           (tv.ViewDimension!=D3D11_RTV_DIMENSION_TEXTURE2D||tv.Texture2D.MipSlice)){Skip(UiTarget);return;}
        ProcessOutput(color.Get(),call,framePublished,frameHeld,desc,r,target.Get());
        resolvedBeforeUI=framePublished||frameHeld;
        if(!resolvedBeforeUI&&colorScene&&(ColorReady()||previewActive)&&ColorFormat(desc.Format))
            resolvedBeforeUI=GradeUnfilteredScene(color.Get(),target.Get(),desc,call,r);
        if(frame<12||frame%120==0)Log("pre-UI resolve frame=%llu target=%p format=%u published=%d held=%d",frame,color.Get(),desc.Format,framePublished,frameHeld);
    }
    void AfterDraw(ID3D11DeviceContext* c,bool indexed,UINT count,UINT start,INT base,DrawCall call) {
        if(c!=context.Get()||!initialized||failed||(!enabled&&!debug&&!traceOnly&&!captureOnly&&!ColorReady()&&!previewActive&&!cachedDisplayValid)||count<3||count>300000)return;
        ++totalDraws;
        if(overlayDepth){++uiDraws;return;}
        if(resolvedBeforeUI)return;
        if(!enabled&&!debug&&!traceOnly&&!captureOnly)return;
        D3D11_PRIMITIVE_TOPOLOGY topology;c->IAGetPrimitiveTopology(&topology);if(topology!=D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST&&topology!=D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP)return;
        UINT vpCount=1;D3D11_VIEWPORT vp{};c->RSGetViewports(&vpCount,&vp);
        if(viewportDiagnostics++<16)Log("draw viewport=%gx%g origin=%g,%g screen=%ux%u topology=%u count=%u",vp.Width,vp.Height,vp.TopLeftX,vp.TopLeftY,screenWidth,screenHeight,topology,count);
        if(traceOnly||!drawReady||vpCount!=1)return;
        ComPtr<ID3D11VertexShader> vs;c->VSGetShader(&vs,nullptr,nullptr);
        if(!vs||!captureStream)return;
        ID3D11RenderTargetView* rt[8]{};ComPtr<ID3D11DepthStencilView> depth;c->OMGetRenderTargets(8,rt,&depth);
        auto releaseRT=[&](){for(auto t:rt)if(t)t->Release();};
        if(!rt[0]||!depth){releaseRT();return;}
        ComPtr<ID3D11Resource> color;rt[0]->GetResource(&color);ComPtr<ID3D11Texture2D> colorTexture;color.As(&colorTexture);
        if(!colorTexture){releaseRT();return;}D3D11_TEXTURE2D_DESC colorDesc{};colorTexture->GetDesc(&colorDesc);
        if(colorDesc.Width!=drawLayout.texW||colorDesc.Height!=drawLayout.texH||
           colorDesc.SampleDesc.Count!=drawLayout.samples){Skip(LayoutMismatch);releaseRT();return;}
        ComPtr<ID3D11GeometryShader> originalGS;c->GSGetShader(&originalGS,nullptr,nullptr);
        ComPtr<ID3D11HullShader> hs;c->HSGetShader(&hs,nullptr,nullptr);ComPtr<ID3D11DomainShader> ds;c->DSGetShader(&ds,nullptr,nullptr);
        ID3D11Buffer* so[4]{};c->SOGetTargets(4,so);bool hasSO=false;for(auto b:so){hasSO|=b!=nullptr;if(b)b->Release();}
        ComPtr<ID3D11PixelShader> originalPS;c->PSGetShader(&originalPS,nullptr,nullptr);
        ComPtr<ID3D11DepthStencilState> originalDepth;UINT stencil=0;c->OMGetDepthStencilState(&originalDepth,&stencil);
        ComPtr<ID3D11BlendState> originalBlend;float blend[4];UINT sampleMask;c->OMGetBlendState(&originalBlend,blend,&sampleMask);
        float zeros[4]{};
        if(originalGS||hs||ds||hasSO){if(frame<3)Log("draw skipped stages gs=%p hs=%p ds=%p so=%d",originalGS.Get(),hs.Get(),ds.Get(),hasSO);releaseRT();return;}
        if(topology==D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST&&count%3){releaseRT();return;}
        UINT capturedVertices=topology==D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP?(count-2)*3:count;
        ComPtr<ID3D11Resource> dr;depth->GetResource(&dr);ComPtr<ID3D11Texture2D> dt;dr.As(&dt);
        if(!dt){releaseRT();return;}
        if(!EnsureSurfaces(drawLayout)){releaseRT();failed=true;return;}
        UpdateFrameConstants();
        auto& replayMotion=layout.remap()?sceneMotion:motion;
        if(clear){float zero[4]{};c->ClearRenderTargetView(replayMotion.rtv.Get(),zero);clear=false;}
        sceneDepth=dt;
        ComPtr<ID3D11Buffer> vb,ib;UINT stride=0,offset=0,indexOffset=0;DXGI_FORMAT indexFormat;
        c->IAGetVertexBuffers(0,1,&vb,&stride,&offset);c->IAGetIndexBuffer(&ib,&indexFormat,&indexOffset);
        ComPtr<ID3D11ShaderResourceView> texture;c->PSGetShaderResources(0,1,&texture);
        DrawKey key;key.vs=uintptr_t(vs.Get());key.vb=uintptr_t(vb.Get());key.ib=uintptr_t(ib.Get());key.texture=uintptr_t(texture.Get());key.count=count;key.start=start;key.stride=stride;key.offset=offset;key.base=base;key.indexOffset=indexOffset;key.indexFormat=indexFormat;key.topology=topology;
        key.occurrence=occurrences[key]++;
        auto found=history.find(key);
        if(found==history.end()){
            size_t bytes=size_t(capturedVertices)*16*2;
            if(historyBytes+bytes>historyLimit){releaseRT();return;}
            GeometryHistory record;record.bytes=bytes;
            D3D11_BUFFER_DESC bd{};bd.ByteWidth=capturedVertices*16;bd.BindFlags=D3D11_BIND_STREAM_OUTPUT|D3D11_BIND_SHADER_RESOURCE;
            D3D11_SHADER_RESOURCE_VIEW_DESC sv{};sv.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;sv.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;sv.Buffer.NumElements=capturedVertices;
            for(int i=0;i<2;i++){HRESULT hr=device->CreateBuffer(&bd,nullptr,&record.buffers[i]);if(SUCCEEDED(hr))hr=device->CreateShaderResourceView(record.buffers[i].Get(),&sv,&record.srvs[i]);if(FAILED(hr)){Log("history buffer failed=%08X",hr);releaseRT();return;}}
            historyBytes+=bytes;found=history.emplace(key,std::move(record)).first;
        }
        auto& record=found->second;
        ComPtr<ID3D11ShaderResourceView> oldGSSRV;ComPtr<ID3D11Buffer> oldGSCB,oldPSCB;c->GSGetShaderResources(0,1,&oldGSSRV);c->GSGetConstantBuffers(0,1,&oldGSCB);c->PSGetConstantBuffers(0,1,&oldPSCB);
        UINT soOffset=0;auto target=record.buffers[record.write].Get();c->SOSetTargets(1,&target,&soOffset);
        c->OMSetRenderTargets(0,nullptr,nullptr);c->GSSetShader(captureStream.Get(),nullptr,0);c->PSSetShader(nullptr,nullptr,0);
        call(c,indexed,count,start,base);c->SOSetTargets(0,nullptr,nullptr);
        if(record.frame!=UINT64_MAX&&record.frame+1==frame){
            auto mvTarget=replayMotion.rtv.Get();auto previous=record.srvs[1-record.write].Get();auto cb=constants.Get();
            c->OMSetRenderTargets(1,&mvTarget,depth.Get());c->OMSetDepthStencilState(equalDepth.Get(),0);c->OMSetBlendState(noBlend.Get(),zeros,0xffffffff);
            c->GSSetShader(motionGS.Get(),nullptr,0);c->GSSetShaderResources(0,1,&previous);c->GSSetConstantBuffers(0,1,&cb);c->PSSetShader(motionPS.Get(),nullptr,0);c->PSSetConstantBuffers(0,1,&cb);
            call(c,indexed,count,start,base);++historyDraws;
        }
        auto savedGS=oldGSSRV.Get();auto savedCB=oldGSCB.Get();c->GSSetShaderResources(0,1,&savedGS);c->GSSetConstantBuffers(0,1,&savedCB);
        auto savedPSCB=oldPSCB.Get();c->PSSetConstantBuffers(0,1,&savedPSCB);
        c->GSSetShader(originalGS.Get(),nullptr,0);c->PSSetShader(originalPS.Get(),nullptr,0);
        c->OMSetRenderTargets(8,rt,depth.Get());c->OMSetDepthStencilState(originalDepth.Get(),stencil);c->OMSetBlendState(originalBlend.Get(),blend,sampleMask);
        record.frame=frame;record.write=1-record.write;++nativeDraws;releaseRT();
    }
    ID3D11ShaderResourceView* ProcessNeural(ID3D11ShaderResourceView* color, DrawCall call) {
        const auto scaled = [&](UINT pixels) { return std::max(1u, (pixels * neuralScale + 50) / 100); };
        const UINT nrWidth = scaled(width), nrHeight = scaled(height);
        if (!neural.Prepare(device.Get(), nrWidth, nrHeight)) return nullptr;
        neural.BeginProfile(context.Get());
        if (neuralScale == 100) {
            context->PSSetShaderResources(0, 1, &color);
            BindFullscreen(neural.ColorTarget(), copyPS.Get(), width, height);
            call(context.Get(), false, 3, 0, 0);
            auto depth = DepthView();
            context->PSSetShaderResources(0, 1, &depth);
            BindFullscreen(neural.DepthTarget(), copyPS.Get(), width, height);
            call(context.Get(), false, 3, 0, 0);
        } else {
            BindFullscreen(neural.ColorTarget(), guidePS.Get(), nrWidth, nrHeight);
            ID3D11RenderTargetView* guides[] = {neural.ColorTarget(), neural.DepthTarget(), neural.MotionTarget()};
            context->OMSetRenderTargets(UINT(std::size(guides)), guides, nullptr);
            ID3D11ShaderResourceView* inputs[] = {color, nullptr, nullptr, motion.srv.Get(), nullptr, DepthView()};
            context->PSSetShaderResources(0, UINT(std::size(inputs)), inputs);
            const float scale[] = {float(nrWidth) / width, float(nrHeight) / height, 0, 0};
            context->UpdateSubresource(guideConstants.Get(), 0, nullptr, scale, 0, 0);
            auto cb = guideConstants.Get();
            auto sampler = linearClamp.Get();
            context->PSSetConstantBuffers(0, 1, &cb);
            context->PSSetSamplers(0, 1, &sampler);
            call(context.Get(), false, 3, 0, 0);
        }
        ID3D11ShaderResourceView* empty[6]{};
        context->PSSetShaderResources(0, UINT(std::size(empty)), empty);
        context->OMSetRenderTargets(0, nullptr, nullptr);
        return neural.Run(context.Get(), neuralScale == 100 ? motion.texture.Get() : nullptr, reset);
    }
    bool OutputRect(const D3D11_TEXTURE2D_DESC& bd,SceneRect& r){
        if(bd.ArraySize!=1 || bd.MipLevels!=1 || bd.Format==DXGI_FORMAT_UNKNOWN){Skip(UiTarget);return false;}
        if(!nativeDraws && !colorScene){
            if(!cachedDisplayValid)return false;
            D3D11_TEXTURE2D_DESC cached{};cachedDisplay.texture->GetDesc(&cached);
            r=heldRect;return bd.Width==cached.Width&&bd.Height==cached.Height;
        }
        const auto& scene=nativeDraws?layout:drawLayout;
        if(!scene.destination(bd.Width,bd.Height,screenWidth,screenHeight,r)){Skip(UiTarget);return false;}
        if(bd.SampleDesc.Count>1){
            UINT flags=0;
            if(FAILED(device->CheckFormatSupport(bd.Format,&flags))||!(flags&D3D11_FORMAT_SUPPORT_MULTISAMPLE_RESOLVE)){
                Skip(SampleMode);return false;
            }
        }
        return true;
    }
    void ProcessOutput(ID3D11Texture2D* back,DrawCall call,bool& published,bool& held,
                       const D3D11_TEXTURE2D_DESC& bd,const SceneRect& r,ID3D11RenderTargetView* uiTarget){
        const bool beforeUi=uiTarget!=nullptr;
        if(nativeDraws&&motion.texture&&(enabled||debug)&&!captureOnly){
            if(bd.Width!=lastUIWidth||bd.Height!=lastUIHeight){
                Log("scene mapping target=%ux%u samples=%u area=%ux%u origin=%u,%u working=%ux%u before_ui=%d",
                    bd.Width,bd.Height,bd.SampleDesc.Count,r.w,r.h,r.x,r.y,width,height,beforeUi);
                lastUIWidth=bd.Width;lastUIHeight=bd.Height;reset=true;
            }
            {
                PipelineState original(context.Get());
                if(MatchCopySurface(backCopy,bd)&&CopyDepth()){
                    CopyColor(context.Get(),backCopy.texture.Get(),back,bd);
                    PrepareInputs(r,bd,call);
                    ID3D11ShaderResourceView* empty[4]{};
                    auto depth=layout.remap()?alignedDepth.texture.Get():depthCopy.Get();
                    bool ok=debug||(enabled&&dlss.Ready(device.Get(),context.Get(),width,height)&&dlss.Run(context.Get(),input.texture.Get(),output.texture.Get(),depth,motion.texture.Get(),reset,jitterX,jitterY));
                    if(!ok&&enabled){enabled=false;ShowToast();Log("DLSS unavailable; viewport jitter disabled for subsequent frames");}
                    if(ok){
                        auto filtered=output.srv.Get();
                        bool usedNeural=false;
                        if(beforeUi&&neuralEnabled&&!debug){
                            const bool wasUnavailable=neural.Unavailable();
                            const auto previousNrFrames=neural.Frames();
                            if(auto nr=ProcessNeural(filtered,call)){
                                filtered=nr;
                                usedNeural=true;
                            }
                            if((!wasUnavailable&&neural.Unavailable())||(!previousNrFrames&&neural.Frames()))ShowToast();
                        }
                        ComPtr<ID3D11RenderTargetView> backRT=uiTarget;
                        if(!backRT)device->CreateRenderTargetView(back,nullptr,&backRT);
                        if(backRT){
                            ID3D11ShaderResourceView* views[]={backCopy.srv.Get(),filtered,nullptr,motion.srv.Get()};
                            context->PSSetShaderResources(0,4,views);
                            auto composite=debug?debugPS.Get():composePS.Get();
                            const bool scaledOutput=(usedNeural&&neuralScale!=100)||!r.full(width,height);
                            if(scaledOutput||debug){
                                auto sampler=linearClamp.Get();
                                context->PSSetSamplers(0,1,&sampler);
                                if(!debug)composite=composeScaledPS.Get();
                            }
                            const bool grade=beforeUi&&ColorReady()&&ColorFormat(bd.Format);
                            if(grade){
                                BindGrade();
                                composite=scaledOutput?gradeScaledPS.Get():gradeComposePS.Get();
                            }
                            BindFullscreen(backRT.Get(),composite,width,height);SetRect(r);call(context.Get(),false,3,0,0);
                            if(grade)RecordColorFrame();
                            frameNr=usedNeural;
                            CacheScene(back,bd,backCopy.srv.Get(),debug?nullptr:filtered,beforeUi,usedNeural,r);
                            published=true;
                            if(!debug){
                                reset=false;
                                jitterSuspended=false;
                                if(++dlssFrames==1)ShowToast();
                            }
                        }
                        if(usedNeural)neural.EndProfile(context.Get(),backRT!=nullptr);
                    }
                    context->PSSetShaderResources(0,4,empty);context->OMSetRenderTargets(0,nullptr,nullptr);
                }
            }
            if(!published){cachedDisplayValid=false;Skip(Processing);}
        }else if(!nativeDraws && cachedDisplayValid && !captureOnly && !colorScene){
            // Only regrade prior to UI. At Present, a changed menu retains its own pixels.
            D3D11_TEXTURE2D_DESC frozen{};cachedDisplay.texture->GetDesc(&frozen);
            if(bd.Width!=frozen.Width||bd.Height!=frozen.Height||bd.Format!=frozen.Format)return;
            PipelineState original(context.Get());
            if(!MatchCopySurface(pausedRaw,bd))return;
            ComPtr<ID3D11RenderTargetView> target=uiTarget;
            if(!target&&FAILED(device->CreateRenderTargetView(back,nullptr,&target)))return;
            CopyColor(context.Get(),pausedRaw.texture.Get(),back,bd);
            const bool canRegrade=beforeUi&&cachedBeforeUi&&heldBase&&!debug;
            auto base=canRegrade?heldBase.Get():cachedDisplay.srv.Get();
            ID3D11ShaderResourceView* views[]={pausedRaw.srv.Get(),base,nullptr,nullptr,heldRaw.Get(),nullptr,cachedDisplay.srv.Get()};
            context->PSSetShaderResources(0,UINT(std::size(views)),views);
            auto sampler=linearClamp.Get();context->PSSetSamplers(0,1,&sampler);
            const bool grade=canRegrade&&ColorReady()&&ColorFormat(bd.Format);
            if(grade)BindGrade();
            BindFullscreen(target.Get(),grade?gradeHeldPS.Get():heldPS.Get(),bd.Width,bd.Height);
            // Cached displays and color-only bases are full-target copies. The
            // DLAA/NR base contains just the active rectangle.
            if(canRegrade && heldBase.Get()!=heldRaw.Get())SetRect(heldRect);
            else if(!heldRect.full(bd.Width,bd.Height)){
                D3D11_RECT clip{LONG(heldRect.x),LONG(heldRect.y),LONG(heldRect.x+heldRect.w),LONG(heldRect.y+heldRect.h)};
                context->RSSetScissorRects(1,&clip);
                context->RSSetState(clippedRaster.Get());
            }
            call(context.Get(),false,3,0,0);
            if(grade)RecordColorFrame();
            held=true;frameNr=heldWasNr;
        }
    }
    void Present(IDXGISwapChain* swap,DrawCall call) {
        if(!initialized||failed)return;
        UINT keys=pendingKeys.exchange(0);
        if(!windowKeyEvents)keys|=PollPanelHotkeys(previousKeys);
        if(keys&1){
            enabled=!enabled;
            if(enabled)dlss.RetryFailedAttempt();
            reset=true;history.clear();historyBytes=0;cachedDisplayValid=false;
            PersistSetting(L"Enable",enabled);configuredFlags=(configuredFlags&~1)|(enabled?1:0);
            ShowToast();Log("DLSS toggle=%d",enabled);
        }
        if(keys&2){
            debug=!debug;
            // Motion preview bypasses both temporal passes, so the next real
            // evaluation must not blend against the scene before the preview.
            reset=true;neural.ResetHistory();cachedDisplayValid=false;
            PersistSetting(L"DebugMotion",debug);configuredFlags=(configuredFlags&~2)|(debug?2:0);
            ShowToast();Log("motion debug=%d",debug);
        }
        if(keys&4){history.clear();historyBytes=0;reset=true;Log("temporal history reset");}
        if(keys&8){reportedNr=false;neuralEnabled=!neuralEnabled;neural.ResetHistory();cachedDisplayValid=false;PersistSetting(L"NeuralRendering",neuralEnabled);ShowToast();Log("NR requested=%d",neuralEnabled);}
        if(!resolvedBeforeUI&&!uiDraws){
            ComPtr<ID3D11Texture2D> back;swap->GetBuffer(0,IID_PPV_ARGS(&back));
            if(back){
                D3D11_TEXTURE2D_DESC bd{};back->GetDesc(&bd);
                SceneRect r;
                if(OutputRect(bd,r))ProcessOutput(back.Get(),call,framePublished,frameHeld,bd,r,nullptr);
            }
        }
        bool published=framePublished,held=frameHeld;
        if(colorScene && !published && !ColorReady() && !previewActive)cachedDisplayValid=false;
        if(!published&&jitteredDraws){
            // A rejected pre-UI target or failed resolve left raw jitter visible.
            // Do not process the HUD at Present to compensate for a missed pass.
            jitterSuspended=true;reset=true;neural.ResetHistory();
        }
        lastNr=(published||held)&&frameNr;previousColor=frameColor;frameNr=frameColor=false;
        if(published||held||!enabled||debug||traceOnly||captureOnly){
            if(published&&!debug&&enabled&&(!reportedActive||(lastNr&&!reportedNr))){
                Log("scene capture active extent=%ux%u nr=%d",width,height,lastNr);reportedActive=true;reportedNr=lastNr;
            }
            missed=blocked=0;
            if(!enabled||debug||traceOnly||captureOnly)reportedActive=false;
        }else if(totalDraws && ++missed>=120 && (missed==120 || missed%600==0)){
            blocked=skipReason?skipReason:(nativeDraws?UiTarget:NoScene);
            reportedActive=false;
            Log("scene capture blocked code=%u screen=%ux%u geometry=%u ui=%u rejected=%ux%u",blocked,screenWidth,screenHeight,nativeDraws,uiDraws,rejectedWidth,rejectedHeight);
        }
        skipReason=0;
        votes.finish();drawReady=false;
        RenderBadge(swap,call);
        if(frame<12||frame%120==0)Log("frame=%llu calls=%u geometry=%u with_history=%u ui=%u jittered=%u jitter=%g,%g cache_mb=%zu evaluate=%08X publish=%d held=%d extent=%ux%u",frame,totalDraws,nativeDraws,historyDraws,uiDraws,jitteredDraws,jitterX,jitterY,historyBytes/1024/1024,dlss.lastResult,published,held,width,height);
        for(auto i=history.begin();i!=history.end();){if(i->second.frame+120<frame){historyBytes-=i->second.bytes;i=history.erase(i);}else ++i;}
        if(!nativeDraws)reset=true;nativeDraws=historyDraws=uiDraws=totalDraws=jitteredDraws=0;resolvedBeforeUI=framePublished=frameHeld=colorScene=false;jitterX=jitterY=0;occurrences.clear();clear=true;++frame;
        CheckSettings();
    }
    void ReleaseScene(){
        dlss.Resize();neural.ResetHistory();history.clear();occurrences.clear();historyBytes=0;
        motion={};sceneMotion={};alignedDepth={};input={};output={};backCopy={};pausedRaw={};colorCopy={};cachedDisplay={};
        heldBase.Reset();heldRaw.Reset();cachedDisplayValid=false;constantsFrame=UINT64_MAX;
        depthCopy.Reset();depthSRV.Reset();sceneDepth.Reset();
        layout={};rejectedWidth=rejectedHeight=lastUIWidth=lastUIHeight=width=height=0;clear=true;reset=true;
    }
    void Resize(){
        ReleaseScene();votes={};drawLayout={};drawReady=false;reportedActive=false;
        viewportDiagnostics=missed=blocked=skipReason=0;
        resolvedBeforeUI=framePublished=frameHeld=colorScene=false;
        nativeDraws=historyDraws=uiDraws=totalDraws=jitteredDraws=0;
        jitterX=jitterY=0;
    }
    void Shutdown(){enabled=debug=false;neural.Shutdown();Resize();dlss.Shutdown(device.Get());}
    uint64_t SuccessfulDlssFrames() const {return dlssFrames;}
    uint64_t SuccessfulNrFrames() const {return neural.Frames();}
    uint64_t SuccessfulColorFrames() const {return colorFrames;}
};
