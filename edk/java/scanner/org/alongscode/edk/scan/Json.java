package org.alongscode.edk.scan;

import java.util.*;

/** 清单只包含字符串、整数、布尔值、列表和对象。固定键顺序，使构建可重复。 */
final class Json {
    static String encode(Object value) {
        if (value instanceof String s) return quote(s);
        if (value instanceof Integer || value instanceof Boolean) return value.toString();
        if (value instanceof Collection<?> items) {
            var list = new StringJoiner(",", "[", "]");
            for (var item : items) list.add(encode(item));
            return list.toString();
        }
        if (value instanceof Map<?, ?> fields) {
            var object = new StringJoiner(",", "{", "}");
            new TreeMap<>(fields).forEach((k, v) -> object.add(quote((String) k) + ":" + encode(v)));
            return object.toString();
        }
        throw new IllegalArgumentException("未知元数据类型");
    }

    private static String quote(String value) {
        var out = new StringBuilder("\"");
        value.codePoints().forEach(c -> {
            if (c == 0 || (c >= 0xd800 && c <= 0xdfff)) throw new IllegalArgumentException("元数据字符串包含无效字符");
            if (c == '"' || c == '\\') out.append('\\').appendCodePoint(c);
            else if (c < 0x20) out.append(String.format("\\u%04x", c));
            else out.appendCodePoint(c);
        });
        return out.append('"').toString();
    }
}
