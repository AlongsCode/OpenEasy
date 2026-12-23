#ifndef KRNLN_COM_VARIANT_CAPI_H
#define KRNLN_COM_VARIANT_CAPI_H

/*
 * krnln_com_variant — Production Windows C++20 COM Automation & VARIANT runtime
 * static library with a pure C ABI for `ert` (`对象` / `变体型`).
 *
 * Design guarantees:
 *   - Pure C header (C11 / C++20 compatible), ZERO <windows.h> inclusion here.
 *   - Zero circular linker dependency on Rust: all host interactions flow through
 *     `EasyComHostApi` registered once via `easy_com_variant_set_host_api()`.
 *   - Zero C++ exceptions escape any `extern "C"` boundary.
 *   - Zero `libcpmt` / `msvcprt` STL runtime dependency; links only against
 *     standard Windows SDK libraries (`ole32`, `oleaut32`, `uuid`, `user32`,
 *     `gdi32`, `advapi32`, `kernel32`) and C runtime.
 *
 * Storage layout contract (locked to `ert/src/types/{com_object,variant,font}.rs`,
 * `edk/include/edk/abi.hpp`, and `easycl/src/codegen/llvm/records.inc`):
 *   - EasyComObjectStorage : 2 * sizeof(void*) ->  8 B (x86) / 16 B (x64/arm64)
 *   - EasyVariantStorage   : 4 * sizeof(void*) -> 16 B (x86) / 32 B (x64/arm64), align 8
 *       * Offset [0 .. sizeof(VARIANT)) stores the exact Win32 `VARIANT`
 *         (16 B on x86, 24 B on x64/arm64).
 *       * On 64-bit targets, trailing bytes [24 .. 32) are reserved zero padding so
 *         storage matches the 4x `SDT_INT64` `LIB_DATA_TYPE_ELEMENT` table and
 *         EasyCL's `{ i64, ptr, ptr, i64 }` record layout.
 *       * Mutating APIs only read/write the `sizeof(VARIANT)` prefix (16 B x86 /
 *         24 B x64), so callers passing a raw 24-byte Win32 `VARIANT*` on x64 are
 *         never overwritten out of bounds, while `easy_variant_alloc()` allocates
 *         and zeros the full `sizeof(EasyVariantStorage)` (16 B x86 / 32 B x64).
 *   - EasyFontData         : 24 + sizeof(void*) -> 28 B (x86) / 32 B (x64/arm64)
 *   - EasyMDataInf         : #pragma pack(push, 1) -> 12 B (x86, dt @ +8) /
 *                            20 B (x64/arm64, dt @ +16)
 */

#include <stddef.h>
#include <stdint.h>

#if defined(__cplusplus)
#define EASY_COM_STATIC_ASSERT(cond, msg) static_assert((cond), msg)
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
#define EASY_COM_STATIC_ASSERT(cond, msg) _Static_assert((cond), msg)
#else
#define EASY_COM_STATIC_ASSERT(cond, msg)
#endif

#if defined(_WIN32)
#define EASY_COM_CDECL __cdecl
#else
#define EASY_COM_CDECL
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * 1. ABI Version & Protocol Constants
 * ============================================================================ */

#define EASY_COM_HOST_API_VERSION 1u

/* Built-in 1-based type ordinals (low 16 bits of DataType). */
#define EASY_ORDINAL_FONT       0x0004u
#define EASY_ORDINAL_COM_OBJECT 0x0030u
#define EASY_ORDINAL_VARIANT    0x0031u

/* Default legacy slot-1 DataType IDs. */
#define EASY_TYPE_FONT       0x00010004u
#define EASY_TYPE_COM_OBJECT 0x00010030u
#define EASY_TYPE_VARIANT    0x00010031u

/* System DataType IDs (matching `edk/include/edk/abi.hpp`). */
#define EASY_SDT_NULL         0x00000000u
#define EASY_SDT_ALL          0x80000000u
#define EASY_SDT_BYTE         0x80000101u
#define EASY_SDT_SHORT        0x80000201u
#define EASY_SDT_INT          0x80000301u
#define EASY_SDT_INT64        0x80000401u
#define EASY_SDT_FLOAT        0x80000501u
#define EASY_SDT_DOUBLE       0x80000601u
#define EASY_SDT_UINT32       0x80000701u
#define EASY_SDT_UINT64       0x80000801u
#define EASY_SDT_UINT16       0x80000901u
#define EASY_SDT_INT_PTR      0x80000A01u
#define EASY_SDT_PTR          0x80000B01u
#define EASY_SDT_BOOL         0x80000002u
#define EASY_SDT_DATE_TIME    0x80000003u
#define EASY_SDT_TEXT         0x80000004u
#define EASY_SDT_BIN          0x80000005u
#define EASY_SDT_SUB_PTR      0x80000006u

