// SPDX-License-Identifier: GPL-3.0-or-later
// Earlier portions remain available under LICENSE.Unlicense.
#include "gpu_compositor.hpp"
#include "gl_context.hpp"
#include "render_parameters.hpp"
#include "mlt_scene.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <sstream>
#include <thread>

namespace reamier::detail {
namespace {
#if defined(REAMIER_GPU_TEST_HOOKS)
std::atomic<int> test_passes_until_failure{-1};
#endif
constexpr GLenum texture_2d = 0x0DE1, rgba = 0x1908, unsigned_byte = 0x1401,
                 float_type = 0x1406, framebuffer = 0x8D40, color_attachment = 0x8CE0;
static_assert(5 * 16 * RendererLimits::max_canvas_pixels + 4 * RendererLimits::max_source_pixels
                  < RendererLimits::max_working_buffer_bytes,
              "Explicit GL textures must fit the one-GiB allocation budget");
// Driver allocations are separate. CPU transfer storage holds at most one
// decoded straight source frame, then one owned output frame at readback.

constexpr const char* vertex_source = R"GLSL(#version 330 core
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

constexpr const char* fragment_source = R"GLSL(#version 330 core
uniform sampler2D image_a;
uniform sampler2D image_b;
uniform sampler2D mask_image;
uniform int operation;
uniform float amount;
uniform vec2 canvas_size;
uniform ivec2 source_size;
uniform vec2 inverse_scale;
uniform vec2 translation;
uniform vec4 inverse_transform;
uniform vec2 parent_offset;
uniform ivec4 fit_bounds;
out vec4 result;
uniform int in_space, out_space, depth_code, managed;
float decode_channel(float x) {
    if (in_space==1) return x<=0.04045 ? x/12.92 : pow((x+.055)/1.055,2.4);
    if (in_space==3) return x<.081 ? x/4.5 : pow((x+.099)/1.099,1./.45);
    return x;
}
float encode_channel(float x) {
    if (out_space==1) return x<=.0031308 ? 12.92*x : 1.055*pow(x,1./2.4)-.055;
    if (out_space==3) return x<.018 ? 4.5*x : 1.099*pow(x,.45)-.099;
    return x;
}
vec4 convert_pixel(vec4 p) {
    if (p.a<=0.) return vec4(0.);
    vec3 v=p.rgb/p.a;
    if (in_space!=out_space) {
        v=vec3(decode_channel(v.r),decode_channel(v.g),decode_channel(v.b));
        if (in_space==4) v=v*mat3(1.70505154,-.62179068,-.08325840,
            -.13025714,1.14080269,-.01054853,-.02400328,-.12896898,1.15297175);
        if (out_space==4) v=v*mat3(.61309740,.33952315,.04737945,
            .07019372,.91635388,.01345240,.02061559,.10956977,.86981463);
        v=vec3(encode_channel(v.r),encode_channel(v.g),encode_channel(v.b));
    }
    vec4 q=vec4(v,p.a);
    if (depth_code<=2) {
        float m=depth_code==1 ? 255. : 65535.;
        q=floor(clamp(q,0.,1.)*m+.5)/m;
    } else if (depth_code==3) {
        q=clamp(q,-65504.,65504.);
        vec4 stepSize=exp2(floor(log2(max(abs(q),vec4(1./16384.))))-10.);
        q=roundEven(q/stepSize)*stepSize;
    }
    return vec4(q.rgb*q.a,q.a);
}


vec4 fetch_pixel(ivec2 p, bool source) {
    ivec2 size = source ? source_size : ivec2(canvas_size);
    if (source) {
        p = clamp(p, ivec2(0), size - 1);
    } else if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, size))) {
        return vec4(0.0);
    }
    vec4 value = texelFetch(image_a, p, 0);
    if (source) value.rgb *= value.a;
    return value;
}
vec4 bilinear(vec2 p, bool source) {
    ivec2 base = ivec2(floor(p));
    vec2 f = p - vec2(base);
    vec4 top = fetch_pixel(base, source) * (1.0 - f.x)
             + fetch_pixel(base + ivec2(1, 0), source) * f.x;
    vec4 bottom = fetch_pixel(base + ivec2(0, 1), source) * (1.0 - f.x)
                + fetch_pixel(base + ivec2(1, 1), source) * f.x;
    return top * (1.0 - f.y) + bottom * f.y;
}
void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    if (operation == 0) {
        if (pixel.x < fit_bounds.x || pixel.y < fit_bounds.y ||
            pixel.x >= fit_bounds.z || pixel.y >= fit_bounds.w) {
            result = vec4(0.0);
        } else {
            vec2 p = (gl_FragCoord.xy - canvas_size * 0.5) * inverse_scale
                     + vec2(source_size) * 0.5 - 0.5;
            result = bilinear(p, true);
        }
    } else if (operation == 3) {
        vec2 d = gl_FragCoord.xy - canvas_size * 0.5 - translation;
        vec2 p = vec2(dot(inverse_transform.xy, d), dot(inverse_transform.zw, d))
                 + parent_offset + canvas_size * 0.5 - 0.5;
        result = any(lessThan(p,vec2(-1))) || any(greaterThan(p,canvas_size)) ? vec4(0.0) : bilinear(p, false);
    } else {
        vec4 a = texelFetch(image_a, pixel, 0);
        if (operation == 8) result=convert_pixel(a);
        else if (operation == 1) result = a * amount;
        else if (operation == 2) result = vec4(managed!=0 ? a.rgb*amount : min(a.rgb * amount, vec3(a.a)), a.a);
        else if (operation == 4) result = a * (1.0 - amount) + texelFetch(image_b, pixel, 0) * amount;
        else if (operation == 7) result = mix(a, texelFetch(image_b, pixel, 0), amount * texelFetch(mask_image, pixel, 0).a);
        else if (operation == 6) result = a + texelFetch(image_b, pixel, 0) * (1.0 - a.a);
        else {
            vec4 q = floor(clamp(a, 0.0, 1.0) * 255.0 + 0.5);
            result = vec4(min(q.rgb, vec3(q.a)), q.a) / 255.0;
        }
    }
}
)GLSL";

