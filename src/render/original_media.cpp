// SPDX-License-Identifier: GPL-3.0-or-later
#include "reamier/original_media.hpp"
#include "original_policy.hpp"
#include "idle_threads.hpp"
#include "original_ahead_policy.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavcodec/version.h>
#include <libavformat/avformat.h>
#include <libavformat/version.h>
#include <libavutil/buffer.h>
#include <libavutil/opt.h>
#include <libavutil/display.h>
#include <libavutil/version.h>
#include <libavutil/pixdesc.h>
#include <libavutil/intreadwrite.h>
#include <libswscale/swscale.h>
#include <libswscale/version.h>
}

#include <algorithm>
#include <array>
#include <atomic>
#include <thread>
#include <list>
#include <iterator>
#include <mutex>
#include <condition_variable>
#include <cstdlib>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <deque>
#include <utility>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#include <sys/stat.h>
#endif

namespace reamier::original {
namespace {
using Clock=std::chrono::steady_clock;
ResolveSymbol resolver;
[[noreturn]] void fail(const char* reason) {
    throw RenderError(RenderErrorCode::decode_failed,reason);
}
#ifndef _WIN32
// Preserve existing ELF loadability on distros with a different libav ABI.
// Resolve only the four compile-time ABI names, on first original-media
// use, with the standard loader and no PATH/LD_LIBRARY_PATH changes. Never
// fall across a major version when FFmpeg's public structs may differ.
class PosixLibraries {
    struct Specification { const char* stem; unsigned version; };
    static constexpr std::array<Specification,4> specs{{
        {"avutil",LIBAVUTIL_VERSION_INT},{"avcodec",LIBAVCODEC_VERSION_INT},
        {"avformat",LIBAVFORMAT_VERSION_INT},{"swscale",LIBSWSCALE_VERSION_INT}
    }};
    std::array<void*,specs.size()> handles{};
public:
    PosixLibraries() {
        try {
            std::string configuration;
            for(std::size_t i=0;i<specs.size();++i) {
                const auto& spec=specs[i];
                const std::string stem=spec.stem, major=std::to_string(spec.version>>16);
#ifdef __APPLE__
                const std::string name="lib"+stem+"."+major+".dylib";
#else
                const std::string name="lib"+stem+".so."+major;
#endif
                handles[i]=dlopen(name.c_str(),RTLD_NOW|RTLD_LOCAL);
                if(!handles[i]) throw RenderError(RenderErrorCode::decode_failed,
                    "Original input requires compatible "+name+"; use a build for this FFmpeg ABI");
                const auto version=reinterpret_cast<unsigned(*)()>(dlsym(handles[i],(stem+"_version").c_str()));
                const auto config=reinterpret_cast<const char*(*)()>(dlsym(handles[i],(stem+"_configuration").c_str()));
                if(!version || (version()>>16)!=(spec.version>>16) || version()<spec.version || !config || !config())
                    fail("Original input FFmpeg runtime version is incompatible");
                if(i && configuration!=config()) fail("Original input FFmpeg libraries do not have one coherent build");
                configuration=config();
            }
        } catch(...) { close(); throw; }
    }
    ~PosixLibraries(){ close(); }
    void* symbol(const char* library,const char* name) const {
        for(std::size_t i=0;i<specs.size();++i)
            if(std::string_view(library)==specs[i].stem) return dlsym(handles[i],name);
        return nullptr;
    }
private:
    void close() noexcept {
        for(auto h=handles.rbegin();h!=handles.rend();++h) if(*h) dlclose(*h);
    }
};
#endif

#define DIRECT_APIS(X) \
    X(avformat,avformat_alloc_context) X(avformat,avformat_open_input) X(avformat,avformat_close_input) \
    X(avformat,avformat_find_stream_info) X(avformat,av_read_frame) X(avformat,av_seek_frame) \
    X(avformat,avformat_index_get_entry_from_timestamp) \
    X(avcodec,avcodec_find_decoder) X(avcodec,avcodec_alloc_context3) X(avcodec,avcodec_free_context) \
    X(avcodec,avcodec_parameters_to_context) X(avcodec,avcodec_open2) X(avcodec,avcodec_receive_frame) \
    X(avcodec,avcodec_send_packet) X(avcodec,avcodec_flush_buffers) X(avcodec,av_packet_alloc) \
    X(avcodec,av_packet_free) X(avcodec,av_packet_unref) X(avcodec,av_packet_get_side_data) \
    X(avutil,av_dict_set) X(avutil,av_dict_free) X(avutil,av_dict_get) X(avutil,av_frame_alloc) \
    X(avutil,av_frame_free) X(avutil,av_frame_unref) X(avutil,av_frame_move_ref) X(avutil,av_frame_clone) \
    X(avutil,av_pix_fmt_desc_get) X(avutil,av_display_rotation_get) X(avutil,av_frame_get_side_data) \
    X(swscale,sws_getCachedContext) X(swscale,sws_getCoefficients) X(swscale,sws_setColorspaceDetails) \
    X(swscale,sws_scale) X(swscale,sws_freeContext)

// libswscale 9+ exposes the frame-aware dynamic conversion path used by
// current FFmpeg CLI. Old ABIs use the established legacy matrix converter.
#define FRAME_SCALER_APIS(X) X(avutil,av_frame_ref) X(avutil,av_buffer_create) \
    X(swscale,sws_alloc_context) X(swscale,sws_scale_frame)
#if LIBSWSCALE_VERSION_MAJOR < 9
#define STATIC_SCALER_APIS(X) X(avutil,av_opt_set_int) X(swscale,sws_init_context)
#else
#define STATIC_SCALER_APIS(X)
#endif
struct Api {
#define FIELD(lib,fn) decltype(&::fn) fn=nullptr;
    DIRECT_APIS(FIELD)
    FRAME_SCALER_APIS(FIELD)
    STATIC_SCALER_APIS(FIELD)
#undef FIELD
    Api() {
#ifdef _WIN32
        if(!resolver) fail("Original FFmpeg runtime is unavailable");
#define BIND(lib,fn) fn=reinterpret_cast<decltype(fn)>(resolver(#lib,#fn)); if(!fn) fail("Original FFmpeg runtime API is incomplete");
#else
        static const PosixLibraries runtime;
#define BIND(lib,fn) fn=reinterpret_cast<decltype(fn)>(runtime.symbol(#lib,#fn)); if(!fn) fail("Original FFmpeg runtime API is incomplete");
#endif
        DIRECT_APIS(BIND)
        FRAME_SCALER_APIS(BIND)
        STATIC_SCALER_APIS(BIND)
#undef BIND
    }
};
#undef DIRECT_APIS
#undef FRAME_SCALER_APIS
#undef STATIC_SCALER_APIS
Rational ratio(AVRational value) {
    return value.num>0 && value.den>0?Rational(value.num,value.den):Rational(0);
}
bool square(AVRational value) {
    return value.num==0 || (value.num>0 && value.num==value.den);
}
bool expected_primaries(AVColorPrimaries value) {
    return value==AVCOL_PRI_UNSPECIFIED || value==AVCOL_PRI_BT709;
}
bool expected_transfer(AVColorTransferCharacteristic value) {
    return value==AVCOL_TRC_UNSPECIFIED || value==AVCOL_TRC_BT709 || value==AVCOL_TRC_IEC61966_2_1 ||
        value==AVCOL_TRC_GAMMA22 || value==AVCOL_TRC_SMPTE170M;
}
// Input exactly one already established local regular path, not a URL, device,
// playlist, image sequence or FFmpeg demuxer with external references.
const char* formats="mov,matroska,webm,avi,png_pipe,jpeg_pipe,bmp_pipe,tiff_pipe,exr_pipe,wav,flac,mp3,ogg,aac,aiff";
struct Input {
    Api api;
    AVFormatContext* media=nullptr;
    Cancel cancel;
    Clock::time_point deadline{};
    Input(const Input&)=delete;
    Input& operator=(const Input&)=delete;
    explicit Input(const std::string& path,Cancel cancelled) {
        try {
            arm(std::move(cancelled));
            media=api.avformat_alloc_context();
            if(!media) fail("Cannot allocate original media input");
            media->interrupt_callback={interrupt,this};
            media->probesize=4*1024*1024;
            media->max_analyze_duration=AV_TIME_BASE;
            media->max_probe_packets=256;
            AVDictionary* opts=nullptr;
            api.av_dict_set(&opts,"protocol_whitelist","file",0);
            api.av_dict_set(&opts,"format_whitelist",formats,0);
            api.av_dict_set(&opts,"enable_drefs","0",0);
            const int opened=api.avformat_open_input(&media,path.c_str(),nullptr,&opts);
            api.av_dict_free(&opts);
            if(opened<0 || api.avformat_find_stream_info(media,nullptr)<0)
                failed("Could not open or inspect this original video");
            cancel={};
        } catch(...) { if(media) api.avformat_close_input(&media); throw; }
    }
    ~Input(){ if(media) api.avformat_close_input(&media); }
    static int interrupt(void* p) noexcept {
        const auto& in=*static_cast<const Input*>(p);
        return Clock::now()>=in.deadline || (in.cancel && in.cancel());
    }
    void arm(Cancel requested) {
        cancel=std::move(requested);
        deadline=Clock::now()+std::chrono::seconds(15);
    }
    [[noreturn]] void failed(const char* reason) {
        if(cancel && cancel()) throw RenderError(RenderErrorCode::cancelled,"Original video request superseded");
        if(Clock::now()>=deadline) fail("Original video open/seek exceeded its time budget");
        fail(reason);
    }
};

int turn(Api& api,const std::uint8_t* data,std::size_t size) {
    if(size!=9*sizeof(std::int32_t)) fail("Unsupported original video display transform");
    std::int32_t m[9];
    std::memcpy(m,data,sizeof(m));
    // Only unscaled, unmirrored right-angle rotation. No reinterpretation of
    // an arbitrary affine matrix or non-square sample geometry.
    constexpr std::int32_t one=1<<16;
    if(m[2] || m[5] || m[6] || m[7] || m[8]!=(1<<30) ||
       (m[0]!=0 && std::abs(std::int64_t(m[0]))!=one) ||
       (m[1]!=0 && std::abs(std::int64_t(m[1]))!=one) ||
       (m[3]!=0 && std::abs(std::int64_t(m[3]))!=one) ||
       (m[4]!=0 && std::abs(std::int64_t(m[4]))!=one) ||
       (std::int64_t(m[0])*m[4]-std::int64_t(m[1])*m[3])!=std::int64_t(one)*one)
        fail("Unsupported original video display transform");
    const double angle=api.av_display_rotation_get(m);
    if(!std::isfinite(angle)) fail("Invalid original video display rotation");
    return (int(std::lround(angle/90))+4)%4;
}
int rotation(Api& api,const AVStream& stream) {
    for(int i=0;i<stream.codecpar->nb_coded_side_data;++i) {
        const auto& s=stream.codecpar->coded_side_data[i];
        if(s.type==AV_PKT_DATA_DISPLAYMATRIX) return turn(api,s.data,s.size);
    }
#if LIBAVFORMAT_VERSION_MAJOR < 62
    // Some older libavformat builds still expose rotation on the stream.
    for(int i=0;i<stream.nb_side_data;++i) {
        const auto& s=stream.side_data[i];
        if(s.type==AV_PKT_DATA_DISPLAYMATRIX) return turn(api,s.data,s.size);
    }
#endif
    if(const auto* rotate=api.av_dict_get(stream.metadata,"rotate",nullptr,0);
       rotate && rotate->value && std::string_view(rotate->value)!="0")
        fail("Original video rotation metadata needs a display matrix");
    return 0;
}
void dimensions(int width,int height) {
    if(width<=0 || height<=0 || width>RendererLimits::max_source_dimension ||
        height>RendererLimits::max_source_dimension ||
        std::uint64_t(width)*height>RendererLimits::max_source_pixels)
        fail("Original video dimensions exceed the decoding limit");
}
void color_policy(AVColorPrimaries primaries,AVColorTransferCharacteristic transfer) {
    if(!expected_primaries(primaries) || !expected_transfer(transfer))
        fail("Original video color format requires explicit conversion (HDR or unsupported SDR profile)");
}
int matrix(AVColorSpace space) {
    switch(space) {
    case AVCOL_SPC_BT709: return SWS_CS_ITU709;
    case AVCOL_SPC_FCC: return SWS_CS_FCC;
    case AVCOL_SPC_SMPTE240M: return SWS_CS_SMPTE240M;
    case AVCOL_SPC_RGB: case AVCOL_SPC_UNSPECIFIED: case AVCOL_SPC_BT470BG: case AVCOL_SPC_SMPTE170M:
        return SWS_CS_ITU601;
    default: fail("Original video color matrix is unsupported");
    }
}
bool video(const AVStream& s) {
    return s.codecpar->codec_type==AVMEDIA_TYPE_VIDEO && !(s.disposition & AV_DISPOSITION_ATTACHED_PIC);
}
constexpr char auxiliary_alpha[]="Original video alpha uses an unsupported auxiliary track or packet";
constexpr char packed_alpha_missing[]="Original video alpha was declared but the decoder did not return an alpha plane";
constexpr char premultiplied_alpha[]="Original video alpha is premultiplied; direct input requires straight alpha";
constexpr char layered_hevc[]="Original video alpha or multilayer HEVC requires explicit conversion";

bool alpha_pixels(Api& api,int format) {
    const auto* desc=api.av_pix_fmt_desc_get(static_cast<AVPixelFormat>(format));
    return desc && (desc->flags&AV_PIX_FMT_FLAG_ALPHA);
}
// HEVC base-layer decoding may intentionally drop an auxiliary alpha layer.
// This guard is deliberately not an HEVC alpha classifier: other multilayer
// arrangements (e.g. multiview) also cannot be faithfully presented here.
bool extra_hevc_layer(const std::uint8_t* nal,std::size_t bytes) {
    if(bytes<2) return false;
    if(((nal[0]&1)<<5)|(nal[1]>>3)) return true; // nuh_layer_id
    // VPS prefix: 4-bit VPS ID, two flags, then vps_max_layers_minus1.
    return ((nal[0]>>1)&63)==32 && bytes>=4 &&
        (((nal[2]&3)<<4)|(nal[3]>>4))!=0;
}
bool hevc_config_layer(const std::uint8_t* data,std::size_t bytes) {
    if(!data || bytes<23 || data[0]!=1) return false; // HEVCDecoderConfigurationRecord
    const auto arrays=data[22];
    std::size_t offset=23;
    for(unsigned i=0;i<arrays && bytes-offset>=3;++i) {
        const auto count=AV_RB16(data+offset+1);
        offset+=3;
        for(unsigned j=0;j<count && bytes-offset>=2;++j) {
            const auto size=AV_RB16(data+offset);
            offset+=2;
            if(size>bytes-offset) return false; // malformed input handled by libavcodec
            if(extra_hevc_layer(data+offset,size)) return true;
            offset+=size;
        }
    }
    return false;
}
bool hevc_packet_layer(const AVPacket& packet,unsigned length_size) {
    const auto* data=packet.data;
    if(!data || packet.size<2) return false;
    const auto bytes=static_cast<std::size_t>(packet.size);
    if(length_size) {
        for(std::size_t i=0;bytes-i>=length_size;) {
            std::uint32_t size=0;
            for(unsigned n=0;n<length_size;++n) size=(size<<8)|data[i++];
            if(size>bytes-i) break;
            if(extra_hevc_layer(data+i,size)) return true;
            i+=size;
        }
    } else {
        for(std::size_t i=0;bytes-i>=5;++i)
            if(data[i]==0 && data[i+1]==0 && data[i+2]==1 &&
               extra_hevc_layer(data+i+3,bytes-i-3)) return true;
    }
    return false;
}

bool inspect_alpha(Input& in,const AVStream& stream) {
    const auto& c=*stream.codecpar;
    const std::string_view container=in.media->iformat?in.media->iformat->name:"";
    if(container=="matroska,webm") {
        if(const auto* tag=in.api.av_dict_get(stream.metadata,"alpha_mode",nullptr,0);
           tag && tag->value && std::string_view(tag->value)=="1")
            fail(auxiliary_alpha); // libavformat exports AlphaMode != 0 as "1".
    }
    if(c.codec_id==AV_CODEC_ID_HEVC && c.extradata_size>0 &&
       hevc_config_layer(c.extradata,static_cast<std::size_t>(c.extradata_size)))
        fail(layered_hevc);
    // Only explicit alpha-bearing QuickTime tags, not an alpha-capable codec
    // name, an ordinary HEVC/AVC sample entry, or attached cover artwork.
    const bool avid_alpha=c.codec_id==AV_CODEC_ID_MJPEG &&
        (c.codec_tag==AV_RL32("AVDJ") || c.codec_tag==AV_RL32("AVRn"));
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(62,15,100)
    if(c.alpha_mode==AVALPHA_MODE_PREMULTIPLIED) fail(premultiplied_alpha);
    if(c.alpha_mode==AVALPHA_MODE_STRAIGHT) return true;
#endif
    return avid_alpha || alpha_pixels(in.api,c.format);
}
Inspection describe(Input& in,const std::string& path,int ordinal) {
    auto& media=*in.media;
    const AVStream* s=nullptr;
    bool audio=false;
    int seen=0;
    for(unsigned i=0;i<media.nb_streams;++i){
        const auto& stream=*media.streams[i];
        if(video(stream) && seen++==ordinal) s=&stream;
        if(stream.codecpar->codec_type==AVMEDIA_TYPE_AUDIO) audio=true;
    }
    if(!s) {
        if(!seen && audio && ordinal==0) return {{},true};
        fail("The selected original video stream does not exist");
    }
    const auto& c=*s->codecpar;
    (void)inspect_alpha(in,*s);
    dimensions(c.width,c.height);
    if(!square(c.sample_aspect_ratio) || !square(s->sample_aspect_ratio))
        fail("Non-square original video pixels are not supported by direct input");
    if(c.field_order!=AV_FIELD_UNKNOWN && c.field_order!=AV_FIELD_PROGRESSIVE)
        fail("Interlaced original video requires an explicit progressive source");
    color_policy(c.color_primaries,c.color_trc);
    (void)matrix(c.color_space);
    MediaAsset a;
    a.path=path;
    a.state=MediaState::ready;
    a.video_stream_index=s->index;
    a.original_pts_base=ratio(s->time_base);
    a.original_epoch=media.start_time!=AV_NOPTS_VALUE?Time(media.start_time,AV_TIME_BASE):Time(0);
    a.original_rotation=rotation(in.api,*s);
    a.width=a.original_rotation%2?c.height:c.width;
    a.height=a.original_rotation%2?c.width:c.height;
    const auto rate=ratio(s->avg_frame_rate);
    a.frame_rate=rate>Rational(0)?rate:Rational(25); // Display metadata only; never source selection.
    a.direct_original=true;
    if(a.original_pts_base<=Rational(0)) fail("Original video has no usable presentation time base");
    const std::string_view demuxer=media.iformat?media.iformat->name:"";
    a.is_still_image=demuxer.size()>=5 && demuxer.substr(demuxer.size()-5)=="_pipe";
    if(!a.is_still_image) {
        if(s->start_time==AV_NOPTS_VALUE) fail("Original video has no stream presentation origin");
        const auto start=Rational(s->start_time)*a.original_pts_base-a.original_epoch;
        a.normalization_start=start;
        a.hold_first_frame_before_start=start>Time(0);
        if(s->duration>0) a.logical_extent=TimeRange{start,start+Rational(s->duration)*a.original_pts_base};
        // MOV-family headers expose edit-list adjusted finite stream lengths.
        // Do not infer a hold from format.duration or from nominal frame rate.
        if(a.logical_extent && demuxer.substr(0,4)=="mov,") {
            const auto end=a.logical_extent->end;
            auto audio_end=end;
            for(unsigned i=0;i<media.nb_streams;++i) {
                const auto& astream=*media.streams[i];
                const auto tb=ratio(astream.time_base);
                if(astream.codecpar->codec_type==AVMEDIA_TYPE_AUDIO && astream.start_time!=AV_NOPTS_VALUE &&
                   astream.duration>0 && tb>Rational(0))
                    audio_end=std::max(audio_end,(Rational(astream.start_time)+Rational(astream.duration))*tb-a.original_epoch);
            }
            if(audio_end>end) a.hold_last_frame_until=audio_end;
        }
    }
    return {std::move(a),false};
}
}

void set_resolver(ResolveSymbol symbols) { resolver=std::move(symbols); }

SourceStamp file_identity(const std::string& path) {
    const auto local=std::filesystem::u8path(path);
    if(!local.is_absolute()) return {};
#ifdef _WIN32
    const auto h=CreateFileW(local.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                             nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h==INVALID_HANDLE_VALUE) return {};
    BY_HANDLE_FILE_INFORMATION info{};
    FILE_BASIC_INFO basic{};
    const bool read=GetFileType(h)==FILE_TYPE_DISK && GetFileInformationByHandle(h,&info) &&
        GetFileInformationByHandleEx(h,FileBasicInfo,&basic,sizeof(basic));
    CloseHandle(h);
    if(!read || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return {};
    return std::to_string(info.dwVolumeSerialNumber)+":"+std::to_string(info.nFileIndexHigh)+":"+
           std::to_string(info.nFileIndexLow)+":"+std::to_string(basic.ChangeTime.QuadPart)+":"+
           std::to_string(basic.LastWriteTime.QuadPart)+":"+std::to_string(info.nFileSizeHigh)+":"+
           std::to_string(info.nFileSizeLow);
#else
    struct stat s{};
    if(stat(local.c_str(),&s)!=0 || !S_ISREG(s.st_mode)) return {};
#ifdef __APPLE__
    const auto changed=s.st_ctimespec;
    const auto modified=s.st_mtimespec;
#else
    const auto changed=s.st_ctim;
    const auto modified=s.st_mtim;
#endif
    return std::to_string(s.st_dev)+":"+std::to_string(s.st_ino)+":"+std::to_string(s.st_size)+":"+
           std::to_string(changed.tv_sec)+":"+std::to_string(changed.tv_nsec)+":"+
           std::to_string(modified.tv_sec)+":"+std::to_string(modified.tv_nsec);
#endif
}

Inspection inspect(const std::string& path,int ordinal,Cancel cancel) {
    if(ordinal<0 || path.empty() || path.find('\0')!=std::string::npos)
        fail("Invalid original video request");
    std::error_code ec;
    const auto local=std::filesystem::u8path(path);
    if(!local.is_absolute() || !std::filesystem::is_regular_file(local,ec) || ec)
        throw RenderError(RenderErrorCode::missing_media,"Original video is missing or is not a regular local file");
    const auto before=file_identity(path);
    if(!before) throw RenderError(RenderErrorCode::missing_media,"Original video identity cannot be read");
    Input input(path,std::move(cancel));
    auto out=describe(input,path,ordinal);
    if(before!=file_identity(path)) throw RenderError(RenderErrorCode::media_changed,"Original video changed while opening");
    out.asset.original_file_identity=*before;
    return out;
}

namespace {
// Each reader owns at most one returned buffer. A consumer can keep a result
// alive past the reader or release it on another thread. Only the last owner
// can recycle its storage; a new sample always gets a fresh upload token.
struct ReturnedPixels {
    std::mutex mutex;
    std::vector<std::uint8_t> bytes;
};
std::shared_ptr<DecodedFrame> take_output(const std::shared_ptr<ReturnedPixels>& slot) {
    std::shared_ptr<DecodedFrame> result(new DecodedFrame,
        [weak=std::weak_ptr<ReturnedPixels>(slot)](DecodedFrame* image) noexcept {
            std::unique_ptr<DecodedFrame> destroy(image);
            if(auto available=weak.lock()) {
                std::lock_guard<std::mutex> lock(available->mutex);
                if(available->bytes.empty()) available->bytes.swap(image->rgba);
            }
        });
    std::lock_guard<std::mutex> lock(slot->mutex);
    result->rgba.swap(slot->bytes);
    return result;
}

// At most two enlarged reverse windows in this module, even across pools.
std::atomic<unsigned> reverse_windows{0};
struct ReverseWindow {
    unsigned remaining=0;
    void observe(bool backwards) {
        if(backwards) {
            if(!remaining) {
                unsigned n=reverse_windows.load(std::memory_order_relaxed);
                do { if(n>=2) return; }
                while(!reverse_windows.compare_exchange_weak(n,n+1,std::memory_order_relaxed));
            }
            remaining=64;
        } else if(remaining>1) --remaining;
    }
    void release() {
        if(remaining) {
            reverse_windows.fetch_sub(1,std::memory_order_relaxed);
            remaining=0;
        }
    }
    ~ReverseWindow(){release();}
};

unsigned process_threads() {
    const char* value=std::getenv("REAMIER_ORIGINAL_THREADS");
    return value && value[0]>='1' && value[0]<='4' && !value[1]?unsigned(value[0]-'0'):0;
}
}

class Reader::Impl {
public:
    Input in;
    AVCodecContext* codec=nullptr;
    AVFrame *current=nullptr,*next=nullptr;
    AVPacket* packet=nullptr;
    SwsContext* sws=nullptr;
    AVFrame *sws_source=nullptr,*sws_dest=nullptr;
    unsigned workers=1;
    std::shared_ptr<ReturnedPixels> returned=std::make_shared<ReturnedPixels>();
#if LIBSWSCALE_VERSION_MAJOR < 9
    SwsContext* parallel=nullptr;
    int parallel_matrix=-1;
    bool parallel_full=false;
#endif
    MediaAsset asset;
    std::shared_ptr<const DecodedFrame> cached;
    std::optional<std::int64_t> last_request, cached_pts;
    bool current_valid=false,next_valid=false,eof=false,drained=false,has_packet=false;
    bool alpha_declared=false,packet_alpha=false,hevc=false;
    unsigned hevc_length_size=0;
    const char* rejected_alpha=nullptr;
    [[noreturn]] void reject_alpha(const char* reason) {
        rejected_alpha=reason;
        fail(reason);
    }
    std::uint64_t count=0,reuse_count=0,demux_count=0,demux_ns=0,seek_count=0;
    bool time_demux=false;
    // Native (not converted RGBA) in-memory frames for short non-monotone
    // requests. Never infer an interval before observing its successor PTS.
    struct Reusable { std::int64_t first,after; AVFrame* frame; std::size_t bytes; };
    ReverseWindow reverse;
    std::deque<Reusable> reusable;
    std::size_t reuse_bytes=0;

    explicit Impl(const MediaAsset& a,Cancel cancelled,bool measure,unsigned requested):
        in(a.path,std::move(cancelled)),asset(a),time_demux(measure) {
        try {
            if(a.video_stream_index<0 || a.video_stream_index>=int(in.media->nb_streams))
                fail("Original video stream changed");
            auto& stream=*in.media->streams[a.video_stream_index];
            if(!video(stream) || ratio(stream.time_base)!=a.original_pts_base || rotation(in.api,stream)!=a.original_rotation)
                fail("Original video stream metadata changed");
            const auto& declared=*stream.codecpar;
            alpha_declared=inspect_alpha(in,stream);
            packet_alpha=declared.codec_id==AV_CODEC_ID_VP8 || declared.codec_id==AV_CODEC_ID_VP9;
            hevc=declared.codec_id==AV_CODEC_ID_HEVC;
            if(hevc && declared.extradata && declared.extradata_size>=23 && declared.extradata[0]==1)
                hevc_length_size=1+(declared.extradata[21]&3);
            const auto* decoder=in.api.avcodec_find_decoder(declared.codec_id);
            if(!decoder) fail("Original video codec is not available");
            workers=a.is_still_image?1:worker_count(std::thread::hardware_concurrency(),
                std::uint64_t(a.width)*a.height,requested?requested:process_threads());
            current=in.api.av_frame_alloc(); next=in.api.av_frame_alloc(); packet=in.api.av_packet_alloc();
            if(!current || !next || !packet) fail("Could not initialize the original video decoder");
            const auto open_codec=[&](unsigned threads) {
                codec=in.api.avcodec_alloc_context3(decoder);
                if(!codec || in.api.avcodec_parameters_to_context(codec,stream.codecpar)<0)
                    fail("Could not initialize the original video decoder");
                codec->thread_count=int(threads);
                codec->pkt_timebase=stream.time_base;
                codec->err_recognition=AV_EF_EXPLODE;
                return in.api.avcodec_open2(codec,decoder,nullptr)>=0;
            };
            // Keep auxiliary-plane and unusual codecs on the proven serial path.
            const bool threaded=declared.codec_id==AV_CODEC_ID_H264 || hevc;
            if(!open_codec(threaded?workers:1)) {
                if(!threaded || workers==1) fail("Could not open the original video codec");
                in.api.avcodec_free_context(&codec);
                workers=1;
                if(!open_codec(1)) fail("Could not open the original video codec");
            }
            sws_source=in.api.av_frame_alloc();
            sws_dest=in.api.av_frame_alloc();
            if(!sws_source || !sws_dest) fail("Original video pixel conversion is unavailable");
#if LIBSWSCALE_VERSION_MAJOR >= 9
            init_scaler(workers);
#endif
        } catch(...) { close(); throw; }
    }
    ~Impl(){ close(); }
    void close(){
        for(auto& entry:reusable) in.api.av_frame_free(&entry.frame);
        reusable.clear();
        if(sws) in.api.sws_freeContext(sws);
#if LIBSWSCALE_VERSION_MAJOR < 9
        if(parallel) in.api.sws_freeContext(parallel);
#endif
        if(sws_source) in.api.av_frame_free(&sws_source);
        if(sws_dest) in.api.av_frame_free(&sws_dest);
        if(packet) in.api.av_packet_free(&packet);
        if(current) in.api.av_frame_free(&current);
        if(next) in.api.av_frame_free(&next);
        if(codec) in.api.avcodec_free_context(&codec);
    }
    void seek(std::int64_t ticks) {
        in.api.av_packet_unref(packet);
        in.api.av_frame_unref(current);
        in.api.av_frame_unref(next);
        current_valid=next_valid=eof=drained=has_packet=false;
        last_request.reset();
        if(in.api.av_seek_frame(in.media,asset.video_stream_index,ticks,AVSEEK_FLAG_BACKWARD)<0)
            in.failed("Original video cannot seek to this presentation time");
        ++seek_count;
        in.api.avcodec_flush_buffers(codec);
    }
    // Exactly one demanded packet, in original demux order. The format
    // context remains owned by this leased cursor. Returning false asks the
    // existing caller to retry; it does not speculate, skip video or decode.
    bool demux_packet() {
        const auto start=time_demux?Clock::now():Clock::time_point{};
        const int read=in.api.av_read_frame(in.media,packet);
        if(time_demux) demux_ns+=static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count());
        if(read==AVERROR_EOF) {eof=true;return true;}
        if(read==AVERROR(EAGAIN)) return false;
        if(read<0) in.failed("Original video packet read failed");
        ++demux_count;
        if(packet->stream_index!=asset.video_stream_index) {
            in.api.av_packet_unref(packet);
            return false;
        }
        if(packet_alpha) {
            std::size_t bytes=0;
            const auto* block=in.api.av_packet_get_side_data(packet,AV_PKT_DATA_MATROSKA_BLOCKADDITIONAL,&bytes);
            // Matroska VPx alpha is ID 1 regardless of container AlphaMode.
            if(block && bytes>=8 && AV_RB64(block)==1) reject_alpha(auxiliary_alpha);
        }
        if(hevc && hevc_packet_layer(*packet,hevc_length_size)) reject_alpha(layered_hevc);
        has_packet=true;
        return true;
    }
    bool receive(int& remaining) {
        if(drained) return false;
        for(;;){
            if(--remaining<0 || Input::interrupt(&in)) in.failed("Original video exceeds its bounded seek; use an explicit seekable source");
            const int received=in.api.avcodec_receive_frame(codec,next);
            if(received==0){
                if(next->flags & AV_FRAME_FLAG_CORRUPT) fail("Original video returned a corrupt frame");
                if(!asset.is_still_image && next->best_effort_timestamp==AV_NOPTS_VALUE)
                    fail("Original video frame has no presentation timestamp");
                ++count;
                return true;
            }
            if(received==AVERROR_EOF){drained=true;return false;}
            if(received!=AVERROR(EAGAIN)) in.failed("Original video frame decode failed");
            if(!has_packet && !eof && !demux_packet()) continue;
            const int sent=in.api.avcodec_send_packet(codec,has_packet?packet:nullptr);
            if(sent==0 && has_packet){
                in.api.av_packet_unref(packet);
                has_packet=false;
            } else if(sent<0 && sent!=AVERROR(EAGAIN) && sent!=AVERROR_EOF)
                in.failed("Original video rejected a packet");
        }
    }
    void trim_intervals(std::size_t incoming,bool expanded) {
        const auto limit=history_limit(expanded);
        const std::size_t slots=expanded?32:12;
        while(!reusable.empty() && (reusable.size()+(incoming?1:0)>slots ||
              !can_charge(reuse_bytes,incoming,limit))) {
            auto& oldest=reusable.front();
            reuse_bytes-=oldest.bytes;
            in.api.av_frame_free(&oldest.frame);
            reusable.pop_front();
        }
    }
    void remember_interval() {
        const auto first=current->best_effort_timestamp, after=next->best_effort_timestamp;
        if(!presentation_advances(first,after) || current->nb_extended_buf ||
           std::any_of(reusable.rbegin(),reusable.rend(),[&](const auto& e){return e.first==first && e.after==after;})) return;
        // Charge the actual libav buffer allocation conservatively.
        std::size_t bytes=0;
        for(const auto* buffer:current->buf) if(buffer) {
            if(!can_charge(bytes,buffer->size,history_limit(reverse.remaining!=0))) return;
            bytes+=buffer->size;
        }
        if(!bytes) return;
        trim_intervals(bytes,reverse.remaining!=0);
        if(auto* frame=in.api.av_frame_clone(current)) {
            try { reusable.push_back({first,after,frame,bytes}); }
            catch(...) { in.api.av_frame_free(&frame); throw; }
            reuse_bytes+=bytes;
        }
    }
#if LIBSWSCALE_VERSION_MAJOR >= 9
    void init_scaler(unsigned threads) {
        if(sws) in.api.sws_freeContext(sws);
        sws=in.api.sws_alloc_context();
        if(!sws) fail("Original video pixel conversion is unavailable");
        sws->flags=SWS_BICUBIC|SWS_ACCURATE_RND|SWS_BITEXACT;
        sws->threads=int(threads);
    }
#else
    // Static swscale ABIs need a context initialized with the matrix and
    // ranges before slice workers are created. Rebuild if either changes.
    SwsContext* row_scaler(int w,int h,AVPixelFormat pf,int colors,bool full) {
        if(workers<=1 || pf!=AV_PIX_FMT_YUV420P || w%16 || h%4) return nullptr;
        if(parallel && parallel_matrix==colors && parallel_full==full) return parallel;
        if(parallel) in.api.sws_freeContext(parallel);
        parallel=in.api.sws_alloc_context();
        const auto set=[&](const char* key,int value) {
            return in.api.av_opt_set_int(parallel,key,value,0)>=0;
        };
        const auto* coeff=in.api.sws_getCoefficients(colors);
        if(parallel && set("srcw",w) && set("srch",h) && set("dstw",w) && set("dsth",h) &&
           set("src_format",pf) && set("dst_format",AV_PIX_FMT_RGBA) &&
           set("sws_flags",SWS_BICUBIC|SWS_ACCURATE_RND|SWS_BITEXACT) &&
           set("threads",int(workers)) && set("src_range",int(full)) && set("dst_range",1) &&
           in.api.sws_setColorspaceDetails(parallel,coeff,int(full),coeff,1,0,1<<16,1<<16)>=0 &&
           in.api.sws_init_context(parallel,nullptr,nullptr)>=0 &&
           // Initialization may restore the default matrix on slice contexts.
           // Propagate the selected matrix again after workers exist.
           in.api.sws_setColorspaceDetails(parallel,coeff,int(full),coeff,1,0,1<<16,1<<16)>=0) {
            parallel_matrix=colors;
            parallel_full=full;
            return parallel;
        }
        if(parallel) in.api.sws_freeContext(parallel);
        parallel=nullptr;
        workers=1;
        return nullptr;
    }
#endif
    std::shared_ptr<const DecodedFrame> pixels(const AVFrame& frame){
        const auto pts=asset.is_still_image?0:frame.best_effort_timestamp;
        bool premultiplied=false;
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(60,11,100)
        premultiplied=frame.alpha_mode==AVALPHA_MODE_PREMULTIPLIED;
#endif
        if(!alpha_can_present(premultiplied,alpha_declared,alpha_pixels(in.api,frame.format)))
            reject_alpha(premultiplied?premultiplied_alpha:packed_alpha_missing);
        if(cached && cached_pts==pts) return cached;
        dimensions(frame.width,frame.height);
        if(frame.flags & AV_FRAME_FLAG_INTERLACED || !square(frame.sample_aspect_ratio))
            fail("Original video unexpectedly changed its scan or pixel geometry");
        if(const auto* transform=in.api.av_frame_get_side_data(&frame,AV_FRAME_DATA_DISPLAYMATRIX);
           transform && turn(in.api,transform->data,transform->size)!=asset.original_rotation)
            fail("Original video changed its frame display transform");
        // Some codecs leave container nclx/VUI values unspecified on their
        // AVFrames. Retain the accepted stream defaults in that case.
        const auto& declared=*in.media->streams[asset.video_stream_index]->codecpar;
        const auto primaries=frame.color_primaries==AVCOL_PRI_UNSPECIFIED?declared.color_primaries:frame.color_primaries;
        const auto transfer=frame.color_trc==AVCOL_TRC_UNSPECIFIED?declared.color_trc:frame.color_trc;
        const auto space=frame.colorspace==AVCOL_SPC_UNSPECIFIED?declared.color_space:frame.colorspace;
        const auto range=frame.color_range==AVCOL_RANGE_UNSPECIFIED?declared.color_range:frame.color_range;
        color_policy(primaries,transfer);
        const auto pf=static_cast<AVPixelFormat>(frame.format);
        const auto* desc=in.api.av_pix_fmt_desc_get(pf);
        if(!desc || (desc->flags & AV_PIX_FMT_FLAG_HWACCEL) || desc->comp[0].depth!=8)
            fail("Original video is not a supported 8-bit software-decoded source");
        const int w=frame.width,h=frame.height,q=asset.original_rotation;
        const auto out_width=q%2?h:w,out_height=q%2?w:h;
        if(out_width!=asset.width || out_height!=asset.height)
            fail("Original video dimensions changed during decoding");
        const bool full=range==AVCOL_RANGE_JPEG || (desc->flags & AV_PIX_FMT_FLAG_RGB) ||
            pf==AV_PIX_FMT_YUVJ420P || pf==AV_PIX_FMT_YUVJ422P || pf==AV_PIX_FMT_YUVJ444P;
        const auto colors=matrix(space);
        // Drop only our reference. The last consumer returns the bytes.
        cached.reset();
        cached_pts.reset();
        auto result=take_output(returned);
        result->width=out_width;
        result->height=out_height;
        // Pad/align converted rows before handing their ownership to consumers.
        const int stride=(w*4+63)&~63;
        const auto image_bytes=std::size_t(out_width)*out_height*4;
        const bool direct_rows=q==0 && stride==w*4;
        std::vector<std::uint8_t> temp;
        if(direct_rows) result->rgba.resize(image_bytes+64);
        else temp.resize(std::size_t(stride)*h+64);
        auto* bytes=direct_rows?result->rgba.data():temp.data();
        auto convert=[&](SwsContext* context) {
            // Frame-aware conversion preserves matrix, range and chroma siting
            // across current swscale's RGB pipeline. Our padded destination is
            // borrowed for this call only: no second copy for aligned rows.
            struct Unref {
                Api& api;
                AVFrame* input;
                AVFrame* output;
                ~Unref(){api.av_frame_unref(input);api.av_frame_unref(output);}
            } cleanup{in.api,sws_source,sws_dest};
            if(in.api.av_frame_ref(sws_source,&frame)<0) fail("Cannot retain original video frame");
            sws_source->color_primaries=primaries;
            sws_source->color_trc=transfer;
            sws_source->colorspace=space;
            sws_source->color_range=full?AVCOL_RANGE_JPEG:AVCOL_RANGE_MPEG;
            if(sws_source->chroma_location==AVCHROMA_LOC_UNSPECIFIED)
                sws_source->chroma_location=declared.chroma_location;
            sws_dest->width=w;
            sws_dest->height=h;
            sws_dest->format=AV_PIX_FMT_RGBA;
            sws_dest->colorspace=AVCOL_SPC_RGB;
            sws_dest->color_range=AVCOL_RANGE_JPEG;
            sws_dest->color_primaries=primaries;
            sws_dest->color_trc=transfer;
            sws_dest->buf[0]=in.api.av_buffer_create(bytes,std::size_t(stride)*h+64,
                +[](void*,std::uint8_t*){},nullptr,0);
            if(!sws_dest->buf[0]) fail("Cannot borrow original video output buffer");
            sws_dest->data[0]=bytes;
            sws_dest->linesize[0]=stride;
            return in.api.sws_scale_frame(context,sws_dest,sws_source)>=0 && sws_dest->data[0]==bytes;
        };
#if LIBSWSCALE_VERSION_MAJOR >= 9
        (void)colors;
        if(!convert(sws)) {
            if(workers==1) fail("Original video frame-aware pixel conversion failed");
            workers=1;
            init_scaler(1);
            if(!convert(sws)) fail("Original video frame-aware pixel conversion failed");
        }
#else
        auto* rows=row_scaler(w,h,pf,colors,full);
        if(!rows || !convert(rows)) {
            if(rows) workers=1;
            sws=in.api.sws_getCachedContext(sws,w,h,pf,w,h,AV_PIX_FMT_RGBA,
                SWS_BICUBIC|SWS_ACCURATE_RND|SWS_BITEXACT,nullptr,nullptr,nullptr);
            if(!sws) fail("Original video pixel conversion is unavailable");
            const int* coeff=in.api.sws_getCoefficients(colors);
            if(in.api.sws_setColorspaceDetails(sws,coeff,int(full),coeff,1,0,1<<16,1<<16)<0 &&
               !(desc->flags & AV_PIX_FMT_FLAG_RGB))
                fail("Original video color conversion is unavailable");
            std::uint8_t* output[]{bytes,nullptr,nullptr,nullptr};
            const int strides[]{stride,0,0,0};
            if(in.api.sws_scale(sws,frame.data,frame.linesize,0,h,output,strides)!=h)
                fail("Original video pixel conversion failed");
        }
#endif
        result->rgba.resize(image_bytes);
        if(!direct_rows) for(int y=0;y<h;++y){
            if(q==0) {
                std::memcpy(result->rgba.data()+std::size_t(y)*w*4,temp.data()+std::size_t(y)*stride,std::size_t(w)*4);
                continue;
            }
            for(int x=0;x<w;++x){
                const int X=q==1?y:q==2?w-1-x:h-1-y;
                const int Y=q==1?w-1-x:q==2?h-1-y:x;
                std::memcpy(result->rgba.data()+(std::size_t(Y)*out_width+X)*4,
                            temp.data()+std::size_t(y)*stride+x*4,4);
            }
        }
        result->sample_token=std::make_shared<const int>(0);
        cached=result;
        cached_pts=pts;
        return result;
    }
    std::shared_ptr<const DecodedFrame> sample(Time source,Cancel cancelled){
        if(rejected_alpha) fail(rejected_alpha);
        in.arm(std::move(cancelled));
        if(Input::interrupt(&in)) in.failed("Original video sample was interrupted");
        if(asset.is_still_image && current_valid) return pixels(*current);
        const auto tb=asset.original_pts_base;
        auto target=asset.is_still_image?0:((source+asset.original_epoch)/tb).floor();
        if(!asset.is_still_image) {
            if(source<asset.normalization_start) {
                if(!asset.hold_first_frame_before_start || source<Time(0)) return {};
                target=((asset.normalization_start+asset.original_epoch)/tb).floor();
            }
            // Stream duration is only a seek hint. Some MP4 files report a
            // duration ending at the last presentation start, excluding that
            // frame's duration. Never clamp frame selection to that header.
        }
        if(!asset.is_still_image) {
            reverse.observe(last_request && target<*last_request);
            if(reverse.remaining==1) {
                trim_intervals(0,false);
                reverse.release();
            }
            const auto hit=std::find_if(reusable.rbegin(),reusable.rend(),[&](const auto& e){
                return in_decoded_interval(target,e.first,e.after);
            });
            if(hit!=reusable.rend()) {
                ++reuse_count;
                // The decoder cursor remains where it actually stopped.
                return pixels(*hit->frame);
            }
        }
        auto& stream=*in.media->streams[asset.video_stream_index];
        // A fresh input already retains the packets read during header analysis.
        // Re-seek only for nonlocal requests or when we went behind the retained
        // interval. Every seek starts with keyframe preroll and reorder.
        const auto forward=asset.is_still_image?Time(0):
            (Rational(target)-Rational(last_request.value_or(stream.start_time)))*tb;
        bool skip_known_gop=false;
        if(forward>Time(1,4) && (!next_valid || presentation_arrived(target,next->best_effort_timestamp))) {
            const auto* indexed=in.api.avformat_index_get_entry_from_timestamp(&stream,target,AVSEEK_FLAG_BACKWARD);
            const auto cursor=current_valid?current->best_effort_timestamp:stream.start_time;
            // A readily available intervening keyframe skips decoding whole
            // GOPs when jumping forward. Close forward steps keep the decoder
            // lease; sparse PTS gaps with a retained lookahead stay seek-free.
            skip_known_gop=indexed && (indexed->flags&AVINDEX_KEYFRAME) &&
                (Rational(indexed->timestamp)-Rational(cursor))*tb>Time(1,8);
        }
        if(!asset.is_still_image &&
           ((last_request && (target<*last_request && (!current_valid || target<current->best_effort_timestamp))) ||
            forward>Time(2) || skip_known_gop)) {
            auto anchor=target;
            if(asset.logical_extent)
                anchor=std::min(anchor,((asset.logical_extent->end+asset.original_epoch)/tb).floor());
            seek(anchor);
        }
        int budget=16384;
        for (;;) {
            if(!next_valid) next_valid=receive(budget);
            if(!next_valid) break;
            if(!asset.is_still_image && current_valid) remember_interval();
            if(!asset.is_still_image && !presentation_arrived(target,next->best_effort_timestamp)) break;
            if(!asset.is_still_image && current_valid && !presentation_advances(current->best_effort_timestamp,next->best_effort_timestamp))
                fail("Original video timestamps are not strictly increasing");
            in.api.av_frame_unref(current);
            in.api.av_frame_move_ref(current,next);
            current_valid=true; next_valid=false;
            if(asset.is_still_image) break;
        }
        last_request=target;
        if(!current_valid) fail("Original video had no frame at or before this presentation time");
        if(!asset.is_still_image && drained && target>current->best_effort_timestamp) {
            const auto start=Rational(current->best_effort_timestamp)*tb-asset.original_epoch;
            Time end;
            if(current->duration>0) end=start+Rational(current->duration)*tb;
            else if(asset.logical_extent && asset.logical_extent->end>start) end=asset.logical_extent->end;
            else fail("Original video terminal frame has no usable duration");
            if(source>=end && (!asset.hold_last_frame_until || source>=*asset.hold_last_frame_until)) return {};
        }
        // Cancellation must not hand off a late result. Render snapshots also
        // guard acceptance separately.
        if(Input::interrupt(&in)) in.failed("Original video sample was interrupted");
        return pixels(*current);
    }
};

Reader::Reader(const MediaAsset& asset,Cancel cancel,bool measure_demux,unsigned workers):
    impl_(std::make_unique<Impl>(asset,std::move(cancel),measure_demux,workers)) {}
Reader::~Reader()=default;
std::shared_ptr<const DecodedFrame> Reader::sample(Time source,Cancel cancel) {
    return impl_->sample(source,std::move(cancel));
}
std::uint64_t Reader::decoded() const { return impl_->count; }
std::uint64_t Reader::reused() const { return impl_->reuse_count; }
std::uint64_t Reader::demuxed() const { return impl_->demux_count; }
std::uint64_t Reader::demux_wall_ns() const { return impl_->demux_ns; }
std::uint64_t Reader::seeks() const { return impl_->seek_count; }

class Pool::Impl {
public:
    struct Entry {
        std::timed_mutex use;
        std::unique_ptr<Reader> reader;
        std::string path,file;
        int stream=0;
        std::uint64_t pixels=0;
        // Scheduling hint only; the Reader resolves exact rational/PTS order.
        double latest=0;
        std::optional<double> previous;
        unsigned reservations=0;
    };
    using Cursor=std::shared_ptr<Entry>;
    using Iter=std::list<Cursor>::iterator;
    explicit Impl(CursorOptions options):options(options){}
    CursorOptions options;
    std::mutex registry;
    std::condition_variable available;
    std::list<Cursor> readers;
    std::atomic<std::uint64_t> decoded{0},playback_decoded{0},demuxed{0},demux_ns{0},seeks{0},secondary{0},waits{0};
    std::uint64_t pixels=0,closing_pixels=0;
    std::size_t peak=0,closing=0;

