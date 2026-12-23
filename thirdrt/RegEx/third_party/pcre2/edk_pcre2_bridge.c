/*
 * Zero-leak isolated PCRE2 10.49 (8-bit + Unicode + SLJIT) compilation unit.
 *
 * - All public pcre2_*_8 functions are compiled with internal linkage (`static`)
 *   via PCRE2_EXP_DECL=static / PCRE2_EXP_DEFN=static.
 * - All SLJIT functions are compiled with internal linkage (`static`) via
 *   SLJIT_CONFIG_STATIC=1 (set by pcre2_jit_compile.c).
 * - All PCRE2 internal cross-module tables/functions are cleanly renamed to
 *   edk_rx_p2_* so zero unprefixed pcre2_* / _pcre2_* / sljit_* symbols exist
 *   in RegEx_static.lib / RegEx_static.a.
 *
 * The sole public API entry point used by C++ code is:
 *     const edk_pcre2_api* edk_lib_regex_pcre2_get_api(void);
 */

#include "edk_pcre2_bridge.h"

#define HAVE_CONFIG_H 1
#define PCRE2_CODE_UNIT_WIDTH 8
#define PCRE2_STATIC 1
#define PCRE2_EXP_DECL static
#define PCRE2_EXP_DEFN static

#ifdef _MSC_VER
#ifndef _CRT_SECURE_NO_DEPRECATE
#define _CRT_SECURE_NO_DEPRECATE 1
#endif
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS 1
#endif
#endif

/* Rename all PCRE2 internal cross-module symbols away from _pcre2_* */
#define _pcre2_utf8_table1                      edk_rx_p2_utf8_table1
#define _pcre2_utf8_table1_size                 edk_rx_p2_utf8_table1_size
#define _pcre2_utf8_table2                      edk_rx_p2_utf8_table2
#define _pcre2_utf8_table3                      edk_rx_p2_utf8_table3
#define _pcre2_utf8_table4                      edk_rx_p2_utf8_table4

#define _pcre2_OP_lengths_8                     edk_rx_p2_OP_lengths
#define _pcre2_callout_end_delims_8             edk_rx_p2_callout_end_delims
#define _pcre2_callout_start_delims_8           edk_rx_p2_callout_start_delims
#define _pcre2_default_compile_context_8        edk_rx_p2_default_compile_context
#define _pcre2_default_convert_context_8        edk_rx_p2_default_convert_context
#define _pcre2_default_match_context_8          edk_rx_p2_default_match_context
#define _pcre2_default_tables_8                 edk_rx_p2_default_tables
#define _pcre2_hspace_list_8                    edk_rx_p2_hspace_list
#define _pcre2_vspace_list_8                    edk_rx_p2_vspace_list
#define _pcre2_ucd_boolprop_sets_8              edk_rx_p2_ucd_boolprop_sets
#define _pcre2_ucd_caseless_sets_8              edk_rx_p2_ucd_caseless_sets
#define _pcre2_ucd_turkish_dotted_i_caseset_8   edk_rx_p2_ucd_turkish_dotted_i_caseset
#define _pcre2_ucd_nocase_ranges_8              edk_rx_p2_ucd_nocase_ranges
#define _pcre2_ucd_nocase_ranges_size_8         edk_rx_p2_ucd_nocase_ranges_size
#define _pcre2_ucd_digit_sets_8                 edk_rx_p2_ucd_digit_sets
#define _pcre2_ucd_script_sets_8                edk_rx_p2_ucd_script_sets
#define _pcre2_ucd_records_8                    edk_rx_p2_ucd_records
#define _pcre2_ucd_stage1_8                     edk_rx_p2_ucd_stage1
#define _pcre2_ucd_stage2_8                     edk_rx_p2_ucd_stage2
#define _pcre2_ucp_gbtable_8                    edk_rx_p2_ucp_gbtable
#define _pcre2_ucp_gentype_8                    edk_rx_p2_ucp_gentype
#define _pcre2_ucp_typerange_8                  edk_rx_p2_ucp_typerange
#define _pcre2_unicode_version_8                edk_rx_p2_unicode_version
#define _pcre2_utt_8                            edk_rx_p2_utt
#define _pcre2_utt_names_8                      edk_rx_p2_utt_names
#define _pcre2_utt_size_8                       edk_rx_p2_utt_size
#define _pcre2_ebcdic_1047_to_ascii_8           edk_rx_p2_ebcdic_1047_to_ascii
#define _pcre2_ascii_to_ebcdic_1047_8           edk_rx_p2_ascii_to_ebcdic_1047

