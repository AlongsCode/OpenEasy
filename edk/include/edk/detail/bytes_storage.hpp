#pragma once

// 三档存储引擎（SSO 小缓冲 / 独占堆中缓冲 / 原子引用计数写时复制大缓冲），供 edk::bytes 内部复用。

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "../utils.hpp"

namespace edk::detail {

class BytesStorage {
public:
    using byte_type = uint8_t;
    static constexpr bool kIsLittleEndian = (std::endian::native == std::endian::little);

    BytesStorage() noexcept { reset_to_empty(); }

    BytesStorage(const BytesStorage& source) {
        reset_to_empty();
        switch (source.storage_category()) {
        case StorageCategory::isSmall: copy_small_storage(source); break;
        case StorageCategory::isMedium: copy_medium_storage(source); break;
        case StorageCategory::isLarge: copy_large_storage(source); break;
        }
    }

    BytesStorage(BytesStorage&& source) noexcept {
        medium_large = source.medium_large;
        source.reset_to_empty();
    }

    BytesStorage(const byte_type* byte_data, size_t data_size) {
        reset_to_empty();
        if (data_size == 0) return;
        if (data_size <= kMaxSmallSize) {
            initialize_small_storage(byte_data, data_size);
        }
        else if (data_size <= kMaxMediumSize) {
            initialize_medium_storage(byte_data, data_size);
        }
        else {
            initialize_large_storage(byte_data, data_size);
        }
    }

    ~BytesStorage() noexcept {
        if (storage_category() != StorageCategory::isSmall) {
            destroy_medium_large_storage();
        }
    }

    BytesStorage& operator=(BytesStorage&& source) noexcept {
        if (this != &source) {
            if (storage_category() != StorageCategory::isSmall) destroy_medium_large_storage();
            medium_large = source.medium_large;
            source.reset_to_empty();
        }
        return *this;
    }

    void swap(BytesStorage& other) noexcept { std::swap(medium_large, other.medium_large); }

    [[nodiscard]] size_t size() const noexcept {
        size_t ret = medium_large.current_size;
        if constexpr (kIsLittleEndian) {
            auto maybeSmallSize = size_t(kMaxSmallSize) -
                size_t(static_cast<uint8_t>(small_data[kMaxSmallSize]));
            // GCC 和 Clang 会生成 CMOV 指令而非分支指令。参考 fbstring 实现
            ret =
                (static_cast<ptrdiff_t>(maybeSmallSize) >= 0) ? maybeSmallSize : ret;
        }
        else {
            ret = (storage_category() == StorageCategory::isSmall) ? small_storage_size() : ret;
        }
        return ret;
    }

    [[nodiscard]] size_t capacity() const {
        switch (storage_category()) {
        case StorageCategory::isSmall:
            return kMaxSmallSize;
        case StorageCategory::isLarge:
            // 共享的大数据没有可用容量
            if (RefCountedBlock::get_reference_count(medium_large.data_ptr) > 1) {
                return medium_large.current_size;
            }
            break;
        default:
            break;
        }
        return medium_large.actual_capacity();
    }

    void reserve(size_t min_capacity) {
        switch (storage_category()) {
        case StorageCategory::isSmall: reserve_small_storage(min_capacity); break;
        case StorageCategory::isMedium: reserve_medium_storage(min_capacity); break;
        case StorageCategory::isLarge: reserve_large_storage(min_capacity); break;
        }
    }

    [[nodiscard]] byte_type* mutable_data() {
        switch (storage_category()) {
        case StorageCategory::isSmall: return small_data;
        case StorageCategory::isMedium: return medium_large.data_ptr;
        case StorageCategory::isLarge: return get_mutable_large_data();
        default: throw std::bad_alloc();
        }
    }

    [[nodiscard]] const byte_type* data() const noexcept {
        return (storage_category() == StorageCategory::isSmall) ? small_data : medium_large.data_ptr;
    }

    [[nodiscard]] bool is_shared() const noexcept {
        if (storage_category() != StorageCategory::isLarge) return false;
        return RefCountedBlock::get_reference_count(medium_large.data_ptr) > 1;
    }

    void secure_erase() noexcept {
        size_t current_size = size();
        if (current_size == 0) return;
        if (storage_category() == StorageCategory::isSmall) {
            std::memset(small_data, 0, kMaxSmallSize);
        }
        else {
            if (is_med() || (is_lrg() && RefCountedBlock::get_reference_count(medium_large.data_ptr) == 1)) {
                auto cap = medium_large.actual_capacity();
                volatile unsigned char* p = static_cast<volatile unsigned char*>(medium_large.data_ptr);
                while (cap--) *p++ = 0;
            }
        }
        shrink_by(current_size);
    }

