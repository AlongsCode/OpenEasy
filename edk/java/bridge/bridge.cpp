#include "bridge.hpp"
#include <android/log.h>
#include <cerrno>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace edk::java {
namespace {
JavaVM* vm;
jclass host;
jmethodID lookup;
jmethodID report;
jmethodID describe;
jmethodID identity;
jmethodID close_object;
std::atomic<abi::pfn_notify_sys_t> notify_sys{nullptr};
std::mutex cache_lock;
Method* cached;

void release_objects(Owner* owner);

JNIEnv* environment() {
    if (!vm) return nullptr;
    JNIEnv* env = nullptr;
    const auto state = vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (state == JNI_OK) return env;
    if (state != JNI_EDETACHED || vm->AttachCurrentThread(&env, nullptr) != JNI_OK)
        return nullptr;
    // Only detach threads attached here. Android owns the other threads.
    struct Attachment {
        JavaVM* machine;
        ~Attachment() { machine->DetachCurrentThread(); }
    };
    static thread_local Attachment attachment{vm};
    return env;
}

jmethodID resolve(JNIEnv* env, Method& method) {
    std::lock_guard<std::mutex> lock(cache_lock);
    if (auto id = method.id.load()) return id;
    auto& owner = method.owner;
    auto type = owner.type.load();
    if (!type) {
        auto name = env->NewStringUTF(owner.name); // generated ASCII name
        if (!name) return nullptr;
        auto local = env->CallStaticObjectMethod(host, lookup, name);
        if (env->ExceptionCheck() || !local) return nullptr;
        type = static_cast<jclass>(env->NewGlobalRef(local));
        if (!type) return nullptr;
    }
    // Only resolve the generated adapter, which has no static initialization.
    // Third-party code is called later, without the cache lock.
    auto id = env->GetStaticMethodID(type, method.name, method.signature);
    if (!id) {
        if (!owner.type.load()) env->DeleteGlobalRef(type);
        return nullptr;
    }
    owner.type.store(type);
    method.next = cached;
    cached = &method;
    method.id.store(id);
    return id;
}
} // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* machine, void*) {
    JNIEnv* env = nullptr;
    if (machine->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK)
        return JNI_ERR;
    auto local = env->FindClass("org/alongscode/openeasy/EasyAndroid");
    if (!local) return JNI_ERR;
    lookup = env->GetStaticMethodID(local, "lookup", "(Ljava/lang/String;)Ljava/lang/Class;");
    if (!lookup) return JNI_ERR;
    report = env->GetStaticMethodID(local, "report",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/Throwable;)V");
    if (!report) return JNI_ERR;
    describe = env->GetStaticMethodID(local, "describe", "(Ljava/lang/Throwable;Z)[B");
    if (!describe) return JNI_ERR;
    identity = env->GetStaticMethodID(local, "identity", "(Ljava/lang/Object;)I");
    if (!identity) return JNI_ERR;
    close_object = env->GetStaticMethodID(local, "closeObject", "(Ljava/lang/Object;)V");
    if (!close_object) return JNI_ERR;
    host = static_cast<jclass>(env->NewGlobalRef(local));
    if (!host) return JNI_ERR;
    vm = machine;
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL JNI_OnUnload(JavaVM* machine, void*) {
    JNIEnv* env = nullptr;
    if (machine->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) return;
    release_objects(nullptr);
    std::lock_guard<std::mutex> lock(cache_lock);
    while (cached) {
        cached->id.store(nullptr);
        if (auto type = cached->owner.type.exchange(nullptr)) env->DeleteGlobalRef(type);
        cached = cached->next;
    }
    env->DeleteGlobalRef(host);
    vm = nullptr;
}

abi::notify_ret_t notify(abi::NotifyLib msg, abi::notify_param_t p1) {
    if (msg != abi::NotifyLib::SysNotifyFunction) return abi::nr_err;
    notify_sys.store(reinterpret_cast<abi::pfn_notify_sys_t>(p1));
    return abi::nr_ok;
}

abi::notify_ret_t notify(Owner& owner, abi::NotifyLib msg, abi::notify_param_t p1) {
    if (msg != abi::NotifyLib::FreeLibData) return notify(msg, p1);
    release_objects(&owner);
    return abi::nr_ok;
}

