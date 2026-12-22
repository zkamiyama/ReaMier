// SPDX-License-Identifier: GPL-3.0-or-later
// Isolated capability probe only; never linked into ReaMier nor installed.
#include "d3d11va_preflight_policy.hpp"
#define NOMINMAX
#define VK_USE_PLATFORM_WIN32_KHR
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <vulkan/vulkan.h>
#include <algorithm>
#include <charconv>
#include <cstring>
#include <iostream>
#include <string_view>
#include <vector>

namespace {
using Microsoft::WRL::ComPtr;
using namespace reamier::d3dprobe;
constexpr VkExternalMemoryHandleTypeFlagBits handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
constexpr VkFormat format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
constexpr VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT;
struct Library {
    HMODULE module = LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ~Library() { if (module) FreeLibrary(module); }
};
struct Instance {
    VkInstance handle{};
    PFN_vkDestroyInstance destroy{};
    ~Instance() { if (handle && destroy) destroy(handle, nullptr); }
};
struct NtHandle {
    HANDLE handle{};
    ~NtHandle() { if (handle) CloseHandle(handle); }
};
template<class T> T proc(PFN_vkGetInstanceProcAddr get, VkInstance instance, const char* name) {
    return reinterpret_cast<T>(get(instance, name));
}
bool parse(const char* text, unsigned& n) {
    const auto end = text+std::strlen(text);
    const auto parsed = std::from_chars(text, end, n);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}
bool pair(VkPhysicalDevice physical, PFN_vkGetPhysicalDeviceProperties2 properties,
          const AdapterLuid& adapter, Gates& gates) {
    VkPhysicalDeviceIDProperties id{};
    id.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
    VkPhysicalDeviceProperties2 base{};
    base.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    base.pNext = &id;
    properties(physical, &base);
    if (base.properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU &&
        base.properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) return false;
    if (base.properties.apiVersion < VK_API_VERSION_1_1) return false;
    AdapterLuid vk{};
    static_assert(vk.size() == VK_LUID_SIZE);
    std::memcpy(vk.data(), id.deviceLUID, vk.size());
    gates.validLuid = id.deviceLUIDValid == VK_TRUE;
    gates.sameAdapter = sameLuid(gates.validLuid, adapter, vk);
    gates.singleNode = id.deviceNodeMask == 1;
    return gates.sameAdapter && gates.singleNode;
}
int unavailable(const char* reason) {
    std::cout << "NOT_CANDIDATE: " << reason << '\n';
    return 3;
}
int run(unsigned ordinal, unsigned w, unsigned h) {
    Library loader;
    if (!loader.module) return unavailable("system Vulkan loader absent");
    const auto get = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(loader.module, "vkGetInstanceProcAddr"));
    if (!get) return unavailable("system loader missing instance entry point");
    const auto create = proc<PFN_vkCreateInstance>(get, VK_NULL_HANDLE, "vkCreateInstance");
    if (!create) return unavailable("system loader missing instance creation");
    Instance instance;
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "ReaMier isolated D3D11VA preflight";
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &app;
    if (create(&ci, nullptr, &instance.handle) != VK_SUCCESS) return unavailable("Vulkan 1.1 instance unavailable");
    instance.destroy = proc<PFN_vkDestroyInstance>(get, instance.handle, "vkDestroyInstance");
    const auto enumerate = proc<PFN_vkEnumeratePhysicalDevices>(get, instance.handle, "vkEnumeratePhysicalDevices");
    const auto props = proc<PFN_vkGetPhysicalDeviceProperties2>(get, instance.handle, "vkGetPhysicalDeviceProperties2");
    const auto extensions = proc<PFN_vkEnumerateDeviceExtensionProperties>(get, instance.handle, "vkEnumerateDeviceExtensionProperties");
    const auto image = proc<PFN_vkGetPhysicalDeviceImageFormatProperties2>(get, instance.handle, "vkGetPhysicalDeviceImageFormatProperties2");
    const auto queues = proc<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(get, instance.handle, "vkGetPhysicalDeviceQueueFamilyProperties");
    const auto features = proc<PFN_vkGetPhysicalDeviceFeatures2>(get, instance.handle, "vkGetPhysicalDeviceFeatures2");
    if (!instance.destroy || !enumerate || !props || !extensions || !image || !queues || !features)
        return unavailable("Vulkan instance capability entry points incomplete");

