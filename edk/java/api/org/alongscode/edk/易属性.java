package org.alongscode.edk;

import java.lang.annotation.ElementType;
import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.lang.annotation.Target;

/** 无参实例方法读属性，单参 void 实例方法写同名属性。两者须用不同的命令槽，可只提供读属性。 */
@Retention(RetentionPolicy.CLASS)
@Target(ElementType.METHOD)
public @interface 易属性 {
    int slot();
    String name();
    String description() default "";
}