Frame::Frame(Method& m, int count) : method(m), env(environment()) {
    if (!env || env->PushLocalFrame(count + 8) < 0) {
        error = "unable to enter JNI";
        return;
    }
    pushed = true;
    id = method.id.load();
    if (!id) id = resolve(env, method);
    if (!id) error = "unable to resolve adapter";
    type = method.owner.type.load();
}

const abi::async_vtable* task_api() {
    const auto fn = notify_sys.load();
    const auto value = fn ? fn(abi::NotifySys::NasGetAsyncVTable, 0, 0) : 0;
    if (value && value != abi::nr_err) {
        const auto* api = reinterpret_cast<const abi::async_vtable*>(value);
        if (api->abi_version >= abi::kAsyncAbiVersion && api->struct_size >= sizeof(*api)) return api;
    }
    __android_log_print(ANDROID_LOG_ERROR, "OpenEasy.JNI", "ERT task service unavailable");
    return nullptr;
}

static void* allocate(std::size_t size) {
    const auto fn = notify_sys.load();
    const auto value = fn ? fn(abi::NotifySys::NrsMalloc, size, 0) : 0;
    return value && value != abi::nr_err ? reinterpret_cast<void*>(value) : nullptr;
}

static void deallocate(void* p) {
    if (const auto fn = notify_sys.load(); fn && p)
        fn(abi::NotifySys::NrsMfree, reinterpret_cast<abi::notify_param_t>(p), 0);
}

void Frame::check_exception(std::string* detail, std::string* type) {
    if (env && env->ExceptionCheck()) {
        auto exception = env->ExceptionOccurred();
        env->ExceptionClear();
        if (pushed) {
            if (detail && type && exception) {
                auto read = [&](std::string& value, jboolean class_name) {
                    auto bytes = static_cast<jbyteArray>(env->CallStaticObjectMethod(host, describe, exception, class_name));
                    if (!env->ExceptionCheck() && bytes) {
                        const auto size = env->GetArrayLength(bytes);
                        value.resize(size);
                        if (size) env->GetByteArrayRegion(bytes, 0, size, reinterpret_cast<jbyte*>(value.data()));
                    }
                    if (env->ExceptionCheck()) {
                        env->ExceptionClear();
                        value.clear();
                    }
                };
                read(*type, JNI_TRUE);
                read(*detail, JNI_FALSE);
            }
            auto owner = env->NewStringUTF(method.owner.name);
            auto name = owner ? env->NewStringUTF(method.name) : nullptr;
            if (name) env->CallStaticVoidMethod(host, report, owner, name, exception);
            if (env->ExceptionCheck()) env->ExceptionClear();
        }
        if (exception) env->DeleteLocalRef(exception);
        error = "Java exception";
    }
}

void Frame::complete(const abi::async_vtable& api, std::int64_t task, const abi::mdata_inf& result) {
    std::string detail, type;
    check_exception(&detail, &type);
    if (error) {
        if (detail.empty()) detail = type.empty() ? error : type;
        auto source = std::string(method.owner.name) + "." + method.name;
        if (!type.empty()) source += " (" + type + ")";
        api.complete_error(task, EIO, reinterpret_cast<const abi::byte_t*>(detail.data()), detail.size(),
                           reinterpret_cast<const abi::byte_t*>(source.data()), source.size());
    } else {
        api.complete_mdata(task, &result);
    }
    // complete_mdata copies variable-size results before the ERT slot is released.
    if (result.m_dtDataType == abi::sdt_text) deallocate(result.m_pText);
    if (result.m_dtDataType == abi::sdt_bin) deallocate(result.m_pBin);
}

jbyteArray Frame::bytes(const abi::mdata_inf& data, bool text) {
    jsize length = 0;
    const void* source = nullptr;
    if (text && data.m_pText) {
        const auto size = std::strlen(data.m_pText);
        if (size > INT32_MAX) {
            error = "text too large for Java";
            return nullptr;
        }
        length = static_cast<jsize>(size);
        source = data.m_pText;
    } else if (!text && data.m_pBin) {
        std::memcpy(&length, data.m_pBin + 4, 4);
        if (length < 0) {
            error = "invalid byte array";
            return nullptr;
        }
        source = data.m_pBin + 8;
    }
    auto array = env->NewByteArray(length);
    if (array && length) env->SetByteArrayRegion(array, 0, length, static_cast<const jbyte*>(source));
    if (!array || env->ExceptionCheck()) error = "byte array conversion failed";
    return array;
}

