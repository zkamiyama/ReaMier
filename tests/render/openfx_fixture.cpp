// SPDX-License-Identifier: Unlicense
#include <ofxImageEffect.h>
#include <cstring>
#include <map>
#include <array>

static OfxHost* host;
static OfxPropertySuiteV1* props;
static OfxImageEffectSuiteV1* images;
static void connect_host(OfxHost* h) { host=h; }
static OfxStatus entry(const char* action,const void* instance,OfxPropertySetHandle in,OfxPropertySetHandle reply) {
    auto effect=(OfxImageEffectHandle)instance;
    if (!std::strcmp(action,kOfxActionLoad)) {
        props=(OfxPropertySuiteV1*)host->fetchSuite(host->host,kOfxPropertySuite,1);
        images=(OfxImageEffectSuiteV1*)host->fetchSuite(host->host,kOfxImageEffectSuite,1);
        return props && images ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    OfxPropertySetHandle p=nullptr;
    if (!std::strcmp(action,kOfxActionDescribe)) {
        images->getPropertySet(effect,&p);
        props->propSetInt(p,kOfxImageEffectPropTemporalClipAccess,0,1);
        props->propSetInt(p,kOfxImageEffectPropSupportsTiles,0,1);
        props->propSetString(p,kOfxPropLabel,0,"ReaMier test green");
        props->propSetString(p,kOfxImageEffectPropSupportedContexts,0,kOfxImageEffectContextFilter);
        props->propSetString(p,kOfxImageEffectPropSupportedPixelDepths,0,kOfxBitDepthByte);
        return kOfxStatOK;
    }
    if (!std::strcmp(action,kOfxImageEffectActionDescribeInContext)) {
        const char* names[]={"Source","Output"};
        for (auto name:names) {
            if (images->clipDefine(effect,name,&p)!=kOfxStatOK) return kOfxStatFailed;
            props->propSetInt(p,kOfxImageEffectPropSupportsTiles,0,1);
            props->propSetString(p,kOfxImageEffectPropSupportedComponents,0,kOfxImageComponentRGBA);
        }
        return kOfxStatOK;
    }
    if (!std::strcmp(action,kOfxImageEffectActionGetFramesNeeded)) {
        double t=0;
        props->propGetDouble(in,kOfxPropTime,0,&t);
        if (t<1) return kOfxStatReplyDefault;
        double times[]={t-1,t};
        return props->propSetDoubleN(reply,"OfxImageClipPropFrameRange_Source",2,times);
    }
    static thread_local std::map<const void*,std::array<double,4>> regions;
    auto roi=regions[instance].data();
    if (!std::strcmp(action,kOfxImageEffectActionGetRegionsOfInterest)) {
        props->propGetDoubleN(in,kOfxImageEffectPropRegionOfInterest,4,roi);
        return props->propSetDoubleN(reply,"OfxImageClipPropRoI_Source",4,roi);
    }
    if (!std::strcmp(action,kOfxImageEffectActionRender)) {
        OfxImageClipHandle out=nullptr;
        double time=0;
        props->propGetDouble(in,kOfxPropTime,0,&time);
        if (images->clipGetHandle(effect,"Output",&out,nullptr)!=kOfxStatOK ||
            images->clipGetImage(out,time,nullptr,&p)!=kOfxStatOK) return kOfxStatFailed;
        int bounds[4]{},stride=0;
        void* base=nullptr;
        props->propGetPointer(p,kOfxImagePropData,0,&base);
        props->propGetIntN(p,kOfxImagePropBounds,4,bounds);
        props->propGetInt(p,kOfxImagePropRowBytes,0,&stride);
        int window[4]{};
        props->propGetIntN(in,kOfxImageEffectPropRenderWindow,4,window);
        if (window[1]!=roi[1] || window[3]!=roi[3] || window[3]-window[1]>5)
            return kOfxStatFailed;
        OfxImageClipHandle source=nullptr;
        OfxPropertySetHandle old=nullptr;
        images->clipGetHandle(effect,"Source",&source,nullptr);
        if (images->clipGetImage(source,time+7,nullptr,&old)!=kOfxStatFailed) return kOfxStatFailed;
        void* prior=nullptr;
        int step=0,area[4]{};
        if (time>=1) {
            if (images->clipGetImage(source,time-1,nullptr,&old)!=kOfxStatOK) return kOfxStatFailed;
            props->propGetPointer(old,kOfxImagePropData,0,&prior);
            props->propGetInt(old,kOfxImagePropRowBytes,0,&step);
            props->propGetIntN(old,kOfxImagePropBounds,4,area);
            if (!prior || std::memcmp(area,window,sizeof area)) return kOfxStatFailed;
        }
        if (base) for (int y=window[1];y<window[3];++y) {
            auto row=static_cast<unsigned char*>(base)+y*stride;
            for (int x=0;x<bounds[2]-bounds[0];++x,row+=4) {
                if (prior) { std::memcpy(row,static_cast<unsigned char*>(prior)+(y-area[1])*step+4*(x-area[0]),4); continue; }
                row[0]=row[2]=0; row[1]=row[3]=255;
            }
        }
        if (old) images->clipReleaseImage(old);
        images->clipReleaseImage(p);
        return base ? kOfxStatOK : kOfxStatFailed;
    }
    if (!std::strcmp(action,kOfxActionCreateInstance)) return kOfxStatOK;
    return kOfxStatReplyDefault;
}
static OfxPlugin plugin{kOfxImageEffectPluginApi,1,"org.reamier.Green",1,0,connect_host,entry};
extern "C" __declspec(dllexport) int OfxGetNumberOfPlugins() { return 1; }
extern "C" __declspec(dllexport) OfxPlugin* OfxGetPlugin(int i) { return i==0 ? &plugin : nullptr; }