    byte_type* expand_without_initialization(size_t growth_amount, bool use_exponential_growth = false) {
        size_t old_size, new_size;
        if (storage_category() == StorageCategory::isSmall) {
            old_size = small_storage_size();
            new_size = old_size + growth_amount;
            if (new_size <= kMaxSmallSize) {
                set_small_storage_size(new_size);
                return small_data + old_size;
            }
            reserve_small_storage(use_exponential_growth ? (std::max)(new_size, 2 * kMaxSmallSize) : new_size);
        }
        else {
            old_size = medium_large.current_size;
            new_size = old_size + growth_amount;
            if (new_size > capacity()) {
                reserve(use_exponential_growth ? (std::max)(new_size, 1 + capacity() * 3 / 2) : new_size);
            }
        }
        medium_large.current_size = new_size;
        return medium_large.data_ptr + old_size;
    }

    void shrink_by(size_t shrink_amount) {
        if (shrink_amount == 0) return;
        if (is_small()) {
            set_small_storage_size(small_storage_size() - shrink_amount);
        }
        else if (is_med() || RefCountedBlock::get_reference_count(medium_large.data_ptr) == 1) {
            medium_large.current_size -= shrink_amount;
        }
        else {
            BytesStorage(medium_large.data_ptr, medium_large.current_size - shrink_amount).swap(*this);
        }
    }

private:
    enum class StorageCategory : uint8_t {
        isSmall = 0,                                   // 小数据（SSO优化）
        isMedium = kIsLittleEndian ? 0x80 : 0x2,       // 中等数据（独占堆分配）
        isLarge = kIsLittleEndian ? 0x40 : 0x1,        // 大数据（引用计数共享）
    };

    struct RefCountedBlock {
        std::atomic<size_t> reference_count;  // 原子引用计数
        byte_type data_start[1];              // 数据起始位置（柔性数组）

        static constexpr size_t data_offset() {
            return offsetof(RefCountedBlock, data_start);
        }

        static RefCountedBlock* from_data_pointer(byte_type* data_pointer) {
            return reinterpret_cast<RefCountedBlock*>(
                reinterpret_cast<byte_type*>(data_pointer) - data_offset());
        }

        static size_t get_reference_count(byte_type* data_pointer) {
            return from_data_pointer(data_pointer)->reference_count.load(std::memory_order_acquire);
        }

        static void increment_reference_count(byte_type* data_pointer) {
            from_data_pointer(data_pointer)->reference_count.fetch_add(1, std::memory_order_acq_rel);
        }

        static void decrement_reference_count(byte_type* data_pointer) {
            auto block_ptr = from_data_pointer(data_pointer);
            size_t old_count = block_ptr->reference_count.fetch_sub(1, std::memory_order_acq_rel);
            if (old_count == 1) {
                std::free(block_ptr);
            }
        }

        static RefCountedBlock* create_block(size_t* requested_size) {
            size_t capacity_bytes;
            if (!edk::safe::calculate::checked_add(&capacity_bytes, *requested_size, size_t(1))) {
                throw std::length_error("capacity overflow");
            }
            if (!edk::safe::calculate::checked_muladd(&capacity_bytes, capacity_bytes,
                sizeof(byte_type), data_offset())) {
                throw std::length_error("capacity overflow");
            }
            auto* raw = edk::safe::memory::edk_malloc(capacity_bytes);
            auto* block_ptr = reinterpret_cast<RefCountedBlock*>(raw);
            ::new (&block_ptr->reference_count) std::atomic<size_t>(1);
            *requested_size = (capacity_bytes - data_offset()) / sizeof(byte_type) - 1;
            return block_ptr;
        }

        static RefCountedBlock* create_block_with_data(const byte_type* source_data, size_t* requested_size) {
            const size_t original_size = *requested_size;
            auto block_ptr = create_block(requested_size);
            if (original_size > 0) {
                std::memcpy(block_ptr->data_start, source_data, original_size);
            }
            return block_ptr;
        }

        static RefCountedBlock* reallocate_block(byte_type* old_data_pointer, size_t current_size,
            size_t /*current_capacity*/, size_t* new_capacity) {
            auto* old_block_ptr = from_data_pointer(old_data_pointer);
            auto* new_block_ptr = create_block(new_capacity);
            if (current_size > 0) {
                std::memcpy(new_block_ptr->data_start, old_data_pointer, current_size);
            }
            std::free(old_block_ptr);
            return new_block_ptr;
        }
    };