#define EASY_DT_IS_ARY        0x20000000u
#define EASY_DT_IS_VAR        0x20000000u

/* NotifySys message IDs used by COM/Variant operations. */
#define EASY_NAS_GET_LIB_DATA_TYPE_INFO 1002
#define EASY_NAS_GET_LANG_ID            1004
#define EASY_NRS_GET_UNIT_PTR           2006
#define EASY_NRS_FREE_COM_OBJECT        2035
#define EASY_NRS_GET_COM_INTERFACE_IID  2036

/* COM invocation modes for `easy_com_cmd_invoke`. */
#define EASY_COM_MODE_GET_PROPERTY 1
#define EASY_COM_MODE_SET_PROPERTY 2
#define EASY_COM_MODE_RUN_METHOD   3

/* Minimum valid Easy Language OLE DATE (100-01-01 00:00:00). */
#define EASY_MIN_OLE_DATE (-657434.0)

/* ============================================================================
 * 2. C ABI Structs (Byte-for-Byte Locked to EDK & EasyCL)
 * ============================================================================ */

typedef struct EasyUnitRef {
    uint32_t form_id;
    uint32_t unit_id;
} EasyUnitRef;

typedef struct EasyStatementCallData {
    uintptr_t sub_code_adr;
    uintptr_t sub_ebp;
} EasyStatementCallData;

#pragma pack(push, 1)
typedef union EasyMDataValue {
    uint8_t               byte_val;
    int16_t               short_val;
    int32_t               int_val;
    uint32_t              uint_val;
    int64_t               int64_val;
    uint16_t              uint16_val;
    uint64_t              uint64_val;
    intptr_t              intptr_val;
    uintptr_t             uintptr_val;
    float                 float_val;
    double                double_val;
    double                date_val;
    int32_t               bool_val;
    char*                 text_ptr;
    uint8_t*              bin_ptr;
    uintptr_t             sub_code_adr;
    EasyStatementCallData statement;
    EasyUnitRef           unit;
    void*                 compound_data;
    void*                 ary_data;

    uint8_t*               p_byte;
    int16_t*               p_short;
    int32_t*               p_int;
    uint32_t*              p_uint;
    int64_t*               p_int64;
    uint16_t*              p_uint16;
    uint64_t*              p_uint64;
    intptr_t*              p_intptr;
    uintptr_t*             p_uintptr;
    float*                 p_float;
    double*                p_double;
    double*                p_date;
    int32_t*               p_bool;
    char**                 pp_text;
    uint8_t**              pp_bin;
    uintptr_t*             p_sub_code_adr;
    EasyStatementCallData* p_statement;
    EasyUnitRef*           p_unit;
    void**                 pp_compound_data;
    void**                 pp_ary_data;
} EasyMDataValue;

typedef struct EasyMDataInf {
    EasyMDataValue value;
    uint32_t       dt_data_type;
} EasyMDataInf;
#pragma pack(pop)

/* Storage for `对象` (ComObject, type 47). */
typedef struct EasyComObjectStorage {
    void* unk;  /* Owned IUnknown* (or NULL) */
    void* data; /* Reserved auxiliary slot (NULL for standard ComObject) */
} EasyComObjectStorage;

/* Storage for `变体型` (Variant, type 48). Exact Win32 VARIANT lives at offset 0. */
typedef struct EasyVariantStorage {
#if UINTPTR_MAX == UINT64_MAX
    uint64_t words[4]; /* 32 B on 64-bit: [0..24) = VARIANT, [24..32) = zero pad */
#else
    uint64_t words[2]; /* 16 B on 32-bit: [0..16) = VARIANT */
#endif
} EasyVariantStorage;

/* Storage for `字体` (Font, type 3 / 0x0001_0004). */
typedef struct EasyFontData {
    int32_t orient;
    int32_t bold;
    int32_t italic;
    int32_t strikeout;
    int32_t underline;
    int32_t points;
    char*   face_name;
} EasyFontData;

