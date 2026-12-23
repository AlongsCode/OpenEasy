#include "../ec_platform.h"

/* POSIX 原生设计窗体占位：X11/Wayland 原生组件宿主在支持库宿主层接入，此处安全无操作 */
struct ec_design_form {
    int32_t placeholder = 0;
};

extern "C" ec_design_form* ec_design_form_create(alg_native_handle host_handle,
                                                 const ec_design_form_desc* desc) {
    (void)host_handle;
    (void)desc;
    return nullptr;
}

extern "C" void ec_design_form_sync(ec_design_form* form, alg_native_handle host_handle,
                                    const ec_design_form_desc* desc) {
    (void)form;
    (void)host_handle;
    (void)desc;
}

extern "C" void ec_design_form_destroy(ec_design_form* form) {
    delete form;
}
