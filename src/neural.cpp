#include "neural.hpp"
#include <d3d11_4.h>
#include <d3d12.h>
#include <wincrypt.h>
#include <array>
#include <type_traits>
#include <variant>

namespace {
constexpr unsigned int FailedNgx = 0xBAD00002;
constexpr unsigned int FrameBusy = HRESULT_FROM_WIN32(ERROR_BUSY);
struct VerifiedRuntime {
    const char* version;
    std::array<BYTE, 32> sha256;
};

// Builds validated with the same NGX parameters. Keep in sync with Install.ps1.
constexpr VerifiedRuntime VerifiedRuntimes[] = {
    {"310.8.0.0", {
        0x4B,0x8D,0x19,0xBC,0x3E,0xFF,0x58,0xA0,0x84,0xF5,0xEC,0xA7,0x48,0x9C,0x92,0x15,
        0x01,0xC2,0x03,0x45,0x01,0x69,0xFB,0x82,0xFF,0x4F,0x64,0x9A,0x44,0x82,0xBA,0x05
    }},
    {"310.8.0.0", {
        0x98,0x4B,0xEE,0x0F,0x77,0x5C,0x27,0x7D,0x58,0x29,0xB8,0xFD,0x67,0x75,0xD5,0x3A,
        0x7B,0x0F,0x75,0x39,0x6C,0x85,0x2B,0x3A,0xAF,0x06,0xA1,0x83,0x75,0xF8,0x10,0x14
    }},
    {"310.8.0.0", {
        0x82,0x70,0xB3,0x50,0xCD,0x82,0xDE,0x5C,0xE8,0x98,0x06,0x87,0x2C,0xDD,0x6B,0x6A,
        0x92,0x49,0xB8,0x08,0x36,0xB9,0x1B,0xBE,0xB3,0x57,0x34,0x70,0x74,0x4C,0xC2,0x06
    }},
    {"310.8.SF.0", {
        0x6E,0xB2,0x09,0xE7,0x64,0xF3,0x98,0x72,0x62,0x5D,0xEB,0xD6,0xAB,0xAF,0x45,0xE2,
        0xBB,0x63,0x22,0xF6,0xF2,0x70,0xF7,0x81,0xF7,0x0C,0x05,0x9A,0xE3,0x0B,0x39,0x27
    }},
    {"310.9.16.0", {
        0xCD,0xFA,0x6C,0x1E,0xC7,0x84,0x86,0x71,0x82,0x16,0x4C,0x78,0x36,0xF3,0x24,0xF0,
        0x87,0xB5,0xC9,0xF3,0x74,0xD0,0xC9,0xFE,0x46,0xF5,0x49,0x99,0xFE,0xAB,0xF3,0xED
    }}
};

struct Handle {
    HANDLE value = nullptr;
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    explicit operator bool() const { return value && value != INVALID_HANDLE_VALUE; }
};

const VerifiedRuntime* FindVerifiedRuntime(HANDLE file) {
    HCRYPTPROV provider{};
    if (!CryptAcquireContextW(&provider, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) return nullptr;
    std::array<BYTE, 32> digest{};
    DWORD size = DWORD(digest.size());
    HCRYPTHASH hash{};
    bool ok = CryptCreateHash(provider, CALG_SHA_256, 0, 0, &hash) != FALSE;
    if (ok) {
        std::array<BYTE, 64 * 1024> buffer;
        DWORD bytes = 0;
        while ((ok = ReadFile(file, buffer.data(), DWORD(buffer.size()), &bytes, nullptr) != FALSE) && bytes) {
            if (!CryptHashData(hash, buffer.data(), bytes, 0)) { ok = false; break; }
        }
        ok = ok && CryptGetHashParam(hash, HP_HASHVAL, digest.data(), &size, 0) &&
             size == digest.size();
        CryptDestroyHash(hash);
    }
    CryptReleaseContext(provider, 0);
    if (ok) {
        for (const auto& verified : VerifiedRuntimes) {
            if (digest == verified.sha256) return &verified;
        }
    }
    return nullptr;
}

// The neural runtime's parameters are independent from the driver's DLAA session.
class NeuralParameters final : public NVSDK_NGX_Parameter {
    using Value = std::variant<unsigned long long, float, double, unsigned int, int, void*>;
    std::unordered_map<std::string, Value> values;
    template<class T> NVSDK_NGX_Result Number(const char* name, T* out) const {
        if (!name || !out) return NVSDK_NGX_Result_FAIL_UnsupportedParameter;
        const auto found = values.find(name);
        if (found == values.end()) return NVSDK_NGX_Result_FAIL_UnsupportedParameter;
        return std::visit([out](auto value) -> NVSDK_NGX_Result {
            if constexpr (std::is_pointer_v<decltype(value)>)
                return NVSDK_NGX_Result_FAIL_UnsupportedParameter;
            else { *out = static_cast<T>(value); return NVSDK_NGX_Result_Success; }
        }, found->second);
    }
    template<class T> NVSDK_NGX_Result Pointer(const char* name, T** out) const {
        if (!name || !out) return NVSDK_NGX_Result_FAIL_UnsupportedParameter;
        const auto found = values.find(name);
        if (found == values.end()) return NVSDK_NGX_Result_FAIL_UnsupportedParameter;
        const auto value = std::get_if<void*>(&found->second);
        if (!value) return NVSDK_NGX_Result_FAIL_UnsupportedParameter;
        *out = static_cast<T*>(*value);
        return NVSDK_NGX_Result_Success;
    }
public:
    void Set(const char* name, unsigned long long v) override { values[name] = v; }
    void Set(const char* name, float v) override { values[name] = v; }
    void Set(const char* name, double v) override { values[name] = v; }
    void Set(const char* name, unsigned int v) override { values[name] = v; }
    void Set(const char* name, int v) override { values[name] = v; }
    void Set(const char* name, ID3D11Resource* v) override { values[name] = static_cast<void*>(v); }
    void Set(const char* name, ID3D12Resource* v) override { values[name] = static_cast<void*>(v); }
    void Set(const char* name, void* v) override { values[name] = v; }
    NVSDK_NGX_Result Get(const char* n, unsigned long long* v) const override { return Number(n, v); }
    NVSDK_NGX_Result Get(const char* n, float* v) const override { return Number(n, v); }
    NVSDK_NGX_Result Get(const char* n, double* v) const override { return Number(n, v); }
    NVSDK_NGX_Result Get(const char* n, unsigned int* v) const override { return Number(n, v); }
    NVSDK_NGX_Result Get(const char* n, int* v) const override { return Number(n, v); }
    NVSDK_NGX_Result Get(const char* n, ID3D11Resource** v) const override { return Pointer(n, v); }
    NVSDK_NGX_Result Get(const char* n, ID3D12Resource** v) const override { return Pointer(n, v); }
    NVSDK_NGX_Result Get(const char* n, void** v) const override { return Pointer(n, v); }
    void Reset() override { values.clear(); }
};

using Init = long (*)(unsigned long long, const wchar_t*, void*, int, const void*);
using Create = long (*)(void*, int, void*, void**);
using Evaluate = long (*)(void*, void*, void*, void*);
using Release = long (*)(void*);
using InitCall = long (*)(Init, unsigned long long, const wchar_t*, void*, int, const void*);
using CreateCall = long (*)(Create, void*, int, void*, void**);
using EvaluateCall = long (*)(Evaluate, void*, void*, void*, void*);
using ReleaseCall = long (*)(Release, void*);

// Protect the game if an imported experimental runtime faults during a call.
template<class Function, class... Args>
unsigned int CallNr(Function function, Args... args) {
    __try { return static_cast<unsigned int>(function(args...)); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        Log("NR runtime exception=%08X", GetExceptionCode());
        return FailedNgx;
    }
}

struct Plane {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D12Resource> shared;

    HRESULT CreateShared(ID3D11Device* d11, ID3D12Device* d12, UINT w, UINT h,
                         DXGI_FORMAT format, UINT bindings) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.Format = format;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.BindFlags = bindings;
        desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
        HRESULT hr = d11->CreateTexture2D(&desc, nullptr, &texture);
        if (FAILED(hr)) return hr;
        ComPtr<IDXGIResource1> resource;
        if (FAILED(hr = texture.As(&resource))) return hr;
        Handle handle;
        if (FAILED(hr = resource->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &handle.value))) return hr;
        if (FAILED(hr = d12->OpenSharedHandle(handle.value, IID_PPV_ARGS(&shared)))) return hr;
        if ((bindings & D3D11_BIND_RENDER_TARGET) &&
            FAILED(hr = d11->CreateRenderTargetView(texture.Get(), nullptr, &rtv))) return hr;
        if (bindings & D3D11_BIND_SHADER_RESOURCE)
            hr = d11->CreateShaderResourceView(texture.Get(), nullptr, &srv);
        return hr;
    }
};