void Frame::receive(abi::mdata_inf* out, jbyteArray array, bool text) {
    if (!out || env->ExceptionCheck() || !array) return;
    const auto length = env->GetArrayLength(array);
    const auto size = static_cast<std::size_t>(length) + (text ? 1 : 8);
    // Transfer directly into ERT-owned storage. Binary data carries the EDK 1D header.
    auto* data = static_cast<abi::byte_t*>(allocate(size));
    if (!data) {
        error = "ERT result allocation failed";
        return;
    }
    if (length) env->GetByteArrayRegion(array, 0, length, reinterpret_cast<jbyte*>(data + (text ? 0 : 8)));
    if (env->ExceptionCheck()) {
        deallocate(data);
    } else if (text) {
        data[length] = 0;
        out->m_pText = reinterpret_cast<char*>(data);
    } else {
        const int32_t dimensions = 1;
        std::memcpy(data, &dimensions, 4);
        std::memcpy(data + 4, &length, 4);
        out->m_pBin = data;
    }
}

using Callback = void (*)(std::int32_t, const abi::event_arg_value*, abi::mdata_inf*);
struct Binding {
    jlong token{};
    Callback callback{};
    bool updating{};
};

// EDK aliases own references to the same Java instance. Native invocations pin
// it independently so that concurrent destruction never closes an active call.
struct Instance {
    Owner* owner{};
    unsigned ordinal{};
    std::uint32_t handle{};
    std::uint32_t references{1};
    std::uint32_t generation{};
    jint identity_hash{};
    jobject object{};
    std::unordered_map<const Method*, Binding> events;

    ~Instance() {
        if (!object) return;
        if (auto* env = environment()) {
            env->CallStaticVoidMethod(host, close_object, object);
            if (env->ExceptionCheck()) env->ExceptionClear();
            env->DeleteGlobalRef(object);
        }
    }
};

namespace {
std::mutex objects_lock;
std::uint32_t next_handle{};
std::unordered_map<std::uint32_t, std::shared_ptr<Instance>> objects;
std::unordered_multimap<jint, std::uint32_t> identities;

void unlink_locked(const Instance& object) {
    auto [it, end] = identities.equal_range(object.identity_hash);
    for (; it != end; ++it) {
        if (it->second != object.handle) continue;
        identities.erase(it);
        return;
    }
}

// A Java instance may return itself, appear in several array slots and also
// arrive as an event argument. All aliases share a single close and listener set.
std::uint32_t acquire(JNIEnv* env, Owner& owner, unsigned ordinal, jobject local) {
    if (!local || env->ExceptionCheck()) return 0;
    const auto hash = env->CallStaticIntMethod(host, identity, local);
    if (env->ExceptionCheck()) return 0;
    std::lock_guard<std::mutex> lock(objects_lock);
    auto [it, end] = identities.equal_range(hash);
    for (; it != end; ++it) {
        auto& existing = *objects.at(it->second);
        if (!env->IsSameObject(existing.object, local)) continue;
        if (existing.owner != &owner || existing.ordinal != ordinal || existing.references == UINT32_MAX) return 0;
        ++existing.references;
        return existing.handle;
    }
    if (next_handle == INT32_MAX) return 0;
    auto obj = std::make_shared<Instance>();
    obj->object = env->NewGlobalRef(local);
    if (!obj->object) return 0;
    obj->owner = &owner;
    obj->ordinal = ordinal;
    obj->identity_hash = hash;
    obj->handle = ++next_handle;
    identities.emplace(hash, obj->handle);
    objects.emplace(obj->handle, obj);
    return obj->handle;
}

void release_handle(std::uint32_t handle, const Method* method = nullptr) {
    if (!handle) return;
    std::shared_ptr<Instance> retired;
    std::lock_guard<std::mutex> lock(objects_lock);
    auto it = objects.find(handle);
    if (it == objects.end()) return;
    auto& obj = *it->second;
    if (method && (obj.owner != &method->owner || obj.ordinal != method->ordinal)) return;
    if (--obj.references) return;
    unlink_locked(obj);
    retired = std::move(it->second);
    objects.erase(it);
}

void release_objects(Owner* owner) {
    // close() can execute library code: release the lock before destructing.
    std::vector<std::shared_ptr<Instance>> retired;
    std::lock_guard<std::mutex> lock(objects_lock);
    for (auto it = objects.begin(); it != objects.end();) {
        if (!owner || it->second->owner == owner) {
            unlink_locked(*it->second);
            retired.push_back(std::move(it->second));
            it = objects.erase(it);
        } else ++it;
    }
}

bool valid_record(const Method& method, const abi::mdata_inf& arg) {
    return arg.m_pCompoundData && (arg.m_dtDataType >> 16) > 0 &&
           (arg.m_dtDataType >> 16) < 0x2000 && (arg.m_dtDataType & 0xffff) == method.ordinal;
}

// ABI records can be unaligned. The only field published by the proxy is a
// 32-bit integer; neither Java references nor native addresses escape here.
std::uint32_t handle_of(const abi::mdata_inf& arg) {
    std::uint32_t handle;
    std::memcpy(&handle, arg.m_pCompoundData, sizeof handle);
    return handle;
}

void set_handle(const abi::mdata_inf& arg, std::uint32_t handle) {
    std::memcpy(arg.m_pCompoundData, &handle, sizeof handle);
}

std::shared_ptr<Instance> find_locked(const Method& method, std::uint32_t handle) {
    auto it = objects.find(handle);
    if (it == objects.end() || it->second->owner != &method.owner ||
        it->second->ordinal != method.ordinal) return {};
    return it->second;
}

Binding lookup_locked(const Instance& object, const Method& method) {
    auto it = object.events.find(&method);
    return it == object.events.end() ? Binding{} : it->second;
}
} // namespace

