// Standalone capability witness. No logical device, playback, or driver configuration.
#include <vulkan/vulkan.h>
#include <algorithm>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <vector>

template <class T> T init(VkStructureType type, void* next = nullptr) {
    T value{};
    value.sType = type;
    value.pNext = next;
    return value;
}

void id_bytes(const uint8_t* data, unsigned size) {
    for (unsigned i = 0; i < size; ++i)
        std::cout << std::setfill('0') << std::setw(2) << std::hex << unsigned(data[i]);
    std::cout << std::dec << std::setfill(' ');
}

struct VideoQuery {
    PFN_vkGetPhysicalDeviceVideoCapabilitiesKHR capabilities = nullptr;
    PFN_vkGetPhysicalDeviceVideoFormatPropertiesKHR formats = nullptr;
};

bool format_supported(const VideoQuery& query, VkPhysicalDevice gpu, VkVideoProfileInfoKHR& profile,
                      VkImageUsageFlags usage, const char* label, bool require_nv12) {
    auto profiles = init<VkVideoProfileListInfoKHR>(VK_STRUCTURE_TYPE_VIDEO_PROFILE_LIST_INFO_KHR);
    profiles.profileCount = 1;
    profiles.pProfiles = &profile;
    auto info = init<VkPhysicalDeviceVideoFormatInfoKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VIDEO_FORMAT_INFO_KHR, &profiles);
    info.imageUsage = usage;
    uint32_t count = 0;
    VkResult rc = query.formats(gpu, &info, &count, nullptr);
    std::vector<VkVideoFormatPropertiesKHR> props;
    if (rc == VK_SUCCESS && count > 0) {
        props.resize(count, init<VkVideoFormatPropertiesKHR>(VK_STRUCTURE_TYPE_VIDEO_FORMAT_PROPERTIES_KHR));
        rc = query.formats(gpu, &info, &count, props.data());
        if (rc == VK_SUCCESS) props.resize(count);
    }
    std::cout << "  format-query " << label << " result=" << rc << " count=" << count << '\n';
    bool found = false;
    if (rc == VK_SUCCESS) for (const auto& row : props) {
        const bool usable = row.imageType == VK_IMAGE_TYPE_2D &&
                            row.imageTiling == VK_IMAGE_TILING_OPTIMAL &&
                            (row.imageUsageFlags & usage) == usage &&
                            (!require_nv12 || row.format == VK_FORMAT_G8_B8R8_2PLANE_420_UNORM);
        std::cout << "    format=" << row.format << " tiling=" << row.imageTiling
                  << " usage=" << row.imageUsageFlags << " admissible=" << usable << '\n';
        found |= usable;
    }
    return found;
}