    Gates gates{};
    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 desc{};
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()))) ||
        FAILED(factory->EnumAdapters1(ordinal, adapter.GetAddressOf())) ||
        FAILED(adapter->GetDesc1(&desc))) return unavailable("DXGI adapter unavailable");
    gates.hardware = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0;
    if (!gates.hardware) return unavailable("DXGI adapter is software (WARP not eligible)");
    AdapterLuid luid{};
    static_assert(sizeof(desc.AdapterLuid) == luid.size());
    std::memcpy(luid.data(), &desc.AdapterLuid, luid.size());
    uint32_t n = 0;
    if (enumerate(instance.handle, &n, nullptr) != VK_SUCCESS || !n || n > 32)
        return unavailable("bounded Vulkan device enumeration failed");
    std::vector<VkPhysicalDevice> devices(n);
    if (enumerate(instance.handle, &n, devices.data()) != VK_SUCCESS)
        return unavailable("Vulkan device enumeration changed");
    VkPhysicalDevice selected{};
    for (uint32_t i=0;i<n;++i) {
        if (pair(devices[i], props, luid, gates)) {
            if (selected) return unavailable("ambiguous Vulkan device matches DXGI adapter");
            selected = devices[i];
        }
    }
    if (!selected) return unavailable("no unique physical Vulkan GPU with valid identical DXGI LUID and node mask 1");
    // Re-read the chosen device, not the last enumerated one.
    if (!pair(selected, props, luid, gates)) return unavailable("selected adapter identity changed");

    n = 0;
    if (extensions(selected,nullptr,&n,nullptr) != VK_SUCCESS || !n || n > 4096)
        return unavailable("device extension enumeration failed");
    std::vector<VkExtensionProperties> available(n);
    if (extensions(selected,nullptr,&n,available.data()) != VK_SUCCESS)
        return unavailable("device extension enumeration changed");
    const auto has = [&](const char* name) {
        return std::any_of(available.begin(),available.begin()+n,[&](const auto& e) {
            return std::strcmp(e.extensionName,name) == 0;
        });
    };
    gates.extensions = has(VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME) && has(VK_KHR_WIN32_KEYED_MUTEX_EXTENSION_NAME);
    if (!gates.extensions) return unavailable("Win32 external memory or keyed-mutex extension absent");
    VkPhysicalDeviceSamplerYcbcrConversionFeatures ycbcr{};
    ycbcr.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES;
    VkPhysicalDeviceFeatures2 f{};
    f.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    f.pNext = &ycbcr;
    features(selected,&f);
    if (!ycbcr.samplerYcbcrConversion) return unavailable("Vulkan multi-planar sampling feature absent");

    VkPhysicalDeviceExternalImageFormatInfo ext{};
    ext.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO;
    ext.handleType = handleType;
    VkPhysicalDeviceImageFormatInfo2 formatRequest{};
    formatRequest.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2;
    formatRequest.pNext = &ext;
    formatRequest.format = format;
    formatRequest.type = VK_IMAGE_TYPE_2D;
    formatRequest.tiling = VK_IMAGE_TILING_OPTIMAL;
    formatRequest.usage = usage;
    VkExternalImageFormatProperties external{};
    external.sType = VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES;
    VkImageFormatProperties2 formatReply{};
    formatReply.sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2;
    formatReply.pNext = &external;
    if (image(selected, &formatRequest, &formatReply) != VK_SUCCESS)
        return unavailable("exact optimal NV12 sampled NT image shape rejected");
    const auto& ep = external.externalMemoryProperties;
    const auto& ip = formatReply.imageFormatProperties;
    gates.exactImage = (ep.compatibleHandleTypes & handleType) &&
        (ep.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT) &&
        ip.maxExtent.width >= w && ip.maxExtent.height >= h && ip.maxExtent.depth >= 1 &&
        ip.maxArrayLayers >= 1 && ip.maxMipLevels >= 1 && (ip.sampleCounts & VK_SAMPLE_COUNT_1_BIT);
    if (!gates.exactImage) return unavailable("NT image is not import-capable at the requested NV12 extent");

    n = 0;
    queues(selected,&n,nullptr);
    if (!n || n > 256) return unavailable("bounded queue family discovery failed");
    std::vector<VkQueueFamilyProperties> q(n);
    queues(selected,&n,q.data());
    gates.computeQueue = std::any_of(q.begin(),q.begin()+n,[](const auto& entry) {
        return entry.queueCount && (entry.queueFlags & VK_QUEUE_COMPUTE_BIT);
    });
    if (!gates.computeQueue) return unavailable("no compute family available for a later owned submit");

    ComPtr<ID3D11Device> d3d;
    ComPtr<ID3D11VideoDevice> video;
    ComPtr<IDXGIDevice> dxDevice;
    ComPtr<IDXGIAdapter> actual;
    DXGI_ADAPTER_DESC produced{};
    if (FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
            nullptr, 0, D3D11_SDK_VERSION, d3d.GetAddressOf(), nullptr, nullptr)) ||
        FAILED(d3d.As(&video)) || FAILED(d3d.As(&dxDevice)) ||
        FAILED(dxDevice->GetAdapter(actual.GetAddressOf())) || FAILED(actual->GetDesc(&produced)) ||
        std::memcmp(&produced.AdapterLuid,luid.data(),luid.size()))
        return unavailable("D3D11 video device cannot be opened on the exact hardware adapter");
    D3D11_TEXTURE2D_DESC texture{};
    texture.Width = w;
    texture.Height = h;
    texture.MipLevels = texture.ArraySize = 1;
    texture.Format = DXGI_FORMAT_NV12;
    texture.SampleDesc.Count = 1;
    texture.Usage = D3D11_USAGE_DEFAULT;
    texture.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    texture.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
    ComPtr<ID3D11Texture2D> raw;
    ComPtr<IDXGIResource1> resource;
    ComPtr<IDXGIKeyedMutex> mutex;
    NtHandle handle;
    gates.sharedTexture = SUCCEEDED(d3d->CreateTexture2D(&texture,nullptr,raw.GetAddressOf())) &&
        SUCCEEDED(raw.As(&resource)) && SUCCEEDED(raw.As(&mutex)) &&
        SUCCEEDED(resource->CreateSharedHandle(nullptr,DXGI_SHARED_RESOURCE_READ,nullptr,&handle.handle)) &&
        handle.handle != nullptr;
    if (!ready(gates)) return unavailable("no NT shared single-slice NV12 keyed-mutex texture");
    std::cout << "CANDIDATE_QUERY_ONLY adapter=" << ordinal << " extent=" << w << 'x' << h
              << " dedicated-required=" << bool(ep.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_DEDICATED_ONLY_BIT)
              << " (no Vulkan import, synchronization, decode or pixels verified)\n";
    return 0;
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--expect-no-system-loader")
        return Library{}.module ? 1 : 0;
    unsigned adapter{}, width{}, height{};
    if (argc != 4 || !parse(argv[1],adapter) || adapter > 31 || !parse(argv[2],width) ||
        !parse(argv[3],height) || !extent(width,height)) {
        std::cerr << "Usage: reamier_d3d11va_preflight <DXGI ordinal 0-31> <width> <height> (aligned 32-4096)\n";
        return 2;
    }
    return run(adapter,width,height);
}