Frame::~Frame() {
    check_exception(nullptr);
    if (pushed) env->PopLocalFrame(nullptr);
    for (auto& arg : arguments) release_handle(arg->handle);
    if (self) release_handle(self->handle);
    if (error) {
        __android_log_print(ANDROID_LOG_ERROR, "OpenEasy.JNI", "%s.%s: %s",
                            method.owner.name, method.name, error);
        errno = EIO;
    }
}

jobject Frame::receiver(const abi::mdata_inf& data) {
    if (valid_record(method, data)) {
        std::lock_guard<std::mutex> lock(objects_lock);
        self = find_locked(method, handle_of(data));
        // Keep the identity in the table until the return value has been
        // registered, even if another thread releases the last EDK alias.
        if (self && self->references == UINT32_MAX) self.reset();
        if (self) ++self->references;
    }
    if (!self) error = "invalid Java object handle";
    return self ? self->object : nullptr;
}

jobject Frame::object(const abi::mdata_inf& data, abi::data_type_t kind) {
    const unsigned ordinal = kind & 0xffffu;
    const auto supplied = data.m_dtDataType & ~abi::dt_is_ary;
    if (!supplied || supplied >= abi::dt_is_ary || (supplied & 0xffffu) != ordinal) {
        error = "unexpected EDK object type";
        return nullptr;
    }
    const auto resolve_object = [&](const void* record) -> jobject {
        if (!record) return nullptr;
        std::uint32_t handle{};
        std::memcpy(&handle, record, sizeof handle);
        if (!handle) return nullptr;
        std::lock_guard<std::mutex> lock(objects_lock);
        const auto it = objects.find(handle);
        if (it == objects.end() || it->second->owner != &method.owner || it->second->ordinal != ordinal) {
            error = "invalid Java argument handle";
            return nullptr;
        }
        if (it->second->references == UINT32_MAX) {
            error = "Java argument reference limit";
            return nullptr;
        }
        arguments.push_back(it->second);
        ++it->second->references;
        return it->second->object;
    };
    if (!(kind & abi::dt_is_ary)) return resolve_object(data.m_pCompoundData);
    const auto* raw = static_cast<const unsigned char*>(data.m_pAryData);
    std::int32_t header[2]{1, 0};
    if (raw) std::memcpy(header, raw, sizeof header);
    if (header[0] != 1 || header[1] < 0) {
        error = "expected a one-dimensional Java object array";
        return nullptr;
    }
    auto object_class = env->FindClass("java/lang/Object");
    if (!object_class) { error = "Java Object class unavailable"; return nullptr; }
    auto array = env->NewObjectArray(header[1], object_class, nullptr);
    env->DeleteLocalRef(object_class);
    if (!array) { error = "Java array allocation failed"; return nullptr; }
    for (std::int32_t i = 0; i < header[1]; ++i) {
        const void* record{};
        std::memcpy(&record, raw + sizeof header + i * sizeof(record), sizeof record);
        auto value = resolve_object(record);
        if (error) return nullptr;
        env->SetObjectArrayElement(array, i, value);
        if (env->ExceptionCheck()) { error = "Java array conversion failed"; return nullptr; }
    }
    return array;
}

