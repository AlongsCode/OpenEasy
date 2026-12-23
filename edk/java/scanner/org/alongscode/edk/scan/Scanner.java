package org.alongscode.edk.scan;

import com.sun.source.util.JavacTask;
import org.alongscode.edk.*;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.*;
import java.util.jar.JarFile;
import javax.lang.model.SourceVersion;
import javax.lang.model.element.*;
import javax.lang.model.type.DeclaredType;
import javax.lang.model.util.ElementFilter;
import javax.lang.model.util.Elements;
import javax.tools.*;

/** 只通过 javac 的符号表读取 class 文件，扫描机无需 Android SDK 或 Kotlin 运行库。 */
public final class Scanner {
    private final SortedMap<Integer, Map<String, Object>> commands = new TreeMap<>();
    private final Set<String> names = new TreeSet<>(String.CASE_INSENSITIVE_ORDER);
    private final SortedMap<Integer, Map<String, Object>> types = new TreeMap<>();
    private final Set<String> typeNames = new TreeSet<>(String.CASE_INSENSITIVE_ORDER);
    private final Map<String, String> objectDescriptors = new HashMap<>();
    private 易支持库 library;

    public static void main(String[] args) {
        boolean list = args.length == 3 && args[0].equals("--list");
        boolean wrap = args.length >= 6 && args[0].equals("--wrap");
        if (!list && !wrap && (args.length != 2 || args[0].startsWith("--"))) {
            System.err.println("java -jar openeasy-scan.jar <library.jar> <manifest.json>");
            System.err.println("java -jar openeasy-scan.jar --list <source.jar> <package.Class>");
            System.err.println("java -jar openeasy-scan.jar --wrap <source.jar> <Wrapper.java> <id> <库名> '<package.Class#method(int,String)=命令名>' ...");
            System.exit(2);
        }
        try {
            if (list || wrap) {
                JarImports.run(args);
                return;
            }
            Path input = Path.of(args[0]).toRealPath();
            Path output = Path.of(args[1]);
            require(!Files.exists(output) || !Files.isSameFile(input, output), "输出路径与 JAR 相同");
            String manifest = Json.encode(new Scanner().scan(input)) + "\n";
            require(manifest.getBytes(StandardCharsets.UTF_8).length <= 8 * 1024 * 1024, "元数据超过 8 MiB");
            Files.writeString(output, manifest);
        } catch (Exception ex) {
            System.err.println("EDK: " + ex.getMessage());
            System.exit(1);
        }
    }

    static void require(boolean valid, String message) {
        if (!valid) throw new IllegalArgumentException(message);
    }

    static void readSymbols(Path input, java.util.function.Consumer<Elements> read) throws Exception {
        JavaCompiler compiler = ToolProvider.getSystemJavaCompiler();
        require(compiler != null, "请用 JDK 17 或以上版本运行扫描器");
        var diagnostics = new DiagnosticCollector<JavaFileObject>();
        try (var files = compiler.getStandardFileManager(diagnostics, Locale.ROOT, StandardCharsets.UTF_8)) {
            var api = Scanner.class.getProtectionDomain().getCodeSource().getLocation().toURI();
            files.setLocationFromPaths(StandardLocation.CLASS_PATH, List.of(Path.of(api), input));
            // 隔离插件、注解处理器搜索路径，避免被扫描的 JAR 在构建机执行代码。
            files.setLocationFromPaths(StandardLocation.ANNOTATION_PROCESSOR_PATH, List.of());
            var task = (JavacTask) compiler.getTask(null, files, diagnostics,
                    List.of("-proc:none", "-parameters"), null, List.of());
            read.accept(task.getElements());
            for (var diagnostic : diagnostics.getDiagnostics())
                require(diagnostic.getKind() != Diagnostic.Kind.ERROR, diagnostic.getMessage(Locale.ROOT));
        }
    }

    static TypeElement resolveClass(Elements elements, String binary) {
        TypeElement type = elements.getTypeElement(binary);
        if (type == null && binary.contains("$"))
            type = elements.getTypeElement(binary.replace('$', '.'));
        require(type != null && elements.getBinaryName(type).contentEquals(binary),
                "无法读取类 " + binary + "，请检查 class 版本与类名");
        return type;
    }