class Engine {
    GraphPool graphs;
public:
    GlContext context;
    GlApi& gl = context.gl;
    GLuint program = 0, vao = 0, fbo = 0, source = 0;
    std::array<GLuint, 5> textures{};
    int width = 0, height = 0, source_width = 0, source_height = 0, max_texture_size = 0;
    GLint op = -1, factor = -1, canvas = -1, source_size = -1, inverse_scale = -1,
          translation = -1, parent_offset = -1, inverse_transform = -1, bounds = -1;

    ~Engine() {
        // Engine is created and destroyed only inside its dedicated worker.
        if (gl.DeleteTextures) {
            release_extra();
            gl.DeleteTextures(static_cast<GLsizei>(textures.size()), textures.data());
            if (source) gl.DeleteTextures(1, &source);
        }
        if (fbo && gl.DeleteFramebuffers) gl.DeleteFramebuffers(1, &fbo);
        if (vao && gl.DeleteVertexArrays) gl.DeleteVertexArrays(1, &vao);
        if (program && gl.DeleteProgram) gl.DeleteProgram(program);
    }

    void check(const char* operation) {
        const GLenum error = gl.GetError();
        if (error) {
            std::ostringstream text;
            text << operation << " failed (OpenGL error 0x" << std::hex << error << ')';
            throw GpuError(text.str());
        }
    }

    GLuint shader(GLenum kind, const char* text) {
        GLuint value = gl.CreateShader(kind);
        if (!value) throw GpuError("Could not allocate an OpenGL shader");
        gl.ShaderSource(value, 1, &text, nullptr);
        gl.CompileShader(value);
        GLint status = 0;
        gl.GetShaderiv(value, 0x8B81, &status);
        if (!status) {
            char log[4096]{};
            gl.GetShaderInfoLog(value, sizeof(log), nullptr, log);
            gl.DeleteShader(value);
            throw GpuError(std::string("OpenGL shader compilation failed: ") + log);
        }
        return value;
    }

