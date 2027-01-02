#include "source_export.hpp"
#include "source_export_internal.hpp"

#include <easy_lang/ez_compiler.hpp>
#include "easyc/project/entry.hpp"
#include "easyc/project/events.hpp"

#include <algorithm>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace easyc::cli {

using namespace source_export_detail;

int RunOutlineCommand(const config::CommandLine& line, const ExportProjectView& view) {
    if (!view.model)
        return 1;
    const auto& model = *view.model;
    LazySdkMetadata sdk(view);
    SymbolTable symbols;
    symbols.Populate(view);

    std::optional<project::EventHandlers> events;
    if (view.resource)
        events = project::ResolveEventHandlers(model, *view.resource);

    std::optional<project::EntryPoint> entry;
    if (auto resolved = project::ResolveEntry(model, view.systemInfo, view.resource))
        entry = *resolved;

    if (line.json) {
        JsonDoc j;
        j.AddStr(j.root, "file", view.sourcePath);
        j.AddStr(j.root, "projectFormat", view.projectFormat);
        yyjson_mut_val* proj = yyjson_mut_obj_add_obj(j.doc, j.root, "project");
        j.AddStr(proj, "projectFormat", view.projectFormat);
        j.AddStr(proj, "target", TargetKindName(view.systemInfo));
        j.AddStr(proj, "charset", FormatCharsetLabel(view.charset));
        if (view.userInfo) {
            j.AddStr(proj, "name", view.userInfo->programName);
            j.AddStr(proj, "author", view.userInfo->author);
            j.AddStr(proj, "version",
                     std::to_string(view.userInfo->major) + "." + std::to_string(view.userInfo->minor) + "." +
                     std::to_string(view.userInfo->build) + "." + std::to_string(view.userInfo->revision));
        }
        if (entry) {
            yyjson_mut_val* eObj = yyjson_mut_obj_add_obj(j.doc, proj, "entry");
            j.AddStr(eObj, "id", HexId(entry->id));
            j.AddStr(eObj, "name", entry->name);
            j.AddStr(eObj, "kind", entry->kind == project::EntryKind::Window ? "window" : "subprogram");
        }

        yyjson_mut_val* libsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "libraries");
        for (std::size_t i = 0; i < model.libraries.size(); ++i) {
            const auto& lib = model.libraries[i];
            yyjson_mut_val* lObj = yyjson_mut_arr_add_obj(j.doc, libsArr);
            j.AddU64(lObj, "slot", i);
            j.AddStr(lObj, "file", lib.file);
            j.AddStr(lObj, "name", lib.name);
            j.AddStr(lObj, "guid", lib.guid);
        }

        if (view.modules) {
            yyjson_mut_val* modsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "modules");
            for (const auto& m : view.modules->modules) {
                yyjson_mut_val* mObj = yyjson_mut_arr_add_obj(j.doc, modsArr);
                j.AddStr(mObj, "name", m.name);
                j.AddStr(mObj, "path", m.path);
            }
        }

        yyjson_mut_val* formsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "forms");
        if (view.resource) {
            for (const auto& f : view.resource->forms)
                yyjson_mut_arr_append(formsArr, BuildFormJson(j, f, sdk, symbols, events ? &*events : nullptr));
        }

        yyjson_mut_val* globalsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "globals");
        for (const auto& g : model.globals) {
            yyjson_mut_val* gObj = yyjson_mut_arr_add_obj(j.doc, globalsArr);
            j.AddStr(gObj, "id", HexId(g.id));
            j.AddStr(gObj, "name", g.name);
            j.AddStr(gObj, "type", sdk.TypeName(g.type));
            if (g.dimensions > 0) j.AddStr(gObj, "dimensions", FormatArrayDims(g));
            if (!g.remark.empty()) j.AddStr(gObj, "remark", g.remark);
        }

        yyjson_mut_val* typesArr = yyjson_mut_obj_add_arr(j.doc, j.root, "dataTypes");
        for (const auto& dt : model.dataTypes) {
            yyjson_mut_val* tObj = yyjson_mut_arr_add_obj(j.doc, typesArr);
            j.AddStr(tObj, "id", HexId(dt.id));
            j.AddStr(tObj, "name", dt.name);
            j.AddU64(tObj, "memberCount", dt.memberList.size());
            if (!dt.remark.empty()) j.AddStr(tObj, "remark", dt.remark);
        }

        yyjson_mut_val* dllsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "dllCommands");
        for (const auto& d : model.dllCommands) {
            yyjson_mut_val* dObj = yyjson_mut_arr_add_obj(j.doc, dllsArr);
            j.AddStr(dObj, "id", HexId(d.id));
            j.AddStr(dObj, "name", d.name);
            j.AddStr(dObj, "library", d.library);
            j.AddStr(dObj, "api", d.api);
            j.AddStr(dObj, "returnType", sdk.TypeName(d.returnType));
        }

        yyjson_mut_val* constsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "constants");
        if (view.resource) {
            for (const auto& c : view.resource->constants) {
                yyjson_mut_val* cObj = yyjson_mut_arr_add_obj(j.doc, constsArr);
                j.AddStr(cObj, "id", HexId(c.id));
                j.AddStr(cObj, "name", c.name);
                j.AddStr(cObj, "kind", ResourceKindName(c.kind));
                j.AddStr(cObj, "preview", FormatConstant(c, true));
            }
        }

        yyjson_mut_val* asmsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "assemblies");
        for (const auto& a : model.assemblies) {
            yyjson_mut_val* aObj = yyjson_mut_arr_add_obj(j.doc, asmsArr);
            j.AddStr(aObj, "id", HexId(a.id));
            j.AddStr(aObj, "name", a.name);
            j.AddStr(aObj, "kind", AssemblyKindName(a));
            j.AddU64(aObj, "variableCount", a.variableList.size());
            if (a.IsClass() && a.baseClass != 0 && a.baseClass != 0xFFFFFFFFu) {
                if (const auto* base = model.FindAssembly(a.baseClass))
                    j.AddStr(aObj, "baseClass", base->name);
            }
            yyjson_mut_val* hArr = yyjson_mut_obj_add_arr(j.doc, aObj, "handlers");
            for (const auto& h : model.handlers) {
                if (h.assembly != a.id)
                    continue;
                yyjson_mut_val* hObj = yyjson_mut_arr_add_obj(j.doc, hArr);
                j.AddStr(hObj, "id", HexId(h.id));
                j.AddStr(hObj, "name", h.name);
                j.AddBool(hObj, "public", h.IsPublic());
                if (h.resultType != 0) j.AddStr(hObj, "returnType", sdk.TypeName(h.resultType));
                yyjson_mut_val* pArr = yyjson_mut_obj_add_arr(j.doc, hObj, "parameters");
                for (const auto& p : h.argumentVariables) {
                    yyjson_mut_val* pObj = yyjson_mut_arr_add_obj(j.doc, pArr);
                    j.AddStr(pObj, "name", p.name);
                    j.AddStr(pObj, "type", sdk.TypeName(p.type));
                }
                j.AddU64(hObj, "localCount", h.localVariables.size());
                j.AddU64(hObj, "lineCount", h.code.offsets.size());
                if (!h.remark.empty()) j.AddStr(hObj, "remark", h.remark);
            }
        }
        std::cout << j.Write();
        return 0;
    }

    // 人类 / AI 简洁文本大纲
    std::cout << "# 工程大纲: " << view.sourcePath << '\n';
    std::cout << "格式: " << (view.projectFormat == "easy" ? "easy (Easy 文本工程)" : "e (二进制工程)")
              << " | 目标: " << TargetKindName(view.systemInfo)
              << " | 字符集: " << FormatCharsetLabel(view.charset);
    if (entry)
        std::cout << " | 入口: " << entry->name << " (" << HexId(entry->id) << ")";
    std::cout << '\n';
    std::cout << "统计: 程序集/类 " << model.assemblies.size()
              << " | 子程序 " << model.handlers.size()
              << " | 全局变量 " << model.globals.size()
              << " | 数据类型 " << model.dataTypes.size()
              << " | DLL命令 " << model.dllCommands.size()
              << " | 窗体 " << (view.resource ? view.resource->forms.size() : 0)
              << " | 常量 " << (view.resource ? view.resource->constants.size() : 0)
              << " | 支持库 " << model.libraries.size() << '\n';

    if (!model.libraries.empty()) {
        std::cout << "\n[支持库]\n";
        for (std::size_t i = 0; i < model.libraries.size(); ++i)
            std::cout << "  " << i << ": " << model.libraries[i].file
                      << " (" << model.libraries[i].name << ")\n";
    }
    if (view.resource && !view.resource->forms.empty()) {
        std::cout << "\n[窗口]\n";
        for (const auto& f : view.resource->forms) {
            std::cout << "  " << f.DisplayName() << " (" << HexId(f.id) << ", 组件 " << f.units.size() << " 个)\n";
            for (const auto& u : f.units)
                std::cout << "    - " << (u.name.empty() ? HexId(u.id) : u.name)
                          << " : " << sdk.TypeName(u.dataType) << '\n';
        }
    }
    if (!model.globals.empty()) {
        std::cout << "\n[全局变量] (" << model.globals.size() << ")\n";
        for (const auto& g : model.globals)
            std::cout << "  " << g.name << " : " << sdk.TypeName(g.type) << '\n';
    }
    if (!model.dataTypes.empty()) {
        std::cout << "\n[自定义数据类型] (" << model.dataTypes.size() << ")\n";
        for (const auto& dt : model.dataTypes)
            std::cout << "  " << dt.name << " (" << dt.memberList.size() << " 成员)\n";
    }
    if (!model.dllCommands.empty()) {
        std::cout << "\n[DLL命令] (" << model.dllCommands.size() << ")\n";
        for (const auto& d : model.dllCommands)
            std::cout << "  " << d.name << " -> " << d.library << "!" << d.api << '\n';
    }
    if (view.resource && !view.resource->constants.empty()) {
        std::cout << "\n[资源常量] (" << view.resource->constants.size() << ")\n";
        for (const auto& c : view.resource->constants)
            std::cout << "  #" << c.name << " (" << ResourceKindName(c.kind) << ") = "
                      << FormatConstant(c, true) << '\n';
    }
    std::cout << "\n[程序集与子程序]\n";
    for (const auto& a : model.assemblies) {
        std::cout << "  " << AssemblyKindName(a) << " " << a.name << " (" << HexId(a.id)
                  << ", 变量 " << a.variableList.size() << ")\n";
        for (const auto& h : model.handlers) {
            if (h.assembly != a.id)
                continue;
            std::cout << "    - " << (h.name.empty() ? HexId(h.id) : h.name) << "(";
            for (std::size_t i = 0; i < h.argumentVariables.size(); ++i) {
                if (i != 0) std::cout << ", ";
                std::cout << h.argumentVariables[i].name << ":" << sdk.TypeName(h.argumentVariables[i].type);
            }
            std::cout << ")";
            if (h.resultType != 0) std::cout << " -> " << sdk.TypeName(h.resultType);
            if (h.IsPublic()) std::cout << " [公开]";
            std::cout << "  (" << h.code.offsets.size() << " 行, " << HexId(h.id) << ")\n";
        }
    }
    return 0;
}

