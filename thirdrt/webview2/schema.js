// Modular class-based webview2 support library metadata (v4).
const fs = require('fs');
const path = require('path');
const DT = { text: 0x80000004, bool: 0x80000002, int: 0x80000301, double: 0x80000601, intptr: 2147486209 };
const NONE = 0;
// event arg type = local type index + 1. TYPES[0] is the component; class types follow.
const CLS = { Browser: 2, Request: 3, Response: 4, Frame: 5, Filter: 6, Download: 7, ScriptDialog: 8, Permission: 9, Auth: 10, Cert: 11, NewWindow: 12, MenuRequest: 13, ClientCertRequest: 14, CookieManager: 15, Automation: 16, BrowserConfig: 17, AdvancedController: 18, FormFill: 19, DeveloperDOM: 20, WebMap: 21, WebList: 22, UserProfile: 23, PrintSettings: 24, SaveAsRequest: 25, AppUI: 26, EnvTemplate: 27, Locator: 28 };

const COMMON_PROPS = [
  { name: '左边', english: 'left', kind: 1001, state: 57344 },
  { name: '顶边', english: 'top', kind: 1001, state: 57344 },
  { name: '宽度', english: 'width', kind: 1001, state: 57344 },
  { name: '高度', english: 'height', kind: 1001, state: 57344 },
  { name: '标记', english: 'tag', kind: 1005, state: 57344 },
  { name: '可视', english: 'visible', kind: 1003, state: 57344 },
  { name: '禁止', english: 'disable', kind: 1003, state: 57344 },
  { name: '鼠标指针', english: 'MousePointer', kind: 1011, state: 57344 },
].map((p, i) => ({ index: i, explain: '', pick_strings: [], ...p }));
function extraProp(name, english, kind, explain, pick_strings) { return { name, english, kind, explain: explain || '', state: 32768, pick_strings: pick_strings || [] }; }
const PROPS = [
  ...COMMON_PROPS,
  ...[
    extraProp('地址', 'url', 1005, '浏览器当前地址；设计期修改后自动预览'),
    extraProp('缩放百分比', 'zoom', 1001, '页面缩放百分比，100 为原始大小（25-500）'),
    extraProp('静音', 'muted', 1003, '是否静音页面音频'),
    extraProp('允许右键菜单', 'context-menu', 1003, '是否允许浏览器默认右键菜单'),
    extraProp('允许开发者工具', 'devtools', 1003, '是否允许开发者工具'),
    extraProp('允许缩放', 'zoom-control', 1003, '是否允许用户缩放页面'),
    extraProp('显示状态栏', 'status-bar', 1003, '是否显示浏览器状态栏'),
    extraProp('新窗口模式', 'new-window-mode', 1007, '网页请求打开新窗口时的处理方式', ['当前窗口打开', '系统浏览器打开', '阻止']),
    extraProp('下载目录', 'download-dir', 1005, '自动保存下载文件的目录；留空使用默认行为'),
    extraProp('允许脚本弹窗', 'script-dialogs', 1003, '是否允许 alert/confirm/prompt 对话框'),
  ].map((p, i) => ({ ...p, index: 8 + i })),
];

function ev(name, group, explain, args, extra) { return { name, group, explain, args, ...(extra || {}) }; }
const B = CLS.Browser, RQ = CLS.Request, RS = CLS.Response, FR = CLS.Frame, FL = CLS.Filter;
const DL = CLS.Download, SD = CLS.ScriptDialog, PM = CLS.Permission, AU = CLS.Auth, CE = CLS.Cert, NW = CLS.NewWindow, MR = CLS.MenuRequest, CC = CLS.ClientCertRequest, SR = CLS.SaveAsRequest;
const EVENTS = [
  // ---- existing 21 events (indices 0..20 kept stable) ----
  ev('浏览器创建完毕', '生命周期', '浏览器控制器创建完成', [{ name: '浏览器', type: B }]),
  ev('浏览器即将导航', '导航', '即将导航，可调用 请求.取消 / 请求.重定向', [{ name: '浏览器', type: B }, { name: '框架', type: FR }, { name: '请求', type: RQ }]),
  ev('浏览器导航完成', '导航', '导航完成', [{ name: '浏览器', type: B }, { name: '框架', type: FR }, { name: '请求', type: RQ }, { name: '是否成功', type: DT.bool }, { name: '错误码', type: DT.int }, { name: 'HTTP状态码', type: DT.int }]),
  ev('浏览器内容加载完成', '导航', 'DOMContentLoaded 触发', [{ name: '浏览器', type: B }, { name: '框架', type: FR }]),
  ev('浏览器地址改变', '导航', '页面地址改变', [{ name: '浏览器', type: B }, { name: '框架', type: FR }, { name: '地址', type: DT.text }]),
  ev('浏览器标题改变', '显示状态', '页面标题改变', [{ name: '浏览器', type: B }, { name: '标题', type: DT.text }]),
  ev('浏览器新窗口请求', '窗口', '网页请求打开新窗口，可操作 新窗口请求 对象决定处理方式', [{ name: '浏览器', type: B }, { name: '新窗口请求', type: NW }]),
  ev('消息接收', '消息', '网页通过 chrome.webview.postMessage 发送消息', [{ name: '浏览器', type: B }, { name: '消息', type: DT.text }]),
  ev('脚本执行完成', '脚本', '执行脚本任务完成', [{ name: '浏览器', type: B }, { name: '任务ID', type: DT.int }, { name: '结果', type: DT.text }, { name: '是否成功', type: DT.bool }]),
  ev('浏览器进程异常', '生命周期', '渲染进程异常退出', [{ name: '浏览器', type: B }, { name: '失败类型', type: DT.int }, { name: '原因', type: DT.int }, { name: '退出码', type: DT.int }, { name: '描述', type: DT.text }]),
  ev('浏览器全屏改变', '显示状态', '页面全屏状态改变', [{ name: '浏览器', type: B }, { name: '是否全屏', type: DT.bool }]),
  ev('下载开始', '下载', '下载开始（兼容事件，路径和地址）', [{ name: '浏览器', type: B }, { name: '文件路径', type: DT.text }, { name: '地址', type: DT.text }]),
  ev('下载完成', '下载', '下载完成或中断，可通过 下载 对象读取完整信息', [{ name: '浏览器', type: B }, { name: '下载', type: DL }, { name: '成功', type: DT.bool }]),
  ev('浏览器截图完成', '任务', '截图完成', [{ name: '浏览器', type: B }, { name: '文件路径', type: DT.text }, { name: '是否成功', type: DT.bool }]),
  ev('浏览器PDF完成', '任务', '打印为 PDF 完成', [{ name: '浏览器', type: B }, { name: '文件路径', type: DT.text }, { name: '是否成功', type: DT.bool }]),
  ev('CDP结果', '调试', 'CDP 执行结果', [{ name: '浏览器', type: B }, { name: '任务ID', type: DT.int }, { name: '结果', type: DT.text }, { name: '是否成功', type: DT.bool }]),
  ev('浏览器窗口关闭请求', '窗口', '页面请求关闭窗口', [{ name: '浏览器', type: B }]),
  ev('浏览器权限请求', '权限', '页面请求权限（兼容事件，使用 权限请求 事件对象化处理）', [{ name: '浏览器', type: B }, { name: '权限类型', type: DT.text }, { name: '地址', type: DT.text }]),
  ev('浏览器即将加载资源', '资源', '匹配拦截规则的资源请求发出前触发，可修改请求、取消或设置自定义响应', [{ name: '浏览器', type: B }, { name: '框架', type: FR }, { name: '请求', type: RQ }]),
  ev('浏览器响应资源', '资源', '匹配拦截规则的资源收到响应时触发，可读取响应体', [{ name: '浏览器', type: B }, { name: '框架', type: FR }, { name: '请求', type: RQ }, { name: '响应', type: RS }]),
  ev('浏览器获取资源过滤器', '资源', '匹配拦截规则的资源可在此设置自定义响应', [{ name: '浏览器', type: B }, { name: '框架', type: FR }, { name: '请求', type: RQ }, { name: '响应', type: RS }, { name: '过滤器', type: FL }]),

  // ---- phase 1: lifecycle / navigation / display / focus / frame ----
  ev('浏览器即将关闭', '生命周期', '浏览器即将销毁关闭', [{ name: '浏览器', type: B }]),
  ev('浏览器进程退出', '生命周期', '浏览器进程退出', [{ name: '浏览器', type: B }, { name: '退出类型', type: DT.int }, { name: '进程ID', type: DT.int }]),
  ev('浏览器版本更新', '生命周期', '检测到新的 WebView2 运行时版本', [{ name: '浏览器', type: B }, { name: '版本', type: DT.text }]),
  ev('浏览器内容开始加载', '导航', '页面内容开始加载（ContentLoading）', [{ name: '浏览器', type: B }, { name: '框架', type: FR }]),
  ev('浏览器历史改变', '导航', '浏览器历史状态改变', [{ name: '浏览器', type: B }]),
  ev('浏览器载入状态改变', '导航', '载入状态、能否后退/前进改变', [{ name: '浏览器', type: B }, { name: '是否加载中', type: DT.bool }, { name: '能否后退', type: DT.bool }, { name: '能否前进', type: DT.bool }]),
  ev('浏览器载入错误', '导航', '导航失败', [{ name: '浏览器', type: B }, { name: '框架', type: FR }, { name: '错误码', type: DT.int }, { name: '失败地址', type: DT.text }, { name: '错误文本', type: DT.text }]),
  ev('浏览器状态栏改变', '显示状态', '状态栏文本改变', [{ name: '浏览器', type: B }, { name: '文本', type: DT.text }]),
  ev('浏览器图标改变', '显示状态', '网页图标地址改变', [{ name: '浏览器', type: B }, { name: '地址', type: DT.text }]),
  ev('浏览器音频播放改变', '显示状态', '页面音频播放状态改变', [{ name: '浏览器', type: B }, { name: '是否播放', type: DT.bool }]),
  ev('浏览器静音改变', '显示状态', '浏览器静音状态改变', [{ name: '浏览器', type: B }, { name: '是否静音', type: DT.bool }]),
  ev('浏览器获得焦点', '输入', '浏览器获得焦点', [{ name: '浏览器', type: B }]),
  ev('浏览器失去焦点', '输入', '浏览器失去焦点', [{ name: '浏览器', type: B }]),
  ev('浏览器焦点移动', '输入', '浏览器请求移动焦点', [{ name: '浏览器', type: B }, { name: '原因', type: DT.int }]),
  ev('浏览器按键按下', '输入', '浏览器收到加速键', [{ name: '浏览器', type: B }, { name: '按键值', type: DT.int }, { name: '事件类型', type: DT.int }, { name: '附加参数', type: DT.int }]),
  ev('框架创建', '框架', '子框架创建', [{ name: '浏览器', type: B }, { name: '框架', type: FR }]),
  ev('框架销毁', '框架', '子框架销毁', [{ name: '浏览器', type: B }, { name: '框架', type: FR }]),
  ev('框架即将导航', '框架', '子框架即将导航，可调用 请求.取消 / 请求.重定向', [{ name: '浏览器', type: B }, { name: '框架', type: FR }, { name: '请求', type: RQ }]),
  ev('框架导航完成', '框架', '子框架导航完成', [{ name: '浏览器', type: B }, { name: '框架', type: FR }, { name: '请求', type: RQ }, { name: '是否成功', type: DT.bool }, { name: '错误码', type: DT.int }]),
  ev('框架内容加载完成', '框架', '子框架 DOMContentLoaded', [{ name: '浏览器', type: B }, { name: '框架', type: FR }]),
  ev('框架消息接收', '框架', '子框架 WebMessageReceived', [{ name: '浏览器', type: B }, { name: '框架', type: FR }, { name: '消息', type: DT.text }]),

  // ---- phase 2: download / dialogs / permission / auth / cert ----
  ev('下载即将开始', '下载', '下载开始前，可调用 下载.置保存路径 / 下载.取消', [{ name: '浏览器', type: B }, { name: '下载', type: DL }]),
  ev('下载状态改变', '下载', '下载状态、进度或可继续状态改变', [{ name: '浏览器', type: B }, { name: '下载', type: DL }]),
  ev('脚本对话框打开', '对话框', '页面 alert/confirm/prompt 对话框，可接受/取消/置结果文本', [{ name: '浏览器', type: B }, { name: '脚本对话框', type: SD }]),
  ev('权限请求', '权限', '页面请求权限，可调用 权限请求.允许/拒绝/置状态', [{ name: '浏览器', type: B }, { name: '权限请求', type: PM }]),
  ev('认证请求', '认证', 'HTTP Basic 认证请求，可设置账号密码或取消', [{ name: '浏览器', type: B }, { name: '认证请求', type: AU }]),
  ev('证书错误', '证书', '服务端证书错误，可调用 证书错误.继续/取消', [{ name: '浏览器', type: B }, { name: '证书错误', type: CE }]),

  // ---- phase 3: context menu / cdp / console / script error / client cert ----
  ev('菜单请求', '菜单', '右键菜单请求，可读取菜单目标和菜单项，可调用 菜单请求.阻止默认 抑制默认菜单', [{ name: '浏览器', type: B }, { name: '菜单请求', type: MR }]),
  ev('客户端证书请求', '证书', 'TLS 客户端证书请求，可调用 客户端证书请求.选择证书/取消', [{ name: '浏览器', type: B }, { name: '客户端证书请求', type: CC }]),
  ev('CDP事件', '调试', '自定义 CDP 事件订阅收到的事件参数', [{ name: '浏览器', type: B }, { name: '事件名', type: DT.text }, { name: '参数JSON', type: DT.text }]),
  ev('控制台消息', '调试', '页面 console 输出（基于 CDP Runtime.consoleAPICalled）', [{ name: '浏览器', type: B }, { name: '级别', type: DT.text }, { name: '消息', type: DT.text }, { name: '来源', type: DT.text }, { name: '行号', type: DT.int }]),
  ev('脚本异常', '脚本', '页面未捕获脚本异常（基于 CDP Runtime.exceptionThrown）', [{ name: '浏览器', type: B }, { name: '消息', type: DT.text }, { name: '来源', type: DT.text }, { name: '行号', type: DT.int }]),

  // ---- phase 4: CDP WebSocket / network events ----
  ev('WebSocket创建', '网络', '页面创建 WebSocket', [{ name: '浏览器', type: B }, { name: '请求ID', type: DT.text }, { name: '地址', type: DT.text }]),
  ev('WebSocket帧发送', '网络', '页面发送 WebSocket 帧', [{ name: '浏览器', type: B }, { name: '请求ID', type: DT.text }, { name: '数据类型', type: DT.text }, { name: '数据', type: DT.text }]),
  ev('WebSocket帧接收', '网络', '页面接收 WebSocket 帧', [{ name: '浏览器', type: B }, { name: '请求ID', type: DT.text }, { name: '数据类型', type: DT.text }, { name: '数据', type: DT.text }]),
  ev('WebSocket关闭', '网络', '页面 WebSocket 关闭', [{ name: '浏览器', type: B }, { name: '请求ID', type: DT.text }]),
  ev('网络重定向', '网络', '网络请求发生重定向（基于 CDP Network.requestWillBeSent）', [{ name: '浏览器', type: B }, { name: '请求ID', type: DT.text }, { name: '原地址', type: DT.text }, { name: '新地址', type: DT.text }, { name: '状态码', type: DT.int }]),
  ev('网络加载完成', '网络', '网络请求加载完成（基于 CDP Network.loadingFinished）', [{ name: '浏览器', type: B }, { name: '请求ID', type: DT.text }, { name: '已编码长度', type: DT.text }]),
  ev('网络加载失败', '网络', '网络请求加载失败（基于 CDP Network.loadingFailed）', [{ name: '浏览器', type: B }, { name: '请求ID', type: DT.text }, { name: '错误文本', type: DT.text }, { name: '是否取消', type: DT.bool }]),
  // ---- v4.8: zoom changed ----
  ev('浏览器缩放改变', '显示状态', '浏览器页面缩放比例改变', [{ name: '浏览器', type: B }, { name: '缩放百分比', type: DT.int }]),
  ev('浏览器查找改变', '调试', '页内查找的匹配数量或当前匹配索引改变', [{ name: '浏览器', type: B }, { name: '匹配数量', type: DT.int }, { name: '当前索引', type: DT.int }]),
  // ---- v4.9: modern events / SaveAsUI ----
  ev('通知接收', '权限', '页面发送 Web Notification 通知（基于 NotificationReceived）', [{ name: '浏览器', type: B }, { name: '来源', type: DT.text }, { name: '标题', type: DT.text }, { name: '内容', type: DT.text }, { name: '标签', type: DT.text }, { name: '是否静音', type: DT.bool }]),
  ev('外部协议启动', '导航', '页面请求启动外部协议（基于 LaunchingExternalUriScheme）', [{ name: '浏览器', type: B }, { name: '地址', type: DT.text }, { name: '来源', type: DT.text }, { name: '是否用户发起', type: DT.bool }]),
  ev('屏幕捕获开始', '权限', '页面开始屏幕捕获（基于 ScreenCaptureStarting）', [{ name: '浏览器', type: B }]),
  ev('另存为界面显示', '窗口', '浏览器另存为界面即将显示，可调用 另存为请求 设置路径/取消/抑制默认对话框', [{ name: '浏览器', type: B }, { name: '另存为请求', type: SR }]),
  ev('任务状态改变', '任务', '任务队列中的任务完成/失败/取消（在 Owner 线程触发）', [{ name: '浏览器', type: B }, { name: '任务ID', type: DT.int }, { name: '状态', type: DT.int }, { name: '结果', type: DT.text }]),
  ev('调试暂停', '调试', 'CDP Debugger.paused：脚本命中断点/异常暂停', [{ name: '浏览器', type: B }, { name: '原因', type: DT.text }, { name: '参数JSON', type: DT.text }]),
  ev('文件选择请求', '资源', 'CDP Page.fileChooserOpened：文件选择对话框被拦截，可调用高级控制器.高级_文件选择设置文件/取消', [{ name: '浏览器', type: B }, { name: '模式', type: DT.text }, { name: '后台节点ID', type: DT.int }]),
  ev('JS调用', '脚本', '页面通过 window.epl.invoke 发起 RPC 调用；可调用 应用界面.回复JS 返回结果', [{ name: '浏览器', type: B }, { name: '请求ID', type: DT.text }, { name: '方法名', type: DT.text }, { name: '参数JSON', type: DT.text }]),
  // ---- v4.14: ecosystem additions ----
  ev('网络请求发起', '网络', 'CDP Network.requestWillBeSent：包含发起者与 JS 调用栈信息', [{ name: '浏览器', type: B }, { name: '请求ID', type: DT.text }, { name: '地址', type: DT.text }, { name: '请求方法', type: DT.text }, { name: '发起者JSON', type: DT.text }, { name: '调用栈JSON', type: DT.text }]),
  ev('JS钩子命中', '调试', 'Hook 框架记录到 JS API 调用；包含入参、返回值、调用栈与时间戳', [{ name: '浏览器', type: B }, { name: '钩子名', type: DT.text }, { name: '操作', type: DT.text }, { name: '参数JSON', type: DT.text }, { name: '返回值JSON', type: DT.text }, { name: '调用栈JSON', type: DT.text }, { name: '时间戳', type: DT.int }]),
  ev('托盘事件', '窗口', '托盘图标点击/双击或菜单命令', [{ name: '浏览器', type: B }, { name: '动作', type: DT.text }, { name: '命令ID', type: DT.int }]),
  ev('热键按下', '窗口', '全局热键触发', [{ name: '浏览器', type: B }, { name: '热键ID', type: DT.int }]),
  ev('单实例命令', '窗口', '单实例主窗口收到第二个实例发送的命令文本', [{ name: '浏览器', type: B }, { name: '参数文本', type: DT.text }]),
  ev('界面脚本错误', '调试', 'AppUI 开发模式捕获的页面脚本错误/未处理 Promise 异常', [{ name: '浏览器', type: B }, { name: '消息', type: DT.text }, { name: '来源', type: DT.text }, { name: '行号', type: DT.int }]),
  ev('JS调用取消', '脚本', '页面取消未完成的 RPC 调用，可据此停止后台处理', [{ name: '浏览器', type: B }, { name: '请求ID', type: DT.text }, { name: '方法名', type: DT.text }]),
  ev('窗口消息', '窗口', 'AppUI 窗口之间发送的消息（来源窗口ID/事件名/参数JSON）', [{ name: '浏览器', type: B }, { name: '来源窗口ID', type: DT.text }, { name: '事件名', type: DT.text }, { name: '参数JSON', type: DT.text }]),
  ev('人工接管请求', '脚本', '自动化/填表进入人工接管等待状态', [{ name: '浏览器', type: B }, { name: '原因', type: DT.text }]),
].map((e, i) => ({ index: i, state: 0xC0000000, return_type: 0, ...e }));

const G = [
  { key: 'EnvVersion', name: '环境_取版本', english: 'EnvVersion', explain: '取支持库版本号', ret: DT.text, args: [] },
  { key: 'EnvInit', name: '环境_初始化', english: 'EnvInit', explain: '初始化 WebView2 运行环境（可选）', ret: DT.bool, args: [{ name: '用户数据目录', type: DT.text }, { name: '附加参数', type: DT.text, optional: true }] },
  { key: 'EnvShutdown', name: '环境_关闭', english: 'EnvShutdown', explain: '关闭全部浏览器并释放环境', ret: NONE, args: [] },
  { key: 'EnvRuntimeVersion', name: '环境_取运行时版本', english: 'EnvRuntimeVersion', explain: '取 Edge WebView2 运行时版本', ret: DT.text, args: [] },
  { key: 'EnvCacheDir', name: '环境_取缓存目录', english: 'EnvCacheDir', explain: '取当前用户数据目录', ret: DT.text, args: [] },
  { key: 'ErrGetLastCode', name: '错误_取最后错误码', english: 'ErrGetLastCode', explain: '取最近一次失败的错误码（HRESULT；0 表示无错误）', ret: DT.int, args: [] },
  { key: 'ErrGetLastText', name: '错误_取最后错误文本', english: 'ErrGetLastText', explain: '取最近一次失败的错误文本（含接口名、HRESULT 与失败说明）', ret: DT.text, args: [] },
];

// Class commands. state: 53764 ctor, 53508 dtor, 53380 copy, 53248 normal method
const C = [];
function cmd(key, name, english, ret, args, cls, state) { C.push({ key, name, english, explain: '', ret, args: args || [], cls, state: state || 53248 }); return C.length - 1; }
function ctor(cls, cn) { cmd('_' + cls + 'Ctor', '_' + cn + '构造', cls + 'Ctor', NONE, [], cls, 53764); }
function dtor(cls, cn) { cmd('_' + cls + 'Dtor', '_' + cn + '析构', cls + 'Dtor', NONE, [], cls, 53508); }
function copy(cls, cn) { cmd('_' + cls + 'Copy', '_' + cn + '拷贝', cls + 'Copy', NONE, [{ name: '源对象', type: 0x80000000 }], cls, 53380); }
function m(cls, key, name, english, ret, args) { return cmd(key, name, english, ret, args, cls); }