    void initialize(GpuInfo& info, bool allow_software) {
        context.initialize(info);
        if (info.software && !allow_software)
            throw GpuError("Software OpenGL is not enabled: " + info.renderer);
        if (!info.hardware && !info.software)
            throw GpuError("OpenGL device cannot be identified as hardware or a supported software provider: " + info.renderer);
        gl.GetIntegerv(0x0D33, &max_texture_size);
        gl.Disable(0x0BE2); // GL_BLEND: premultiplied composition is explicit in the shader.
        gl.Disable(0x0BD0); // GL_DITHER
        gl.Disable(0x8DB9); // GL_FRAMEBUFFER_SRGB: preserve the existing encoded-RGB contract.
        gl.Disable(0x0B71); // GL_DEPTH_TEST
        gl.Disable(0x0C11); // GL_SCISSOR_TEST
        gl.PixelStorei(0x0CF5, 1); // GL_UNPACK_ALIGNMENT
        gl.PixelStorei(0x0D05, 1); // GL_PACK_ALIGNMENT
        const GLuint vertex = shader(0x8B31, vertex_source);
        GLuint fragment = 0;
        try { fragment = shader(0x8B30, fragment_source); }
        catch (...) { gl.DeleteShader(vertex); throw; }
        program = gl.CreateProgram();
        gl.AttachShader(program, vertex); gl.AttachShader(program, fragment); gl.LinkProgram(program);
        gl.DeleteShader(vertex); gl.DeleteShader(fragment);
        GLint linked = 0; gl.GetProgramiv(program, 0x8B82, &linked);
        if (!linked) {
            char log[4096]{}; gl.GetProgramInfoLog(program, sizeof(log), nullptr, log);
            throw GpuError(std::string("OpenGL shader link failed: ") + log);
        }
        gl.UseProgram(program);
        gl.Uniform1i(gl.GetUniformLocation(program, "image_a"), 0);
        gl.Uniform1i(gl.GetUniformLocation(program, "image_b"), 1);
        gl.Uniform1i(gl.GetUniformLocation(program, "mask_image"), 2);
        op = gl.GetUniformLocation(program, "operation");
        factor = gl.GetUniformLocation(program, "amount");
        canvas = gl.GetUniformLocation(program, "canvas_size");
        source_size = gl.GetUniformLocation(program, "source_size");
        inverse_scale = gl.GetUniformLocation(program, "inverse_scale");
        translation = gl.GetUniformLocation(program, "translation");
        parent_offset = gl.GetUniformLocation(program,"parent_offset");
        inverse_transform = gl.GetUniformLocation(program, "inverse_transform");
        bounds = gl.GetUniformLocation(program, "fit_bounds");
        gl.GenVertexArrays(1, &vao); gl.BindVertexArray(vao);
        gl.GenFramebuffers(1, &fbo);
        gl.GenTextures(1, &source);
        check("OpenGL compositor initialization");
        info.available = true;
    }

    void bind_target(GLuint target) {
        gl.BindFramebuffer(framebuffer, fbo);
        gl.FramebufferTexture2D(framebuffer, color_attachment, texture_2d, target, 0);
        if (gl.CheckFramebufferStatus(framebuffer) != 0x8CD5)
            throw GpuError("OpenGL RGBA32F render target is incomplete");
    }

    void configure_texture(GLuint texture) {
        gl.BindTexture(texture_2d, texture);
        gl.TexParameteri(texture_2d, 0x2801, 0x2600); // MIN_FILTER = NEAREST
        gl.TexParameteri(texture_2d, 0x2800, 0x2600); // MAG_FILTER = NEAREST
        gl.TexParameteri(texture_2d, 0x2802, 0x812F); // WRAP_S = CLAMP_TO_EDGE
        gl.TexParameteri(texture_2d, 0x2803, 0x812F);
    }

    void prepare_canvas(int w, int h) {
        if (w > max_texture_size || h > max_texture_size)
            throw GpuError("Canvas exceeds the OpenGL driver's maximum texture size");
        if (width != w || height != h) {
            release_extra();
            gl.DeleteTextures(static_cast<GLsizei>(textures.size()), textures.data());
            textures.fill(0);
            gl.GenTextures(static_cast<GLsizei>(textures.size()), textures.data());
            gl.ActiveTexture(0x84C0);
            for (auto texture : textures) {
                configure_texture(texture);
                gl.TexImage2D(texture_2d, 0, 0x8814, w, h, 0, rgba, float_type, nullptr); // RGBA32F
                check("OpenGL canvas allocation");
                bind_target(texture);
            }
            width = w; height = h;
        }
        gl.Viewport(0, 0, width, height);
        gl.UseProgram(program); gl.BindVertexArray(vao);
        gl.Uniform2f(canvas, static_cast<float>(width), static_cast<float>(height));
    }