#define _pcre2_auto_possessify_8                edk_rx_p2_auto_possessify
#define _pcre2_check_escape_8                   edk_rx_p2_check_escape
#define _pcre2_ckd_smul_8                       edk_rx_p2_ckd_smul
#define _pcre2_extuni_8                         edk_rx_p2_extuni
#define _pcre2_find_bracket_8                   edk_rx_p2_find_bracket
#define _pcre2_is_newline_8                     edk_rx_p2_is_newline
#define _pcre2_jit_free_rodata_8                edk_rx_p2_jit_free_rodata
#define _pcre2_jit_free_8                       edk_rx_p2_jit_free
#define _pcre2_jit_check_exec_8                 edk_rx_p2_jit_check_exec
#define _pcre2_jit_get_size_8                   edk_rx_p2_jit_get_size
#define _pcre2_jit_get_target_8                 edk_rx_p2_jit_get_target
#define _pcre2_memctl_malloc_8                  edk_rx_p2_memctl_malloc
#define _pcre2_ord2utf_8                        edk_rx_p2_ord2utf
#define _pcre2_script_run_8                     edk_rx_p2_script_run
#define _pcre2_strcmp_8                         edk_rx_p2_strcmp
#define _pcre2_strcmp_c8_8                      edk_rx_p2_strcmp_c8
#define _pcre2_strcpy_c8_8                      edk_rx_p2_strcpy_c8
#define _pcre2_strlen_8                         edk_rx_p2_strlen
#define _pcre2_strncmp_8                        edk_rx_p2_strncmp
#define _pcre2_strncmp_c8_8                     edk_rx_p2_strncmp_c8
#define _pcre2_study_8                          edk_rx_p2_study
#define _pcre2_valid_utf_8                      edk_rx_p2_valid_utf
#define _pcre2_was_newline_8                    edk_rx_p2_was_newline
#define _pcre2_xclass_8                         edk_rx_p2_xclass
#define _pcre2_eclass_8                         edk_rx_p2_eclass

#define _pcre2_posix_class_maps8                edk_rx_p2_posix_class_maps
#define _pcre2_update_classbits_8               edk_rx_p2_update_classbits
#define _pcre2_compile_class_nested_8           edk_rx_p2_compile_class_nested
#define _pcre2_compile_class_not_nested_8       edk_rx_p2_compile_class_not_nested
#define _pcre2_compile_get_hash_from_name8      edk_rx_p2_compile_get_hash_from_name
#define _pcre2_compile_find_named_group8        edk_rx_p2_compile_find_named_group
#define _pcre2_compile_find_dupname_details8    edk_rx_p2_compile_find_dupname_details
#define _pcre2_compile_add_name_to_table8       edk_rx_p2_compile_add_name_to_table
#define _pcre2_compile_parse_scan_substr_args8  edk_rx_p2_compile_parse_scan_substr_args
#define _pcre2_compile_parse_recurse_args8      edk_rx_p2_compile_parse_recurse_args

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#endif

/* Minimal 8-bit PCRE2 10.49 unity build */
#include "src/pcre2_tables.c"
#include "src/pcre2_chartables.c"
#include "src/pcre2_ucd.c"
#include "src/pcre2_chkdint.c"
#include "src/pcre2_string_utils.c"
#include "src/pcre2_valid_utf.c"
#include "src/pcre2_ord2utf.c"
#include "src/pcre2_newline.c"
#include "src/pcre2_extuni.c"
#include "src/pcre2_script_run.c"
#include "src/pcre2_find_bracket.c"
#include "src/pcre2_xclass.c"
#include "src/pcre2_auto_possess.c"
#include "src/pcre2_maketables.c"
#include "src/pcre2_context.c"
#include "src/pcre2_config.c"
#include "src/pcre2_error.c"
#include "src/pcre2_compile_cgroup.c"
#include "src/pcre2_compile_class.c"
#include "src/pcre2_compile.c"
#include "src/pcre2_study.c"
#include "src/pcre2_pattern_info.c"
#include "src/pcre2_match_data.c"
#include "src/pcre2_match.c"
#include "src/pcre2_jit_compile.c"

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

static const char* wrap_version(void) {
    static char ver_buf[64] = {0};
    if (ver_buf[0] == '\0') {
        pcre2_config_8(PCRE2_CONFIG_VERSION, ver_buf);
    }
    return ver_buf;
}

static int wrap_jit_available(void) {
    uint32_t jit = 0;
    if (pcre2_config_8(PCRE2_CONFIG_JIT, &jit) < 0) {
        return 0;
    }
    return jit != 0 ? 1 : 0;
}

static const char* wrap_jit_target(void) {
    static char target_buf[128] = {0};
    if (target_buf[0] == '\0') {
        if (pcre2_config_8(PCRE2_CONFIG_JITTARGET, target_buf) < 0) {
            return "";
        }
    }
    return target_buf;
}

static edk_pcre2_compile_context* wrap_compile_context_create(void) {
    return (edk_pcre2_compile_context*)pcre2_compile_context_create_8(NULL);
}

