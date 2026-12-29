#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::fne_bridge {

constexpr uint32_t kRpcMagic       = 0x45434642u; // 'ECFB'
constexpr uint32_t kShmMagic       = 0x4543534Du; // 'ECSM'
constexpr uint32_t kShmMaxBytes    = 16u * 1024u * 1024u; // 16 MB (up to 2048x2048 BGRA32)
constexpr uint32_t kShmPixelOffset = 64u;
// WM_APP 私有消息。只传宿主 PID 和窗体 ID，帧仍由串行 RenderForm 请求读取。
constexpr uint32_t kDesignerFrameDirty = 0x8000u + 0x4E1u;

enum class RpcOp : uint32_t {
    Ping            = 1,
    LoadCore        = 2,
    ProbeLibrary    = 3,
    CreateDemoForm  = 4,
    LoadForm        = 5,
    SyncForm        = 6,
    DestroyForm     = 7,
    AddUnit         = 8,
    MoveUnit        = 9,
    ExportSnapshot  = 10,
    ReadProperties  = 11,
    SetProperty     = 12,
    InvokeCustomize = 13,
    RenderForm      = 14,
    SimulateCrash   = 15,
    Shutdown        = 16,
    ExportSdkMeta   = 17,
    LoadLibrarySlot = 18,
    UnloadLibrarySlot = 19,
    RemoveUnit      = 20,
    AddUnitWithData = 21,
    SetPropertyBlob = 22,
    SetFormMenus        = 23,
    ProbeMetaJson       = 24,
    ReadPropertiesBatch = 25,
    ExportDslSnapshot   = 26,
    ClickTabHeader      = 27,
    ConvertUnitProperties = 28,
    MoveUnitsBatch      = 29,
    RemoveUnitsBatch    = 30,
    SetUnitsZOrder      = 31,
};

#pragma pack(push, 1)
struct RpcRequestHeader {
    uint32_t magic;
    uint32_t op;
    uint32_t seq;
    uint32_t payload_bytes;
};

struct RpcReplyHeader {
    uint32_t magic;
    uint32_t op;
    uint32_t seq;
    int32_t  status; // 0 = OK, non-zero = error (payload holds UTF-8 error message)
    uint32_t server_us;
    uint32_t payload_bytes;
};

struct ShmFrameHeader {
    uint32_t magic;
    uint32_t generation;
    uint32_t form_id;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t render_us;
    uint32_t reserved[9];
};
static_assert(sizeof(ShmFrameHeader) == 64, "ShmFrameHeader must be 64 bytes");
#pragma pack(pop)

// Minimal, zero-dependency, arch-neutral binary wire codec (x64 <-> x86 and x64 <-> x64 safe)
class WireWriter {
public:
    void clear() { buf_.clear(); }
    const uint8_t* data() const noexcept { return buf_.data(); }
    uint32_t size() const noexcept { return static_cast<uint32_t>(buf_.size()); }
    std::vector<uint8_t>& bytes() noexcept { return buf_; }

    void u8(uint8_t v) { buf_.push_back(v); }
    void b(bool v) { u8(v ? 1u : 0u); }
    void u16(uint16_t v) { append(&v, sizeof(v)); }
    void u32(uint32_t v) { append(&v, sizeof(v)); }
    void u64(uint64_t v) { append(&v, sizeof(v)); }
    void i32(int32_t v) { append(&v, sizeof(v)); }
    void str(std::string_view s) {
        u32(static_cast<uint32_t>(s.size()));
        if (!s.empty()) append(s.data(), s.size());
    }
    void blob(const uint8_t* p, size_t n) {
        u32(static_cast<uint32_t>(n));
        if (n > 0 && p) append(p, n);
    }

private:
    void append(const void* p, size_t n) {
        const size_t off = buf_.size();
        buf_.resize(off + n);
        std::memcpy(buf_.data() + off, p, n);
    }
    std::vector<uint8_t> buf_;
};

class WireReader {
public:
    WireReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}
    bool ok() const noexcept { return ok_; }
    size_t remaining() const noexcept { return pos_ <= size_ ? (size_ - pos_) : 0; }

    uint8_t u8() { uint8_t v = 0; read(&v, sizeof(v)); return v; }
    bool b() { return u8() != 0; }
    uint16_t u16() { uint16_t v = 0; read(&v, sizeof(v)); return v; }
    uint32_t u32() { uint32_t v = 0; read(&v, sizeof(v)); return v; }
    uint64_t u64() { uint64_t v = 0; read(&v, sizeof(v)); return v; }
    int32_t i32() { int32_t v = 0; read(&v, sizeof(v)); return v; }
    std::string str() {
        const uint32_t n = u32();
        if (!ok_ || n > remaining()) { ok_ = false; return {}; }
        std::string s(reinterpret_cast<const char*>(data_ + pos_), n);
        pos_ += n;
        return s;
    }
    std::vector<uint8_t> blob() {
        const uint32_t n = u32();
        if (!ok_ || n > remaining()) { ok_ = false; return {}; }
        std::vector<uint8_t> out(data_ + pos_, data_ + pos_ + n);
        pos_ += n;
        return out;
    }

private:
    void read(void* dst, size_t n) {
        if (!ok_ || n > remaining()) { ok_ = false; return; }
        std::memcpy(dst, data_ + pos_, n);
        pos_ += n;
    }
    const uint8_t* data_ = nullptr;
    size_t         size_ = 0;
    size_t         pos_ = 0;
    bool           ok_ = true;
};

} // namespace easycore_ide::fne_bridge