    private Map<String, Object> scan(Path input) throws Exception {
        var candidates = annotatedClasses(input);
        readSymbols(input, elements -> {
            // 先登记同一 JAR 内的类型，允许命令引用排序靠后的类型及嵌套类。
            var exports = new LinkedHashMap<String, TypeElement>();
            for (String binary : candidates) {
                TypeElement type = resolveClass(elements, binary);
                var object = type.getAnnotation(易类型.class);
                if (object != null) addType(object, type, binary);
                exports.put(binary, type);
            }
            exports.forEach((binary, type) -> addClass(type, binary, elements));
        });
        return manifest();
    }

    static void checkManifest(JarFile jar) throws IOException {
        var manifest = jar.getManifest();
        require(manifest == null || manifest.getMainAttributes().getValue("Class-Path") == null,
                "请将依赖单独交给打包工具，支持库 JAR 不接受 Class-Path");
    }

    private static Set<String> annotatedClasses(Path input) throws IOException {
        Set<String> result = new TreeSet<>();
        try (JarFile jar = new JarFile(input.toFile(), false)) {
            checkManifest(jar);
            var entries = jar.entries();
            while (entries.hasMoreElements()) {
                var entry = entries.nextElement();
                String path = entry.getName();
                if (!path.endsWith(".class") || path.startsWith("META-INF/")) continue;
                // 仅预筛注解包的 ASCII 前缀，其余内容（含中文、Kotlin 签名）交给 javac 解码。
                try (var bytes = jar.getInputStream(entry)) {
                    int limit = 16 * 1024 * 1024;
                    byte[] data = bytes.readNBytes(limit + 1);
                    require(data.length <= limit, "class 文件过大 " + path);
                    if (!new String(data, StandardCharsets.ISO_8859_1).contains("Lorg/alongscode/edk/"))
                        continue;
                }
                String binary = path.substring(0, path.length() - 6).replace('/', '.');
                require(SourceVersion.isName(binary) && binary.codePoints().allMatch(Character::isBmpCodePoint),
                        "类名无效 " + binary);
                require(result.add(binary), "重复的 class " + binary);
            }
        }
        return result;
    }

    static void publicType(TypeElement type, String binary) {
        require(binary.contains(".") && type.getQualifiedName().contentEquals(binary.replace('$', '.'))
                && binary.codePoints().allMatch(c -> Character.isLetterOrDigit(c) || c == '_' || c == '.' || c == '$'),
                "导出类型必须位于具名包，类名只允许字母、数字及下划线");
        for (Element owner = type; owner instanceof TypeElement; owner = owner.getEnclosingElement())
            require(owner.getModifiers().contains(Modifier.PUBLIC), "请公开类型及其外层类");
    }

    private void addType(易类型 object, TypeElement type, String binary) {
        publicType(type, binary);
        require(type.getKind() == ElementKind.CLASS && !type.getModifiers().contains(Modifier.ABSTRACT)
                && (!type.getNestingKind().isNested() || type.getModifiers().contains(Modifier.STATIC))
                && ElementFilter.constructorsIn(type.getEnclosedElements()).stream().anyMatch(c ->
                    c.getModifiers().contains(Modifier.PUBLIC) && c.getParameters().isEmpty()),
                binary + " 必须是可公开无参构造的类，嵌套类须为静态类");
        require(validName(object.name()) && typeNames.add(object.name()), "类型名无效或重复 " + object.name());
        require(object.slot() >= 0 && object.slot() < 65535 && !types.containsKey(object.slot()),
                "类型槽号无效或重复 " + object.slot());
        types.put(object.slot(), Map.of("slot", object.slot(), "name", object.name(),
                "owner", binary.replace('.', '/'), "description", object.description()));
        objectDescriptors.put(type.getQualifiedName().toString(), "L" + binary.replace('.', '/') + ";");
    }

    private record Export(int slot, String name, String description, String kind) {
        static Export of(ExecutableElement method) {
            var cmd = method.getAnnotation(易命令.class);
            var prop = method.getAnnotation(易属性.class);
            var event = method.getAnnotation(易事件.class);
            require((cmd == null ? 0 : 1) + (prop == null ? 0 : 1) + (event == null ? 0 : 1) <= 1,
                    "命令、属性和事件不能重复标注在同一个方法上");
            if (cmd != null) return new Export(cmd.slot(), cmd.name(), cmd.description(), "method");
            if (prop != null) return new Export(prop.slot(), prop.name(), prop.description(),
                    method.getReturnType().toString().equals("void") ? "set" : "get");
            if (event != null) return new Export(event.slot(), event.name(), event.description(), "event");
            return null;
        }
    }

