#pragma once

#include "common.hpp"
#include <cmath>
#include <cstring>

struct ColorGrade {
    // Four floats per row to match the HLSL constant buffer.
    struct Parameters {
        float primary[4];   // Exposure multiplier, contrast, gamma exponent, mix
        float balance[4];   // RGB white balance
        float levels[4];    // Highlights, shadows, whites, blacks
        float chroma[4];    // Saturation, vibrance, cosine and sine of hue rotation
        float lift[4];
        float midtone[4];
        float gain[4];
    } values{};
    bool active = false;

    // Ordered identically in the panel's versioned preview message.
    enum Field { Enabled, Mix, Exposure, Temperature, Tint, Contrast, Gamma, Highlights,
        Shadows, Whites, Blacks, Vibrance, Saturation, Hue, LiftRed, LiftGreen, LiftBlue,
        GammaRed, GammaGreen, GammaBlue, GainRed, GainGreen, GainBlue, Count };

    bool Read() {
        static constexpr const wchar_t* keys[Count] = {
            L"Enabled", L"Mix", L"Exposure", L"Temperature", L"Tint", L"Contrast", L"Gamma",
            L"Highlights", L"Shadows", L"Whites", L"Blacks", L"Vibrance", L"Saturation", L"Hue",
            L"LiftRed", L"LiftGreen", L"LiftBlue", L"GammaRed", L"GammaGreen", L"GammaBlue",
            L"GainRed", L"GainGreen", L"GainBlue"
        };
        const auto path = ModDirectory() + L"\\\\color.ini";
        int inputs[Count]{};
        for (int i = 0; i < Count; ++i) {
            const int fallback = i == Mix ? 100 : i == Temperature ? 6500 : 0;
            inputs[i] = static_cast<int>(GetPrivateProfileIntW(L"Color", keys[i], fallback, path.c_str()));
        }
        return Set(inputs);
    }

    bool Set(const int* inputs) {
        const auto percent = [&](int field) { return std::clamp(inputs[field], -100, 100) * .01f; };

        Parameters next{};
        const int temperature = std::clamp(inputs[Temperature], 2000, 12000);
        const float warm = std::log2(6500.f / temperature) /
            (temperature <= 6500 ? std::log2(6500.f / 2000.f) : std::log2(12000.f / 6500.f));
        const float tint = percent(Tint);
        next.balance[0] = std::exp2(.52f * warm + .22f * tint);
        next.balance[1] = std::exp2(-.28f * tint);
        next.balance[2] = std::exp2(-.52f * warm + .22f * tint);
        const float whiteLuma = .2126f * next.balance[0] + .7152f * next.balance[1] + .0722f * next.balance[2];
        for (int i = 0; i < 3; ++i) next.balance[i] /= whiteLuma;

        next.primary[0] = std::exp2(std::clamp(inputs[Exposure], -500, 500) * .01f);
        next.primary[1] = std::exp2(percent(Contrast));
        next.primary[2] = std::exp2(-percent(Gamma));
        next.primary[3] = std::clamp(inputs[Mix], 0, 100) * .01f;
        next.levels[0] = percent(Highlights);
        next.levels[1] = percent(Shadows);
        next.levels[2] = percent(Whites);
        next.levels[3] = percent(Blacks);
        next.chroma[0] = 1.f + percent(Saturation);
        next.chroma[1] = percent(Vibrance);
        const auto hue = std::clamp(inputs[Hue], -180, 180) * .0174532925199433f;
        next.chroma[2] = std::cos(hue);
        next.chroma[3] = std::sin(hue);

        bool channels = false;
        for (int i = 0; i < 3; ++i) {
            next.lift[i] = percent(LiftRed + i) * .2f;
            next.midtone[i] = std::exp2(-percent(GammaRed + i));
            next.gain[i] = std::exp2(percent(GainRed + i));
            channels |= next.lift[i] != 0.f || next.midtone[i] != 1.f || next.gain[i] != 1.f;
        }

        const bool neutral = next.primary[0] == 1.f && next.primary[1] == 1.f && next.primary[2] == 1.f &&
            temperature == 6500 && tint == 0.f && next.levels[0] == 0.f && next.levels[1] == 0.f &&
            next.levels[2] == 0.f && next.levels[3] == 0.f && next.chroma[0] == 1.f &&
            next.chroma[1] == 0.f && hue == 0.f && !channels;
        const bool enabled = std::clamp(inputs[Enabled], 0, 1) != 0 && next.primary[3] > 0.f && !neutral;
        const bool changed = active != enabled || (enabled && std::memcmp(&values, &next, sizeof(next)) != 0);
        values = next;
        active = enabled;
        return changed;
    }
};

