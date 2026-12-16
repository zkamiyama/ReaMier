/* SPDX-License-Identifier: Unlicense */
#ifndef REAMIER_BRIDGE_API_H
#define REAMIER_BRIDGE_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* This is a process-local C ABI, not a serialized project format. */
#define REAMIER_BRIDGE_ABI_VERSION 1u
#define REAMIER_BRIDGE_API_NAME "ReaMier_GetBridgeApi"
#define REAMIER_PLUGIN_VIDEO "org.reamier.video-bridge.v1"
/* REAPER-native JSFX identifiers. Their sliders persist even when a Take has no
   active audio processing; CLAP parameter shells did not meet that host gate. */
#define REAMIER_PLUGIN_OPACITY "ReaMier/opacity_v1.jsfx"
#define REAMIER_PLUGIN_TRANSFORM "ReaMier/transform_v1.jsfx"
#define REAMIER_PLUGIN_TIME_REMAP "ReaMier/time_remap_v1.jsfx"
#define REAMIER_SERVICE_TIME_REMAP "reamier.time_remap"
#define REAMIER_PLUGIN_BRIGHTNESS "ReaMier/brightness_v1.jsfx"
#define REAMIER_PLUGIN_AUDIO_GATE "org.reamier.audio-gate.v1"
#define REAMIER_SERVICE_OPACITY "reamier.opacity"
#define REAMIER_SERVICE_TRANSFORM "reamier.transform"
#define REAMIER_SERVICE_BRIGHTNESS "reamier.brightness"

/* Zero-based host parameter indices. Slider index, meaning, unit, range, and
   default are immutable within each versioned JSFX filename. A host FX GUID is
   unique only within its owner: native split/duplicate may reuse Take FX GUIDs.
   Identify an instance with (Track/Take GUID, FX GUID). */
enum ReaMierOpacityParameter { REAMIER_OPACITY_VALUE = 0 };
enum ReaMierBrightnessParameter { REAMIER_BRIGHTNESS_GAIN = 0 };
enum ReaMierTransformParameter {
  REAMIER_TRANSFORM_TRANSLATE_X = 0,
  REAMIER_TRANSFORM_TRANSLATE_Y = 1,
  REAMIER_TRANSFORM_SCALE_X = 2,
  REAMIER_TRANSFORM_SCALE_Y = 3,
  REAMIER_TRANSFORM_ROTATION_DEGREES = 4
};

enum ReaMierFrameRequestFlags { REAMIER_REQUEST_OFFLINE = 1u << 0 };
enum ReaMierFrameFlags { REAMIER_FRAME_NATIVE_BACKGROUND = 1u << 0 };
enum ReaMierFrameStatus {
  REAMIER_FRAME_OK = 0,
  /* Empty is a successful transparent result. No lease is acquired. */
  REAMIER_FRAME_EMPTY = 1,
  REAMIER_FRAME_NOT_READY = 2,
  REAMIER_FRAME_ERROR = 3
};
enum ReaMierBridgeError {
  REAMIER_ERROR_FRAME_NOT_READY = 1,
  REAMIER_ERROR_FRAME_RENDER = 2,
  REAMIER_ERROR_FRAME_LAYOUT = 3,
  REAMIER_ERROR_HOST_FORMAT = 4,
  REAMIER_ERROR_HOST_FRAME = 5,
  REAMIER_ERROR_BAD_REQUEST = 6
};

typedef struct ReaMierFrameRequestV1 {
  uint32_t struct_size;
  uint32_t flags;
  /* REAPER project belonging to this FX; never the globally active project. */
  void *project_context;
  double project_time;
  double frame_rate;
  /* Zero means use the immutable project's render profile. */
  uint32_t requested_width;
  uint32_t requested_height;
} ReaMierFrameRequestV1;

typedef struct ReaMierFrameV1 {
  uint32_t struct_size;
  uint32_t flags;
  uint32_t width;
  uint32_t height;
  uint32_t stride_bytes;
  uint32_t reserved;
  /* Top-down, byte order R,G,B,A; 8-bit, premultiplied, SDR encoded RGB.
     R/G/B must not exceed A. The host's FOURCC does not define this ABI. */
  const uint8_t *rgba;
  uint64_t revision;
  void *lease;
} ReaMierFrameV1;

typedef struct ReaMierBridgeApiV1 {
  uint32_t struct_size;
  uint32_t abi_version;
  void *userdata;
  /* Called on REAPER's video thread, possibly concurrently for different FX.
     Consume an immutable project snapshot. Do not access mutable project/GUI
     APIs here. OFFLINE must await the exact requested frame or return ERROR;
     it must never substitute a previous frame. Exceptions must not cross ABI.
     Caller initializes frame.struct_size and NATIVE_BACKGROUND before call.
     On OK, release_frame is called exactly once, including validation errors.
     On all other statuses, no lease is owned and release_frame is not called.
     EMPTY may set width/height/flags but must not return pixels or a lease. */
  int32_t (*acquire_frame)(void *userdata, const ReaMierFrameRequestV1 *request,
                           ReaMierFrameV1 *frame);
  void (*release_frame)(void *userdata, ReaMierFrameV1 *frame);
  /* Optional. Copy the message into a bounded diagnostics queue; do not call
     REAPER UI APIs from this callback. A diagnostic frame cannot cancel a
     REAPER render: an export action must inspect the recorded failure state. */
  void (*report_error)(void *userdata, void *project_context, uint32_t error_code,
                       const char *message);
} ReaMierBridgeApiV1;

/* Register as API_ReaMier_GetBridgeApi. Return NULL for unsupported versions.
   The API and its userdata stay valid until every bridge instance is destroyed.
   Plugin and extension use the platform C calling convention (cdecl on Windows). */
typedef const ReaMierBridgeApiV1 *(*ReaMierGetBridgeApiFn)(uint32_t requested_version);

#ifdef __cplusplus
}
#endif
#endif
