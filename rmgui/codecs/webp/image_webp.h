#ifndef RMGUI_IMAGE_WEBP_H
#define RMGUI_IMAGE_WEBP_H

#include "image.h"

int rmgui_image_decode_webp(rmgui_fb_t *out, const uint8_t *bytes, size_t length,
                            const rmgui_image_limits_t *limits);
extern const rmgui_image_codec_t rmgui_image_codec_webp;

#endif