bool preflight(VkPhysicalDevice gpu, const VideoQuery& query, VkExtent2D extent, unsigned dpb_required) {
    auto ids = init<VkPhysicalDeviceIDProperties>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES);
    auto props = init<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &ids);
    vkGetPhysicalDeviceProperties2(gpu, &props);
    const auto& basics = props.properties;
    const bool physical = basics.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ||
                          basics.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    std::cout << "device=" << basics.deviceName << " type=" << basics.deviceType
              << " api=" << VK_VERSION_MAJOR(basics.apiVersion) << '.' << VK_VERSION_MINOR(basics.apiVersion)
              << " driverVersion(raw)=" << basics.driverVersion << " UUID=";
    id_bytes(ids.deviceUUID, VK_UUID_SIZE);
    if (ids.deviceLUIDValid) {
        std::cout << " LUID=";
        id_bytes(ids.deviceLUID, VK_LUID_SIZE);
    }
    std::cout << '\n';

    if (!physical || basics.apiVersion < VK_API_VERSION_1_3) {
        std::cout << "  not a physical discrete/integrated Vulkan 1.3 candidate\n";
        return false;
    }
    uint32_t extension_count = 0;
    if (vkEnumerateDeviceExtensionProperties(gpu, nullptr, &extension_count, nullptr) != VK_SUCCESS)
        return false;
    std::vector<VkExtensionProperties> extensions(extension_count);
    if (vkEnumerateDeviceExtensionProperties(gpu, nullptr, &extension_count, extensions.data()) != VK_SUCCESS)
        return false;
    for (auto required : {VK_KHR_VIDEO_QUEUE_EXTENSION_NAME, VK_KHR_VIDEO_DECODE_QUEUE_EXTENSION_NAME,
                          VK_KHR_VIDEO_DECODE_H264_EXTENSION_NAME}) {
        if (std::none_of(extensions.begin(), extensions.end(), [required](const auto& ext) {
                return std::string_view(ext.extensionName) == required;
            })) {
            std::cout << "  required device extension missing: " << required << '\n';
            return false;
        }
    }
    auto features13 = init<VkPhysicalDeviceVulkan13Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES);
    auto features12 = init<VkPhysicalDeviceVulkan12Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &features13);
    auto features = init<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &features12);
    vkGetPhysicalDeviceFeatures2(gpu, &features);
    if (!features12.timelineSemaphore || !features13.synchronization2) {
        std::cout << "  timelineSemaphore/synchronization2 admission failed\n";
        return false;
    }
    uint32_t family_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties2(gpu, &family_count, nullptr);
    std::vector<VkQueueFamilyVideoPropertiesKHR> video(family_count, init<VkQueueFamilyVideoPropertiesKHR>(
        VK_STRUCTURE_TYPE_QUEUE_FAMILY_VIDEO_PROPERTIES_KHR));
    std::vector<VkQueueFamilyProperties2> families(family_count);
    for (uint32_t i = 0; i < family_count; ++i)
        families[i] = init<VkQueueFamilyProperties2>(VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2, &video[i]);
    vkGetPhysicalDeviceQueueFamilyProperties2(gpu, &family_count, families.data());
    bool decode = false, graphics_compute = false;
    for (uint32_t i = 0; i < family_count; ++i) {
        auto flags = families[i].queueFamilyProperties.queueFlags;
        auto count = families[i].queueFamilyProperties.queueCount;
        std::cout << "  queue=" << i << " count=" << count << " flags=" << flags
                  << " videoCodecOperations=" << video[i].videoCodecOperations << '\n';
        decode |= count && (flags & VK_QUEUE_VIDEO_DECODE_BIT_KHR) &&
                  (video[i].videoCodecOperations & VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR);
        constexpr auto gc = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
        graphics_compute |= count && (flags & gc) == gc;
    }
    if (!decode || !graphics_compute) return false;

    auto h264 = init<VkVideoDecodeH264ProfileInfoKHR>(VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_PROFILE_INFO_KHR);
    h264.stdProfileIdc = STD_VIDEO_H264_PROFILE_IDC_HIGH;
    h264.pictureLayout = VK_VIDEO_DECODE_H264_PICTURE_LAYOUT_PROGRESSIVE_KHR;
    auto profile = init<VkVideoProfileInfoKHR>(VK_STRUCTURE_TYPE_VIDEO_PROFILE_INFO_KHR, &h264);
    profile.videoCodecOperation = VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR;
    profile.chromaSubsampling = VK_VIDEO_CHROMA_SUBSAMPLING_420_BIT_KHR;
    profile.lumaBitDepth = profile.chromaBitDepth = VK_VIDEO_COMPONENT_BIT_DEPTH_8_BIT_KHR;

    auto h264_caps = init<VkVideoDecodeH264CapabilitiesKHR>(VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_CAPABILITIES_KHR);
    auto decode_caps = init<VkVideoDecodeCapabilitiesKHR>(VK_STRUCTURE_TYPE_VIDEO_DECODE_CAPABILITIES_KHR, &h264_caps);
    auto caps = init<VkVideoCapabilitiesKHR>(VK_STRUCTURE_TYPE_VIDEO_CAPABILITIES_KHR, &decode_caps);
    auto result = query.capabilities(gpu, &profile, &caps);
    if (result != VK_SUCCESS) {
        std::cout << "  H.264 High progressive capability query result=" << result << '\n';
        return false;
    }
    std::cout << "  H.264 High progressive 420/8: coded=" << caps.minCodedExtent.width << 'x' << caps.minCodedExtent.height
              << ".." << caps.maxCodedExtent.width << 'x' << caps.maxCodedExtent.height
              << " picture-access-granularity=" << caps.pictureAccessGranularity.width << 'x' << caps.pictureAccessGranularity.height
              << " DPB-slots=" << caps.maxDpbSlots << " active-references=" << caps.maxActiveReferencePictures
              << " flags=" << decode_caps.flags << " StdVideo=" << caps.stdHeaderVersion.extensionName
              << ':' << caps.stdHeaderVersion.specVersion << '\n';
    if (extent.width < caps.minCodedExtent.width || extent.width > caps.maxCodedExtent.width ||
        extent.height < caps.minCodedExtent.height || extent.height > caps.maxCodedExtent.height ||
        caps.maxDpbSlots < dpb_required || !caps.maxActiveReferencePictures)
        return false;

    constexpr auto dst = VK_IMAGE_USAGE_VIDEO_DECODE_DST_BIT_KHR;
    constexpr auto dpb = VK_IMAGE_USAGE_VIDEO_DECODE_DPB_BIT_KHR;
    bool sampled = false, copy_source = false;
    if (decode_caps.flags & VK_VIDEO_DECODE_CAPABILITY_DPB_AND_OUTPUT_DISTINCT_BIT_KHR) {
        const bool dpb_ok = format_supported(query, gpu, profile, dpb, "separate-DPB", false);
        const bool sample_ok = format_supported(query, gpu, profile, dst | VK_IMAGE_USAGE_SAMPLED_BIT,
                                                "separate-output-NV12-sampled", true);
        const bool copy_ok = format_supported(query, gpu, profile, dst | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                              "separate-output-NV12-copy-source", true);
        sampled |= dpb_ok && sample_ok;
        copy_source |= dpb_ok && copy_ok;
    }
    if (decode_caps.flags & VK_VIDEO_DECODE_CAPABILITY_DPB_AND_OUTPUT_COINCIDE_BIT_KHR) {
        sampled |= format_supported(query, gpu, profile, dst | dpb | VK_IMAGE_USAGE_SAMPLED_BIT,
                                     "coincident-DPB-output-NV12-sampled", true);
        copy_source |= format_supported(query, gpu, profile, dst | dpb | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                         "coincident-DPB-output-NV12-copy-source", true);
    }
    std::cout << "  sampled-output-candidate=" << sampled << " copy-source-candidate=" << copy_source
              << " (not a Viewer interop or decode result)\n";
    return sampled || copy_source;
}