int RunSourceCommand(const config::CommandLine& line, const ExportProjectView& view) {
    if (!view.model)
        return 1;
    const auto& model = *view.model;
    LazySdkMetadata sdk(view);
    SymbolTable symbols;
    symbols.Populate(view);
    SourceRenderer renderer(view, sdk, symbols);

    std::optional<project::EventHandlers> events;
    if (view.resource)
        events = project::ResolveEventHandlers(model, *view.resource);

    const bool filterHandler = !line.handler.empty();
    const bool filterAssembly = !line.assembly.empty();
    const bool onlyForms = line.forms && !filterHandler && !filterAssembly;
    const bool fullExport = !filterHandler && !filterAssembly && !line.forms;

    std::vector<const Assembly*> selectedAssemblies;
    std::vector<RenderedHandler> renderedHandlers;

    if (!onlyForms) {
        for (const auto& a : model.assemblies) {
            if (filterAssembly && !MatchesAssembly(a, line.assembly))
                continue;
            bool anyHandlerInAssembly = false;
            for (const auto& h : model.handlers) {
                if (h.assembly != a.id)
                    continue;
                if (filterHandler && !MatchesHandler(h, line.handler))
                    continue;
                renderedHandlers.push_back(renderer.RenderHandler(h, &a));
                anyHandlerInAssembly = true;
            }
            if (!filterHandler || anyHandlerInAssembly)
                selectedAssemblies.push_back(&a);
        }
        if (filterAssembly && selectedAssemblies.empty()) {
            std::cerr << "error: 找不到程序集或类：" << line.assembly << '\n';
            return 1;
        }
        if (filterHandler && renderedHandlers.empty()) {
            std::cerr << "error: 找不到子程序：" << line.handler << '\n';
            return 1;
        }
    }

    if (line.json) {
        JsonDoc j;
        j.AddStr(j.root, "file", view.sourcePath);
        j.AddStr(j.root, "projectFormat", view.projectFormat);
        j.AddStr(j.root, "target", TargetKindName(view.systemInfo));
        j.AddStr(j.root, "charset", FormatCharsetLabel(view.charset));

        if (fullExport) {
            yyjson_mut_val* libsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "libraries");
            for (const auto& lib : model.libraries)
                j.PushStr(libsArr, lib.file);

            yyjson_mut_val* globalsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "globals");
            for (const auto& g : model.globals) {
                const std::string decl = renderer.FormatVariableLine(".全局变量", g, true);
                j.PushStr(globalsArr, decl);
            }

            yyjson_mut_val* typesArr = yyjson_mut_obj_add_arr(j.doc, j.root, "dataTypes");
            for (const auto& dt : model.dataTypes) {
                yyjson_mut_val* tObj = yyjson_mut_arr_add_obj(j.doc, typesArr);
                j.AddStr(tObj, "id", HexId(dt.id));
                j.AddStr(tObj, "name", dt.name);
                yyjson_mut_val* mArr = yyjson_mut_obj_add_arr(j.doc, tObj, "members");
                for (const auto& m : dt.memberList) {
                    const std::string decl = renderer.FormatVariableLine(".成员", m, false);
                    j.PushStr(mArr, decl);
                }
            }

            yyjson_mut_val* dllsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "dllCommands");
            for (const auto& d : model.dllCommands) {
                yyjson_mut_val* dObj = yyjson_mut_arr_add_obj(j.doc, dllsArr);
                j.AddStr(dObj, "id", HexId(d.id));
                j.AddStr(dObj, "name", d.name);
                j.AddStr(dObj, "library", d.library);
                j.AddStr(dObj, "api", d.api);
                j.AddStr(dObj, "returnType", sdk.TypeName(d.returnType));
                yyjson_mut_val* pArr = yyjson_mut_obj_add_arr(j.doc, dObj, "parameters");
                for (const auto& p : d.parameterList) {
                    const std::string decl = renderer.FormatVariableLine(".参数", p, false);
                    j.PushStr(pArr, decl);
                }
            }

            if (view.resource) {
                yyjson_mut_val* constsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "constants");
                for (const auto& c : view.resource->constants) {
                    yyjson_mut_val* cObj = yyjson_mut_arr_add_obj(j.doc, constsArr);
                    j.AddStr(cObj, "id", HexId(c.id));
                    j.AddStr(cObj, "name", c.name);
                    j.AddStr(cObj, "kind", ResourceKindName(c.kind));
                    j.AddStr(cObj, "value", FormatConstant(c));
                }
            }
        }

        if (fullExport || line.forms) {
            yyjson_mut_val* formsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "forms");
            if (view.resource) {
                for (const auto& f : view.resource->forms)
                    yyjson_mut_arr_append(formsArr, BuildFormJson(j, f, sdk, symbols, events ? &*events : nullptr));
            }
        }

        if (!onlyForms) {
            yyjson_mut_val* asmsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "assemblies");
            for (const Assembly* a : selectedAssemblies) {
                yyjson_mut_val* aObj = yyjson_mut_arr_add_obj(j.doc, asmsArr);
                j.AddStr(aObj, "id", HexId(a->id));
                j.AddStr(aObj, "name", a->name);
                j.AddStr(aObj, "kind", AssemblyKindName(*a));
                yyjson_mut_val* varsArr = yyjson_mut_obj_add_arr(j.doc, aObj, "variables");
                for (const auto& v : a->variableList) {
                    const std::string decl = renderer.FormatVariableLine(".程序集变量", v, false);
                    j.PushStr(varsArr, decl);
                }
                yyjson_mut_val* hArr = yyjson_mut_obj_add_arr(j.doc, aObj, "handlers");
                for (const auto& rh : renderedHandlers) {
                    if (rh.assembly != a)
                        continue;
                    yyjson_mut_val* hObj = yyjson_mut_arr_add_obj(j.doc, hArr);
                    j.AddStr(hObj, "id", HexId(rh.handler->id));
                    j.AddStr(hObj, "name", rh.handler->name);
                    j.AddStr(hObj, "signature", rh.signature);
                    if (!rh.decodeError.empty()) j.AddStr(hObj, "decodeWarning", rh.decodeError);
                    yyjson_mut_val* pArr = yyjson_mut_obj_add_arr(j.doc, hObj, "parameters");
                    for (const auto& p : rh.handler->argumentVariables) {
                        const std::string decl = renderer.FormatVariableLine(".参数", p, false);
                        j.PushStr(pArr, decl);
                    }
                    yyjson_mut_val* lArr = yyjson_mut_obj_add_arr(j.doc, hObj, "locals");
                    for (const auto& l : rh.handler->localVariables) {
                        const std::string decl = renderer.FormatVariableLine(".局部变量", l, false);
                        j.PushStr(lArr, decl);
                    }
                    yyjson_mut_val* linesArr = yyjson_mut_obj_add_arr(j.doc, hObj, "lines");
                    for (const auto& ln : rh.lines) {
                        yyjson_mut_val* lnObj = yyjson_mut_arr_add_obj(j.doc, linesArr);
                        j.AddU64(lnObj, "line", ln.line_no);
                        j.AddU64(lnObj, "offset", ln.offset);
                        j.AddU64(lnObj, "depth", static_cast<std::uint64_t>((std::max)(0, ln.depth)));
                        j.AddStr(lnObj, "code", ln.code);
                        if (!ln.comment.empty()) j.AddStr(lnObj, "comment", ln.comment);
                    }
                }
            }
        }
        std::cout << j.Write();
        return 0;
    }

    // 标准可读易语言源码文本输出
    std::cout << ".版本 2\n";
    if (fullExport) {
        for (const auto& lib : model.libraries)
            std::cout << ".支持库 " << lib.file << '\n';
        if (!model.globals.empty()) {
            std::cout << '\n';
            for (const auto& g : model.globals)
                std::cout << renderer.FormatVariableLine(".全局变量", g, true) << '\n';
        }
        for (const auto& dt : model.dataTypes) {
            std::cout << "\n.数据类型 " << dt.name
                      << ((dt.flags & 1u) ? ", 公开" : "")
                      << (dt.remark.empty() ? "" : (", " + dt.remark)) << '\n';
            for (const auto& m : dt.memberList)
                std::cout << "    " << renderer.FormatVariableLine(".成员", m, false) << '\n';
        }
        for (const auto& d : model.dllCommands) {
            std::cout << "\n.DLL命令 " << d.name << ", " << sdk.TypeName(d.returnType)
                      << ", " << QuoteEasyText(d.library) << ", " << QuoteEasyText(d.api)
                      << (d.IsPublic() ? ", 公开" : "")
                      << (d.remark.empty() ? "" : (", " + d.remark)) << '\n';
            for (const auto& p : d.parameterList)
                std::cout << "    " << renderer.FormatVariableLine(".参数", p, false) << '\n';
        }
        if (view.resource && !view.resource->constants.empty()) {
            std::cout << '\n';
            for (const auto& c : view.resource->constants) {
                std::cout << ".常量 " << c.name << ", " << FormatConstant(c);
                if (eobjparse::sections::IsConstantPublic(c.type)) std::cout << ", 公开";
                if (!c.remark.empty()) std::cout << ", " << c.remark;
                std::cout << '\n';
            }
        }
    }

    if ((fullExport || line.forms) && view.resource && !view.resource->forms.empty()) {
        for (const auto& f : view.resource->forms) {
            std::cout << '\n';
            PrintFormBlock(std::cout, f, sdk, events ? &*events : nullptr);
        }
    }

    if (!onlyForms) {
        for (const Assembly* a : selectedAssemblies) {
            std::cout << "\n.程序集 " << a->name;
            if (a->IsClass() && a->baseClass != 0 && a->baseClass != 0xFFFFFFFFu) {
                if (const auto* base = model.FindAssembly(a->baseClass))
                    std::cout << ", " << base->name;
            }
            if ((a->classFlags & 1u) != 0) std::cout << ", 公开";
            if (!a->remark.empty()) std::cout << ", " << a->remark;
            std::cout << '\n';
            if (!filterHandler) {
                for (const auto& v : a->variableList)
                    std::cout << renderer.FormatVariableLine(".程序集变量", v, false) << '\n';
            }
            for (const auto& rh : renderedHandlers) {
                if (rh.assembly != a)
                    continue;
                std::cout << '\n' << rh.signature << '\n';
                for (const auto& p : rh.handler->argumentVariables)
                    std::cout << renderer.FormatVariableLine(".参数", p, false) << '\n';
                for (const auto& l : rh.handler->localVariables)
                    std::cout << renderer.FormatVariableLine(".局部变量", l, false) << '\n';
                if (!rh.decodeError.empty())
                    std::cout << "' [解码告警] " << rh.decodeError << '\n';
                for (const auto& ln : rh.lines) {
                    if (ln.code.empty() && ln.comment.empty()) {
                        std::cout << '\n';
                        continue;
                    }
                    const std::size_t indentSpaces =
                        static_cast<std::size_t>((std::max)(0, ln.depth)) * 4u;
                    std::cout << std::string(indentSpaces, ' ') << ln.code;
                    if (!ln.comment.empty()) {
                        if (!ln.code.empty())
                            std::cout << "  ' " << ln.comment;
                        else
                            std::cout << "' " << ln.comment;
                    }
                    std::cout << '\n';
                }
            }
        }
    }
    return 0;
}

