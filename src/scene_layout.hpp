#pragma once
#include "common.hpp"
#include <cmath>

// The depth pass, the window and the first sprite target can all have
// different extents. All offsets below are unjittered pixel coordinates.
struct SceneRect {
    UINT x=0,y=0,w=0,h=0;
    bool full(UINT width,UINT height) const {
        return !x && !y && w==width && h==height;
    }
    bool operator==(const SceneRect& b) const {
        return x==b.x && y==b.y && w==b.w && h==b.h;
    }
    static bool sameAspect(UINT w,UINT h,UINT a,UINT b) {
        // Allow integer raster rounding (including 1366x768).
        return std::abs(double(w)*b-double(h)*a)<=std::max(a,b);
    }
    static SceneRect fit(UINT width,UINT height,UINT a,UINT b) {
        if(sameAspect(width,height,a,b))return {0,0,width,height};
        UINT w=std::min(width,(height*a+b/2)/b);
        UINT h=std::min(height,(width*b+a/2)/a);
        return {(width-w)/2,(height-h)/2,w,h};
    }
};

struct SceneLayout {
    UINT texW=0,texH=0,samples=1,quality=0;
    SceneRect source,display;
    bool operator==(const SceneLayout& b) const {
        return texW==b.texW && texH==b.texH && samples==b.samples &&
               quality==b.quality && source==b.source && display==b.display;
    }
    bool remap() const {
        return samples>1 || display.x || display.y || !source.full(texW,texH) || texW!=display.w || texH!=display.h;
    }
    // Avoid shadow maps, bloom pyramids, atlases and arbitrary off-center draws.
    static bool candidate(const D3D11_VIEWPORT& vp,UINT sw,UINT sh) {
        if(!sw || !sh || vp.Width<640 || vp.Height<360 || vp.TopLeftX<0 || vp.TopLeftY<0)return false;
        const UINT w=UINT(vp.Width),h=UINT(vp.Height);
        if(vp.Width!=float(w)||vp.Height!=float(h))return false;
        if(w==sw && h==sh)return true;
        if(!SceneRect::sameAspect(w,h,16,9) && !SceneRect::sameAspect(w,h,sw,sh))return false;
        auto fit=SceneRect::fit(sw,sh,w,h);
        return w*3+3>=fit.w*2 && h*3+3>=fit.h*2 && w<=fit.w*2+2 && h<=fit.h*2+2;
    }
    bool init(const D3D11_VIEWPORT& vp,UINT sw,UINT sh,const D3D11_TEXTURE2D_DESC& td) {
        texW=td.Width;texH=td.Height;samples=td.SampleDesc.Count;quality=td.SampleDesc.Quality;
        source={UINT(std::round(vp.TopLeftX)),UINT(std::round(vp.TopLeftY)),UINT(vp.Width),UINT(vp.Height)};
        if(!source.full(texW,texH)){
            if(texW!=sw||texH!=sh||!SceneRect::sameAspect(source.w,source.h,16,9))return false;
            const auto fit=SceneRect::fit(texW,texH,source.w,source.h);
            if(!fit.w || !fit.h || fit.w!=source.w || fit.h!=source.h ||
               std::abs(float(fit.x)-vp.TopLeftX)>1 || std::abs(float(fit.y)-vp.TopLeftY)>1)return false;
        }
        if(std::abs(float(source.x)-vp.TopLeftX)>.001f||std::abs(float(source.y)-vp.TopLeftY)>.001f)return false;
        display=SceneRect::fit(sw,sh,source.w,source.h);
        if(texW==sw && texH==sh)display=source;
        return display.w>=640 && display.h>=360;
    }
    bool destination(UINT w,UINT h,UINT sw,UINT sh,SceneRect& rect) const {
        if(w==sw && h==sh)rect=display;
        else if(w==texW && h==texH)rect=source;
        else if(w==display.w && h==display.h)rect={0,0,w,h};
        else return false;
        return rect.w && rect.h;
    }
};

// With multiple depth passes keep one set of guide images per frame. Prefer
// the layout with the most depth draws in the preceding frame, never an atlas.
struct SceneVotes {
    struct Vote { SceneLayout layout; UINT draws=0; };
    Vote votes[8]{};
    UINT used=0;
    SceneLayout preferred{},selected{};
    bool accept(const SceneLayout& layout) {
        UINT i=0;
        for(;i<used;++i)if(votes[i].layout==layout)break;
        if(i==used && used<std::size(votes))votes[used++]={layout,0};
        if(i<used)++votes[i].draws;
        if(!selected.texW && (!preferred.texW || preferred==layout))selected=layout;
        return selected==layout;
    }
    void finish() {
        UINT best=0;
        preferred={};
        for(UINT i=0;i<used;++i)if(votes[i].draws>best){
            best=votes[i].draws;
            preferred=votes[i].layout;
        }
        used=0;selected={};
    }
};