D3D12_RESOURCE_BARRIER Transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                                  D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
    return barrier;
}

bool ExternalNeuralAddonActive() {
    constexpr const wchar_t* modules[] = {L"dlss5-bridge.addon64", L"dlss5-dx11-bridge.addon64",
        L"dlss5-feed.addon64", L"renodx-dlss5-4.5.addon64", L"renodx-dlss5.addon64",
        L"dlss5-nr.addon64", L"renodx-dlss.addon64", L"AeonSR.addon64"};
    for (const auto* name : modules)
        if (GetModuleHandleW(name)) return true;
    return false;
}
}

struct NeuralRendering::Session {
    HMODULE runtime = nullptr, shim = nullptr;
    Init init = nullptr;
    Create create = nullptr;
    Evaluate evaluate = nullptr;
    Release release = nullptr, shutdown = nullptr;
    InitCall viaInit = nullptr;
    CreateCall viaCreate = nullptr;
    EvaluateCall viaEvaluate = nullptr;
    ReleaseCall viaRelease = nullptr, viaShutdown = nullptr;
    bool initialized = false, uncertainSubmission = false;
    void* feature = nullptr;
    UINT width = 0, height = 0;
    NeuralParameters params;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D11Fence> fence11;
    ComPtr<ID3D12Fence> fence12;
    struct Frame {
        ComPtr<ID3D12CommandAllocator> allocator;
        UINT64 fence = 0;
    };
    std::array<Frame, 3> slots;
    size_t nextSlot = 0;
    UINT64 signal = 0, submitted = 0;
    Handle event;
    Plane color, depth, motion, output;
    struct Sample {
        ComPtr<ID3D11Query> disjoint;
        std::array<ComPtr<ID3D11Query>, 4> timestamps;
        UINT width = 0, height = 0;
        UINT64 fence = 0;
        bool pending = false, composed = false;
    };
    std::array<Sample, 4> samples;
    ComPtr<ID3D12QueryHeap> profileHeap;
    ComPtr<ID3D12Resource> profileReadback;
    UINT64 timestampFrequency = 0;
    int activeSample = -1;
    unsigned int profileTick = 0;
    bool profileFailed = false;