    void release(Cursor& entry) {
        {
            std::lock_guard<std::mutex> lock(registry);
            --entry->reservations;
            // The list still owns the cursor here: eviction never removes a
            // reserved entry. This cannot close libav under the registry.
            entry.reset();
        }
        available.notify_all();
    }
};

namespace {
void check_cancelled(const Cancel& cancel) {
    if(cancel && cancel()) throw RenderError(RenderErrorCode::cancelled,"Original video request superseded");
}
CursorOptions process_cursor_options() {
    const char* configured=std::getenv("REAMIER_ORIGINAL_DISTANT_CURSORS");
    const bool on=configured && std::string_view(configured)=="1";
    return {on,on,!configured || !*configured};
}
}

Pool::Pool():Pool(process_cursor_options()) {}
Pool::Pool(CursorOptions options):impl_(std::make_unique<Impl>(options)) {}
Pool::~Pool()=default;
std::uint64_t Pool::decoded() const { return impl_->decoded.load(std::memory_order_relaxed); }
std::uint64_t Pool::playback_decoded() const {return impl_->playback_decoded.load(std::memory_order_relaxed);}
SourceWork Pool::work() const {
    std::lock_guard<std::mutex> lock(impl_->registry);
    return {decoded(),impl_->demuxed.load(std::memory_order_relaxed),impl_->demux_ns.load(std::memory_order_relaxed),
        impl_->seeks.load(std::memory_order_relaxed),
        impl_->secondary.load(std::memory_order_relaxed),impl_->waits.load(std::memory_order_relaxed),
        impl_->readers.size(),impl_->peak};
}
std::shared_ptr<const DecodedFrame> Pool::sample(const MediaAsset& asset,Time time,Cancel cancelled,bool playback) {
    const auto identity=file_identity(asset.path);
    if(!identity) throw RenderError(RenderErrorCode::missing_media,"Original video is missing");
    if(!asset.original_file_identity.empty() && asset.original_file_identity!=*identity)
        throw RenderError(RenderErrorCode::media_changed,"Original video changed before frame read");
    dimensions(asset.width,asset.height);
    const auto pixels=std::uint64_t(asset.width)*asset.height;
    const auto target=time.to_double();
    Impl::Cursor cursor;
    auto& readers=impl_->readers;
    for(;;) {
        check_cancelled(cancelled);
        // Close retired format contexts outside the registry, before opening
        // a next one. Only unreserved entries can be moved out of the list.
        std::array<Impl::Cursor,maximum_cursors> retired{};
        std::size_t retired_count=0;
        std::uint64_t retired_pixels=0;
        std::unique_lock<std::mutex> gate(impl_->registry);
        const auto retire=[&](Impl::Iter it){
            impl_->pixels-=(*it)->pixels;
            retired_pixels+=(*it)->pixels;
            impl_->closing_pixels+=(*it)->pixels;
            ++impl_->closing;
            retired[retired_count++]=std::move(*it);
            return readers.erase(it);
        };
        auto nearest=readers.end();
        std::size_t matches=0;
        double distance=0;
        for(auto it=readers.begin();it!=readers.end();) {
            const auto& candidate=**it;
            if(candidate.path==asset.path && candidate.stream==asset.video_stream_index) {
                if(candidate.file!=*identity && !candidate.reservations) {it=retire(it);continue;}
                if(candidate.file==*identity) {
                    ++matches;
                    const double delta=std::abs(candidate.latest-target);
                    if(nearest==readers.end() || delta<distance) {nearest=it;distance=delta;}
                }
            }
            ++it;
        }
        const auto room=[&]{return cursor_room(readers.size()+impl_->closing,impl_->pixels+impl_->closing_pixels,pixels,
            RendererLimits::max_cached_source_pixels);};
        const auto room_after_close=[&]{return cursor_room(readers.size()+impl_->closing-retired_count,
            impl_->pixels+impl_->closing_pixels-retired_pixels,pixels,RendererLimits::max_cached_source_pixels);};
        const auto close_retired=[&]{
            if(!retired_count) return;
            gate.unlock();
            for(auto& entry:retired) entry.reset();
            gate.lock();
            impl_->closing-=retired_count;
            impl_->closing_pixels-=retired_pixels;
            impl_->available.notify_all();
        };
        // Only A -> B -> near A promotes a cold cursor in Auto. Single
        // seeks and normal forward playback retain one decoder.
        const auto previous=matches==1?(*nearest)->previous:std::optional<double>{};
        const bool promote=split_hint(impl_->options.distant,impl_->options.adaptive,
                                      previous.has_value(),std::abs(previous.value_or(target)-target));
        const bool extra=distant_spare(promote && !asset.is_still_image,matches,distance,room());
        if(nearest==readers.end() || extra) {
            // An optional second cursor cannot evict an independent project
            // source. Only a previously unseen source needs budget eviction.
            while(!room_after_close() && !cursor_room(readers.size(),impl_->pixels,pixels,RendererLimits::max_cached_source_pixels)) {
                auto victim=std::find_if(readers.rbegin(),readers.rend(),[](const auto& e){return !e->reservations;});
                if(victim==readers.rend()) break;
                retire(std::prev(victim.base()));
            }
            if(!room_after_close()) {
                close_retired();
                impl_->available.wait_for(gate,std::chrono::milliseconds(5));
                continue;
            }
            // Remove closed victims from the budget before reserving a slot.
            // Other callers must not open an additional reader while our
            // retired contexts are still closing.
            if(retired_count) {
                close_retired();
                // Re-evaluate capacity and identity of the selected cursor.
                continue;
            }
            auto fresh=std::make_shared<Impl::Entry>();
            fresh->path=asset.path;fresh->file=*identity;fresh->latest=target;
            fresh->stream=asset.video_stream_index;fresh->pixels=pixels;
            readers.push_front(std::move(fresh));
            impl_->pixels+=pixels;
            impl_->peak=std::max(impl_->peak,readers.size());
            if(extra) impl_->secondary.fetch_add(1,std::memory_order_relaxed);
        } else readers.splice(readers.begin(),readers,nearest);
        cursor=readers.front();
        cursor->previous=cursor->latest;
        cursor->latest=target;
        ++cursor->reservations;
        close_retired();
        break;
    }
    struct Reservation {
        Impl& state;
        Impl::Cursor& entry;
        ~Reservation(){state.release(entry);}
    } reservation{*impl_,cursor};
    // Crucially, the global registry is not held during a cursor wait, FFmpeg
    // open/seek/read/conversion, or format context shutdown.
    std::unique_lock<std::timed_mutex> lease(cursor->use,std::defer_lock);
    if(!lease.try_lock()) {
        impl_->waits.fetch_add(1,std::memory_order_relaxed);
        while(!lease.try_lock_for(std::chrono::milliseconds(5))) check_cancelled(cancelled);
    }
    check_cancelled(cancelled);
    if(!cursor->reader)
        cursor->reader=std::make_unique<Reader>(asset,cancelled,impl_->options.measure_demux,
                                                idle_policy::worker_threads(0));
    const auto before=cursor->reader->decoded();
    const auto packets=cursor->reader->demuxed();
    const auto demux_ns=cursor->reader->demux_wall_ns();
    const auto seeks=cursor->reader->seeks();
    try {
        auto image=cursor->reader->sample(time,cancelled);
        if(identity!=file_identity(asset.path))
            throw RenderError(RenderErrorCode::media_changed,"Original video changed during frame read");
        (playback?impl_->playback_decoded:impl_->decoded).fetch_add(cursor->reader->decoded()-before,std::memory_order_relaxed);
        impl_->demuxed.fetch_add(cursor->reader->demuxed()-packets,std::memory_order_relaxed);
        impl_->demux_ns.fetch_add(cursor->reader->demux_wall_ns()-demux_ns,std::memory_order_relaxed);
        impl_->seeks.fetch_add(cursor->reader->seeks()-seeks,std::memory_order_relaxed);
        return image;
    } catch(...) {
        cursor->reader.reset();
        throw;
    }
}
bool allows_persistent_feedback(const Scene& scene) {
    return std::none_of(scene.media.begin(),scene.media.end(),[](const auto& input){ return input.direct_original; });
}
}