    void clear(GLuint target) {
        bind_target(target); gl.ClearColor(0, 0, 0, 0); gl.Clear(0x4000);
        check("OpenGL transparent clear");
    }

    void pass(int operation, GLuint a, GLuint b, GLuint target, float amount = 1) {
        if (target == a || (b && target == b)) throw GpuError("OpenGL texture feedback was prevented");
        bind_target(target);
        gl.ActiveTexture(0x84C0); gl.BindTexture(texture_2d, a);
        gl.ActiveTexture(0x84C1); gl.BindTexture(texture_2d, b);
        gl.Uniform1i(op, operation); gl.Uniform1f(factor, amount);
        gl.DrawArrays(0x0004, 0, 3);
        check("OpenGL render pass");
#if defined(REAMIER_GPU_TEST_HOOKS)
        if (test_passes_until_failure.load() >= 0 && test_passes_until_failure.fetch_sub(1) == 0)
            throw GpuError("Injected OpenGL failure after a render pass");
#endif
    }

    void fit(const DecodedFrame& image, FitMode mode, GLuint target) {
        if (image.width <= 0 || image.height <= 0 || image.width > max_texture_size || image.height > max_texture_size)
            throw GpuError("Source exceeds the OpenGL driver's supported texture dimensions");
        if (image.rgba.size() != static_cast<std::size_t>(image.width) * image.height * 4)
            throw RenderError(RenderErrorCode::decode_failed, "Decoded frame has an invalid RGBA byte count");
        if ((textures.size()+extra.size())*16ULL*width*height + 4ULL*image.width*image.height >
            RendererLimits::max_working_buffer_bytes) throw GpuError("Source and group textures exceed budget");
        gl.ActiveTexture(0x84C0); configure_texture(source);
        if (source_width != image.width || source_height != image.height) {
            gl.TexImage2D(texture_2d, 0, 0x8058, image.width, image.height, 0, rgba, unsigned_byte, image.rgba.data());
            source_width = image.width; source_height = image.height;
        } else {
            gl.TexSubImage2D(texture_2d, 0, 0, 0, image.width, image.height, rgba, unsigned_byte, image.rgba.data());
        }
        check("OpenGL source upload");
        double sx = static_cast<double>(width) / image.width;
        double sy = static_cast<double>(height) / image.height;
        if (mode == FitMode::contain) sx = sy = std::min(sx, sy);
        else if (mode == FitMode::cover) sx = sy = std::max(sx, sy);
        else if (mode == FitMode::original) sx = sy = 1;
        // CPU-double coverage tests keep hard fit edges identical even when a
        // shader's float coordinate is exactly on a half-pixel boundary.
        const auto coverage = [](int canvas, int source, double scale) {
            std::pair<int, int> result{canvas, canvas};
            for (int pixel = 0; pixel < canvas; ++pixel) {
                const double at = (pixel + 0.5 - canvas * 0.5) / scale + source * 0.5 - 0.5;
                if (at >= -0.5 && at < source - 0.5) {
                    if (result.first == canvas) result.first = pixel;
                    result.second = pixel + 1;
                }
            }
            return result;
        };
        const auto x = coverage(width, image.width, sx), y = coverage(height, image.height, sy);
        gl.Uniform4i(bounds, x.first, y.first, x.second, y.second);
        gl.Uniform2i(source_size, image.width, image.height);
        gl.Uniform2f(inverse_scale, static_cast<float>(1 / sx), static_cast<float>(1 / sy));
        pass(0, source, 0, target);
    }

    void apply_opacity(GLuint& texture, GLuint& scratch, double value) {
        validate_opacity(value);
        if (value == 1) return;
        pass(1, texture, 0, scratch, static_cast<float>(value)); std::swap(texture, scratch);
    }

