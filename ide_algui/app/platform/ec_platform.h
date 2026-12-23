#ifndef EC_PLATFORM_H
#define EC_PLATFORM_H

#include "ec_os_platform.h"
#include <algui/algui.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 *  EasyCore 窗体设计宿主平台接缝（依赖 AlGUI alg_native_handle）
 * ========================================================================== */

typedef struct ec_design_form ec_design_form;

typedef struct ec_design_form_desc {
    const char* title_utf8;
    int32_t     width;
    int32_t     height;
    uint32_t    bg_rgb;
    int32_t     show_grid;
} ec_design_form_desc;

#ifdef _WIN32
int32_t ec_clipboard_has_text(void);
#endif

ec_design_form* ec_design_form_create(alg_native_handle host_handle,
                                      const ec_design_form_desc* desc);
void            ec_design_form_sync(ec_design_form* form, alg_native_handle host_handle,
                                    const ec_design_form_desc* desc);
void            ec_design_form_destroy(ec_design_form* form);

#ifdef __cplusplus
}
#endif

#endif /* EC_PLATFORM_H */
