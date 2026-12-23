#ifndef EC_OS_PLATFORM_H
#define EC_OS_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 *  EasyCore 平台 OS 隔离接缝（纯 C99，零系统头、零 AlGUI 头、零平台类型）
 *
 *  供 platform-neutral 的 easy_ide_core 与上层 UI 共同调用：
 *    - 字符编码转换（GBK / Big5 / Shift-JIS / UTF-8）
 *    - 动态支持库加载（Win32 LoadLibraryW / POSIX dlopen）
 *    - FIPS 180-4 SHA-256 指纹
 *    - 可执行文件目录与环境变量查询（UTF-8）
 *    - 子进程捕获执行（easycl 编译）与异步运行/终止（F5 / Ctrl+F5）
 * ========================================================================== */

typedef enum ec_charset {
    EC_CHARSET_UNKNOWN = 0,
    EC_CHARSET_GBK     = 1, /* CP936 / GB18030 */
    EC_CHARSET_ASCII   = 2,
    EC_CHARSET_BIG5    = 3, /* CP950 */
    EC_CHARSET_SJIS    = 4, /* CP932 */
    EC_CHARSET_UTF8    = 5
} ec_charset;

/* 外部编码 -> 内部 UTF-8（两段式查询契约：out_buf == NULL 或 out_cap == 0 返回所需字节数，不含 NUL）。 */
size_t ec_codec_to_utf8(const char* src, size_t src_len, ec_charset charset,
                        char* out_buf, size_t out_cap);

/* 内部 UTF-8 -> 外部目标编码。 */
size_t ec_codec_from_utf8(const char* utf8, size_t utf8_len, ec_charset charset,
                          char* out_buf, size_t out_cap);

/* ---- 动态支持库桥（Win32 LoadLibraryW / POSIX dlopen） --------------------- */
typedef struct ec_dynlib ec_dynlib;

ec_dynlib*  ec_dynlib_open(const char* path_utf8, char* err_buf, size_t err_cap);
void*       ec_dynlib_sym(ec_dynlib* lib, const char* symbol_name);
void        ec_dynlib_close(ec_dynlib* lib);

/* ---- FIPS 180-4 SHA-256 & RFC 1321 MD5 ------------------------------------- */
void    ec_sha256_hex(const uint8_t* data, size_t len, char out_hex65[65]);
int32_t ec_sha256_file_hex(const char* path_utf8, char out_hex65[65]);
void    ec_md5_hex(const uint8_t* data, size_t len, char out_hex33[33]);
int32_t ec_md5_file_hex(const char* path_utf8, char out_hex33[33]);

/* ---- 路径与环境变量查询（UTF-8，两段式查询契约） --------------------------- */
size_t ec_executable_dir(char* out_buf, size_t out_cap);
size_t ec_env_get(const char* name_utf8, char* out_buf, size_t out_cap);

/* ---- 子进程执行与会话管理（UTF-8） ----------------------------------------- */
typedef void (*ec_process_line_fn)(const char* line_utf8, void* user);

/* 同步执行外部命令并逐行回调合并后的 stdout/stderr（自动识别 UTF-8 / GBK）。
 *   exe_utf8:      可执行文件路径（UTF-8）
 *   argv_utf8:     NULL 结尾的参数数组（不含 argv[0]；可为 NULL 表示无参数）
 *   cwd_utf8:      工作目录（可为 NULL 继承当前工作目录）
 *   on_line:       每行回调（已去 \r\n，UTF-8；可为 NULL）
 *   out_exit_code: 若非 NULL 且启动成功，写入进程退出码
 * 返回 1 表示进程成功启动并结束，返回 0 表示进程启动失败。 */
int32_t ec_process_run_capture(const char* exe_utf8,
                               const char* const* argv_utf8,
                               const char* cwd_utf8,
                               ec_process_line_fn on_line,
                               void* user,
                               int32_t* out_exit_code);

/* 可选 stdin_utf8 通过匿名管道一次写入（最多 4096 字节），stop_file_utf8 用于协作取消。
 * 当检测到 stop_file_utf8 存在时，先给予子进程短暂宽限自行收尾，超时则强行终止，避免卡死。 */
int32_t ec_process_run_capture_ex(const char* exe_utf8,
                                  const char* const* argv_utf8,
                                  const char* cwd_utf8,
                                  const char* stop_file_utf8,
                                  const char* stdin_utf8,
                                  ec_process_line_fn on_line,
                                  void* user,
                                  int32_t* out_exit_code);

/* 通过系统命令解释器（Windows cmd.exe /d /s /c，POSIX /bin/sh -c）执行命令行并逐行捕获合并后的 stdout/stderr。
 * 支持 PATH 查找、批处理/脚本、管道与内置命令，适用于编译前/编译后自定义构建动作。 */
int32_t ec_process_run_shell_capture(const char* command_utf8,
                                     const char* cwd_utf8,
                                     ec_process_line_fn on_line,
                                     void* user,
                                     int32_t* out_exit_code);

/* 异步启动并管理运行期目标进程（F5 运行 / Ctrl+F5 终止）。 */
typedef struct ec_proc ec_proc;

ec_proc* ec_process_spawn(const char* exe_utf8,
                          const char* const* argv_utf8,
                          const char* cwd_utf8,
                          int32_t new_console);
int32_t  ec_process_is_alive(ec_proc* proc);
int32_t  ec_process_terminate(ec_proc* proc);
void     ec_process_close(ec_proc* proc);

/* 在操作系统文件管理器中打开目录或定位文件（Windows Explorer / Linux xdg-open）。成功返回 1。 */
int32_t  ec_open_in_file_manager(const char* path_utf8);

#ifdef __cplusplus
}
#endif

#endif /* EC_OS_PLATFORM_H */