void Frame::receive_object(abi::mdata_inf* out, jobject result, abi::data_type_t kind) {
    if (!out || env->ExceptionCheck()) return;
    const unsigned ordinal = kind & 0xffffu;
    auto record = [&](jobject local) -> std::uint32_t* {
        auto* value = static_cast<std::uint32_t*>(allocate(sizeof(std::uint32_t)));
        if (!value) { error = "ERT object allocation failed"; return nullptr; }
        *value = acquire(env, method.owner, ordinal, local);
        if (local && !*value) {
            deallocate(value);
            error = "unable to register Java result";
            return nullptr;
        }
        return value;
    };
    if (!(kind & abi::dt_is_ary)) {
        out->m_pCompoundData = record(result);
        return;
    }
    auto array = static_cast<jobjectArray>(result);
    const std::int32_t count = array ? env->GetArrayLength(array) : 0;
    const std::int32_t header[2]{1, count};
    const auto size = sizeof header + std::size_t(count) * sizeof(void*);
    if (size > INT32_MAX) { error = "Java array exceeds ERT size limit"; return; }
    auto* bytes = static_cast<unsigned char*>(allocate(size));
    if (!bytes) { error = "ERT array allocation failed"; return; }
    std::memcpy(bytes, header, sizeof header);
    auto** records = reinterpret_cast<std::uint32_t**>(bytes + sizeof header);
    for (std::int32_t i = 0; i < count; ++i) {
        jobject local = env->GetObjectArrayElement(array, i);
        records[i] = env->ExceptionCheck() ? nullptr : record(local);
        if (local) env->DeleteLocalRef(local);
        if (!records[i]) {
            check_exception(nullptr);
            for (int j = 0; j < i; ++j) {
                release_handle(*records[j]);
                deallocate(records[j]);
            }
            deallocate(bytes);
            return;
        }
    }
    out->m_pAryData = bytes;
}

void construct(Method& method, int count, abi::mdata_inf* args) {
    if (count != 1 || !args || !valid_record(method, args[0])) return;
    set_handle(args[0], 0);
    Frame frame(method, 0);
    if (!frame.id) return;
    auto local = frame.env->CallStaticObjectMethod(frame.type, frame.id);
    if (frame.env->ExceptionCheck() || !local) return;
    const auto handle = acquire(frame.env, method.owner, method.ordinal, local);
    if (!handle) frame.error = "unable to register Java object";
    set_handle(args[0], handle);
}

void copy(Method& method, int count, abi::mdata_inf* args) {
    if (count != 2 || !args || !valid_record(method, args[0]) ||
        !valid_record(method, args[1])) return;
    std::lock_guard<std::mutex> lock(objects_lock);
    auto obj = find_locked(method, handle_of(args[1]));
    // The existing EDK clone path first copies all bytes into a fresh record.
    std::uint32_t handle{};
    if (obj && obj->references != UINT32_MAX) {
        ++obj->references;
        handle = obj->handle;
    }
    set_handle(args[0], handle);
}

void destroy(Method& method, int count, abi::mdata_inf* args) {
    if (count != 1 || !args || !valid_record(method, args[0])) return;
    const auto handle = handle_of(args[0]);
    set_handle(args[0], 0);
    release_handle(handle, &method);
}

