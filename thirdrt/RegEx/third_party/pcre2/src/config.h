/* Portable cross-platform config.h for vendored PCRE2 10.49 (8-bit + Unicode + JIT). */
#ifndef EDK_REGEX_PCRE2_CONFIG_H
#define EDK_REGEX_PCRE2_CONFIG_H

#define HAVE_ASSERT_H 1

#ifdef _WIN32
#define HAVE_WINDOWS_H 1
#ifdef _MSC_VER
#define HAVE_BUILTIN_ASSUME 1
#endif
#else
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_UNISTD_H 1
#if defined(__GNUC__) || defined(__clang__)
#define HAVE_BUILTIN_MUL_OVERFLOW 1
#define HAVE_BUILTIN_UNREACHABLE 1
#endif
#endif

#define SUPPORT_PCRE2_8 1
#define SUPPORT_UNICODE 1

#ifndef EDK_PCRE2_DISABLE_JIT
#if defined(__i386__) || defined(_M_IX86) || defined(__x86_64__) || defined(_M_X64) || \
    defined(__aarch64__) || defined(_M_ARM64) || defined(__arm__) || defined(__riscv)
#define SUPPORT_JIT 1
#endif
#endif

#define PCRE2_EXPORT
#define LINK_SIZE               2
#define HEAP_LIMIT              20000000
#define MATCH_LIMIT             10000000
#define MATCH_LIMIT_DEPTH       MATCH_LIMIT
#define MAX_VARLOOKBEHIND       255
#define NEWLINE_DEFAULT         5
#define PARENS_NEST_LIMIT       250
#define PCRE2GREP_BUFSIZE       20480
#define PCRE2GREP_MAX_BUFSIZE   1048576
#define MAX_NAME_SIZE           128
#define MAX_NAME_COUNT          10000

#endif /* EDK_REGEX_PCRE2_CONFIG_H */
