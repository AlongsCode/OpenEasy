#pragma once

#include <edk/abi.hpp>
#include <jni.h>
#include <array>
#include <atomic>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace edk::java {
namespace abi = ::edk::abi;

struct Owner {
    const char* name;
    std::atomic<jclass> type{nullptr};
};

struct Method {
    Owner& owner;
    const char* name;
    const char* signature;
    unsigned ordinal{}; // One-based EDK type within this library; zero denotes a static command.
    std::atomic<jmethodID> id{nullptr};
    Method* next{};
};

abi::notify_ret_t notify(abi::NotifyLib msg, abi::notify_param_t p1);
abi::notify_ret_t notify(Owner& owner, abi::NotifyLib msg, abi::notify_param_t p1);

struct Instance;
struct ObjectArg { jobject value; unsigned ordinal; };

constexpr bool object_type(abi::data_type_t type) {
    const auto id = type & ~abi::dt_is_ary;
    return id > 0 && id <= 0xffff;
}
const abi::async_vtable* task_api();
void construct(Method&, int count, abi::mdata_inf* args);
void copy(Method&, int count, abi::mdata_inf* args);
void destroy(Method&, int count, abi::mdata_inf* args);
void bind(Method&, int count, abi::mdata_inf* args);

// An EDK command may execute repeatedly on a native thread with no Java caller.
// Bound the lifetime of local references to this frame, including on failure.
struct Frame {
    Method& method;
    JNIEnv* env{};
    jclass type{};
    jmethodID id{};
    bool pushed{};
    const char* error{};
    std::vector<std::shared_ptr<Instance>> arguments;
    std::shared_ptr<Instance> self;

    Frame(Method& method, int count);
    ~Frame();
    Frame(const Frame&) = delete;
    Frame& operator=(const Frame&) = delete;
    void check_exception(std::string* detail, std::string* type = nullptr);
    void complete(const abi::async_vtable& api, std::int64_t task, const abi::mdata_inf& result);
    jobject receiver(const abi::mdata_inf& data);
    jobject object(const abi::mdata_inf& data, abi::data_type_t kind);
    void receive_object(abi::mdata_inf* out, jobject result, abi::data_type_t kind);
    jbyteArray bytes(const abi::mdata_inf& data, bool text);
    void receive(abi::mdata_inf* out, jbyteArray array, bool text);
};

template<abi::data_type_t Kind>
jvalue argument(Frame& frame, const abi::mdata_inf& data) {
    jvalue value{};
    // Never treat an integer as an address if the metadata and adapter disagree.
    if (frame.error) return value;
    if constexpr (object_type(Kind)) {
        value.l = frame.object(data, Kind);
        return value;
    } else if (data.m_dtDataType != Kind) {
        frame.error = "unexpected EDK argument type";
        return value;
    } else if constexpr (Kind == abi::sdt_bool) value.z = data.m_bool != 0;
    else if constexpr (Kind == abi::sdt_int) value.i = data.m_int;
    else if constexpr (Kind == abi::sdt_int64) value.j = data.m_int64;
    else if constexpr (Kind == abi::sdt_float) value.f = data.m_float;
    else if constexpr (Kind == abi::sdt_double) value.d = data.m_double;
    else {
        static_assert(Kind == abi::sdt_bin || Kind == abi::sdt_text);
        value.l = frame.bytes(data, Kind == abi::sdt_text);
    }
    return value;
}