void bind(Method& method, int count, abi::mdata_inf* args) {
    if ((count != 1 && count != 2) || !args) return;
    Frame frame(method, 1);
    jvalue params[2]{};
    if (!frame.id || !(params[0].l = frame.receiver(args[0]))) return;
    Callback callback = nullptr;
    if (count == 2 && args[1].m_dtDataType != abi::sdt_null) {
        if (args[1].m_dtDataType != abi::sdt_sub_ptr) {
            frame.error = "expected an EDK event adapter";
            return;
        }
        callback = reinterpret_cast<Callback>(args[1].m_dwSubCodeAdr);
    }
    auto& obj = *frame.self;
    Binding previous;
    jlong token;
    {
        std::lock_guard<std::mutex> lock(objects_lock);
        previous = lookup_locked(obj, method);
        // Two setters running at once could leave the Java listener and the
        // native token in opposite orders. Waiting here can block the looper.
        if (previous.updating) {
            frame.error = "concurrent registration of the same Java listener";
            return;
        }
        if (obj.generation == UINT32_MAX) {
            frame.error = "Java subscription IDs exhausted";
            return;
        }
        token = (jlong(obj.handle) << 32) | ++obj.generation;
        obj.events[&method] = {token, callback, true};
    }
    // A listener setter may synchronously send its initial value, even on the
    // Android main looper. Never hold objects_lock across a JNI call.
    params[1].j = callback ? token : 0;
    frame.env->CallStaticVoidMethodA(frame.type, frame.id, params);
    const bool failed = frame.env->ExceptionCheck();
    std::lock_guard<std::mutex> lock(objects_lock);
    obj.events[&method] = failed ? previous : Binding{token, callback};
}

bool Event::live(const Method& method, jlong token) {
    std::lock_guard<std::mutex> lock(objects_lock);
    auto obj = find_locked(method, std::uint32_t(std::uint64_t(token) >> 32));
    if (!obj) return false;
    auto binding = lookup_locked(*obj, method);
    return binding.token == token && binding.callback;
}

void Event::deliver(void* data) {
    const auto& event = *static_cast<const Event*>(data);
    std::shared_ptr<Instance> object;
    Binding binding;
    {
        std::lock_guard<std::mutex> lock(objects_lock);
        object = find_locked(event.method, std::uint32_t(std::uint64_t(event.token) >> 32));
        if (!object) return;
        binding = lookup_locked(*object, event.method);
    }
    if (binding.token != event.token || !binding.callback) return;
    abi::mdata_inf result{};
    binding.callback(event.count, event.args, &result);
}

Event::~Event() {
    for (int i = 0; i < count; ++i) release_handle(handles[i]);
}

bool Event::append(JNIEnv* env, ObjectArg arg) {
    auto& handle = handles[count];
    handle = acquire(env, method.owner, arg.ordinal, arg.value);
    if (arg.value && !handle) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return false;
    }
    auto& value = args[count++].m_inf;
    value.m_dtDataType = arg.ordinal;
    value.m_pCompoundData = &handle;
    return true;
}

bool Event::append(JNIEnv*, jint value) {
    auto& arg = args[count++].m_inf;
    arg.m_dtDataType = abi::sdt_int;
    arg.m_int = value;
    return true;
}
bool Event::append(JNIEnv*, jboolean value) {
    auto& arg = args[count++].m_inf;
    arg.m_dtDataType = abi::sdt_bool;
    arg.m_bool = value != JNI_FALSE;
    return true;
}
bool Event::append(JNIEnv*, jdouble value) {
    auto& arg = args[count++].m_inf;
    arg.m_dtDataType = abi::sdt_double;
    arg.m_double = value;
    return true;
}
bool Event::append(JNIEnv* env, jbyteArray text) {
    const auto size = text ? env->GetArrayLength(text) : 0;
    auto& bytes = strings[count];
    bytes.reset(new(std::nothrow) char[std::size_t(size) + 1]);
    if (!bytes) return false;
    if (size) env->GetByteArrayRegion(text, 0, size, reinterpret_cast<jbyte*>(bytes.get()));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return false;
    }
    if (std::memchr(bytes.get(), 0, size)) {
        __android_log_print(ANDROID_LOG_ERROR, "OpenEasy.JNI", "%s.%s: NUL in event text",
                            method.owner.name, method.name);
        return false;
    }
    bytes[size] = 0;
    auto& arg = args[count++].m_inf;
    arg.m_dtDataType = abi::sdt_text;
    arg.m_pText = bytes.get();
    return true;
}
} // namespace edk::java