static void wrap_compile_context_free(edk_pcre2_compile_context* ctx) {
    pcre2_compile_context_free_8((pcre2_compile_context_8*)ctx);
}

static int wrap_set_newline(edk_pcre2_compile_context* ctx, uint32_t newline) {
    return pcre2_set_newline_8((pcre2_compile_context_8*)ctx, newline);
}

static edk_pcre2_match_context* wrap_match_context_create(void) {
    return (edk_pcre2_match_context*)pcre2_match_context_create_8(NULL);
}

static void wrap_match_context_free(edk_pcre2_match_context* ctx) {
    pcre2_match_context_free_8((pcre2_match_context_8*)ctx);
}

static int wrap_set_match_limit(edk_pcre2_match_context* ctx, uint32_t limit) {
    return pcre2_set_match_limit_8((pcre2_match_context_8*)ctx, limit);
}

static int wrap_set_depth_limit(edk_pcre2_match_context* ctx, uint32_t limit) {
    return pcre2_set_depth_limit_8((pcre2_match_context_8*)ctx, limit);
}

static int wrap_set_heap_limit(edk_pcre2_match_context* ctx, uint32_t limit) {
    return pcre2_set_heap_limit_8((pcre2_match_context_8*)ctx, limit);
}

static edk_pcre2_code* wrap_compile(
    const uint8_t* pattern, size_t length, uint32_t options,
    int* errorcode, size_t* erroroffset, edk_pcre2_compile_context* ccontext) {
    int local_err = 0;
    PCRE2_SIZE local_off = 0;
    pcre2_code_8* code = pcre2_compile_8(
        (PCRE2_SPTR8)pattern,
        (PCRE2_SIZE)length,
        options,
        errorcode ? errorcode : &local_err,
        &local_off,
        (pcre2_compile_context_8*)ccontext);
    if (erroroffset) {
        *erroroffset = (size_t)local_off;
    }
    return (edk_pcre2_code*)code;
}

static void wrap_code_free(edk_pcre2_code* code) {
    pcre2_code_free_8((pcre2_code_8*)code);
}

static int wrap_jit_compile(edk_pcre2_code* code, uint32_t options) {
    return pcre2_jit_compile_8((pcre2_code_8*)code, options);
}

static uint32_t wrap_capture_count(const edk_pcre2_code* code) {
    uint32_t count = 0;
    if (!code) return 0;
    if (pcre2_pattern_info_8((const pcre2_code_8*)code, PCRE2_INFO_CAPTURECOUNT, &count) != 0) {
        return 0;
    }
    return count;
}

static edk_pcre2_match_data* wrap_match_data_create(uint32_t ovecsize) {
    return (edk_pcre2_match_data*)pcre2_match_data_create_8(ovecsize, NULL);
}

static edk_pcre2_match_data* wrap_match_data_create_from_pattern(const edk_pcre2_code* code) {
    return (edk_pcre2_match_data*)pcre2_match_data_create_from_pattern_8(
        (const pcre2_code_8*)code, NULL);
}

static void wrap_match_data_free(edk_pcre2_match_data* match_data) {
    pcre2_match_data_free_8((pcre2_match_data_8*)match_data);
}

static size_t* wrap_get_ovector_pointer(edk_pcre2_match_data* match_data) {
    return (size_t*)pcre2_get_ovector_pointer_8((pcre2_match_data_8*)match_data);
}

static uint32_t wrap_get_ovector_count(edk_pcre2_match_data* match_data) {
    return pcre2_get_ovector_count_8((pcre2_match_data_8*)match_data);
}

static int wrap_match(
    const edk_pcre2_code* code,
    const uint8_t* subject, size_t length, size_t startoffset,
    uint32_t options, edk_pcre2_match_data* match_data,
    edk_pcre2_match_context* mcontext) {
    return pcre2_match_8(
        (const pcre2_code_8*)code,
        (PCRE2_SPTR8)subject,
        (PCRE2_SIZE)length,
        (PCRE2_SIZE)startoffset,
        options,
        (pcre2_match_data_8*)match_data,
        (pcre2_match_context_8*)mcontext);
}

static const edk_pcre2_api kEdkPcre2Api = {
    wrap_version,
    wrap_jit_available,
    wrap_jit_target,
    wrap_compile_context_create,
    wrap_compile_context_free,
    wrap_set_newline,
    wrap_match_context_create,
    wrap_match_context_free,
    wrap_set_match_limit,
    wrap_set_depth_limit,
    wrap_set_heap_limit,
    wrap_compile,
    wrap_code_free,
    wrap_jit_compile,
    wrap_capture_count,
    wrap_match_data_create,
    wrap_match_data_create_from_pattern,
    wrap_match_data_free,
    wrap_get_ovector_pointer,
    wrap_get_ovector_count,
    wrap_match
};

const edk_pcre2_api* edk_lib_regex_pcre2_get_api(void) {
    return &kEdkPcre2Api;
}
