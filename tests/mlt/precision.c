// SPDX-License-Identifier: GPL-3.0-or-later
#include "color_space.h"
#include <libplacebo/vulkan.h>
#include <assert.h>
#include <stdio.h>
int main(void)
{
    struct pl_vulkan_params params = pl_vulkan_default_params;
    params.allow_software = true;
    pl_vulkan vk = pl_vulkan_create(NULL, &params);
    assert(vk);
    mlt_frame frame = mlt_frame_init(NULL);
    assert(frame);
    struct pl_color_space color;
    pl_fmt fmt = NULL;
    int bits[] = { 0, 8, 16, 16, 32 };
    for (int i = 0; i <= 5; ++i) {
        mlt_properties_set_int(MLT_FRAME_PROPERTIES(frame),"reamier.depth",i);
        placebo_output_format(vk->gpu, frame, mlt_image_private, &color, &fmt);
        if (i==5) { assert(!fmt); break; }
        assert(fmt && fmt->num_components==4);
        if (i==0) { assert(fmt==placebo_rgba8_format(vk->gpu)); continue; }
        assert(fmt->type==(i>2 ? PL_FMT_FLOAT : PL_FMT_UNORM));
        assert(fmt->component_depth[0]==bits[i]);
        pl_tex tex=pl_tex_create(vk->gpu,pl_tex_params(.w=16,.h=16,.format=fmt,.sampleable=true,.renderable=true));
        assert(tex);
        pl_tex_destroy(vk->gpu,&tex);
        printf("profile %d: %s\n",i,fmt->name);
    }
    mlt_frame_close(frame);
    pl_vulkan_destroy(&vk);
    return 0;
}
