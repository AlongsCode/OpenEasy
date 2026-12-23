#include <windows.h>
#include <GL/gl.h>
#include <array>
#include <cmath>
#include <edk.hpp>
#include <vector>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

namespace abi = edk::abi;
using Value = abi::mdata_inf;

namespace {

abi::notify_ret_t EDK_WINAPI host(abi::NotifySys code, abi::notify_param_t a, abi::notify_param_t b) {
    switch (code) {
    case abi::NotifySys::NrsMalloc:
        return reinterpret_cast<abi::notify_ret_t>(std::calloc(1, a));
    case abi::NotifySys::NrsMfree:
        std::free(reinterpret_cast<void *>(a));
        return 0;
    default:
        return 0;
    }
}

Value integer(int n) {
    Value out{};
    out.m_dtDataType = abi::sdt_int;
    out.m_int = n;
    return out;
}

Value text(const char *s) {
    Value v{};
    v.m_dtDataType = abi::sdt_text;
    v.m_pText = const_cast<char *>(s);
    return v;
}
std::string consume(Value v) {
    std::string s = v.m_pText ? v.m_pText : "";
    if (v.m_pText)
        edk::host::free(v.m_pText);
    return s;
}
} // namespace
#define VERIFY(x)                                                                                            \
    if (!(x)) {                                                                                              \
        std::cerr << "FAILED at " << __LINE__ << " " << #x << std::endl;                                     \
        return 11;                                                                                           \
    }
