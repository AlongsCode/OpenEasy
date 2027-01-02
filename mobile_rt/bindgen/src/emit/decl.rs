//! OpenEasy Chinese declaration stub emitter (`<name>.e.d.txt`).

use crate::model::BindingPackage;

/// Generates an authentic Chinese OpenEasy declaration stub (`.支持库声明`, `.类`, `.方法`, `.参数`).
pub fn emit_openeasy_declaration(pkg: &BindingPackage) -> String {
    let mut out = String::with_capacity(4096);
    let version = pkg.version.as_deref().unwrap_or("0.0.0");

    out.push_str(".版本 2\n");
    out.push_str(&format!(
        ".支持库声明 {}, \"{}\", \"{}\", \"{}\"\n",
        pkg.name,
        pkg.package_name,
        pkg.platform.display_cn(),
        version
    ));
    out.push_str("; 由 openeasy-bindgen 自动生成 — 零反射直调绑定声明（供易镜 IDE 补全与 openeasy-mobilec 类型检查）\n");
    out.push_str(&format!(
        "; 绑定包名: {} | 绑定对象: {}\n",
        pkg.binding_package, pkg.binding_object_name
    ));
    out.push_str(&format!("; 原始库路径: {}\n", pkg.source_path));

    for cls in &pkg.classes {
        out.push('\n');
        out.push_str(&format!(
            ".类 {}, \"{}\", {}",
            cls.name,
            cls.qualified_name,
            cls.kind.display_cn()
        ));
        if let Some(super_cls) = cls.super_class.as_deref() {
            out.push_str(&format!(", 继承={super_cls}"));
        }
        out.push('\n');

        for method in &cls.methods {
            let method_cn_name = if method.is_constructor {
                "创建"
            } else {
                method.name.as_str()
            };
            let ret_cn = method.return_type.to_openeasy();
            let mut flags = Vec::new();
            if method.is_constructor {
                flags.push("构造");
            } else if method.is_static {
                flags.push("静态");
            } else {
                flags.push("实例");
            }
            if method.is_async {
                flags.push("异步");
            }
            out.push_str(&format!(
                "    .方法 {}, {}, {}, \"{}\"\n",
                method_cn_name,
                ret_cn,
                flags.join("|"),
                method.direct_call_path
            ));
            for p in &method.params {
                let mut attrs = String::new();
                if p.optional {
                    attrs.push_str(", 可空");
                }
                if p.variadic {
                    attrs.push_str(", 变长");
                }
                out.push_str(&format!(
                    "        .参数 {}, {}{}\n",
                    p.name,
                    p.param_type.to_openeasy(),
                    attrs
                ));
            }
        }
    }

    out
}