    const Bridge* bridge=nullptr;
    void bridge_pass(GLuint target,Time at,const Effect* fx,int src,Working dst) {
        if (!bridge || !*bridge) throw GpuError("No CPU bridge");
        if ((textures.size()+extra.size()+2)*16ULL*width*height > RendererLimits::max_working_buffer_bytes)
            throw GpuError("CPU bridge exceeds working memory");
        std::vector<float> pixels(std::size_t(width)*height*4);
        bind_target(target);
        gl.ReadPixels(0,0,width,height,rgba,float_type,pixels.data());
        check("CPU bridge readback");
        (*bridge)(pixels,at,fx,src,dst);
        gl.ActiveTexture(0x84C0);
        gl.BindTexture(texture_2d,target);
        gl.TexSubImage2D(texture_2d,0,0,0,width,height,rgba,float_type,pixels.data());
        check("CPU bridge upload");
    }
    void convert(GLuint& target,GLuint& scratch,int src,Working dst,Boundary mode=automatic_view) {
        if (needs_view(src,dst.space,mode)) {
            bridge_pass(target,{},nullptr,src,dst);
            return;
        }
        gl.Uniform1i(gl.GetUniformLocation(program,"in_space"),mode==bypass_color ? dst.space : src);
        gl.Uniform1i(gl.GetUniformLocation(program,"out_space"),dst.space);
        gl.Uniform1i(gl.GetUniformLocation(program,"depth_code"),dst.depth);
        pass(8,target,0,scratch);
        std::swap(target,scratch);
    }
    void effects(Time at,Working profile,GLuint& texture, GLuint& scratch, const std::vector<Effect>& values) {
        for (const auto& effect : values) {
            if (!effect.enabled) continue;
            if (effect.service.rfind("openfx.",0)==0) {
                bridge_pass(texture,at,&effect,profile.space,profile);
            } else if (effect.service == "reamier.opacity") {
                check_parameters(effect, {"value"});
                apply_opacity(texture, scratch, parameter(effect, "value", 1, 0, 1));
            } else if (effect.service == "reamier.brightness") {
                check_parameters(effect, {"gain"});
                pass(2, texture, 0, scratch, static_cast<float>(parameter(effect, "gain", 1, 0, 4)));
                std::swap(texture, scratch);
            } else if (effect.service == "reamier.parent") {
                const auto& m = effect.affine;
                gl.Uniform2f(translation,0,0);
                gl.Uniform2f(parent_offset,float(m[2]),float(m[5]));
                gl.Uniform4f(inverse_transform,float(m[0]),float(m[1]),float(m[3]),float(m[4]));
                pass(3,texture,0,scratch);
                std::swap(texture,scratch);
                gl.Uniform2f(parent_offset,0,0);
            } else if (effect.service == "reamier.transform") {
                check_parameters(effect, {"translate_x", "translate_y", "scale_x", "scale_y", "rotation_degrees"});
                const double tx = parameter(effect, "translate_x", 0, -16384, 16384);
                const double ty = parameter(effect, "translate_y", 0, -16384, 16384);
                const double sx = parameter(effect, "scale_x", 1, 0.01, 16);
                const double sy = parameter(effect, "scale_y", 1, 0.01, 16);
                const double angle = parameter(effect, "rotation_degrees", 0, -3600, 3600) * 3.14159265358979323846 / 180;
                if (tx == 0 && ty == 0 && sx == 1 && sy == 1 && angle == 0) continue;
                const double cosine = std::cos(angle), sine = std::sin(angle);
                gl.Uniform2f(translation, static_cast<float>(tx), static_cast<float>(ty));
                gl.Uniform4f(inverse_transform, static_cast<float>(cosine / sx), static_cast<float>(sine / sx),
                            static_cast<float>(-sine / sy), static_cast<float>(cosine / sy));
                pass(3, texture, 0, scratch); std::swap(texture, scratch);
            } else throw RenderError(RenderErrorCode::unsupported_effect, "Unsupported enabled effect: " + effect.service);
        }
    }

    // The slots below base are live in the caller. Each nested group can reuse
    // all slots above its own result, including the caller's unused scratch.
    std::deque<GLuint> extra;
    GLuint& slot(std::size_t index) {
        if (index < textures.size()) return textures[index];
        const auto n = index - textures.size();
        while (extra.size() <= n) {
            if ((textures.size()+extra.size()+1ULL)*width*height*16 +
                4ULL*source_width*source_height > RendererLimits::max_working_buffer_bytes)
                throw GpuError("Nested texture budget exceeded");
            extra.push_back(0);
            gl.GenTextures(1,&extra.back());
            gl.ActiveTexture(0x84C0);
            configure_texture(extra.back());
            gl.TexImage2D(texture_2d,0,0x8814,width,height,0,rgba,float_type,nullptr);
            check("Composition texture");
        }
        return extra[n];
    }
    void release_extra() {
        for (auto texture : extra) gl.DeleteTextures(1,&texture);
        extra.clear();
    }

