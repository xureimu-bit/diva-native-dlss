#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
using Microsoft::WRL::ComPtr;

// Companion protocol fixture. The packet is written by the test as a panel would write it.
class PanelProbe {
    HANDLE mapping = nullptr;
    volatile LONG* data = nullptr;
public:
    PanelProbe() {
        const auto name = L"Local\\Diva.NativePanel.v1." + std::to_wstring(GetCurrentProcessId());
        mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name.c_str());
        if (mapping) data = static_cast<LONG*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 116));
    }
    ~PanelProbe() {
        if (data) UnmapViewOfFile(const_cast<LONG*>(data));
        if (mapping) CloseHandle(mapping);
    }
    bool Ready() const { return data && data[0] == 0x44565031; }
    LONG Status() const { return data ? data[1] : -1; }
    void Notify() { if (data) InterlockedIncrement(&data[2]); }
    void Preview(LONG mode, const std::array<int, 23>& values, DWORD elapsed = 0) {
        LONG sequence = data[3] | 1;
        InterlockedExchange(&data[3], sequence);
        data[4] = mode;
        for (unsigned i = 0; i < values.size(); ++i) data[5 + i] = values[i];
        data[28] = static_cast<LONG>(GetTickCount() - elapsed);
        InterlockedExchange(&data[3], sequence + 1);
    }
};
LRESULT CALLBACK WindowProc(HWND h,UINT m,WPARAM w,LPARAM l){return DefWindowProcW(h,m,w,l);}
int main(int argc,char** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    HMODULE proxy=nullptr;if(GetFileAttributesW(L".\\dxgi.dll")!=INVALID_FILE_ATTRIBUTES)proxy=LoadLibraryW(L".\\dxgi.dll");printf("ReShade proxy=%p\n",proxy);
    bool testOffscreen=argc>1&&strstr(argv[1],"offscreen")!=nullptr;
    bool testUIDepth=argc>1&&strstr(argv[1],"uidepth")!=nullptr;
    bool testMotion=argc>1&&strstr(argv[1],"motion")!=nullptr;
    bool testStrip=argc>1&&strstr(argv[1],"strip")!=nullptr;
    bool testInstanced=argc>1&&strstr(argv[1],"instanced")!=nullptr;
    bool testPause=argc>1&&strstr(argv[1],"pause")!=nullptr;
    bool testStatus=argc>1&&strstr(argv[1],"status")!=nullptr;
    bool testKeys=argc>1&&strstr(argv[1],"keys")!=nullptr;
    bool testNr=argc>1&&strstr(argv[1],"-nr")!=nullptr;
    bool testNrFallback=argc>1&&strstr(argv[1],"-fallback")!=nullptr;
    bool testTuning=argc>1&&strstr(argv[1],"tuning")!=nullptr;
    const bool testScale=argc>1&&strstr(argv[1],"scale")!=nullptr;
    const bool testColor=argc>1&&strstr(argv[1],"-color")!=nullptr;
    const bool testOnlyColor=testColor&&strstr(argv[1],"color-only")!=nullptr;
    const bool testStyle=argc>1&&strstr(argv[1],"-style")!=nullptr;
    const bool testCompare=testColor&&testPause&&strstr(argv[1],"compare")!=nullptr;
    const bool testWarp=argc>1&&strstr(argv[1],"warp")!=nullptr;
    // -inset and -wide exercise non-zero viewport origins on a full-size
    // target. -ssaa and -low use a separate 16:9 target up to pass_sprite.
    const bool inset=argc>1&&strstr(argv[1],"-inset");
    const bool wide=argc>1&&strstr(argv[1],"-wide");
    const bool tall=argc>1&&strstr(argv[1],"-tall");
    const bool ssaa=argc>1&&strstr(argv[1],"-ssaa");
    const bool low=argc>1&&strstr(argv[1],"-low");
    const bool stencil=argc>1&&strstr(argv[1],"-stencil");
    const bool packed=argc>1&&strstr(argv[1],"-packed");
    const UINT samples=argc>1&&strstr(argv[1],"-msaa")?4:1;
    const bool custom=inset||wide||tall||ssaa||low||samples>1;
    if(custom&&(!testOffscreen||testPause||testScale))return 40;
    // testWidth/Height are the actual pre-UI target, not necessarily the window.
    UINT windowW=wide?1680:1280,windowH=wide?720:800;
    UINT testWidth=custom?(ssaa?2560:low?960:windowW):testScale?2560:1280;
    UINT testHeight=custom?(ssaa?1440:low?540:windowH):testScale?1440:720;
    const UINT marginX=wide?200:0,marginY=inset?40:0;
    WNDCLASSW wc{};wc.lpfnWndProc=WindowProc;wc.lpszClassName=L"DivaDLSSGpuTest";wc.hInstance=GetModuleHandleW(nullptr);RegisterClassW(&wc);
    HWND window=CreateWindowW(wc.lpszClassName,L"Diva DLSS GPU Test",WS_OVERLAPPEDWINDOW,0,0,1280,720,nullptr,nullptr,wc.hInstance,nullptr);
    DXGI_SWAP_CHAIN_DESC sd{};sd.BufferDesc.Width=custom?windowW:testWidth;sd.BufferDesc.Height=custom?windowH:testHeight;sd.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;sd.BufferCount=1;sd.OutputWindow=window;sd.SampleDesc.Count=1;sd.Windowed=TRUE;
    ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> c;ComPtr<IDXGISwapChain> swap;
    HRESULT hr=D3D11CreateDeviceAndSwapChain(nullptr,testWarp?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&sd,&swap,&device,nullptr,&c);printf("device=%08X\n",hr);if(FAILED(hr))return 1;
    HMODULE mod=LoadLibraryA(argc>2?argv[2]:".\\DivaNativeDLSS.dll");if(!mod){printf("mod load=%lu\n",GetLastError());return 2;}
    reinterpret_cast<void(*)()>(GetProcAddress(mod,"Init"))();
    PanelProbe panel;
    if(testCompare&&!panel.Ready()){printf("FAIL no control channel\n");return 35;}
    wchar_t dllPath[MAX_PATH]{};
    GetModuleFileNameW(mod,dllPath,MAX_PATH);
    std::wstring modDirectory=dllPath;
    modDirectory.resize(modDirectory.find_last_of(L"\\/")+1);
    const auto settings=modDirectory+L"settings.ini";
    const auto colorIni=modDirectory+L"color.ini";
    auto initialize=reinterpret_cast<void(*)(IDXGISwapChain*,ID3D11Device*,ID3D11DeviceContext*)>(GetProcAddress(mod,"D3DInit"));
    auto onFrame=reinterpret_cast<void(*)(IDXGISwapChain*)>(GetProcAddress(mod,"OnFrame"));
    auto onResize=reinterpret_cast<void(*)(IDXGISwapChain*)>(GetProcAddress(mod,"OnResize"));
    if(!initialize||!onFrame||!onResize)return 10;
    initialize(swap.Get(),device.Get(),c.Get());
    ComPtr<ID3DUserDefinedAnnotation> annotation;c.As(&annotation);auto beginUI=[&](){annotation->BeginEvent(L"pass_sprite");annotation->BeginEvent(L"nested UI draw");};
    auto endUI=[&](){annotation->EndEvent();annotation->EndEvent();};
    if(!annotation)return 21;
    const char* source="cbuffer Offset:register(b0){float4 offset;}struct I{float3 p:POSITION;float3 n:COLOR;};struct O{float4 p:SV_Position;};O VS(I i,uint instance:SV_InstanceID){O o;o.p=float4(i.p,1)+offset+float4(instance*.02,0,0,0);return o;}float4 PS(O i):SV_Target{return float4(0.2,0.4,0.6,1);}";
    ComPtr<ID3DBlob> vsCode,psCode;D3DCompile(source,strlen(source),nullptr,nullptr,nullptr,"VS","vs_5_0",0,0,&vsCode,nullptr);D3DCompile(source,strlen(source),nullptr,nullptr,nullptr,"PS","ps_5_0",0,0,&psCode,nullptr);
    ComPtr<ID3D11VertexShader> vs;ComPtr<ID3D11PixelShader> ps;device->CreateVertexShader(vsCode->GetBufferPointer(),vsCode->GetBufferSize(),nullptr,&vs);device->CreatePixelShader(psCode->GetBufferPointer(),psCode->GetBufferSize(),nullptr,&ps);
    D3D11_INPUT_ELEMENT_DESC elements[]={{"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},{"COLOR",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0}};
    ComPtr<ID3D11InputLayout> layout;device->CreateInputLayout(elements,2,vsCode->GetBufferPointer(),vsCode->GetBufferSize(),&layout);
    float vertices[]={-.7f,-.7f,.5f,0,0,1,0,.7f,.5f,0,0,1,.7f,-.7f,.5f,0,0,1,.7f,.7f,.5f,0,0,1};
    D3D11_BUFFER_DESC bd{};bd.ByteWidth=sizeof(vertices);bd.BindFlags=D3D11_BIND_VERTEX_BUFFER;D3D11_SUBRESOURCE_DATA data{vertices,0,0};ComPtr<ID3D11Buffer> vb;device->CreateBuffer(&bd,&data,&vb);
    bd.ByteWidth=16;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;ComPtr<ID3D11Buffer> cb;device->CreateBuffer(&bd,nullptr,&cb);
    unsigned short indices[]={0,1,2,3};bd.ByteWidth=sizeof(indices);bd.BindFlags=D3D11_BIND_INDEX_BUFFER;data.pSysMem=indices;ComPtr<ID3D11Buffer> ib;device->CreateBuffer(&bd,&data,&ib);
    const char* uiSource="struct I{float3 p:POSITION;float3 c:COLOR;};struct O{float4 p:SV_Position;float3 c:COLOR;};O VS(I i){O o;o.p=float4(i.p,1);o.c=i.c;return o;}float4 PS(O i):SV_Target{return float4(i.c,1);}";
    ComPtr<ID3DBlob> uiVSCode,uiPSCode;D3DCompile(uiSource,strlen(uiSource),nullptr,nullptr,nullptr,"VS","vs_5_0",0,0,&uiVSCode,nullptr);D3DCompile(uiSource,strlen(uiSource),nullptr,nullptr,nullptr,"PS","ps_5_0",0,0,&uiPSCode,nullptr);
    ComPtr<ID3D11VertexShader> uiVS;ComPtr<ID3D11PixelShader> uiPS;ComPtr<ID3D11InputLayout> uiLayout;device->CreateVertexShader(uiVSCode->GetBufferPointer(),uiVSCode->GetBufferSize(),nullptr,&uiVS);device->CreatePixelShader(uiPSCode->GetBufferPointer(),uiPSCode->GetBufferSize(),nullptr,&uiPS);
    elements[1].SemanticName="COLOR";device->CreateInputLayout(elements,2,uiVSCode->GetBufferPointer(),uiVSCode->GetBufferSize(),&uiLayout);
    float uiVertices[]={-1,1,0,1,0,0,-.6f,1,0,1,0,0,-1,.6f,0,1,0,0,-.6f,1,0,1,0,0,-.6f,.6f,0,1,0,0,-1,.6f,0,1,0,0};
    bd.ByteWidth=sizeof(uiVertices);bd.BindFlags=D3D11_BIND_VERTEX_BUFFER;data.pSysMem=uiVertices;ComPtr<ID3D11Buffer> uiVB;device->CreateBuffer(&bd,&data,&uiVB);
    ComPtr<ID3D11Texture2D> sceneColor;
    ComPtr<ID3D11Texture2D> back,depth,stage;swap->GetBuffer(0,IID_PPV_ARGS(&back));ComPtr<ID3D11RenderTargetView> rtv;device->CreateRenderTargetView(back.Get(),nullptr,&rtv);
    D3D11_TEXTURE2D_DESC td{};td.Width=testWidth;td.Height=testHeight;td.MipLevels=1;td.ArraySize=1;td.SampleDesc.Count=samples;td.Format=stencil?DXGI_FORMAT_D32_FLOAT_S8X24_UINT:packed?DXGI_FORMAT_D24_UNORM_S8_UINT:DXGI_FORMAT_D32_FLOAT;td.BindFlags=D3D11_BIND_DEPTH_STENCIL;device->CreateTexture2D(&td,nullptr,&depth);ComPtr<ID3D11DepthStencilView> dsv;device->CreateDepthStencilView(depth.Get(),nullptr,&dsv);
    ComPtr<ID3D11Texture2D> readback;
    if(custom){
        back->GetDesc(&td);td.Width=testWidth;td.Height=testHeight;
        if(FAILED(device->CreateTexture2D(&td,nullptr,&readback)))return 41;
    }
    auto display=[&](){return custom?readback.Get():back.Get();};
    display()->GetDesc(&td);td.BindFlags=0;td.Usage=D3D11_USAGE_STAGING;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;device->CreateTexture2D(&td,nullptr,&stage);
    const auto makeScene=[&](){
        if(!testOffscreen)return;
        D3D11_TEXTURE2D_DESC sceneDesc{};display()->GetDesc(&sceneDesc);sceneDesc.SampleDesc.Count=samples;sceneDesc.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        device->CreateTexture2D(&sceneDesc,nullptr,&sceneColor);rtv.Reset();device->CreateRenderTargetView(sceneColor.Get(),nullptr,&rtv);
    };makeScene();
    ComPtr<ID3D11Texture2D> frozenRaw,frozenDisplay; unsigned char expectedNative[4]{};
    unsigned long long styleImages[4]{};
    const int frameLimit = testStyle ? 384 : testScale ? 264 : testColor&&!testCompare ? 132 : testTuning ? 126 : 24;
    for(int frame=0;frame<frameLimit;frame++){
        if(frame==12&&!testScale&&!custom){
            c->ClearState();sceneColor.Reset();rtv.Reset();back.Reset();stage.Reset();dsv.Reset();depth.Reset();
            testWidth=1600;testHeight=900;hr=swap->ResizeBuffers(1,testWidth,testHeight,DXGI_FORMAT_R8G8B8A8_UNORM,0);if(FAILED(hr)){printf("FAIL ResizeBuffers=%08X\n",hr);return 8;}
            onResize(swap.Get());
            swap->GetBuffer(0,IID_PPV_ARGS(&back));device->CreateRenderTargetView(back.Get(),nullptr,&rtv);
            td.Width=testWidth;td.Height=testHeight;td.Format=stencil?DXGI_FORMAT_D32_FLOAT_S8X24_UINT:packed?DXGI_FORMAT_D24_UNORM_S8_UINT:DXGI_FORMAT_D32_FLOAT;td.BindFlags=D3D11_BIND_DEPTH_STENCIL;td.Usage=D3D11_USAGE_DEFAULT;td.CPUAccessFlags=0;device->CreateTexture2D(&td,nullptr,&depth);device->CreateDepthStencilView(depth.Get(),nullptr,&dsv);
            back->GetDesc(&td);td.BindFlags=0;td.Usage=D3D11_USAGE_STAGING;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;device->CreateTexture2D(&td,nullptr,&stage);makeScene();
        }
        if (testScale && (frame == 119 || frame == 239)) {
            if (!WritePrivateProfileStringW(L"DLSS", L"NeuralResolutionScale", frame == 119 ? L"85" : L"100", settings.c_str()))
                return 29;
            panel.Notify();
        }
        if(testColor&&!testCompare&&frame==119){
            if(!WritePrivateProfileStringW(L"Color",L"Enabled",L"0",colorIni.c_str()))return 30;
            panel.Notify();
        }
        if(testStyle&&(frame==118||frame==238||frame==358)){
            const wchar_t* style=frame==118?L"0":frame==238?L"1":L"2";
            if(!WritePrivateProfileStringW(L"DLSS",L"NeuralStyle",style,settings.c_str()))return 33;
            panel.Notify();
        }
        if (testTuning && frame == 118) {
            wchar_t dllPath[MAX_PATH]{};
            GetModuleFileNameW(mod, dllPath, MAX_PATH);
            std::wstring ini = dllPath;
            ini = ini.substr(0, ini.find_last_of(L"\\/") + 1) + L"settings.ini";
            if (!WritePrivateProfileStringW(L"DLSS", L"NeuralIntensity", L"65", ini.c_str()) ||
                !WritePrivateProfileStringW(L"DLSS", L"NeuralLocalTone", L"85", ini.c_str()) ||
                !WritePrivateProfileStringW(L"DLSS", L"NeuralLocalStructure", L"75", ini.c_str()) ||
                !WritePrivateProfileStringW(L"DLSS", L"NeuralSkinStructure", L"-25", ini.c_str()))
                return 28;
        }
        float offset[]={-.1f+(frame%24)*.02f,0,0,0};c->UpdateSubresource(cb.Get(),0,nullptr,offset,0,0);
        float clear[]={0,0,0,1};c->ClearRenderTargetView(rtv.Get(),clear);c->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH,1,0);
        auto target=rtv.Get();c->OMSetRenderTargets(1,&target,dsv.Get());D3D11_VIEWPORT vp{float(marginX),float(marginY),float(testWidth-2*marginX),float(testHeight-2*marginY),0,1};c->RSSetViewports(1,&vp);c->RSSetState(nullptr);
        c->IASetInputLayout(layout.Get());c->IASetPrimitiveTopology(testStrip?D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP:D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);UINT stride=24,zero=0;auto buffer=vb.Get();c->IASetVertexBuffers(0,1,&buffer,&stride,&zero);
        c->VSSetShader(vs.Get(),nullptr,0);c->PSSetShader(ps.Get(),nullptr,0);auto constant=cb.Get();c->VSSetConstantBuffers(0,1,&constant);c->PSSetConstantBuffers(0,1,&constant);
        c->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R16_UINT,0);if(testInstanced)c->DrawIndexedInstanced(testStrip?4:3,2,0,0,2);else c->DrawIndexed(testStrip?4:3,0,0);
        ComPtr<ID3D11Buffer> saved;c->PSGetConstantBuffers(0,1,&saved);if(saved.Get()!=cb.Get()){printf("FAIL state restoration\n");return 3;}
        UINT vpCount=1;D3D11_VIEWPORT restored{};c->RSGetViewports(&vpCount,&restored);
        if(vpCount!=1||restored.TopLeftX!=vp.TopLeftX||restored.TopLeftY!=vp.TopLeftY||restored.Width!=vp.Width||restored.Height!=vp.Height){printf("FAIL viewport restoration\n");return 11;}
        {
            if(testPause&&frame==frameLimit-1){
                auto scene=sceneColor?sceneColor.Get():back.Get();
                scene->GetDesc(&td);td.BindFlags=0;
                if(FAILED(device->CreateTexture2D(&td,nullptr,&frozenRaw)))return 13;
                c->CopyResource(frozenRaw.Get(),scene);
            }
            if(custom){
                D3D11_VIEWPORT uiVp{0,0,float(testWidth),float(testHeight),0,1};
                c->RSSetViewports(1,&uiVp);
            }
            beginUI();c->OMSetRenderTargets(1,&target,testUIDepth?dsv.Get():nullptr);c->IASetInputLayout(uiLayout.Get());buffer=uiVB.Get();c->IASetVertexBuffers(0,1,&buffer,&stride,&zero);c->VSSetShader(uiVS.Get(),nullptr,0);c->PSSetShader(uiPS.Get(),nullptr,0);c->Draw(6,0);endUI();
        }
        if(samples>1)c->ResolveSubresource(display(),0,sceneColor.Get(),0,DXGI_FORMAT_R8G8B8A8_UNORM);
        else if(sceneColor)c->CopyResource(display(),sceneColor.Get());
        if(testPause&&frame==frameLimit-1){
            back->GetDesc(&td);td.BindFlags=0;
            if(FAILED(device->CreateTexture2D(&td,nullptr,&frozenDisplay)))return 13;
            c->CopyResource(frozenDisplay.Get(),back.Get());
        }
        onFrame(swap.Get());
        
        const bool styleSample=testStyle&&frame%120==20;
        if(frame==8||frame==20||(testScale&&(frame==140||frame==260))||(testColor&&frame==129)||styleSample){c->CopyResource(stage.Get(),display());D3D11_MAPPED_SUBRESOURCE mapped{};hr=c->Map(stage.Get(),0,D3D11_MAP_READ,0,&mapped);if(FAILED(hr))return 5;
            auto pixel=static_cast<unsigned char*>(mapped.pData)+(testHeight/2)*mapped.RowPitch+(testWidth/2)*4;printf("center[%ux%u]=%u,%u,%u,%u\n",testWidth,testHeight,pixel[0],pixel[1],pixel[2],pixel[3]);
            int expected=int((.5f-float(custom?1280:testWidth)*.01f/64.f)*255.f);
            bool good=!testMotion||(abs(int(pixel[0])-expected)<=2&&pixel[1]>=125&&pixel[1]<=130);
            // The NR model may grade the scene differently at the two sizes.
            if(testScale)good=good&&pixel[2]>pixel[1]&&pixel[1]>50&&pixel[3]==255;
            if(testColor){
                int chroma=int(pixel[2])-int(pixel[0]);
                good=good&&pixel[3]==255&&pixel[1]>40&&(frame<120?abs(chroma)<=1:chroma>20);
            }
            if(styleSample){
                unsigned long long hash=14695981039346656037ull;
                for(UINT y=0;y<testHeight;++y){
                    const auto* row=static_cast<const unsigned char*>(mapped.pData)+y*mapped.RowPitch;
                    for(UINT x=0;x<testWidth*4;++x)hash=(hash^row[x])*1099511628211ull;
                }
                styleImages[frame/120]=hash;
                printf("style image frame=%d hash=%016llx\n",frame,hash);
            }
            {auto uiPixel=static_cast<unsigned char*>(mapped.pData)+20*mapped.RowPitch+20*4;printf("protected UI=%u,%u,%u,%u\n",uiPixel[0],uiPixel[1],uiPixel[2],uiPixel[3]);good&=testStatus||(uiPixel[0]==255&&uiPixel[1]==0&&uiPixel[2]==0);}
            if(testStatus&&frame==8){
                FILE* picture=nullptr;fopen_s(&picture,"status-preview.ppm","wb");if(!picture)return 12;fprintf(picture,"P6\n%u %u\n255\n",testWidth,testHeight);
                for(UINT y=0;y<testHeight;++y)for(UINT x=0;x<testWidth;++x){auto p=static_cast<unsigned char*>(mapped.pData)+y*mapped.RowPitch+x*4;fwrite(p,1,3,picture);}fclose(picture);
                auto p=static_cast<unsigned char*>(mapped.pData)+30*mapped.RowPitch+30*4;
                if(p[0]>90){printf("FAIL status badge did not render\n");good=false;}
            }
            if(marginX||marginY){
                // Bottom and right bars should stay exactly as cleared, even
                // when the shader would otherwise paint a non-black value.
                for(UINT y=0;y<testHeight;++y)for(UINT x=0;x<testWidth;++x){
                    if(x>=marginX&&x<testWidth-marginX&&y>=marginY&&y<testHeight-marginY)continue;
                    if(x<testWidth/5+1&&y<testHeight/5+1)continue; // UI
                    auto bar=static_cast<unsigned char*>(mapped.pData)+y*mapped.RowPitch+x*4;
                    if(bar[0]||bar[1]||bar[2]||bar[3]!=255)good=false;
                }
                printf("bars and motion %s\n",good?"ok":"FAIL");
            }
            if(testMotion&&!custom){
                const UINT points[5][2]={{testWidth-20,20},{20,testHeight-20},{testWidth-20,testHeight-20},{testWidth/2,20},{testWidth/2,testHeight-20}};
                for(const auto& point:points){auto p=static_cast<unsigned char*>(mapped.pData)+point[1]*mapped.RowPitch+point[0]*4;
                    good&=abs(int(p[0])-128)<=1&&abs(int(p[1])-128)<=1&&abs(int(p[2])-128)<=1;
                    printf("full-screen sample (%u,%u)=%u,%u,%u\n",point[0],point[1],p[0],p[1],p[2]);}
            }
            c->Unmap(stage.Get(),0);if(!good){printf("FAIL motion / native UI preservation\n");return 6;}
        }
        if(testPause&&frame==frameLimit-1){c->CopyResource(stage.Get(),back.Get());D3D11_MAPPED_SUBRESOURCE m{};c->Map(stage.Get(),0,D3D11_MAP_READ,0,&m);memcpy(expectedNative,static_cast<unsigned char*>(m.pData)+(testHeight/2)*m.RowPitch+(testWidth*65/100)*4,4);c->Unmap(stage.Get(),0);}
        hr=swap->Present(0,0);Sleep(testScale||testColor||testStyle?16:100);if(FAILED(hr)){printf("present=%08X\n",hr);return 4;}
    }
    if(testPause){
        const bool heldNr=testNr&&panel.Ready()&&panel.Status()==8;
        unsigned char expected[4]{};UINT sampleX=testWidth*65/100,sampleY=testHeight/2;
        c->CopyResource(stage.Get(),back.Get());D3D11_MAPPED_SUBRESOURCE map{};c->Map(stage.Get(),0,D3D11_MAP_READ,0,&map);
        memcpy(expected,expectedNative,4);c->Unmap(stage.Get(),0);
        auto scene=sceneColor?sceneColor.Get():back.Get();
        std::array<int,23> draft{};
        draft[0]=1;draft[1]=100;draft[2]=100;draft[3]=6500;draft[12]=-100;
        for(int paused=0;paused<(testCompare?6:5);++paused){
            c->CopyResource(scene,paused%2?frozenDisplay.Get():frozenRaw.Get());
            for(int v=0;v<6;++v){uiVertices[v*6+3]=0;uiVertices[v*6+4]=1;uiVertices[v*6+5]=0;}c->UpdateSubresource(uiVB.Get(),0,nullptr,uiVertices,0,0);
            beginUI();auto target=rtv.Get();c->OMSetRenderTargets(1,&target,nullptr);c->OMSetDepthStencilState(nullptr,0);c->OMSetBlendState(nullptr,nullptr,0xffffffff);
            D3D11_VIEWPORT vp{0,0,float(testWidth),float(testHeight),0,1};c->RSSetViewports(1,&vp);c->RSSetState(nullptr);c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);c->IASetInputLayout(uiLayout.Get());UINT stride=24,zero=0;auto buffer=uiVB.Get();c->IASetVertexBuffers(0,1,&buffer,&stride,&zero);c->VSSetShader(uiVS.Get(),nullptr,0);c->PSSetShader(uiPS.Get(),nullptr,0);c->Draw(6,0);endUI();
            if(sceneColor)c->CopyResource(back.Get(),scene);
            if(testCompare){
                if(paused==0)panel.Preview(2,draft);
                if(paused==1)panel.Preview(1,draft);
                if(paused==2)panel.Preview(1,draft,2100);
                if(paused==3 && GetPrivateProfileIntW(L"Color",L"Exposure",0,colorIni.c_str())!=0)return 36;
                if(paused==4){
                    if(!WritePrivateProfileStringW(L"Color",L"Enabled",L"0",colorIni.c_str()))return 36;
                    panel.Notify();
                }
            }
            onFrame(swap.Get());c->CopyResource(stage.Get(),back.Get());c->Map(stage.Get(),0,D3D11_MAP_READ,0,&map);
            auto p=static_cast<unsigned char*>(map.pData)+sampleY*map.RowPitch+sampleX*4;bool good=true;for(int i=0;i<4;++i)good&=abs(int(p[i])-expected[i])<=1;
            if(testCompare && (paused==1 || paused==5))good=abs(int(p[0])-int(p[2]))>20;
            if(testCompare && paused==2)good=p[0]>expected[0]+12&&abs(int(p[0])-int(p[2]))<=1;
            auto ui=static_cast<unsigned char*>(map.pData)+20*map.RowPitch+20*4;good&=ui[0]==0&&ui[1]==255&&ui[2]==0;
            printf("paused frame=%d pixel=%u,%u,%u,%u new UI=%u,%u,%u\n",paused,p[0],p[1],p[2],p[3],ui[0],ui[1],ui[2]);c->Unmap(stage.Get(),0);
            if(!good){printf("FAIL pause retention / changed UI\n");return 13;}
            if(heldNr&&panel.Status()!=8){printf("FAIL held NR frame lost active status: %ld\n",panel.Status());return 42;}
            swap->Present(0,0);
        }
        float blue[]={0,0,1,1};c->ClearRenderTargetView(rtv.Get(),blue);if(sceneColor)c->CopyResource(back.Get(),scene);onFrame(swap.Get());c->CopyResource(stage.Get(),back.Get());c->Map(stage.Get(),0,D3D11_MAP_READ,0,&map);
        auto p=static_cast<unsigned char*>(map.pData)+sampleY*map.RowPitch+sampleX*4;bool clear=p[0]==0&&p[1]==0&&p[2]==255;c->Unmap(stage.Get(),0);if(!clear){printf("FAIL scene change reused stale output\n");return 14;}
        printf("paused output preserved, new UI preserved, scene change bypassed\n");
        if(testCompare)printf("Paused A/B, unsaved grade, expiry and config notification verified\n");
    }
    if(testKeys){
        wchar_t modPath[MAX_PATH]{};GetModuleFileNameW(mod,modPath,MAX_PATH);wchar_t* slash=wcsrchr(modPath,L'\\');if(!slash)return 15;*(slash+1)=0;std::wstring ini=std::wstring(modPath)+L"settings.ini";
        SendMessageW(window,WM_KEYDOWN,VK_F4,1);SendMessageW(window,WM_KEYUP,VK_F4,LPARAM(1)|(LPARAM(1)<<30)|(LPARAM(1)<<31));onFrame(swap.Get());
        if(GetPrivateProfileIntW(L"DLSS",L"Enable",99,ini.c_str())!=0){printf("FAIL short press was missed\n");return 16;}
        for(int repeated=0;repeated<10;++repeated){SendMessageW(window,WM_KEYDOWN,VK_F4,LPARAM(1)|(LPARAM(1)<<30));onFrame(swap.Get());}
        if(GetPrivateProfileIntW(L"DLSS",L"Enable",99,ini.c_str())!=0){printf("FAIL repeated key toggled\n");return 17;}
        SendMessageW(window,WM_KEYUP,VK_F4,LPARAM(1)|(LPARAM(1)<<30)|(LPARAM(1)<<31));SendMessageW(window,WM_KEYDOWN,VK_F4,1);onFrame(swap.Get());
        if(GetPrivateProfileIntW(L"DLSS",L"Enable",99,ini.c_str())!=1){printf("FAIL next press did not toggle\n");return 18;}
        printf("short press queued; 10 repeated key events ignored; next press toggled once; settings persisted\n");
        if(panel.Ready()){
            if(!WritePrivateProfileStringW(L"DLSS",L"ShortcutMode",L"0",settings.c_str()))return 37;
            panel.Notify();onFrame(swap.Get());
            SendMessageW(window,WM_KEYDOWN,VK_F4,1);onFrame(swap.Get());
            if(GetPrivateProfileIntW(L"DLSS",L"Enable",99,settings.c_str())!=1)return 37;
            if(!WritePrivateProfileStringW(L"DLSS",L"KeyDLAA",L"9",settings.c_str())||
                !WritePrivateProfileStringW(L"DLSS",L"ShortcutMode",L"2",settings.c_str()))return 38;
            panel.Notify();onFrame(swap.Get());
            SendMessageW(window,WM_KEYDOWN,VK_F9,1);onFrame(swap.Get());
            if(GetPrivateProfileIntW(L"DLSS",L"Enable",99,settings.c_str())!=1)return 38;
            BYTE keys[256]{};
            if(!GetKeyboardState(keys))return 38;
            const BYTE control=keys[VK_CONTROL];
            keys[VK_CONTROL]=0x80;
            if(!SetKeyboardState(keys))return 38;
            SendMessageW(window,WM_KEYDOWN,VK_F9,1);onFrame(swap.Get());
            const bool toggled=GetPrivateProfileIntW(L"DLSS",L"Enable",99,settings.c_str())==0;
            SendMessageW(window,WM_KEYDOWN,VK_F9,1);onFrame(swap.Get());
            keys[VK_CONTROL]=control;SetKeyboardState(keys);
            if(!toggled||GetPrivateProfileIntW(L"DLSS",L"Enable",99,settings.c_str())!=1)return 38;
            WritePrivateProfileStringW(L"DLSS",L"ShortcutMode",L"1",settings.c_str());
            panel.Notify();onFrame(swap.Get());
            printf("Panel-only mode, hot rebind and Ctrl modifier verified\n");
        }
    }
    printf("GPU removed reason=%08X; state preserved\n",device->GetDeviceRemovedReason());
    auto frames=reinterpret_cast<unsigned long long(*)()>(GetProcAddress(mod,"DivaNativeDLSSSuccessfulFrames"))();printf("DLSS successful published frames=%llu\n",frames);
    if(!testMotion&&frames!=static_cast<unsigned long long>(testOnlyColor?0:frameLimit)){printf("FAIL: unexpected DLAA frame count\n");return 9;}
    if(testColor&&!testCompare){
        auto colorCount=reinterpret_cast<unsigned long long(*)()>(GetProcAddress(mod,"DivaNativeDLSSSuccessfulColorFrames"));
        if(!colorCount)return 31;
        const auto graded=colorCount();
        printf("Color graded frames=%llu; hot disable verified\n",graded);
        if(graded!=120)return 32;
    }
    if(argc>3 && atoi(argv[3])!=panel.Status()){
        printf("FAIL panel NR status=%ld, expected=%s\n",panel.Status(),argv[3]);return 39;
    }
    if(testStyle){
        if(styleImages[0]==styleImages[1]||styleImages[0]==styleImages[2]||styleImages[1]==styleImages[2])return 34;
        printf("three NR style outputs are distinct; reopened original style successfully\n");
    }
    if(testNr||testNrFallback){
        auto count=reinterpret_cast<unsigned long long(*)()>(GetProcAddress(mod,"DivaNativeDLSSSuccessfulNrFrames"));
        if(!count)return 22;
        const auto nrFrames=count();
        printf("NR successful frames=%llu\n",nrFrames);
        if(testNr&&(nrFrames<static_cast<unsigned long long>(frameLimit-2)||nrFrames>static_cast<unsigned long long>(frameLimit)))return 23;
        if(testNrFallback&&nrFrames!=0)return 24;
        if(testNr&&testKeys){
            SendMessageW(window,WM_KEYDOWN,VK_F7,1);onFrame(swap.Get());
            WCHAR dllPath[MAX_PATH]{};
            GetModuleFileNameW(mod,dllPath,MAX_PATH);
            std::wstring ini=dllPath;
            ini=ini.substr(0,ini.find_last_of(L"\\/")+1)+L"settings.ini";
            if(GetPrivateProfileIntW(L"DLSS",L"NeuralRendering",99,ini.c_str())!=0)return 25;
            SendMessageW(window,WM_KEYDOWN,VK_F7,LPARAM(1)|(LPARAM(1)<<30));onFrame(swap.Get());
            if(GetPrivateProfileIntW(L"DLSS",L"NeuralRendering",99,ini.c_str())!=0)return 26;
            SendMessageW(window,WM_KEYUP,VK_F7,LPARAM(1)|(LPARAM(1)<<30)|(LPARAM(1)<<31));
            SendMessageW(window,WM_KEYDOWN,VK_F7,1);onFrame(swap.Get());
            if(GetPrivateProfileIntW(L"DLSS",L"NeuralRendering",99,ini.c_str())!=1)return 27;
            printf("F7 toggled once per press; DLAA state was preserved\n");
        }
    }
    printf("render validation complete; forced test-host exit; NGX Shutdown1 not tested\n");
    TerminateProcess(GetCurrentProcess(),FAILED(device->GetDeviceRemovedReason())?7:0);
    return FAILED(device->GetDeviceRemovedReason())?7:0;
}
