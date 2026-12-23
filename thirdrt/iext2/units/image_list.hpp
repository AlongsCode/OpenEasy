#pragma once
#include "image.hpp"
namespace iext2 {
class Images {
    HIMAGELIST list_{};
    int transparent_{-16777216};

  public:
    explicit Images(edk::bytes_view);
    Images(int width, int height);
    ~Images() {
        if (list_)
            ImageList_Destroy(list_);
    }
    Images(const Images &) = delete;
    HIMAGELIST get() const {
        return list_;
    }
    int count() const {
        return list_ ? ImageList_GetImageCount(list_) : 0;
    }
    edk::bytes save() const;
    edk::bytes bitmap(int index, int background) const;
    int add(edk::bytes_view, int key);
};
} // namespace iext2