int main(int argc, char** argv) {
#if defined(__APPLE__)
    (void)argc; (void)argv;
    std::cerr << "NOT TESTED: no macOS Vulkan Video route is declared\n";
    return 2;
#else
    VkExtent2D extent{96,64};
    unsigned required_dpb = 1;
    // Optional coded dimensions and a known stream's minimum slot requirement.
    if (argc != 1 && argc != 4) {
        std::cerr << "usage: vulkan_video_preflight [coded_width coded_height minimum_dpb_slots]\n";
        return 1;
    }
    if (argc == 4) {
        auto parse = [](const char* s) -> unsigned {
            char* end = nullptr;
            auto n = std::strtoul(s, &end, 10);
            return s[0] >= '0' && s[0] <= '9' && !*end && n && n <= 65536 ? static_cast<unsigned>(n) : 0;
        };
        extent = {parse(argv[1]), parse(argv[2])};
        required_dpb = parse(argv[3]);
        if (!extent.width || !extent.height || !required_dpb) return 1;
    }
    auto app = init<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    app.pApplicationName = "ReaMier Vulkan Video capability witness";
    app.apiVersion = VK_API_VERSION_1_3;
    auto info = init<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    info.pApplicationInfo = &app;
    VkInstance instance = VK_NULL_HANDLE;
    auto rc = vkCreateInstance(&info, nullptr, &instance);
    if (rc != VK_SUCCESS) {
        std::cerr << "Vulkan 1.3 default loader instance creation failed: VkResult=" << rc << '\n';
        return 2;
    }
    VideoQuery query{
        reinterpret_cast<PFN_vkGetPhysicalDeviceVideoCapabilitiesKHR>(
            vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceVideoCapabilitiesKHR")),
        reinterpret_cast<PFN_vkGetPhysicalDeviceVideoFormatPropertiesKHR>(
            vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceVideoFormatPropertiesKHR"))};
    bool candidate = false;
    if (query.capabilities && query.formats) {
        uint32_t count = 0;
        rc = vkEnumeratePhysicalDevices(instance, &count, nullptr);
        if (rc == VK_SUCCESS && count) {
            std::vector<VkPhysicalDevice> devices(count);
            rc = vkEnumeratePhysicalDevices(instance, &count, devices.data());
            if (rc == VK_SUCCESS)
                for (uint32_t i = 0; i < count; ++i)
                    candidate |= preflight(devices[i], query, extent, required_dpb);
        }
        if (rc != VK_SUCCESS) std::cerr << "device enumeration failed: " << rc << '\n';
    } else {
        std::cerr << "default loader has no Vulkan Video query entry points\n";
    }
    vkDestroyInstance(instance, nullptr);
    if (!candidate) std::cerr << "no admitted physical Vulkan Video format candidate\n";
    return candidate ? 0 : 2;
#endif
}
