//! Integration tests for interactive form controls (`输入框`, `开关`, `滑块`),
//! list types (`文本列表`, `整数列表`), and dynamic `循环渲染` code generation.

mod common;

use std::fs;

use openeasy_mobilec::span::Target;
use openeasy_mobilec::{check_source, compile_input, compile_source, ResolvedInput};

use common::{assert_strict_arkts_hygiene, load_real_spec, temp_test_dir};

#[test]
fn form_controls_input_switch_slider_emit_exact_kotlin_and_arkts() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
.移动程序 表单工作台, com.openeasy.mobile.forms

@状态 用户名, 文本型, “”
@状态 开启提醒, 逻辑型, 真
@状态 目标阈值, 小数型, 42.5

.子程序 更新用户名
    .参数 新文本, 文本型
    用户名 ＝ 新文本

.子程序 切换提醒
    .参数 已打开, 逻辑型
    开启提醒 ＝ 已打开

.子程序 更新阈值
    .参数 新数值, 小数型
    目标阈值 ＝ 新数值

@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        输入框 (
            内容 ＝ 用户名,
            变更回调 ＝ 更新用户名,
            标签 ＝ “账户名称”,
            占位提示 ＝ “请输入用户名”,
            密码模式 ＝ 假
        )
        开关 (
            已开启 ＝ 开启提醒,
            切换回调 ＝ 切换提醒,
            标签 ＝ “每日体态提醒”,
            副标题 ＝ “每晚 20:00 推送拉伸计划”
        )
        滑块 (
            当前值 ＝ 目标阈值,
            变更回调 ＝ 更新阈值,
            最小值 ＝ 0.0,
            最大值 ＝ 100.0,
            标签 ＝ “告警阈值”,
            单位 ＝ “°”
        )
    结束滚动区域
@结束页面
"#;

    let kt = compile_source(src, Target::Android, &spec, "forms.ez").expect("kt forms");
    assert!(!kt.contains("Color(0x"));
    assert!(kt.contains("E输入框("));
    assert!(kt.contains("内容 = state.用户名,"));
    assert!(kt.contains("变更回调 = { v -> state.更新用户名(v) },"));
    assert!(kt.contains("标签 = \"账户名称\","));
    assert!(kt.contains("占位提示 = \"请输入用户名\","));
    assert!(kt.contains("密码模式 = false,"));
    assert!(kt.contains("E开关("));
    assert!(kt.contains("已开启 = state.开启提醒,"));
    assert!(kt.contains("切换回调 = { v -> state.切换提醒(v) },"));
    assert!(kt.contains("副标题 = \"每晚 20:00 推送拉伸计划\","));
    assert!(kt.contains("E滑块("));
    assert!(kt.contains("当前值 = (state.目标阈值).toFloat(),"));
    assert!(kt.contains("变更回调 = { v -> state.更新阈值(v) },"));
    assert!(kt.contains("最小值 = (0.0).toFloat(),"));
    assert!(kt.contains("最大值 = (100.0).toFloat(),"));
    assert!(kt.contains("单位 = \"°\","));

    let ets = compile_source(src, Target::Harmony, &spec, "forms.ez").expect("ets forms");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("  E输入框,"));
    assert!(ets.contains("  E开关,"));
    assert!(ets.contains("  E滑块,"));
    assert!(ets.contains("E输入框({"));
    assert!(ets.contains("变更回调: (v: string): void => { this.更新用户名(v); },"));
    assert!(ets.contains("E开关({"));
    assert!(ets.contains("切换回调: (v: boolean): void => { this.切换提醒(v); },"));
    assert!(ets.contains("E滑块({"));
    assert!(ets.contains("变更回调: (v: number): void => { this.更新阈值(v); },"));
}