    private void addClass(TypeElement type, String binary, Elements elements) {
        易支持库 declaration = type.getAnnotation(易支持库.class);
        if (declaration != null) {
            require(library == null, "一个 JAR 只能声明一次 @易支持库");
            library = declaration;
        }
        var object = type.getAnnotation(易类型.class);
        var members = new TreeSet<String>(String.CASE_INSENSITIVE_ORDER);
        var readers = new HashMap<String, String>();
        var writers = new HashMap<String, String>();
        for (var method : ElementFilter.methodsIn(type.getEnclosedElements())) {
            try {
                Export cmd = Export.of(method);
                if (cmd == null) continue;
                // Kotlin 的 companion object + @JvmStatic 同时生成外层静态和内层实例方法。
                if (cmd.kind().equals("method") && isCompanionCopy(type, method, cmd.slot())) continue;
                publicType(type, binary);
                boolean member = !method.getModifiers().contains(Modifier.STATIC);
                require(method.getModifiers().contains(Modifier.PUBLIC)
                        && !method.getModifiers().contains(Modifier.NATIVE),
                        "只允许公开的 Java 或 Kotlin 方法");
                require(member ? object != null : cmd.kind().equals("method"),
                        "实例方法须位于 @易类型，静态方法只允许 @易命令。Kotlin 全局命令请使用 @JvmStatic");
                String name = method.getSimpleName().toString();
                require(SourceVersion.isName(name) && name.codePoints().allMatch(c -> Character.isBmpCodePoint(c)
                        && (Character.isLetterOrDigit(c) || c == '_' || c == '$')),
                        "方法名无效");
                require(cmd.slot() >= 0 && cmd.slot() < 65535, "命令槽号超出范围");
                require(!commands.containsKey(cmd.slot()), "命令槽号重复 " + cmd.slot());
                boolean event = cmd.kind().equals("event");
                String display = event ? "监听" + cmd.name() : cmd.name();
                require(validName(cmd.name()) && (cmd.kind().equals("set") || (member ? members : names).add(display)),
                        "命令或属性名无效或重复 " + display);
                var item = command(cmd, method, binary.replace('.', '/'));
                var annotation = method.getAnnotation(易命令.class);
                if (annotation != null && annotation.fallible()) {
                    require(objectDescriptor(method.getReturnType().toString()) == null,
                            "可错误命令暂不支持返回对象或对象数组");
                    item.put("fallible", true);
                }
                if (member) {
                    item.put("type", object.slot());
                    item.put("kind", cmd.kind());
                    if (event) addEvent(item, method, elements);
                    if (cmd.kind().equals("get") || cmd.kind().equals("set")) {
                        boolean setter = cmd.kind().equals("set");
                        String value = accessorType(method, setter);
                        require((setter ? writers : readers).putIfAbsent(cmd.name(), value) == null,
                                "属性访问器重复 " + cmd.name());
                    }
                }
                if (!event) signature(item, method, "descriptor", "params");
                commands.put(cmd.slot(), item);
            } catch (IllegalArgumentException ex) {
                throw new IllegalArgumentException(binary + "." + method.getSimpleName() + " " + ex.getMessage());
            }
        }
        writers.forEach((name, value) -> require(value.equals(readers.get(name)),
                binary + "." + name + " 缺少同名读属性或读写类型不一致"));
    }

    private String accessorType(ExecutableElement method, boolean setter) {
        var args = method.getParameters().stream().filter(p -> p.getAnnotation(应用上下文.class) == null
                && p.getAnnotation(当前活动.class) == null).toList();
        require(args.size() == (setter ? 1 : 0), "读属性不接收参数，写属性只接收一个值");
        if (setter) {
            var arg = args.get(0).getAnnotation(易参数.class);
            require(arg == null || arg.defaultValue().equals("\u0000"), "属性值不能有默认值");
        }
        String value = descriptor((setter ? args.get(0).asType() : method.getReturnType()).toString());
        require(Set.of("I", "Z", "D", "Ljava/lang/String;", "[B").contains(value),
                "属性仅支持 int、boolean、double、String 和 byte[]");
        return value;
    }

