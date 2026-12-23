#pragma once

#include "backend.hpp"
#include <set>
#include <sstream>
#include <stdexcept>

namespace easyc::codegen::android_aar {

struct Type {
    std::string java, descriptor;
    const char *jni, *native;
    bool owned = false;
};

inline std::string path(const EncodedProgram& p, const std::string& name) {
    return "org/alongscode/openeasy/lib/" + p.androidLibrary + "$" + name;
}

inline Type mapped(const EncodedProgram& p, u32 type, bool array, const std::string& where) {
    namespace abi = edk::abi;
    if (array) {
        const auto element = mapped(p, type, false, where);
        return {element.java + "[]", "[" + element.descriptor, "jobject", "void*", true};
    }
    switch (type) {
    case abi::sdt_null:   return {"void", "V", "void", "void"};
    case abi::sdt_bool:   return {"boolean", "Z", "jboolean", "jint"};
    case abi::sdt_byte:   return {"byte", "B", "jbyte", "jbyte"};
    case abi::sdt_short:  return {"short", "S", "jshort", "jshort"};
    case abi::sdt_int:    return {"int", "I", "jint", "jint"};
    case abi::sdt_int64:  return {"long", "J", "jlong", "jlong"};
    case abi::sdt_float:  return {"float", "F", "jfloat", "jfloat"};
    case abi::sdt_double: return {"double", "D", "jdouble", "jdouble"};
    case abi::sdt_text:   return {"java.lang.String", "Ljava/lang/String;", "jobject", "void*", true};
    case abi::sdt_bin:    return {"byte[]", "[B", "jobject", "void*", true};
    default:
        if (auto it = p.androidRecords.find(type); it != p.androidRecords.end())
            return {it->second.name, "L" + path(p, it->second.name) + ";", "jobject", "void*", true};
        throw std::runtime_error("AAR 无法映射到 Java 的数据类型：" + where);
    }
}

inline void checkName(const std::string& name) {
    // Member names also enter JNI strings. javac checks reserved words and
    // the remaining Unicode identifier rules.
    if (name.empty() || (name[0] >= '0' && name[0] <= '9'))
        throw std::runtime_error("AAR 需要有效的 Java 名称：" + name);
    for (const unsigned char ch : name)
        if (ch >= 0xf0 || (ch < 128 && ch != '_' && !(ch >= '0' && ch <= '9') &&
                !(ch >= 'A' && ch <= 'Z') && !(ch >= 'a' && ch <= 'z')))
            throw std::runtime_error("AAR 名称包含无法导出的字符：" + name);
}

struct Sources { std::string java, cpp; };

inline void emitRecords(const EncodedProgram& p, std::ostream& java, std::ostream& cpp) {
    std::set<std::string> names{p.androidLibrary, "EasyException"};
    cpp << "const Record* edk::aar::record(Type type) {\n    switch (type) {\n";
    for (const auto& [id, r] : p.androidRecords) {
        checkName(r.name);
        if (!names.insert(r.name).second)
            throw std::runtime_error("AAR 导出类型名称重复：" + r.name);
        java << "    public static final class " << r.name << " {\n";
        cpp << "    case " << id << "u: {\n";
        if (!r.fields.empty()) cpp << "        static Field fields[] = {\n";
        for (const auto& f : r.fields) {
            checkName(f.name);
            auto info = mapped(p, f.type, f.array, r.name + "." + f.name);
            java << "        public " << info.java << " " << f.name;
            if (f.array || f.type == edk::abi::sdt_bin) {
                auto init = info.java;
                init.insert(init.find('[') + 1, std::to_string(f.count));
                java << " = new " << init;
            } else if (f.type == edk::abi::sdt_text) java << " = \"\"";
            else if (info.owned) java << " = new " << info.java << "()";
            java << ";\n";
            cpp << "            {\"" << f.name << "\", \"" << info.descriptor << "\", " << f.type << "u, "
                << f.offset << ", " << (f.array ? "true" : "false") << ", " << f.count << "},\n";
        }
        java << "    }\n";
        if (!r.fields.empty()) cpp << "        };\n";
        cpp << "        static const Record value{\"" << path(p, r.name) << "\", " << r.size << ", "
            << (r.fields.empty() ? "nullptr" : "fields") << ", " << r.fields.size() << "};\n"
            << "        return &value;\n    }\n";
    }
    cpp << "    default: return nullptr;\n    }\n}\n";
}

inline Sources generate(const EncodedProgram &program) {
    const auto &cls = program.androidLibrary;
    if (program.androidExports.empty())
        throw std::runtime_error("AAR 至少需要一个公开的普通程序集子程序。");
    std::ostringstream java, cpp, methods;
    java << "package org.alongscode.openeasy.lib;\n"
         << "public final class " << cls << " {\n"
         << "    private " << cls << "() {}\n"
         << "    static { java.lang.System.loadLibrary(\"oe_" << cls << "\"); }\n"
         << R"JAVA(
    public static final class EasyException extends java.lang.RuntimeException {
        public final int code;
        public final java.lang.String source;
        public final java.lang.String callStack;
        private EasyException(int c, java.lang.String msg, java.lang.String src, java.lang.String trace) {
            super(msg);
            code = c;
            source = src;
            callStack = trace;
        }
    }
    private static void fail$(int code, java.lang.String msg, java.lang.String src, java.lang.String trace) {
        throw new EasyException(code, msg, src, trace);
    }
    private static byte[] utf8$(java.lang.String s) {
        if (s.indexOf(0) != -1)
            throw new java.lang.IllegalArgumentException("Use byte[] for embedded NULs");
        return s.getBytes(java.nio.charset.StandardCharsets.UTF_8);
    }
    private static java.lang.String text$(byte[] data) {
        return new java.lang.String(data, java.nio.charset.StandardCharsets.UTF_8);
    }
)JAVA";
    cpp << "#include <aar.hpp>\nusing namespace edk::aar;\n";
    emitRecords(program, java, cpp);
    std::set<std::string> names;
    for (size_t i = 0; i < program.androidExports.size(); ++i) {
        const auto& api = program.androidExports[i];
        checkName(api.name);
        if (!names.insert(api.name).second)
            throw std::runtime_error("AAR 公开子程序名称重复：" + api.name);
        const auto result = mapped(program, api.result, false, api.name + " 的返回值");
        const auto early = api.result ? "return 0;" : "return;";
        std::ostringstream params, args, signature, jni, convert;
        cpp << "extern \"C\" " << result.native << " " << api.symbol << "(";
        for (size_t p = 0; p < api.params.size(); ++p) {
            const bool array = api.arrays.at(p);
            const auto arg = mapped(program, api.params[p], array, api.name + " 的第 " + std::to_string(p + 1) + " 个参数");
            const auto sep = p ? ", " : "";
            cpp << sep << arg.native << (arg.owned ? "*" : "");
            params << sep << arg.java << " p" << p;
            jni << ", " << arg.jni << " p" << p;
            signature << arg.descriptor;
            args << sep;
            if (arg.owned) {
                convert << "    Slot a" << p << "{" << api.params[p] << "u, " << (array ? "true" : "false") << "};\n"
                        << "    if (!call.input(a" << p << ".type, a" << p << ".array, p" << p << ", a" << p
                        << ".value)) " << early << "\n";
                args << "&a" << p << ".value";
            } else args << "p" << p;
        }
        if (api.fallible) {
            const auto sep = api.params.empty() ? "" : ", ";
            cpp << sep << "Error*";
            args << sep << "&call.error";
        }
        cpp << ");\nstatic " << result.jni << " JNICALL call" << i << "(JNIEnv* env, jclass cls"
            << jni.str() << ") {\n    Call call(env, cls);\n    if (!call.active) " << early << "\n"
            << convert.str();
        if (result.owned) cpp << "    Slot result{" << api.result << "u, false};\n    result.value = ";
        else cpp << (api.result ? "    auto result = " : "    ");
        cpp << api.symbol << "(" << args.str() << ");\n    if (!call.finish()) " << early << "\n";
        if (result.owned) cpp << "    return call.output(result.type, false, result.value);\n";
        else if (api.result) cpp << "    return result" << (api.result == edk::abi::sdt_bool ? " != 0" : "") << ";\n";
        cpp << "}\n";
        methods << "    {const_cast<char*>(\"fn$" << i << "\"), const_cast<char*>(\"("
                << signature.str() << ")" << result.descriptor << "\"), reinterpret_cast<void*>(&call" << i << ")},\n";
        java << "    private static native " << result.java << " fn$" << i << "(" << params.str() << ");\n"
             << "    public static synchronized " << result.java << " " << api.name << "(" << params.str() << ")"
             << (api.fallible ? " throws EasyException" : "") << " { " << (api.result ? "return " : "") << "fn$" << i << "(";
        for (size_t p = 0; p < api.params.size(); ++p) java << (p ? ", " : "") << "p" << p;
        java << "); }\n";
    }
    java << "}\n";
    cpp << "static JNINativeMethod methods[] = {\n" << methods.str() << "};\n"
        << "extern \"C\" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {\n"
        << "    JNIEnv* env = nullptr;\n"
        << "    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;\n"
        << "    jclass cls = env->FindClass(\"org/alongscode/openeasy/lib/" << cls << "\");\n"
        << "    if (!cls || env->RegisterNatives(cls, methods, sizeof(methods)/sizeof(methods[0])) != JNI_OK) return JNI_ERR;\n"
        << "    if (!initialize(env, cls)) return JNI_ERR;\n";
    for (const auto& [id, _] : program.androidRecords)
        cpp << "    if (!initialize(env, " << id << "u)) return JNI_ERR;\n";
    cpp << "    Call call(env, cls);\n"
        << "    if (!call.active) return JNI_ERR;\n"
        << "    const auto ok = EStartup();\n"
        << "    return call.finish() && ok ? JNI_VERSION_1_6 : JNI_ERR;\n}\n"
        << "extern \"C\" JNIEXPORT void JNICALL JNI_OnUnload(JavaVM*, void*) { krnl_ShutdownUserProgram(); }\n";
    return {java.str(), cpp.str()};
}
} // namespace easyc::codegen::android_aar
