package org.alongscode.edk;

import java.lang.annotation.ElementType;
import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.lang.annotation.Target;

/** 导出有公开无参构造器的实例类型。类型槽从 0 连续编号，与命令槽独立。 */
@Retention(RetentionPolicy.CLASS)
@Target(ElementType.TYPE)
public @interface 易类型 {
    int slot();
    String name();
    String description() default "";
}
