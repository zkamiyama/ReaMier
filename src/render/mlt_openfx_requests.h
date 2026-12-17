// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef MLT_OPENFX_REQUESTS_H
#define MLT_OPENFX_REQUESTS_H
#include <math.h>
#include <stddef.h>
#include <stdint.h>

// Borrow this struct on the frame under "mlt.openfx.request.v1" during get_image.
// fetch runs synchronously before Render under the filter lock. Never reenter
// the same filter. Return immutable tightly packed top-down source storage,
// valid until get_image returns. ROI is a canonical hint; supply full frames.
// "mlt.openfx.request.v2" uses this same layout. roi contains exact integer
// OFX pixel bounds (lower-left inclusive, upper-right exclusive). Supply
// packed top-down rows of that rectangle; width/height remain canvas dimensions.
// The returned memory must survive until the next strip's first fetch.
typedef struct {
    int tile_rows;
    void *opaque;
    uint8_t *(*fetch)(void *opaque, double time, const double roi[4], int width,
                      int height, const char *components, const char *depth, size_t *bytes);
} mltofx_request;

typedef struct {
    int count;
    double values[32];
} mltofx_times;

static inline int mltofx_expand(mltofx_times *t, double now, const double *ranges, int n)
{
    if (n < 0 || n > 64 || n % 2)
        return 0;
    for (int i = 0; i < n; i += 2) {
        double a = ranges[i], b = ranges[i + 1];
        if (!isfinite(a) || !isfinite(b) || b < a || b - a > 32 || floor(b - a) != b - a)
            return 0;
        for (int j = 0; j <= (int) (b - a); ++j) {
            double v = a + j;
            if (v == now)
                continue;
            int k = 0;
            while (k < t->count && t->values[k] != v)
                ++k;
            if (k == t->count) {
                if (k == 32)
                    return 0;
                t->values[t->count++] = v;
            }
        }
    }
    return 1;
}

static inline int mltofx_window(int w, int h, int y, int rows, double par,
                                 double sx, double sy, double r[4])
{
    if (w <= 0 || y < 0 || y >= h || !(sx > 0 && sy > 0 && par > 0))
        return 0;
    int end = rows > 0 && rows < h - y ? y + rows : h;
    r[0] = 0;
    r[1] = y / sy;
    r[2] = w * par / sx;
    r[3] = end / sy;
    return isfinite(r[2]) && isfinite(r[3]) && r[2] > 0 && r[3] > r[1] ? end : 0;
}
#endif