    private void addEvent(Map<String, Object> item, ExecutableElement method, Elements elements) {
        require(method.getParameters().size() == 1 && method.getReturnType().toString().equals("void"),
                "事件必须是接收单个监听器的 void 方法");
        VariableElement listener = method.getParameters().get(0);
        require(listener.getAnnotation(当前活动.class) == null && listener.getAnnotation(应用上下文.class) == null
                && listener.getAnnotation(易参数.class) == null, "监听器参数由宿主绑定，不接受其他参数标记");
        if (!(listener.asType() instanceof DeclaredType dt) || !(dt.asElement() instanceof TypeElement callback)
                || !dt.getTypeArguments().isEmpty() || !elements.isFunctionalInterface(callback))
            throw new IllegalArgumentException("事件监听器必须是公开的单方法接口");
        String binary = elements.getBinaryName(callback).toString();
        publicType(callback, binary);
        var methods = ElementFilter.methodsIn(elements.getAllMembers(callback)).stream()
                .filter(m -> m.getModifiers().contains(Modifier.ABSTRACT)).toList();
        require(methods.size() == 1 && methods.get(0).getReturnType().toString().equals("void"),
                "监听器必须有且只有一个抽象方法，返回值为 void");
        var handler = methods.get(0);
        require(handler.getParameters().size() <= 12, "EDK 事件最多支持 12 个参数");
        for (var param : handler.getParameters()) {
            var arg = param.getAnnotation(易参数.class);
            require(param.getAnnotation(应用上下文.class) == null && param.getAnnotation(当前活动.class) == null
                    && (arg == null || arg.defaultValue().equals("\u0000")), "事件参数不允许注入或默认值");
            var type = param.asType().toString();
            require(Set.of("int", "boolean", "double", "java.lang.String").contains(type)
                    || objectDescriptors.containsKey(type),
                    "事件参数仅支持 int、boolean、double、String 和本库易类型");
        }
        item.put("descriptor", "(L" + binary.replace('.', '/') + ";)V");
        item.put("params", List.of(Map.of("name", "回调", "description", "", "inject", "")));
        signature(item, handler, "eventDescriptor", "eventParams");
    }

    private static boolean isCompanionCopy(TypeElement type, ExecutableElement method, int slot) {
        if (method.getModifiers().contains(Modifier.STATIC)
                || !(type.getEnclosingElement() instanceof TypeElement outer)) return false;
        return ElementFilter.methodsIn(outer.getEnclosedElements()).stream().anyMatch(peer -> {
            var exported = peer.getAnnotation(易命令.class);
            return exported != null && exported.slot() == slot && peer.getModifiers().contains(Modifier.STATIC)
                    && peer.getSimpleName().equals(method.getSimpleName()) && peer.asType().toString().equals(method.asType().toString());
        });
    }

    static boolean validName(String value) {
        return SourceVersion.isIdentifier(value) && value.codePoints().allMatch(c -> Character.isLetterOrDigit(c) || c == '_');
    }

    private Map<String, Object> manifest() {
        require(library != null, "找不到 @易支持库");
        require(library.id().matches("[A-Za-z_][A-Za-z0-9_]*"), "id 必须是 ASCII 标识符");
        require(library.guid().matches("[0-9A-Fa-f]{32}"), "guid 必须是 32 位十六进制");
        require(library.major() >= 1 && library.minor() >= 0, "版本号无效");
        require(!library.name().isBlank(), "库名不能为空");
        var permissions = new TreeSet<String>();
        for (String p : library.permissions()) {
            require(p.matches("[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+"), "权限名称无效 " + p);
            permissions.add(p);
        }
        require(!commands.isEmpty(), "请至少导出一个命令、属性或事件");
        require(commands.size() + 3 * types.size() <= 65535, "包含对象生命周期命令后槽号超出范围");
        int expected = 0;
        for (int slot : types.keySet()) {
            require(slot == expected, "类型槽号必须从 0 连续编号，缺少 " + expected);
            ++expected;
        }
        int[] events = new int[types.size()];
        expected = 0;
        for (var command : commands.values()) {
            require(command.get("slot").equals(expected), "命令槽号必须从 0 连续编号，缺少 " + expected);
            if ("event".equals(command.get("kind")))
                command.put("eventIndex", events[(int)command.get("type")]++);
            ++expected;
        }
        Map<String, Object> result = new TreeMap<>(Map.of("format", 1, "id", library.id(), "guid", library.guid().toLowerCase(Locale.ROOT),
                "name", library.name(), "major", library.major(), "minor", library.minor(),
                "author", library.author(), "description", library.description(),
                "permissions", permissions, "commands", commands.values()));
        if (!types.isEmpty()) result.put("types", types.values());
        return result;
    }