    void group(const Scene& scene, Time time, const DecodeClip& decode,
               const std::string& owner, const std::string& folder, std::size_t base, int& visits) {
        if (base > 144 || ++visits > 4096) throw GpuError("Excessive group nesting");
        auto& output = slot(base);
        auto& track = slot(base+1);
        auto& first = slot(base+2);
        auto& second = slot(base+3);
        auto& scratch = slot(base+4);
        const auto work=scene.profile(owner);
        clear(output);
        pull_scene(graphs,scene,time,owner,folder,[&](MltTrack& node,bool children) {
            const auto& item=*node.track;
            node.begin=[&,children] {
                if (children) group(scene,time,decode,owner,item.id,base+1,visits);
                else clear(track);
            };
            const auto flush = [&] {
                effects(time,work,track,scratch,evaluated(scene,item.effects,time));
                apply_opacity(track,scratch,item.opacity);
                pass(6,track,output,scratch);
                std::swap(output,scratch);
            };
            const auto image = [&](const Clip& c, std::size_t offset) {
                auto& target = slot(base+offset);
                if (c.kind == LayerKind::media) {
                    auto frame = decode(c,time);
                    if (!frame) { clear(target); return; }
                    fit(*frame,c.fit,target);
                } else if (c.kind == LayerKind::solid) {
                    bind_target(target);
                    gl.ClearColor(float(c.rgb>>16 & 255)/255,float(c.rgb>>8 & 255)/255,float(c.rgb & 255)/255,1);
                    gl.Clear(0x4000);
                } else {
                    const auto local = video_source_time(scene,c,time);
                    group(scene,c.composition_start+local,decode,c.source_id,"",base+offset,visits);
                }
                if (!scene.working.empty()) {
                    const bool child=c.kind==LayerKind::composition;
                    convert(target,scratch,child ? scene.profile(c.source_id).space : 1,work,
                            child ? c.boundary : automatic_view);
                }
                effects(time,work,target,scratch,evaluated(scene,c.effects,time));
                apply_opacity(target,scratch,clip_opacity_at(c,time));
                effects(time,work,target,scratch,inherited(scene,c,time));
            };
            node.draw=[&,image,flush](const Layer& layer) {
                auto& c = *(layer.outgoing ? layer.outgoing : layer.incoming);
                if (c.kind == LayerKind::adjustment) {
                    const auto weight = static_cast<float>(clip_opacity_at(c,time));
                    if (!weight || c.bypass || c.effects.empty()) return;
                    flush();
                    auto mask = inherited(scene,c,time);
                    auto fx = evaluated(scene,c.effects,time);
                    if (c.mask_transform && fx.front().service=="reamier.transform") {
                        mask.insert(mask.begin(),fx.front());
                        fx.erase(fx.begin());
                    }
                    pass(1,output,0,first);
                    effects(time,work,first,scratch,fx);
                    if (!mask.empty()) {
                        bind_target(second);
                        gl.ClearColor(0,0,0,1);
                        gl.Clear(0x4000);
                        effects(time,work,second,scratch,mask);
                        gl.ActiveTexture(0x84C2);
                        gl.BindTexture(texture_2d,second);
                    }
                    pass(mask.empty()?4:7,output,first,scratch,weight);
                    std::swap(output,scratch);
                    gl.ActiveTexture(0x84C2);
                    gl.BindTexture(texture_2d,0);
                    clear(track);
                    return;
                }
                image(c,2);
                if (layer.outgoing && layer.incoming && layer.dissolve) {
                    image(*layer.incoming,3);
                    transition(first,second,static_cast<float>(layer.dissolve->progress(time)),
                               [&](GLuint& a,GLuint& b,float amount) {
                        pass(4,a,b,scratch,amount);
                        std::swap(a,scratch);
                    });
                }
                pass(6,first,track,scratch);
                std::swap(track,scratch);
            };
            node.finish=flush;
        });
        if (folder.empty() && !scene.working.empty()) convert(output,scratch,work.space,work);
    }