template<abi::data_type_t Result, abi::data_type_t... Args>
void call(Frame& f, abi::mdata_inf* out, int count, abi::mdata_inf* args) {
    auto& method = f.method;
    abi::mdata_inf discard{};
    auto& ret = out ? *out : discard;
    ret = {};
    ret.m_dtDataType = Result;
    if (!f.id) return;
    if (count != sizeof...(Args) + (method.ordinal != 0) || (count && !args)) {
        f.error = "unexpected EDK argument count";
        return;
    }
    // Array initialization sequences the argument conversions from left to right.
    [[maybe_unused]] unsigned i = method.ordinal ? 1 : 0;
    std::array<jvalue, 1 + sizeof...(Args)> values{jvalue{}, argument<Args>(f, args[i++])...};
    if (method.ordinal && !f.error) values[0].l = f.receiver(args[0]);
    if (f.error) return;
    const auto* p = values.data() + (method.ordinal ? 0 : 1);
    if constexpr (Result == abi::sdt_null) f.env->CallStaticVoidMethodA(f.type, f.id, p);
    else if constexpr (Result == abi::sdt_bool) ret.m_bool = f.env->CallStaticBooleanMethodA(f.type, f.id, p);
    else if constexpr (Result == abi::sdt_int) ret.m_int = f.env->CallStaticIntMethodA(f.type, f.id, p);
    else if constexpr (Result == abi::sdt_int64) ret.m_int64 = f.env->CallStaticLongMethodA(f.type, f.id, p);
    else if constexpr (Result == abi::sdt_float) ret.m_float = f.env->CallStaticFloatMethodA(f.type, f.id, p);
    else if constexpr (Result == abi::sdt_double) ret.m_double = f.env->CallStaticDoubleMethodA(f.type, f.id, p);
    else if constexpr (object_type(Result)) {
        auto value = f.env->CallStaticObjectMethodA(f.type, f.id, p);
        f.receive_object(out, value, Result);
    } else {
        static_assert(Result == abi::sdt_bin || Result == abi::sdt_text);
        auto array = static_cast<jbyteArray>(f.env->CallStaticObjectMethodA(f.type, f.id, p));
        f.receive(out, array, Result == abi::sdt_text);
    }
    if (f.env->ExceptionCheck()) ret.m_uint64 = 0;
}

template<abi::data_type_t Result, abi::data_type_t... Args>
void invoke(Method& method, abi::mdata_inf* out, int count, abi::mdata_inf* args) {
    Frame frame(method, sizeof...(Args));
    call<Result, Args...>(frame, out, count, args);
}

// Return an already completed ERT task. Java stays on the requested thread,
// including @主线程. EasyCL can reuse its normal await and error propagation.
template<abi::data_type_t Result, abi::data_type_t... Args>
void invoke_fallible(Method& method, abi::mdata_inf* out, int count, abi::mdata_inf* args) {
    static_assert(!object_type(Result), "ERT tasks cannot own Java object handles");
    if (!out) return;
    *out = {};
    out->m_dtDataType = abi::sdt_int64;
    const auto* api = task_api();
    if (!api || !(out->m_int64 = api->create_task())) return;
    abi::mdata_inf value{};
    Frame frame(method, sizeof...(Args));
    call<Result, Args...>(frame, &value, count, args);
    frame.complete(*api, out->m_int64, value);
}

// The AlGUI owner thread may discard pending events during shutdown. A successful
// post transfers ownership and invokes release once, whether or not run executes.
extern "C" int easy_android_post(void (*run)(void*), void (*release)(void*), void* user);

struct Event {
    const Method& method;
    jlong token;
    int count{};
    abi::event_arg_value args[abi::kMaxEvent2ArgCount]{};
    std::unique_ptr<char[]> strings[abi::kMaxEvent2ArgCount];

    std::uint32_t handles[abi::kMaxEvent2ArgCount]{};
    Event(const Method& owner, jlong value) : method(owner), token(value) {}
    ~Event();
    bool append(JNIEnv*, ObjectArg);
    bool append(JNIEnv*, jint);
    bool append(JNIEnv*, jboolean);
    bool append(JNIEnv*, jdouble);
    bool append(JNIEnv*, jbyteArray);
    static bool live(const Method&, jlong);
    static void deliver(void*);
};

template<class... Values>
void emit(JNIEnv* env, const Method& method, jlong token, Values... values) {
    static_assert(sizeof...(Values) <= abi::kMaxEvent2ArgCount);
    if (!Event::live(method, token)) return;
    auto* event = new(std::nothrow) Event{method, token};
    if (!event) return;
    if (!(event->append(env, values) && ...) ||
        !easy_android_post(&Event::deliver, [](void* p) { delete static_cast<Event*>(p); }, event))
        delete event;
}
} // namespace edk::java