function classDef(name, english, explain, memberOf) {
  return { name, english, explain, state: 0xD0000000, unit_bmp_id: 0, event_version: 2, isClass: true,
    elements: [{ index: 0, type: DT.intptr, name: '内部句柄指针', english: 'InternalPtr', explain: '', state: 3, default: 0 }], memberOf };
}
const CLASS_DEFS = [
  classDef('浏览器', 'Browser', '浏览器对象', 'Browser'),
  classDef('请求', 'Request', '请求对象', 'Request'),
  classDef('响应', 'Response', '响应对象', 'Response'),
  classDef('框架', 'Frame', '框架对象（主框架或子框架）', 'Frame'),
  classDef('过滤器', 'Filter', '资源响应过滤器对象', 'Filter'),
  classDef('下载', 'Download', '下载任务对象', 'Download'),
  classDef('脚本对话框', 'ScriptDialog', '页面脚本对话框对象', 'ScriptDialog'),
  classDef('权限请求', 'Permission', '页面权限请求对象', 'Permission'),
  classDef('认证请求', 'Auth', 'HTTP 基本认证请求对象', 'Auth'),
  classDef('证书错误', 'Cert', '服务端证书错误对象', 'Cert'),
  classDef('新窗口请求', 'NewWindow', '新窗口请求对象', 'NewWindow'),
  classDef('菜单请求', 'MenuRequest', '右键菜单请求对象', 'MenuRequest'),
  classDef('客户端证书请求', 'ClientCertRequest', 'TLS 客户端证书请求对象', 'ClientCertRequest'),
  classDef('Cookie管理器', 'CookieManager', 'Cookie 管理对象', 'CookieManager'),
  classDef('自动化', 'Automation', '浏览器级自动化对象（脚本、CDP、消息、截图、PDF、注入）；元素填表方法为兼容入口，内部转发主框架填表框架', 'Automation'),
  classDef('浏览器配置', 'BrowserConfig', '浏览器配置对象（默认配置 + 自定义缓存/运行期设置）', 'BrowserConfig'),
  classDef('高级控制器', 'AdvancedController', '高级控制器对象（资源替换/内容修改、执行环境与JS、输入事件、截图、代理）', 'AdvancedController'),
  classDef('填表框架', 'FormFill', '填表框架对象（针对指定框架的元素读写、事件触发、滚动、焦点与JS执行）', 'FormFill'),
  classDef('开发者DOM', 'DeveloperDOM', '开发者DOM对象（基于 CDP DOM 域的节点枚举、查询、属性/源码/节点增删改，支持穿透）', 'DeveloperDOM'),
  classDef('键值表', 'WebMap', '精简键值表对象（JSON对象的对象化容器，支持文本/整数/小数/逻辑/空值/嵌套键值表/列表）', 'WebMap'),
  classDef('列表', 'WebList', '精简列表对象（JSON数组的对象化容器，支持文本/整数/小数/逻辑/空值/嵌套键值表/列表）', 'WebList'),
  classDef('用户数据', 'UserProfile', '浏览器用户数据/Profile 对象（名称、无痕、主题色、下载目录、跟踪防护、自动填充/密码、清理浏览数据、权限设置）', 'UserProfile'),
  classDef('打印设置', 'PrintSettings', 'WebView2 打印设置对象（方向、缩放、纸张、页边距、背景/页眉页脚、页码范围/份数/颜色/双面等）', 'PrintSettings'),
  classDef('另存为请求', 'SaveAsRequest', 'WebView2 另存为界面请求对象（内容类型、类型、路径、取消、抑制默认对话框、允许覆盖）', 'SaveAsRequest'),
  classDef('应用界面', 'AppUI', 'Vue/Web 应用界面外壳对象（窗口控制、JS RPC 桥、应用加载、主题与导航策略），不绑定具体前端 UI 库', 'AppUI'),
  classDef('环境模板', 'EnvTemplate', '浏览器环境模板对象（Profile/代理/UA/语言/时区/视口/地理位置/扩展/权限/附加头），支持 JSON/文件导入导出并应用到浏览器', 'EnvTemplate'),
  classDef('定位器', 'Locator', '智能元素定位器（CSS/XPath/文本/角色/占位符/Label/testid、同源 iframe 链、Shadow DOM、自动等待可见/可编辑/稳定与重试）', 'Locator'),
];

