#include "library.hpp"
#include <filesystem>
#include <bit>
#include <fstream>
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_STDIO
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_MAX_DIMENSIONS 16384
#include <edk/detail/stb_image.h>
namespace easygl {
namespace {
struct Unpack {
    GLint row{}, skipX{}, skipY{}, alignment{4};
    explicit Unpack(bool tight) {
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &row);
        glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skipX);
        glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skipY);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        if (tight)
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    }
    ~Unpack() {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, row);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, skipX);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, skipY);
        glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
    }
};
bool fits(int width, int height, int channels, size_t available) {
    if (width < 1 || height < 1 || width > 32768 || height > 32768)
        return false;
    GLint alignment = 4;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    if (alignment < 1 || alignment > 8)
        return false;
    auto row = channels ? width * channels : (width + 7) / 8;
    uint64_t stride = (row + alignment - 1) / alignment * alignment;
    return stride * (height - 1) + row <= available;
}
} // namespace
void bitmap(int width, int height, float x, float y, float dx, float dy, edk::bytes_view pixels) {
    if (!wglGetCurrentContext())
        return;
    if (width == 0 || height == 0) {
        glBitmap(width, height, x, y, dx, dy, nullptr);
        return;
    }
    if (!fits(width, height, 0, pixels.size()))
        return;
    Unpack unpack(false);
    glBitmap(width, height, x, y, dx, dy, pixels.data());
}
bool upload(int op, int level, int internal, int width, int height, int format, edk::bytes_view pixels) {
    if (!wglGetCurrentContext() || level < 0 || internal < 1 || internal > 4 || format < GL_COLOR_INDEX ||
        format > GL_LUMINANCE_ALPHA || format == GL_STENCIL_INDEX || format == GL_DEPTH_COMPONENT)
        return false;
    if (!std::has_single_bit(unsigned(width)) || !std::has_single_bit(unsigned(height)))
        return false;
    int n = format == GL_RGBA ? 4 : format == GL_RGB ? 3 : format == GL_LUMINANCE_ALPHA ? 2 : 1;
    if (!fits(width, height, n, pixels.size()))
        return false;
    Unpack unpack(false);
    if (op == 61)
        glTexImage1D(GL_TEXTURE_1D, level, internal, width, 0, format, GL_UNSIGNED_BYTE, pixels.data());
    else
        glTexImage2D(GL_TEXTURE_2D, level, internal, width, height, 0, format, GL_UNSIGNED_BYTE,
                     pixels.data());
    return ok();
}
bool image(std::string_view path, std::optional<int> key, int &width, int &height, bool tga) {
    if (!wglGetCurrentContext() || path.empty())
        return false;
    std::ifstream file(std::filesystem::path(edk::os::to_wide(path)), std::ios::binary | std::ios::ate);
    if (!file)
        return false;
    auto n = file.tellg();
    if (n < 18 || n > 256 * 1024 * 1024)
        return false;
    std::vector<unsigned char> data(static_cast<size_t>(n));
    file.seekg(0);
    if (!file.read((char *)data.data(), n))
        return false;
    if (tga) {
        if ((data[2] != 2 && data[2] != 10) || (data[16] != 24 && data[16] != 32))
            return false;
    } else if (data[0] != 'B' || data[1] != 'M')
        return false;
    int w{}, h{}, c{};
    if (!stbi_info_from_memory(data.data(), int(n), &w, &h, &c) || w <= 0 || h <= 0 ||
        int64_t(w) * h > 64 * 1024 * 1024)
        return false;
    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
        stbi_load_from_memory(data.data(), int(n), &w, &h, &c, 4), stbi_image_free);
    if (!pixels)
        return false;
    auto raw = pixels.get();
    for (int j = 0; j < h / 2; ++j)
        std::swap_ranges(raw + 4 * w * j, raw + 4 * w * (j + 1), raw + 4 * w * (h - 1 - j));
    if (key)
        for (int i = 0; i < 4 * w * h; i += 4)
            raw[i + 3] = RGB(raw[i], raw[i + 1], raw[i + 2]) == DWORD(*key) ? 0 : 255;
    Unpack unpack(true);
    if (gluBuild2DMipmaps(GL_TEXTURE_2D, 4, w, h, GL_RGBA, GL_UNSIGNED_BYTE, raw) || !ok())
        return false;
    width = w;
    height = h;
    return true;
}
} // namespace easygl