    HRESULT CreateProfiling(ID3D11DeviceContext* context) {
        HRESULT hr = queue->GetTimestampFrequency(&timestampFrequency);
        if (FAILED(hr) || !timestampFrequency) return FAILED(hr) ? hr : E_FAIL;
        D3D12_QUERY_HEAP_DESC queryDesc{};
        queryDesc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        queryDesc.Count = UINT(samples.size()) * 2;
        hr = device->CreateQueryHeap(&queryDesc, IID_PPV_ARGS(&profileHeap));
        if (FAILED(hr)) return hr;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = queryDesc.Count * sizeof(UINT64);
        buffer.Height = buffer.SampleDesc.Count = 1;
        buffer.DepthOrArraySize = buffer.MipLevels = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
                                             nullptr, IID_PPV_ARGS(&profileReadback));
        if (FAILED(hr)) return hr;
        ComPtr<ID3D11Device> gameDevice;
        context->GetDevice(&gameDevice);
        for (auto& sample : samples) {
            D3D11_QUERY_DESC desc{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
            if (FAILED(hr = gameDevice->CreateQuery(&desc, &sample.disjoint))) return hr;
            desc.Query = D3D11_QUERY_TIMESTAMP;
            for (auto& timestamp : sample.timestamps)
                if (FAILED(hr = gameDevice->CreateQuery(&desc, &timestamp))) return hr;
        }
        return S_OK;
    }

