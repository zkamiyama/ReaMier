// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer.hpp"
#include <algorithm>
#include "reamier/viewer_perf.hpp"
#ifdef REAMIER_VIEWER_VK
#ifdef _WIN32
#include "../render/windows_loader.hpp"
#else
#define VK_USE_PLATFORM_XLIB_KHR
#endif
#include <vulkan/vulkan.h>
#include "viewer_viewport.hpp"
#include "viewer_viewport_spv.h"
namespace rv {
#ifdef _WIN32
using namespace reamier::detail;
#endif
namespace {
void check(VkResult r){if(r!=VK_SUCCESS && r!=VK_SUBOPTIMAL_KHR) throw std::runtime_error("Vulkan presentation unavailable");}
// The display image is only sampled. A short, reusable output strip avoids a
// second full-resolution allocation and does not require a storage swapchain.
struct ViewportPass {
    VkImageView view{};
    VkDescriptorSetLayout layout{};
    VkDescriptorPool pool{};
    VkDescriptorSet set{};
    VkPipelineLayout program{};
    VkPipeline pipeline{};
    VkBuffer scratch{};
    VkDeviceMemory memory{};
    std::vector<int> axes;
    uint32_t tileRows=0;
    struct Params { uint32_t width,height,start,rows,bgra,checker; };
    void destroy(VkDevice device) {
        vkDestroyPipeline(device,pipeline,nullptr);
        vkDestroyPipelineLayout(device,program,nullptr);
        vkDestroyDescriptorPool(device,pool,nullptr);
        vkDestroyDescriptorSetLayout(device,layout,nullptr);
        vkDestroyImageView(device,view,nullptr);
        vkDestroyBuffer(device,scratch,nullptr);
        vkFreeMemory(device,memory,nullptr);
    }
    void init(VkDevice d,VkPhysicalDevice phy,VkImage image,VkFormat format,uint32_t width,uint32_t height) {
        static_assert(sizeof(int)==4);
        const auto count=VkDeviceSize(width)+height;
        tileRows=std::min(height,std::max(1u,1024u*1024u/width));
        const auto bytes=4*(count+VkDeviceSize(width)*tileRows);
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(phy,&props);
        if(bytes>props.limits.maxStorageBufferRange)
            throw std::runtime_error("Viewport presentation buffer too large");
        axes.resize(size_t(count));
        VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        info.image=image;info.viewType=VK_IMAGE_VIEW_TYPE_2D;info.format=format;
        info.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        check(vkCreateImageView(d,&info,nullptr,&view));

        VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bc.size=bytes;
        bc.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        check(vkCreateBuffer(d,&bc,nullptr,&scratch));
        VkMemoryRequirements req{};vkGetBufferMemoryRequirements(d,scratch,&req);
        VkPhysicalDeviceMemoryProperties mem{};vkGetPhysicalDeviceMemoryProperties(phy,&mem);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize=req.size;
        for(;alloc.memoryTypeIndex<mem.memoryTypeCount;++alloc.memoryTypeIndex)
            if((req.memoryTypeBits&(1u<<alloc.memoryTypeIndex)) &&
               (mem.memoryTypes[alloc.memoryTypeIndex].propertyFlags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))break;
        if(alloc.memoryTypeIndex==mem.memoryTypeCount)throw std::runtime_error("Viewport memory");
        check(vkAllocateMemory(d,&alloc,nullptr,&memory));
        check(vkBindBufferMemory(d,scratch,memory,0));

        VkDescriptorSetLayoutBinding bindings[]={
            {0,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
            {1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr}};
        VkDescriptorSetLayoutCreateInfo lc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        lc.bindingCount=2;lc.pBindings=bindings;
        check(vkCreateDescriptorSetLayout(d,&lc,nullptr,&layout));
        VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,1},{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1}};
        VkDescriptorPoolCreateInfo pc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pc.maxSets=1;pc.poolSizeCount=2;pc.pPoolSizes=sizes;
        check(vkCreateDescriptorPool(d,&pc,nullptr,&pool));
        VkDescriptorSetAllocateInfo ac{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ac.descriptorPool=pool;ac.descriptorSetCount=1;ac.pSetLayouts=&layout;
        check(vkAllocateDescriptorSets(d,&ac,&set));
        VkDescriptorImageInfo source{VK_NULL_HANDLE,view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorBufferInfo destination{scratch,0,bytes};
        VkWriteDescriptorSet writes[2]{};
        for(unsigned i=0;i<2;++i) {
            auto& write=writes[i];write.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet=set;write.dstBinding=i;write.descriptorCount=1;
            write.descriptorType=bindings[i].descriptorType;
        }
        writes[0].pImageInfo=&source;writes[1].pBufferInfo=&destination;
        vkUpdateDescriptorSets(d,2,writes,0,nullptr);

        VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Params)};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount=1;pl.pSetLayouts=&layout;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&range;
        check(vkCreatePipelineLayout(d,&pl,nullptr,&program));
        VkShaderModuleCreateInfo sc{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        sc.codeSize=sizeof(embedded_viewport);sc.pCode=embedded_viewport;
        VkShaderModule shader{};
        check(vkCreateShaderModule(d,&sc,nullptr,&shader));
        VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        cp.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        cp.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;cp.stage.module=shader;cp.stage.pName="main";
        cp.layout=program;
        auto result=vkCreateComputePipelines(d,VK_NULL_HANDLE,1,&cp,nullptr,&pipeline);
        vkDestroyShaderModule(d,shader,nullptr);
        check(result);
    }
    void draw(VkCommandBuffer cmd,VkImage dst,VkFormat format,const View& viewport,const Settings& s) {
        rv::viewport::indices(axes.data(),viewport,s.roi,s.x0,s.y0,s.x1,s.y1,s.step,s.renderStep);
        // vkCmdUpdateBuffer copies at most 65536 bytes per call.
        for(size_t at=0;at<axes.size();at+=16384) {
            const auto count=std::min<size_t>(16384,axes.size()-at);
            vkCmdUpdateBuffer(cmd,scratch,4*at,4*count,axes.data()+at);
        }
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,program,0,1,&set,0,nullptr);
        auto sync=[&](VkPipelineStageFlags from,VkPipelineStageFlags to,VkAccessFlags a,VkAccessFlags b) {
            VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            m.srcAccessMask=a;m.dstAccessMask=b;
            vkCmdPipelineBarrier(cmd,from,to,0,1,&m,0,nullptr,0,nullptr);
        };
        const auto width=uint32_t(viewport.w),height=uint32_t(viewport.h);
        for(uint32_t y=0;y<height;y+=tileRows) {
            sync(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                 VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
            Params p{width,height,y,std::min(tileRows,height-y),uint32_t(format==VK_FORMAT_B8G8R8A8_UNORM),
                     uint32_t(s.checker)};
            vkCmdPushConstants(cmd,program,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(p),&p);
            vkCmdDispatch(cmd,(width+7)/8,(p.rows+7)/8,1);
            sync(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                 VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT);
            VkBufferImageCopy copy{};
            copy.bufferOffset=4*axes.size();
            copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
            copy.imageOffset={0,int32_t(y),0};copy.imageExtent={width,p.rows,1};
            vkCmdCopyBufferToImage(cmd,scratch,dst,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
        }
    }
};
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
    VkFormat sourceFormat{},destinationFormat{};
    VkPhysicalDevice physical{};
    bool sampleable=false;
    ViewportPass viewport;
    static VkFormat format(const reamier::VulkanPreview& v) {
        return v.packed_rgba8?VK_FORMAT_R8G8B8A8_UNORM:VK_FORMAT_R32G32B32A32_SFLOAT;
    }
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
            viewport.destroy(d);
            vkDestroyImage(d,src,nullptr);
            vkFreeMemory(d,memory,nullptr);
            vkDestroySwapchainKHR(d,chain,nullptr);
        }
        if(surface) vkDestroySurfaceKHR(instance,surface,nullptr);
    }
    void init(Target target,reamier::VulkanPreview v,int width,int height){
        t=target;w=width;h=height;
        instance=VkInstance(v.instance);d=VkDevice(v.device);queue=VkQueue(v.queue);
        auto phy=physical=VkPhysicalDevice(v.physical);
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
        sourceFormat=format(v);
        vkGetPhysicalDeviceFormatProperties(phy,sourceFormat,&props);
        if(!sc.imageFormat || !(props.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_SRC_BIT))
            throw std::runtime_error("surface blit format");
        destinationFormat=sc.imageFormat;
        sampleable=(props.optimalTilingFeatures&VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)!=0;
        sc.imageExtent={uint32_t(t.w),uint32_t(t.h)};
        if(cap.currentExtent.width!=UINT32_MAX && (cap.currentExtent.width!=sc.imageExtent.width ||
            cap.currentExtent.height!=sc.imageExtent.height)) throw std::runtime_error("resizing");
        sc.imageArrayLayers=1;sc.imageUsage=VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        sc.preTransform=cap.currentTransform;sc.compositeAlpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        // Never replace a queued transport frame. During a drag a newer
        // completed sample may replace a queued one before the next vblank.
        bool mailbox=false;
        if(t.interactive && vkGetPhysicalDeviceSurfacePresentModesKHR(phy,surface,&count,nullptr)==VK_SUCCESS && count) {
            std::vector<VkPresentModeKHR> modes(count);
            if(vkGetPhysicalDeviceSurfacePresentModesKHR(phy,surface,&count,modes.data())==VK_SUCCESS)
                mailbox=std::find(modes.begin(),modes.begin()+count,VK_PRESENT_MODE_MAILBOX_KHR)!=modes.begin()+count;
        }
        sc.presentMode=reamier::scrub_policy::mailbox(t.interactive,mailbox)?
            VK_PRESENT_MODE_MAILBOX_KHR:VK_PRESENT_MODE_FIFO_KHR;
        sc.clipped=VK_TRUE;
        check(vkCreateSwapchainKHR(d,&sc,nullptr,&chain));
        check(vkGetSwapchainImagesKHR(d,chain,&count,nullptr));images.resize(count);
        check(vkGetSwapchainImagesKHR(d,chain,&count,images.data()));
        VkImageCreateInfo ic{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ic.imageType=VK_IMAGE_TYPE_2D;ic.format=sourceFormat;
        ic.extent={uint32_t(w),uint32_t(h),1};ic.mipLevels=ic.arrayLayers=1;
        ic.samples=VK_SAMPLE_COUNT_1_BIT;ic.usage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if(sampleable)ic.usage|=VK_IMAGE_USAGE_SAMPLED_BIT;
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
    bool draw(VkBuffer pixels,const Guide& guide,const Settings& s,const PresentAdmission& admission){
        // A faster one-off blit at 100% can displace the preceding frame
        // and leave a refresh empty on the return to 125%. Keep the warm
        // mapping for an exact 1:1 interactive canvas, without allocating
        // anything for an ordinary fit or changing scaled fit rounding.
        const bool mapped=reamier::scrub_policy::mapped_view(
            s.step>1 || s.checker || s.roi || s.zoom!=1 || s.overscan || s.panX || s.panY,
            t.interactive,t.w==w && t.h==h,viewport.pipeline!=VK_NULL_HANDLE);
        if(mapped && !viewport.pipeline) {
            if(!sampleable)throw std::runtime_error("Cannot sample viewport image");
            viewport.init(d,physical,src,sourceFormat,uint32_t(t.w),uint32_t(t.h));
        }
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
        visible.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_HOST_WRITE_BIT;
        visible.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT|VK_PIPELINE_STAGE_HOST_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&visible,0,nullptr,0,nullptr);
        constexpr auto write=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier(src,VK_IMAGE_LAYOUT_UNDEFINED,write,0,VK_ACCESS_TRANSFER_WRITE_BIT);
        VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={uint32_t(w),uint32_t(h),1};
        vkCmdCopyBufferToImage(cmd,pixels,src,write,1,&copy);
        barrier(dst,VK_IMAGE_LAYOUT_UNDEFINED,write,0,VK_ACCESS_TRANSFER_WRITE_BIT);
        VkImageBlit blit{};blit.srcSubresource=blit.dstSubresource=copy.imageSubresource;
        const auto layout=mapped?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        const auto access=mapped?VK_ACCESS_SHADER_READ_BIT:VK_ACCESS_TRANSFER_READ_BIT;
        barrier(src,write,layout,VK_ACCESS_TRANSFER_WRITE_BIT,access);
        if(mapped) {
            View geometry{t.w,t.h,w*s.renderStep,h*s.renderStep,s.zoom,s.panX,s.panY,s.overscan};
            viewport.draw(cmd,dst,destinationFormat,geometry,s);
        } else {
            VkClearColorValue bg{{.05f,.05f,.05f,1.f}};
            vkCmdClearColorImage(cmd,dst,write,&bg,1,&range);
            barrier(dst,write,write,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);
            double scale=std::min(double(t.w)/w,double(t.h)/h);
            int dw=std::max(1,int(w*scale)),dh=std::max(1,int(h*scale)),x=(t.w-dw)/2,y=(t.h-dh)/2;
            blit.srcOffsets[1]={w,h,1};blit.dstOffsets[0]={x,y,0};blit.dstOffsets[1]={x+dw,y+dh,1};
            vkCmdBlitImage(cmd,src,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,dst,write,1,&blit,VK_FILTER_NEAREST);
        }
        // Reuse only the transient presentation image. Batch same-colour
        // spans so a rotated outline does not submit a barrier per dot.
        if(!guide.points.empty()) {
            std::array<VkImageBlit,128> marks;
            uint32_t count=0;
            unsigned ink=0;
            int minX=0,minY=0,maxX=0,maxY=0;
            const auto read=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            const auto flush=[&] {
                if(!count)return;
                barrier(dst,write,write,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);
                vkCmdBlitImage(cmd,src,read,dst,write,count,marks.data(),VK_FILTER_NEAREST);
                count=0;
            };
            blit.srcOffsets[1]={1,1,1};
            guide.paintColor(t.w,t.h,[&](int left,int top,int right,int bottom,unsigned color){
                if(color!=ink) {
                    flush();
                    barrier(src,ink?read:layout,write,ink?VK_ACCESS_TRANSFER_READ_BIT:access,VK_ACCESS_TRANSFER_WRITE_BIT);
                    ink=color;
                    VkClearColorValue tint{{float(ink>>16)/255,float((ink>>8)&255)/255,float(ink&255)/255,1.f}};
                    vkCmdClearColorImage(cmd,src,write,&tint,1,&range);
                    barrier(src,write,read,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT);
                }
                // No two destinations within one blit may race. Segment
                // dots advance monotonically, so an enclosing box suffices.
                if(count && left<maxX && top<maxY && right>minX && bottom>minY)flush();
                minX=count?std::min(minX,left):left;
                minY=count?std::min(minY,top):top;
                maxX=count?std::max(maxX,right):right;
                maxY=count?std::max(maxY,bottom):bottom;
                blit.dstOffsets[0]={left,top,0};
                blit.dstOffsets[1]={right,bottom,1};
                marks[count++]=blit;
                if(count==marks.size())flush();
            });
            flush();
        }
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
    if(!v.presentation || !t.canvas || t.w<=0 || t.h<=0) return false;
    try{
        auto swap=std::static_pointer_cast<Swap>(*v.presentation);
        if(!swap || swap->t.interactive!=t.interactive || swap->sourceFormat!=Swap::format(v) || swap->w!=w || swap->h!=h || swap->t.w!=t.w || swap->t.h!=t.h || swap->t.canvas!=t.canvas){
            v.presentation->reset();swap.reset();
            swap=std::make_shared<Swap>();swap->init(t,v,w,h);*v.presentation=swap;
        }
        if(swap->draw(VkBuffer(v.buffer),t.guide,t.viewport,admission)) return true;
        v.presentation->reset(); // Acquired image drained but never queued to display.
        return false;
    }catch(...){v.presentation->reset();return false;}
}
}
#else
bool rv::present(const Target&,reamier::VulkanPreview,int,int,const PresentAdmission&){return false;}
#endif
