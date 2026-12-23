#pragma once

// 只读字节游标 + 小端随机读取。
//
// 归档、程序段、工程段、语句流都走这一套，避免每个解析器各写一份游标
// （原版最容易腐化的就是到处复制的 CArchive 读取代码）。
//
// 约定：所有读取越界都返回 false，由调用方转成带位置的诊断；不抛异常、不静默截断。

#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include "easyc/types.hpp"
#include "easyc/util/text.hpp"
#include <edk/bytes.hpp>

namespace easyc {

// ---- 随机读取（越界返回 0；只用于已经做过边界检查的固定布局）----
[[nodiscard]] u16 ReadU16At(edk::bytes::view view, std::size_t at);
[[nodiscard]] u32 ReadU32At(edk::bytes::view view, std::size_t at);
[[nodiscard]] u64 ReadU64At(edk::bytes::view view, std::size_t at);
[[nodiscard]] double ReadF64At(edk::bytes::view view, std::size_t at);

// ---- 顺序游标 ----
class ByteReader {
public:
    ByteReader() = default;
    explicit ByteReader(edk::bytes::view view) : view_(view) {}
    ByteReader(const u8* data, std::size_t size) : view_(data, size) {}

    [[nodiscard]] std::size_t Position() const { return position_; }
    [[nodiscard]] std::size_t Size() const { return view_.size(); }
    [[nodiscard]] std::size_t Remaining() const {
        return position_ <= view_.size() ? view_.size() - position_ : 0;
    }
    [[nodiscard]] bool AtEnd() const { return position_ == view_.size(); }
    [[nodiscard]] edk::bytes::view View() const { return view_; }
    [[nodiscard]] edk::bytes::view Rest() const { return view_.mid(position_); }

    bool Seek(std::size_t position);
    bool Skip(std::size_t count);

    bool U8(u8& value);
    bool U16(u16& value);
    bool U32(u32& value);
    bool U64(u64& value);
    bool F64(double& value);
    bool Bytes(u8* out, std::size_t count);
    bool Bytes(edk::bytes& out, std::size_t count);

    // CArchive::ReadCount：先 WORD，0xFFFF 时再读 DWORD。
    bool Count(u32& value);

    // 零结尾字符串（读侧扫到 0 为止，并把 0 一起消费）。
    bool RawZeroTerminated(std::string& raw);
    bool ZeroTerminatedText(std::string& out, text::Charset charset);

    // CArchive 字符串：u32 字节长度 + ANSI 字节。
    bool RawText(std::string& raw);
    bool Text(std::string& out, text::Charset charset);

    // blob：u32 字节长度 + 按值拷出的 bytes（模型自持有，不再存视图）。
    bool Blob(edk::bytes& out);

private:
    edk::bytes::view view_{};
    std::size_t position_ = 0;
};

}  // namespace easyc
