#ifndef EDK_REGEX_PCRE2_BRIDGE_H
#define EDK_REGEX_PCRE2_BRIDGE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct edk_pcre2_code_s            edk_pcre2_code;
typedef struct edk_pcre2_compile_context_s edk_pcre2_compile_context;
typedef struct edk_pcre2_match_context_s   edk_pcre2_match_context;
typedef struct edk_pcre2_match_data_s      edk_pcre2_match_data;

/* Option constants mirrored from PCRE2 10.49 */
enum {
    EDK_PCRE2_ANCHORED          = 0x80000000u,
    EDK_PCRE2_NO_UTF_CHECK      = 0x40000000u,
    EDK_PCRE2_ENDANCHORED       = 0x20000000u,

    EDK_PCRE2_CASELESS          = 0x00000008u,
    EDK_PCRE2_DOLLAR_ENDONLY    = 0x00000010u,
    EDK_PCRE2_DOTALL            = 0x00000020u,
    EDK_PCRE2_MULTILINE         = 0x00000400u,
    EDK_PCRE2_UCP               = 0x00020000u,
    EDK_PCRE2_UTF               = 0x00080000u,

    EDK_PCRE2_NOTBOL            = 0x00000001u,
    EDK_PCRE2_NOTEOL            = 0x00000002u,
    EDK_PCRE2_NOTEMPTY          = 0x00000004u,
    EDK_PCRE2_NOTEMPTY_ATSTART  = 0x00000008u,
    EDK_PCRE2_NO_JIT            = 0x00002000u,

    EDK_PCRE2_JIT_COMPLETE      = 0x00000001u,

    EDK_PCRE2_NEWLINE_ANYCRLF   = 5,
    EDK_PCRE2_ERROR_NOMATCH     = -1
};

#define EDK_PCRE2_UNSET ((size_t)-1)

typedef struct edk_pcre2_api_s {
    const char* (*version)(void);
    int         (*jit_available)(void);
    const char* (*jit_target)(void);

    edk_pcre2_compile_context* (*compile_context_create)(void);
    void (*compile_context_free)(edk_pcre2_compile_context* ctx);
    int  (*set_newline)(edk_pcre2_compile_context* ctx, uint32_t newline);

    edk_pcre2_match_context* (*match_context_create)(void);
    void (*match_context_free)(edk_pcre2_match_context* ctx);
    int  (*set_match_limit)(edk_pcre2_match_context* ctx, uint32_t limit);
    int  (*set_depth_limit)(edk_pcre2_match_context* ctx, uint32_t limit);
    int  (*set_heap_limit)(edk_pcre2_match_context* ctx, uint32_t limit);

    edk_pcre2_code* (*compile)(
        const uint8_t* pattern, size_t length, uint32_t options,
        int* errorcode, size_t* erroroffset, edk_pcre2_compile_context* ccontext);
    void (*code_free)(edk_pcre2_code* code);
    int  (*jit_compile)(edk_pcre2_code* code, uint32_t options);
    uint32_t (*capture_count)(const edk_pcre2_code* code);

    edk_pcre2_match_data* (*match_data_create)(uint32_t ovecsize);
    edk_pcre2_match_data* (*match_data_create_from_pattern)(const edk_pcre2_code* code);
    void (*match_data_free)(edk_pcre2_match_data* match_data);
    size_t*  (*get_ovector_pointer)(edk_pcre2_match_data* match_data);
    uint32_t (*get_ovector_count)(edk_pcre2_match_data* match_data);

    int (*match)(
        const edk_pcre2_code* code,
        const uint8_t* subject, size_t length, size_t startoffset,
        uint32_t options, edk_pcre2_match_data* match_data,
        edk_pcre2_match_context* mcontext);
} edk_pcre2_api;

const edk_pcre2_api* edk_lib_regex_pcre2_get_api(void);

#ifdef __cplusplus
}
#endif

#endif /* EDK_REGEX_PCRE2_BRIDGE_H */
