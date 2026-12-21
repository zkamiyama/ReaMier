// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_gaussian_blur(int2 xy,float4 center) {
    return spatialBlurLine(xy,center,true);
}