// ---- Browser ----
ctor('Browser', '浏览器'); dtor('Browser', '浏览器'); copy('Browser', '浏览器');
m('Browser', 'BrNavigate', '导航', 'Navigate', DT.bool, [{ name: '地址', type: DT.text }]);
m('Browser', 'BrLoadHtml', '加载HTML', 'LoadHtml', DT.bool, [{ name: 'HTML', type: DT.text }]);
m('Browser', 'BrBack', '后退', 'Back', DT.bool, []);
m('Browser', 'BrForward', '前进', 'Forward', DT.bool, []);
m('Browser', 'BrReload', '刷新', 'Reload', DT.bool, []);
m('Browser', 'BrReloadIgnore', '强制刷新', 'ReloadIgnoreCache', DT.bool, []);
m('Browser', 'BrStop', '停止', 'Stop', DT.bool, []);
m('Browser', 'BrCanBack', '能否后退', 'CanGoBack', DT.bool, []);
m('Browser', 'BrCanForward', '能否前进', 'CanGoForward', DT.bool, []);
m('Browser', 'BrIsLoading', '是否加载中', 'IsLoading', DT.bool, []);
m('Browser', 'BrGetUrl', '取地址', 'GetUrl', DT.text, []);
m('Browser', 'BrGetTitle', '取标题', 'GetTitle', DT.text, []);
m('Browser', 'BrGetHtml', '取HTML', 'GetHtml', DT.text, []);
m('Browser', 'BrGetCookieManager', '取Cookie管理器', 'GetCookieManager', CLS.CookieManager, []);
m('Browser', 'BrGetAppUI', '取应用界面', 'GetAppUI', CLS.AppUI, []);
m('Browser', 'BrGetAutomation', '取自动化', 'GetAutomation', CLS.Automation, []);
m('Browser', 'BrGetConfig', '取配置', 'GetConfig', CLS.BrowserConfig, []);
m('Browser', 'BrApplyConfig', '应用配置', 'ApplyConfig', DT.bool, [{ name: '配置', type: CLS.BrowserConfig }]);
m('Browser', 'BrGetAdvanced', '取高级控制器', 'GetAdvancedController', CLS.AdvancedController, []);
m('Browser', 'BrGetMainFormFill', '取主填表框架', 'GetMainFormFill', CLS.FormFill, []);
m('Browser', 'BrGetDeveloperDOM', '取开发者DOM', 'GetDeveloperDOM', CLS.DeveloperDOM, []);
m('Browser', 'BrGetUserProfile', '取用户数据', 'GetUserProfile', CLS.UserProfile, []);
m('Browser', 'BrSetUserTag', '置用户标识', 'SetUserTag', DT.bool, [{ name: '标识', type: DT.text }]);
m('Browser', 'BrGetUserTag', '取用户标识', 'GetUserTag', DT.text, []);
m('Browser', 'BrSetExtraData', '置额外数据', 'SetExtraData', DT.bool, [{ name: 'JSON文本', type: DT.text }]);
m('Browser', 'BrGetExtraData', '取额外数据', 'GetExtraData', DT.text, []);
m('Browser', 'BrGetBrowserId', '取浏览器ID', 'GetBrowserId', DT.int, []);
m('Browser', 'BrGetWindowHandle', '取窗口句柄', 'GetWindowHandleText', DT.text, []);
m('Browser', 'BrFindByUserTag', '按用户标识取浏览器', 'FindByUserTag', CLS.Browser, [{ name: '标识', type: DT.text }]);
m('Browser', 'BrFindById', '按ID取浏览器', 'FindById', CLS.Browser, [{ name: '浏览器ID', type: DT.int }]);
m('Browser', 'BrGetBrowserListJSON', '取浏览器列表JSON', 'GetBrowserListJSON', DT.text, []);
m('Browser', 'BrGetMainFrame', '取主框架', 'GetMainFrame', CLS.Frame, []);
m('Browser', 'BrIsClosed', '是否已关闭', 'IsClosed', DT.bool, []);
m('Browser', 'BrHasDocument', '是否有文档', 'HasDocument', DT.bool, []);
m('Browser', 'BrSetFocus', '置焦点', 'SetFocus', DT.bool, []);
m('Browser', 'BrOpenDownloadDialog', '打开默认下载对话框', 'OpenDefaultDownloadDialog', DT.bool, []);
m('Browser', 'BrCloseDownloadDialog', '关闭默认下载对话框', 'CloseDefaultDownloadDialog', DT.bool, []);
m('Browser', 'BrIsDownloadDialogOpen', '是否打开下载对话框', 'IsDefaultDownloadDialogOpen', DT.bool, []);
m('Browser', 'BrSetVirtualHost', '置虚拟域名目录', 'SetVirtualHostNameToFolderMapping', DT.bool, [{ name: '主机名', type: DT.text }, { name: '目录', type: DT.text }, { name: '访问级别', type: DT.int }]);
m('Browser', 'BrClearVirtualHost', '清除虚拟域名目录', 'ClearVirtualHostNameToFolderMapping', DT.bool, [{ name: '主机名', type: DT.text }]);
m('Browser', 'BrSuspend', '挂起', 'TrySuspend', DT.bool, []);
m('Browser', 'BrResume', '恢复', 'Resume', DT.bool, []);
m('Browser', 'BrIsSuspended', '是否挂起', 'IsSuspended', DT.bool, []);
m('Browser', 'BrClearCertErrorActions', '清理证书错误操作', 'ClearServerCertificateErrorActions', DT.bool, []);
m('Browser', 'BrFindStart', '查找开始', 'FindStart', DT.bool, [{ name: '文本', type: DT.text }, { name: '区分大小写', type: DT.bool, optional: true }, { name: '全词匹配', type: DT.bool, optional: true }, { name: '高亮全部', type: DT.bool, optional: true }]);
m('Browser', 'BrFindNext', '查找下一个', 'FindNext', DT.bool, []);
m('Browser', 'BrFindPrev', '查找上一个', 'FindPrevious', DT.bool, []);
m('Browser', 'BrFindStop', '停止查找', 'FindStop', DT.bool, []);
m('Browser', 'BrGetFindState', '取查找状态', 'GetFindState', DT.text, []);
m('Browser', 'BrNavigateRequest', '导航请求', 'NavigateWithWebResourceRequest', DT.bool, [{ name: '地址', type: DT.text }, { name: '方法', type: DT.text, optional: true }, { name: '数据', type: DT.text, optional: true }, { name: '请求头', type: DT.text, optional: true }]);
m('Browser', 'BrExecScriptJson', '执行脚本_JSON', 'ExecuteScriptJSON', DT.text, [{ name: '脚本', type: DT.text }]);
m('Browser', 'BrCreatePrintSettings', '取打印设置', 'CreatePrintSettings', CLS.PrintSettings, []);
m('Browser', 'BrPrintPdfWithSettings', '打印为PDF_设置', 'PrintToPdfWithSettings', DT.bool, [{ name: '文件路径', type: DT.text }, { name: '打印设置', type: CLS.PrintSettings }]);
m('Browser', 'BrPrintPdfStream', '打印为PDF流', 'PrintToPdfStream', DT.bool, [{ name: '文件路径', type: DT.text }, { name: '打印设置', type: CLS.PrintSettings }]);
m('Browser', 'BrShowPrintUI', '显示打印界面', 'ShowPrintUI', DT.bool, [{ name: '界面类型', type: DT.int, optional: true }]);
m('Browser', 'BrGetProcessInfosJSON', '取进程信息JSON', 'GetProcessInfosJSON', DT.text, []);
m('Browser', 'BrSetZoom', '置缩放', 'SetZoom', DT.bool, [{ name: '百分比', type: DT.int }]);
m('Browser', 'BrGetZoom', '取缩放', 'GetZoom', DT.int, []);
m('Browser', 'BrSetMuted', '置静音', 'SetMuted', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('Browser', 'BrGetMuted', '取静音', 'GetMuted', DT.bool, []);
m('Browser', 'BrSetUA', '置UserAgent', 'SetUserAgent', DT.bool, [{ name: 'UA', type: DT.text }]);
m('Browser', 'BrGetUA', '取UserAgent', 'GetUserAgent', DT.text, []);
m('Browser', 'BrOpenDevTools', '打开开发者工具', 'OpenDevTools', DT.bool, []);
m('Browser', 'BrPrint', '打印', 'Print', DT.bool, []);
m('Browser', 'BrPrintPdf', '打印为PDF', 'PrintToPdf', DT.bool, [{ name: '文件路径', type: DT.text }]);
m('Browser', 'BrCapture', '截图', 'Capture', DT.bool, [{ name: '文件路径', type: DT.text }]);
const SCR_EXEC = m('Browser', 'ScrExec', '执行脚本', 'ExecuteScript', DT.int, [{ name: '脚本', type: DT.text }]);
const SCR_EXEC_WAIT = m('Browser', 'ScrExecWait', '执行脚本_等待', 'ExecuteScriptWait', DT.text, [{ name: '脚本', type: DT.text }, { name: '超时毫秒', type: DT.int }]);
m('Browser', 'ScrInject', '注入脚本', 'AddScript', DT.text, [{ name: '脚本', type: DT.text }]);
m('Browser', 'ScrRemoveInject', '移除注入', 'RemoveScript', DT.bool, [{ name: 'ID', type: DT.text }]);
m('Browser', 'ScrPostText', '发送文本', 'PostText', DT.bool, [{ name: '文本', type: DT.text }]);
m('Browser', 'ScrPostJson', '发送JSON', 'PostJson', DT.bool, [{ name: 'JSON文本', type: DT.text }]);
m('Browser', 'CacheClear', '清理缓存', 'ClearCache', DT.bool, []);
m('Browser', 'CdpExec', '执行CDP', 'ExecuteCDP', DT.int, [{ name: '方法名', type: DT.text }, { name: '参数JSON', type: DT.text }]);
m('Browser', 'ResAddRule', '资源拦截_添加规则', 'AddResourceRule', DT.bool, [{ name: '地址模式', type: DT.text }, { name: '资源类型', type: DT.text }]);
m('Browser', 'ResClearRules', '资源拦截_清除规则', 'ClearResourceRules', DT.bool, []);
m('Browser', 'EvMask', '事件_屏蔽', 'MaskEvent', DT.bool, [{ name: '事件名', type: DT.text }]);
m('Browser', 'EvUnmask', '事件_取消屏蔽', 'UnmaskEvent', DT.bool, [{ name: '事件名', type: DT.text }]);
m('Browser', 'EvIsMasked', '事件_是否屏蔽', 'IsEventMasked', DT.bool, [{ name: '事件名', type: DT.text }]);
m('Browser', 'EvMaskGroup', '事件_屏蔽组', 'MaskEventGroup', DT.bool, [{ name: '组名', type: DT.text }]);
m('Browser', 'EvUnmaskGroup', '事件_取消屏蔽组', 'UnmaskEventGroup', DT.bool, [{ name: '组名', type: DT.text }]);
m('Browser', 'EvIsMaskedGroup', '事件_是否屏蔽组', 'IsEventGroupMasked', DT.bool, [{ name: '组名', type: DT.text }]);
m('Browser', 'CdpSubscribe', 'CDP订阅', 'CdpSubscribe', DT.bool, [{ name: '事件名', type: DT.text }]);
m('Browser', 'CdpUnsubscribe', 'CDP取消订阅', 'CdpUnsubscribe', DT.bool, [{ name: '事件名', type: DT.text }]);

// ---- Frame ----
ctor('Frame', '框架'); dtor('Frame', '框架'); copy('Frame', '框架');
m('Frame', 'FrGetUrl', '取地址', 'GetUrl', DT.text, []);
m('Frame', 'FrGetName', '取名称', 'GetName', DT.text, []);
m('Frame', 'FrLoad', '载入地址', 'LoadUrl', DT.bool, [{ name: '地址', type: DT.text }]);
m('Frame', 'FrGetSource', '取源码', 'GetSource', DT.text, []);
m('Frame', 'FrIsMain', '是否主框架', 'GetIsMain', DT.bool, []);
m('Frame', 'FrIsValid', '是否有效', 'GetIsValid', DT.bool, []);
m('Frame', 'FrExecScript', '执行脚本', 'ExecuteScript', DT.text, [{ name: '脚本', type: DT.text }]);
m('Frame', 'FrRetain', '保留', 'Retain', DT.bool, []);
m('Frame', 'FrRelease', '释放', 'Release', DT.bool, []);
m('Frame', 'FrGetFormFill', '取填表框架', 'GetFormFill', CLS.FormFill, []);

// ---- Request ----
ctor('Request', '请求'); dtor('Request', '请求'); copy('Request', '请求');
m('Request', 'ReqGetUrl', '取地址', 'ReqGetUrl', DT.text, []);
m('Request', 'ReqSetUrl', '置地址', 'ReqSetUrl', DT.bool, [{ name: '地址', type: DT.text }]);
m('Request', 'ReqGetMethod', '取类型', 'ReqGetMethod', DT.text, []);
m('Request', 'ReqSetMethod', '置类型', 'ReqSetMethod', DT.bool, [{ name: '类型', type: DT.text }]);
m('Request', 'ReqGetHeader', '取请求头', 'ReqGetHeader', DT.text, [{ name: '名称', type: DT.text }]);
m('Request', 'ReqGetHeaders', '取全部请求头', 'ReqGetHeaders', DT.text, []);
m('Request', 'ReqSetHeader', '置请求头', 'ReqSetHeader', DT.bool, [{ name: '名称', type: DT.text }, { name: '值', type: DT.text }]);
m('Request', 'ReqRemoveHeader', '删除请求头', 'ReqRemoveHeader', DT.bool, [{ name: '名称', type: DT.text }]);
m('Request', 'ReqSetHeadersJSON', '置全部请求头JSON', 'SetHeadersJSON', DT.bool, [{ name: 'JSON文本', type: DT.text }, { name: '删除其他', type: DT.bool, optional: true }]);
m('Request', 'ReqGetPostData', '取POST数据', 'ReqGetPostData', DT.text, []);
m('Request', 'ReqSetPostData', '置POST数据', 'ReqSetPostData', DT.bool, [{ name: '数据', type: DT.text }]);
m('Request', 'ReqGetPostDataLen', '取POST数据长度', 'GetPostDataLength', DT.int, []);
m('Request', 'ReqGetPostDataBase64', '取POST数据Base64', 'GetPostDataBase64', DT.text, []);
m('Request', 'ReqSetPostDataBase64', '置POST数据Base64', 'SetPostDataBase64', DT.bool, [{ name: 'Base64文本', type: DT.text }]);
m('Request', 'ReqGetId', '取标识', 'GetId', DT.int, []);
m('Request', 'ReqIsReadOnly', '是否只读', 'IsReadOnly', DT.bool, []);
m('Request', 'ReqGetReferrer', '取来路地址', 'ReqGetReferrer', DT.text, []);
m('Request', 'ReqSetReferrer', '置来路地址', 'ReqSetReferrer', DT.bool, [{ name: '来路地址', type: DT.text }]);
m('Request', 'ReqIsUserGesture', '是否用户动作', 'ReqIsUserGesture', DT.bool, []);
m('Request', 'ReqIsRedirect', '是否重定向', 'ReqIsRedirect', DT.bool, []);
m('Request', 'ReqGetResourceType', '取资源类型', 'ReqGetResourceType', DT.text, []);
m('Request', 'ReqCancel', '取消', 'ReqCancel', DT.bool, []);
m('Request', 'ReqContinue', '继续', 'ReqContinue', DT.bool, []);
m('Request', 'ReqRedirect', '重定向', 'ReqRedirect', DT.bool, [{ name: '新地址', type: DT.text }]);
m('Request', 'ReqRetain', '保留', 'ReqRetain', DT.bool, []);
m('Request', 'ReqRelease', '释放', 'ReqRelease', DT.bool, []);

// ---- Response ----
ctor('Response', '响应'); dtor('Response', '响应'); copy('Response', '响应');
const RESP_MUT = [];
const RESP_READ = [];
function rsp(key, name, english, ret, args, mut) { const i = m('Response', key, name, english, ret, args); if (mut) RESP_MUT.push(i); else if (key.startsWith('RespGet')) RESP_READ.push(i); return i; }
rsp('RespGetStatus', '取状态', 'RespGetStatus', DT.int, [], false);
rsp('RespSetStatus', '置状态', 'RespSetStatus', DT.bool, [{ name: '状态码', type: DT.int }], true);
rsp('RespGetStatusText', '取状态文本', 'RespGetStatusText', DT.text, [], false);
rsp('RespSetStatusText', '置状态文本', 'RespSetStatusText', DT.bool, [{ name: '文本', type: DT.text }], true);
rsp('RespGetMime', '取MIME类型', 'RespGetMime', DT.text, [], false);
rsp('RespSetMime', '置MIME类型', 'RespSetMime', DT.bool, [{ name: '文本', type: DT.text }], true);
rsp('RespGetCharset', '取字符集', 'RespGetCharset', DT.text, [], false);
rsp('RespSetCharset', '置字符集', 'RespSetCharset', DT.bool, [{ name: '文本', type: DT.text }], true);
rsp('RespGetHeader', '取响应头', 'RespGetHeader', DT.text, [{ name: '名称', type: DT.text }], false);
rsp('RespGetHeaders', '取全部响应头', 'RespGetHeaders', DT.text, [], false);
rsp('RespSetHeader', '置响应头', 'RespSetHeader', DT.bool, [{ name: '名称', type: DT.text }, { name: '值', type: DT.text }], true);
rsp('RespRemoveHeader', '删除响应头', 'RespRemoveHeader', DT.bool, [{ name: '名称', type: DT.text }], true);
rsp('RespSetBody', '置内容', 'RespSetBody', DT.bool, [{ name: '内容', type: DT.text }], true);
rsp('RespSetBodyFile', '置内容_文件', 'RespSetBodyFile', DT.bool, [{ name: '文件路径', type: DT.text }], true);
rsp('RespGetBody', '取内容', 'RespGetBody', DT.text, [], false);
rsp('RespGetBodyLen', '取内容长度', 'RespGetBodyLen', DT.int, [], false);
rsp('RespSetHeadersJSON', '置全部响应头JSON', 'SetHeadersJSON', DT.bool, [{ name: 'JSON文本', type: DT.text }, { name: '删除其他', type: DT.bool, optional: true }], true);
rsp('RespGetBodyBase64', '取内容Base64', 'GetBodyBase64', DT.text, [], false);
rsp('RespSetBodyBase64', '置内容Base64', 'SetBodyBase64', DT.bool, [{ name: 'Base64文本', type: DT.text }], true);
rsp('RespSaveBodyToFile', '保存内容到文件', 'SaveBodyToFile', DT.bool, [{ name: '文件路径', type: DT.text }], false);
rsp('RespGetId', '取标识', 'GetId', DT.int, [], false);
rsp('RespRetain', '保留', 'RespRetain', DT.bool, [], false);
rsp('RespRelease', '释放', 'RespRelease', DT.bool, [], false);

// ---- Filter ----
ctor('Filter', '过滤器'); dtor('Filter', '过滤器'); copy('Filter', '过滤器');
m('Filter', 'FltIsModified', '是否已修改', 'IsModified', DT.bool, []);

// ---- Download ----
ctor('Download', '下载'); dtor('Download', '下载'); copy('Download', '下载');
m('Download', 'DlGetUrl', '取地址', 'GetUrl', DT.text, []);
m('Download', 'DlGetPath', '取保存路径', 'GetPath', DT.text, []);
m('Download', 'DlSetPath', '置保存路径', 'SetPath', DT.bool, [{ name: '路径', type: DT.text }]);
m('Download', 'DlGetState', '取状态', 'GetState', DT.text, []);
m('Download', 'DlGetStateCode', '取状态码', 'GetStateCode', DT.int, []);
m('Download', 'DlGetReceived', '取已接收字节', 'GetBytesReceived', DT.text, []);
m('Download', 'DlGetTotal', '取总字节', 'GetTotalBytes', DT.text, []);
m('Download', 'DlGetCanResume', '能否继续', 'GetCanResume', DT.bool, []);
m('Download', 'DlGetInterruptReason', '取中断原因', 'GetInterruptReason', DT.int, []);
m('Download', 'DlPause', '暂停', 'Pause', DT.bool, []);
m('Download', 'DlResume', '继续', 'Resume', DT.bool, []);
m('Download', 'DlCancel', '取消', 'Cancel', DT.bool, []);
m('Download', 'DlRetain', '保留', 'Retain', DT.bool, []);
m('Download', 'DlRelease', '释放', 'Release', DT.bool, []);

// ---- ScriptDialog ----
ctor('ScriptDialog', '脚本对话框'); dtor('ScriptDialog', '脚本对话框'); copy('ScriptDialog', '脚本对话框');
m('ScriptDialog', 'SdGetKind', '取类型', 'GetKind', DT.int, []);
m('ScriptDialog', 'SdGetKindText', '取类型文本', 'GetKindText', DT.text, []);
m('ScriptDialog', 'SdGetUri', '取地址', 'GetUri', DT.text, []);
m('ScriptDialog', 'SdGetMessage', '取消息', 'GetMessage', DT.text, []);
m('ScriptDialog', 'SdGetDefaultText', '取默认文本', 'GetDefaultText', DT.text, []);
m('ScriptDialog', 'SdGetResultText', '取结果文本', 'GetResultText', DT.text, []);
m('ScriptDialog', 'SdSetResultText', '置结果文本', 'SetResultText', DT.bool, [{ name: '文本', type: DT.text }]);
m('ScriptDialog', 'SdAccept', '接受', 'Accept', DT.bool, []);
m('ScriptDialog', 'SdCancel', '取消', 'Cancel', DT.bool, []);

// ---- Permission ----
ctor('Permission', '权限请求'); dtor('Permission', '权限请求'); copy('Permission', '权限请求');
m('Permission', 'PmGetKind', '取权限类型', 'GetKind', DT.int, []);
m('Permission', 'PmGetKindText', '取权限类型文本', 'GetKindText', DT.text, []);
m('Permission', 'PmGetUri', '取地址', 'GetUri', DT.text, []);
m('Permission', 'PmGetUserInitiated', '取是否用户发起', 'IsUserInitiated', DT.bool, []);
m('Permission', 'PmGetState', '取状态', 'GetState', DT.int, []);
m('Permission', 'PmSetState', '置状态', 'SetState', DT.bool, [{ name: '状态', type: DT.int }]);
m('Permission', 'PmAllow', '允许', 'Allow', DT.bool, []);
m('Permission', 'PmDeny', '拒绝', 'Deny', DT.bool, []);

// ---- Auth ----
ctor('Auth', '认证请求'); dtor('Auth', '认证请求'); copy('Auth', '认证请求');
m('Auth', 'AuGetUri', '取地址', 'GetUri', DT.text, []);
m('Auth', 'AuGetChallenge', '取认证方案', 'GetChallenge', DT.text, []);
m('Auth', 'AuGetUser', '取账号', 'GetUserName', DT.text, []);
m('Auth', 'AuGetPass', '取密码', 'GetPassword', DT.text, []);
m('Auth', 'AuSetCredential', '置账号密码', 'SetCredential', DT.bool, [{ name: '账号', type: DT.text }, { name: '密码', type: DT.text }]);
m('Auth', 'AuCancel', '取消', 'Cancel', DT.bool, []);

// ---- Cert ----
ctor('Cert', '证书错误'); dtor('Cert', '证书错误'); copy('Cert', '证书错误');
m('Cert', 'CeGetErrorCode', '取错误码', 'GetErrorCode', DT.int, []);
m('Cert', 'CeGetUri', '取地址', 'GetUri', DT.text, []);
m('Cert', 'CeGetCertificate', '取证书信息', 'GetCertificate', DT.text, []);
m('Cert', 'CeContinue', '继续', 'Continue', DT.bool, []);
m('Cert', 'CeCancel', '取消', 'Cancel', DT.bool, []);
m('Cert', 'CeGetAction', '取动作', 'GetAction', DT.int, []);
m('Cert', 'CeSetAction', '置动作', 'SetAction', DT.bool, [{ name: '动作', type: DT.int }]);

// ---- NewWindow ----
ctor('NewWindow', '新窗口请求'); dtor('NewWindow', '新窗口请求'); copy('NewWindow', '新窗口请求');
m('NewWindow', 'NwGetUri', '取地址', 'GetUri', DT.text, []);
m('NewWindow', 'NwGetUserInitiated', '取是否用户动作', 'IsUserInitiated', DT.bool, []);
m('NewWindow', 'NwGetFeatures', '取窗口特征', 'GetFeatures', DT.text, []);
m('NewWindow', 'NwSetHandled', '置已处理', 'SetHandled', DT.bool, [{ name: '已处理', type: DT.bool }]);
m('NewWindow', 'NwBlock', '阻止', 'Block', DT.bool, []);
m('NewWindow', 'NwOpenCurrent', '在当前窗口打开', 'OpenInCurrent', DT.bool, []);
m('NewWindow', 'NwGetHandled', '取已处理', 'GetHandled', DT.bool, []);
m('NewWindow', 'NwGetParentBrowserId', '取来源浏览器ID', 'GetParentBrowserId', DT.int, []);
m('NewWindow', 'NwOpenInBrowser', '在指定浏览器打开', 'OpenInBrowser', DT.bool, [{ name: '浏览器', type: CLS.Browser }]);
m('NewWindow', 'NwOpenInTag', '在指定标识浏览器打开', 'OpenInTag', DT.bool, [{ name: '用户标识', type: DT.text }]);
m('Browser', 'BrInheritFrom', '继承来源浏览器环境', 'InheritFrom', DT.bool, [{ name: '源浏览器', type: CLS.Browser }, { name: '包含登录态', type: DT.bool, optional: true }, { name: '包含代理', type: DT.bool, optional: true }]);

// ---- MenuRequest ----
ctor('MenuRequest', '菜单请求'); dtor('MenuRequest', '菜单请求'); copy('MenuRequest', '菜单请求');
m('MenuRequest', 'MrGetTargetKind', '取目标类型', 'GetTargetKind', DT.int, []);
m('MenuRequest', 'MrGetTargetKindText', '取目标类型文本', 'GetTargetKindText', DT.text, []);
m('MenuRequest', 'MrGetPageUri', '取页面地址', 'GetPageUri', DT.text, []);
m('MenuRequest', 'MrGetFrameUri', '取框架地址', 'GetFrameUri', DT.text, []);
m('MenuRequest', 'MrGetIsEditable', '取是否可编辑', 'GetIsEditable', DT.bool, []);
m('MenuRequest', 'MrGetIsMainFrame', '取是否主框架', 'GetIsMainFrame', DT.bool, []);
m('MenuRequest', 'MrGetHasLinkUri', '取是否有链接', 'GetHasLinkUri', DT.bool, []);
m('MenuRequest', 'MrGetLinkUri', '取链接地址', 'GetLinkUri', DT.text, []);
m('MenuRequest', 'MrGetHasSelection', '取是否有选区', 'GetHasSelection', DT.bool, []);
m('MenuRequest', 'MrGetSelectionText', '取选中文本', 'GetSelectionText', DT.text, []);
m('MenuRequest', 'MrGetItemCount', '取菜单项数量', 'GetMenuItemCount', DT.int, []);
m('MenuRequest', 'MrGetItemName', '取菜单项名称', 'GetMenuItemName', DT.text, [{ name: '索引', type: DT.int }]);
m('MenuRequest', 'MrGetItemLabel', '取菜单项文本', 'GetMenuItemLabel', DT.text, [{ name: '索引', type: DT.int }]);
m('MenuRequest', 'MrGetItemCommandId', '取菜单项命令ID', 'GetMenuItemCommandId', DT.int, [{ name: '索引', type: DT.int }]);
m('MenuRequest', 'MrGetItemKind', '取菜单项类型', 'GetMenuItemKind', DT.int, [{ name: '索引', type: DT.int }]);
m('MenuRequest', 'MrGetItemEnabled', '取菜单项是否可用', 'GetMenuItemEnabled', DT.bool, [{ name: '索引', type: DT.int }]);
m('MenuRequest', 'MrSetItemEnabled', '置菜单项是否可用', 'SetMenuItemEnabled', DT.bool, [{ name: '索引', type: DT.int }, { name: '可用', type: DT.bool }]);
m('MenuRequest', 'MrGetItemChecked', '取菜单项是否选中', 'GetMenuItemChecked', DT.bool, [{ name: '索引', type: DT.int }]);
m('MenuRequest', 'MrGetItemsJson', '取菜单项JSON', 'GetMenuItemsJson', DT.text, []);
m('MenuRequest', 'MrGetTargetJson', '取目标信息JSON', 'GetTargetJson', DT.text, []);
m('MenuRequest', 'MrSetHandled', '置已处理', 'SetHandled', DT.bool, [{ name: '已处理', type: DT.bool }]);
m('MenuRequest', 'MrBlockDefault', '阻止默认', 'BlockDefault', DT.bool, []);
m('MenuRequest', 'MrGetHandled', '取是否已处理', 'GetHandled', DT.bool, []);

// ---- ClientCertRequest ----
ctor('ClientCertRequest', '客户端证书请求'); dtor('ClientCertRequest', '客户端证书请求'); copy('ClientCertRequest', '客户端证书请求');
m('ClientCertRequest', 'CcGetHost', '取主机', 'GetHost', DT.text, []);
m('ClientCertRequest', 'CcGetPort', '取端口', 'GetPort', DT.int, []);
m('ClientCertRequest', 'CcGetIsProxy', '取是否代理', 'GetIsProxy', DT.bool, []);
m('ClientCertRequest', 'CcGetCertCount', '取证书数量', 'GetCertCount', DT.int, []);
m('ClientCertRequest', 'CcGetCertInfo', '取证书信息', 'GetCertInfo', DT.text, [{ name: '索引', type: DT.int }]);
m('ClientCertRequest', 'CcGetCertsJson', '取全部证书JSON', 'GetCertsJson', DT.text, []);
m('ClientCertRequest', 'CcSelectCert', '选择证书', 'SelectCertificate', DT.bool, [{ name: '索引', type: DT.int }]);
m('ClientCertRequest', 'CcCancel', '取消', 'Cancel', DT.bool, []);
m('ClientCertRequest', 'CcSetHandled', '置已处理', 'SetHandled', DT.bool, [{ name: '已处理', type: DT.bool }]);
m('ClientCertRequest', 'CcGetHandled', '取已处理', 'GetHandled', DT.bool, []);
m('ClientCertRequest', 'CcGetSelectedIndex', '取选中索引', 'GetSelectedIndex', DT.int, []);

// ---- AppUI (Vue/Web application shell facade) ----
ctor('AppUI', '应用界面'); dtor('AppUI', '应用界面'); copy('AppUI', '应用界面');
m('AppUI', 'UiLoadApp', '加载应用', 'LoadApp', DT.bool, [{ name: '目录', type: DT.text }, { name: '域名', type: DT.text, optional: true }, { name: '入口', type: DT.text, optional: true }]);
m('AppUI', 'UiOpenDevUrl', '打开开发地址', 'OpenDevServerUrl', DT.bool, [{ name: '地址', type: DT.text }]);
m('AppUI', 'UiInstallBridge', '安装JS桥', 'InstallJSBridge', DT.bool, []);
m('AppUI', 'UiRegisterMethod', '注册JS方法', 'RegisterJSMethod', DT.bool, [{ name: '方法名', type: DT.text }]);
m('AppUI', 'UiUnregisterMethod', '取消JS方法', 'UnregisterJSMethod', DT.bool, [{ name: '方法名', type: DT.text }]);
m('AppUI', 'UiGetMethodsJSON', '取JS方法列表JSON', 'GetJSMethodsJSON', DT.text, []);
m('AppUI', 'UiReplyJS', '回复JS', 'ReplyJS', DT.bool, [{ name: '请求ID', type: DT.text }, { name: '成功', type: DT.bool }, { name: '结果JSON', type: DT.text, optional: true }, { name: '错误文本', type: DT.text, optional: true }]);
m('AppUI', 'UiPushEvent', '推送JS事件', 'PushJSEvent', DT.bool, [{ name: '事件名', type: DT.text }, { name: '参数JSON', type: DT.text, optional: true }]);
m('AppUI', 'UiBeginDrag', '开始拖动', 'WindowBeginDrag', DT.bool, []);
m('AppUI', 'UiMinimize', '最小化', 'WindowMinimize', DT.bool, []);
m('AppUI', 'UiMaximize', '最大化', 'WindowMaximize', DT.bool, []);
m('AppUI', 'UiRestore', '还原', 'WindowRestore', DT.bool, []);
m('AppUI', 'UiClose', '关闭', 'WindowClose', DT.bool, []);
m('AppUI', 'UiSetTopmost', '置置顶', 'WindowSetTopmost', DT.bool, [{ name: '置顶', type: DT.bool }]);
m('AppUI', 'UiIsTopmost', '取是否置顶', 'WindowIsTopmost', DT.bool, []);
m('AppUI', 'UiGetWindowState', '取窗口状态', 'WindowGetState', DT.text, []);
m('AppUI', 'UiGetRectJSON', '取窗口矩形JSON', 'WindowGetRectJSON', DT.text, []);
m('AppUI', 'UiSetRect', '置窗口位置尺寸', 'WindowSetRect', DT.bool, [{ name: '左', type: DT.int }, { name: '顶', type: DT.int }, { name: '宽', type: DT.int }, { name: '高', type: DT.int }]);
m('AppUI', 'UiCenter', '居中', 'WindowCenter', DT.bool, []);
m('AppUI', 'UiSetBorderless', '置无边框', 'WindowSetBorderless', DT.bool, [{ name: '无边框', type: DT.bool }]);
m('AppUI', 'UiSetDarkTitlebar', '置暗色标题栏', 'WindowSetDarkTitlebar', DT.bool, [{ name: '暗色', type: DT.bool }]);
m('AppUI', 'UiSetBackground', '置背景色', 'WindowSetBackgroundColor', DT.bool, [{ name: '颜色文本', type: DT.text }]);
m('AppUI', 'UiSetTheme', '置主题', 'WindowSetTheme', DT.bool, [{ name: '模式', type: DT.int }]);
m('AppUI', 'UiSetAllowDomains', '置允许域名', 'SetAllowedDomains', DT.bool, [{ name: '域名列表', type: DT.text }]);
m('AppUI', 'UiGetAllowDomains', '取允许域名', 'GetAllowedDomains', DT.text, []);
m('AppUI', 'UiSetExternalOpen', '置外部打开', 'SetExternalOpen', DT.bool, [{ name: '启用', type: DT.bool }]);

// ---- CookieManager ----
ctor('CookieManager', 'Cookie管理器'); dtor('CookieManager', 'Cookie管理器'); copy('CookieManager', 'Cookie管理器');
m('CookieManager', 'CmGetCookies', '取Cookies', 'GetCookies', DT.text, [{ name: 'URL', type: DT.text }]);
m('CookieManager', 'CmSetCookie', '置Cookie', 'SetCookie', DT.bool, [{ name: 'URL', type: DT.text }, { name: '名称', type: DT.text }, { name: '值', type: DT.text }]);
m('CookieManager', 'CmDeleteCookie', '删除Cookie', 'DeleteCookie', DT.bool, [{ name: 'URL', type: DT.text }, { name: '名称', type: DT.text }]);
m('CookieManager', 'CmClearCookies', '清空Cookies', 'ClearCookies', DT.bool, []);
m('CookieManager', 'CmGetCookieValue', '取Cookie值', 'GetCookieValue', DT.text, [{ name: 'URL', type: DT.text }, { name: '名称', type: DT.text }]);
m('CookieManager', 'CmGetAllCookiesJSON', '取全部CookiesJSON', 'GetAllCookiesJSON', DT.text, []);
m('CookieManager', 'CmSetCookieJSON', '置CookieJSON', 'SetCookieJSON', DT.bool, [{ name: 'JSON文本', type: DT.text }]);

// ---- Automation ----
ctor('Automation', '自动化'); dtor('Automation', '自动化'); copy('Automation', '自动化');
m('Automation', 'AtExec', '执行脚本', 'ExecuteScript', DT.text, [{ name: '脚本', type: DT.text }]);
m('Automation', 'AtExecAsync', '执行脚本异步', 'ExecuteScriptAsync', DT.int, [{ name: '脚本', type: DT.text }]);
m('Automation', 'AtInject', '注入脚本', 'AddScript', DT.text, [{ name: '脚本', type: DT.text }]);
m('Automation', 'AtRemoveInject', '移除注入', 'RemoveScript', DT.bool, [{ name: 'ID', type: DT.text }]);
m('Automation', 'AtPostText', '发送文本', 'PostText', DT.bool, [{ name: '文本', type: DT.text }]);
m('Automation', 'AtPostJson', '发送JSON', 'PostJson', DT.bool, [{ name: 'JSON文本', type: DT.text }]);
m('Automation', 'AtCdp', '执行CDP', 'ExecuteCDP', DT.int, [{ name: '方法名', type: DT.text }, { name: '参数JSON', type: DT.text }]);
m('Automation', 'AtGetHtml', '取HTML', 'GetHtml', DT.text, []);
m('Automation', 'AtGetTitle', '取标题', 'GetTitle', DT.text, []);
m('Automation', 'AtGetUrl', '取地址', 'GetUrl', DT.text, []);
m('Automation', 'AtCapture', '截图', 'Capture', DT.bool, [{ name: '文件路径', type: DT.text }]);
m('Automation', 'AtPrintPdf', '打印为PDF', 'PrintToPdf', DT.bool, [{ name: '文件路径', type: DT.text }]);
m('Automation', 'AtClick', '点击元素', 'ClickElement', DT.bool, [{ name: '选择器', type: DT.text }]);
m('Automation', 'AtInput', '输入文本', 'InputText', DT.bool, [{ name: '选择器', type: DT.text }, { name: '文本', type: DT.text }]);
m('Automation', 'AtGetText', '取元素文本', 'GetElementText', DT.text, [{ name: '选择器', type: DT.text }]);
m('Automation', 'AtGetAttr', '取元素属性', 'GetElementAttribute', DT.text, [{ name: '选择器', type: DT.text }, { name: '属性名', type: DT.text }]);
m('Automation', 'AtExists', '判断元素存在', 'ElementExists', DT.bool, [{ name: '选择器', type: DT.text }]);
m('Automation', 'AtWait', '等待元素', 'WaitElement', DT.bool, [{ name: '选择器', type: DT.text }, { name: '超时毫秒', type: DT.int }]);

// ---- BrowserConfig ----
ctor('BrowserConfig', '浏览器配置'); dtor('BrowserConfig', '浏览器配置'); copy('BrowserConfig', '浏览器配置');
m('BrowserConfig', 'BcReset', '重置', 'Reset', DT.bool, []);
m('BrowserConfig', 'BcSetCacheMode', '置缓存模式', 'SetCacheMode', DT.bool, [{ name: '模式', type: DT.int }]);
m('BrowserConfig', 'BcGetCacheMode', '取缓存模式', 'GetCacheMode', DT.int, []);
m('BrowserConfig', 'BcSetCacheDir', '置缓存目录', 'SetCacheDir', DT.bool, [{ name: '路径', type: DT.text }]);
m('BrowserConfig', 'BcGetCacheDir', '取缓存目录', 'GetCacheDir', DT.text, []);
m('BrowserConfig', 'BcSetDisableCache', '置禁用缓存', 'SetDisableCache', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetDisableCache', '取禁用缓存', 'GetDisableCache', DT.bool, []);
m('BrowserConfig', 'BcSetIncognito', '置无痕模式', 'SetIncognito', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetIncognito', '取无痕模式', 'GetIncognito', DT.bool, []);
m('BrowserConfig', 'BcSetArgs', '置附加启动参数', 'SetArgs', DT.bool, [{ name: '参数', type: DT.text }]);
m('BrowserConfig', 'BcGetArgs', '取附加启动参数', 'GetArgs', DT.text, []);
m('BrowserConfig', 'BcSetZoom', '置缩放百分比', 'SetZoom', DT.bool, [{ name: '百分比', type: DT.int }]);
m('BrowserConfig', 'BcGetZoom', '取缩放百分比', 'GetZoom', DT.int, []);
m('BrowserConfig', 'BcSetMuted', '置静音', 'SetMuted', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetMuted', '取静音', 'GetMuted', DT.bool, []);
m('BrowserConfig', 'BcSetUA', '置UserAgent', 'SetUserAgent', DT.bool, [{ name: 'UA', type: DT.text }]);
m('BrowserConfig', 'BcGetUA', '取UserAgent', 'GetUserAgent', DT.text, []);
m('BrowserConfig', 'BcSetCtxMenu', '置允许右键菜单', 'SetContextMenu', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetCtxMenu', '取允许右键菜单', 'GetContextMenu', DT.bool, []);
m('BrowserConfig', 'BcSetDevTools', '置允许开发者工具', 'SetDevTools', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetDevTools', '取允许开发者工具', 'GetDevTools', DT.bool, []);
m('BrowserConfig', 'BcSetZoomCtl', '置允许缩放', 'SetZoomControl', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetZoomCtl', '取允许缩放', 'GetZoomControl', DT.bool, []);
m('BrowserConfig', 'BcSetStatusBar', '置显示状态栏', 'SetStatusBar', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetStatusBar', '取显示状态栏', 'GetStatusBar', DT.bool, []);
m('BrowserConfig', 'BcSetDialogs', '置允许脚本弹窗', 'SetScriptDialogs', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetDialogs', '取允许脚本弹窗', 'GetScriptDialogs', DT.bool, []);
m('BrowserConfig', 'BcSetNewWinMode', '置新窗口模式', 'SetNewWindowMode', DT.bool, [{ name: '模式', type: DT.text }]);
m('BrowserConfig', 'BcGetNewWinMode', '取新窗口模式', 'GetNewWindowMode', DT.text, []);
m('BrowserConfig', 'BcSetDownloadDir', '置下载目录', 'SetDownloadDir', DT.bool, [{ name: '目录', type: DT.text }]);
m('BrowserConfig', 'BcGetDownloadDir', '取下载目录', 'GetDownloadDir', DT.text, []);
m('BrowserConfig', 'BcSetBrowserAccel', '置允许浏览器快捷键', 'SetBrowserAcceleratorKeys', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetBrowserAccel', '取允许浏览器快捷键', 'GetBrowserAcceleratorKeys', DT.bool, []);
m('BrowserConfig', 'BcSetPasswordAutosave', '置允许密码保存', 'SetPasswordAutosave', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetPasswordAutosave', '取允许密码保存', 'GetPasswordAutosave', DT.bool, []);
m('BrowserConfig', 'BcSetAutofill', '置允许自动填充', 'SetGeneralAutofill', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetAutofill', '取允许自动填充', 'GetGeneralAutofill', DT.bool, []);
m('BrowserConfig', 'BcSetPinchZoom', '置允许捏合缩放', 'SetPinchZoom', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetPinchZoom', '取允许捏合缩放', 'GetPinchZoom', DT.bool, []);
m('BrowserConfig', 'BcSetSwipeNav', '置允许滑动导航', 'SetSwipeNavigation', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetSwipeNav', '取允许滑动导航', 'GetSwipeNavigation', DT.bool, []);
m('BrowserConfig', 'BcSetHiddenPdfToolbar', '置隐藏PDF工具栏项', 'SetHiddenPdfToolbarItems', DT.bool, [{ name: '掩码', type: DT.int }]);
m('BrowserConfig', 'BcGetHiddenPdfToolbar', '取隐藏PDF工具栏项', 'GetHiddenPdfToolbarItems', DT.int, []);
m('BrowserConfig', 'BcSetReputationChecking', '置要求信誉检查', 'SetReputationCheckingRequired', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetReputationChecking', '取要求信誉检查', 'GetReputationCheckingRequired', DT.bool, []);
m('BrowserConfig', 'BcSetNonClientRegion', '置非客户区支持', 'SetNonClientRegionSupport', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('BrowserConfig', 'BcGetNonClientRegion', '取非客户区支持', 'GetNonClientRegionSupport', DT.bool, []);
m('BrowserConfig', 'BcSetProfileName', '置配置名称', 'SetProfileName', DT.bool, [{ name: '名称', type: DT.text }]);
m('BrowserConfig', 'BcGetProfileName', '取配置名称', 'GetProfileName', DT.text, []);
m('BrowserConfig', 'BcSetUserTag', '置用户标识', 'SetUserTag', DT.bool, [{ name: '标识', type: DT.text }]);
m('BrowserConfig', 'BcGetUserTag', '取用户标识', 'GetUserTag', DT.text, []);
m('BrowserConfig', 'BcSetExtraData', '置额外数据', 'SetExtraData', DT.bool, [{ name: 'JSON文本', type: DT.text }]);
m('BrowserConfig', 'BcGetExtraData', '取额外数据', 'GetExtraData', DT.text, []);

// ---- AdvancedController ----
ctor('AdvancedController', '高级控制器'); dtor('AdvancedController', '高级控制器'); copy('AdvancedController', '高级控制器');
m('AdvancedController', 'AdvIsEmpty', '是否为空', 'IsEmpty', DT.bool, []);
m('AdvancedController', 'AdvGetBrowser', '取浏览器', 'GetBrowser', CLS.Browser, []);
m('AdvancedController', 'AdvGetDeveloperDOM', '取开发者DOM', 'GetDeveloperDOM', CLS.DeveloperDOM, []);
m('AdvancedController', 'AdvClearRef', '置空', 'Clear', DT.bool, []);
m('AdvancedController', 'AdvCleanData', '清理数据', 'CleanData', DT.bool, []);
// resource filters
m('AdvancedController', 'AdvFilterModify', '过滤器_修改内容', 'FilterModifyContent', DT.bool, [{ name: '匹配模式', type: DT.int }, { name: '目标地址', type: DT.text }, { name: '替换模式', type: DT.int }, { name: '目标文本', type: DT.text }, { name: '替换文本', type: DT.text }]);
m('AdvancedController', 'AdvFilterCancelModify', '过滤器_取消修改内容', 'FilterCancelModify', DT.bool, [{ name: '目标地址', type: DT.text }]);
m('AdvancedController', 'AdvFilterCancelAllModify', '过滤器_取消全部修改内容', 'FilterCancelAllModify', DT.bool, []);
m('AdvancedController', 'AdvFilterReplaceData', '过滤器_替换资源_数据', 'FilterReplaceData', DT.bool, [{ name: '匹配模式', type: DT.int }, { name: '目标地址', type: DT.text }, { name: 'MINI类型', type: DT.text }, { name: '响应协议头', type: DT.text }, { name: '替换的数据', type: DT.text }]);
m('AdvancedController', 'AdvFilterReplaceFile', '过滤器_替换资源_文件', 'FilterReplaceFile', DT.bool, [{ name: '匹配模式', type: DT.int }, { name: '目标地址', type: DT.text }, { name: 'MINI类型', type: DT.text }, { name: '响应协议头', type: DT.text }, { name: '替换的文件', type: DT.text }]);
m('AdvancedController', 'AdvFilterCancelReplace', '过滤器_取消替换资源', 'FilterCancelReplace', DT.bool, [{ name: '目标地址', type: DT.text }]);
m('AdvancedController', 'AdvFilterCancelAllReplace', '过滤器_取消全部替换资源', 'FilterCancelAllReplace', DT.bool, []);
m('AdvancedController', 'AdvWebSocketEnable', 'WebSocket_启用拦截', 'EnableWebSocketIntercept', DT.bool, [{ name: '启用', type: DT.bool }]);
// proxy
m('AdvancedController', 'AdvSetProxy', '高级_设置代理', 'SetProxy', DT.bool, [{ name: '代理地址', type: DT.text }, { name: '代理账号', type: DT.text }, { name: '代理密码', type: DT.text }]);
m('AdvancedController', 'AdvClearProxy', '高级_清空代理', 'ClearProxy', DT.bool, []);
// execution environment / JS
m('AdvancedController', 'AdvEnableExecEnv', '高级_启用执行环境', 'EnableExecutionContext', DT.bool, [{ name: '启用', type: DT.bool }]);
m('AdvancedController', 'AdvGetEnvList', '高级_取当前环境ID清单', 'GetExecutionContextList', DT.text, []);
m('AdvancedController', 'AdvExecJS', '高级_执行JS', 'ExecuteJS', DT.text, [{ name: 'JS文本', type: DT.text }, { name: '环境ID', type: DT.int }]);
m('AdvancedController', 'AdvExecJSFrameId', '高级_执行JS_框架ID', 'ExecuteJSByFrameId', DT.text, [{ name: 'JS文本', type: DT.text }, { name: '框架ID', type: DT.text }]);
m('AdvancedController', 'AdvExecJSFrameIndex', '高级_执行JS_框架序号', 'ExecuteJSByFrameIndex', DT.text, [{ name: 'JS文本', type: DT.text }, { name: '框架序号', type: DT.int }]);
m('AdvancedController', 'AdvExecJSAllFrames', '高级_执行JS_全部框架', 'ExecuteJSAllFrames', DT.text, [{ name: 'JS文本', type: DT.text }]);
m('AdvancedController', 'AdvExecJSMainFrame', '高级_执行JS_主框架', 'ExecuteJSMainFrame', DT.text, [{ name: 'JS文本', type: DT.text }]);
// input events
m('AdvancedController', 'AdvSendTouch', '高级_发送触摸事件', 'SendTouchEvent', DT.bool, [{ name: '类型', type: DT.int }, { name: '横坐标', type: DT.int }, { name: '纵坐标', type: DT.int }, { name: '修饰符', type: DT.int }]);
m('AdvancedController', 'AdvTouchDown', '高级触摸_按下', 'TouchDown', DT.bool, [{ name: '横坐标', type: DT.int }, { name: '纵坐标', type: DT.int }]);
m('AdvancedController', 'AdvTouchClick', '高级触摸_单击', 'TouchClick', DT.bool, [{ name: '横坐标', type: DT.int }, { name: '纵坐标', type: DT.int }, { name: '单击延时', type: DT.int }]);
m('AdvancedController', 'AdvTouchUp', '高级触摸_放开', 'TouchUp', DT.bool, [{ name: '横坐标', type: DT.int }, { name: '纵坐标', type: DT.int }]);
m('AdvancedController', 'AdvTouchCancel', '高级触摸_取消', 'TouchCancel', DT.bool, [{ name: '横坐标', type: DT.int }, { name: '纵坐标', type: DT.int }]);
m('AdvancedController', 'AdvTouchMove', '高级触摸_移动', 'TouchMove', DT.bool, [{ name: '横坐标', type: DT.int }, { name: '纵坐标', type: DT.int }]);
m('AdvancedController', 'AdvSendKey', '高级_发送键盘事件', 'SendKeyEvent', DT.bool, [{ name: '类型', type: DT.text }, { name: '修饰键', type: DT.int }, { name: '文本', type: DT.text }, { name: '未修饰文本', type: DT.text }, { name: '关键标识符', type: DT.text }, { name: '代码', type: DT.text }, { name: '按键', type: DT.text }, { name: '系统虚拟键代码', type: DT.int }, { name: '本机虚拟键代码', type: DT.int }, { name: '自动重复', type: DT.bool }, { name: '是否为键盘', type: DT.bool }, { name: '是否为系统', type: DT.bool }, { name: '键盘位置', type: DT.int }]);
m('AdvancedController', 'AdvKeyDown', '高级键盘_按下', 'KeyDown', DT.bool, [{ name: '键代码', type: DT.int }, { name: '修饰键', type: DT.int }, { name: '是否为键盘', type: DT.bool }]);
m('AdvancedController', 'AdvKeyClick', '高级键盘_单击', 'KeyClick', DT.bool, [{ name: '键代码', type: DT.int }, { name: '修饰键', type: DT.int }, { name: '单击延时', type: DT.int }, { name: '是否为键盘', type: DT.bool }]);
m('AdvancedController', 'AdvKeyUp', '高级键盘_放开', 'KeyUp', DT.bool, [{ name: '键代码', type: DT.int }, { name: '修饰键', type: DT.int }, { name: '是否为键盘', type: DT.bool }]);
m('AdvancedController', 'AdvKeyInputText', '高级键盘_输入文本', 'KeyInputText', DT.bool, [{ name: '文本', type: DT.text }, { name: '逐字输入延时', type: DT.int }]);
m('AdvancedController', 'AdvKeyInputChar', '高级键盘_输入字符', 'KeyInputChar', DT.bool, [{ name: '文本', type: DT.text }]);
m('AdvancedController', 'AdvSendMouse', '高级_发送鼠标事件', 'SendMouseEvent', DT.bool, [{ name: '类型', type: DT.text }, { name: '横坐标', type: DT.int }, { name: '纵坐标', type: DT.int }, { name: '修饰键', type: DT.int }, { name: '按键文本', type: DT.text }, { name: '按键集', type: DT.int }, { name: '点击次数', type: DT.int }, { name: 'CSS像素横坐标', type: DT.int }, { name: 'CSS像素纵坐标', type: DT.int }, { name: '指针类型', type: DT.text }]);
m('AdvancedController', 'AdvMouseDown', '高级鼠标_按下', 'MouseDown', DT.bool, [{ name: '横坐标', type: DT.int }, { name: '纵坐标', type: DT.int }, { name: '按键类型', type: DT.int }]);
m('AdvancedController', 'AdvMouseClick', '高级鼠标_单击', 'MouseClick', DT.bool, [{ name: '横坐标', type: DT.int }, { name: '纵坐标', type: DT.int }, { name: '按键类型', type: DT.int }, { name: '单击延时', type: DT.int }]);
m('AdvancedController', 'AdvMouseUp', '高级鼠标_放开', 'MouseUp', DT.bool, [{ name: '横坐标', type: DT.int }, { name: '纵坐标', type: DT.int }, { name: '按键类型', type: DT.int }]);
m('AdvancedController', 'AdvMouseWheel', '高级鼠标_滚轮滚动', 'MouseWheel', DT.bool, [{ name: '横坐标', type: DT.int }, { name: '纵坐标', type: DT.int }, { name: '横向滚动', type: DT.int }, { name: '纵向滚动', type: DT.int }]);
m('AdvancedController', 'AdvMouseMove', '高级鼠标_移动', 'MouseMove', DT.bool, [{ name: '横坐标', type: DT.int }, { name: '纵坐标', type: DT.int }]);
m('AdvancedController', 'AdvSetTouchEmulation', '高级_设置触发鼠标触摸事件', 'SetEmitTouchEventsForMouse', DT.bool, [{ name: '启用', type: DT.bool }, { name: '配置', type: DT.int }]);
// screenshot
m('AdvancedController', 'AdvScreenshot', '高级_网页截图', 'Screenshot', DT.bool, [{ name: '格式类型', type: DT.text }, { name: '截图质量', type: DT.int }, { name: '左', type: DT.int }, { name: '上', type: DT.int }, { name: '宽', type: DT.int }, { name: '高', type: DT.int }, { name: '缩放', type: DT.int }, { name: '是否表面', type: DT.bool }, { name: '是否包括视窗以外', type: DT.bool }, { name: '文件路径', type: DT.text }]);
// devtools messages
m('AdvancedController', 'AdvDevExec', '开发者消息_执行方法', 'DevToolsExecuteMethod', DT.int, [{ name: '方法文本', type: DT.text }, { name: '参数JSON', type: DT.text }]);
m('AdvancedController', 'AdvDevSend', '开发者消息_发送消息', 'DevToolsSendMessage', DT.bool, [{ name: '消息文本', type: DT.text }]);
m('AdvancedController', 'AdvDevEnable', '开发者消息_启用监管者事件', 'DevToolsEnableEvents', DT.bool, []);
m('AdvancedController', 'AdvDevDisable', '开发者消息_关闭监管者事件', 'DevToolsDisableEvents', DT.bool, []);
m('AdvancedController', 'AdvDebugEnable', '高级_调试启用', 'DebugEnable', DT.bool, []);
m('AdvancedController', 'AdvDebugDisable', '高级_调试禁用', 'DebugDisable', DT.bool, []);
m('AdvancedController', 'AdvDebugSetBreakpoint', '高级_调试设置断点', 'DebugSetBreakpoint', DT.text, [{ name: '脚本地址', type: DT.text }, { name: '行号', type: DT.int }, { name: '列号', type: DT.int, optional: true }]);
m('AdvancedController', 'AdvDebugRemoveBreakpoint', '高级_调试移除断点', 'DebugRemoveBreakpoint', DT.bool, [{ name: '断点ID', type: DT.text }]);
m('AdvancedController', 'AdvDebugPauseOnExceptions', '高级_调试异常暂停', 'DebugPauseOnExceptions', DT.bool, [{ name: '模式', type: DT.int }]);
m('AdvancedController', 'AdvDebugContinue', '高级_调试继续', 'DebugContinue', DT.bool, []);
m('AdvancedController', 'AdvDebugPause', '高级_调试暂停', 'DebugPause', DT.bool, []);
m('AdvancedController', 'AdvDebugStepOver', '高级_调试单步跳过', 'DebugStepOver', DT.bool, []);
m('AdvancedController', 'AdvDebugStepInto', '高级_调试单步进入', 'DebugStepInto', DT.bool, []);
m('AdvancedController', 'AdvDebugStepOut', '高级_调试单步跳出', 'DebugStepOut', DT.bool, []);
m('AdvancedController', 'AdvDebugEvaluate', '高级_调试求值', 'DebugEvaluate', DT.text, [{ name: '表达式', type: DT.text }, { name: '调用帧索引', type: DT.int, optional: true }]);
m('AdvancedController', 'AdvDebugGetPause', '高级_调试取暂停信息', 'DebugGetPauseInfo', DT.text, []);
m('AdvancedController', 'AdvNetEmulate', '高级_网络_模拟条件', 'NetworkEmulateConditions', DT.bool, [{ name: '离线', type: DT.bool }, { name: '延迟毫秒', type: DT.int }, { name: '下载KBps', type: DT.int }, { name: '上传KBps', type: DT.int }]);
m('AdvancedController', 'AdvNetBlockURLs', '高级_网络_阻断地址', 'NetworkSetBlockedURLs', DT.bool, [{ name: '地址列表', type: DT.text }]);
m('AdvancedController', 'AdvNetExtraHeaders', '高级_网络_设置附加请求头', 'NetworkSetExtraHeaders', DT.bool, [{ name: '请求头JSON', type: DT.text }]);
m('AdvancedController', 'AdvNetGetResponseBody', '高级_网络_取响应体', 'NetworkGetResponseBody', DT.text, [{ name: '请求ID', type: DT.text }]);
m('AdvancedController', 'AdvLogEnable', '高级_日志启用', 'DebugLogEnable', DT.bool, [{ name: '启用', type: DT.bool }]);
m('AdvancedController', 'AdvLogClear', '高级_日志清空', 'DebugLogClear', DT.bool, []);
m('AdvancedController', 'AdvLogGet', '高级_日志取', 'DebugLogGet', DT.text, [{ name: '最大条数', type: DT.int, optional: true }, { name: '关键字', type: DT.text, optional: true }]);
m('AdvancedController', 'AdvLogExport', '高级_日志导出', 'DebugLogExport', DT.bool, [{ name: '文件路径', type: DT.text }]);
m('AdvancedController', 'AdvLogExportHAR', '高级_日志导出HAR', 'DebugLogExportHAR', DT.bool, [{ name: '文件路径', type: DT.text }]);
m('AdvancedController', 'AdvLogSetRedact', '高级_日志置脱敏', 'DebugLogSetRedact', DT.bool, [{ name: '启用', type: DT.bool, optional: true }]);
m('AdvancedController', 'AdvPerfEnable', '高级_性能启用', 'PerformanceEnable', DT.bool, [{ name: '启用', type: DT.bool }]);
m('AdvancedController', 'AdvPerfGetMetrics', '高级_性能取指标', 'PerformanceGetMetrics', DT.text, []);
m('AdvancedController', 'AdvPageMetrics', '高级_页面性能取指标', 'PagePerformanceMetrics', DT.text, []);
m('AdvancedController', 'AdvFileChooserEnable', '高级_文件选择启用', 'FileChooserEnable', DT.bool, [{ name: '启用', type: DT.bool }]);
m('AdvancedController', 'AdvFileChooserGetState', '高级_文件选择取状态', 'FileChooserGetState', DT.text, []);
m('AdvancedController', 'AdvFileChooserSetFiles', '高级_文件选择设置文件', 'FileChooserSetFiles', DT.bool, [{ name: '文件列表JSON', type: DT.text }]);
m('AdvancedController', 'AdvFileChooserCancel', '高级_文件选择取消', 'FileChooserCancel', DT.bool, []);

// ---- FormFill ----
ctor('FormFill', '填表框架'); dtor('FormFill', '填表框架'); copy('FormFill', '填表框架');
m('FormFill', 'FfIsEmpty', '是否为空', 'IsEmpty', DT.bool, []);
m('FormFill', 'FfIsValid', '是否有效', 'IsValid', DT.bool, []);
m('FormFill', 'FfIsMain', '是否为主框架', 'IsMain', DT.bool, []);
m('FormFill', 'FfIsFocused', '是否为焦点框架', 'IsFocused', DT.bool, []);
m('FormFill', 'FfGetUrl', '取地址', 'GetUrl', DT.text, []);
m('FormFill', 'FfGetFrameId', '取框架ID', 'GetIdentifier', DT.text, []);
m('FormFill', 'FfGetFrameName', '取框架名', 'GetName', DT.text, []);
m('FormFill', 'FfGetBrowser', '取浏览器', 'GetBrowser', CLS.Browser, []);
m('FormFill', 'FfGetFrame', '取框架', 'GetFrame', CLS.Frame, []);
m('FormFill', 'FfGetFormFill', '取填表框架', 'GetFormFill', CLS.FormFill, []);
m('FormFill', 'FfClear', '置空', 'Clear', DT.bool, []);
m('FormFill', 'FfExecJS', '执行JS代码', 'ExecuteJS', DT.bool, [{ name: '执行代码', type: DT.text }, { name: '脚本地址', type: DT.text, optional: true }, { name: '开始行', type: DT.int, optional: true }]);
m('FormFill', 'FfExecJSRet', '执行JS代码_带返回值', 'ExecuteJSWithResult', DT.text, [{ name: '执行代码', type: DT.text }, { name: '脚本地址', type: DT.text, optional: true }, { name: '开始行', type: DT.int, optional: true }]);
m('FormFill', 'FfTriggerEvent', '触发元素事件', 'TriggerElementEvent', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }, { name: '事件名', type: DT.text }, { name: '按键代码', type: DT.int, optional: true }]);
m('FormFill', 'FfClick', '点击元素', 'ClickElement', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }]);
m('FormFill', 'FfScrollTo', '滚动到元素', 'ScrollToElement', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }, { name: '是否顶端对齐', type: DT.bool }]);
m('FormFill', 'FfExists', '元素是否存在', 'ElementExists', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }]);
m('FormFill', 'FfGetInnerHTML', '取元素内代码', 'GetInnerHTML', DT.text, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }]);
m('FormFill', 'FfGetOuterHTML', '取元素外代码', 'GetOuterHTML', DT.text, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }]);
m('FormFill', 'FfGetValue', '取元素内容', 'GetValue', DT.text, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }]);
m('FormFill', 'FfGetInnerText', '取元素内文本', 'GetInnerText', DT.text, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }]);
m('FormFill', 'FfGetOuterText', '取元素外文本', 'GetOuterText', DT.text, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }]);
m('FormFill', 'FfGetAttr', '取元素属性', 'GetAttribute', DT.text, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }, { name: '元素名', type: DT.text }]);
m('FormFill', 'FfGetChecked', '取元素选择框', 'GetChecked', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }]);
m('FormFill', 'FfGetSelectedIndex', '取元素选择项', 'GetSelectedIndex', DT.int, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }]);
m('FormFill', 'FfGetPoint', '取元素坐标', 'GetElementPoint', DT.text, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }]);
m('FormFill', 'FfSetFocus', '置元素焦点', 'SetFocus', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }, { name: '是否焦点', type: DT.bool }]);
m('FormFill', 'FfSetInnerHTML', '置元素内代码', 'SetInnerHTML', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }, { name: '代码文本', type: DT.text }]);
m('FormFill', 'FfSetOuterHTML', '置元素外代码', 'SetOuterHTML', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }, { name: '代码文本', type: DT.text }]);
m('FormFill', 'FfSetValue', '置元素内容', 'SetValue', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }, { name: '内容', type: DT.text }]);
m('FormFill', 'FfSetInnerText', '置元素内文本', 'SetInnerText', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }, { name: '文本', type: DT.text }]);
m('FormFill', 'FfSetOuterText', '置元素外文本', 'SetOuterText', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }, { name: '文本', type: DT.text }]);
m('FormFill', 'FfSetAttr', '置元素属性', 'SetAttribute', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }, { name: '元素名', type: DT.text }, { name: '值', type: DT.text }]);
m('FormFill', 'FfSetChecked', '置元素选择框', 'SetChecked', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }, { name: '选择', type: DT.bool }]);
m('FormFill', 'FfSetSelectedIndex', '置元素选择项', 'SetSelectedIndex', DT.bool, [{ name: '选择器', type: DT.text }, { name: '索引', type: DT.int, optional: true }, { name: '选择项', type: DT.int }]);

