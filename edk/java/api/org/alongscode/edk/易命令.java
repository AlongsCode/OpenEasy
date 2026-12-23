package org.alongscode.edk;

import java.lang.annotation.ElementType;
import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.lang.annotation.Target;

/** 导出公开静态方法或易类型的实例方法。所有命令、属性读写器和事件共用一组从 0 连续编号的槽。 */
@Retention(RetentionPolicy.CLASS)
@Target(ElementType.METHOD)
public @interface 易命令 {
    int slot();
    String name();
    String description() default "";
    /** 将抛出的 Java 异常作为易语言错误传给 .尝试 / @可错误。 */
    boolean fallible() default false;
}
