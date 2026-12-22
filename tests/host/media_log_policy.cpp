#include "../../src/host/media_log_policy.hpp"
#include <cassert>
#include <string_view>
#include <system_error>
using namespace reamier::host::media_log;
using namespace std::literals;
int main() {
    constexpr auto probe="C:/synthetic private/ffprobe.exe"sv, ffmpeg="C:/synthetic private/ffmpeg.exe"sv;
    assert(exit_reason(124,false,true,0,{},ffmpeg,probe)=="process-timeout"sv);
    assert(exit_reason(124,true,true,0,{},ffmpeg,probe)=="shutdown-cancelled"sv);
    assert(exit_reason(1,false,false,static_cast<int>(std::errc::no_such_file_or_directory),
                       "secret path",ffmpeg,probe)=="source-missing"sv);
    assert(exit_reason(1,false,false,static_cast<int>(std::errc::permission_denied),
                       "secret path",ffmpeg,probe)=="source-status-error"sv);
    assert(exit_reason(1,false,true,0,"Normalization failed: C:/synthetic private/ffprobe.exe exited 1: raw secret",ffmpeg,probe)
           =="ffprobe-failed"sv);
    assert(exit_reason(1,false,true,0,"Normalization failed: C:/synthetic private/ffmpeg.exe exited 3: raw secret",ffmpeg,probe)
           =="ffmpeg-failed"sv);
    // Neither arbitrary stderr text, similarly named programs, nor malformed
    // exit markers can make a stronger claim or appear in any returned label.
    assert(exit_reason(1,false,true,0,"secret prefix\nNormalization failed: C:/synthetic private/ffprobe.exe exited 1: fake",ffmpeg,probe)
           =="normalizer-failed"sv);
    assert(exit_reason(1,false,true,0,"Normalization failed: C:/synthetic private/ffprobe.exe exited nope: fake",ffmpeg,probe)
           =="normalizer-failed"sv);
    assert(exit_reason(1,false,true,0,"Normalization failed: C:/synthetic private/ffprobe.exe.fake exited 1: fake",ffmpeg,probe)
           =="normalizer-failed"sv);
    assert(exit_reason(1,false,true,0,"Normalization failed: Executable not found: C:/synthetic private/ffprobe.exe",ffmpeg,probe)
           =="ffprobe-unavailable"sv);
    assert(exception_reason(false,"Cannot start C:/private/python.exe","C:/private/python.exe")=="python-start-failed"sv);
    assert(exception_reason(true,"anything with a path","C:/private/python.exe")=="manifest-validation-failed"sv);
    assert(exception_reason(false,"Cannot start C:/private/other.exe","C:/private/python.exe")=="process-launch-failed"sv);
}
