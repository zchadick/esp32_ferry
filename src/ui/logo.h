// The optional logo at the top left (CONFIG_LOGO_FILE), converted by tools/logo/logo.py into
// logo_image.local.c before each build
#pragma once

#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif
// The logo image, or NULL when no CONFIG_LOGO_FILE is set
const lv_img_dsc_t* uiLogo(void);
#ifdef __cplusplus
}
#endif
