#include "library.hpp"
#include <mutex>
#include <unordered_map>
#include <cstring>
#include <limits>
namespace easygl {
namespace {
// The original commands store HGLRCs in signed 32-bit variables on both targets.
std::mutex contexts_lock;
std::unordered_map<int, HGLRC> contexts;
int next_id = 1;
thread_local GLenum pending{};
void fail(GLenum e = GL_INVALID_VALUE) {
    if (!pending)
        pending = e;
}
template <class T> void read_array(double *v, int count, void *p) {
    edk::array_view<T> a(p);
    for (int i = 0; i < count && size_t(i) < a.size(); ++i)
        v[i] = a[i];
}
void replace(void **p, const std::vector<int> &a) {
    if (!p)
        return;
    auto buf = edk::make_int_ary(a);
    if (!buf)
        return;
    if (*p)
        edk::host::free(*p);
    *p = buf;
}
int pick(Raw *a) {
    auto dst = a[5].m_ppAryData;
    if (!dst)
        return 0;
    replace(dst, {});
    if (!a[4].m_dwSubCodeAdr || a[2].m_int <= 0 || a[3].m_int <= 0 || !wglGetCurrentContext())
        return 0;
    GLint mode{}, view[4]{}, state{}, depth{}, maxdepth{};
    glGetIntegerv(GL_RENDER_MODE, &state);
    glGetIntegerv(GL_PROJECTION_STACK_DEPTH, &depth);
    glGetIntegerv(GL_MAX_PROJECTION_STACK_DEPTH, &maxdepth);
    if (state != GL_RENDER || depth >= maxdepth)
        return 0;
    glGetIntegerv(GL_VIEWPORT, view);
    glGetIntegerv(GL_MATRIX_MODE, &mode);
    GLdouble projection[16];
    glGetDoublev(GL_PROJECTION_MATRIX, projection);
    std::vector<GLuint> buffer(65536);
    glSelectBuffer((GLsizei)buffer.size(), buffer.data());
    glRenderMode(GL_SELECT);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    gluPickMatrix(a[0].m_int, view[1] + double(view[3]) - a[1].m_int, a[2].m_int, a[3].m_int, view);
    glMultMatrixd(projection);
    glMatrixMode(GL_MODELVIEW);
    glInitNames();
    reinterpret_cast<void(EDK_WINAPI *)()>(a[4].m_dwSubCodeAdr)();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(mode);
    int hits = glRenderMode(GL_RENDER);
    glSelectBuffer(0, nullptr);
    if (hits <= 0)
        return 0;
    size_t offset = 0;
    for (int i = 0; i < hits; i++) {
        if (offset + 3 > buffer.size() || buffer[offset] > buffer.size() - offset - 3)
            return 0;
        offset += 3 + buffer[offset];
    }
    std::vector<int> ints(offset);
    memcpy(ints.data(), buffer.data(), offset * sizeof(int));
    replace(dst, ints);
    return hits;
}
} // namespace
bool ok() {
    if (!wglGetCurrentContext())
        return false;
    GLenum e = glGetError();
    if (e)
        fail(e);
    return e == GL_NO_ERROR;
}
int create(int h) {
    std::lock_guard lock(contexts_lock);
    auto c = wglCreateContext(dc(h));
    if (!c)
        return 0;
    while (contexts.contains(next_id))
        next_id = next_id == INT_MAX ? 1 : next_id + 1;
    int n = next_id;
    next_id = next_id == INT_MAX ? 1 : next_id + 1;
    try {
        contexts.emplace(n, c);
    } catch (...) {
        wglDeleteContext(c);
        return 0;
    }
    return n;
}
bool current(int h, int id) {
    if (!id)
        return wglMakeCurrent(nullptr, nullptr) != 0;
    std::lock_guard lock(contexts_lock);
    auto it = contexts.find(id);
    return it != contexts.end() && wglMakeCurrent(dc(h), it->second);
}
bool destroy(int id) {
    std::lock_guard lock(contexts_lock);
    auto it = contexts.find(id);
    if (it == contexts.end() || !wglDeleteContext(it->second))
        return false;
    contexts.erase(it);
    return true;
}
void raw(int op, Raw *out, int argc, Raw *a) noexcept {
    Raw ignored{};
    if (!out)
        out = &ignored;
    *out = {};
    if (!a)
        return;
    try {
        if (op <= 1) {
            if (argc < op + 2)
                return;
            static_assert(sizeof(PIXELFORMATDESCRIPTOR) == 40);
            auto p = a[op + 1].m_pCompoundData;
            if (!p)
                return;
            PIXELFORMATDESCRIPTOR fmt{};
            memcpy(&fmt, p, sizeof(fmt));
            fmt.nSize = sizeof(fmt);
            fmt.nVersion = 1;
            if (!op)
                out->m_int = ChoosePixelFormat(dc(a[0].m_int), &fmt);
            else
                out->m_bool = SetPixelFormat(dc(a[0].m_int), a[1].m_int, &fmt);
        } else if (op == 65 && argc >= 2) {
            int n = a[0].m_int;
            if (n < 1 || !a[1].m_pInt)
                return;
            if (a[1].m_dtDataType & abi::dt_is_ary) {
                auto p = *a[1].m_ppAryData;
                if (!p)
                    return;
                edk::array_view<int> ids(p);
                if (ids.empty())
                    return;
                auto hdr = static_cast<int *>(p);
                auto count = std::min(ids.size(), (size_t)n);
                glGenTextures((int)count, (GLuint *)(hdr + 1 + hdr[0]));
            } else
                glGenTextures(1, (GLuint *)a[1].m_pInt);
        } else if (op == 103 && argc >= 3 && a[0].m_pText)
            out->m_bool = model(a[0].m_pText, a[1].m_int, a[2].m_ppAryData);
        else if (op == 122 && argc >= 6)
            out->m_int = pick(a);
    } catch (...) {
        fail(GL_OUT_OF_MEMORY);
    }
}
void param(int op, int target, int name, edk::any_arg arg) {
    const auto *s = arg.raw();
    if (!s)
        return;
    // A scalar argument may stand for a GL enum. Convert by runtime type, not bit pattern.
    double v[4] = {0, 0, 0, 1};
    auto dt = s->m_dtDataType;
    if (dt & abi::dt_is_ary) {
        void *data = s->m_pAryData;
        switch (dt & ~abi::dt_is_ary) {
        case abi::sdt_double:
            read_array<double>(v, 4, data);
            break;
        case abi::sdt_float:
            read_array<float>(v, 4, data);
            break;
        case abi::sdt_int:
            read_array<int>(v, 4, data);
            break;
        case abi::sdt_short:
            read_array<short>(v, 4, data);
            break;
        case abi::sdt_byte:
            read_array<unsigned char>(v, 4, data);
            break;
        default:
            fail();
            return;
        }
    } else
        switch (dt) {
        case abi::sdt_double:
            v[0] = s->m_double;
            break;
        case abi::sdt_float:
            v[0] = s->m_float;
            break;
        case abi::sdt_byte:
            v[0] = s->m_byte;
            break;
        case abi::sdt_short:
            v[0] = s->m_short;
            break;
        case abi::sdt_int64:
            v[0] = (double)s->m_int64;
            break;
        default:
            v[0] = s->m_int;
        }
    GLfloat f[4] = {(float)v[0], (float)v[1], (float)v[2], (float)v[3]};
    switch (op) {
    case 52:
        glLightfv(target, name, f);
        break;
    case 53:
        glLightModelfv(name, f);
        break;
    case 54:
        glMaterialfv(target, name, f);
        break;
    case 56:
        glFogfv(name, f);
        break;
    case 60:
        glTexParameterfv(target, name, f);
        break;
    case 64:
        glTexEnvfv(GL_TEXTURE_ENV, name, f);
        break;
    case 66:
        glTexGendv(target, name, v);
        break;
    }
}
int remove(std::optional<int> count, edk::any_arg arg) {
    auto p = arg.raw();
    if (!p || !wglGetCurrentContext())
        return 0;
    if (p->m_dtDataType == (abi::sdt_int | abi::dt_is_ary)) {
        edk::array_view<int> a(p->m_pAryData);
        auto n = std::min<size_t>(a.size(), std::max(0, count.value_or(INT_MAX)));
        if (!n)
            return 0;
        auto list = values(a, n);
        glDeleteTextures((int)n, (GLuint *)list.data());
        return ok() ? (int)n : 0;
    }
    if (p->m_dtDataType != abi::sdt_int || count.value_or(1) < 1)
        return 0;
    GLuint id = p->m_int;
    glDeleteTextures(1, &id);
    return ok();
}
bool outline(int h, int first, int n, int base, float deviation, float thickness, bool solid) {
    if (n < 1 || n > 65536 || first < 0 || first > 65536 - n || base < 0)
        return false;
    std::vector<GLYPHMETRICSFLOAT> metrics(n);
    return wglUseFontOutlinesW(dc(h), first, n, base, deviation, thickness,
                               solid ? WGL_FONT_POLYGONS : WGL_FONT_LINES, metrics.data()) != 0;
}
std::string error() {
    auto e = std::exchange(pending, 0u);
    if (!e && wglGetCurrentContext())
        e = glGetError();
    switch (e) {
    case GL_NO_ERROR:
        return {};
    case GL_INVALID_ENUM:
        return "无效整数";
    case GL_INVALID_VALUE:
        return "无效数值";
    case GL_INVALID_OPERATION:
        return "无效操作";
    case GL_STACK_OVERFLOW:
        return "堆栈溢出";
    case GL_STACK_UNDERFLOW:
        return "堆栈下溢";
    case GL_OUT_OF_MEMORY:
        return "内存不足";
    default:
        return "OpenGL " + std::to_string(e);
    }
}
int curve(double a, double b, edk::array_view<double> data) {
    GLint limit = 0;
    glGetIntegerv(GL_MAX_EVAL_ORDER, &limit);
    size_t n = data.size() / 3;
    if (a == b || !n || limit <= 0 || n > (size_t)limit)
        return 0;
    auto p = values(data, n * 3);
    glMap1d(GL_MAP1_VERTEX_3, a, b, 3, (int)n, p.data());
    return ok() ? (int)n : 0;
}
int surface(double a, double b, int u, double c, double d, edk::array_view<double> data) {
    GLint limit = 0;
    glGetIntegerv(GL_MAX_EVAL_ORDER, &limit);
    if (u == INT_MIN)
        return 0;
    u = std::abs(u);
    if (a == b || c == d || u <= 0 || u > limit)
        return 0;
    auto v = data.size() / 3 / u;
    if (!v || v > (size_t)limit)
        return 0;
    auto p = values(data, 3 * u * v);
    glMap2d(GL_MAP2_VERTEX_3, a, b, 3, u, c, d, 3 * u, (int)v, p.data());
    return ok() ? int(u * v) : 0;
}
bool project(bool screen, double x, double y, double z, edk::byref<double> a, edk::byref<double> b,
             edk::byref<double> c) {
    GLint vp[4]{};
    GLdouble model[16]{}, projection[16]{}, u, v, w;
    glGetIntegerv(GL_VIEWPORT, vp);
    if (!vp[2] || !vp[3])
        return false;
    glGetDoublev(GL_MODELVIEW_MATRIX, model);
    glGetDoublev(GL_PROJECTION_MATRIX, projection);
    double top = vp[1] + double(vp[3]);
    if (screen) {
        if (!gluProject(x, y, z, model, projection, vp, &u, &v, &w))
            return false;
        v = top - v;
    } else if (!gluUnProject(x, top - y, z, model, projection, vp, &u, &v, &w))
        return false;
    a.set(u);
    b.set(v);
    c.set(w);
    return true;
}
} // namespace easygl
