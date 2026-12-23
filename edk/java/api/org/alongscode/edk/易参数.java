package org.alongscode.edk;

import java.lang.annotation.ElementType;
import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.lang.annotation.Target;

/** 给易语言调用方显示的参数信息。省略 defaultValue 时参数必填，显式空串是有效的文本默认值。 */
@Retention(RetentionPolicy.CLASS)
@Target(ElementType.PARAMETER)
public @interface 易参数 {
    String name();
    String description() default "";
    String defaultValue() default "\u0000";
}