    void ReadProfile(ID3D11DeviceContext* context, UINT index) {
        auto& sample = samples[index];
        if (!sample.pending) return;
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
        constexpr UINT noFlush = D3D11_ASYNC_GETDATA_DONOTFLUSH;
        if (context->GetData(sample.disjoint.Get(), &clock, sizeof(clock), noFlush) != S_OK) return;
        if (!sample.composed || clock.Disjoint || !clock.Frequency) { sample.pending = false; return; }
        if (fence12->GetCompletedValue() < sample.fence) return;

        UINT64 times[4]{};
        for (size_t i = 0; i < sample.timestamps.size(); ++i)
            if (context->GetData(sample.timestamps[i].Get(), &times[i], sizeof(times[i]), noFlush) != S_OK) return;

        sample.pending = false;
        const size_t offset = index * 2 * sizeof(UINT64);
        const D3D12_RANGE read{offset, offset + 2 * sizeof(UINT64)}, noWrite{0, 0};
        void* mapped = nullptr;
        if (FAILED(profileReadback->Map(0, &read, &mapped))) return;
        const auto* nr = static_cast<const UINT64*>(mapped) + index * 2;
        const double inference = nr[1] >= nr[0] ? 1000.0 * (nr[1] - nr[0]) / timestampFrequency : -1.;
        profileReadback->Unmap(0, &noWrite);
        if (inference < 0. || times[0] > times[1] || times[1] > times[2] || times[2] > times[3]) return;
        const auto ms = [&](UINT64 ticks) { return 1000.0 * ticks / clock.Frequency; };
        const auto bridgeAndInference = ms(times[2] - times[1]);
        // This interval also includes submission and scheduling between the timestamp pairs.
        Log("NR GPU extent=%ux%u prep_ms=%.3f bridge_plus_nr_ms=%.3f inference_ms=%.3f compose_ms=%.3f total_ms=%.3f",
            sample.width, sample.height, ms(times[1] - times[0]), bridgeAndInference, inference,
            ms(times[3] - times[2]), ms(times[3] - times[0]));
    }

    void BeginProfile(ID3D11DeviceContext* context) {
        if (profileFailed) return;
        if (!profileHeap) {
            const auto hr = CreateProfiling(context);
            if (FAILED(hr)) {
                profileFailed = true;
                Log("NR GPU timers unavailable=%08X", static_cast<unsigned int>(hr));
                return;
            }
        }
        for (UINT i = 0; i < samples.size(); ++i) ReadProfile(context, i);
        if (++profileTick % 8 != 0) return;
        for (UINT i = 0; i < samples.size(); ++i) {
            auto& sample = samples[i];
            if (sample.pending) continue;
            activeSample = int(i);
            sample.width = width;
            sample.height = height;
            sample.fence = 0;
            context->Begin(sample.disjoint.Get());
            MarkProfile(context, 0);
            break;
        }
    }

    void MarkProfile(ID3D11DeviceContext* context, size_t marker) {
        if (activeSample >= 0) context->End(samples[activeSample].timestamps[marker].Get());
    }

    void FinishProfile(ID3D11DeviceContext* context, bool composed) {
        if (activeSample < 0) return;
        auto& sample = samples[activeSample];
        if (composed) MarkProfile(context, 3);
        context->End(sample.disjoint.Get());
        sample.composed = composed && sample.fence != 0;
        sample.pending = true;
        activeSample = -1;
    }

