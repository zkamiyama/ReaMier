// SPDX-License-Identifier: Unlicense
#include "gl_context.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <mutex>
#include <sstream>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace reamier::detail {
namespace {
template<class Function, class Pointer>
Function function_cast(Pointer pointer) {
    static_assert(sizeof(Function) == sizeof(Pointer), "Unsupported function pointer ABI");
    Function result;
    std::memcpy(&result, &pointer, sizeof(result));
    return result;
}
std::string lowercase(std::string value) {
    for (auto& ch : value) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return value;
}
bool contains_any(const std::string& text, std::initializer_list<const char*> values) {
    for (const auto value : values) if (text.find(value) != std::string::npos) return true;
    return false;
}
#if !defined(_WIN32)
// eglInitialize/eglTerminate are display-wide, not context reference counting.
// Multiple renderer instances may resolve the same EGLDisplay handle.
std::mutex egl_displays_mutex;
std::map<void*, std::size_t> egl_displays;
#endif
}

#if defined(_WIN32)
class GlContext::Impl {
public:
    HMODULE library = nullptr;
    HINSTANCE instance = nullptr;
    ATOM atom = 0;
    HWND window = nullptr;
    HDC dc = nullptr;
    HGLRC context = nullptr;
    using CreateContext = HGLRC (WINAPI*)(HDC);
    using DeleteContext = BOOL (WINAPI*)(HGLRC);
    using MakeCurrent = BOOL (WINAPI*)(HDC, HGLRC);
    using GetProc = PROC (WINAPI*)(LPCSTR);
    CreateContext create = nullptr;
    DeleteContext remove = nullptr;
    MakeCurrent current = nullptr;
    GetProc get = nullptr;

    ~Impl() {
        if (current && context) current(nullptr, nullptr);
        if (remove && context) remove(context);
        if (dc && window) ReleaseDC(window, dc);
        if (window) DestroyWindow(window);
        if (atom && instance) UnregisterClassW(reinterpret_cast<LPCWSTR>(static_cast<std::uintptr_t>(atom)), instance);
        if (library) FreeLibrary(library);
    }

