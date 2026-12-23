package org.alongscode.edk;

import java.lang.annotation.ElementType;
import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.lang.annotation.Target;

/** 自动向 android.content.Context 参数提供宿主的应用上下文。 */
@Retention(RetentionPolicy.CLASS)
@Target(ElementType.PARAMETER)
public @interface 应用上下文 {}
