#include "library.hpp"
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <span>
#include <cstring>
namespace easygl {
namespace {
// Little-endian 3DS chunks. A child can never consume bytes from its siblings.
struct Invalid {};
struct Reader {
    std::span<const char> s;
    template <class T> T get() {
        if (sizeof(T) > s.size())
            throw Invalid{};
        T x;
        memcpy(&x, s.data(), sizeof x);
        s = s.subspan(sizeof x);
        return x;
    }
    float number() {
        float f = get<float>();
        if (!std::isfinite(f))
            throw Invalid{};
        return f;
    }
    std::string name() {
        size_t i = 0;
        while (i < s.size() && i <= 1024 && s[i])
            ++i;
        if (i > 1024 || i == s.size())
            throw Invalid{};
        std::string r(s.data(), i);
        s = s.subspan(i + 1);
        return r;
    }
    template <class F> void chunks(F visit) {
        while (!s.empty()) {
            auto id = get<uint16_t>();
            auto len = get<uint32_t>();
            if (len < 6 || len - 6 > s.size())
                throw Invalid{};
            Reader child{s.first(len - 6)};
            s = s.subspan(len - 6);
            visit(id, child);
        }
    }
};
using Point = std::array<float, 3>;
struct Face {
    std::array<unsigned short, 3> v;
    size_t group = 0;
};
struct Mesh {
    std::vector<Point> xyz;
    std::vector<std::array<float, 2>> uv;
    std::vector<Face> faces;
    std::vector<std::string> groups{""};
    void read(Reader data) {
        data.chunks([&](int id, Reader x) {
            if (id == 0x4110) {
                xyz.resize(x.get<uint16_t>());
                for (auto &p : xyz)
                    for (auto &f : p)
                        f = x.number();
            } else if (id == 0x4140) {
                uv.resize(x.get<uint16_t>());
                for (auto &p : uv)
                    for (auto &f : p)
                        f = x.number();
            } else if (id == 0x4120) {
                faces.resize(x.get<uint16_t>());
                for (auto &f : faces) {
                    for (auto &i : f.v)
                        i = x.get<uint16_t>();
                    x.get<uint16_t>();
                }
                x.chunks([&](int id, Reader group) {
                    if (id != 0x4130)
                        return;
                    groups.push_back(group.name());
                    auto n = group.get<uint16_t>();
                    for (unsigned i = 0; i < n; i++) {
                        auto face = group.get<uint16_t>();
                        if (face >= faces.size())
                            throw Invalid{};
                        faces[face].group = groups.size() - 1;
                    }
                });
            }
        });
        for (auto &f : faces)
            for (auto i : f.v)
                if (i >= xyz.size())
                    throw Invalid{};
    }
    void draw(const std::unordered_map<std::string, GLuint> &textures) const {
        GLuint current = ~0u;
        for (auto &f : faces) {
            auto it = textures.find(groups[f.group]);
            GLuint tex = it == textures.end() ? 0 : it->second;
            if (current != tex) {
                if (current != ~0u)
                    glEnd();
                if (tex) {
                    glEnable(GL_TEXTURE_2D);
                    glBindTexture(GL_TEXTURE_2D, tex);
                } else
                    glDisable(GL_TEXTURE_2D);
                current = tex;
                glBegin(GL_TRIANGLES);
            }
            auto &a = xyz[f.v[0]], &b = xyz[f.v[1]], &c = xyz[f.v[2]];
            double n[3]{};
            for (int i = 0; i < 3; i++) {
                int j = (i + 1) % 3, k = (i + 2) % 3;
                n[i] = (double(b[j]) - a[j]) * (double(c[k]) - a[k]) -
                       (double(b[k]) - a[k]) * (double(c[j]) - a[j]);
            }
            double length = std::hypot(n[0], n[1], n[2]);
            if (length)
                glNormal3d(n[0] / length, n[1] / length, n[2] / length);
            for (auto i : f.v) {
                if (tex && i < uv.size())
                    glTexCoord2fv(uv[i].data());
                glVertex3fv(xyz[i].data());
            }
        }
        if (current != ~0u)
            glEnd();
    }
};
struct TextureSet {
    std::vector<int> ids;
    GLint previous{};
    TextureSet() { glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous); }
    ~TextureSet() {
        glBindTexture(GL_TEXTURE_2D, previous);
        if (!ids.empty())
            glDeleteTextures((int)ids.size(), reinterpret_cast<GLuint *>(ids.data()));
    }
};
} // namespace
bool model(std::string_view path, int list, void **output) {
    if (!output || list <= 0 || path.empty() || !wglGetCurrentContext())
        return false;
    GLint active = 0;
    glGetIntegerv(GL_LIST_INDEX, &active);
    if (active)
        return false;
    std::filesystem::path file(edk::os::to_wide(path));
    std::ifstream in(file, std::ios::ate | std::ios::binary);
    if (!in)
        return false;
    auto len = in.tellg();
    if (len < 6 || len > 64 * 1024 * 1024)
        return false;
    std::vector<char> bytes(static_cast<size_t>(len));
    in.seekg(0);
    if (!in.read(bytes.data(), len))
        return false;
    std::vector<Mesh> meshes;
    std::vector<std::pair<std::string, std::string>> materials;
    size_t faces = 0;
    try {
        Reader{bytes}.chunks([&](int id, Reader root) {
            if (id != 0x4d4d)
                throw Invalid{};
            root.chunks([&](int id, Reader editor) {
                if (id != 0x3d3d)
                    return;
                editor.chunks([&](int id, Reader item) {
                    if (id == 0x4000) {
                        item.name();
                        item.chunks([&](int id, Reader data) {
                            if (id != 0x4100)
                                return;
                            if (meshes.size() >= 65536)
                                throw Invalid{};
                            auto &m = meshes.emplace_back();
                            m.read(data);
                            faces += m.faces.size();
                            if (faces > 2000000)
                                throw Invalid{};
                        });
                    } else if (id == 0xafff) {
                        std::string name, texture;
                        item.chunks([&](int id, Reader mat) {
                            if (id == 0xa000)
                                name = mat.name();
                            if (id == 0xa200)
                                mat.chunks([&](int id, Reader map) {
                                    if (id == 0xa300)
                                        texture = map.name();
                                });
                        });
                        if (!name.empty() && !texture.empty()) {
                            if (materials.size() >= 4096)
                                throw Invalid{};
                            materials.emplace_back(name, texture);
                        }
                    }
                });
            });
        });
    } catch (const Invalid &) {
        return false;
    }
    if (!faces)
        return false;
    TextureSet generated;
    std::unordered_map<std::string, GLuint> textures;
    for (auto &[name, texture] : materials) {
        auto base = std::filesystem::path(edk::os::to_wide(texture)).filename();
        if (_wcsicmp(base.extension().c_str(), L".bmp") || base.native().find(L':') != std::wstring::npos)
            continue;
        auto full = (file.parent_path() / base).u8string();
        generated.ids.emplace_back(0);
        auto &id = generated.ids.back();
        glGenTextures(1, reinterpret_cast<GLuint *>(&id));
        if (!id)
            return false;
        glBindTexture(GL_TEXTURE_2D, id);
        int w{}, h{};
        if (!image(std::string_view((const char *)full.data(), full.size()), {}, w, h, false)) {
            glDeleteTextures(1, reinterpret_cast<GLuint *>(&id));
            generated.ids.pop_back();
            continue;
        }
        textures[name] = id;
    }
    auto ids = edk::make_int_ary(generated.ids);
    if (!ids)
        return false;
    // A prior GL error must not strand a successfully opened list.
    if (!ok()) {
        edk::host::free(ids);
        return false;
    }
    glNewList(list, GL_COMPILE);
    if (!ok()) {
        edk::host::free(ids);
        return false;
    }
    glPushAttrib(GL_ENABLE_BIT | GL_TEXTURE_BIT | GL_CURRENT_BIT);
    for (auto &m : meshes)
        m.draw(textures);
    glPopAttrib();
    glEndList();
    if (!ok()) {
        edk::host::free(ids);
        return false;
    }
    if (*output)
        edk::host::free(*output);
    *output = ids;
    generated.ids.clear();
    return true;
}
} // namespace easygl