    bool GpuIdle() const {
        if (!submitted) return !uncertainSubmission;
        const auto completed = fence12->GetCompletedValue();
        return !uncertainSubmission && completed != UINT64_MAX && completed >= submitted;
    }

    bool WaitForGpu(DWORD timeout) {
        if (GpuIdle()) return true;
        if (uncertainSubmission || !submitted || !event ||
            FAILED(fence12->SetEventOnCompletion(submitted, event.value))) return false;
        return WaitForSingleObject(event.value, timeout) == WAIT_OBJECT_0 && GpuIdle();
    }

    HRESULT InitDevice(ID3D11Device* gameDevice) {
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<ID3D11Device5> gameDevice5;
        HRESULT hr = gameDevice->QueryInterface(IID_PPV_ARGS(&dxgi));
        if (FAILED(hr)) return hr;
        if (FAILED(hr = dxgi->GetAdapter(&adapter))) return hr;
        if (FAILED(hr = gameDevice->QueryInterface(IID_PPV_ARGS(&gameDevice5)))) return hr;
        if (FAILED(hr = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) return hr;
        D3D12_COMMAND_QUEUE_DESC desc{};
        if (FAILED(hr = device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)))) return hr;
        if (FAILED(hr = gameDevice5->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&fence11)))) return hr;
        Handle handle;
        if (FAILED(hr = fence11->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &handle.value))) return hr;
        if (FAILED(hr = device->OpenSharedHandle(handle.value, IID_PPV_ARGS(&fence12)))) return hr;
        event.value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!event) return HRESULT_FROM_WIN32(GetLastError());
        for (auto& slot : slots)
            if (FAILED(hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                           IID_PPV_ARGS(&slot.allocator)))) return hr;
        if (FAILED(hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slots[0].allocator.Get(),
                                                  nullptr, IID_PPV_ARGS(&list)))) return hr;
        return list->Close();
    }

    unsigned int Load(unsigned int& failureCode) {
        std::wstring path = ModDirectory() + L"\\nr-runtime\\nvngx_dlssnr.dll";
        Handle file{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr)};
        if (!file) {
            const auto error = GetLastError();
            if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
                failureCode = 3;
                Log("NR runtime is missing; import nvngx_dlssnr.dll into the mod's nr-runtime directory");
            }
            return HRESULT_FROM_WIN32(error);
        }
        const auto* verified = FindVerifiedRuntime(file.value);
        if (!verified) {
            failureCode = 4;
            Log("NR runtime SHA-256 does not match a tested build");
            return static_cast<unsigned int>(E_INVALIDARG);
        }
        const auto& hash = verified->sha256;
        Log("NR runtime verified: %s (SHA-256 %02X%02X%02X%02X%02X%02X...)", verified->version,
            hash[0], hash[1], hash[2], hash[3], hash[4], hash[5]);
        constexpr DWORD search = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32 |
                                 LOAD_LIBRARY_SEARCH_APPLICATION_DIR;
        runtime = LoadLibraryExW(path.c_str(), nullptr, search);
        if (!runtime) return HRESULT_FROM_WIN32(GetLastError());
        shim = LoadLibraryExW((ModDirectory() + L"\\nr-shim\\nvngx.dll").c_str(), nullptr, search);
        if (!shim) return HRESULT_FROM_WIN32(GetLastError());
        init = reinterpret_cast<Init>(GetProcAddress(runtime, "NVSDK_NGX_D3D12_Init_Ext"));
        create = reinterpret_cast<Create>(GetProcAddress(runtime, "NVSDK_NGX_D3D12_CreateFeature"));
        evaluate = reinterpret_cast<Evaluate>(GetProcAddress(runtime, "NVSDK_NGX_D3D12_EvaluateFeature"));
        release = reinterpret_cast<Release>(GetProcAddress(runtime, "NVSDK_NGX_D3D12_ReleaseFeature"));
        shutdown = reinterpret_cast<Release>(GetProcAddress(runtime, "NVSDK_NGX_D3D12_Shutdown1"));
        viaInit = reinterpret_cast<InitCall>(GetProcAddress(shim, "AeonNgxInit"));
        viaCreate = reinterpret_cast<CreateCall>(GetProcAddress(shim, "AeonNgxCreate"));
        viaEvaluate = reinterpret_cast<EvaluateCall>(GetProcAddress(shim, "AeonNgxEvaluate"));
        viaRelease = reinterpret_cast<ReleaseCall>(GetProcAddress(shim, "AeonNgxRelease"));
        viaShutdown = reinterpret_cast<ReleaseCall>(GetProcAddress(shim, "AeonNgxShutdown"));
        if (!init || !create || !evaluate || !release || !shutdown || !viaInit || !viaCreate ||
            !viaEvaluate || !viaRelease || !viaShutdown) return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);

        const auto cache = ModDirectory() + L"\\nr-cache";
        CreateDirectoryW(cache.c_str(), nullptr);
        const auto result = CallNr(viaInit, init, 231313132ull, cache.c_str(), device.Get(),
                                   int(NVSDK_NGX_Version_API), nullptr);
        initialized = result == NVSDK_NGX_Result_Success;
        Log("NR runtime init=%08X (private D3D12 device)", result);
        return result;
    }

    void SetCommonParameters(bool reset, unsigned int style) {
        params.Set("DLSSNR.Width", width);
        params.Set("DLSSNR.Height", height);
        params.Set("DLSSNR.ScalingRatio", 1.f);
        params.Set("DLSSNR.Style", style);
        params.Set("DLSSNR.Hint.Render.Preset", 1u);
        params.Set("DLSSNR.Enabled", 1);
        params.Set("DLSSNR.Reset", reset ? 1 : 0);
        params.Set(NVSDK_NGX_Parameter_CreationNodeMask, 1u);
        params.Set(NVSDK_NGX_Parameter_VisibilityNodeMask, 1u);
    }

    HRESULT Begin(Frame& slot) {
        HRESULT hr = slot.allocator->Reset();
        if (SUCCEEDED(hr)) hr = list->Reset(slot.allocator.Get(), nullptr);
        return hr;
    }

    HRESULT Submit(Frame& slot) {
        HRESULT hr = list->Close();
        if (FAILED(hr)) return hr;
        ID3D12CommandList* lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        hr = queue->Signal(fence12.Get(), ++signal);
        if (FAILED(hr)) uncertainSubmission = true;
        else submitted = slot.fence = signal;
        return hr;
    }

    unsigned int CreateFeature(ID3D11Device* d11, UINT w, UINT h, unsigned int style) {
        if (feature) {
            CallNr(viaRelease, release, feature);
            feature = nullptr;
        }
        color = {}; depth = {}; motion = {}; output = {};
        constexpr UINT read = D3D11_BIND_SHADER_RESOURCE;
        constexpr UINT write = D3D11_BIND_RENDER_TARGET;
        constexpr UINT uav = D3D11_BIND_UNORDERED_ACCESS;
        HRESULT hr = color.CreateShared(d11, device.Get(), w, h, DXGI_FORMAT_R16G16B16A16_FLOAT, read | write | uav);
        if (SUCCEEDED(hr)) hr = depth.CreateShared(d11, device.Get(), w, h, DXGI_FORMAT_R32_FLOAT, read | write);
        if (SUCCEEDED(hr)) hr = motion.CreateShared(d11, device.Get(), w, h, DXGI_FORMAT_R16G16_FLOAT, read | write);
        if (SUCCEEDED(hr)) hr = output.CreateShared(d11, device.Get(), w, h, DXGI_FORMAT_R16G16B16A16_FLOAT, read | uav);
        if (FAILED(hr)) {
            Log("NR shared texture creation failed=%08X", static_cast<unsigned int>(hr));
            return hr;
        }
        width = w;
        height = h;
        params.Reset();
        SetCommonParameters(true, style);
        if (FAILED(hr = Begin(slots[0]))) return hr;
        // In the feature-specific DLSS-NR runtime, 1 selects the neural feature.
        const auto result = CallNr(viaCreate, create, list.Get(), 1, &params, &feature);
        if (result != NVSDK_NGX_Result_Success || !feature) {
            list->Close();
            return result == NVSDK_NGX_Result_Success ? FailedNgx : result;
        }
        if (FAILED(hr = Submit(slots[0]))) return hr;
        if (!WaitForGpu(5000)) return HRESULT_FROM_WIN32(WAIT_TIMEOUT);
        Log("NR feature ready: processing extent=%ux%u (DX11/DX12 shared color, depth and motion)", w, h);
        return NVSDK_NGX_Result_Success;
    }

    unsigned int EvaluateFrame(ID3D11DeviceContext* context, ID3D11Texture2D* vectors, bool reset,
                               const NeuralTuning& tuning) {
        auto& slot = slots[nextSlot];
        const auto completed = fence12->GetCompletedValue();
        if (completed == UINT64_MAX) return static_cast<unsigned int>(DXGI_ERROR_DEVICE_REMOVED);
        if (completed < slot.fence) return FrameBusy;
        ComPtr<ID3D11DeviceContext4> ctx4;
        HRESULT hr = context->QueryInterface(IID_PPV_ARGS(&ctx4));
        if (FAILED(hr)) return hr;
        if (FAILED(hr = Begin(slot))) return hr;
        // Record before making either GPU queue wait on the other queue.
        constexpr auto read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        constexpr auto common = D3D12_RESOURCE_STATE_COMMON;
        constexpr auto uav = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        D3D12_RESOURCE_BARRIER acquire[] = {Transition(color.shared.Get(), common, read),
            Transition(depth.shared.Get(), common, read), Transition(motion.shared.Get(), common, read),
            Transition(output.shared.Get(), common, uav)};
        list->ResourceBarrier(UINT(std::size(acquire)), acquire);
        SetCommonParameters(reset, tuning.style);
        params.Set("DLSSNR.Color", color.shared.Get());
        params.Set("DLSSNR.Output", output.shared.Get());
        params.Set("DLSSNR.Depth", depth.shared.Get());
        params.Set("DLSSNR.MVec", motion.shared.Get());
        params.Set("DLSSNR.MVecScaleX", 1.f);
        params.Set("DLSSNR.MVecScaleY", 1.f);
        params.Set("DLSSNR.DepthInverted", 0);
        params.Set("DLSSNR.Intensity", tuning.intensity / 100.f);
        params.Set("DLSSNR.LocalStructureStrength", tuning.localStructure / 100.f);
        params.Set("DLSSNR.LocalToneStrength", tuning.localTone / 100.f);
        params.Set("DLSSNR.SkinStructureStrength", tuning.skinStructure / 100.f);
        const UINT query = activeSample >= 0 ? UINT(activeSample) * 2 : 0;
        if (activeSample >= 0) list->EndQuery(profileHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, query);
        const auto result = CallNr(viaEvaluate, evaluate, list.Get(), feature, &params, nullptr);
        if (result != NVSDK_NGX_Result_Success) { list->Close(); return result; }
        if (activeSample >= 0) {
            list->EndQuery(profileHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, query + 1);
            list->ResolveQueryData(profileHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, query, 2,
                                   profileReadback.Get(), query * sizeof(UINT64));
        }
        for (auto& barrier : acquire)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(UINT(std::size(acquire)), acquire);

        if (vectors) context->CopyResource(motion.texture.Get(), vectors);
        MarkProfile(context, 1);
        if (FAILED(hr = ctx4->Signal(fence11.Get(), ++signal))) { list->Close(); return hr; }
        context->Flush();
        if (FAILED(hr = queue->Wait(fence12.Get(), signal))) { list->Close(); return hr; }
        if (FAILED(hr = Submit(slot))) return hr;
        if (FAILED(hr = ctx4->Wait(fence11.Get(), submitted))) return hr;
        if (activeSample >= 0) samples[activeSample].fence = submitted;
        MarkProfile(context, 2);
        nextSlot = (nextSlot + 1) % slots.size();
        return NVSDK_NGX_Result_Success;
    }

    ~Session() {
        if (feature) CallNr(viaRelease, release, feature);
        if (initialized) CallNr(viaShutdown, shutdown, device.Get());
        if (shim) FreeLibrary(shim);
        if (runtime) FreeLibrary(runtime);
    }
};

