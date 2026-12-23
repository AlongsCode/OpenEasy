// Linux x64. Link against the distributed core and exercise the legacy command ABI.
// Run in a fresh directory. --audio expects test.wav, test.mid and test.mp3 there.
#include <edk/abi.hpp>
#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <vector>
#include <unistd.h>
#include <sys/wait.h>
using namespace edk::abi;
namespace fs = std::filesystem;
using M = mdata_inf;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) {                                                                                          \
            std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x);                                             \
            std::exit(1);                                                                                    \
        }                                                                                                    \
    } while (0)
extern "C" {
void krnl_InitUserProgram();
void krnl_ShutdownUserProgram();
void krnl_MFree(void *);
void krnl_SetStaticDllCommands(unsigned, const char *const *, const char *const *);
void *krnl_ResolveDllCommand(unsigned);
void krnl_MReportError(int, unsigned, unsigned);
char *_krnl_MADir(const char *, int, int, void **);
void _krnl_MAFindClose(void *);
#define CMD(n) void krnln_fn##n(M *, int, M *)
CMD(SetSysTime);
CMD(GetObjectType);
CMD(SetDiskLabel);
CMD(GetDiskLabel);
CMD(PlayMidi);
CMD(GetScreenWidth);
CMD(GetScreenHeight);
CMD(GetCursorHorzPos);
CMD(GetCursorVertPos);
CMD(GetColorCount);
CMD(GetClipBoardText);
CMD(SetClipBoardText);
CMD(IsHaveTextInClip);
CMD(ClearClipBoard);
CMD(GetRunPath);
CMD(GetRunFileName);
CMD(GetPY);
CMD(GetSM);
CMD(GetYM);
CMD(GetDiskTotalSpace);
CMD(GetDiskFreeSpace);
CMD(GetAttr);
CMD(SetAttr);
CMD(GetTempFileName);
CMD(GetTickCount);
CMD(Rgb);
CMD(GetDataTypeSize);
CMD(GetHostName);
CMD(Ping);
CMD(IPToHostName);
CMD(HostNameToIP);
CMD(SetKeyText);
CMD(GetKeyText);
CMD(GetSysVer2);
CMD(GetLastError);
CMD(Run);
CMD(RunConsoleApp);
CMD(StrToUTF16);
CMD(UTF16ToStr);
CMD(PointerToPlatformInt);
CMD(SetDllCmdInf);
CMD(SetDllCmdLoadPath);
CMD(SetErrorManger);
CMD(PlayMusic);
CMD(PlayStop);
CMD(PlayMP3);
CMD(PausePlayMP3);
CMD(UnPausePlayMP3);
CMD(GetMP3PlayState);
CMD(LoadPic);
CMD(UnloadPic);
CMD(Stop);
}
M call(pfn_execute_cmd_t f, std::initializer_list<M> args = {}) {
    M out{};
    std::vector<M> copy(args);
    f(&out, int(copy.size()), copy.data());
    return out;
}
M num(int x) {
    M a{};
    a.m_dtDataType = sdt_int;
    a.m_int = x;
    return a;
}
M str(const char *s) {
    M a{};
    a.m_dtDataType = sdt_text;
    a.m_pText = const_cast<char *>(s);
    return a;
}
std::string take(char *s) {
    std::string v = s ? s : "";
    krnl_MFree(s);
    return v;
}
#define text(fn, ...) take(call(krnln_fn##fn, {__VA_ARGS__}).m_pText)
#define number(fn, ...) call(krnln_fn##fn, {__VA_ARGS__}).m_int