    void initialize() {
        library = LoadLibraryExW(L"opengl32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library) throw GpuError("Windows OpenGL library is unavailable");
        create = function_cast<CreateContext>(GetProcAddress(library, "wglCreateContext"));
        remove = function_cast<DeleteContext>(GetProcAddress(library, "wglDeleteContext"));
        current = function_cast<MakeCurrent>(GetProcAddress(library, "wglMakeCurrent"));
        get = function_cast<GetProc>(GetProcAddress(library, "wglGetProcAddress"));
        if (!create || !remove || !current || !get) throw GpuError("Windows WGL entry points are unavailable");
        instance = GetModuleHandleW(nullptr);
        std::wstring name = L"ReaMierGpuContext_" + std::to_wstring(reinterpret_cast<std::uintptr_t>(this));
        WNDCLASSW wc{};
        wc.style = CS_OWNDC;
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = instance;
        wc.lpszClassName = name.c_str();
        atom = RegisterClassW(&wc);
        if (!atom) throw GpuError("Could not register the private WGL window class");
        window = CreateWindowExW(0, reinterpret_cast<LPCWSTR>(static_cast<std::uintptr_t>(atom)), L"", WS_POPUP,
                                 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
        if (!window || !(dc = GetDC(window))) throw GpuError("Could not create the private WGL drawable");
        PIXELFORMATDESCRIPTOR pfd{};
        pfd.nSize = sizeof(pfd);
        pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL;
        pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        pfd.cAlphaBits = 8;
        pfd.iLayerType = PFD_MAIN_PLANE;
        const int format = ChoosePixelFormat(dc, &pfd);
        if (!format || !SetPixelFormat(dc, format, &pfd)) throw GpuError("No usable WGL pixel format");
        context = create(dc);
        if (!context || !current(dc, context)) throw GpuError("Could not create a WGL context");
        using CreateModern = HGLRC (WINAPI*)(HDC, HGLRC, const int*);
        const auto modern = function_cast<CreateModern>(resolve("wglCreateContextAttribsARB"));
        if (!modern) throw GpuError("The installed Windows OpenGL driver does not support OpenGL 3.3 contexts");
        const int attributes[] = {0x2091, 3, 0x2092, 3, 0x9126, 1, 0};
        const auto upgraded = modern(dc, nullptr, attributes);
        if (!upgraded) throw GpuError("The installed Windows OpenGL driver cannot create an OpenGL 3.3 core context");
        current(nullptr, nullptr);
        remove(context);
        context = upgraded;
        if (!current(dc, context)) throw GpuError("Could not activate the OpenGL 3.3 context");
    }

    void* resolve(const char* name) {
        PROC address = get ? get(name) : nullptr;
        const auto numeric = reinterpret_cast<std::uintptr_t>(address);
        if (!address || numeric <= 3 || numeric == static_cast<std::uintptr_t>(-1))
            address = GetProcAddress(library, name);
        return function_cast<void*>(address);
    }
};
#else
class GlContext::Impl {
public:
    using Display = void*;
    using Config = void*;
    using Context = void*;
    using Surface = void*;
    using Boolean = unsigned int;
    using Int = int;
    using Proc = void (*)();
    void* library = nullptr;
    void* gl_library = nullptr;
    Display display = nullptr;
    Surface surface = nullptr;
    Context context = nullptr;
    Proc (*get_proc)(const char*) = nullptr;
    Display (*get_display)(void*) = nullptr;
    Boolean (*initialize_display)(Display, Int*, Int*) = nullptr;
    Boolean (*terminate)(Display) = nullptr;
    Boolean (*bind_api)(unsigned int) = nullptr;
    Boolean (*choose_config)(Display, const Int*, Config*, Int, Int*) = nullptr;
    Surface (*create_surface)(Display, Config, const Int*) = nullptr;
    Boolean (*destroy_surface)(Display, Surface) = nullptr;
    Context (*create_context)(Display, Config, Context, const Int*) = nullptr;
    Boolean (*destroy_context)(Display, Context) = nullptr;
    Boolean (*make_current)(Display, Surface, Surface, Context) = nullptr;
    const char* (*query_string)(Display, Int) = nullptr;
    unsigned int (*get_error)() = nullptr;

    ~Impl() {
        if (display) {
            if (make_current) make_current(display, nullptr, nullptr, nullptr);
            if (context && destroy_context) destroy_context(display, context);
            if (surface && destroy_surface) destroy_surface(display, surface);
            if (terminate) {
                std::lock_guard<std::mutex> lock(egl_displays_mutex);
                const auto found = egl_displays.find(display);
                if (found != egl_displays.end() && --found->second == 0) {
                    terminate(display); egl_displays.erase(found);
                }
            }
        }
        if (gl_library) dlclose(gl_library);
        if (library) dlclose(library);
    }

    template<class Function> void load(Function& target, const char* name) {
        target = function_cast<Function>(dlsym(library, name));
        if (!target) throw GpuError(std::string("Missing EGL entry point: ") + name);
    }
    bool open_display(Display candidate) {
        if (!candidate) return false;
        std::lock_guard<std::mutex> lock(egl_displays_mutex);
        const auto found = egl_displays.find(candidate);
        if (found != egl_displays.end()) {
            ++found->second; display = candidate; return true;
        }
        Int major = 0, minor = 0;
        if (!initialize_display(candidate, &major, &minor)) return false;
        egl_displays.emplace(candidate, 1);
        display = candidate;
        return true;
    }
    void initialize() {
        library = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!library) throw GpuError("EGL runtime (libEGL.so.1) is unavailable");
        gl_library = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
        load(get_proc, "eglGetProcAddress"); load(get_display, "eglGetDisplay");
        load(initialize_display, "eglInitialize"); load(terminate, "eglTerminate");
        load(bind_api, "eglBindAPI"); load(choose_config, "eglChooseConfig");
        load(create_surface, "eglCreatePbufferSurface"); load(destroy_surface, "eglDestroySurface");
        load(create_context, "eglCreateContext"); load(destroy_context, "eglDestroyContext");
        load(make_current, "eglMakeCurrent"); load(query_string, "eglQueryString"); load(get_error, "eglGetError");
        const char* client = query_string(nullptr, 0x3055); // EGL_EXTENSIONS
        const std::string extensions = client ? client : "";
        using PlatformDisplay = Display (*)(unsigned int, void*, const Int*);
        const auto platform = function_cast<PlatformDisplay>(get_proc("eglGetPlatformDisplayEXT"));
        // Prefer enumerated non-software devices. A headless GLVND install can
        // list Mesa's software device before an available NVIDIA device.
        std::vector<void*> software_devices;
        if (platform && extensions.find("EGL_EXT_platform_device") != std::string::npos) {
            using QueryDevices = Boolean (*)(Int, void**, Int*);
            using QueryDeviceString = const char* (*)(void*, Int);
            const auto query = function_cast<QueryDevices>(get_proc("eglQueryDevicesEXT"));
            const auto device_string = function_cast<QueryDeviceString>(get_proc("eglQueryDeviceStringEXT"));
            if (query) {
                void* devices[16]{}; Int count = 0;
                if (query(16, devices, &count)) {
                    for (Int i = 0; i < std::min(count, 16) && !display; ++i) {
                        const char* value = device_string ? device_string(devices[i], 0x3055) : nullptr;
                        if (value && std::string(value).find("EGL_MESA_device_software") != std::string::npos)
                            software_devices.push_back(devices[i]);
                        else open_display(platform(0x313F, devices[i], nullptr));
                    }
                }
            }
        }
        if (!display) open_display(get_display(nullptr));
        if (!display && platform)
            for (auto device : software_devices) {
                if (open_display(platform(0x313F, device, nullptr))) break;
            }
        if (!display && platform && extensions.find("EGL_MESA_platform_surfaceless") != std::string::npos)
            open_display(platform(0x31DD, nullptr, nullptr));
        if (!display) throw GpuError("No EGL display could initialize (default, device, or surfaceless)");
        if (!bind_api(0x30A2)) throw GpuError("EGL desktop OpenGL is unavailable"); // EGL_OPENGL_API
        const Int config_attributes[] = {0x3033, 1, 0x3040, 8, // PBUFFER_BIT, OPENGL_BIT
                                         0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038};
        Config config = nullptr; Int count = 0;
        if (!choose_config(display, config_attributes, &config, 1, &count) || count != 1)
            throw GpuError("EGL has no RGBA8 OpenGL pbuffer configuration");
        const Int surface_attributes[] = {0x3057, 1, 0x3056, 1, 0x3038};
        surface = create_surface(display, config, surface_attributes);
        if (!surface) throw GpuError("Could not create the private EGL pbuffer");
        const Int context_attributes[] = {0x3098, 3, 0x30FB, 3, 0x30FD, 1, 0x3038};
        context = create_context(display, config, nullptr, context_attributes);
        if (!context || !make_current(display, surface, surface, context))
            throw GpuError("Could not create or activate an EGL OpenGL 3.3 core context");
    }
    void* resolve(const char* name) {
        const auto address = get_proc(name);
        if (address) return function_cast<void*>(address);
        return gl_library ? dlsym(gl_library, name) : nullptr;
    }
};
#endif

GlContext::GlContext() : impl_(std::make_unique<Impl>()) {}
GlContext::~GlContext() = default;

void GlContext::initialize(GpuInfo& info) {
    impl_->initialize();
#define REAMIER_GL_LOAD(result, name, args) \
    gl.name = function_cast<GlApi::name##Proc>(impl_->resolve("gl" #name)); \
    if (!gl.name) throw GpuError("Missing OpenGL entry point: gl" #name);
    REAMIER_GL_FUNCTIONS(REAMIER_GL_LOAD)
#undef REAMIER_GL_LOAD
    const auto string = [&](GLenum key) {
        const auto value = gl.GetString(key);
        return value ? std::string(reinterpret_cast<const char*>(value)) : std::string{};
    };
    info.vendor = string(0x1F00); info.renderer = string(0x1F01); info.version = string(0x1F02);
    GLint major = 0, minor = 0;
    gl.GetIntegerv(0x821B, &major); gl.GetIntegerv(0x821C, &minor);
    if (major < 3 || (major == 3 && minor < 3)) throw GpuError("OpenGL 3.3 or newer is required");
    const auto identity = lowercase(info.vendor + " " + info.renderer);
    info.software = contains_any(identity, {"llvmpipe", "softpipe", "swrast", "software", "swiftshader",
                                           "gdi generic", "basic render", "lavapipe", "warp", "offscreen"});
    // Conservative identification: unknown/virtual providers are not advertised
    // as hardware. The full driver identity is retained for review and testing.
    info.hardware = !info.software && !contains_any(identity, {"virgl", "svga3d", "virtualbox"})
        && contains_any(identity, {"nvidia", "intel", "amd", "ati technologies", "apple", "qualcomm", "adreno", "mali"});
}

} // namespace reamier::detail
