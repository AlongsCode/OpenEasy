package org.alongscode.edk;

import java.lang.annotation.ElementType;
import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.lang.annotation.Target;

/** 自动向 android.app.Activity 参数提供当前活动。仅在调用期间使用。 */
@Retention(RetentionPolicy.CLASS)
@Target(ElementType.PARAMETER)
public @interface 当前活动 {}