    private String objectDescriptor(String type) {
        if (!type.endsWith("[]")) return objectDescriptors.get(type);
        String item = objectDescriptors.get(type.substring(0, type.length() - 2));
        return item == null ? null : "[" + item;
    }

    static String scalarDescriptor(String type) {
        return switch (type) {
            case "void" -> "V";
            case "boolean" -> "Z";
            case "int" -> "I";
            case "long" -> "J";
            case "float" -> "F";
            case "double" -> "D";
            case "java.lang.String" -> "Ljava/lang/String;";
            case "byte[]" -> "[B";
            default -> null;
        };
    }

    private String descriptor(String type) {
        String scalar = scalarDescriptor(type);
        if (scalar != null) return scalar;
        String object = objectDescriptor(type);
        require(object != null, "不支持的类型 " + type);
        return object;
    }

    private static void validateDefault(String type, String value) {
        switch (type) {
            case "java.lang.String" -> {}
            case "boolean" -> require(value.equals("true") || value.equals("false"), "逻辑默认值应为 true 或 false");
            case "int", "long" -> {
                require(value.matches("-?[0-9]+"), "默认值应为十进制整数");
                try { Integer.parseInt(value); }
                catch (NumberFormatException ex) { throw new IllegalArgumentException("默认值超出 32 位整数范围"); }
            }
            default -> throw new IllegalArgumentException(type + " 不支持默认值");
        }
    }

    private static Map<String, Object> command(Export cmd, ExecutableElement method, String owner) {
        return new TreeMap<>(Map.of("slot", cmd.slot(), "name", cmd.name(),
                "description", cmd.description(), "owner", owner, "method", method.getSimpleName().toString(),
                "uiThread", method.getAnnotation(主线程.class) != null));
    }

    private void signature(Map<String, Object> item, ExecutableElement method,
                                  String descriptorKey, String paramsKey) {
        var params = new ArrayList<Map<String, String>>();
        var names = new TreeSet<String>(String.CASE_INSENSITIVE_ORDER);
        var signature = new StringBuilder("(");
        for (var param : method.getParameters()) {
            String type = param.asType().toString();
            var arg = param.getAnnotation(易参数.class);
            boolean context = param.getAnnotation(应用上下文.class) != null;
            boolean activity = param.getAnnotation(当前活动.class) != null;
            if (context || activity) {
                require(context != activity && arg == null, "宿主注入标记不能与其他参数标记并用");
                String expected = context ? "android.content.Context" : "android.app.Activity";
                require(type.equals(expected), "宿主参数类型应为 " + expected + "，当前为 " + type);
                signature.append("L").append(expected.replace('.', '/')).append(";");
                params.add(Map.of("name", "", "description", "", "inject", context ? "context" : "activity"));
            } else {
                // Kotlin 开启 -java-parameters 时，自动生成的属性写入参数名为 <set-?>。
                String name = arg != null ? arg.name() : "set".equals(item.get("kind")) ? "值"
                        : param.getSimpleName().toString();
                require(validName(name) && names.add(name), "参数名无效或重复 " + name);
                var info = new TreeMap<>(Map.of("name", name, "description", arg == null ? "" : arg.description(),
                        "inject", ""));
                if (arg != null && !arg.defaultValue().equals("\u0000")) {
                    validateDefault(type, arg.defaultValue());
                    info.put("default", arg.defaultValue());
                }
                params.add(info);
                signature.append(descriptor(type));
            }
        }
        signature.append(")").append(descriptor(method.getReturnType().toString()));
        item.put(descriptorKey, signature.toString());
        item.put(paramsKey, params);
    }
}