int RunSearchCommand(const config::CommandLine& line, const ExportProjectView& view) {
    if (!view.model)
        return 1;
    const auto& model = *view.model;
    LazySdkMetadata sdk(view);
    SymbolTable symbols;
    symbols.Populate(view);
    SourceRenderer renderer(view, sdk, symbols);

    const std::string needleLower = LowerAsciiCopy(line.query);
    struct SearchHit {
        std::string scope;
        std::string assembly;
        std::string handler;
        u32 handlerId = 0;
        std::size_t line = 0;
        u32 offset = 0;
        std::string text;
    };
    std::vector<SearchHit> hits;

    auto checkText = [&](const std::string& scope, const std::string& asmName,
                         const std::string& hName, u32 hId, std::size_t ln, u32 off,
                         const std::string& text) {
        if (ContainsIgnoreAsciiCase(text, needleLower))
            hits.push_back({scope, asmName, hName, hId, ln, off, text});
    };

    for (const auto& g : model.globals)
        checkText("global", "", "", g.id, 0, 0, renderer.FormatVariableLine(".全局变量", g, true));
    for (const auto& dt : model.dataTypes) {
        checkText("dataType", dt.name, "", dt.id, 0, 0, ".数据类型 " + dt.name + " " + dt.remark);
        for (const auto& m : dt.memberList)
            checkText("dataTypeMember", dt.name, "", m.id, 0, 0, renderer.FormatVariableLine(".成员", m, false));
    }
    for (const auto& d : model.dllCommands) {
        checkText("dllCommand", "", d.name, d.id, 0, 0,
                  ".DLL命令 " + d.name + " -> " + d.library + "!" + d.api + " " + d.remark);
    }
    if (view.resource) {
        for (const auto& c : view.resource->constants) {
            checkText("constant", "", c.name, c.id, 0, 0,
                      ".常量 " + c.name + " = " + FormatConstant(c) + " " + c.remark);
        }
        for (const auto& f : view.resource->forms) {
            const std::string fname(f.DisplayName());
            checkText("form", fname, "", f.id, 0, 0, ".窗口 " + fname + " " + f.remark);
            for (const auto& u : f.units) {
                checkText("unit", fname, u.name, u.id, 0, 0,
                          ".组件 " + u.name + " : " + sdk.TypeName(u.dataType) + " " + u.remark);
            }
        }
    }

    for (const auto& a : model.assemblies) {
        checkText("assembly", a.name, "", a.id, 0, 0, ".程序集 " + a.name + " " + a.remark);
        for (const auto& v : a.variableList)
            checkText("assemblyVar", a.name, "", v.id, 0, 0, renderer.FormatVariableLine(".程序集变量", v, false));
        for (const auto& h : model.handlers) {
            if (h.assembly != a.id)
                continue;
            const auto rh = renderer.RenderHandler(h, &a);
            checkText("handler", a.name, h.name, h.id, 0, 0, rh.signature);
            for (const auto& p : h.argumentVariables)
                checkText("param", a.name, h.name, h.id, 0, 0, renderer.FormatVariableLine(".参数", p, false));
            for (const auto& l : h.localVariables)
                checkText("local", a.name, h.name, h.id, 0, 0, renderer.FormatVariableLine(".局部变量", l, false));
            for (const auto& ln : rh.lines) {
                std::string full = ln.code;
                if (!ln.comment.empty())
                    full += (full.empty() ? "' " : "  ' ") + ln.comment;
                checkText("code", a.name, h.name, h.id, ln.line_no, ln.offset, full);
            }
        }
    }

    if (line.json) {
        JsonDoc j;
        j.AddStr(j.root, "file", view.sourcePath);
        j.AddStr(j.root, "query", line.query);
        j.AddU64(j.root, "matchCount", hits.size());
        yyjson_mut_val* arr = yyjson_mut_obj_add_arr(j.doc, j.root, "matches");
        for (const auto& hit : hits) {
            yyjson_mut_val* mObj = yyjson_mut_arr_add_obj(j.doc, arr);
            j.AddStr(mObj, "scope", hit.scope);
            if (!hit.assembly.empty()) j.AddStr(mObj, "assembly", hit.assembly);
            if (!hit.handler.empty()) j.AddStr(mObj, "handler", hit.handler);
            if (hit.handlerId != 0) j.AddStr(mObj, "id", HexId(hit.handlerId));
            if (hit.line != 0) j.AddU64(mObj, "line", hit.line);
            if (hit.offset != 0) j.AddU64(mObj, "offset", hit.offset);
            j.AddStr(mObj, "text", hit.text);
        }
        std::cout << j.Write();
        return 0;
    }

    std::cout << "检索 \"" << line.query << "\" 共命中 " << hits.size() << " 条：\n";
    for (const auto& hit : hits) {
        std::cout << "  [" << hit.scope;
        if (!hit.assembly.empty()) std::cout << " " << hit.assembly;
        if (!hit.handler.empty()) std::cout << "::" << hit.handler;
        if (hit.line != 0) std::cout << ":" << hit.line;
        std::cout << "] " << hit.text << '\n';
    }
    return 0;
}

