package org.alongscode.edk;

import java.lang.annotation.ElementType;
import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.lang.annotation.Target;

/** 该命令需要在 Android 的主线程上执行。 */
@Retention(RetentionPolicy.CLASS)
@Target(ElementType.METHOD)
public @interface 主线程 {}
