package org.alongscode.edk;

import java.lang.annotation.ElementType;
import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.lang.annotation.Target;

/** 每个 JAR 声明一次。id 为文件名，guid 是发布后不变的 32 位十六进制库标识。 */
@Retention(RetentionPolicy.CLASS)
@Target(ElementType.TYPE)
public @interface 易支持库 {
    String id();
    String guid();
    String name();
    int major() default 1;
    int minor() default 0;
    String author() default "";
    String description() default "";
    String[] permissions() default {};
}