// ---- DeveloperDOM ----
ctor('DeveloperDOM', '开发者DOM'); dtor('DeveloperDOM', '开发者DOM'); copy('DeveloperDOM', '开发者DOM');
m('DeveloperDOM', 'DdIsEmpty', '是否为空', 'IsEmpty', DT.bool, []);
m('DeveloperDOM', 'DdClear', '置空', 'Clear', DT.bool, []);
m('DeveloperDOM', 'DdEnable', '启用', 'Enable', DT.bool, [{ name: '包括空格', type: DT.text, optional: true }]);
m('DeveloperDOM', 'DdDisable', '禁用', 'Disable', DT.bool, []);
m('DeveloperDOM', 'DdGetDocument', '枚举DOM', 'GetDocument', DT.text, [{ name: '深度', type: DT.int }, { name: '穿透', type: DT.bool, optional: true }]);
m('DeveloperDOM', 'DdGetRootNodeId', '取根节点ID', 'GetRootNodeId', DT.int, []);
m('DeveloperDOM', 'DdQuerySelector', '取节点_查询选择器', 'QuerySelector', DT.int, [{ name: '节点ID', type: DT.int }, { name: '选择器', type: DT.text }]);
m('DeveloperDOM', 'DdQuerySelectorAll', '取全部节点_查询选择器', 'QuerySelectorAll', DT.text, [{ name: '节点ID', type: DT.int }, { name: '选择器', type: DT.text }]);
m('DeveloperDOM', 'DdGetAttributes', '取节点属性', 'GetAttributes', DT.text, [{ name: '节点ID', type: DT.int }]);
m('DeveloperDOM', 'DdGetOuterHTML', '取节点源码', 'GetOuterHTML', DT.text, [{ name: '节点ID', type: DT.int }]);
m('DeveloperDOM', 'DdGetContainer', '取节点容器', 'GetContainerForNode', DT.int, [{ name: '节点ID', type: DT.int }, { name: '容器名', type: DT.text, optional: true }]);
m('DeveloperDOM', 'DdRemoveNode', '移除节点', 'RemoveNode', DT.bool, [{ name: '节点ID', type: DT.int }]);
m('DeveloperDOM', 'DdRemoveAttribute', '移除节点属性', 'RemoveAttribute', DT.bool, [{ name: '节点ID', type: DT.int }, { name: '属性名', type: DT.text }]);
m('DeveloperDOM', 'DdPerformSearch', '预查找文本', 'PerformSearch', DT.text, [{ name: '查询文本', type: DT.text }, { name: 'includeUserAgentShadowDOM', type: DT.bool, optional: true }]);
m('DeveloperDOM', 'DdGetSearchResults', '取查找文本', 'GetSearchResults', DT.text, [{ name: '查找ID', type: DT.text }, { name: '开始索引', type: DT.int }, { name: '结束索引', type: DT.int }]);
m('DeveloperDOM', 'DdDiscardSearchResults', '清除查找', 'DiscardSearchResults', DT.bool, [{ name: '查找ID', type: DT.text }]);
m('DeveloperDOM', 'DdFocus', '置焦点元素', 'Focus', DT.bool, [{ name: '节点ID', type: DT.int }]);
m('DeveloperDOM', 'DdSetNodeName', '置节点名', 'SetNodeName', DT.int, [{ name: '节点ID', type: DT.int }, { name: '名', type: DT.text }]);
m('DeveloperDOM', 'DdSetAttributeValue', '置节点属性值', 'SetAttributeValue', DT.bool, [{ name: '节点ID', type: DT.int }, { name: '属性名', type: DT.text }, { name: '值', type: DT.text }]);
m('DeveloperDOM', 'DdSetAttributesAsText', '置节点属性文本', 'SetAttributesAsText', DT.bool, [{ name: '节点ID', type: DT.int }, { name: '属性名', type: DT.text }, { name: '文本', type: DT.text }]);
m('DeveloperDOM', 'DdSetOuterHTML', '置节点源码', 'SetOuterHTML', DT.bool, [{ name: '节点ID', type: DT.int }, { name: '源码文本', type: DT.text }]);
m('DeveloperDOM', 'DdSetNodeValue', '置节点值', 'SetNodeValue', DT.bool, [{ name: '节点ID', type: DT.int }, { name: '值', type: DT.text }]);
m('DeveloperDOM', 'DdGetComputedStyle', '取计算样式', 'GetComputedStyle', DT.text, [{ name: '节点ID', type: DT.int }]);
m('DeveloperDOM', 'DdGetMatchedStyles', '取匹配样式', 'GetMatchedStyles', DT.text, [{ name: '节点ID', type: DT.int }]);
m('DeveloperDOM', 'DdGetBoxModel', '取盒模型', 'GetBoxModel', DT.text, [{ name: '节点ID', type: DT.int }]);
m('DeveloperDOM', 'DdGetLayoutMetrics', '取页面布局指标', 'GetLayoutMetrics', DT.text, []);
m('DeveloperDOM', 'DdHighlightNode', '高亮节点', 'HighlightNode', DT.bool, [{ name: '节点ID', type: DT.int }, { name: '持续时间毫秒', type: DT.int, optional: true }]);
m('DeveloperDOM', 'DdHideHighlight', '取消高亮', 'HideHighlight', DT.bool, []);