#[test]
fn form_controls_work_inside_canonical_easy_ui_ez() {
    let spec = load_real_spec();
    let tmp = temp_test_dir("uiez_forms");
    fs::create_dir_all(tmp.join("src")).expect("mkdir src");

    let eproj_path = tmp.join("FormsUiEz.eproj");
    fs::write(
        &eproj_path,
        r#"{
          "standard": "easy",
          "name": "UI表单工程",
          "target": "MobileApp",
          "sourceDir": "src",
          "entry": { "source": "src/主页面.win.ez", "ui": "src/主页面.ui.ez" }
        }"#,
    )
    .expect("write eproj");

    fs::write(
        tmp.join("src/主页面.win.ez"),
        r#"
.版本 2
@状态 密码, 文本型, “”
@状态 自动同步, 逻辑型, 假
@状态 灵敏度, 整数型, 50
.子程序 改密码
    .参数 值, 文本型
    密码 ＝ 值
.子程序 改同步
    .参数 开, 逻辑型
    自动同步 ＝ 开
.子程序 改灵敏度
    .参数 值, 整数型
    灵敏度 ＝ 值
"#,
    )
    .expect("write win.ez");

    fs::write(
        tmp.join("src/主页面.ui.ez"),
        r#"
@后端: mobile
页面 主页面 {
    滚动区域 容器 {
        输入框 密码框 {
            内容: 密码
            变更回调: 改密码
            标签: "登录密码"
            占位提示: "请输入密码"
            密码模式: 真
        }
        开关 同步开关 {
            已开启: 自动同步
            切换回调: 改同步
            标签: "自动云同步"
        }
        滑块 灵敏度条 {
            当前值: 灵敏度
            变更回调: 改灵敏度
            最小值: 0
            最大值: 100
            标签: "传感器灵敏度"
            单位: "%"
        }
    }
}
"#,
    )
    .expect("write ui.ez");

    let resolved = ResolvedInput::load(&eproj_path).expect("load");
    let kt = compile_input(&resolved, Target::Android, &spec).expect("kt");
    assert!(kt.contains("密码模式 = true,"));
    // Slider callback taking `整数型` gets safe `.toInt()` coercion
    assert!(kt.contains("变更回调 = { v -> state.改灵敏度(v.toInt()) },"));

    let ets = compile_input(&resolved, Target::Harmony, &spec).expect("ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("密码模式: true,"));
    assert!(ets.contains("变更回调: (v: number): void => { this.改灵敏度(v); },"));

    let _ = fs::remove_dir_all(&tmp);
}

#[test]
fn string_list_and_int_list_states_locals_literals_and_reassignment() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 待办列表, 文本列表, ["靠墙站立", "收下巴激活"]
@状态 历史分值, 整数列表, [88, 92, 95]
@状态 空标签, 文本列表, 空列表

.子程序 重置列表
    .局部变量 临时文本, 文本列表, ["甲", "乙"]
    .局部变量 临时整数, 整数列表
    待办列表 ＝ ["核心稳定"]
    空标签 ＝ 空列表
    历史分值 ＝ [90, 96]
"#;

    let kt = compile_source(src, Target::Android, &spec, "lists.ez").expect("kt lists");
    assert!(kt.contains("import androidx.compose.runtime.mutableStateListOf"));
    assert!(kt.contains("val 待办列表 = mutableStateListOf<String>(\"靠墙站立\", \"收下巴激活\")"));
    assert!(kt.contains("val 历史分值 = mutableStateListOf<Int>(88, 92, 95)"));
    assert!(kt.contains("val 空标签 = mutableStateListOf<String>()"));
    assert!(kt.contains("var 临时文本: MutableList<String> = mutableListOf(\"甲\", \"乙\")"));
    assert!(kt.contains("var 临时整数: MutableList<Int> = mutableListOf<Int>()"));
    assert!(kt.contains("待办列表.clear()"));
    assert!(kt.contains("待办列表.addAll(listOf(\"核心稳定\"))"));
    assert!(kt.contains("空标签.clear()"));
    assert!(kt.contains("历史分值.addAll(listOf(90, 96))"));

    let ets = compile_source(src, Target::Harmony, &spec, "lists.ez").expect("ets lists");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("@State 待办列表: string[] = ['靠墙站立', '收下巴激活'];"));
    assert!(ets.contains("@State 历史分值: number[] = [88, 92, 95];"));
    assert!(ets.contains("@State 空标签: string[] = [];"));
    assert!(ets.contains("let 临时文本: string[] = ['甲', '乙'];"));
    assert!(ets.contains("let 临时整数: number[] = [];"));
    assert!(ets.contains("this.待办列表 = ['核心稳定'];"));
    assert!(ets.contains("this.空标签 = [];"));
}

#[test]
fn for_each_rendering_binds_local_item_in_kotlin_and_arkts() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 待办列表, 文本列表, ["肩胛复位", "胸肌拉伸"]
@状态 得分记录, 整数列表, [85, 92]
@状态 选中项, 文本型, “”

.子程序 选择条目
    .参数 名称, 文本型
    选中项 ＝ 名称

@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 10)
        循环渲染 (列表 ＝ 待办列表, 项名 ＝ “条目”)
            毛玻璃卡片 (圆角 ＝ 18, 内边距 ＝ 12)
                文本 (内容 ＝ 条目, 样式 ＝ “副标题”)
                胶囊标签 (文字 ＝ 条目, 高亮 ＝ 条目 ＝ 选中项, 点击 ＝ 选择条目 (条目))
            结束毛玻璃卡片
        结束循环渲染
        循环渲染 (列表 ＝ 得分记录, 项名 ＝ “分值”)
            文本 (内容 ＝ 分值, 样式 ＝ “数字”)
        结束循环渲染
    结束滚动区域