Value d(double x) {
    Value v{};
    v.m_dtDataType = abi::sdt_double;
    v.m_double = x;
    return v;
}
Value ref(double &x) {
    Value v = d(x);
    v.m_pDouble = &x;
    return v;
}
Value ref(int &x) {
    Value v = integer(x);
    v.m_pInt = &x;
    return v;
}
void WINAPI selection() {
    glPushName(42);
    glRectd(-.5, -.5, .5, .5);
    glPopName();
}
using Bytes = std::vector<unsigned char>;
template <class T> void add(Bytes &out, T v) {
    auto p = (unsigned char *)&v;
    out.insert(out.end(), p, p + sizeof v);
}
void chunk(Bytes &out, uint16_t id, const Bytes &src) {
    add(out, id);
    add(out, uint32_t(src.size() + 6));
    out.insert(out.end(), src.begin(), src.end());
}
void save(const char *name, const Bytes &b) {
    std::ofstream(name, std::ios::binary).write((const char *)b.data(), b.size());
}
void examples() {
    Bytes vertices, faces, mesh, obj{'t', 0}, editor, root, file;
    add(vertices, uint16_t(3));
    for (float x : {-.8f, -.8f, 0.f, .8f, -.8f, 0.f, 0.f, .8f, 0.f})
        add(vertices, x);
    for (int i : {1, 0, 1, 2, 0})
        add(faces, uint16_t(i));
    Bytes group{'m', 0, 1, 0, 0, 0};
    chunk(faces, 0x4130, group);
    chunk(mesh, 0x4110, vertices);
    chunk(mesh, 0x4120, faces);
    Bytes uv;
    add(uv, uint16_t(3));
    for (float x : {0.f, 0.f, 1.f, 0.f, .5f, 1.f})
        add(uv, x);
    chunk(mesh, 0x4140, uv);
    chunk(obj, 0x4100, mesh);
    chunk(editor, 0x4000, obj);
    Bytes mat, map;
    chunk(mat, 0xa000, {'m', 0});
    chunk(map, 0xa300, {'p', '.', 'b', 'm', 'p', 0});
    chunk(mat, 0xa200, map);
    chunk(editor, 0xafff, mat);
    chunk(root, 0x3d3d, editor);
    chunk(file, 0x4d4d, root);
    save("model.3ds", file);
    file.pop_back();
    save("bad.3ds", file);
    Bytes bmp(58);
    bmp[0] = 'B';
    bmp[1] = 'M';
    bmp[2] = 58;
    bmp[10] = 54;
    bmp[14] = 40;
    bmp[18] = 1;
    bmp[22] = 1;
    bmp[26] = 1;
    bmp[28] = 24;
    bmp[56] = 255;
    save("p.bmp", bmp);
    Bytes tga(21);
    tga[2] = 2;
    tga[12] = 1;
    tga[14] = 1;
    tga[16] = 24;
    tga[20] = 255;
    save("p.tga", tga);
}
int wmain(int argc, wchar_t **argv) {
    if (argc < 2)
        return 1;
    std::cout << std::unitbuf;
    const auto module = LoadLibraryW(argv[1]);
    if (!module) {
        std::cerr << GetLastError() << '\n';
        return 2;
    }
    using LoadInfo = abi::lib_info *(WINAPI *)();
    const auto load_info = reinterpret_cast<LoadInfo>(GetProcAddress(module, "GetNewInf"));
    if (!load_info)
        return 3;
    const auto *info = load_info();
    if (!info || info->m_nCmdCount != 126)
        return 4;
    info->m_pfnNotify(abi::NotifyLib::SysNotifyFunction, reinterpret_cast<abi::notify_param_t>(host), 0);
    edk::host::set_notify_sys(host);
    auto call = [&](int i, std::initializer_list<Value> args = {}) {
        Value out{};
        std::vector<Value> v(args);
        info->m_pCmdsFunc[i](&out, (int)v.size(), v.data());
        return out;
    };
    VERIFY(info->m_nLibConstCount == 166 && info->m_nDataTypeCount == 1);
    for (int i = 0; i < 126; ++i)
        VERIFY(info->m_pCmdsFunc[i]);
    const auto dir =
        std::filesystem::temp_directory_path() / ("easygl-" + std::to_string(GetCurrentProcessId()));
    const auto previous = std::filesystem::current_path();
    VERIFY(std::filesystem::create_directory(dir));
    std::filesystem::current_path(dir);
    examples();
    WNDCLASSW wc{};
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"EasyGLTest";
    VERIFY(RegisterClassW(&wc));
    HWND w =
        CreateWindowW(wc.lpszClassName, L"", WS_POPUP, 0, 0, 96, 96, nullptr, nullptr, wc.hInstance, nullptr);
    VERIFY(w);
    auto i = integer;
    auto hwnd = i((int)(INT_PTR)w);
    auto dc = i(call(5, {hwnd}).m_int);
    VERIFY(dc.m_int);
    PIXELFORMATDESCRIPTOR p{};
    p.nSize = sizeof(p);
    p.nVersion = 1;
    p.dwFlags = PFD_DRAW_TO_WINDOW | PFD_DOUBLEBUFFER | PFD_SUPPORT_OPENGL;
    p.cColorBits = 24;
    p.cDepthBits = 24;
    Value desc{};
    desc.m_pCompoundData = &p;
    auto format = i(call(0, {dc, desc}).m_int);
    VERIFY(format.m_int > 0);
    VERIFY(call(1, {dc, format, desc}).m_bool);
    auto ctx = i(call(2, {dc}).m_int);
    VERIFY(ctx.m_int > 0);
    VERIFY(call(3, {dc, ctx}).m_bool);
    std::cout << "renderer=" << glGetString(GL_RENDERER) << " version=" << glGetString(GL_VERSION) << '\n';
    call(15, {i(0), i(0), i(96), i(96)});
    call(42, {i(GL_COLOR_BUFFER_BIT)});
    call(48, {d(1), d(0), d(0), d(1)});
    call(21, {i(GL_TRIANGLES)});
    call(23, {d(-1), d(-1), d(0)});
    call(23, {d(1), d(-1), d(0)});
    call(23, {d(0), d(1), d(0)});
    call(22);
    unsigned char pixel[4]{};
    glReadPixels(48, 48, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    VERIFY(pixel[0] > 245 && pixel[1] < 10 && pixel[2] < 10);
    std::cout << "triangle center RGB=" << int(pixel[0]) << "," << int(pixel[1]) << "," << int(pixel[2])
              << "\n";
    VERIFY(call(38, {dc}).m_bool);
    double x = 0, y = 0, z = 0;
    VERIFY(call(123, {d(.5), d(.5), d(0), ref(x), ref(y), ref(z)}).m_bool);
    VERIFY(x == 72 && y == 24 && z == .5);
    VERIFY(call(124, {d(x), d(y), d(z), ref(x), ref(y), ref(z)}).m_bool);
    VERIFY(x == .5 && y == .5 && z == 0);
    int tex{};
    call(65, {i(1), ref(tex)});
    VERIFY(tex);
    call(59, {i(GL_TEXTURE_2D), i(tex)});
    call(60, {i(GL_TEXTURE_2D), i(GL_TEXTURE_MIN_FILTER), i(GL_NEAREST)});
    GLint filter{};
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &filter);
    VERIFY(filter == GL_NEAREST);
    Value bin{};
    bin.m_dtDataType = abi::sdt_bin;
    bin.m_pBin = edk::host::clone_bin(Bytes(16, 255));
    VERIFY(call(62, {i(0), i(4), i(2), i(2), i(GL_RGBA), bin}).m_bool);
    VERIFY(!call(62, {i(0), i(4), i(8), i(8), i(GL_RGBA), bin}).m_bool);
    edk::host::free(bin.m_pBin);
    VERIFY(call(67, {text("p.bmp"), i(255)}).m_bool);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    VERIFY(pixel[0] > 245 && pixel[3] == 0);
    int width{}, height{};
    VERIFY(call(125, {text("p.tga"), Value{}, ref(width), ref(height)}).m_bool);
    VERIFY(width == 1 && height == 1);
    VERIFY(call(116, {i(tex)}).m_bool);
    VERIFY(call(117, {i(1), i(tex)}).m_int == 1);
    VERIFY(!call(116, {i(tex)}).m_bool);
    void *data = edk::make_int_ary(std::vector<int>(2));
    Value ids{};
    ids.m_dtDataType = abi::sdt_int | abi::dt_is_ary;
    ids.m_ppAryData = &data;
    call(65, {i(4), ids});
    edk::array_view<int> ar(data);
    VERIFY(ar.size() == 2 && ar[0] && ar[1] && ar[0] != ar[1]);
    Value array = ids;
    array.m_pAryData = data;
    VERIFY(call(117, {Value{}, array}).m_int == 2);
    Value cb{};
    cb.m_dwSubCodeAdr = (uintptr_t)selection;
    VERIFY(call(122, {i(48), i(48), i(3), i(3), cb, ids}).m_int == 1);
    edk::array_view<int> hits(data);
    VERIFY(hits.size() == 4 && hits[0] == 1 && hits[3] == 42);
    auto list = i(call(70, {i(1)}).m_int);
    VERIFY(list.m_int > 0);
    VERIFY(!call(103, {text("bad.3ds"), list, ids}).m_bool);
    VERIFY(call(103, {text("model.3ds"), list, ids}).m_bool);
    VERIFY(call(72, {list}).m_bool);
    VERIFY(call(71, {list}).m_bool);
    VERIFY(call(73, {list, i(1)}).m_bool);
    VERIFY(edk::array_view<int>(data).size() == 1);
    array.m_pAryData = data;
    VERIFY(call(117, {Value{}, array}).m_int == 1);
    edk::host::free(data);
    std::cout << "project/unproject, selection, texture IDs, RGBA, BMP key, TGA, 3DS list and truncated file "
                 "PASS\n";
    for (int n = 83; n <= 105; n++) {
        if (n >= 101 && n <= 103)
            continue;
        call(42, {i(GL_COLOR_BUFFER_BIT)});
        glLoadIdentity();
        glScaled(.45, .45, .45);
        glRotated(25, 1, 0, 0);
        if (n <= 84)
            call(n, {d(1), i(12), i(8)});
        else if (n <= 86)
            call(n, {d(1)});
        else if (n <= 90)
            call(n, {d(.5), d(1), i(12), i(8)});
        else if (n <= 98)
            call(n);
        else if (n <= 100)
            call(n, {d(1), d(1), i(12)});
        else
            call(n, {d(.8), d(.5), d(1), i(12), i(8)});
        VERIFY(consume(call(101)).empty());
        Bytes red(96 * 96);
        glReadPixels(0, 0, 96, 96, GL_RED, GL_UNSIGNED_BYTE, red.data());
        if (std::count_if(red.begin(), red.end(), [](auto c) { return c > 0; }) < 4) {
            std::cerr << "empty shape " << n << '\n';
            return 12;
        }
    }
    // Negative dimensions and counts are normalized by the legacy commands.
    auto render = [&](int id, std::initializer_list<Value> args) {
        call(42, {i(GL_COLOR_BUFFER_BIT)});
        call(id, args);
        Bytes red(96 * 96);
        glReadPixels(0, 0, 96, 96, GL_RED, GL_UNSIGNED_BYTE, red.data());
        return red;
    };
    VERIFY(render(83, {d(-1), i(-12), i(-8)}) == render(83, {d(1), i(12), i(8)}));
    VERIFY(render(85, {d(0)}) == render(85, {d(1)}));
    VERIFY(render(89, {d(1), d(.5), i(12), i(8)}) == render(89, {d(.5), d(1), i(12), i(8)}));
    VERIFY(render(89, {d(.5), d(.5), i(12), i(8)}) == render(89, {d(.5), d(1.5), i(12), i(8)}));
    struct ControlPoints {
        int rank = 1, count = 12;
        double xyz[12]{0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0};
    } points;
    Value pts{};
    pts.m_dtDataType = abi::sdt_double;
    pts.m_pAryData = &points;
    VERIFY(call(108, {d(0), d(1), pts}).m_int == 4);
    VERIFY(call(112, {d(0), d(1), i(-2), d(0), d(1), pts}).m_int == 4);
    VERIFY(!call(112, {d(0), d(1), i(0), d(0), d(1), pts}).m_int);
    std::cout << "dimension defaults, torus radii, curve and surface controls PASS\n";
    call(50, {i(-1)});
    VERIFY(!consume(call(101)).empty());
    VERIFY(consume(call(101)).empty());
    VERIFY(call(3, {i(0), i(0)}).m_bool);
    VERIFY(call(4, {ctx}).m_bool);
    VERIFY(!call(4, {ctx}).m_bool);
    call(7, {hwnd, dc});
    DestroyWindow(w);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    std::cout << "20 solid/wire pixel checks, error and release PASS\n";
    std::filesystem::current_path(previous);
    for (auto file : {"model.3ds", "bad.3ds", "p.bmp", "p.tga"})
        std::filesystem::remove(dir / file);
    std::filesystem::remove(dir);
    FreeLibrary(module);
    return 0;
}
