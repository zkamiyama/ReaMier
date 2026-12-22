// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer.hpp"
#include "reamier/viewer_perf.hpp"
#ifdef REAMIER_VIEWER_VK
#ifdef _WIN32
#include "../render/windows_loader.hpp"
#else
#define VK_USE_PLATFORM_XLIB_KHR
#endif
#include <vulkan/vulkan.h>
namespace rv {
#ifdef _WIN32
using namespace reamier::detail;
#endif
namespace {
void check(VkResult r){if(r!=VK_SUCCESS && r!=VK_SUBOPTIMAL_KHR) throw std::runtime_error("Vulkan presentation unavailable");}
// Resources live on the compositor worker and die before its private device.
struct Swap {
    Target t{};
    int w=0,h=0;
    VkInstance instance{};
    VkDevice d{};
    VkQueue queue{};
    VkSurfaceKHR surface{};
    VkSwapchainKHR chain{};
    VkCommandPool pool{};
    VkCommandBuffer cmd{};
    VkImage src{};
    VkDeviceMemory memory{};
    VkSemaphore ready{};
    VkFence transfer{};
    std::vector<VkImage> images;
    ~Swap(){
        if(d){
            vkQueueWaitIdle(queue);
            vkDestroySemaphore(d,ready,nullptr);
            vkDestroyFence(d,transfer,nullptr);
            vkDestroyCommandPool(d,pool,nullptr);
            vkDestroyImage(d,src,nullptr);
            vkFreeMemory(d,memory,nullptr);
            vkDestroySwapchainKHR(d,chain,nullptr);
        }
        if(surface) vkDestroySurfaceKHR(instance,surface,nullptr);
    }
    void init(Target target,reamier::VulkanPreview v,int width,int height){
        t=target;w=width;h=height;
        instance=VkInstance(v.instance);d=VkDevice(v.device);queue=VkQueue(v.queue);
        auto phy=VkPhysicalDevice(v.physical);
#ifdef _WIN32
        VkWin32SurfaceCreateInfoKHR win{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
        win.hinstance=HINSTANCE(t.platform);win.hwnd=HWND(t.canvas);
        check(vkCreateWin32SurfaceKHR(instance,&win,nullptr,&surface));
#else
        VkXlibSurfaceCreateInfoKHR win{VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR};
        win.dpy=static_cast<Display*>(t.platform);win.window=t.canvas;
        check(vkCreateXlibSurfaceKHR(instance,&win,nullptr,&surface));
#endif
        VkBool32 supported=0;
        check(vkGetPhysicalDeviceSurfaceSupportKHR(phy,v.family,surface,&supported));
        VkSurfaceCapabilitiesKHR cap{};
        check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phy,surface,&cap));
        if(!supported || !(cap.supportedUsageFlags&VK_IMAGE_USAGE_TRANSFER_DST_BIT) ||
            !(cap.supportedCompositeAlpha&VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)) throw std::runtime_error("surface capabilities");
        uint32_t count=0;
        check(vkGetPhysicalDeviceSurfaceFormatsKHR(phy,surface,&count,nullptr));
        std::vector<VkSurfaceFormatKHR> formats(count);
        check(vkGetPhysicalDeviceSurfaceFormatsKHR(phy,surface,&count,formats.data()));
        VkSwapchainCreateInfoKHR sc{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        sc.surface=surface;sc.minImageCount=cap.minImageCount+1;
        if(cap.maxImageCount) sc.minImageCount=std::min(sc.minImageCount,cap.maxImageCount);
        VkFormatProperties props{};
        for(auto f:formats) if((f.format==VK_FORMAT_B8G8R8A8_UNORM || f.format==VK_FORMAT_R8G8B8A8_UNORM)
                              && f.colorSpace==VK_COLOR_SPACE_SRGB_NONLINEAR_KHR){
            vkGetPhysicalDeviceFormatProperties(phy,f.format,&props);
            if(props.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT){sc.imageFormat=f.format;sc.imageColorSpace=f.colorSpace;break;}
        }
        vkGetPhysicalDeviceFormatProperties(phy,VK_FORMAT_R32G32B32A32_SFLOAT,&props);
        if(!sc.imageFormat || !(props.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_SRC_BIT))
            throw std::runtime_error("surface blit format");
        sc.imageExtent={uint32_t(t.w),uint32_t(t.h)};
        if(cap.currentExtent.width!=UINT32_MAX && (cap.currentExtent.width!=sc.imageExtent.width ||
            cap.currentExtent.height!=sc.imageExtent.height)) throw std::runtime_error("resizing");
        sc.imageArrayLayers=1;sc.imageUsage=VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        sc.preTransform=cap.currentTransform;sc.compositeAlpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        sc.presentMode=VK_PRESENT_MODE_FIFO_KHR;sc.clipped=VK_TRUE;
        check(vkCreateSwapchainKHR(d,&sc,nullptr,&chain));
        check(vkGetSwapchainImagesKHR(d,chain,&count,nullptr));images.resize(count);
        check(vkGetSwapchainImagesKHR(d,chain,&count,images.data()));
        VkImageCreateInfo ic{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ic.imageType=VK_IMAGE_TYPE_2D;ic.format=VK_FORMAT_R32G32B32A32_SFLOAT;
        ic.extent={uint32_t(w),uint32_t(h),1};ic.mipLevels=ic.arrayLayers=1;
        ic.samples=VK_SAMPLE_COUNT_1_BIT;ic.usage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        check(vkCreateImage(d,&ic,nullptr,&src));
        VkMemoryRequirements req{};vkGetImageMemoryRequirements(d,src,&req);
        VkPhysicalDeviceMemoryProperties mem{};vkGetPhysicalDeviceMemoryProperties(phy,&mem);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};alloc.allocationSize=req.size;
        uint32_t i=0;
        for(;i<mem.memoryTypeCount;i++) if((req.memoryTypeBits&(1u<<i)) &&
            (mem.memoryTypes[i].propertyFlags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))break;
        if(i==mem.memoryTypeCount) throw std::runtime_error("GPU memory");
        alloc.memoryTypeIndex=i;check(vkAllocateMemory(d,&alloc,nullptr,&memory));check(vkBindImageMemory(d,src,memory,0));
        VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pc.queueFamilyIndex=v.family;
        check(vkCreateCommandPool(d,&pc,nullptr,&pool));
        VkCommandBufferAllocateInfo ac{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ac.commandPool=pool;ac.commandBufferCount=1;
        check(vkAllocateCommandBuffers(d,&ac,&cmd));
        VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        check(vkCreateSemaphore(d,&sem,nullptr,&ready));
        VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        check(vkCreateFence(d,&fence,nullptr,&transfer));
    }
    bool draw(VkBuffer pixels,const Guide& guide,const std::optional<viewport::Plan>& plan,
              const PresentAdmission& admission){
        uint32_t index=0;
        check(vkAcquireNextImageKHR(d,chain,100000000,ready,VK_NULL_HANDLE,&index));
        auto dst=images.at(index);
        check(vkResetCommandPool(d,pool,0));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        check(vkBeginCommandBuffer(cmd,&begin));
        VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        auto barrier=[&](VkImage image,VkImageLayout from,VkImageLayout to,VkAccessFlags a,VkAccessFlags b){
            VkImageMemoryBarrier m{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            m.srcAccessMask=a;m.dstAccessMask=b;m.oldLayout=from;m.newLayout=to;
            m.srcQueueFamilyIndex=m.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
            m.image=image;m.subresourceRange=range;
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,nullptr,0,nullptr,1,&m);
        };
        VkMemoryBarrier visible{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        visible.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;visible.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&visible,0,nullptr,0,nullptr);
        constexpr auto write=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={uint32_t(w),uint32_t(h),1};
        if(!plan || plan->count){
            barrier(src,VK_IMAGE_LAYOUT_UNDEFINED,write,0,VK_ACCESS_TRANSFER_WRITE_BIT);
            vkCmdCopyBufferToImage(cmd,pixels,src,write,1,&copy);
            barrier(src,write,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT);
        }
        barrier(dst,VK_IMAGE_LAYOUT_UNDEFINED,write,0,VK_ACCESS_TRANSFER_WRITE_BIT);
        // Preserve the neutral GPU matte, but the experiment uses the same
        // #121417 border as the CPU transformed Viewer.
        VkClearColorValue bg{{.05f,.05f,.05f,1.f}};
        if(plan){bg.float32[0]=18.f/255;bg.float32[1]=20.f/255;bg.float32[2]=23.f/255;}
        vkCmdClearColorImage(cmd,dst,write,&bg,1,&range);
        barrier(dst,write,write,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);
        double scale=std::min(double(t.w)/w,double(t.h)/h);
        int dw=std::max(1,int(w*scale)),dh=std::max(1,int(h*scale)),x=(t.w-dw)/2,y=(t.h-dh)/2;
        VkImageBlit blit{};blit.srcSubresource=blit.dstSubresource=copy.imageSubresource;
        if(plan){
            reamier::perf::Scope recorded(reamier::perf::Stage::viewport_gpu);
            std::array<VkImageBlit,9> regions{};
            for(unsigned i=0;i<plan->count;++i){
                const auto& rect=plan->regions[i];auto& region=regions[i];
                region.srcSubresource=region.dstSubresource=copy.imageSubresource;
                region.srcOffsets[0]={rect.x.src0,rect.y.src0,0};
                region.srcOffsets[1]={rect.x.src1,rect.y.src1,1};
                region.dstOffsets[0]={rect.x.dst0,rect.y.dst0,0};
                region.dstOffsets[1]={rect.x.dst1,rect.y.dst1,1};
            }
            if(plan->count)vkCmdBlitImage(cmd,src,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,dst,write,
                                         plan->count,regions.data(),VK_FILTER_NEAREST);
        }else{
            blit.srcOffsets[1]={w,h,1};
            blit.dstOffsets[0]={x,y,0};blit.dstOffsets[1]={x+dw,y+dh,1};
            vkCmdBlitImage(cmd,src,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,dst,write,1,&blit,VK_FILTER_NEAREST);
        }
        // Reuse the transient presentation image after the frame blit.
        // The renderer buffer and working-space image remain untouched.
        if(!guide.points.empty()) {
            barrier(src,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,write,VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);
            VkClearColorValue cyan{{0.f,1.f,1.f,1.f}};
            vkCmdClearColorImage(cmd,src,write,&cyan,1,&range);
            barrier(src,write,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT);
        }
        guide.paint(t.w,t.h,[&](int left,int top,int right,int bottom){
            barrier(dst,write,write,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);
            blit.srcOffsets[1]={1,1,1};
            blit.dstOffsets[0]={left,top,0};
            blit.dstOffsets[1]={right,bottom,1};
            vkCmdBlitImage(cmd,src,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,dst,write,1,&blit,VK_FILTER_NEAREST);
        });
        barrier(dst,write,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,VK_ACCESS_TRANSFER_WRITE_BIT,0);
        check(vkEndCommandBuffer(cmd));
        VkPipelineStageFlags stage=VK_PIPELINE_STAGE_TRANSFER_BIT;
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.waitSemaphoreCount=1;submit.pWaitSemaphores=&ready;submit.pWaitDstStageMask=&stage;
        submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;
        check(vkResetFences(d,1,&transfer));
        {
            reamier::perf::Scope submit_cpu(reamier::perf::Stage::gpu_submit_api);
            check(vkQueueSubmit(queue,1,&submit,transfer));
        }
        VkPresentInfoKHR p{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        p.swapchainCount=1;p.pSwapchains=&chain;p.pImageIndices=&index;
        {
            reamier::perf::Scope wait_cpu(reamier::perf::Stage::gpu_wait_cpu);
            // This CPU wait is on the independent WSI worker. The copy and
            // image transition (and the buffer's final use) are complete
            // before presentation; no present semaphore needs retirement.
            check(vkWaitForFences(d,1,&transfer,VK_TRUE,UINT64_MAX));
        }
        // This is deliberately after both potentially blocking operations.
        const bool commit=!admission || admission();
        if(commit) check(vkQueuePresentKHR(queue,&p));
        return commit;
    }
};
}
bool present(const Target& t,reamier::VulkanPreview v,int w,int h,const PresentAdmission& admission){
    if(!v.presentation || !t.canvas || t.w<=0 || t.h<=0 ||
       (t.transformed && (!t.transformed->fits(w,h,t.w,t.h) ||
        !t.guide.points.empty()))) return false;
    try{
        auto swap=std::static_pointer_cast<Swap>(*v.presentation);
        if(!swap || swap->w!=w || swap->h!=h || swap->t.w!=t.w || swap->t.h!=t.h || swap->t.canvas!=t.canvas){
            v.presentation->reset();swap.reset();
            swap=std::make_shared<Swap>();swap->init(t,v,w,h);*v.presentation=swap;
        }
        if(swap->draw(VkBuffer(v.buffer),t.guide,t.transformed,admission)) return true;
        v.presentation->reset(); // Acquired image drained but never queued to display.
        return false;
    }catch(...){v.presentation->reset();return false;}
}
}
#else
bool rv::present(const Target&,reamier::VulkanPreview,int,int,const PresentAdmission&){return false;}
#endif