static int handler(int code, const char *message) {
    if (code == 4 && message && std::strstr(message, "12, 34"))
        std::puts("handled");
    std::fflush(stdout);
    return 1;
}
static void process_test() {
    CHECK(number(Run, str("/bin/true"), num(1)));
    CHECK(number(Run, str("/bin/true"), num(0)));
    CHECK(!number(Run, str("'/not/installed'"), num(1)));
    CHECK(!number(Run, str("bad 'quote")));
    char *out = nullptr, *err = nullptr;
    int rc = -1;
    M o = str(""), e = str(""), r = num(0);
    o.m_ppText = &out;
    e.m_ppText = &err;
    r.m_pInt = &rc;
    CHECK(number(RunConsoleApp, str("/bin/sh -c 'printf \"中 文\"; printf err >&2; exit 7'"), o, e, r));
    CHECK(rc == 7 && take(out) == "中 文" && take(err) == "err");
    out = err = nullptr;
    CHECK(number(RunConsoleApp, str("/usr/bin/printf '%s' 'a;b $HOME'"), o, M{}, r));
    CHECK(rc == 0 && take(out) == "a;b $HOME");
    CHECK(!number(RunConsoleApp, str("/not/installed")));
}
static void file_test() {
    CHECK(number(GetDiskTotalSpace) > 0 && number(GetDiskFreeSpace, str(".")) >= 0);
    CHECK(number(GetDiskTotalSpace, str("/no-such-krnln-directory")) == -1);
    const auto dir = fs::current_path();
    auto tmp = text(GetTempFileName, str(dir.c_str()));
    CHECK(fs::is_regular_file(tmp));
    CHECK(number(SetAttr, str(tmp.c_str()), num(1)));
    CHECK((number(GetAttr, str(tmp.c_str())) & 1) == 1);
    CHECK(number(SetAttr, str(tmp.c_str()), num(0)));
    CHECK((number(GetAttr, str(tmp.c_str())) & 1) == 0);
    CHECK(!number(SetAttr, str(tmp.c_str()), num(4)));
    fs::remove(tmp);
    CHECK(number(SetKeyText, str("归档.ini"), str("节"), str("名"), str("内容")));
    CHECK(text(GetKeyText, str("归档.ini"), str("节"), str("名")) == "内容");
    CHECK(number(SetKeyText, str("归档.ini"), str("节"), str("名"), M{}));
    CHECK(text(GetKeyText, str("归档.ini"), str("节"), str("名"), str("缺省")) == "缺省");
    fs::create_directory("子目录");
    std::ofstream("中文.ext") << 1;
    std::ofstream("中A.ext") << 2;
    std::ofstream(".hidden") << 3;
    CHECK((number(GetAttr, str(".hidden")) & 2) == 2);
    void *one = nullptr, *two = nullptr;
    auto a = take(_krnl_MADir("中?.ext", 0, 1, &one));
    CHECK(!a.empty() && one);
    CHECK(take(_krnl_MADir("子*", 16, 0, &two)) == "子目录");
    auto b = take(_krnl_MADir(nullptr, 0, 1, &one));
    CHECK(!b.empty() && a != b);
    CHECK(!_krnl_MADir(nullptr, 0, 1, &one) && !one);
    _krnl_MAFindClose(two);
    CHECK(take(_krnl_MADir(".hid*", 2, 0, nullptr)) == ".hidden");
}
static void dll_test() {
    auto dir = fs::current_path();
    fs::create_directories("libs");
    fs::create_symlink("/lib/x86_64-linux-gnu/libc.so.6", "libs/krnln-smoke-lib.so");
    const char *files[] = {"krnln-smoke-lib.so"};
    const char *funcs[] = {"getpid"};
    krnl_SetStaticDllCommands(1, files, funcs);
    text(SetDllCmdLoadPath, str((dir / "libs").c_str()));
    auto pid = []() {
        auto f = reinterpret_cast<int (*)()>(krnl_ResolveDllCommand(0));
        CHECK(f);
        return f();
    };
    CHECK(pid() == getpid());
    CHECK(!number(SetDllCmdInf, str("libc.so.6"), str("missing_symbol_krnln")));
    CHECK(number(SetDllCmdInf, str("libc.so.6"), str("getppid")));
    CHECK(pid() == getppid());
    CHECK(pid() == getpid());
    CHECK(text(SetDllCmdLoadPath) == (dir / "libs").string() + "/");
}
// Use an isolated Xvfb display. This test writes and clears its clipboard.
static void x11_test() {
    CHECK(!std::getenv("WAYLAND_DISPLAY") && std::getenv("KRNLN_TEST_XVFB"));
    CHECK(number(GetScreenWidth) == 900 && number(GetScreenHeight) == 600);
    CHECK(number(GetColorCount) == (1 << 24));
    int x = number(GetCursorHorzPos), y = number(GetCursorVertPos);
    CHECK(x >= 0 && x < 900 && y >= 0 && y < 600);
    CHECK(number(SetClipBoardText, str("Linux 中文")));
    CHECK(number(IsHaveTextInClip));
    CHECK(text(GetClipBoardText) == "Linux 中文");
    call(krnln_fnClearClipBoard);
    CHECK(!number(IsHaveTextInClip));
}
static void audio_test() {
    CHECK(!number(PlayMusic, str("absent.wav")));
    CHECK(number(PlayMusic, str("test.wav"), num(1)));
    call(krnln_fnPlayStop);
    CHECK(number(PlayMusic, str("test.mid")));
    call(krnln_fnPlayStop);
    call(krnln_fnPlayMidi, {num(2), num(1), str("test.mid"), str("test.mid")});
    call(krnln_fnPlayStop);
    std::ifstream f("test.wav", std::ios::binary);
    std::vector<unsigned char> data(8);
    data.insert(data.end(), std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    unsigned n = data.size() - 8;
    data[0] = 1;
    std::memcpy(data.data() + 4, &n, 4);
    M bytes{};
    bytes.m_dtDataType = sdt_bin;
    bytes.m_pBin = data.data();
    CHECK(number(PlayMusic, bytes));
    data.clear();
    call(krnln_fnPlayStop);
    call(krnln_fnPlayMP3, {num(-1), str("test.mp3")});
    CHECK(number(GetMP3PlayState) == 1);
    call(krnln_fnPausePlayMP3);
    CHECK(number(GetMP3PlayState) == -1);
    call(krnln_fnUnPausePlayMP3);
    CHECK(number(GetMP3PlayState) == 1);
    call(krnln_fnPlayStop);
    CHECK(number(GetMP3PlayState) == 0);
}
int main(int argc, char **argv) {
    krnl_InitUserProgram();
    if (argc == 2 && std::strcmp(argv[1], "--error") == 0) {
        M hook{};
        hook.m_dtDataType = sdt_sub_ptr;
        hook.m_dwSubCodeAdr = reinterpret_cast<std::uintptr_t>(handler);
        call(krnln_fnSetErrorManger, {hook});
        krnl_MReportError(4, 12, 34);
        return 1;
    }
    auto exe = fs::read_symlink("/proc/self/exe");
    CHECK(text(GetRunPath) == exe.parent_path() && text(GetRunFileName) == exe.filename());
    CHECK(text(GetPY, str("中")) == "zhong" && text(GetSM, str("中")) == "zh" &&
          text(GetYM, str("中")) == "ong");
    CHECK(number(Rgb, num(1), num(2), num(3)) == 0x30201 && number(GetDataTypeSize, num(9)) == 8);
    CHECK(number(GetSysVer2) == 4);
    M invalid_date{};
    invalid_date.m_dtDataType = sdt_date_time;
    invalid_date.m_date = -1.e9;
    CHECK(!number(SetSysTime, invalid_date));

    // One uncompressed 24-bit BMP pixel, including the byte-set header.
    unsigned char image[8 + 58] = {1, 0, 0, 0, 58, 0, 0, 0, 'B', 'M', 58};
    image[8 + 10] = 54;
    image[8 + 14] = 40;
    image[8 + 18] = image[8 + 22] = image[8 + 26] = 1;
    image[8 + 28] = 24;
    M pic{};
    pic.m_dtDataType = sdt_bin;
    pic.m_pBin = image;
    auto id = call(krnln_fnLoadPic, {pic});
    CHECK(id.m_intptr != 0);
    call(krnln_fnUnloadPic, {id});
    M field{};
    field.m_dtDataType = 0x10022;
    CHECK(text(GetObjectType, field) == "字段信息");
    CHECK(text(GetObjectType, num(10)).empty());
    CHECK(text(GetDiskLabel, str("/no-such-krnln-directory")).empty());
    // An overlong label must fail before any filesystem mutation.
    CHECK(!number(SetDiskLabel, str("."), str(std::string(256, 'a').c_str())));
    errno = ENOENT;
    CHECK(number(GetLastError) == ENOENT);
    double seconds = 0;
    std::ifstream("/proc/uptime") >> seconds;
    CHECK(std::abs(static_cast<int>(static_cast<unsigned>(number(GetTickCount)) -
                                    static_cast<unsigned long long>(seconds * 1000))) < 1000);
    call(krnln_fnStop);
    auto bin = call(krnln_fnStrToUTF16, {str("中😀")});
    CHECK(bin.m_pBin && bin.m_pBin[4] == 8 && !bin.m_pBin[14] && !bin.m_pBin[15]);
    CHECK(text(UTF16ToStr, bin) == "中😀");
    krnl_MFree(bin.m_pBin);
    std::intptr_t wide = 0x1'0000'0012;
    M ptr{};
    ptr.m_dtDataType = sdt_ptr;
    ptr.m_uintptr = reinterpret_cast<std::uintptr_t>(&wide);
    CHECK(call(krnln_fnPointerToPlatformInt, {ptr}).m_intptr == wide);
    CHECK(!text(GetHostName).empty() && text(HostNameToIP, str("localhost")) == "127.0.0.1");
    CHECK(!text(IPToHostName, str("127.0.0.1")).empty());
    if (fs::exists("/usr/bin/ping") || fs::exists("/bin/ping"))
        CHECK(number(Ping, str("127.0.0.1"), num(1000)) >= 0);
    else
        CHECK(number(Ping, str("127.0.0.1"), num(1000)) == -1);
    char scratch[] = "/tmp/krnln-check-XXXXXX";
    CHECK(mkdtemp(scratch));
    const auto original = fs::current_path();
    fs::current_path(scratch);
    file_test();
    process_test();
    dll_test();
    fs::current_path(original);
    fs::remove_all(scratch);
    if (argc == 2 && std::strcmp(argv[1], "--audio") == 0)
        audio_test();
    if (argc == 2 && std::strcmp(argv[1], "--isolated-x11") == 0)
        x11_test();
    krnl_ShutdownUserProgram();
    std::puts("PASS Linux commands");
}
