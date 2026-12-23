#pragma once
#include "library.hpp"
#include <shlwapi.h>
#pragma comment(lib, "shlwapi")
namespace THIRDRT_UNIT_NAMESPACE {
struct Icons {
    HIMAGELIST handle{};
    Icons() = default;
    Icons(const Icons &) = delete;
    ~Icons() {
        if (handle)
            ImageList_Destroy(handle);
    }
    void load(edk::bytes_view data) {
        HIMAGELIST next{};
        if (data.size() >= 8 && !memcmp(data.data(), "MITL", 4))
            data = data.subspan(8);
        if (data.size() >= 2 && data[0] == 'I' && data[1] == 'L') {
            if (auto *stream = SHCreateMemStream(data.data(), UINT(data.size()))) {
                next = ImageList_Read(stream);
                stream->Release();
            }
        }
        if (handle)
            ImageList_Destroy(handle);
        handle = next;
    }
    SIZE size() const {
        SIZE s{};
        int x{}, y{};
        if (handle && ImageList_GetIconSize(handle, &x, &y))
            s = {x, y};
        return s;
    }
    void draw(HDC dc, int i, int x, int y) {
        if (handle && i >= 0)
            ImageList_Draw(handle, i, dc, x, y, ILD_TRANSPARENT);
    }
};
} // namespace THIRDRT_UNIT_NAMESPACE
