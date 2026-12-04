#pragma once
#include "common.hpp"
#include <memory>

struct NeuralTuning {
    int intensity = 100;
    int localTone = 100;
    int localStructure = 100;
    int skinStructure = -100;
    unsigned int style = 2;
};

class NeuralRendering {
    struct Session;
    std::unique_ptr<Session> session;
    bool unavailable = false;
    unsigned int statusCode = 6;
    bool resetHistory = true;
    bool profiling = false;
    uint64_t frames = 0;
    NeuralTuning tuning;

    bool Fail(const char* step, unsigned int result, unsigned int code = 6);
public:
    NeuralRendering();
    ~NeuralRendering();

    NeuralRendering(const NeuralRendering&) = delete;
    NeuralRendering& operator=(const NeuralRendering&) = delete;

    bool Prepare(ID3D11Device* device, UINT width, UINT height);
    ID3D11RenderTargetView* ColorTarget() const;
    ID3D11RenderTargetView* DepthTarget() const;
    ID3D11RenderTargetView* MotionTarget() const;
    void BeginProfile(ID3D11DeviceContext* context);
    void EndProfile(ID3D11DeviceContext* context, bool composed);
    void SetProfiling(bool enabled) { profiling = enabled; }
    // Pass motion for an exact copy, or nullptr when the caller rendered the guides.
    ID3D11ShaderResourceView* Run(ID3D11DeviceContext* context, ID3D11Texture2D* motion, bool reset);
    bool SetTuning(const NeuralTuning& next);
    void ResetHistory() { resetHistory = true; }
    bool Unavailable() const { return unavailable; }
    unsigned int StatusCode() const { return statusCode; }
    uint64_t Frames() const { return frames; }
    void Shutdown();
};