bool ExportProjectToEzDirectory(const eobjparse::Project& project,
                                const ExportProjectView& view,
                                const std::filesystem::path& outPath,
                                const std::string& toolchainOverride,
                                std::string* error) {
    LazySdkMetadata sdk(view, /*allowLegacyCoreFallback=*/true, toolchainOverride);
    SymbolTable symbols;
    symbols.Populate(view);
    SourceRenderer renderer(view, sdk, symbols);

    easy_lang::ExportEzOptions opts;
    opts.resolve_type_name = [&](uint32_t typeId) {
        return sdk.TypeName(typeId);
    };
    opts.render_handler_body = [&](const eobjparse::Project&,
                                   const eobjparse::sections::Assembly&,
                                   const eobjparse::sections::Handler& handler) -> std::vector<std::string> {
        return renderer.RenderHandlerBodyForEz(handler);
    };

    std::filesystem::path outDir = outPath;
    if (easy_lang::is_eproj_path(outPath)) {
        outDir = outPath.parent_path();
        if (outDir.empty())
            outDir = ".";
        opts.manifest_path = outPath;
        const std::string stem = easy_lang::fs_path_to_utf8(outPath.stem());
        if (!stem.empty())
            opts.source_dir = stem + ".src";
    }
    return easy_lang::export_project_to_ez_dir(project, outDir, opts, error);
}

}  // namespace easyc::cli