#if UINTPTR_MAX == UINT64_MAX
EASY_COM_STATIC_ASSERT(sizeof(EasyMDataInf) == 20, "x64 EasyMDataInf must be 20 bytes");
EASY_COM_STATIC_ASSERT(offsetof(EasyMDataInf, dt_data_type) == 16, "x64 EasyMDataInf::dt_data_type offset");
EASY_COM_STATIC_ASSERT(sizeof(EasyComObjectStorage) == 16, "x64 EasyComObjectStorage must be 16 bytes");
EASY_COM_STATIC_ASSERT(sizeof(EasyVariantStorage) == 32, "x64 EasyVariantStorage must be 32 bytes");
EASY_COM_STATIC_ASSERT(sizeof(EasyFontData) == 32, "x64 EasyFontData must be 32 bytes");
#else
EASY_COM_STATIC_ASSERT(sizeof(EasyMDataInf) == 12, "x86 EasyMDataInf must be 12 bytes");
EASY_COM_STATIC_ASSERT(offsetof(EasyMDataInf, dt_data_type) == 8, "x86 EasyMDataInf::dt_data_type offset");
EASY_COM_STATIC_ASSERT(sizeof(EasyComObjectStorage) == 8, "x86 EasyComObjectStorage must be 8 bytes");
EASY_COM_STATIC_ASSERT(sizeof(EasyVariantStorage) == 16, "x86 EasyVariantStorage must be 16 bytes");
EASY_COM_STATIC_ASSERT(sizeof(EasyFontData) == 28, "x86 EasyFontData must be 28 bytes");
#endif
EASY_COM_STATIC_ASSERT(offsetof(EasyFontData, face_name) == 24, "EasyFontData::face_name must be at +24");

/* ============================================================================
 * 3. Host Callback Table (`EasyComHostApi`)
 * ============================================================================ */

typedef struct EasyComHostApi {
    uint32_t abi_version; /* Must equal EASY_COM_HOST_API_VERSION (1) */
    uint32_t struct_size; /* Must equal sizeof(EasyComHostApi) */

    /* Host heap allocator (edk::host::alloc / edk::host::free -> NRS_MALLOC / NRS_MFREE).
     * When NULL, falls back to GetProcessHeap(). */
    void* (EASY_COM_CDECL* krnl_malloc)(size_t bytes);
    void  (EASY_COM_CDECL* krnl_free)(void* ptr);

    /* Non-zero for UTF-8 runtime (ERT/OpenEasy), 0 for legacy GBK (CP936).
     * When NULL, queries notify_sys(NAS_GET_LANG_ID) (1 => GBK, otherwise UTF-8). */
    int32_t (EASY_COM_CDECL* is_utf8_charset)(void);

    /* Resolves a built-in 1-based ordinal (0x0004/0x0030/0x0031) to the active
     * runtime DataType (e.g. 0x00030030 under ERT+Win32, 0x00010030 monolithic).
     * When NULL, returns (0x00010000u | ordinal). */
    uint32_t (EASY_COM_CDECL* resolve_win32_type)(uint16_t ordinal);

    /* Returns non-zero if `dt` refers to the active core/Win32-provider built-in
     * type for `ordinal` (rejecting unrelated third-party library slots).
     * When NULL, returns (dt == (0x00010000u | ordinal)). */
    int32_t (EASY_COM_CDECL* is_win32_type)(uint32_t dt, uint16_t ordinal);

    /* Host NotifySys callback (edk::host::notify). Used for:
     *   - NAS_GET_LIB_DATA_TYPE_INFO (1002)
     *   - NAS_GET_LANG_ID            (1004)
     *   - NRS_GET_UNIT_PTR           (2006)
     *   - NRS_FREE_COM_OBJECT        (2035)
     *   - NRS_GET_COM_INTERFACE_IID  (2036)
     * May be NULL. */
    uintptr_t (EASY_COM_CDECL* notify_sys)(int32_t msg, uintptr_t p1, uintptr_t p2);

    /* Optional fallback picture decoder for `对象.创建图片对象` when OleLoadPicture
     * fails (e.g., PNG / PCX / CUR). Returns an owned HICON (if *out_is_icon != 0)
     * or HBITMAP (if *out_is_icon == 0), or NULL on failure. Ownership transfers to
     * OleCreatePictureIndirect(fOwn = TRUE). May be NULL. */
    void* (EASY_COM_CDECL* decode_picture_handle)(
        const uint8_t* data,
        size_t len,
        int32_t* out_is_icon);
} EasyComHostApi;

/* Registers (or clears when `api == NULL`) the process-wide host callback table.
 * Returns 1 on success, 0 on ABI version/size mismatch. Thread-safe. */
int32_t EASY_COM_CDECL easy_com_variant_set_host_api(const EasyComHostApi* api);

/* Copies the currently registered host callback table into `*out_api`. Thread-safe. */
void EASY_COM_CDECL easy_com_variant_get_host_api(EasyComHostApi* out_api);

/* ============================================================================
 * 4. Direct Lifecycle & Utility C Exports
 * ============================================================================ */

/* Ensures STA COM is initialized on the calling thread without unbalancing caller refs. */
void EASY_COM_CDECL easy_com_ensure_init(void);