    struct alignas(void*) MediumLargeStorage {
        byte_type* data_ptr;          // 指向堆分配数据的指针
        size_t current_size;           // 当前有效数据大小
        size_t capacity_with_flags;     // 容量（包含类别标记位）

        [[nodiscard]] size_t actual_capacity() const {
            return kIsLittleEndian ?
                capacity_with_flags & kCapacityExtractMask :
                capacity_with_flags >> 2;
        }

        void set_capacity_with_category(size_t capacity, StorageCategory category) {
            capacity_with_flags = kIsLittleEndian ?
                capacity | (static_cast<size_t>(category) << kCategoryShift) :
                (capacity << 2) | static_cast<size_t>(category);
        }
    };

    static constexpr size_t kLastByteIndex = sizeof(MediumLargeStorage) - 1;
    static constexpr size_t kMaxSmallSize = kLastByteIndex / sizeof(byte_type);
    static constexpr size_t kMaxMediumSize = 0xFF / sizeof(byte_type) - sizeof(byte_type);
    static constexpr byte_type kCategoryExtractMask = kIsLittleEndian ? 0xC0 : 0x3;
    static constexpr size_t kCategoryShift = (sizeof(size_t) - 1) * 8;
    static constexpr size_t kCapacityExtractMask = kIsLittleEndian ?
        ~(static_cast<size_t>(kCategoryExtractMask) << kCategoryShift) : 0x0;

    union alignas(void*) {
        byte_type raw_bytes[sizeof(MediumLargeStorage)];
        byte_type small_data[sizeof(MediumLargeStorage)];
        MediumLargeStorage medium_large;
    };

    static_assert(sizeof(byte_type) == sizeof(uint8_t), "MediumLargeStorage memory layout corruption");
    static_assert(sizeof(MediumLargeStorage) % sizeof(byte_type) == 0, "MediumLargeStorage memory layout corruption");
    static_assert(offsetof(MediumLargeStorage, data_ptr) == 0, "MediumLargeStorage memory layout corruption");
    static_assert(offsetof(MediumLargeStorage, current_size) == sizeof(medium_large.data_ptr), "MediumLargeStorage memory layout corruption");
    static_assert(offsetof(MediumLargeStorage, capacity_with_flags) == 2 * sizeof(medium_large.data_ptr), "MediumLargeStorage memory layout corruption");
    static_assert(alignof(MediumLargeStorage) >= alignof(byte_type), "Alignment requirement not met");
    static_assert(std::is_trivially_destructible_v<MediumLargeStorage>, "MediumLargeStorage must be trivially destructible");

    [[nodiscard]] bool is_small() const { return storage_category() == StorageCategory::isSmall; }
    [[nodiscard]] bool is_med() const {
        auto cat = storage_category();
        return (static_cast<uint8_t>(cat) & static_cast<uint8_t>(StorageCategory::isMedium)) != 0;
    }
    [[nodiscard]] bool is_lrg() const {
        auto cat = storage_category();
        return (static_cast<uint8_t>(cat) & static_cast<uint8_t>(StorageCategory::isLarge)) != 0;
    }

    [[nodiscard]] StorageCategory storage_category() const noexcept {
        return static_cast<StorageCategory>(raw_bytes[kLastByteIndex] & kCategoryExtractMask);
    }

    [[nodiscard]] size_t small_storage_size() const noexcept {
        constexpr auto shift = kIsLittleEndian ? 0 : 2;
        auto small_shifted = static_cast<size_t>(small_data[kMaxSmallSize]) >> shift;
        return kMaxSmallSize - small_shifted;
    }

    void set_small_storage_size(size_t new_size) noexcept {
        constexpr auto shift = kIsLittleEndian ? 0 : 2;
        small_data[kMaxSmallSize] = static_cast<byte_type>((kMaxSmallSize - new_size) << shift);
    }

    void reset_to_empty() noexcept { set_small_storage_size(0); }

    void destroy_medium_large_storage() noexcept {
        if (is_med()) std::free(medium_large.data_ptr);
        else if (is_lrg()) RefCountedBlock::decrement_reference_count(medium_large.data_ptr);
    }

    void initialize_small_storage(const byte_type* source_data, size_t data_size) {
        if (data_size > 0) std::memcpy(small_data, source_data, data_size);
        set_small_storage_size(data_size);
    }

