// SPDX-License-Identifier: Unlicense
#include <ofxImageEffect.h>
#include <cstring>

static OfxHost* host;
static OfxPropertySuiteV1* props;
static OfxImageEffectSuiteV1* images;
static void connect_host(OfxHost* h) { host=h; }
static OfxStatus entry(const char* action,const void* instance,OfxPropertySetHandle in,OfxPropertySetHandle) {
    auto effect=(OfxImageEffectHandle)instance;
    if (!std::strcmp(action,kOfxActionLoad)) {
        props=(OfxPropertySuiteV1*)host->fetchSuite(host->host,kOfxPropertySuite,1);
        images=(OfxImageEffectSuiteV1*)host->fetchSuite(host->host,kOfxImageEffectSuite,1);
        return props && images ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    OfxPropertySetHandle p=nullptr;
    if (!std::strcmp(action,kOfxActionDescribe)) {
        images->getPropertySet(effect,&p);
        props->propSetString(p,kOfxPropLabel,0,"ReaMier test green");
        props->propSetString(p,kOfxImageEffectPropSupportedContexts,0,kOfxImageEffectContextFilter);
        props->propSetString(p,kOfxImageEffectPropSupportedPixelDepths,0,kOfxBitDepthByte);
        return kOfxStatOK;
    }
    if (!std::strcmp(action,kOfxImageEffectActionDescribeInContext)) {
        const char* names[]={"Source","Output"};
        for (auto name:names) {
            if (images->clipDefine(effect,name,&p)!=kOfxStatOK) return kOfxStatFailed;
            props->propSetString(p,kOfxImageEffectPropSupportedComponents,0,kOfxImageComponentRGBA);
        }
        return kOfxStatOK;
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
        if (base) for (int y=0;y<bounds[3]-bounds[1];++y) {
            auto row=static_cast<unsigned char*>(base)+y*stride;
            for (int x=0;x<bounds[2]-bounds[0];++x,row+=4) {
                row[0]=row[2]=0; row[1]=row[3]=255;
            }
        }
        images->clipReleaseImage(p);
        return base ? kOfxStatOK : kOfxStatFailed;
    }
    if (!std::strcmp(action,kOfxActionCreateInstance)) return kOfxStatOK;
    return kOfxStatReplyDefault;
}
static OfxPlugin plugin{kOfxImageEffectPluginApi,1,"org.reamier.Green",1,0,connect_host,entry};
extern "C" __declspec(dllexport) int OfxGetNumberOfPlugins() { return 1; }
extern "C" __declspec(dllexport) OfxPlugin* OfxGetPlugin(int i) { return i==0 ? &plugin : nullptr; }