// ---- WebMap ----
ctor('WebMap', '键值表'); dtor('WebMap', '键值表'); copy('WebMap', '键值表');
m('WebMap', 'WmIsEmpty', '是否为空', 'IsEmpty', DT.bool, []);
m('WebMap', 'WmClear', '清空', 'Clear', DT.bool, []);
m('WebMap', 'WmCount', '取数量', 'Count', DT.int, []);
m('WebMap', 'WmExists', '是否存在', 'Exists', DT.bool, [{ name: '键', type: DT.text }]);
m('WebMap', 'WmDelete', '删除', 'Delete', DT.bool, [{ name: '键', type: DT.text }]);
m('WebMap', 'WmGetText', '取文本', 'GetText', DT.text, [{ name: '键', type: DT.text }]);
m('WebMap', 'WmGetInt', '取整数', 'GetInt', DT.int, [{ name: '键', type: DT.text }]);
m('WebMap', 'WmGetDouble', '取小数', 'GetDouble', DT.double, [{ name: '键', type: DT.text }]);
m('WebMap', 'WmGetBool', '取逻辑值', 'GetBool', DT.bool, [{ name: '键', type: DT.text }]);
m('WebMap', 'WmGetKeys', '取键列表', 'GetKeys', CLS.WebList, []);
m('WebMap', 'WmGetMap', '取键值表', 'GetMap', CLS.WebMap, [{ name: '键', type: DT.text }]);
m('WebMap', 'WmGetList', '取列表', 'GetList', CLS.WebList, [{ name: '键', type: DT.text }]);
m('WebMap', 'WmGetJson', '取JSON', 'GetJSON', DT.text, [{ name: '键', type: DT.text }]);
m('WebMap', 'WmSetText', '置文本', 'SetText', DT.bool, [{ name: '键', type: DT.text }, { name: '值', type: DT.text }]);
m('WebMap', 'WmSetInt', '置整数', 'SetInt', DT.bool, [{ name: '键', type: DT.text }, { name: '值', type: DT.int }]);
m('WebMap', 'WmSetDouble', '置小数', 'SetDouble', DT.bool, [{ name: '键', type: DT.text }, { name: '值', type: DT.double }]);
m('WebMap', 'WmSetBool', '置逻辑值', 'SetBool', DT.bool, [{ name: '键', type: DT.text }, { name: '值', type: DT.bool }]);
m('WebMap', 'WmSetNull', '置空值', 'SetNull', DT.bool, [{ name: '键', type: DT.text }]);
m('WebMap', 'WmSetJson', '置JSON', 'SetJSON', DT.bool, [{ name: '键', type: DT.text }, { name: 'JSON文本', type: DT.text }]);
m('WebMap', 'WmFromJson', '从JSON载入', 'FromJSON', DT.bool, [{ name: 'JSON文本', type: DT.text }]);
m('WebMap', 'WmToJson', '到JSON', 'ToJSON', DT.text, []);
m('WebMap', 'WmToText', '到文本', 'ToText', DT.text, []);
m('WebMap', 'WmMerge', '合并', 'Merge', DT.bool, [{ name: '其他键值表', type: CLS.WebMap }]);
// ---- WebList ----
ctor('WebList', '列表'); dtor('WebList', '列表'); copy('WebList', '列表');
m('WebList', 'WlIsEmpty', '是否为空', 'IsEmpty', DT.bool, []);
m('WebList', 'WlClear', '清空', 'Clear', DT.bool, []);
m('WebList', 'WlCount', '取数量', 'Count', DT.int, []);
m('WebList', 'WlAddText', '添加文本', 'AddText', DT.bool, [{ name: '值', type: DT.text }]);
m('WebList', 'WlAddInt', '添加整数', 'AddInt', DT.bool, [{ name: '值', type: DT.int }]);
m('WebList', 'WlAddDouble', '添加小数', 'AddDouble', DT.bool, [{ name: '值', type: DT.double }]);
m('WebList', 'WlAddBool', '添加逻辑值', 'AddBool', DT.bool, [{ name: '值', type: DT.bool }]);
m('WebList', 'WlAddNull', '添加空值', 'AddNull', DT.bool, []);
m('WebList', 'WlAddJson', '添加JSON', 'AddJSON', DT.bool, [{ name: 'JSON文本', type: DT.text }]);
m('WebList', 'WlInsertText', '插入文本', 'InsertText', DT.bool, [{ name: '索引', type: DT.int }, { name: '值', type: DT.text }]);
m('WebList', 'WlInsertInt', '插入整数', 'InsertInt', DT.bool, [{ name: '索引', type: DT.int }, { name: '值', type: DT.int }]);
m('WebList', 'WlInsertDouble', '插入小数', 'InsertDouble', DT.bool, [{ name: '索引', type: DT.int }, { name: '值', type: DT.double }]);
m('WebList', 'WlInsertBool', '插入逻辑值', 'InsertBool', DT.bool, [{ name: '索引', type: DT.int }, { name: '值', type: DT.bool }]);
m('WebList', 'WlGetText', '取文本', 'GetText', DT.text, [{ name: '索引', type: DT.int }]);
m('WebList', 'WlGetInt', '取整数', 'GetInt', DT.int, [{ name: '索引', type: DT.int }]);
m('WebList', 'WlGetDouble', '取小数', 'GetDouble', DT.double, [{ name: '索引', type: DT.int }]);
m('WebList', 'WlGetBool', '取逻辑值', 'GetBool', DT.bool, [{ name: '索引', type: DT.int }]);
m('WebList', 'WlGetMap', '取键值表', 'GetMap', CLS.WebMap, [{ name: '索引', type: DT.int }]);
m('WebList', 'WlGetList', '取列表', 'GetList', CLS.WebList, [{ name: '索引', type: DT.int }]);
m('WebList', 'WlGetJson', '取JSON', 'GetJSON', DT.text, [{ name: '索引', type: DT.int }]);
m('WebList', 'WlSetText', '置文本', 'SetText', DT.bool, [{ name: '索引', type: DT.int }, { name: '值', type: DT.text }]);
m('WebList', 'WlSetInt', '置整数', 'SetInt', DT.bool, [{ name: '索引', type: DT.int }, { name: '值', type: DT.int }]);
m('WebList', 'WlSetDouble', '置小数', 'SetDouble', DT.bool, [{ name: '索引', type: DT.int }, { name: '值', type: DT.double }]);
m('WebList', 'WlSetBool', '置逻辑值', 'SetBool', DT.bool, [{ name: '索引', type: DT.int }, { name: '值', type: DT.bool }]);
m('WebList', 'WlSetNull', '置空值', 'SetNull', DT.bool, [{ name: '索引', type: DT.int }]);
m('WebList', 'WlSetJson', '置JSON', 'SetJSON', DT.bool, [{ name: '索引', type: DT.int }, { name: 'JSON文本', type: DT.text }]);
m('WebList', 'WlDelete', '删除', 'Delete', DT.bool, [{ name: '索引', type: DT.int }]);
m('WebList', 'WlFromJson', '从JSON载入', 'FromJSON', DT.bool, [{ name: 'JSON文本', type: DT.text }]);
m('WebList', 'WlToJson', '到JSON', 'ToJSON', DT.text, []);
m('WebList', 'WlToText', '到文本', 'ToText', DT.text, []);
m('WebList', 'WlFindText', '查找文本', 'FindText', DT.int, [{ name: '值', type: DT.text }, { name: '起始索引', type: DT.int, optional: true }]);
m('WebList', 'WlJoinText', '连接文本', 'JoinText', DT.text, [{ name: '分隔符', type: DT.text }]);