NeuralRendering::NeuralRendering() = default;
NeuralRendering::~NeuralRendering() { Shutdown(); }

bool NeuralRendering::SetTuning(const NeuralTuning& next) {
    if (tuning.intensity == next.intensity && tuning.localTone == next.localTone &&
        tuning.localStructure == next.localStructure && tuning.skinStructure == next.skinStructure &&
        tuning.style == next.style)
        return false;
    tuning = next;
    ResetHistory();
    Log("NR tuning intensity=%d tone=%d structure=%d skin=%d style=%u", tuning.intensity,
            tuning.localTone, tuning.localStructure, tuning.skinStructure, tuning.style);
    return true;
}

bool NeuralRendering::Fail(const char* step, unsigned int result, unsigned int code) {
    Log("NR %s failed=%08X; using DLAA for the rest of this session", step, result);
    unavailable = true;
    statusCode = code;
    if (session && session->GpuIdle()) session.reset();
    return false;
}

bool NeuralRendering::Prepare(ID3D11Device* device, UINT width, UINT height) {
    if (unavailable) return false;
    if (!session) {
        if (ExternalNeuralAddonActive()) return Fail("external neural add-on already loaded", static_cast<unsigned int>(E_ABORT), 5);
        session = std::make_unique<Session>();
        const auto hr = session->InitDevice(device);
        if (FAILED(hr)) return Fail("D3D12 device or shared fence", hr);
        unsigned int failureCode = 6;
        const auto result = session->Load(failureCode);
        if (result != NVSDK_NGX_Result_Success) return Fail("runtime initialization", result, failureCode);
    }
    if (session->feature && session->width == width && session->height == height) return true;
    if (!session->GpuIdle()) return false;
    const auto result = session->CreateFeature(device, width, height, tuning.style);
    if (result != NVSDK_NGX_Result_Success) return Fail("feature creation", result);
    resetHistory = true;
    return true;
}

