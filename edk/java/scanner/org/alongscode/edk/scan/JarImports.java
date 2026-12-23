package org.alongscode.edk.scan;

import java.nio.file.*;
import java.util.*;
import java.util.jar.JarFile;
import javax.lang.model.SourceVersion;
import javax.lang.model.element.*;
import javax.lang.model.util.ElementFilter;

import static org.alongscode.edk.scan.Scanner.require;

/** 只为调用方选中的普通静态方法生成可编辑源码，槽号由选择顺序确定。 */
final class JarImports {
    private record Method(String target, String name, String result, List<String> params, boolean throwsError) {
        void write(StringBuilder out, int slot, String command) {
            var declarations = new StringJoiner(", ");
            var arguments = new StringJoiner(", ");
            for (int i = 0; i < params.size(); i++) {
                declarations.add(params.get(i) + " arg" + i);
                arguments.add("arg" + i);
            }
            out.append("\n    @易命令(slot = ").append(slot).append(", name = ").append(Json.encode(command));
            if (throwsError) out.append(", fallible = true");
            out.append(")\n    public static ").append(result).append(" ").append(name).append("_").append(slot)
                    .append("(").append(declarations).append(") throws Throwable {\n        ");
            if (!result.equals("void")) out.append("return ");
            out.append(target).append("(").append(arguments).append(");\n    }\n");
        }
    }

    private static void collect(Map<String, Method> methods, TypeElement type, String binary) {
        Scanner.publicType(type, binary);
        for (var method : ElementFilter.methodsIn(type.getEnclosedElements())) {
            var modifiers = method.getModifiers();
            String name = method.getSimpleName().toString();
            if (!modifiers.contains(Modifier.PUBLIC) || !modifiers.contains(Modifier.STATIC)
                    || !method.getTypeParameters().isEmpty() || !SourceVersion.isName(name)
                    || !Scanner.validName(name)) continue;
            String result = method.getReturnType().toString();
            var params = method.getParameters().stream().map(p -> p.asType().toString()).toList();
            if (Scanner.scalarDescriptor(result) == null ||
                    params.stream().anyMatch(p -> Scanner.scalarDescriptor(p) == null)) continue;
            String signature = binary + "#" + name + "(" + String.join(",", params).replace("java.lang.", "") + ")";
            var entry = new Method(type.getQualifiedName() + "." + name, name, result, params,
                    !method.getThrownTypes().isEmpty());
            require(methods.putIfAbsent(signature, entry) == null, "方法签名重复 " + signature);
        }
    }

    static void run(String[] args) throws Exception {
        boolean list = args[0].equals("--list");
        Path input = Path.of(args[1]).toRealPath();
        var owners = new TreeSet<String>();
        var selected = new LinkedHashMap<String, String>();
        var names = new TreeSet<>(String.CASE_INSENSITIVE_ORDER);
        if (list) owners.add(args[2]);
        for (int i = 5; i < args.length; i++) {
            var pair = args[i].split("=", 2);
            int split = pair[0].indexOf('#');
            require(pair.length == 2 && split > 0 && Scanner.validName(pair[1]),
                    "请使用 包名.类名#方法(参数类型)=命令名 选择方法");
            owners.add(pair[0].substring(0, split));
            require(names.add(pair[1]) && selected.putIfAbsent(pair[0], pair[1]) == null,
                    "方法或命令名重复 " + args[i]);
        }
        try (var jar = new JarFile(input.toFile(), false)) {
            Scanner.checkManifest(jar);
            for (String owner : owners) {
                require(SourceVersion.isName(owner.replace('$', '.')), "类名无效 " + owner);
                var entry = jar.getJarEntry(owner.replace('.', '/') + ".class");
                require(entry != null, "JAR 中找不到 " + owner);
                require(entry.getSize() <= 16 * 1024 * 1024, "class 文件过大 " + owner);
            }
        }
        var methods = new TreeMap<String, Method>();
        Scanner.readSymbols(input, elements -> {
            for (String owner : owners) collect(methods, Scanner.resolveClass(elements, owner), owner);
        });
        if (list) {
            require(!methods.isEmpty(), "没有可直接导入的公开静态方法");
            methods.forEach((signature, method) -> System.out.println(signature + " -> " + method.result));
            return;
        }
        Path output = Path.of(args[2]);
        String file = output.getFileName().toString();
        String cls = file.replaceFirst("\\.java$", "");
        require(!file.equals(cls) && SourceVersion.isName(cls) && Scanner.validName(cls), "输出文件名须为 Java 类名.java");
        String id = args[3], title = args[4];
        require(id.matches("[A-Za-z_][A-Za-z0-9_]*"), "id 必须是 ASCII 标识符");
        require(!title.isBlank() && title.chars().noneMatch(Character::isISOControl), "库名无效");
        String guid = UUID.randomUUID().toString().replace("-", "");
        var source = new StringBuilder("package org.alongscode.generated.lib_").append(id)
                .append(";\n\nimport org.alongscode.edk.*;\n\n@易支持库(id = ").append(Json.encode(id))
                .append(", guid = ").append(Json.encode(guid)).append(", name = ").append(Json.encode(title))
                .append(")\npublic final class ").append(cls).append(" {\n");
        int slot = 0;
        for (var item : selected.entrySet()) {
            Method method = methods.get(item.getKey());
            require(method != null, "找不到可导入的方法 " + item.getKey() + "，请用 --list 核对签名");
            method.write(source, slot++, item.getValue());
        }
        require(!Files.exists(output), "输出文件已存在，请保留已有 GUID 和槽号并手动合并");
        Files.writeString(output, source.append("}\n"), StandardOpenOption.CREATE_NEW);
    }
}