/* Variant lifecycle helpers. */
void EASY_COM_CDECL easy_variant_init(EasyVariantStorage* storage);
void EASY_COM_CDECL easy_variant_clear(EasyVariantStorage* storage);
/* CT_OBJ_COPY semantics: `dst` must be empty/unowned (or bitwise-cloned by EasyCL);
 * self-copy (`dst == src`) is a safe no-op. Returns 1 on success, 0 on failure. */
int32_t EASY_COM_CDECL easy_variant_copy(EasyVariantStorage* dst, const EasyVariantStorage* src);
/* Allocates `sizeof(EasyVariantStorage)` via host `krnl_malloc`, zeros it, and initializes it. */
EasyVariantStorage* EASY_COM_CDECL easy_variant_alloc(void);

/* ComObject lifecycle helpers. */
void EASY_COM_CDECL easy_com_obj_init(EasyComObjectStorage* storage);
void EASY_COM_CDECL easy_com_obj_clear(EasyComObjectStorage* storage);
/* CT_OBJ_COPY semantics: `dst` must be empty/unowned; self-copy is a safe no-op. */
void EASY_COM_CDECL easy_com_obj_copy(EasyComObjectStorage* dst, const EasyComObjectStorage* src);
/* Allocates `sizeof(EasyComObjectStorage)` via host `krnl_malloc`, optionally AddRef'ing `unk`. */
EasyComObjectStorage* EASY_COM_CDECL easy_com_obj_alloc(void* unk, int32_t add_ref);

/* Font <-> IFont helpers.
 * `easy_com_font_from_ifont` always populates `*out_font` (falling back to DEFAULT_GUI_FONT
 * on error) and allocates `out_font->face_name` via host `krnl_malloc`.
 * Returns 1 if `unk` was a valid IFont, 0 if fallback was used (with `*out_err_code` set to -1/-6). */
int32_t EASY_COM_CDECL easy_com_font_from_ifont(
    void* unk,
    EasyFontData* out_font,
    int32_t* out_err_code);

/* Creates an OLE IFontDisp from `font` and returns an owned IUnknown* (or NULL on failure). */
void* EASY_COM_CDECL easy_com_ifont_from_font(const EasyFontData* font);

/* Marshals a single Easy `MDATA_INF` argument into a Win32 VARIANT (used by COM invocation & tests).
 * Returns 1 on success, 0 on unsupported/failed conversion. */
int32_t EASY_COM_CDECL easy_com_marshal_arg_to_variant(
    const EasyMDataInf* arg,
    uint16_t preferred_vt,
    EasyVariantStorage* out_var);

/* ============================================================================
 * 5. `变体型` (Variant, Type 48) — All 14 Command Entrypoints
 * ============================================================================ */

void EASY_COM_CDECL easy_variant_cmd_copy(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_variant_cmd_clear(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_variant_cmd_get_type(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_variant_cmd_get_count(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_variant_cmd_get_text(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_variant_cmd_get_num(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_variant_cmd_get_bool(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_variant_cmd_get_date(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_variant_cmd_get_object(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_variant_cmd_get_variant(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_variant_cmd_get_bin(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_variant_cmd_set(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_variant_cmd_create_array(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_variant_cmd_set_type(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);

/* ============================================================================
 * 6. `对象` (ComObject, Type 47) — All 27 Command Entrypoints
 * ============================================================================ */

void EASY_COM_CDECL easy_com_cmd_copy(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_com_cmd_clear(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_com_cmd_create_object(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_com_cmd_get_object(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_com_cmd_is_empty(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_com_cmd_is_equal(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_com_cmd_create_pic_disp_obj(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_com_cmd_create_font_disp_obj(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_com_cmd_get_pic(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_com_cmd_get_font(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_com_cmd_get_error_text(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_com_cmd_view_obj_inf(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);
void EASY_COM_CDECL easy_com_cmd_query_interface(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args);

/* Unified dispatcher for all 14 property-read / property-write / method-call commands.
 *   `mode`   : EASY_COM_MODE_GET_PROPERTY (1), EASY_COM_MODE_SET_PROPERTY (2),
 *              or EASY_COM_MODE_RUN_METHOD (3).
 *   `ret_dt` : Desired return DataType (e.g. EASY_SDT_TEXT, EASY_SDT_DOUBLE,
 *              EASY_SDT_BOOL, EASY_SDT_DATE_TIME, EASY_TYPE_COM_OBJECT,
 *              EASY_TYPE_VARIANT, or EASY_SDT_NULL). */
void EASY_COM_CDECL easy_com_cmd_invoke(
    EasyMDataInf* ret,
    int32_t argc,
    const EasyMDataInf* args,
    uint32_t ret_dt,
    int32_t mode);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRNLN_COM_VARIANT_CAPI_H */