inline constexpr const char* colorGradeCode = R"(
cbuffer GradeParameters : register(b1) {
 float4 GradePrimary, GradeBalance, GradeLevels, GradeChroma;
 float4 GradeLift, GradeGamma, GradeGain;
};

float3 ToLinear(float3 rgb) {
 return lerp(rgb / 12.92, pow((rgb + 0.055) / 1.055, 2.4), step(0.04045, rgb));
}
float3 ToDisplay(float3 rgb) {
 return lerp(rgb * 12.92, 1.055 * pow(rgb, 1.0 / 2.4) - 0.055, step(0.0031308, rgb));
}
float4 Grade(float4 color) {
 const float3 lumaWeights = float3(.2126, .7152, .0722);
 float3 linearColor = ToLinear(max(0, color.rgb)) * GradeBalance.rgb * GradePrimary.x;
 float3 rgb = ToDisplay(linearColor);
 float luma = dot(rgb, lumaWeights);
 float shade = saturate(luma);
 // Tonal adjustments use the same weights for each channel to retain hue.
 float bias = GradeLevels.x * smoothstep(.46, .91, shade) * .22
            + GradeLevels.y * (1 - smoothstep(.04, .54, shade)) * .22
            + GradeLevels.z * smoothstep(.70, 1, shade) * .24
            + GradeLevels.w * (1 - smoothstep(0, .30, shade)) * .24;
 rgb = (rgb - .5) * GradePrimary.y + .5 + bias;
 rgb += GradeLift.rgb * (1 - saturate(rgb));
 rgb = pow(max(0, rgb), GradePrimary.z * GradeGamma.rgb) * GradeGain.rgb;
 luma = dot(rgb, lumaWeights);
 if (GradeChroma.z != 1 || GradeChroma.w != 0) {
     // Rotate the chroma in the RGB neutral-axis plane, then restore luma.
     float3 axis = float3(.577350269, .577350269, .577350269);
     float3 chroma = rgb - dot(rgb, axis) * axis;
     rgb = dot(rgb, axis) * axis + chroma * GradeChroma.z + cross(axis, chroma) * GradeChroma.w;
     rgb += luma - dot(rgb, lumaWeights);
 }
 float peak = max(rgb.r, max(rgb.g, rgb.b)), trough = min(rgb.r, min(rgb.g, rgb.b));
 float chromaAmount = saturate((peak - trough) / max(peak, .001));
 float saturation = max(0, GradeChroma.x + GradeChroma.y * (1 - chromaAmount));
 rgb = lerp(luma.xxx, rgb, saturation);
 return float4(lerp(color.rgb, saturate(rgb), GradePrimary.w), color.a);
}
float4 GradeHeldPS(V v) : SV_Target {
 int2 p=int2(v.p.xy);
 return MatchesFrozenScene(p)?Grade(Neural.SampleLevel(LinearClamp,v.uv,0)):Source.Load(int3(p,0));
}
float4 GradeOnlyPS(V v) : SV_Target { return Grade(Source.Load(int3(v.p.xy, 0))); }
float4 GradeComposePS(V v) : SV_Target {
 int3 p = int3(v.p.xy, 0);
 return lerp(Source.Load(p), Grade(Neural.Load(p)), Mask.Load(p));
}
float4 GradeComposeScaledPS(V v) : SV_Target {
 int3 p = int3(v.p.xy, 0);
 return lerp(Source.Load(p), Grade(Neural.SampleLevel(LinearClamp, v.uv, 0)), Mask.Load(p));
}
)";