    void initialize_medium_storage(const byte_type* source_data, size_t data_size) {
        medium_large.data_ptr = static_cast<byte_type*>(edk::safe::memory::edk_malloc(data_size));
        if (data_size > 0) std::memcpy(medium_large.data_ptr, source_data, data_size);
        medium_large.current_size = data_size;
        medium_large.set_capacity_with_category(data_size, StorageCategory::isMedium);
    }

    void initialize_large_storage(const byte_type* source_data, size_t data_size) {
        size_t effective_capacity = data_size;
        auto new_block = RefCountedBlock::create_block_with_data(source_data, &effective_capacity);
        medium_large.data_ptr = new_block->data_start;
        medium_large.current_size = data_size;
        medium_large.set_capacity_with_category(effective_capacity, StorageCategory::isLarge);
    }

    void copy_small_storage(const BytesStorage& source) { medium_large = source.medium_large; }

    void copy_medium_storage(const BytesStorage& source) {
        medium_large.data_ptr = static_cast<byte_type*>(edk::safe::memory::edk_malloc(source.medium_large.current_size));
        std::memcpy(medium_large.data_ptr, source.medium_large.data_ptr, source.medium_large.current_size);
        medium_large.current_size = source.medium_large.current_size;
        medium_large.set_capacity_with_category(source.medium_large.current_size, StorageCategory::isMedium);
    }

    void copy_large_storage(const BytesStorage& source) {
        medium_large = source.medium_large;
        RefCountedBlock::increment_reference_count(medium_large.data_ptr);
    }

    void reserve_small_storage(size_t min_capacity) {
        if (min_capacity <= kMaxSmallSize) return;
        size_t current_size = small_storage_size();
        if (min_capacity <= kMaxMediumSize) {
            auto new_data_ptr = static_cast<byte_type*>(edk::safe::memory::edk_malloc(min_capacity));
            std::memcpy(new_data_ptr, small_data, current_size);
            medium_large.data_ptr = new_data_ptr;
            medium_large.current_size = current_size;
            medium_large.set_capacity_with_category(min_capacity, StorageCategory::isMedium);
        }
        else {
            size_t capacity = min_capacity;
            auto new_block = RefCountedBlock::create_block(&capacity);
            std::memcpy(new_block->data_start, small_data, current_size);
            medium_large.data_ptr = new_block->data_start;
            medium_large.current_size = current_size;
            medium_large.set_capacity_with_category(capacity, StorageCategory::isLarge);
        }
    }

    void reserve_medium_storage(size_t min_capacity) {
        if (min_capacity <= medium_large.actual_capacity()) return;
        if (min_capacity <= kMaxMediumSize) {
            medium_large.data_ptr = static_cast<byte_type*>(
                edk::safe::memory::smart_realloc(medium_large.data_ptr, medium_large.current_size,
                    medium_large.actual_capacity(), min_capacity));
            medium_large.set_capacity_with_category(min_capacity, StorageCategory::isMedium);
        }
        else {
            BytesStorage temporary;
            temporary.reserve(min_capacity);
            temporary.medium_large.current_size = medium_large.current_size;
            std::memcpy(temporary.medium_large.data_ptr, medium_large.data_ptr, medium_large.current_size);
            temporary.swap(*this);
        }
    }

    void reserve_large_storage(size_t min_capacity) {
        if (RefCountedBlock::get_reference_count(medium_large.data_ptr) > 1) {
            unshare(min_capacity);
        }
        else if (min_capacity > medium_large.actual_capacity()) {
            size_t new_capacity = min_capacity;
            auto new_block = RefCountedBlock::reallocate_block(medium_large.data_ptr, medium_large.current_size,
                medium_large.actual_capacity(), &new_capacity);
            medium_large.data_ptr = new_block->data_start;
            medium_large.set_capacity_with_category(new_capacity, StorageCategory::isLarge);
        }
    }

    void unshare(size_t min_capacity = 0) {
        size_t effective_capacity = (std::max)(min_capacity, medium_large.actual_capacity());
        auto new_block = RefCountedBlock::create_block(&effective_capacity);
        std::memcpy(new_block->data_start, medium_large.data_ptr, medium_large.current_size);
        RefCountedBlock::decrement_reference_count(medium_large.data_ptr);
        medium_large.data_ptr = new_block->data_start;
        medium_large.set_capacity_with_category(effective_capacity, StorageCategory::isLarge);
    }

    byte_type* get_mutable_large_data() {
        if (RefCountedBlock::get_reference_count(medium_large.data_ptr) > 1) unshare();
        return medium_large.data_ptr;
    }
};

} // namespace edk::detail
