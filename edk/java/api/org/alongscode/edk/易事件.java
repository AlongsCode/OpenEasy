package org.alongscode.edk;

import java.lang.annotation.ElementType;
import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.lang.annotation.Target;

/** 标注接收单方法监听接口的实例方法。监听器返回 void，传入 null 时注销监听。 */
@Retention(RetentionPolicy.CLASS)
@Target(ElementType.METHOD)
public @interface 易事件 {
    int slot();
    String name();
    String description() default "";
}