ID3D11RenderTargetView* NeuralRendering::ColorTarget() const { return session->color.rtv.Get(); }
ID3D11RenderTargetView* NeuralRendering::DepthTarget() const { return session->depth.rtv.Get(); }
ID3D11RenderTargetView* NeuralRendering::MotionTarget() const { return session->motion.rtv.Get(); }

void NeuralRendering::BeginProfile(ID3D11DeviceContext* context) {
    if (profiling && session) session->BeginProfile(context);
}

void NeuralRendering::EndProfile(ID3D11DeviceContext* context, bool composed) {
    if (session) session->FinishProfile(context, composed);
}

ID3D11ShaderResourceView* NeuralRendering::Run(ID3D11DeviceContext* context, ID3D11Texture2D* motion, bool reset) {
    resetHistory |= reset;
    const auto result = session->EvaluateFrame(context, motion, resetHistory, tuning);
    if (result != NVSDK_NGX_Result_Success) {
        session->FinishProfile(context, false);
        if (result == FrameBusy) resetHistory = true;
        else Fail("frame evaluation", result);
        return nullptr;
    }
    resetHistory = false;
    if (++frames == 1 || frames % 120 == 0)
        Log("NR successful frames=%llu; scene processed before the game's UI", static_cast<unsigned long long>(frames));
    return session->output.srv.Get();
}

void NeuralRendering::Shutdown() {
    if (!session) return;
    if (session->WaitForGpu(2000)) session.reset();
    else {
        // Keep the runtime and its resources alive until process exit in case work is still on the GPU.
        Log("NR GPU did not drain during shutdown; retaining the private session until process exit");
        (void)session.release();
    }
}