    Frame render(const Scene& scene, Time time, const DecodeClip& decode,const Bridge& callback,const PreviewSink& sink) {
        prepare_canvas(scene.width, scene.height);
        bridge=&callback;
        struct Reset { const Bridge*& p; ~Reset(){p=nullptr;} } reset{bridge};
        gl.Uniform1i(gl.GetUniformLocation(program,"managed"),!scene.working.empty());
        int visits = 0;
        graphs.begin_frame(scene);
        group(scene,time,decode,"","",0,visits);
        GLuint output = textures[0], scratch = textures[4];
        if (!scene.working.empty()) convert(output,scratch,scene.profile("").space,{1,1});
        // Explicit half-up byte quantization and canonical transparent pixels.
        pass(5, output, 0, scratch); std::swap(output, scratch);
        bind_target(output);
        GLsync fence = gl.FenceSync(0x9117, 0); // GL_SYNC_GPU_COMMANDS_COMPLETE
        if (!fence) throw GpuError("Could not create the OpenGL completion fence");
        bool complete = false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline) {
            const auto status = gl.ClientWaitSync(fence, 1, 10000000); // flush; at most 10 ms per wait
            if (status == 0x911A || status == 0x911C) { complete = true; break; }
            if (status == 0x911D) break;
        }
        gl.DeleteSync(fence);
        if (!complete) throw GpuError("OpenGL completion fence failed or exceeded two seconds");
        if (direct_preview(bool(sink),true,complete)) {
            sink(output,width,height);
            return {};
        }
        Frame frame{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height * 4)};
        gl.ReadPixels(0, 0, width, height, rgba, unsigned_byte, frame.rgba.data());
        check("OpenGL owned RGBA readback");
        return frame;
    }
};
} // namespace

#if defined(REAMIER_GPU_TEST_HOOKS)
void inject_gpu_failure_for_testing(int passes_before_failure) { test_passes_until_failure = passes_before_failure; }
#endif

class GpuCompositor::Impl {
public:
    explicit Impl(bool allow_software) {
        std::promise<void> initialized;
        auto ready = initialized.get_future();
        worker = std::thread([this, allow_software, done = std::move(initialized)]() mutable {
            std::unique_ptr<Engine> engine;
            try {
                engine = std::make_unique<Engine>();
                engine->initialize(info, allow_software);
            } catch (const std::exception& error) {
                info.error = error.what(); info.available = false; engine.reset();
            } catch (...) {
                info.error = "Unknown OpenGL initialization failure"; info.available = false; engine.reset();
            }
            done.set_value();
            if (!engine) return;
            for (;;) {
                std::function<void(Engine&)> job;
                {
                    std::unique_lock<std::mutex> lock(mutex);
                    changed.wait(lock, [&] { return stopping || !jobs.empty(); });
                    if (stopping && jobs.empty()) break;
                    job = std::move(jobs.front()); jobs.pop_front();
                }
                job(*engine);
            }
            // All GL objects and the context are released on their owner thread.
        });
        ready.get();
    }
    ~Impl() {
        { std::lock_guard<std::mutex> lock(mutex); stopping = true; }
        changed.notify_one();
        if (worker.joinable()) worker.join();
    }
    Frame render(const Scene& scene, Time time, const DecodeClip& decode,const Bridge& callback,const PreviewSink& sink) {
        if (!info.available) throw GpuError(info.error);
        auto task = std::make_shared<std::packaged_task<Frame(Engine&)>>(
            [&](Engine& engine) { return engine.render(scene, time, decode,callback,sink); });
        auto result = task->get_future();
        { std::lock_guard<std::mutex> lock(mutex); jobs.emplace_back([task](Engine& engine) { (*task)(engine); }); }
        changed.notify_one();
        return result.get();
    }
    GpuInfo info;
    std::thread worker;
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::function<void(Engine&)>> jobs;
    bool stopping = false;
};

GpuCompositor::GpuCompositor(bool allow_software) : impl_(std::make_unique<Impl>(allow_software)) {}
GpuCompositor::~GpuCompositor() = default;
const GpuInfo& GpuCompositor::info() const noexcept { return impl_->info; }
Frame GpuCompositor::render(const Scene& scene, Time time, const DecodeClip& decode,const Bridge& callback,const PreviewSink& sink) { return impl_->render(scene, time, decode,callback,sink); }
} // namespace reamier::detail