// ---- UserProfile ----
ctor('UserProfile', '用户数据'); dtor('UserProfile', '用户数据'); copy('UserProfile', '用户数据');
m('UserProfile', 'UpIsEmpty', '是否为空', 'IsEmpty', DT.bool, []);
m('UserProfile', 'UpClear', '置空', 'Clear', DT.bool, []);
m('UserProfile', 'UpGetName', '取名称', 'GetProfileName', DT.text, []);
m('UserProfile', 'UpIsInPrivate', '是否无痕', 'IsInPrivateModeEnabled', DT.bool, []);
m('UserProfile', 'UpGetPath', '取路径', 'GetProfilePath', DT.text, []);
m('UserProfile', 'UpGetDownloadDir', '取默认下载目录', 'GetDefaultDownloadFolderPath', DT.text, []);
m('UserProfile', 'UpSetDownloadDir', '置默认下载目录', 'SetDefaultDownloadFolderPath', DT.bool, [{ name: '目录', type: DT.text }]);
m('UserProfile', 'UpGetColorScheme', '取主题色', 'GetPreferredColorScheme', DT.int, []);
m('UserProfile', 'UpSetColorScheme', '置主题色', 'SetPreferredColorScheme', DT.bool, [{ name: '主题色', type: DT.int }]);
m('UserProfile', 'UpGetTracking', '取跟踪防护级别', 'GetPreferredTrackingPreventionLevel', DT.int, []);
m('UserProfile', 'UpSetTracking', '置跟踪防护级别', 'SetPreferredTrackingPreventionLevel', DT.bool, [{ name: '级别', type: DT.int }]);
m('UserProfile', 'UpGetPasswordAutosave', '取密码保存', 'GetPasswordAutosave', DT.bool, []);
m('UserProfile', 'UpSetPasswordAutosave', '置密码保存', 'SetPasswordAutosave', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('UserProfile', 'UpGetAutofill', '取自动填充', 'GetGeneralAutofill', DT.bool, []);
m('UserProfile', 'UpSetAutofill', '置自动填充', 'SetGeneralAutofill', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('UserProfile', 'UpClearBrowsingData', '清理浏览数据', 'ClearBrowsingData', DT.bool, [{ name: '类型掩码', type: DT.int }]);
m('UserProfile', 'UpSetPermissionState', '置权限状态', 'SetPermissionState', DT.bool, [{ name: '权限类型', type: DT.int }, { name: '来源', type: DT.text }, { name: '状态', type: DT.int }]);
m('UserProfile', 'UpGetPermissionSettingsJSON', '取权限设置JSON', 'GetPermissionSettingsJSON', DT.text, []);
m('UserProfile', 'UpAddExtension', '添加扩展', 'AddBrowserExtension', DT.text, [{ name: '目录', type: DT.text }]);
m('UserProfile', 'UpGetExtensionsJSON', '取扩展列表JSON', 'GetBrowserExtensionsJSON', DT.text, []);
m('UserProfile', 'UpRemoveExtension', '移除扩展', 'RemoveBrowserExtension', DT.bool, [{ name: '扩展ID', type: DT.text }]);
m('UserProfile', 'UpEnableExtension', '启用扩展', 'EnableBrowserExtension', DT.bool, [{ name: '扩展ID', type: DT.text }, { name: '启用', type: DT.bool }]);
// ---- PrintSettings ----
ctor('PrintSettings', '打印设置'); dtor('PrintSettings', '打印设置'); copy('PrintSettings', '打印设置');
m('PrintSettings', 'PsIsEmpty', '是否为空', 'IsEmpty', DT.bool, []);
m('PrintSettings', 'PsClear', '置空', 'Clear', DT.bool, []);
m('PrintSettings', 'PsGetOrientation', '取方向', 'GetOrientation', DT.int, []);
m('PrintSettings', 'PsSetOrientation', '置方向', 'SetOrientation', DT.bool, [{ name: '方向', type: DT.int }]);
m('PrintSettings', 'PsGetScaleFactor', '取缩放比例', 'GetScaleFactor', DT.double, []);
m('PrintSettings', 'PsSetScaleFactor', '置缩放比例', 'SetScaleFactor', DT.bool, [{ name: '比例', type: DT.double }]);
m('PrintSettings', 'PsGetPageWidth', '取页面宽度', 'GetPageWidth', DT.double, []);
m('PrintSettings', 'PsSetPageWidth', '置页面宽度', 'SetPageWidth', DT.bool, [{ name: '宽度', type: DT.double }]);
m('PrintSettings', 'PsGetPageHeight', '取页面高度', 'GetPageHeight', DT.double, []);
m('PrintSettings', 'PsSetPageHeight', '置页面高度', 'SetPageHeight', DT.bool, [{ name: '高度', type: DT.double }]);
m('PrintSettings', 'PsGetMarginTop', '取上边距', 'GetMarginTop', DT.double, []);
m('PrintSettings', 'PsSetMarginTop', '置上边距', 'SetMarginTop', DT.bool, [{ name: '边距', type: DT.double }]);
m('PrintSettings', 'PsGetMarginBottom', '取下边距', 'GetMarginBottom', DT.double, []);
m('PrintSettings', 'PsSetMarginBottom', '置下边距', 'SetMarginBottom', DT.bool, [{ name: '边距', type: DT.double }]);
m('PrintSettings', 'PsGetMarginLeft', '取左边距', 'GetMarginLeft', DT.double, []);
m('PrintSettings', 'PsSetMarginLeft', '置左边距', 'SetMarginLeft', DT.bool, [{ name: '边距', type: DT.double }]);
m('PrintSettings', 'PsGetMarginRight', '取右边距', 'GetMarginRight', DT.double, []);
m('PrintSettings', 'PsSetMarginRight', '置右边距', 'SetMarginRight', DT.bool, [{ name: '边距', type: DT.double }]);
m('PrintSettings', 'PsGetBackgrounds', '取打印背景', 'GetShouldPrintBackgrounds', DT.bool, []);
m('PrintSettings', 'PsSetBackgrounds', '置打印背景', 'SetShouldPrintBackgrounds', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('PrintSettings', 'PsGetSelectionOnly', '取仅打印选中', 'GetShouldPrintSelectionOnly', DT.bool, []);
m('PrintSettings', 'PsSetSelectionOnly', '置仅打印选中', 'SetShouldPrintSelectionOnly', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('PrintSettings', 'PsGetHeaderFooter', '取打印页眉页脚', 'GetShouldPrintHeaderAndFooter', DT.bool, []);
m('PrintSettings', 'PsSetHeaderFooter', '置打印页眉页脚', 'SetShouldPrintHeaderAndFooter', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('PrintSettings', 'PsGetHeaderTitle', '取页眉标题', 'GetHeaderTitle', DT.text, []);
m('PrintSettings', 'PsSetHeaderTitle', '置页眉标题', 'SetHeaderTitle', DT.bool, [{ name: '标题', type: DT.text }]);
m('PrintSettings', 'PsGetFooterUri', '取页脚地址', 'GetFooterUri', DT.text, []);
m('PrintSettings', 'PsSetFooterUri', '置页脚地址', 'SetFooterUri', DT.bool, [{ name: '地址', type: DT.text }]);
m('PrintSettings', 'PsGetPageRanges', '取页码范围', 'GetPageRanges', DT.text, []);
m('PrintSettings', 'PsSetPageRanges', '置页码范围', 'SetPageRanges', DT.bool, [{ name: '范围', type: DT.text }]);
m('PrintSettings', 'PsGetPagesPerSide', '取每面页数', 'GetPagesPerSide', DT.int, []);
m('PrintSettings', 'PsSetPagesPerSide', '置每面页数', 'SetPagesPerSide', DT.bool, [{ name: '数量', type: DT.int }]);
m('PrintSettings', 'PsGetCopies', '取份数', 'GetCopies', DT.int, []);
m('PrintSettings', 'PsSetCopies', '置份数', 'SetCopies', DT.bool, [{ name: '份数', type: DT.int }]);
m('PrintSettings', 'PsGetCollation', '取逐份', 'GetCollation', DT.int, []);
m('PrintSettings', 'PsSetCollation', '置逐份', 'SetCollation', DT.bool, [{ name: '模式', type: DT.int }]);
m('PrintSettings', 'PsGetColorMode', '取颜色模式', 'GetColorMode', DT.int, []);
m('PrintSettings', 'PsSetColorMode', '置颜色模式', 'SetColorMode', DT.bool, [{ name: '模式', type: DT.int }]);
m('PrintSettings', 'PsGetDuplex', '取双面', 'GetDuplex', DT.int, []);
m('PrintSettings', 'PsSetDuplex', '置双面', 'SetDuplex', DT.bool, [{ name: '模式', type: DT.int }]);
m('PrintSettings', 'PsGetMediaSize', '取介质大小', 'GetMediaSize', DT.int, []);
m('PrintSettings', 'PsSetMediaSize', '置介质大小', 'SetMediaSize', DT.bool, [{ name: '类型', type: DT.int }]);
m('PrintSettings', 'PsGetPrinterName', '取打印机名', 'GetPrinterName', DT.text, []);
m('PrintSettings', 'PsSetPrinterName', '置打印机名', 'SetPrinterName', DT.bool, [{ name: '名称', type: DT.text }]);

// ---- v4.9: shared buffer / host object / SaveAsUI ----
m('Browser', 'BrPostSharedBuffer', '发送共享缓冲区', 'PostSharedBufferToScript', DT.bool, [{ name: '内容', type: DT.text }, { name: '附加JSON', type: DT.text, optional: true }]);
m('Browser', 'BrAddHostObject', '置宿主对象', 'AddHostObjectToScript', DT.bool, [{ name: '名称', type: DT.text }, { name: 'JSON文本', type: DT.text }]);
m('Browser', 'BrRemoveHostObject', '移除宿主对象', 'RemoveHostObjectFromScript', DT.bool, [{ name: '名称', type: DT.text }]);
m('Browser', 'BrShowSaveAsUI', '显示另存为界面', 'ShowSaveAsUI', DT.bool, []);
// ---- SaveAsRequest ----
ctor('SaveAsRequest', '另存为请求'); dtor('SaveAsRequest', '另存为请求'); copy('SaveAsRequest', '另存为请求');
m('SaveAsRequest', 'SrGetMimeType', '取内容类型', 'GetContentMimeType', DT.text, []);
m('SaveAsRequest', 'SrGetKind', '取类型', 'GetKind', DT.int, []);
m('SaveAsRequest', 'SrGetPath', '取保存路径', 'GetSaveAsFilePath', DT.text, []);
m('SaveAsRequest', 'SrSetPath', '置保存路径', 'SetSaveAsFilePath', DT.bool, [{ name: '路径', type: DT.text }]);
m('SaveAsRequest', 'SrGetCancel', '取是否取消', 'GetCancel', DT.bool, []);
m('SaveAsRequest', 'SrSetCancel', '置取消', 'SetCancel', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('SaveAsRequest', 'SrGetSuppressDialog', '取是否抑制默认对话框', 'GetSuppressDefaultDialog', DT.bool, []);
m('SaveAsRequest', 'SrSetSuppressDialog', '抑制默认对话框', 'SetSuppressDefaultDialog', DT.bool, [{ name: '逻辑', type: DT.bool }]);
m('SaveAsRequest', 'SrGetAllowReplace', '取是否允许覆盖', 'GetAllowReplace', DT.bool, []);
m('SaveAsRequest', 'SrSetAllowReplace', '置允许覆盖', 'SetAllowReplace', DT.bool, [{ name: '逻辑', type: DT.bool }]);

// ---- v4.14: environment template / storage state / locator / batch fill / manual takeover ----
ctor('EnvTemplate', '环境模板'); dtor('EnvTemplate', '环境模板'); copy('EnvTemplate', '环境模板');
m('EnvTemplate', 'EtReset', '重置', 'Reset', DT.bool, []);
m('EnvTemplate', 'EtSetProfileName', '置配置名称', 'SetProfileName', DT.bool, [{ name: '名称', type: DT.text }]);
m('EnvTemplate', 'EtGetProfileName', '取配置名称', 'GetProfileName', DT.text, []);
m('EnvTemplate', 'EtSetCacheDir', '置缓存目录', 'SetCacheDir', DT.bool, [{ name: '路径', type: DT.text }]);
m('EnvTemplate', 'EtGetCacheDir', '取缓存目录', 'GetCacheDir', DT.text, []);
m('EnvTemplate', 'EtSetArgs', '置启动参数', 'SetArgs', DT.bool, [{ name: '参数', type: DT.text }]);
m('EnvTemplate', 'EtGetArgs', '取启动参数', 'GetArgs', DT.text, []);
m('EnvTemplate', 'EtSetProxy', '置代理', 'SetProxy', DT.bool, [{ name: '代理地址', type: DT.text }]);
m('EnvTemplate', 'EtGetProxy', '取代理', 'GetProxy', DT.text, []);
m('EnvTemplate', 'EtSetUserAgent', '置UserAgent', 'SetUserAgent', DT.bool, [{ name: 'UserAgent', type: DT.text }]);
m('EnvTemplate', 'EtGetUserAgent', '取UserAgent', 'GetUserAgent', DT.text, []);
m('EnvTemplate', 'EtSetLocale', '置语言', 'SetLocale', DT.bool, [{ name: '语言', type: DT.text }]);
m('EnvTemplate', 'EtGetLocale', '取语言', 'GetLocale', DT.text, []);
m('EnvTemplate', 'EtSetTimezone', '置时区', 'SetTimezone', DT.bool, [{ name: '时区', type: DT.text }]);
m('EnvTemplate', 'EtGetTimezone', '取时区', 'GetTimezone', DT.text, []);
m('EnvTemplate', 'EtSetViewport', '置视口', 'SetViewport', DT.bool, [{ name: '宽', type: DT.int }, { name: '高', type: DT.int }, { name: '缩放', type: DT.double, optional: true }, { name: '移动模式', type: DT.bool, optional: true }]);
m('EnvTemplate', 'EtGetViewportJSON', '取视口JSON', 'GetViewportJSON', DT.text, []);
m('EnvTemplate', 'EtSetGeolocation', '置地理位置', 'SetGeolocation', DT.bool, [{ name: '纬度', type: DT.double }, { name: '经度', type: DT.double }, { name: '精度', type: DT.double, optional: true }]);
m('EnvTemplate', 'EtGetGeolocationJSON', '取地理位置JSON', 'GetGeolocationJSON', DT.text, []);
m('EnvTemplate', 'EtSetDownloadDir', '置下载目录', 'SetDownloadDir', DT.bool, [{ name: '目录', type: DT.text }]);
m('EnvTemplate', 'EtGetDownloadDir', '取下载目录', 'GetDownloadDir', DT.text, []);
m('EnvTemplate', 'EtSetExtraHeadersJSON', '置附加请求头JSON', 'SetExtraHeadersJSON', DT.bool, [{ name: 'JSON对象', type: DT.text }]);
m('EnvTemplate', 'EtGetExtraHeadersJSON', '取附加请求头JSON', 'GetExtraHeadersJSON', DT.text, []);
m('EnvTemplate', 'EtSetPermissionsJSON', '置权限列表JSON', 'SetPermissionsJSON', DT.bool, [{ name: 'JSON数组', type: DT.text }]);
m('EnvTemplate', 'EtGetPermissionsJSON', '取权限列表JSON', 'GetPermissionsJSON', DT.text, []);
m('EnvTemplate', 'EtSetExtensionsJSON', '置扩展列表JSON', 'SetExtensionsJSON', DT.bool, [{ name: 'JSON数组', type: DT.text }]);
m('EnvTemplate', 'EtGetExtensionsJSON', '取扩展列表JSON', 'GetExtensionsJSON', DT.text, []);
m('EnvTemplate', 'EtSetUserTag', '置用户标识', 'SetUserTag', DT.bool, [{ name: '标识', type: DT.text }]);
m('EnvTemplate', 'EtGetUserTag', '取用户标识', 'GetUserTag', DT.text, []);
m('EnvTemplate', 'EtSetExtraData', '置额外数据', 'SetExtraData', DT.bool, [{ name: 'JSON文本', type: DT.text }]);
m('EnvTemplate', 'EtGetExtraData', '取额外数据', 'GetExtraData', DT.text, []);
m('EnvTemplate', 'EtLoadJSON', '从JSON载入', 'LoadJSON', DT.bool, [{ name: 'JSON文本', type: DT.text }]);
m('EnvTemplate', 'EtToJSON', '导出JSON', 'ToJSON', DT.text, []);
m('EnvTemplate', 'EtLoadFile', '从文件载入', 'LoadFile', DT.bool, [{ name: '路径', type: DT.text }]);
m('EnvTemplate', 'EtSaveFile', '保存到文件', 'SaveFile', DT.bool, [{ name: '路径', type: DT.text }]);
m('EnvTemplate', 'EtApply', '应用到浏览器', 'Apply', DT.bool, [{ name: '浏览器', type: CLS.Browser }]);

ctor('Locator', '定位器'); dtor('Locator', '定位器'); copy('Locator', '定位器');
m('Locator', 'LcWait', '等待元素', 'Wait', DT.bool, [{ name: '超时毫秒', type: DT.int, optional: true }]);
m('Locator', 'LcExists', '是否存在', 'Exists', DT.bool, []);
m('Locator', 'LcIsVisible', '是否可见', 'IsVisible', DT.bool, []);
m('Locator', 'LcIsEnabled', '是否可操作', 'IsEnabled', DT.bool, []);
m('Locator', 'LcCount', '匹配数量', 'Count', DT.int, []);
m('Locator', 'LcClick', '点击', 'Click', DT.bool, []);
m('Locator', 'LcFill', '填充', 'Fill', DT.bool, [{ name: '值', type: DT.text }]);
m('Locator', 'LcSelect', '选择', 'Select', DT.bool, [{ name: '值或文本', type: DT.text }]);
m('Locator', 'LcCheck', '勾选', 'Check', DT.bool, [{ name: '勾选', type: DT.bool, optional: true }]);
m('Locator', 'LcUploadFile', '上传文件', 'UploadFile', DT.bool, [{ name: '路径', type: DT.text }]);
m('Locator', 'LcTrigger', '触发事件', 'Trigger', DT.bool, [{ name: '事件名', type: DT.text }]);
m('Locator', 'LcGetText', '取文本', 'GetText', DT.text, []);
m('Locator', 'LcGetValue', '取值', 'GetValue', DT.text, []);
m('Locator', 'LcGetAttr', '取属性', 'GetAttr', DT.text, [{ name: '属性名', type: DT.text }]);
m('Locator', 'LcSetAttr', '置属性', 'SetAttr', DT.bool, [{ name: '属性名', type: DT.text }, { name: '值', type: DT.text }]);
m('Locator', 'LcScrollIntoView', '滚动到', 'ScrollIntoView', DT.bool, [{ name: '顶部对齐', type: DT.bool, optional: true }]);
m('Locator', 'LcGetRectJSON', '取位置JSON', 'GetRectJSON', DT.text, []);
m('Locator', 'LcSetTimeout', '置超时', 'SetTimeout', DT.bool, [{ name: '毫秒', type: DT.int }]);
m('Locator', 'LcGetSpec', '取定位描述', 'GetSpec', DT.text, []);

m('FormFill', 'FfLocate', '创建定位器', 'Locate', CLS.Locator, [{ name: '定位描述JSON或选择器', type: DT.text }]);
m('FormFill', 'FfFillJSON', '批量填表', 'FillJSON', DT.text, [{ name: '字段JSON', type: DT.text }, { name: '超时毫秒', type: DT.int, optional: true }]);

m('Browser', 'BrExportStorageStateJSON', '导出登录态JSON', 'ExportStorageStateJSON', DT.text, []);
m('Browser', 'BrExportStorageStateFile', '导出登录态到文件', 'ExportStorageStateFile', DT.bool, [{ name: '路径', type: DT.text }]);
m('Browser', 'BrImportStorageStateJSON', '导入登录态JSON', 'ImportStorageStateJSON', DT.bool, [{ name: 'JSON文本', type: DT.text }, { name: '导入后刷新', type: DT.bool, optional: true }]);
m('Browser', 'BrImportStorageStateFile', '导入登录态文件', 'ImportStorageStateFile', DT.bool, [{ name: '路径', type: DT.text }, { name: '导入后刷新', type: DT.bool, optional: true }]);
m('Browser', 'BrBatchFormFill', '批量执行填表', 'BatchFormFill', DT.text, [{ name: '数据源JSON或路径', type: DT.text }, { name: '字段JSON', type: DT.text }, { name: '选项JSON', type: DT.text, optional: true }]);
m('Browser', 'BrManualPause', '人工接管暂停', 'ManualPause', DT.bool, [{ name: '原因', type: DT.text, optional: true }, { name: '超时毫秒', type: DT.int, optional: true }]);
m('Browser', 'BrManualResume', '人工接管继续', 'ManualResume', DT.bool, []);
m('Browser', 'BrIsManualPaused', '是否等待人工接管', 'IsManualPaused', DT.bool, []);

// ---- v4.14: hook framework / worker debugging / replay / sign calculator ----
m('AdvancedController', 'AdvHookEnable', '启用Hook框架', 'HookEnable', DT.bool, [{ name: '目标列表', type: DT.text }, { name: '复现模式', type: DT.bool, optional: true }, { name: '固定时间毫秒', type: DT.text, optional: true }, { name: '随机种子', type: DT.int, optional: true }]);
m('AdvancedController', 'AdvHookDisable', '关闭Hook框架', 'HookDisable', DT.bool, []);
m('AdvancedController', 'AdvHookIsEnabled', '是否启用Hook', 'HookIsEnabled', DT.bool, []);
m('AdvancedController', 'AdvHookClearRecords', '清空Hook记录', 'HookClearRecords', DT.bool, []);
m('AdvancedController', 'AdvHookGetRecordsJSON', '取Hook记录JSON', 'HookGetRecordsJSON', DT.text, []);
m('AdvancedController', 'AdvHookExportRecords', '导出Hook记录文件', 'HookExportRecords', DT.bool, [{ name: '路径', type: DT.text }]);
m('AdvancedController', 'AdvHookSetReplace', '置Hook替换函数', 'HookSetReplace', DT.bool, [{ name: '目标', type: DT.text }, { name: '函数体', type: DT.text }]);
m('AdvancedController', 'AdvHookGetConfigJSON', '取Hook配置JSON', 'HookGetConfigJSON', DT.text, []);
m('AdvancedController', 'AdvWorkerEnable', '启用Worker调试', 'WorkerEnable', DT.bool, [{ name: '自动注入Hook', type: DT.bool, optional: true }]);
m('AdvancedController', 'AdvWorkerDisable', '关闭Worker调试', 'WorkerDisable', DT.bool, []);
m('AdvancedController', 'AdvWorkerListJSON', '取Worker目标JSON', 'WorkerListJSON', DT.text, []);
m('AdvancedController', 'AdvWorkerAttach', '附加Worker', 'WorkerAttach', DT.bool, [{ name: '目标ID', type: DT.text }]);
m('AdvancedController', 'AdvWorkerDetach', '分离Worker', 'WorkerDetach', DT.bool, [{ name: '会话ID', type: DT.text }]);
m('AdvancedController', 'AdvWorkerExec', 'Worker执行JS', 'WorkerExec', DT.text, [{ name: '会话ID', type: DT.text }, { name: '脚本', type: DT.text }]);
m('AdvancedController', 'AdvWorkerSearchScripts', '搜索Worker脚本', 'WorkerSearchScripts', DT.text, [{ name: '会话ID', type: DT.text }, { name: '关键字', type: DT.text }]);
m('AdvancedController', 'AdvWorkerGetScriptSource', '取Worker脚本源码', 'WorkerGetScriptSource', DT.text, [{ name: '会话ID', type: DT.text }, { name: '脚本ID', type: DT.text }]);
m('AdvancedController', 'AdvWorkerSetBreakpoint', '设置Worker断点', 'WorkerSetBreakpoint', DT.text, [{ name: '会话ID', type: DT.text }, { name: '地址', type: DT.text }, { name: '行号', type: DT.int }]);
m('AdvancedController', 'AdvWorkerRemoveBreakpoint', '移除Worker断点', 'WorkerRemoveBreakpoint', DT.bool, [{ name: '会话ID', type: DT.text }, { name: '断点ID', type: DT.text }]);
m('AdvancedController', 'AdvWorkerGetStateJSON', '取Worker状态JSON', 'WorkerGetStateJSON', DT.text, []);
m('AdvancedController', 'AdvDebugSearchScripts', '搜索页面脚本', 'DebugSearchScripts', DT.text, [{ name: '关键字', type: DT.text }]);
m('AdvancedController', 'AdvDebugGetScriptSource', '取页面脚本源码', 'DebugGetScriptSource', DT.text, [{ name: '脚本ID', type: DT.text }]);
m('AdvancedController', 'AdvDebugSetBreakpointEx', '设置条件断点', 'DebugSetBreakpointEx', DT.text, [{ name: '地址', type: DT.text }, { name: '行号', type: DT.int }, { name: '条件', type: DT.text, optional: true }, { name: '日志消息', type: DT.text, optional: true }]);
m('AdvancedController', 'AdvDebugGetPauseStackJSON', '取暂停调用栈JSON', 'DebugGetPauseStackJSON', DT.text, []);
m('AdvancedController', 'AdvDebugGetLocalsJSON', '取暂停帧局部变量JSON', 'DebugGetLocalsJSON', DT.text, [{ name: '帧序号', type: DT.int, optional: true }]);
m('AdvancedController', 'AdvDebugSetBlackbox', '设置黑盒脚本', 'DebugSetBlackbox', DT.bool, [{ name: '地址匹配', type: DT.text }, { name: '启用', type: DT.bool, optional: true }]);
m('AdvancedController', 'AdvReplayRequest', '回放请求', 'ReplayRequest', DT.text, [{ name: '请求JSON', type: DT.text }]);
m('AdvancedController', 'AdvReplayCompare', '回放对比', 'ReplayCompare', DT.text, [{ name: '请求A JSON', type: DT.text }, { name: '请求B JSON', type: DT.text }]);
m('AdvancedController', 'AdvSignCalc', '计算签名', 'SignCalc', DT.text, [{ name: '函数源码或路径', type: DT.text }, { name: '参数JSON', type: DT.text }, { name: '超时毫秒', type: DT.int, optional: true }]);
m('AdvancedController', 'AdvSignExport', '导出签名计算器', 'SignExport', DT.bool, [{ name: '名称', type: DT.text }, { name: '函数源码或路径', type: DT.text }, { name: '参数示例JSON', type: DT.text }, { name: '文件路径', type: DT.text }]);
m('AdvancedController', 'AdvSignRunFile', '运行签名文件', 'SignRunFile', DT.text, [{ name: '文件路径', type: DT.text }, { name: '参数JSON', type: DT.text }]);

// ---- v4.14: AppUI dev/comm/shell/window management ----
m('AppUI', 'UiSetDevMode', '开启开发模式', 'SetDevMode', DT.bool, [{ name: '开启', type: DT.bool }, { name: '轮询毫秒', type: DT.int, optional: true }]);
m('AppUI', 'UiReloadApp', '重新加载应用', 'ReloadApp', DT.bool, []);
m('AppUI', 'UiGenerateJSSDK', '生成JSSDK', 'GenerateJSSDK', DT.text, []);
m('AppUI', 'UiGenerateTSDK', '生成TS声明', 'GenerateTSDK', DT.text, []);
m('AppUI', 'UiSetInvokeTimeout', '置RPC默认超时', 'SetInvokeTimeout', DT.bool, [{ name: '毫秒', type: DT.int }]);
m('AppUI', 'UiPushProgress', '推送RPC进度', 'PushProgress', DT.bool, [{ name: '请求ID', type: DT.text }, { name: '已加载', type: DT.int }, { name: '总数', type: DT.int, optional: true }, { name: '消息', type: DT.text, optional: true }]);
m('AppUI', 'UiReplyJSChunk', '分段回复JS', 'ReplyJSChunk', DT.bool, [{ name: '请求ID', type: DT.text }, { name: '文本', type: DT.text }, { name: '结束', type: DT.bool }]);
m('AppUI', 'UiTrayAdd', '添加托盘图标', 'TrayAdd', DT.bool, [{ name: '提示', type: DT.text, optional: true }, { name: '图标路径', type: DT.text, optional: true }]);
m('AppUI', 'UiTraySetTooltip', '置托盘提示', 'TraySetTooltip', DT.bool, [{ name: '提示', type: DT.text }]);
m('AppUI', 'UiTraySetMenu', '置托盘菜单', 'TraySetMenu', DT.bool, [{ name: '菜单JSON', type: DT.text }]);
m('AppUI', 'UiTrayRemove', '移除托盘图标', 'TrayRemove', DT.bool, []);
m('AppUI', 'UiRegisterHotkey', '注册全局热键', 'RegisterHotkey', DT.bool, [{ name: '热键ID', type: DT.int }, { name: '修饰键', type: DT.int }, { name: '虚拟键', type: DT.int }]);
m('AppUI', 'UiUnregisterHotkey', '注销全局热键', 'UnregisterHotkey', DT.bool, [{ name: '热键ID', type: DT.int }]);
m('AppUI', 'UiOpenFileDialog', '选择文件对话框', 'OpenFileDialog', DT.text, [{ name: '标题', type: DT.text, optional: true }, { name: '过滤器', type: DT.text, optional: true }, { name: '多选', type: DT.bool, optional: true }]);
m('AppUI', 'UiSaveFileDialog', '保存文件对话框', 'SaveFileDialog', DT.text, [{ name: '标题', type: DT.text, optional: true }, { name: '过滤器', type: DT.text, optional: true }, { name: '默认名', type: DT.text, optional: true }]);
m('AppUI', 'UiSelectFolderDialog', '选择目录对话框', 'SelectFolderDialog', DT.text, [{ name: '标题', type: DT.text, optional: true }]);
m('AppUI', 'UiNotify', '系统通知', 'Notify', DT.bool, [{ name: '标题', type: DT.text }, { name: '内容', type: DT.text }]);
m('AppUI', 'UiClipboardSetText', '置剪贴板文本', 'ClipboardSetText', DT.bool, [{ name: '文本', type: DT.text }]);
m('AppUI', 'UiClipboardGetText', '取剪贴板文本', 'ClipboardGetText', DT.text, []);
m('AppUI', 'UiSingleInstance', '单实例检测', 'SingleInstance', DT.bool, [{ name: '标识', type: DT.text }]);
m('AppUI', 'UiSendInstanceCommand', '发送单实例命令', 'SendInstanceCommand', DT.bool, [{ name: '标识', type: DT.text }, { name: '参数文本', type: DT.text }]);
m('AppUI', 'UiGetCommandLine', '取命令行', 'GetCommandLine', DT.text, []);
m('AppUI', 'UiGetCommandLineJSON', '取命令行JSON', 'GetCommandLineJSON', DT.text, []);
m('AppUI', 'UiSetEdgeResize', '置边缘缩放', 'SetEdgeResize', DT.bool, [{ name: '启用', type: DT.bool }]);
m('AppUI', 'UiBeginResize', '开始缩放', 'BeginResize', DT.bool, [{ name: '边', type: DT.text }]);
m('AppUI', 'UiSetMaxButtonRect', '置最大化按钮区域', 'SetMaxButtonRect', DT.bool, [{ name: '左', type: DT.int }, { name: '顶', type: DT.int }, { name: '宽', type: DT.int }, { name: '高', type: DT.int }]);
m('AppUI', 'UiGetDPI', '取DPI', 'GetDPI', DT.int, []);
m('AppUI', 'UiSaveWindowState', '保存窗口状态', 'SaveWindowState', DT.bool, [{ name: '路径', type: DT.text }]);
m('AppUI', 'UiLoadWindowState', '载入窗口状态', 'LoadWindowState', DT.bool, [{ name: '路径', type: DT.text }]);
m('AppUI', 'UiSetWindowStateFile', '置窗口状态文件', 'SetWindowStateFile', DT.bool, [{ name: '路径', type: DT.text }]);
m('AppUI', 'UiSetWindowId', '置窗口标识', 'SetWindowId', DT.bool, [{ name: '标识', type: DT.text }]);
m('AppUI', 'UiGetWindowId', '取窗口标识', 'GetWindowId', DT.text, []);
m('AppUI', 'UiListAppWindowsJSON', '取应用窗口列表JSON', 'ListAppWindowsJSON', DT.text, []);
m('AppUI', 'UiAttachOwner', '附加属主窗口', 'AttachOwner', DT.bool, [{ name: '父窗口标识', type: DT.text }]);
m('AppUI', 'UiSetModal', '置窗口模态', 'SetModal', DT.bool, [{ name: '模态', type: DT.bool }]);
m('AppUI', 'UiSendWindowMessage', '发送窗口消息', 'SendWindowMessage', DT.bool, [{ name: '目标标识', type: DT.text }, { name: '事件名', type: DT.text }, { name: '参数JSON', type: DT.text, optional: true }]);
m('AppUI', 'UiBroadcastWindowMessage', '广播窗口消息', 'BroadcastWindowMessage', DT.bool, [{ name: '事件名', type: DT.text }, { name: '参数JSON', type: DT.text, optional: true }]);

// ---- v4.10: unified error / thread task queue ----
m('Browser', 'BrGetLastErrorCode', '取最后错误码', 'GetLastErrorCode', DT.int, []);
m('Browser', 'BrGetLastErrorText', '取最后错误文本', 'GetLastErrorText', DT.text, []);
m('Browser', 'BrClearLastError', '清除最后错误', 'ClearLastError', DT.bool, []);
m('Browser', 'BrTaskSubmit', '任务_提交', 'TaskSubmit', DT.int, [{ name: '操作名', type: DT.text }, { name: '参数1', type: DT.text, optional: true }, { name: '参数2', type: DT.text, optional: true }, { name: '参数3', type: DT.text, optional: true }, { name: '参数4', type: DT.text, optional: true }]);
m('Browser', 'BrTaskWait', '任务_等待', 'TaskWait', DT.bool, [{ name: '任务ID', type: DT.int }, { name: '超时毫秒', type: DT.int, optional: true }]);
m('Browser', 'BrTaskGetResult', '任务_取结果', 'TaskGetResult', DT.text, [{ name: '任务ID', type: DT.int }]);
m('Browser', 'BrTaskGetStatus', '任务_取状态', 'TaskGetStatus', DT.int, [{ name: '任务ID', type: DT.int }]);
m('Browser', 'BrTaskCancel', '任务_取消', 'TaskCancel', DT.bool, [{ name: '任务ID', type: DT.int }]);
m('Browser', 'BrTaskRelease', '任务_释放', 'TaskRelease', DT.bool, [{ name: '任务ID', type: DT.int }]);
m('Browser', 'BrTaskQueueLength', '任务_队列长度', 'TaskQueueLength', DT.int, []);
m('Browser', 'BrTaskExportTrace', '任务_导出轨迹', 'TaskExportTrace', DT.text, [{ name: '包含活动任务', type: DT.bool, optional: true }]);
m('Browser', 'BrTaskSetSnapshotDir', '任务_置失败快照目录', 'TaskSetFailureSnapshotDir', DT.bool, [{ name: '目录', type: DT.text }]);
m('Browser', 'BrTaskSetSnapshotConfig', '任务_置失败快照配置', 'TaskSetFailureSnapshotConfig', DT.bool, [{ name: '截图', type: DT.bool, optional: true }, { name: 'HTML', type: DT.bool, optional: true }, { name: '日志', type: DT.bool, optional: true }, { name: '最大字节', type: DT.int, optional: true }]);
m('Browser', 'BrTaskGetSnapshot', '任务_取失败快照', 'TaskGetFailureSnapshot', DT.text, []);

const BC_EXPLAIN = {
  BrGetConfig: '取浏览器当前配置的副本（浏览器配置对象）',
  BrApplyConfig: '应用浏览器配置；缓存目录/附加启动参数/无痕模式变化会自动重建浏览器',
  BrGetAdvanced: '取当前浏览器的高级控制器对象（资源替换/内容修改、执行环境、输入事件、截图、代理）',
  BrGetAppUI: '取当前浏览器的应用界面外壳对象（窗口控制、JS RPC 桥、Vue/Web 应用加载、主题与导航策略）',
  UiLoadApp: '将本地前端构建目录映射到虚拟域名并导航入口；默认域名 app.local，默认入口 index.html；自动安装 JS 桥',
  UiOpenDevUrl: '导航到开发服务器地址（如 Vite http://localhost:5173）；自动安装 JS 桥',
  UiInstallBridge: '注入 window.epl 的 JS 桥脚本（invoke/on/off/send），支持 Promise RPC 与事件推送',
  UiRegisterMethod: '注册允许 JS 调用的方法名；方法名 * 表示允许全部',
  UiUnregisterMethod: '取消已注册的 JS 方法名',
  UiGetMethodsJSON: '取已注册 JS 方法列表 JSON',
  UiReplyJS: '回复 JS 调用：按请求ID返回结果JSON或错误文本',
  UiPushEvent: '向页面推送事件，参数为事件名与参数JSON',
  UiBeginDrag: '开始拖动宿主顶层窗口（用于 Vue 自定义标题栏）',
  UiMinimize: '最小化宿主顶层窗口',
  UiMaximize: '最大化宿主顶层窗口',
  UiRestore: '还原宿主顶层窗口',
  UiClose: '向宿主顶层窗口发送关闭消息',
  UiSetTopmost: '设置/取消宿主窗口置顶',
  UiIsTopmost: '取宿主窗口是否置顶',
  UiGetWindowState: '取宿主窗口状态：normal / maximized / minimized',
  UiGetRectJSON: '取宿主窗口矩形与状态 JSON：x/y/width/height/state',
  UiSetRect: '设置宿主窗口位置与尺寸',
  UiCenter: '将宿主窗口居中到当前显示器工作区',
  UiSetBorderless: '切换宿主窗口无边框模式（适合 Vue 自定义标题栏）；启用后浏览器铺满客户区，最大化按工作区适配',
  UiSetDarkTitlebar: '设置/取消 Windows 暗色标题栏',
  UiSetBackground: '设置 WebView2 默认背景色（#RRGGBB 或 #AARRGGBB），避免页面加载前白屏',
  UiSetTheme: '设置界面主题：0 跟随系统，1 浅色，2 深色；同步页面 prefers-color-scheme 与暗色标题栏',
  UiSetAllowDomains: '设置允许在主框架导航的域名白名单（逗号或换行分隔；空表示不限制）',
  UiGetAllowDomains: '取允许导航域名白名单',
  UiSetExternalOpen: '主框架导航到白名单外地址时是否用系统浏览器打开',
  BcReset: '重置为默认配置',
  BcSetCacheMode: '缓存模式：0 默认；1 自定义缓存目录；2 无痕模式；3 禁用缓存',
  BcGetCacheMode: '取缓存模式：0 默认；1 自定义缓存目录；2 无痕模式；3 禁用缓存',
  BcSetCacheDir: '自定义缓存目录；非空且模式为 0 时自动切换为模式 1',
  BcGetCacheDir: '取自定义缓存目录',
  BcSetDisableCache: '禁用 HTTP 缓存（基于 CDP Network.setCacheDisabled）',
  BcGetDisableCache: '取是否禁用缓存（模式 3 时恒为真）',
  BcSetIncognito: '无痕模式（InPrivate）；开启对应模式 2，关闭则恢复模式 0',
  BcGetIncognito: '取是否无痕模式',
  BcSetArgs: '附加 WebView2 环境启动参数（如 --disable-gpu）',
  BcGetArgs: '取附加 WebView2 环境启动参数',
  BcSetZoom: '页面缩放百分比（25-500，100 为原始大小）',
  BcSetMuted: '是否静音页面音频',
  BcSetUA: '自定义 UserAgent；留空恢复默认',
  BcSetCtxMenu: '是否允许浏览器默认右键菜单',
  BcSetDevTools: '是否允许开发者工具',
  BcSetZoomCtl: '是否允许用户缩放页面',
  BcSetStatusBar: '是否显示浏览器状态栏',
  BcSetDialogs: '是否允许 alert/confirm/prompt 默认对话框',
  BcSetNewWinMode: '新窗口处理模式：当前窗口打开 / 系统浏览器打开 / 阻止',
  BcSetDownloadDir: '自动保存下载文件的目录；留空使用默认行为',
  BcSetProfileName: '共享配置名称：同一 WebView2 环境下同名配置共享 Cookie/缓存，不同名称隔离；空文本使用默认配置；应用后需重启控制器',
  BcGetProfileName: '取共享配置名称',
  BcSetUserTag: '设置浏览器用户标识（应用配置后写入浏览器，用于按标识查找）',
  BcGetUserTag: '取浏览器用户标识',
  BcSetExtraData: '设置浏览器额外数据 JSON（应用配置后写入浏览器）',
  BcGetExtraData: '取浏览器额外数据 JSON',
  BrSetUserTag: '设置当前浏览器用户标识',
  BrGetUserTag: '取当前浏览器用户标识',
  BrSetExtraData: '设置当前浏览器额外数据 JSON',
  BrGetExtraData: '取当前浏览器额外数据',
  BrGetBrowserId: '取当前浏览器稳定 ID',
  BrGetWindowHandle: '取浏览器宿主窗口句柄（十六进制文本）',
  BrFindByUserTag: '按用户标识查找并返回浏览器对象；未找到返回空对象',
  BrFindById: '按稳定浏览器 ID 查找并返回浏览器对象；未找到返回空对象',
  BrGetBrowserListJSON: '取全部活动浏览器 JSON 列表（id/slot/userTag/windowHandle/url/title/ready）',
  CmGetAllCookiesJSON: '通过 CDP 取当前环境全部 Cookie JSON（含 domain/path/secure/httpOnly/isSession/expires/sameSite）',
  CmSetCookieJSON: '按 JSON 对象设置 Cookie：name/value/url或domain/path/secure/httpOnly/sameSite/expires',
  ReqSetHeadersJSON: '用 JSON 对象批量设置请求头；删除其他=真时先清空已有请求头',
  ReqGetPostDataLen: '取 POST 请求体字节长度',
  ReqGetPostDataBase64: '取 POST 请求体 Base64 文本（适合二进制数据）',
  ReqSetPostDataBase64: '用 Base64 文本设置 POST 请求体（支持二进制/大请求体）',
  ReqGetId: '取当前请求对象标识（事件期内唯一）',
  ReqIsReadOnly: '判断当前请求是否只读（导航请求或已提交的资源请求）',
  RespSetHeadersJSON: '用 JSON 对象批量设置响应头；删除其他=真时先清空已有响应头',
  RespGetBodyBase64: '取响应体 Base64 文本（适合二进制内容）',
  RespSetBodyBase64: '用 Base64 文本设置响应体（支持二进制内容）',
  RespSaveBodyToFile: '将当前响应体按原始字节保存到文件',
  RespGetId: '取当前响应对象标识（事件期内唯一）'
};
for (const c of C) if (BC_EXPLAIN[c.key]) c.explain = BC_EXPLAIN[c.key];

const ADV_EXPLAIN = {
  AdvFilterModify: '对匹配地址的响应内容做替换/插入。匹配模式：0 完全匹配；1 模糊匹配(包含)；2 模糊头匹配(后缀)；3 模糊尾匹配(前缀)。替换模式：0 修改首个；1 修改全部；2 首个后插入；3 全部后插入',
  AdvFilterCancelModify: '取消对应目标地址已设置的内容修改规则',
  AdvFilterCancelAllModify: '取消当前浏览器全部内容修改规则',
  AdvFilterReplaceData: '用文本数据整体替换目标地址的资源，MINI类型如 text/html、application/javascript；响应协议头为多行文本(名称: 值)',
  AdvFilterReplaceFile: '用本地文件整体替换目标地址的资源，MINI类型如 text/html、application/javascript；响应协议头为多行文本(名称: 值)',
  AdvFilterCancelReplace: '取消对应目标地址的资源替换规则',
  AdvFilterCancelAllReplace: '取消当前浏览器全部资源替换规则',
  AdvEnableExecEnv: '启用/关闭执行环境收集（基于 CDP Runtime），启用后可使用执行JS系列命令',
  AdvGetEnvList: '取当前执行环境清单 JSON：[{"id":1,"frameId":"...","name":"","origin":"..."}]',
  AdvExecJS: '在指定环境ID执行JS并返回结果（同步等待）',
  AdvExecJSFrameId: '按框架ID执行JS（框架ID来自 高级_取当前环境ID清单）',
  AdvExecJSFrameIndex: '按框架序号执行JS（从0开始，一般0为主框架）',
  AdvExecJSAllFrames: '在所有框架执行JS，返回 JSON 结果数组',
  AdvExecJSMainFrame: '在主框架执行JS并返回结果',
  AdvSetProxy: '设置当前浏览器代理地址（如 http://127.0.0.1:8888 或 socks5://127.0.0.1:1080），基于独立 WebView2 环境启动参数，修改后会自动重建浏览器；暂不支持账号密码认证',
  AdvClearProxy: '清空当前浏览器代理并重建浏览器',
  AdvWebSocketEnable: '启用 WebSocket 事件（当前库 WebSocket 事件已默认可用，此命令保持兼容）',
  AdvScreenshot: '通过 CDP Page.captureScreenshot 截图并保存到文件；缩放为百分比(100=原大小)',
  AdvCleanData: '清理当前浏览器全部高级控制器设置的规则、代理、执行环境数据',
  AdvDebugEnable: '启用 CDP Debugger 域并订阅暂停/恢复事件',
  AdvDebugDisable: '禁用 CDP Debugger 域',
  AdvDebugSetBreakpoint: '按脚本地址与行号设置断点，返回断点ID',
  AdvDebugRemoveBreakpoint: '按断点ID移除断点',
  AdvDebugPauseOnExceptions: '异常暂停模式：0 不暂停；1 未捕获异常；2 全部异常',
  AdvDebugPause: '请求暂停脚本执行',
  AdvDebugContinue: '继续执行被暂停的脚本',
  AdvDebugStepOver: '单步跳过',
  AdvDebugStepInto: '单步进入',
  AdvDebugStepOut: '单步跳出',
  AdvDebugEvaluate: '在暂停调用帧上求值表达式',
  AdvDebugGetPauseInfo: '取最近一次暂停信息 JSON',
  AdvNetEmulate: '模拟网络条件：离线、延迟毫秒、下载KBps、上传KBps（0 表示不限制）',
  AdvNetBlockURLs: '设置/清空阻断 URL 列表，支持 * 通配符，多个地址用换行或逗号分隔',
  AdvNetExtraHeaders: '设置附加 HTTP 请求头 JSON 对象',
  AdvNetGetResponseBody: '按请求ID读取响应体文本',
  AdvLogEnable: '启用/关闭 CDP 与网络结构化日志捕获（最多 2000 条，单条最多 4096 字节）',
  AdvLogClear: '清空结构化日志',
  AdvLogGet: '取结构化日志 JSON；可按最大条数与关键字过滤',
  AdvLogExport: '导出结构化日志 JSON 文件（最多约 2MB）',
  AdvLogExportHAR: '导出 HAR 1.2 网络日志文件',
  AdvLogSetRedact: '设置捕获时是否对 Cookie/Authorization 等敏感请求头脱敏（默认启用）',
  AdvPerfEnable: '启用/关闭 CDP Performance 域',
  AdvPerfGetMetrics: '取 CDP Performance 指标 JSON',
  AdvPageMetrics: '取页面性能指标 JSON（loadMs/domMs/fcpMs/资源数量等）',
  AdvFileChooserEnable: '启用/关闭 CDP 文件选择对话框拦截（Page.setInterceptFileChooserDialog）',
  AdvFileChooserGetState: '取文件选择拦截状态 JSON：enabled/pending/mode/backendNodeId',
  AdvFileChooserSetFiles: '为当前被拦截的文件选择设置文件列表（JSON 数组或单个/换行分隔路径）',
  AdvFileChooserCancel: '取消当前被拦截的文件选择' 
};
for (const c of C) if (ADV_EXPLAIN[c.key]) c.explain = ADV_EXPLAIN[c.key];

const FF_EXPLAIN = {
  BrGetMainFormFill: '取主框架的填表框架对象（主框架）',
  FrGetFormFill: '取当前框架的填表框架对象（可操作子框架内 DOM）',
  FfGetFrameId: '取框架ID：主框架为 main；子框架优先名称，否则 frame_句柄',
  FfGetFrameName: '取框架名：主框架返回空文本',
  FfTriggerEvent: '触发元素事件；事件名可传 onclick/ondblclick/oncontextmenu/onmouseout/onmousedown/onmouseup/onmousemove/keydown/keyup/keypress/focus/blur/change/input 等；按键代码默认 13 回车',
  FfScrollTo: '滚动到元素；是否顶端对齐为真顶部对齐，假底部对齐',
  FfGetValue: '取元素 value（输入框/文本域/下拉框内容）',
  FfGetPoint: '取元素坐标，返回 JSON：{"x":中心X,"y":中心Y,"left":..,"top":..,"width":..,"height":..}',
  FfExecJS: '在当前填表框架执行JS代码，忽略返回值，返回是否执行成功',
  FfExecJSRet: '在当前填表框架执行JS代码并返回结果文本',
  FfClear: '置空当前填表框架对象（释放底层框架引用，之后不可用）',
  FfSetValue: '设置元素 value 并派发 input/change 事件（兼容常见前端框架）'
};
for (const c of C) if (FF_EXPLAIN[c.key]) c.explain = FF_EXPLAIN[c.key];

const AT_EXPLAIN = {
  AtClick: '兼容入口：转发到主框架填表框架的 点击元素(选择器, 0)',
  AtInput: '兼容入口：转发到主框架填表框架的 置元素内容(选择器, 0, 文本)',
  AtGetText: '兼容入口：转发到主框架填表框架的 取元素内文本(选择器, 0)',
  AtGetAttr: '兼容入口：转发到主框架填表框架的 取元素属性(选择器, 0, 属性名)',
  AtExists: '兼容入口：转发到主框架填表框架的 元素是否存在(选择器, 0)',
  AtWait: '兼容入口：轮询主框架填表框架的 元素是否存在(选择器, 0)'
};
for (const c of C) if (AT_EXPLAIN[c.key]) c.explain = AT_EXPLAIN[c.key];

const DD_EXPLAIN = {
  BrGetDeveloperDOM: '取当前浏览器的开发者DOM对象（基于 CDP DOM 域，可穿透 shadow DOM/iframe）',
  AdvGetDeveloperDOM: '取当前浏览器的开发者DOM对象（基于 CDP DOM 域，可穿透 shadow DOM/iframe）',
  DdEnable: '启用 CDP DOM 域；包括空格：none（默认）/ all（对应 includeWhitespace）',
  DdGetDocument: '枚举DOM（DOM.getDocument），返回包含 root 的 JSON；深度 -1 表示整棵子树，穿透=真时包含 shadow DOM/iframe',
  DdGetRootNodeId: '取最近一次 枚举DOM 得到的根节点 nodeId（后续节点ID传0时也会自动使用该根节点）',
  DdQuerySelector: 'DOM.querySelector，返回元素 nodeId，失败返回 0；节点ID传 0 使用根节点',
  DdQuerySelectorAll: 'DOM.querySelectorAll，返回 JSON {"nodeIds":[...]}；节点ID传 0 使用根节点',
  DdGetAttributes: 'DOM.getAttributes，返回 JSON {"attributes":["name","value",...]}',
  DdGetOuterHTML: 'DOM.getOuterHTML，返回 JSON {"outerHTML":"..."}',
  DdGetContainer: 'DOM.getContainerForNode，返回容器 nodeId，失败返回 0（实验接口，取决于内核支持）',
  DdRemoveNode: 'DOM.removeNode 移除节点及子节点（不能移除根节点）',
  DdRemoveAttribute: 'DOM.removeAttribute 移除节点属性',
  DdPerformSearch: 'DOM.performSearch，返回 JSON {"searchId":"...","resultCount":N}；返回的 searchId 会作为最近一次查找ID保存',
  DdGetSearchResults: 'DOM.getSearchResults，返回 JSON {"nodeIds":[...]}；查找ID为空时使用最近一次预查找的ID',
  DdDiscardSearchResults: 'DOM.discardSearchResults 释放查找结果；查找ID为空时使用最近一次查找ID',
  DdFocus: 'DOM.focus 置焦点元素（节点需为 Element）',
  DdSetNodeName: 'DOM.setNodeName，返回修改后的新节点 nodeId，失败返回 0',
  DdSetAttributeValue: 'DOM.setAttributeValue 设置节点属性值',
  DdSetAttributesAsText: 'DOM.setAttributesAsText 按属性文本设置节点属性',
  DdSetOuterHTML: 'DOM.setOuterHTML 设置节点外代码',
  DdSetNodeValue: 'DOM.setNodeValue 设置节点值（主要用于文本节点）',
  DdClear: '置空当前开发者DOM对象，之后不可使用'
};
for (const c of C) if (DD_EXPLAIN[c.key]) c.explain = DD_EXPLAIN[c.key];

const GLOBAL_COUNT = G.length;
const TASK_EXPLAIN = {
  BrGetLastErrorCode: '取本浏览器最后错误码（HRESULT；0 表示无错误）',
  BrGetLastErrorText: '取本浏览器最后错误文本（接口名+说明+HRESULT）',
  BrClearLastError: '清除本浏览器最后错误',
  BrTaskSubmit: '提交任务到 Owner(主 UI)线程异步执行，返回任务ID。支持操作名：ping/navigate/exec/getURL/getTitle/getHTML/click/input/getText/getAttr/exists/wait/cdp/cookieGet/screenshot/pdf；参数依次为 参数1..参数4（文本）',
  BrTaskWait: '等待任务完成；超时返回假（任务可能仍执行，可用状态查询）；可在任意线程调用',
  BrTaskGetResult: '取任务结果文本（成功后有效）',
  BrTaskGetStatus: '取任务状态：0 等待中 1 执行中 2 成功 3 失败 4 已取消；-1 任务不存在',
  BrTaskCancel: '取消任务：等待中直接取消；执行中标记取消请求',
  BrTaskRelease: '释放已完成任务记录（未完成需先等待或取消）',
  BrTaskQueueLength: '取当前浏览器处于等待或执行中的任务数量',
  BrTaskExportTrace: '导出任务轨迹 JSON：任务ID、操作、状态、参数、结果与错误',
  BrTaskSetSnapshotDir: '设置任务失败现场快照目录；空文本关闭快照',
  BrTaskSetSnapshotConfig: '配置失败快照采集项与采集文件总大小上限（字节，默认 524288，info.json 不计入）；缺省参数保持当前值',
  BrTaskGetSnapshot: '取最近一次失败快照信息 JSON（任务ID、错误、文件路径）'
};
for (const c of C) if (TASK_EXPLAIN[c.key]) c.explain = TASK_EXPLAIN[c.key];
const ALL = [...G.map(c => ({ ...c, category: 1 })), ...C.map(c => ({ ...c, category: -1 }))];
const classCommands = {};
for (let ci = 0; ci < C.length; ci++) {
  const c = C[ci]; const idx = GLOBAL_COUNT + ci;
  if (!classCommands[c.cls]) classCommands[c.cls] = [];
  classCommands[c.cls].push(idx);
}
const frameList = [];
for (const ci of classCommands.Frame) { const c = C[ci - GLOBAL_COUNT]; if (c.key.startsWith('_')) frameList.push(ci); }
for (const key of ['FrGetUrl', 'FrGetName', 'FrLoad', 'FrGetSource', 'FrIsMain', 'FrIsValid', 'FrExecScript', 'FrRetain', 'FrRelease']) {
  const ci = C.findIndex(c => c.cls === 'Frame' && c.key === key);
  if (ci >= 0) frameList.push(GLOBAL_COUNT + ci);
}
frameList.push(GLOBAL_COUNT + SCR_EXEC);
frameList.push(GLOBAL_COUNT + SCR_EXEC_WAIT);
const filterList = [];
for (const ci of classCommands.Filter) { const c = C[ci - GLOBAL_COUNT]; if (c.key.startsWith('_')) filterList.push(ci); }
for (const ci of RESP_MUT) filterList.push(GLOBAL_COUNT + ci);
for (const ci of RESP_READ) filterList.push(GLOBAL_COUNT + ci);
for (const key of ['RespRetain', 'RespRelease']) { const ci = C.findIndex(c => c.cls === 'Response' && c.key === key); if (ci >= 0) filterList.push(GLOBAL_COUNT + ci); }
filterList.push(GLOBAL_COUNT + C.findIndex(c => c.cls === 'Filter' && c.key === 'FltIsModified'));

const TYPES = [
  { name: 'WebView2浏览器', english: 'WebView2Browser', explain: 'WebView2 浏览器组件（属性与事件，操作在 浏览器/请求/响应/框架/过滤器/下载/脚本对话框/权限请求/认证请求/证书错误/新窗口请求 类）', state: 0x80000040, unit_bmp_id: 5100, event_version: 2, has_interface: true, props: PROPS, events: EVENTS, elements: [], method_cmd_ids: [] },
  ...CLASS_DEFS.map(d => ({
    name: d.name, english: d.english, explain: d.explain, state: d.state, unit_bmp_id: d.unit_bmp_id, event_version: d.event_version,
    has_interface: false, props: [], events: [], elements: d.elements,
    method_cmd_ids: d.memberOf === 'Frame' ? frameList : (d.memberOf === 'Filter' ? filterList : classCommands[d.memberOf]),
  })),
];

function metaArg(a) { return { name: a.name, explain: a.explain || '', bitmap_index: 0, bitmap_count: 0, type: a.type, state: a.optional ? 2 : 0, default: null }; }
function dblBits(v) {
  const b = Buffer.alloc(8);
  b.writeDoubleBE(Number(v), 0);
  return '0x' + b.toString('hex');
}
const CONST_DEFS = [
  // 地址匹配模式（附加/高级控制器 过滤器）
  { name: '地址匹配_完全匹配', english: 'AddrMatch_Exact', explain: '地址完全相等', value: 0 },
  { name: '地址匹配_模糊匹配', english: 'AddrMatch_Contains', explain: '地址包含目标文本', value: 1 },
  { name: '地址匹配_模糊头匹配', english: 'AddrMatch_Suffix', explain: '地址尾部与目标文本相同', value: 2 },
  { name: '地址匹配_模糊尾匹配', english: 'AddrMatch_Prefix', explain: '地址头部与目标文本相同', value: 3 },
  // 内容替换模式
  { name: '替换模式_修改首个', english: 'ReplaceMode_First', explain: '只修改第一个匹配', value: 0 },
  { name: '替换模式_修改全部', english: 'ReplaceMode_All', explain: '修改全部匹配', value: 1 },
  { name: '替换模式_插入首个', english: 'ReplaceMode_InsertFirst', explain: '在第一个匹配后插入', value: 2 },
  { name: '替换模式_插入全部', english: 'ReplaceMode_InsertAll', explain: '在全部匹配后插入', value: 3 },
  // 缓存模式
  { name: '缓存模式_默认', english: 'CacheMode_Default', explain: '使用默认缓存', value: 0 },
  { name: '缓存模式_自定义目录', english: 'CacheMode_CustomDir', explain: '使用自定义缓存目录（独立用户数据）', value: 1 },
  { name: '缓存模式_无痕', english: 'CacheMode_Incognito', explain: '无痕模式（InPrivate）', value: 2 },
  { name: '缓存模式_禁用缓存', english: 'CacheMode_Disabled', explain: '禁用 HTTP 缓存', value: 3 },
  // 触摸事件类型
  { name: '触摸类型_按下', english: 'TouchType_Start', explain: 'touchStart', value: 0 },
  { name: '触摸类型_移动', english: 'TouchType_Move', explain: 'touchMove', value: 1 },
  { name: '触摸类型_取消', english: 'TouchType_Cancel', explain: 'touchCancel', value: 2 },
  { name: '触摸类型_放开', english: 'TouchType_End', explain: 'touchEnd', value: 3 },
  // 鼠标按键
  { name: '鼠标按键_左键', english: 'MouseButton_Left', explain: '左键', value: 0 },
  { name: '鼠标按键_中键', english: 'MouseButton_Middle', explain: '中键', value: 1 },
  { name: '鼠标按键_右键', english: 'MouseButton_Right', explain: '右键', value: 2 },
  // 修饰键位
  { name: '修饰键_Alt', english: 'Modifier_Alt', explain: 'Alt 修饰键位', value: 1 },
  { name: '修饰键_Ctrl', english: 'Modifier_Ctrl', explain: 'Ctrl 修饰键位', value: 2 },
  { name: '修饰键_Meta', english: 'Modifier_Meta', explain: 'Meta/Command 修饰键位', value: 4 },
  { name: '修饰键_Shift', english: 'Modifier_Shift', explain: 'Shift 修饰键位', value: 8 },
  // 鼠标模拟触摸配置
  { name: '触摸配置_Mobile', english: 'TouchConfig_Mobile', explain: '移动端模式', value: 0 },
  { name: '触摸配置_Desktop', english: 'TouchConfig_Desktop', explain: '桌面端模式', value: 1 },
  // 开发者DOM includeWhitespace
  { name: '空白处理_不包含', english: 'Whitespace_None', explain: 'DOM.enable includeWhitespace=none', value: 'none', text: true },
  { name: '空白处理_全部', english: 'Whitespace_All', explain: 'DOM.enable includeWhitespace=all', value: 'all', text: true },
  // 常用触发元素事件名
  { name: '事件_点击', english: 'Event_Click', explain: 'onclick', value: 'onclick', text: true },
  { name: '事件_双击', english: 'Event_DblClick', explain: 'ondblclick', value: 'ondblclick', text: true },
  { name: '事件_右键菜单', english: 'Event_ContextMenu', explain: 'oncontextmenu', value: 'oncontextmenu', text: true },
  { name: '事件_鼠标移出', english: 'Event_MouseOut', explain: 'onmouseout', value: 'onmouseout', text: true },
  { name: '事件_鼠标按下', english: 'Event_MouseDown', explain: 'onmousedown', value: 'onmousedown', text: true },
  { name: '事件_鼠标抬起', english: 'Event_MouseUp', explain: 'onmouseup', value: 'onmouseup', text: true },
  { name: '事件_鼠标移动', english: 'Event_MouseMove', explain: 'onmousemove', value: 'onmousemove', text: true },
  { name: '事件_键盘按下', english: 'Event_KeyDown', explain: 'keydown', value: 'keydown', text: true },
  { name: '事件_键盘抬起', english: 'Event_KeyUp', explain: 'keyup', value: 'keyup', text: true },
  { name: '事件_键盘字符', english: 'Event_KeyPress', explain: 'keypress', value: 'keypress', text: true },
  { name: '事件_获得焦点', english: 'Event_Focus', explain: 'focus', value: 'focus', text: true },
  { name: '事件_失去焦点', english: 'Event_Blur', explain: 'blur', value: 'blur', text: true },
  { name: '事件_改变', english: 'Event_Change', explain: 'change', value: 'change', text: true },
  { name: '事件_输入', english: 'Event_Input', explain: 'input', value: 'input', text: true },
  // 浏览数据清理掩码
  { name: '浏览数据_文件系统', english: 'BrowseData_FileSystems', explain: '文件系统 0x1', value: 1 },
  { name: '浏览数据_索引数据库', english: 'BrowseData_IndexedDB', explain: 'IndexedDB 0x2', value: 2 },
  { name: '浏览数据_本地存储', english: 'BrowseData_LocalStorage', explain: 'LocalStorage 0x4', value: 4 },
  { name: '浏览数据_缓存存储', english: 'BrowseData_CacheStorage', explain: 'CacheStorage 0x10', value: 16 },
  { name: '浏览数据_全部DOM存储', english: 'BrowseData_AllDomStorage', explain: 'DOM storage 0x20', value: 32 },
  { name: '浏览数据_Cookie', english: 'BrowseData_Cookies', explain: 'Cookies 0x40', value: 64 },
  { name: '浏览数据_全部站点', english: 'BrowseData_AllSite', explain: '全部站点数据 0x80', value: 128 },
  { name: '浏览数据_磁盘缓存', english: 'BrowseData_DiskCache', explain: '磁盘缓存 0x100', value: 256 },
  { name: '浏览数据_下载历史', english: 'BrowseData_DownloadHistory', explain: '下载历史 0x200', value: 512 },
  { name: '浏览数据_自动填充', english: 'BrowseData_Autofill', explain: '自动填充 0x400', value: 1024 },
  { name: '浏览数据_密码', english: 'BrowseData_Password', explain: '密码 0x800', value: 2048 },
  { name: '浏览数据_历史记录', english: 'BrowseData_History', explain: '历史记录 0x1000', value: 4096 },
  { name: '浏览数据_设置', english: 'BrowseData_Settings', explain: '设置 0x2000', value: 8192 },
  { name: '浏览数据_全部配置', english: 'BrowseData_AllProfile', explain: '全部配置数据 0x4000', value: 16384 },
  { name: '浏览数据_ServiceWorker', english: 'BrowseData_ServiceWorkers', explain: 'ServiceWorker 0x8000', value: 32768 },
  // Cookie SameSite（对应 WebView2 COREWEBVIEW2_COOKIE_SAME_SITE_KIND）
  { name: 'Cookie同站_无', english: 'CookieSameSite_None', explain: 'SameSite=None', value: 0 },
  { name: 'Cookie同站_宽松', english: 'CookieSameSite_Lax', explain: 'SameSite=Lax', value: 1 },
  { name: 'Cookie同站_严格', english: 'CookieSameSite_Strict', explain: 'SameSite=Strict', value: 2 },
  // Profile 主题色 / 跟踪防护 / 权限状态 / 主机访问
  { name: '主题色_自动', english: 'ColorScheme_Auto', explain: '跟随系统', value: 0 },
  { name: '主题色_浅色', english: 'ColorScheme_Light', explain: '浅色', value: 1 },
  { name: '主题色_深色', english: 'ColorScheme_Dark', explain: '深色', value: 2 },
  { name: '跟踪防护_无', english: 'Tracking_None', explain: '不防护', value: 0 },
  { name: '跟踪防护_基本', english: 'Tracking_Basic', explain: '基本', value: 1 },
  { name: '跟踪防护_平衡', english: 'Tracking_Balanced', explain: '平衡', value: 2 },
  { name: '跟踪防护_严格', english: 'Tracking_Strict', explain: '严格', value: 3 },
  { name: '权限状态_默认', english: 'PermissionState_Default', explain: '默认', value: 0 },
  { name: '权限状态_允许', english: 'PermissionState_Allow', explain: '允许', value: 1 },
  { name: '权限状态_拒绝', english: 'PermissionState_Deny', explain: '拒绝', value: 2 },
  { name: '权限类型_麦克风', english: 'Permission_Microphone', explain: '麦克风', value: 1 },
  { name: '权限类型_摄像头', english: 'Permission_Camera', explain: '摄像头', value: 2 },
  { name: '权限类型_地理位置', english: 'Permission_Geolocation', explain: '地理位置', value: 3 },
  { name: '权限类型_通知', english: 'Permission_Notifications', explain: '通知', value: 4 },
  { name: '权限类型_剪贴板读取', english: 'Permission_ClipboardRead', explain: '读取剪贴板', value: 6 },
  { name: '权限类型_自动播放', english: 'Permission_Autoplay', explain: '自动播放', value: 9 },
  { name: '主机访问_拒绝', english: 'HostAccess_Deny', explain: '拒绝', value: 0 },
  { name: '主机访问_允许', english: 'HostAccess_Allow', explain: '允许', value: 1 },
  { name: '主机访问_拒绝CORS', english: 'HostAccess_DenyCors', explain: '拒绝跨域', value: 2 },
  { name: '打印方向_纵向', english: 'PrintOrientation_Portrait', explain: '纵向', value: 0 },
  { name: '打印方向_横向', english: 'PrintOrientation_Landscape', explain: '横向', value: 1 },
  { name: '打印颜色_默认', english: 'PrintColor_Default', explain: '默认', value: 0 },
  { name: '打印颜色_彩色', english: 'PrintColor_Color', explain: '彩色', value: 1 },
  { name: '打印颜色_灰度', english: 'PrintColor_Grayscale', explain: '灰度', value: 2 },
  { name: '打印双面_默认', english: 'PrintDuplex_Default', explain: '默认', value: 0 },
  { name: '打印双面_单面', english: 'PrintDuplex_OneSided', explain: '单面', value: 1 },
  { name: '打印双面_长边翻转', english: 'PrintDuplex_LongEdge', explain: '双面长边翻转', value: 2 },
  { name: '打印双面_短边翻转', english: 'PrintDuplex_ShortEdge', explain: '双面短边翻转', value: 3 },
  { name: '打印逐份_默认', english: 'PrintCollation_Default', explain: '默认', value: 0 },
  { name: '打印逐份_逐份', english: 'PrintCollation_Collated', explain: '逐份', value: 1 },
  { name: '打印逐份_不逐份', english: 'PrintCollation_Uncollated', explain: '不逐份', value: 2 },
  { name: '打印界面_浏览器', english: 'PrintDialog_Browser', explain: '浏览器打印界面', value: 0 },
  { name: '打印界面_系统', english: 'PrintDialog_System', explain: '系统打印界面', value: 1 },
  { name: '另存为类型_默认', english: 'SaveAsKind_Default', explain: '默认', value: 0 },
  { name: '另存为类型_仅HTML', english: 'SaveAsKind_HtmlOnly', explain: '仅 HTML', value: 1 },
  { name: '另存为类型_单文件', english: 'SaveAsKind_SingleFile', explain: '单文件', value: 2 },
  { name: '另存为类型_完整', english: 'SaveAsKind_Complete', explain: '完整网页', value: 3 },
  { name: '错误码_成功', english: 'ErrCode_Ok', explain: '无错误', value: 0 },
  { name: '错误码_超时', english: 'ErrCode_Timeout', explain: '操作超时 0x80040001', value: -2147221503 },
  { name: '错误码_线程错误', english: 'ErrCode_WrongThread', explain: '非 Owner 线程直接调用 0x80040002', value: -2147221502 },
  { name: '错误码_未就绪', english: 'ErrCode_NotReady', explain: '浏览器未就绪 0x80040003', value: -2147221501 },
  { name: '错误码_忙', english: 'ErrCode_Busy', explain: '操作忙 0x80040004', value: -2147221500 },
  { name: '错误码_已取消', english: 'ErrCode_Cancelled', explain: '操作已取消 0x80040005', value: -2147221499 },
  { name: '错误码_参数错误', english: 'ErrCode_InvalidArg', explain: '参数错误 0x80040006', value: -2147221498 },
  { name: '错误码_失败', english: 'ErrCode_Failed', explain: '通用失败 0x80040007', value: -2147221497 },
  { name: '任务状态_等待中', english: 'TaskStatus_Pending', explain: '等待中', value: 0 },
  { name: '任务状态_执行中', english: 'TaskStatus_Running', explain: '执行中', value: 1 },
  { name: '任务状态_成功', english: 'TaskStatus_Success', explain: '成功', value: 2 },
  { name: '任务状态_失败', english: 'TaskStatus_Failed', explain: '失败', value: 3 },
  { name: '任务状态_已取消', english: 'TaskStatus_Cancelled', explain: '已取消', value: 4 },
  { name: '热键_Alt', english: 'Hotkey_Alt', explain: '全局热键修饰键 Alt', value: 1 },
  { name: '热键_Ctrl', english: 'Hotkey_Ctrl', explain: '全局热键修饰键 Ctrl', value: 2 },
  { name: '热键_Shift', english: 'Hotkey_Shift', explain: '全局热键修饰键 Shift', value: 4 },
  { name: '热键_Win', english: 'Hotkey_Win', explain: '全局热键修饰键 Win', value: 8 },
];
const CONST_META = CONST_DEFS.map((c, i) => c.text
  ? { index: i, name: c.name, english: c.english || '', explain: c.explain || '', layout: 1, kind: 3, value: c.value }
  : { index: i, name: c.name, english: c.english || '', explain: c.explain || '', layout: 1, kind: 1, value: c.value, num_bits_hex: dblBits(c.value) });
const LIB = {
  schema_version: 2, format_version: 20260101,
  guid: '7A3C5E1B2D4F4A6E9B8C0D1E2F3A4B5C',
  name: 'Edge WebView2 浏览器支持库', file_stem: 'webview2', version: { major: 4, minor: 14, build: 0 },
  requires: { sys_major: 6, sys_minor: 0, core_major: 1, core_minor: 0 }, language: 5, state: 2147483648,
  explain: '类对象式 WebView2 浏览器支持库：浏览器/请求/响应/框架/过滤器/下载/脚本对话框/权限请求/认证请求/证书错误/新窗口请求/浏览器配置/高级控制器/填表框架/开发者DOM/键值表/列表/用户数据/打印设置 类 + 事件对象参数',
  author: { name: 'winxp001', zip_code: '', address: '', phone: '', fax: '', email: '', homepage: 'https://github.com/winxp001/EasyWebView2', other: 'QQ: 182325228' },
  categories: [], depend_files: [],
  static_link: { notify_symbol: 'webview2_ProcessNotifyLib', dependent_libs: ['user32.lib', 'gdi32.lib', 'ole32.lib', 'oleaut32.lib', 'shell32.lib', 'shlwapi.lib', 'advapi32.lib', 'comdlg32.lib'] },
  platform_table: null, attr_schemas: [],
  commands: ALL.map((c, i) => ({ index: i, name: c.name, english: c.english, explain: c.explain || '', symbol: 'webview2_fn' + c.key, category: c.category, state: c.state || 32768, return_type: c.ret, syntax_key: 0, user_level: 1, bitmap_index: 0, bitmap_count: 0, args: c.args.map(metaArg) })),
  types: TYPES.map((t, i) => ({ index: i, name: t.name, english: t.english, explain: t.explain, state: t.state, unit_bmp_id: t.unit_bmp_id, has_interface: !!t.has_interface, method_cmd_ids: t.method_cmd_ids || [], event_version: t.event_version, properties: t.props || [], elements: t.elements || [], events: (t.events || []).map((e, ei) => ({ index: ei, ...e })) })),
  constants: CONST_META,
};
const outDir = __dirname;
fs.writeFileSync(path.join(outDir, 'lib.meta.json'), JSON.stringify(LIB, null, 2) + '\n');

function cstr(s) { return '"' + String(s).replace(/\\/g, '\\\\').replace(/"/g, '\\"').replace(/\n/g, '\\n') + '"'; }
function pickLiteral(arr) { if (!arr || !arr.length) return '""'; const esc = x => String(x).replace(/\\/g, '\\\\').replace(/"/g, '\\"'); return '"' + arr.map(esc).join('\\0') + '\\0\\0"'; }
let cpp = '// Auto-generated by schema.js. Do not edit.\n#pragma once\n#include "edk/abi.hpp"\n\nnamespace webview2_meta {\nusing namespace edk::abi;\n';
for (const t of TYPES) {
  cpp += `\n// ===== ${t.name} (${t.english}) =====\n`;
  cpp += `static const char kExplain_${t.english}[] = ${cstr(t.explain)};\n`;
  if (t.props && t.props.length) {
    cpp += `static const unit_property kProps_${t.english}[] = {\n`;
    for (const p of t.props) cpp += `    {${cstr(p.name)}, ${cstr(p.english)}, ${cstr(p.explain)}, static_cast<PropertyKind>(${p.kind}), static_cast<PropertyState>(${p.state}), ${pickLiteral(p.pick_strings)}},\n`;
    cpp += `};\n`;
  }
  if (t.events && t.events.length) {
    for (let ei = 0; ei < t.events.length; ei++) {
      const e = t.events[ei];
      if (e.args && e.args.length) {
        cpp += `static const event_arg_info2 kEventArgs_${t.english}_${ei}[] = {\n`;
        for (const a of e.args) cpp += `    {${cstr(a.name)}, ${cstr(a.explain || '')}, static_cast<EventArgState>(${a.state || 0}), ${a.type}},\n`;
        cpp += `};\n`;
      }
    }
    cpp += `static const event_info2 kEvents_${t.english}[] = {\n`;
    for (let ei = 0; ei < t.events.length; ei++) {
      const e = t.events[ei];
      cpp += `    {${cstr(e.name)}, ${cstr(e.explain)}, static_cast<EventState>(${e.state || 0}), ${e.args.length}, ${e.args.length ? `kEventArgs_${t.english}_${ei}` : 'nullptr'}, ${e.return_type || 0}},\n`;
    }
    cpp += `};\n`;
    cpp += `static const char* const kEventNames_${t.english}[] = { ${t.events.map(e => cstr(e.name)).join(', ')} };\n`;
    cpp += `static const char* const kEventGroup_${t.english}[] = { ${t.events.map(e => cstr(e.group || '')).join(', ')} };\n`;
    cpp += `static const int kEventCount_${t.english} = ${t.events.length};\n`;
  }
  if (t.method_cmd_ids && t.method_cmd_ids.length) cpp += `static const std::int32_t kMethodCmdIds_${t.english}[] = { ${t.method_cmd_ids.join(', ')} };\n`;
  if (t.elements && t.elements.length) {
    cpp += `static const lib_data_type_element kElements_${t.english}[] = {\n`;
    for (const e of t.elements) cpp += `    { static_cast<data_type_t>(${e.type}), nullptr, ${cstr(e.name)}, ${cstr(e.english)}, ${cstr(e.explain || '')}, static_cast<ElementState>(${e.state || 0}), ${e.default || 0} },\n`;
    cpp += `};\n`;
  }
}
for (let i = 0; i < ALL.length; i++) {
  const c = ALL[i];
  if (c.args && c.args.length) {
    cpp += `static const arg_info kCmdArgs_${c.key}[] = {\n`;
    for (const a of c.args) cpp += `    {${cstr(a.name)}, ${cstr(a.explain || '')}, 0, 0, ${a.type}, 0, static_cast<ArgState>(${a.optional ? 2 : 0})},\n`;
    cpp += `};\n`;
  }
}
cpp += `\nstatic const cmd_info kCmds[] = {\n`;
for (let i = 0; i < ALL.length; i++) {
  const c = ALL[i];
  cpp += `    {${cstr(c.name)}, ${cstr(c.english)}, ${cstr(c.explain || '')}, ${c.category}, static_cast<CommandState>(${c.state || 32768}), ${c.ret}, 0, level::simple, 0, 0, ${c.args.length}, ${c.args.length ? `kCmdArgs_${c.key}` : 'nullptr'}},\n`;
}
cpp += `};\nstatic const lib_const_info kConsts[] = {\n`;
for (const c of CONST_META) {
  if (c.kind === 3) cpp += `    {${cstr(c.name)}, ${cstr(c.english)}, ${cstr(c.explain)}, 1, static_cast<ConstType>(3), ${cstr(c.value)}, 0.0},\n`;
  else cpp += `    {${cstr(c.name)}, ${cstr(c.english)}, ${cstr(c.explain)}, 1, static_cast<ConstType>(1), nullptr, ${Number(c.value)}},\n`;
}
cpp += `};\nstatic const char* const kCmdSymbols[] = {\n`;
for (let i = 0; i < ALL.length; i++) cpp += `    "webview2_fn${ALL[i].key}",\n`;
cpp += `    nullptr,\n};\n\n} // namespace webview2_meta\n`;
fs.writeFileSync(path.join(outDir, 'webview2_meta.inc'), cpp);

// ---- generated version / tables / docs ----
{
  const esc = x => String(x).replace(/\\/g, '\\\\').replace(/"/g, '\\"').replace(/\r?\n/g, '\\n');
  let v = '// Auto-generated by schema.js. Do not edit.\n#pragma once\n';
  v += '#define WV_VERSION_MAJOR ' + LIB.version.major + '\n';
  v += '#define WV_VERSION_MINOR ' + LIB.version.minor + '\n';
  v += '#define WV_VERSION_BUILD ' + LIB.version.build + '\n';
  v += '#define WV_VERSION_STRING "' + LIB.version.major + '.' + LIB.version.minor + '.' + LIB.version.build + '"\n';
  v += '#define WV_TYPE_COUNT ' + LIB.types.length + '\n';
  v += '#define WV_CMD_COUNT ' + LIB.commands.length + '\n';
  v += '#define WV_CONST_COUNT ' + LIB.constants.length + '\n';
  v += '#define WV_SCHEMA_EVENT_COUNT ' + EVENTS.length + '\n';
  v += '#define WV_LIB_GUID "' + esc(LIB.guid) + '"\n';
  v += '#define WV_LIB_NAME "' + esc(LIB.name) + '"\n';
  v += '#define WV_LIB_EXPLAIN "' + esc(LIB.explain) + '"\n';
  fs.writeFileSync(path.join(outDir, 'webview2_version.inc'), v);

  const noClear = new Set(['ErrGetLastCode','ErrGetLastText','BrGetLastErrorCode','BrGetLastErrorText','BrTaskWait','BrTaskGetResult','BrTaskGetStatus','BrTaskQueueLength','BrTaskCancel','BrTaskRelease']);
  let wt = '// Auto-generated by schema.js. Do not edit.\n// Command wrappers clear stale last-error before executing (except error/task query getters and object lifecycle plumbing).\n';
  for (const c of LIB.commands) {
    const short = c.symbol.replace(/^webview2_fn/, '');
    if (noClear.has(short) || short.startsWith('_')) continue;
    wt += 'static void __cdecl wv_wrap_' + short + '(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { wvClearError(wvCmdUnitFromArgs(argc, args)); ' + c.symbol + '(ret, argc, args); }\n';
  }
  fs.writeFileSync(path.join(outDir, 'webview2_cmd_wrappers.inc'), wt);
  let ct = '// Auto-generated by schema.js. Do not edit.\n';
  ct += 'static const pfn_execute_cmd_t kCmdFuncs[] = {\n';
  const syms2 = LIB.commands.map(c => { const short = c.symbol.replace(/^webview2_fn/, ''); return (noClear.has(short) || short.startsWith('_')) ? c.symbol : ('wv_wrap_' + short); });
  for (let i = 0; i < syms2.length; i += 6) {
    ct += '    ' + syms2.slice(i, i + 6).join(', ') + ',\n';
  }
  ct += '};\n';
  ct += 'static const int kCmdFuncsCount = (int)(sizeof(kCmdFuncs) / sizeof(kCmdFuncs[0]));\n';
  fs.writeFileSync(path.join(outDir, 'webview2_cmd_table.inc'), ct);

  let tt = '// Auto-generated by schema.js. Do not edit.\n';
  tt += 'static const lib_data_type_info kTypes[' + LIB.types.length + '] = {\n';
  for (const t of LIB.types) {
    const en = t.english;
    const isBrowser = en === 'WebView2Browser';
    tt += '    {\n';
    tt += '        ' + cstr(t.name) + ', ' + cstr(en) + ', webview2_meta::kExplain_' + en + ',\n';
    const hasMethods = t.method_cmd_ids && t.method_cmd_ids.length;
    if (hasMethods) {
      tt += '        (std::int32_t)(sizeof(webview2_meta::kMethodCmdIds_' + en + ') / sizeof(std::int32_t)), webview2_meta::kMethodCmdIds_' + en + ',\n';
    } else {
      tt += '        0, nullptr,\n';
    }
    const stateVal = isBrowser ? '0x80000040' : '0xD0000000u';
    tt += '        static_cast<DataTypeState>(' + stateVal + '), ' + (t.unit_bmp_id || 0) + ',\n';
    if (isBrowser) {
      tt += '        (std::int32_t)(sizeof(webview2_meta::kEvents_' + en + ') / sizeof(event_info2)), webview2_meta::kEvents_' + en + ',\n';
      tt += '        (std::int32_t)(sizeof(webview2_meta::kProps_' + en + ') / sizeof(unit_property)), webview2_meta::kProps_' + en + ',\n';
      tt += '        webview2_GetInterface_WebView2Browser,\n';
      tt += '        0, nullptr,\n';
    } else {
      tt += '        0, nullptr, 0, nullptr, nullptr,\n';
      const hasElements = t.elements && t.elements.length;
      if (hasElements) {
        tt += '        (std::int32_t)(sizeof(webview2_meta::kElements_' + en + ') / sizeof(lib_data_type_element)), webview2_meta::kElements_' + en + ',\n';
      } else {
        tt += '        0, nullptr,\n';
      }
    }
    tt += '    },\n';
  }
  tt += '};\n';
  fs.writeFileSync(path.join(outDir, 'webview2_types_table.inc'), tt);

  // Auto-generated API reference markdown from schema
  let md = '# ' + LIB.name + ' API\n\n';
  md += '版本: ' + LIB.version.major + '.' + LIB.version.minor + '.' + LIB.version.build + '\n\n';
  md += '命令: ' + LIB.commands.length + '，类型: ' + LIB.types.length + '，事件: ' + EVENTS.length + '，常量: ' + LIB.constants.length + '\n\n';
  md += '## 全局命令\n\n| 名称 | 英文 | 返回 | 说明 |\n|---|---|---|---|\n';
  const typeNames = {};
  for (const t of LIB.types) typeNames[(t.index || TYPES.indexOf(t)) + 1] = t.name;
  function argTypeName(ty) {
    if (ty === DT.text) return '文本型';
    if (ty === DT.bool) return '逻辑型';
    if (ty === DT.int) return '整数型';
    if (ty === DT.double) return '双精度小数型';
    if (ty === DT.intptr) return '整数型';
    return typeNames[ty] || ('类型#' + ty);
  }
  for (const c of LIB.commands) {
    if (c.category !== 1) continue;
    md += '| ' + c.name + ' | ' + c.english + ' | ' + (c.return_type === DT.text ? '文本型' : c.return_type === DT.bool ? '逻辑型' : c.return_type === DT.int ? '整数型' : c.return_type === DT.double ? '双精度小数型' : '无') + ' | ' + (c.explain || '').replace(/\|/g, '\\|') + ' |\n';
  }
  md += '\n## 类命令\n';
  for (const t of LIB.types) {
    if (!t.method_cmd_ids || !t.method_cmd_ids.length) continue;
    md += '\n### ' + t.name + ' (' + t.english + ')\n\n' + (t.explain || '') + '\n\n| 名称 | 英文 | 参数 | 返回 | 说明 |\n|---|---|---|---|---|\n';
    for (const ci of t.method_cmd_ids) {
      const c = LIB.commands[ci]; if (!c) continue;
      const args = c.args.map(a => a.name + ':' + argTypeName(a.type) + (a.state === 2 ? '?' : '')).join(', ');
      const ret = c.return_type === DT.text ? '文本型' : c.return_type === DT.bool ? '逻辑型' : c.return_type === DT.int ? '整数型' : c.return_type === DT.double ? '双精度小数型' : (typeNames[c.return_type] || '无');
      md += '| ' + c.name + ' | ' + c.english + ' | ' + args + ' | ' + ret + ' | ' + (c.explain || '').replace(/\|/g, '\\|') + ' |\n';
    }
  }
  md += '\n## 事件\n\n| 索引 | 名称 | 分组 | 参数 | 说明 |\n|---|---|---|---|---|\n';
  EVENTS.forEach((e, i) => {
    const args = e.args.map(a => a.name + ':' + argTypeName(a.type)).join(', ');
    md += '| ' + i + ' | ' + e.name + ' | ' + (e.group || '') + ' | ' + args + ' | ' + (e.explain || '').replace(/\|/g, '\\|') + ' |\n';
  });
  md += '\n## 常量\n\n| 名称 | 英文 | 值 | 说明 |\n|---|---|---|---|\n';
  for (const c of LIB.constants) md += '| ' + c.name + ' | ' + c.english + ' | ' + (c.kind === 3 ? c.value : c.value) + ' | ' + (c.explain || '').replace(/\|/g, '\\|') + ' |\n';
  fs.writeFileSync(path.join(outDir, 'webview2_api.md'), md);
}
console.log('generated v4: globals', GLOBAL_COUNT, 'class cmds', C.length, 'commands', ALL.length, 'types', TYPES.length, 'events', EVENTS.length);