@结束页面
"#;

    let kt = compile_source(src, Target::Android, &spec, "foreach.ez").expect("kt foreach");
    assert!(kt.contains("for (条目 in state.待办列表) {"));
    assert!(kt.contains("Text(text = 条目,"));
    assert!(!kt.contains("state.条目"));
    assert!(kt.contains("onClick = { state.选择条目(条目) }"));
    assert!(kt.contains("for (分值 in state.得分记录) {"));
    assert!(kt.contains("Text(text = (分值).toString(),"));

    let ets = compile_source(src, Target::Harmony, &spec, "foreach.ez").expect("ets foreach");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("ForEach(this.待办列表, (条目: string, _oeIdx: number) => {"));
    assert!(ets.contains("Text(条目)"));
    assert!(!ets.contains("this.条目"));
    assert!(ets.contains("点击回调: (): void => { this.选择条目(条目); }"));
    assert!(ets.contains("}, (条目: string, _oeIdx: number): string => `${_oeIdx}_${条目}`)"));
    assert!(ets.contains("ForEach(this.得分记录, (分值: number, _oeIdx: number) => {"));
    assert!(ets.contains("Text(String(分值))"));
}

#[test]
fn nested_for_each_rendering_avoids_index_shadowing_in_arkts() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 分类列表, 文本列表, ["上午", "下午"]
@状态 动作列表, 文本列表, ["收下巴", "靠墙天使"]

@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        循环渲染 (列表 ＝ 分类列表, 项名 ＝ “分类”)
            纵向布局 (间距 ＝ 6)
                文本 (内容 ＝ 分类, 样式 ＝ “副标题”)
                循环渲染 (列表 ＝ 动作列表, 项名 ＝ “动作”)
                    文本 (内容 ＝ 分类 + “ - ” + 动作, 样式 ＝ “正文”)
                结束循环渲染
            结束纵向布局
        结束循环渲染
    结束滚动区域
@结束页面
"#;
    let kt = compile_source(src, Target::Android, &spec, "nested_for.ez").expect("kt");
    assert!(kt.contains("for (分类 in state.分类列表) {"));
    assert!(kt.contains("for (动作 in state.动作列表) {"));
    assert!(kt.contains("分类 + \" - \" + 动作"));

    let ets = compile_source(src, Target::Harmony, &spec, "nested_for.ez").expect("ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("(分类: string, _oeIdx: number) => {"));
    assert!(ets.contains("(动作: string, _oeIdx1: number) => {"));
    assert!(ets.contains("`${_oeIdx1}_${动作}`"));
    assert!(ets.contains("`${_oeIdx}_${分类}`"));
}

#[test]
fn list_only_state_app_omits_unused_kotlin_state_delegates() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 标签列表, 文本列表, 空列表
@页面 主页面
    循环渲染 (列表 ＝ 标签列表, 项名 ＝ “项”)
        文本 (内容 ＝ 项)
    结束循环渲染
@结束页面
"#;
    let kt = compile_source(src, Target::Android, &spec, "list_only.ez").expect("kt");
    assert!(kt.contains("import androidx.compose.runtime.mutableStateListOf"));
    assert!(!kt.contains("import androidx.compose.runtime.getValue"));
    assert!(!kt.contains("import androidx.compose.runtime.setValue"));
}

#[test]
fn checker_validates_form_callbacks_and_loop_render_missing_list() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 文字, 文本型, “”
@状态 开, 逻辑型, 假
@状态 值, 小数型, 10.0

@页面 主页面
    输入框 (内容 ＝ 文字, 变更回调 ＝ 缺失输入回调)
    开关 (已开启 ＝ 开, 切换回调 ＝ 缺失开关回调)
    滑块 (当前值 ＝ 值, 变更回调 ＝ 缺失滑块回调)
    循环渲染 (项名 ＝ “项”)
        文本 (内容 ＝ 项)
    结束循环渲染
@结束页面
"#;
    let errs = check_source(src, Target::Android, &spec).unwrap_err();
    assert_eq!(errs.len(), 4);
    assert!(errs[0].message.contains("缺失输入回调"));
    assert!(errs[1].message.contains("缺失开关回调"));
    assert!(errs[2].message.contains("缺失滑块回调"));
    assert!(errs[3].message.contains("循环渲染"));
}
