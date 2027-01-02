# Edge WebView2 浏览器支持库 API

版本: 4.14.0

命令: 844，类型: 28，事件: 79，常量: 113

## 全局命令

| 名称 | 英文 | 返回 | 说明 |
|---|---|---|---|
| 环境_取版本 | EnvVersion | 文本型 | 取支持库版本号 |
| 环境_初始化 | EnvInit | 逻辑型 | 初始化 WebView2 运行环境（可选） |
| 环境_关闭 | EnvShutdown | 无 | 关闭全部浏览器并释放环境 |
| 环境_取运行时版本 | EnvRuntimeVersion | 文本型 | 取 Edge WebView2 运行时版本 |
| 环境_取缓存目录 | EnvCacheDir | 文本型 | 取当前用户数据目录 |
| 错误_取最后错误码 | ErrGetLastCode | 整数型 | 取最近一次失败的错误码（HRESULT；0 表示无错误） |
| 错误_取最后错误文本 | ErrGetLastText | 文本型 | 取最近一次失败的错误文本（含接口名、HRESULT 与失败说明） |

## 类命令

### 浏览器 (Browser)

浏览器对象

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _浏览器构造 | BrowserCtor |  | WebView2浏览器 |  |
| _浏览器析构 | BrowserDtor |  | WebView2浏览器 |  |
| _浏览器拷贝 | BrowserCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 导航 | Navigate | 地址:文本型 | 逻辑型 |  |
| 加载HTML | LoadHtml | HTML:文本型 | 逻辑型 |  |
| 后退 | Back |  | 逻辑型 |  |
| 前进 | Forward |  | 逻辑型 |  |
| 刷新 | Reload |  | 逻辑型 |  |
| 强制刷新 | ReloadIgnoreCache |  | 逻辑型 |  |
| 停止 | Stop |  | 逻辑型 |  |
| 能否后退 | CanGoBack |  | 逻辑型 |  |
| 能否前进 | CanGoForward |  | 逻辑型 |  |
| 是否加载中 | IsLoading |  | 逻辑型 |  |
| 取地址 | GetUrl |  | 文本型 |  |
| 取标题 | GetTitle |  | 文本型 |  |
| 取HTML | GetHtml |  | 文本型 |  |
| 取Cookie管理器 | GetCookieManager |  | Cookie管理器 |  |
| 取应用界面 | GetAppUI |  | 应用界面 | 取当前浏览器的应用界面外壳对象（窗口控制、JS RPC 桥、Vue/Web 应用加载、主题与导航策略） |
| 取自动化 | GetAutomation |  | 自动化 |  |
| 取配置 | GetConfig |  | 浏览器配置 | 取浏览器当前配置的副本（浏览器配置对象） |
| 应用配置 | ApplyConfig | 配置:浏览器配置 | 逻辑型 | 应用浏览器配置；缓存目录/附加启动参数/无痕模式变化会自动重建浏览器 |
| 取高级控制器 | GetAdvancedController |  | 高级控制器 | 取当前浏览器的高级控制器对象（资源替换/内容修改、执行环境、输入事件、截图、代理） |
| 取主填表框架 | GetMainFormFill |  | 填表框架 | 取主框架的填表框架对象（主框架） |
| 取开发者DOM | GetDeveloperDOM |  | 开发者DOM | 取当前浏览器的开发者DOM对象（基于 CDP DOM 域，可穿透 shadow DOM/iframe） |
| 取用户数据 | GetUserProfile |  | 用户数据 |  |
| 置用户标识 | SetUserTag | 标识:文本型 | 逻辑型 | 设置当前浏览器用户标识 |
| 取用户标识 | GetUserTag |  | 文本型 | 取当前浏览器用户标识 |
| 置额外数据 | SetExtraData | JSON文本:文本型 | 逻辑型 | 设置当前浏览器额外数据 JSON |
| 取额外数据 | GetExtraData |  | 文本型 | 取当前浏览器额外数据 |
| 取浏览器ID | GetBrowserId |  | 整数型 | 取当前浏览器稳定 ID |
| 取窗口句柄 | GetWindowHandleText |  | 文本型 | 取浏览器宿主窗口句柄（十六进制文本） |
| 按用户标识取浏览器 | FindByUserTag | 标识:文本型 | 浏览器 | 按用户标识查找并返回浏览器对象；未找到返回空对象 |
| 按ID取浏览器 | FindById | 浏览器ID:整数型 | 浏览器 | 按稳定浏览器 ID 查找并返回浏览器对象；未找到返回空对象 |
| 取浏览器列表JSON | GetBrowserListJSON |  | 文本型 | 取全部活动浏览器 JSON 列表（id/slot/userTag/windowHandle/url/title/ready） |
| 取主框架 | GetMainFrame |  | 框架 |  |
| 是否已关闭 | IsClosed |  | 逻辑型 |  |
| 是否有文档 | HasDocument |  | 逻辑型 |  |
| 置焦点 | SetFocus |  | 逻辑型 |  |
| 打开默认下载对话框 | OpenDefaultDownloadDialog |  | 逻辑型 |  |
| 关闭默认下载对话框 | CloseDefaultDownloadDialog |  | 逻辑型 |  |
| 是否打开下载对话框 | IsDefaultDownloadDialogOpen |  | 逻辑型 |  |
| 置虚拟域名目录 | SetVirtualHostNameToFolderMapping | 主机名:文本型, 目录:文本型, 访问级别:整数型 | 逻辑型 |  |
| 清除虚拟域名目录 | ClearVirtualHostNameToFolderMapping | 主机名:文本型 | 逻辑型 |  |
| 挂起 | TrySuspend |  | 逻辑型 |  |
| 恢复 | Resume |  | 逻辑型 |  |
| 是否挂起 | IsSuspended |  | 逻辑型 |  |
| 清理证书错误操作 | ClearServerCertificateErrorActions |  | 逻辑型 |  |
| 查找开始 | FindStart | 文本:文本型, 区分大小写:逻辑型?, 全词匹配:逻辑型?, 高亮全部:逻辑型? | 逻辑型 |  |
| 查找下一个 | FindNext |  | 逻辑型 |  |
| 查找上一个 | FindPrevious |  | 逻辑型 |  |
| 停止查找 | FindStop |  | 逻辑型 |  |
| 取查找状态 | GetFindState |  | 文本型 |  |
| 导航请求 | NavigateWithWebResourceRequest | 地址:文本型, 方法:文本型?, 数据:文本型?, 请求头:文本型? | 逻辑型 |  |
| 执行脚本_JSON | ExecuteScriptJSON | 脚本:文本型 | 文本型 |  |
| 取打印设置 | CreatePrintSettings |  | 打印设置 |  |
| 打印为PDF_设置 | PrintToPdfWithSettings | 文件路径:文本型, 打印设置:打印设置 | 逻辑型 |  |
| 打印为PDF流 | PrintToPdfStream | 文件路径:文本型, 打印设置:打印设置 | 逻辑型 |  |
| 显示打印界面 | ShowPrintUI | 界面类型:整数型? | 逻辑型 |  |
| 取进程信息JSON | GetProcessInfosJSON |  | 文本型 |  |
| 置缩放 | SetZoom | 百分比:整数型 | 逻辑型 |  |
| 取缩放 | GetZoom |  | 整数型 |  |
| 置静音 | SetMuted | 逻辑:逻辑型 | 逻辑型 |  |
| 取静音 | GetMuted |  | 逻辑型 |  |
| 置UserAgent | SetUserAgent | UA:文本型 | 逻辑型 |  |
| 取UserAgent | GetUserAgent |  | 文本型 |  |
| 打开开发者工具 | OpenDevTools |  | 逻辑型 |  |
| 打印 | Print |  | 逻辑型 |  |
| 打印为PDF | PrintToPdf | 文件路径:文本型 | 逻辑型 |  |
| 截图 | Capture | 文件路径:文本型 | 逻辑型 |  |
| 执行脚本 | ExecuteScript | 脚本:文本型 | 整数型 |  |
| 执行脚本_等待 | ExecuteScriptWait | 脚本:文本型, 超时毫秒:整数型 | 文本型 |  |
| 注入脚本 | AddScript | 脚本:文本型 | 文本型 |  |
| 移除注入 | RemoveScript | ID:文本型 | 逻辑型 |  |
| 发送文本 | PostText | 文本:文本型 | 逻辑型 |  |
| 发送JSON | PostJson | JSON文本:文本型 | 逻辑型 |  |
| 清理缓存 | ClearCache |  | 逻辑型 |  |
| 执行CDP | ExecuteCDP | 方法名:文本型, 参数JSON:文本型 | 整数型 |  |
| 资源拦截_添加规则 | AddResourceRule | 地址模式:文本型, 资源类型:文本型 | 逻辑型 |  |
| 资源拦截_清除规则 | ClearResourceRules |  | 逻辑型 |  |
| 事件_屏蔽 | MaskEvent | 事件名:文本型 | 逻辑型 |  |
| 事件_取消屏蔽 | UnmaskEvent | 事件名:文本型 | 逻辑型 |  |
| 事件_是否屏蔽 | IsEventMasked | 事件名:文本型 | 逻辑型 |  |
| 事件_屏蔽组 | MaskEventGroup | 组名:文本型 | 逻辑型 |  |
| 事件_取消屏蔽组 | UnmaskEventGroup | 组名:文本型 | 逻辑型 |  |
| 事件_是否屏蔽组 | IsEventGroupMasked | 组名:文本型 | 逻辑型 |  |
| CDP订阅 | CdpSubscribe | 事件名:文本型 | 逻辑型 |  |
| CDP取消订阅 | CdpUnsubscribe | 事件名:文本型 | 逻辑型 |  |
| 继承来源浏览器环境 | InheritFrom | 源浏览器:浏览器, 包含登录态:逻辑型?, 包含代理:逻辑型? | 逻辑型 |  |
| 发送共享缓冲区 | PostSharedBufferToScript | 内容:文本型, 附加JSON:文本型? | 逻辑型 |  |
| 置宿主对象 | AddHostObjectToScript | 名称:文本型, JSON文本:文本型 | 逻辑型 |  |
| 移除宿主对象 | RemoveHostObjectFromScript | 名称:文本型 | 逻辑型 |  |
| 显示另存为界面 | ShowSaveAsUI |  | 逻辑型 |  |
| 导出登录态JSON | ExportStorageStateJSON |  | 文本型 |  |
| 导出登录态到文件 | ExportStorageStateFile | 路径:文本型 | 逻辑型 |  |
| 导入登录态JSON | ImportStorageStateJSON | JSON文本:文本型, 导入后刷新:逻辑型? | 逻辑型 |  |
| 导入登录态文件 | ImportStorageStateFile | 路径:文本型, 导入后刷新:逻辑型? | 逻辑型 |  |
| 批量执行填表 | BatchFormFill | 数据源JSON或路径:文本型, 字段JSON:文本型, 选项JSON:文本型? | 文本型 |  |
| 人工接管暂停 | ManualPause | 原因:文本型?, 超时毫秒:整数型? | 逻辑型 |  |
| 人工接管继续 | ManualResume |  | 逻辑型 |  |
| 是否等待人工接管 | IsManualPaused |  | 逻辑型 |  |
| 取最后错误码 | GetLastErrorCode |  | 整数型 | 取本浏览器最后错误码（HRESULT；0 表示无错误） |
| 取最后错误文本 | GetLastErrorText |  | 文本型 | 取本浏览器最后错误文本（接口名+说明+HRESULT） |
| 清除最后错误 | ClearLastError |  | 逻辑型 | 清除本浏览器最后错误 |
| 任务_提交 | TaskSubmit | 操作名:文本型, 参数1:文本型?, 参数2:文本型?, 参数3:文本型?, 参数4:文本型? | 整数型 | 提交任务到 Owner(主 UI)线程异步执行，返回任务ID。支持操作名：ping/navigate/exec/getURL/getTitle/getHTML/click/input/getText/getAttr/exists/wait/cdp/cookieGet/screenshot/pdf；参数依次为 参数1..参数4（文本） |
| 任务_等待 | TaskWait | 任务ID:整数型, 超时毫秒:整数型? | 逻辑型 | 等待任务完成；超时返回假（任务可能仍执行，可用状态查询）；可在任意线程调用 |
| 任务_取结果 | TaskGetResult | 任务ID:整数型 | 文本型 | 取任务结果文本（成功后有效） |
| 任务_取状态 | TaskGetStatus | 任务ID:整数型 | 整数型 | 取任务状态：0 等待中 1 执行中 2 成功 3 失败 4 已取消；-1 任务不存在 |
| 任务_取消 | TaskCancel | 任务ID:整数型 | 逻辑型 | 取消任务：等待中直接取消；执行中标记取消请求 |
| 任务_释放 | TaskRelease | 任务ID:整数型 | 逻辑型 | 释放已完成任务记录（未完成需先等待或取消） |
| 任务_队列长度 | TaskQueueLength |  | 整数型 | 取当前浏览器处于等待或执行中的任务数量 |
| 任务_导出轨迹 | TaskExportTrace | 包含活动任务:逻辑型? | 文本型 | 导出任务轨迹 JSON：任务ID、操作、状态、参数、结果与错误 |
| 任务_置失败快照目录 | TaskSetFailureSnapshotDir | 目录:文本型 | 逻辑型 | 设置任务失败现场快照目录；空文本关闭快照 |
| 任务_置失败快照配置 | TaskSetFailureSnapshotConfig | 截图:逻辑型?, HTML:逻辑型?, 日志:逻辑型?, 最大字节:整数型? | 逻辑型 | 配置失败快照采集项与采集文件总大小上限（字节，默认 524288，info.json 不计入）；缺省参数保持当前值 |
| 任务_取失败快照 | TaskGetFailureSnapshot |  | 文本型 | 取最近一次失败快照信息 JSON（任务ID、错误、文件路径） |

### 请求 (Request)

请求对象

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _请求构造 | RequestCtor |  | WebView2浏览器 |  |
| _请求析构 | RequestDtor |  | WebView2浏览器 |  |
| _请求拷贝 | RequestCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 取地址 | ReqGetUrl |  | 文本型 |  |
| 置地址 | ReqSetUrl | 地址:文本型 | 逻辑型 |  |
| 取类型 | ReqGetMethod |  | 文本型 |  |
| 置类型 | ReqSetMethod | 类型:文本型 | 逻辑型 |  |
| 取请求头 | ReqGetHeader | 名称:文本型 | 文本型 |  |
| 取全部请求头 | ReqGetHeaders |  | 文本型 |  |
| 置请求头 | ReqSetHeader | 名称:文本型, 值:文本型 | 逻辑型 |  |
| 删除请求头 | ReqRemoveHeader | 名称:文本型 | 逻辑型 |  |
| 置全部请求头JSON | SetHeadersJSON | JSON文本:文本型, 删除其他:逻辑型? | 逻辑型 | 用 JSON 对象批量设置请求头；删除其他=真时先清空已有请求头 |
| 取POST数据 | ReqGetPostData |  | 文本型 |  |
| 置POST数据 | ReqSetPostData | 数据:文本型 | 逻辑型 |  |
| 取POST数据长度 | GetPostDataLength |  | 整数型 | 取 POST 请求体字节长度 |
| 取POST数据Base64 | GetPostDataBase64 |  | 文本型 | 取 POST 请求体 Base64 文本（适合二进制数据） |
| 置POST数据Base64 | SetPostDataBase64 | Base64文本:文本型 | 逻辑型 | 用 Base64 文本设置 POST 请求体（支持二进制/大请求体） |
| 取标识 | GetId |  | 整数型 | 取当前请求对象标识（事件期内唯一） |
| 是否只读 | IsReadOnly |  | 逻辑型 | 判断当前请求是否只读（导航请求或已提交的资源请求） |
| 取来路地址 | ReqGetReferrer |  | 文本型 |  |
| 置来路地址 | ReqSetReferrer | 来路地址:文本型 | 逻辑型 |  |
| 是否用户动作 | ReqIsUserGesture |  | 逻辑型 |  |
| 是否重定向 | ReqIsRedirect |  | 逻辑型 |  |
| 取资源类型 | ReqGetResourceType |  | 文本型 |  |
| 取消 | ReqCancel |  | 逻辑型 |  |
| 继续 | ReqContinue |  | 逻辑型 |  |
| 重定向 | ReqRedirect | 新地址:文本型 | 逻辑型 |  |
| 保留 | ReqRetain |  | 逻辑型 |  |
| 释放 | ReqRelease |  | 逻辑型 |  |

### 响应 (Response)

响应对象

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _响应构造 | ResponseCtor |  | WebView2浏览器 |  |
| _响应析构 | ResponseDtor |  | WebView2浏览器 |  |
| _响应拷贝 | ResponseCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 取状态 | RespGetStatus |  | 整数型 |  |
| 置状态 | RespSetStatus | 状态码:整数型 | 逻辑型 |  |
| 取状态文本 | RespGetStatusText |  | 文本型 |  |
| 置状态文本 | RespSetStatusText | 文本:文本型 | 逻辑型 |  |
| 取MIME类型 | RespGetMime |  | 文本型 |  |
| 置MIME类型 | RespSetMime | 文本:文本型 | 逻辑型 |  |
| 取字符集 | RespGetCharset |  | 文本型 |  |
| 置字符集 | RespSetCharset | 文本:文本型 | 逻辑型 |  |
| 取响应头 | RespGetHeader | 名称:文本型 | 文本型 |  |
| 取全部响应头 | RespGetHeaders |  | 文本型 |  |
| 置响应头 | RespSetHeader | 名称:文本型, 值:文本型 | 逻辑型 |  |
| 删除响应头 | RespRemoveHeader | 名称:文本型 | 逻辑型 |  |
| 置内容 | RespSetBody | 内容:文本型 | 逻辑型 |  |
| 置内容_文件 | RespSetBodyFile | 文件路径:文本型 | 逻辑型 |  |
| 取内容 | RespGetBody |  | 文本型 |  |
| 取内容长度 | RespGetBodyLen |  | 整数型 |  |
| 置全部响应头JSON | SetHeadersJSON | JSON文本:文本型, 删除其他:逻辑型? | 逻辑型 | 用 JSON 对象批量设置响应头；删除其他=真时先清空已有响应头 |
| 取内容Base64 | GetBodyBase64 |  | 文本型 | 取响应体 Base64 文本（适合二进制内容） |
| 置内容Base64 | SetBodyBase64 | Base64文本:文本型 | 逻辑型 | 用 Base64 文本设置响应体（支持二进制内容） |
| 保存内容到文件 | SaveBodyToFile | 文件路径:文本型 | 逻辑型 | 将当前响应体按原始字节保存到文件 |
| 取标识 | GetId |  | 整数型 | 取当前响应对象标识（事件期内唯一） |
| 保留 | RespRetain |  | 逻辑型 |  |
| 释放 | RespRelease |  | 逻辑型 |  |

### 框架 (Frame)

框架对象（主框架或子框架）

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _框架构造 | FrameCtor |  | WebView2浏览器 |  |
| _框架析构 | FrameDtor |  | WebView2浏览器 |  |
| _框架拷贝 | FrameCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 取地址 | GetUrl |  | 文本型 |  |
| 取名称 | GetName |  | 文本型 |  |
| 载入地址 | LoadUrl | 地址:文本型 | 逻辑型 |  |
| 取源码 | GetSource |  | 文本型 |  |
| 是否主框架 | GetIsMain |  | 逻辑型 |  |
| 是否有效 | GetIsValid |  | 逻辑型 |  |
| 执行脚本 | ExecuteScript | 脚本:文本型 | 文本型 |  |
| 保留 | Retain |  | 逻辑型 |  |
| 释放 | Release |  | 逻辑型 |  |
| 执行脚本 | ExecuteScript | 脚本:文本型 | 整数型 |  |
| 执行脚本_等待 | ExecuteScriptWait | 脚本:文本型, 超时毫秒:整数型 | 文本型 |  |

### 过滤器 (Filter)

资源响应过滤器对象

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _过滤器构造 | FilterCtor |  | WebView2浏览器 |  |
| _过滤器析构 | FilterDtor |  | WebView2浏览器 |  |
| _过滤器拷贝 | FilterCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 置状态 | RespSetStatus | 状态码:整数型 | 逻辑型 |  |
| 置状态文本 | RespSetStatusText | 文本:文本型 | 逻辑型 |  |
| 置MIME类型 | RespSetMime | 文本:文本型 | 逻辑型 |  |
| 置字符集 | RespSetCharset | 文本:文本型 | 逻辑型 |  |
| 置响应头 | RespSetHeader | 名称:文本型, 值:文本型 | 逻辑型 |  |
| 删除响应头 | RespRemoveHeader | 名称:文本型 | 逻辑型 |  |
| 置内容 | RespSetBody | 内容:文本型 | 逻辑型 |  |
| 置内容_文件 | RespSetBodyFile | 文件路径:文本型 | 逻辑型 |  |
| 置全部响应头JSON | SetHeadersJSON | JSON文本:文本型, 删除其他:逻辑型? | 逻辑型 | 用 JSON 对象批量设置响应头；删除其他=真时先清空已有响应头 |
| 置内容Base64 | SetBodyBase64 | Base64文本:文本型 | 逻辑型 | 用 Base64 文本设置响应体（支持二进制内容） |
| 取状态 | RespGetStatus |  | 整数型 |  |
| 取状态文本 | RespGetStatusText |  | 文本型 |  |
| 取MIME类型 | RespGetMime |  | 文本型 |  |
| 取字符集 | RespGetCharset |  | 文本型 |  |
| 取响应头 | RespGetHeader | 名称:文本型 | 文本型 |  |
| 取全部响应头 | RespGetHeaders |  | 文本型 |  |
| 取内容 | RespGetBody |  | 文本型 |  |
| 取内容长度 | RespGetBodyLen |  | 整数型 |  |
| 取内容Base64 | GetBodyBase64 |  | 文本型 | 取响应体 Base64 文本（适合二进制内容） |
| 取标识 | GetId |  | 整数型 | 取当前响应对象标识（事件期内唯一） |
| 保留 | RespRetain |  | 逻辑型 |  |
| 释放 | RespRelease |  | 逻辑型 |  |
| 是否已修改 | IsModified |  | 逻辑型 |  |

### 下载 (Download)

下载任务对象

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _下载构造 | DownloadCtor |  | WebView2浏览器 |  |
| _下载析构 | DownloadDtor |  | WebView2浏览器 |  |
| _下载拷贝 | DownloadCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 取地址 | GetUrl |  | 文本型 |  |
| 取保存路径 | GetPath |  | 文本型 |  |
| 置保存路径 | SetPath | 路径:文本型 | 逻辑型 |  |
| 取状态 | GetState |  | 文本型 |  |
| 取状态码 | GetStateCode |  | 整数型 |  |
| 取已接收字节 | GetBytesReceived |  | 文本型 |  |
| 取总字节 | GetTotalBytes |  | 文本型 |  |
| 能否继续 | GetCanResume |  | 逻辑型 |  |
| 取中断原因 | GetInterruptReason |  | 整数型 |  |
| 暂停 | Pause |  | 逻辑型 |  |
| 继续 | Resume |  | 逻辑型 |  |
| 取消 | Cancel |  | 逻辑型 |  |
| 保留 | Retain |  | 逻辑型 |  |
| 释放 | Release |  | 逻辑型 |  |

### 脚本对话框 (ScriptDialog)

页面脚本对话框对象

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _脚本对话框构造 | ScriptDialogCtor |  | WebView2浏览器 |  |
| _脚本对话框析构 | ScriptDialogDtor |  | WebView2浏览器 |  |
| _脚本对话框拷贝 | ScriptDialogCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 取类型 | GetKind |  | 整数型 |  |
| 取类型文本 | GetKindText |  | 文本型 |  |
| 取地址 | GetUri |  | 文本型 |  |
| 取消息 | GetMessage |  | 文本型 |  |
| 取默认文本 | GetDefaultText |  | 文本型 |  |
| 取结果文本 | GetResultText |  | 文本型 |  |
| 置结果文本 | SetResultText | 文本:文本型 | 逻辑型 |  |
| 接受 | Accept |  | 逻辑型 |  |
| 取消 | Cancel |  | 逻辑型 |  |

### 权限请求 (Permission)

页面权限请求对象

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _权限请求构造 | PermissionCtor |  | WebView2浏览器 |  |
| _权限请求析构 | PermissionDtor |  | WebView2浏览器 |  |
| _权限请求拷贝 | PermissionCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 取权限类型 | GetKind |  | 整数型 |  |
| 取权限类型文本 | GetKindText |  | 文本型 |  |
| 取地址 | GetUri |  | 文本型 |  |
| 取是否用户发起 | IsUserInitiated |  | 逻辑型 |  |
| 取状态 | GetState |  | 整数型 |  |
| 置状态 | SetState | 状态:整数型 | 逻辑型 |  |
| 允许 | Allow |  | 逻辑型 |  |
| 拒绝 | Deny |  | 逻辑型 |  |

### 认证请求 (Auth)

HTTP 基本认证请求对象

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _认证请求构造 | AuthCtor |  | WebView2浏览器 |  |
| _认证请求析构 | AuthDtor |  | WebView2浏览器 |  |
| _认证请求拷贝 | AuthCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 取地址 | GetUri |  | 文本型 |  |
| 取认证方案 | GetChallenge |  | 文本型 |  |
| 取账号 | GetUserName |  | 文本型 |  |
| 取密码 | GetPassword |  | 文本型 |  |
| 置账号密码 | SetCredential | 账号:文本型, 密码:文本型 | 逻辑型 |  |
| 取消 | Cancel |  | 逻辑型 |  |

### 证书错误 (Cert)

服务端证书错误对象

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _证书错误构造 | CertCtor |  | WebView2浏览器 |  |
| _证书错误析构 | CertDtor |  | WebView2浏览器 |  |
| _证书错误拷贝 | CertCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 取错误码 | GetErrorCode |  | 整数型 |  |
| 取地址 | GetUri |  | 文本型 |  |
| 取证书信息 | GetCertificate |  | 文本型 |  |
| 继续 | Continue |  | 逻辑型 |  |
| 取消 | Cancel |  | 逻辑型 |  |
| 取动作 | GetAction |  | 整数型 |  |
| 置动作 | SetAction | 动作:整数型 | 逻辑型 |  |

### 新窗口请求 (NewWindow)

新窗口请求对象

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _新窗口请求构造 | NewWindowCtor |  | WebView2浏览器 |  |
| _新窗口请求析构 | NewWindowDtor |  | WebView2浏览器 |  |
| _新窗口请求拷贝 | NewWindowCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 取地址 | GetUri |  | 文本型 |  |
| 取是否用户动作 | IsUserInitiated |  | 逻辑型 |  |
| 取窗口特征 | GetFeatures |  | 文本型 |  |
| 置已处理 | SetHandled | 已处理:逻辑型 | 逻辑型 |  |
| 阻止 | Block |  | 逻辑型 |  |
| 在当前窗口打开 | OpenInCurrent |  | 逻辑型 |  |
| 取已处理 | GetHandled |  | 逻辑型 |  |
| 取来源浏览器ID | GetParentBrowserId |  | 整数型 |  |
| 在指定浏览器打开 | OpenInBrowser | 浏览器:浏览器 | 逻辑型 |  |
| 在指定标识浏览器打开 | OpenInTag | 用户标识:文本型 | 逻辑型 |  |

### 菜单请求 (MenuRequest)

右键菜单请求对象

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _菜单请求构造 | MenuRequestCtor |  | WebView2浏览器 |  |
| _菜单请求析构 | MenuRequestDtor |  | WebView2浏览器 |  |
| _菜单请求拷贝 | MenuRequestCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 取目标类型 | GetTargetKind |  | 整数型 |  |
| 取目标类型文本 | GetTargetKindText |  | 文本型 |  |
| 取页面地址 | GetPageUri |  | 文本型 |  |
| 取框架地址 | GetFrameUri |  | 文本型 |  |
| 取是否可编辑 | GetIsEditable |  | 逻辑型 |  |
| 取是否主框架 | GetIsMainFrame |  | 逻辑型 |  |
| 取是否有链接 | GetHasLinkUri |  | 逻辑型 |  |
| 取链接地址 | GetLinkUri |  | 文本型 |  |
| 取是否有选区 | GetHasSelection |  | 逻辑型 |  |
| 取选中文本 | GetSelectionText |  | 文本型 |  |
| 取菜单项数量 | GetMenuItemCount |  | 整数型 |  |
| 取菜单项名称 | GetMenuItemName | 索引:整数型 | 文本型 |  |
| 取菜单项文本 | GetMenuItemLabel | 索引:整数型 | 文本型 |  |
| 取菜单项命令ID | GetMenuItemCommandId | 索引:整数型 | 整数型 |  |
| 取菜单项类型 | GetMenuItemKind | 索引:整数型 | 整数型 |  |
| 取菜单项是否可用 | GetMenuItemEnabled | 索引:整数型 | 逻辑型 |  |
| 置菜单项是否可用 | SetMenuItemEnabled | 索引:整数型, 可用:逻辑型 | 逻辑型 |  |
| 取菜单项是否选中 | GetMenuItemChecked | 索引:整数型 | 逻辑型 |  |
| 取菜单项JSON | GetMenuItemsJson |  | 文本型 |  |
| 取目标信息JSON | GetTargetJson |  | 文本型 |  |
| 置已处理 | SetHandled | 已处理:逻辑型 | 逻辑型 |  |
| 阻止默认 | BlockDefault |  | 逻辑型 |  |
| 取是否已处理 | GetHandled |  | 逻辑型 |  |

### 客户端证书请求 (ClientCertRequest)

TLS 客户端证书请求对象

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _客户端证书请求构造 | ClientCertRequestCtor |  | WebView2浏览器 |  |
| _客户端证书请求析构 | ClientCertRequestDtor |  | WebView2浏览器 |  |
| _客户端证书请求拷贝 | ClientCertRequestCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 取主机 | GetHost |  | 文本型 |  |
| 取端口 | GetPort |  | 整数型 |  |
| 取是否代理 | GetIsProxy |  | 逻辑型 |  |
| 取证书数量 | GetCertCount |  | 整数型 |  |
| 取证书信息 | GetCertInfo | 索引:整数型 | 文本型 |  |
| 取全部证书JSON | GetCertsJson |  | 文本型 |  |
| 选择证书 | SelectCertificate | 索引:整数型 | 逻辑型 |  |
| 取消 | Cancel |  | 逻辑型 |  |
| 置已处理 | SetHandled | 已处理:逻辑型 | 逻辑型 |  |
| 取已处理 | GetHandled |  | 逻辑型 |  |
| 取选中索引 | GetSelectedIndex |  | 整数型 |  |

### Cookie管理器 (CookieManager)

Cookie 管理对象

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _Cookie管理器构造 | CookieManagerCtor |  | WebView2浏览器 |  |
| _Cookie管理器析构 | CookieManagerDtor |  | WebView2浏览器 |  |
| _Cookie管理器拷贝 | CookieManagerCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 取Cookies | GetCookies | URL:文本型 | 文本型 |  |
| 置Cookie | SetCookie | URL:文本型, 名称:文本型, 值:文本型 | 逻辑型 |  |
| 删除Cookie | DeleteCookie | URL:文本型, 名称:文本型 | 逻辑型 |  |
| 清空Cookies | ClearCookies |  | 逻辑型 |  |
| 取Cookie值 | GetCookieValue | URL:文本型, 名称:文本型 | 文本型 |  |
| 取全部CookiesJSON | GetAllCookiesJSON |  | 文本型 | 通过 CDP 取当前环境全部 Cookie JSON（含 domain/path/secure/httpOnly/isSession/expires/sameSite） |
| 置CookieJSON | SetCookieJSON | JSON文本:文本型 | 逻辑型 | 按 JSON 对象设置 Cookie：name/value/url或domain/path/secure/httpOnly/sameSite/expires |

### 自动化 (Automation)

浏览器级自动化对象（脚本、CDP、消息、截图、PDF、注入）；元素填表方法为兼容入口，内部转发主框架填表框架

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _自动化构造 | AutomationCtor |  | WebView2浏览器 |  |
| _自动化析构 | AutomationDtor |  | WebView2浏览器 |  |
| _自动化拷贝 | AutomationCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 执行脚本 | ExecuteScript | 脚本:文本型 | 文本型 |  |
| 执行脚本异步 | ExecuteScriptAsync | 脚本:文本型 | 整数型 |  |
| 注入脚本 | AddScript | 脚本:文本型 | 文本型 |  |
| 移除注入 | RemoveScript | ID:文本型 | 逻辑型 |  |
| 发送文本 | PostText | 文本:文本型 | 逻辑型 |  |
| 发送JSON | PostJson | JSON文本:文本型 | 逻辑型 |  |
| 执行CDP | ExecuteCDP | 方法名:文本型, 参数JSON:文本型 | 整数型 |  |
| 取HTML | GetHtml |  | 文本型 |  |
| 取标题 | GetTitle |  | 文本型 |  |
| 取地址 | GetUrl |  | 文本型 |  |
| 截图 | Capture | 文件路径:文本型 | 逻辑型 |  |
| 打印为PDF | PrintToPdf | 文件路径:文本型 | 逻辑型 |  |
| 点击元素 | ClickElement | 选择器:文本型 | 逻辑型 | 兼容入口：转发到主框架填表框架的 点击元素(选择器, 0) |
| 输入文本 | InputText | 选择器:文本型, 文本:文本型 | 逻辑型 | 兼容入口：转发到主框架填表框架的 置元素内容(选择器, 0, 文本) |
| 取元素文本 | GetElementText | 选择器:文本型 | 文本型 | 兼容入口：转发到主框架填表框架的 取元素内文本(选择器, 0) |
| 取元素属性 | GetElementAttribute | 选择器:文本型, 属性名:文本型 | 文本型 | 兼容入口：转发到主框架填表框架的 取元素属性(选择器, 0, 属性名) |
| 判断元素存在 | ElementExists | 选择器:文本型 | 逻辑型 | 兼容入口：转发到主框架填表框架的 元素是否存在(选择器, 0) |
| 等待元素 | WaitElement | 选择器:文本型, 超时毫秒:整数型 | 逻辑型 | 兼容入口：轮询主框架填表框架的 元素是否存在(选择器, 0) |

### 浏览器配置 (BrowserConfig)

浏览器配置对象（默认配置 + 自定义缓存/运行期设置）

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _浏览器配置构造 | BrowserConfigCtor |  | WebView2浏览器 |  |
| _浏览器配置析构 | BrowserConfigDtor |  | WebView2浏览器 |  |
| _浏览器配置拷贝 | BrowserConfigCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 重置 | Reset |  | 逻辑型 | 重置为默认配置 |
| 置缓存模式 | SetCacheMode | 模式:整数型 | 逻辑型 | 缓存模式：0 默认；1 自定义缓存目录；2 无痕模式；3 禁用缓存 |
| 取缓存模式 | GetCacheMode |  | 整数型 | 取缓存模式：0 默认；1 自定义缓存目录；2 无痕模式；3 禁用缓存 |
| 置缓存目录 | SetCacheDir | 路径:文本型 | 逻辑型 | 自定义缓存目录；非空且模式为 0 时自动切换为模式 1 |
| 取缓存目录 | GetCacheDir |  | 文本型 | 取自定义缓存目录 |
| 置禁用缓存 | SetDisableCache | 逻辑:逻辑型 | 逻辑型 | 禁用 HTTP 缓存（基于 CDP Network.setCacheDisabled） |
| 取禁用缓存 | GetDisableCache |  | 逻辑型 | 取是否禁用缓存（模式 3 时恒为真） |
| 置无痕模式 | SetIncognito | 逻辑:逻辑型 | 逻辑型 | 无痕模式（InPrivate）；开启对应模式 2，关闭则恢复模式 0 |
| 取无痕模式 | GetIncognito |  | 逻辑型 | 取是否无痕模式 |
| 置附加启动参数 | SetArgs | 参数:文本型 | 逻辑型 | 附加 WebView2 环境启动参数（如 --disable-gpu） |
| 取附加启动参数 | GetArgs |  | 文本型 | 取附加 WebView2 环境启动参数 |
| 置缩放百分比 | SetZoom | 百分比:整数型 | 逻辑型 | 页面缩放百分比（25-500，100 为原始大小） |
| 取缩放百分比 | GetZoom |  | 整数型 |  |
| 置静音 | SetMuted | 逻辑:逻辑型 | 逻辑型 | 是否静音页面音频 |
| 取静音 | GetMuted |  | 逻辑型 |  |
| 置UserAgent | SetUserAgent | UA:文本型 | 逻辑型 | 自定义 UserAgent；留空恢复默认 |
| 取UserAgent | GetUserAgent |  | 文本型 |  |
| 置允许右键菜单 | SetContextMenu | 逻辑:逻辑型 | 逻辑型 | 是否允许浏览器默认右键菜单 |
| 取允许右键菜单 | GetContextMenu |  | 逻辑型 |  |
| 置允许开发者工具 | SetDevTools | 逻辑:逻辑型 | 逻辑型 | 是否允许开发者工具 |
| 取允许开发者工具 | GetDevTools |  | 逻辑型 |  |
| 置允许缩放 | SetZoomControl | 逻辑:逻辑型 | 逻辑型 | 是否允许用户缩放页面 |
| 取允许缩放 | GetZoomControl |  | 逻辑型 |  |
| 置显示状态栏 | SetStatusBar | 逻辑:逻辑型 | 逻辑型 | 是否显示浏览器状态栏 |
| 取显示状态栏 | GetStatusBar |  | 逻辑型 |  |
| 置允许脚本弹窗 | SetScriptDialogs | 逻辑:逻辑型 | 逻辑型 | 是否允许 alert/confirm/prompt 默认对话框 |
| 取允许脚本弹窗 | GetScriptDialogs |  | 逻辑型 |  |
| 置新窗口模式 | SetNewWindowMode | 模式:文本型 | 逻辑型 | 新窗口处理模式：当前窗口打开 / 系统浏览器打开 / 阻止 |
| 取新窗口模式 | GetNewWindowMode |  | 文本型 |  |
| 置下载目录 | SetDownloadDir | 目录:文本型 | 逻辑型 | 自动保存下载文件的目录；留空使用默认行为 |
| 取下载目录 | GetDownloadDir |  | 文本型 |  |
| 置允许浏览器快捷键 | SetBrowserAcceleratorKeys | 逻辑:逻辑型 | 逻辑型 |  |
| 取允许浏览器快捷键 | GetBrowserAcceleratorKeys |  | 逻辑型 |  |
| 置允许密码保存 | SetPasswordAutosave | 逻辑:逻辑型 | 逻辑型 |  |
| 取允许密码保存 | GetPasswordAutosave |  | 逻辑型 |  |
| 置允许自动填充 | SetGeneralAutofill | 逻辑:逻辑型 | 逻辑型 |  |
| 取允许自动填充 | GetGeneralAutofill |  | 逻辑型 |  |
| 置允许捏合缩放 | SetPinchZoom | 逻辑:逻辑型 | 逻辑型 |  |
| 取允许捏合缩放 | GetPinchZoom |  | 逻辑型 |  |
| 置允许滑动导航 | SetSwipeNavigation | 逻辑:逻辑型 | 逻辑型 |  |
| 取允许滑动导航 | GetSwipeNavigation |  | 逻辑型 |  |
| 置隐藏PDF工具栏项 | SetHiddenPdfToolbarItems | 掩码:整数型 | 逻辑型 |  |
| 取隐藏PDF工具栏项 | GetHiddenPdfToolbarItems |  | 整数型 |  |
| 置要求信誉检查 | SetReputationCheckingRequired | 逻辑:逻辑型 | 逻辑型 |  |
| 取要求信誉检查 | GetReputationCheckingRequired |  | 逻辑型 |  |
| 置非客户区支持 | SetNonClientRegionSupport | 逻辑:逻辑型 | 逻辑型 |  |
| 取非客户区支持 | GetNonClientRegionSupport |  | 逻辑型 |  |
| 置配置名称 | SetProfileName | 名称:文本型 | 逻辑型 | 共享配置名称：同一 WebView2 环境下同名配置共享 Cookie/缓存，不同名称隔离；空文本使用默认配置；应用后需重启控制器 |
| 取配置名称 | GetProfileName |  | 文本型 | 取共享配置名称 |
| 置用户标识 | SetUserTag | 标识:文本型 | 逻辑型 | 设置浏览器用户标识（应用配置后写入浏览器，用于按标识查找） |
| 取用户标识 | GetUserTag |  | 文本型 | 取浏览器用户标识 |
| 置额外数据 | SetExtraData | JSON文本:文本型 | 逻辑型 | 设置浏览器额外数据 JSON（应用配置后写入浏览器） |
| 取额外数据 | GetExtraData |  | 文本型 | 取浏览器额外数据 JSON |

### 高级控制器 (AdvancedController)

高级控制器对象（资源替换/内容修改、执行环境与JS、输入事件、截图、代理）

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _高级控制器构造 | AdvancedControllerCtor |  | WebView2浏览器 |  |
| _高级控制器析构 | AdvancedControllerDtor |  | WebView2浏览器 |  |
| _高级控制器拷贝 | AdvancedControllerCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 是否为空 | IsEmpty |  | 逻辑型 |  |
| 取浏览器 | GetBrowser |  | 浏览器 |  |
| 取开发者DOM | GetDeveloperDOM |  | 开发者DOM | 取当前浏览器的开发者DOM对象（基于 CDP DOM 域，可穿透 shadow DOM/iframe） |
| 置空 | Clear |  | 逻辑型 |  |
| 清理数据 | CleanData |  | 逻辑型 | 清理当前浏览器全部高级控制器设置的规则、代理、执行环境数据 |
| 过滤器_修改内容 | FilterModifyContent | 匹配模式:整数型, 目标地址:文本型, 替换模式:整数型, 目标文本:文本型, 替换文本:文本型 | 逻辑型 | 对匹配地址的响应内容做替换/插入。匹配模式：0 完全匹配；1 模糊匹配(包含)；2 模糊头匹配(后缀)；3 模糊尾匹配(前缀)。替换模式：0 修改首个；1 修改全部；2 首个后插入；3 全部后插入 |
| 过滤器_取消修改内容 | FilterCancelModify | 目标地址:文本型 | 逻辑型 | 取消对应目标地址已设置的内容修改规则 |
| 过滤器_取消全部修改内容 | FilterCancelAllModify |  | 逻辑型 | 取消当前浏览器全部内容修改规则 |
| 过滤器_替换资源_数据 | FilterReplaceData | 匹配模式:整数型, 目标地址:文本型, MINI类型:文本型, 响应协议头:文本型, 替换的数据:文本型 | 逻辑型 | 用文本数据整体替换目标地址的资源，MINI类型如 text/html、application/javascript；响应协议头为多行文本(名称: 值) |
| 过滤器_替换资源_文件 | FilterReplaceFile | 匹配模式:整数型, 目标地址:文本型, MINI类型:文本型, 响应协议头:文本型, 替换的文件:文本型 | 逻辑型 | 用本地文件整体替换目标地址的资源，MINI类型如 text/html、application/javascript；响应协议头为多行文本(名称: 值) |
| 过滤器_取消替换资源 | FilterCancelReplace | 目标地址:文本型 | 逻辑型 | 取消对应目标地址的资源替换规则 |
| 过滤器_取消全部替换资源 | FilterCancelAllReplace |  | 逻辑型 | 取消当前浏览器全部资源替换规则 |
| WebSocket_启用拦截 | EnableWebSocketIntercept | 启用:逻辑型 | 逻辑型 | 启用 WebSocket 事件（当前库 WebSocket 事件已默认可用，此命令保持兼容） |
| 高级_设置代理 | SetProxy | 代理地址:文本型, 代理账号:文本型, 代理密码:文本型 | 逻辑型 | 设置当前浏览器代理地址（如 http://127.0.0.1:8888 或 socks5://127.0.0.1:1080），基于独立 WebView2 环境启动参数，修改后会自动重建浏览器；暂不支持账号密码认证 |
| 高级_清空代理 | ClearProxy |  | 逻辑型 | 清空当前浏览器代理并重建浏览器 |
| 高级_启用执行环境 | EnableExecutionContext | 启用:逻辑型 | 逻辑型 | 启用/关闭执行环境收集（基于 CDP Runtime），启用后可使用执行JS系列命令 |
| 高级_取当前环境ID清单 | GetExecutionContextList |  | 文本型 | 取当前执行环境清单 JSON：[{"id":1,"frameId":"...","name":"","origin":"..."}] |
| 高级_执行JS | ExecuteJS | JS文本:文本型, 环境ID:整数型 | 文本型 | 在指定环境ID执行JS并返回结果（同步等待） |
| 高级_执行JS_框架ID | ExecuteJSByFrameId | JS文本:文本型, 框架ID:文本型 | 文本型 | 按框架ID执行JS（框架ID来自 高级_取当前环境ID清单） |
| 高级_执行JS_框架序号 | ExecuteJSByFrameIndex | JS文本:文本型, 框架序号:整数型 | 文本型 | 按框架序号执行JS（从0开始，一般0为主框架） |
| 高级_执行JS_全部框架 | ExecuteJSAllFrames | JS文本:文本型 | 文本型 | 在所有框架执行JS，返回 JSON 结果数组 |
| 高级_执行JS_主框架 | ExecuteJSMainFrame | JS文本:文本型 | 文本型 | 在主框架执行JS并返回结果 |
| 高级_发送触摸事件 | SendTouchEvent | 类型:整数型, 横坐标:整数型, 纵坐标:整数型, 修饰符:整数型 | 逻辑型 |  |
| 高级触摸_按下 | TouchDown | 横坐标:整数型, 纵坐标:整数型 | 逻辑型 |  |
| 高级触摸_单击 | TouchClick | 横坐标:整数型, 纵坐标:整数型, 单击延时:整数型 | 逻辑型 |  |
| 高级触摸_放开 | TouchUp | 横坐标:整数型, 纵坐标:整数型 | 逻辑型 |  |
| 高级触摸_取消 | TouchCancel | 横坐标:整数型, 纵坐标:整数型 | 逻辑型 |  |
| 高级触摸_移动 | TouchMove | 横坐标:整数型, 纵坐标:整数型 | 逻辑型 |  |
| 高级_发送键盘事件 | SendKeyEvent | 类型:文本型, 修饰键:整数型, 文本:文本型, 未修饰文本:文本型, 关键标识符:文本型, 代码:文本型, 按键:文本型, 系统虚拟键代码:整数型, 本机虚拟键代码:整数型, 自动重复:逻辑型, 是否为键盘:逻辑型, 是否为系统:逻辑型, 键盘位置:整数型 | 逻辑型 |  |
| 高级键盘_按下 | KeyDown | 键代码:整数型, 修饰键:整数型, 是否为键盘:逻辑型 | 逻辑型 |  |
| 高级键盘_单击 | KeyClick | 键代码:整数型, 修饰键:整数型, 单击延时:整数型, 是否为键盘:逻辑型 | 逻辑型 |  |
| 高级键盘_放开 | KeyUp | 键代码:整数型, 修饰键:整数型, 是否为键盘:逻辑型 | 逻辑型 |  |
| 高级键盘_输入文本 | KeyInputText | 文本:文本型, 逐字输入延时:整数型 | 逻辑型 |  |
| 高级键盘_输入字符 | KeyInputChar | 文本:文本型 | 逻辑型 |  |
| 高级_发送鼠标事件 | SendMouseEvent | 类型:文本型, 横坐标:整数型, 纵坐标:整数型, 修饰键:整数型, 按键文本:文本型, 按键集:整数型, 点击次数:整数型, CSS像素横坐标:整数型, CSS像素纵坐标:整数型, 指针类型:文本型 | 逻辑型 |  |
| 高级鼠标_按下 | MouseDown | 横坐标:整数型, 纵坐标:整数型, 按键类型:整数型 | 逻辑型 |  |
| 高级鼠标_单击 | MouseClick | 横坐标:整数型, 纵坐标:整数型, 按键类型:整数型, 单击延时:整数型 | 逻辑型 |  |
| 高级鼠标_放开 | MouseUp | 横坐标:整数型, 纵坐标:整数型, 按键类型:整数型 | 逻辑型 |  |
| 高级鼠标_滚轮滚动 | MouseWheel | 横坐标:整数型, 纵坐标:整数型, 横向滚动:整数型, 纵向滚动:整数型 | 逻辑型 |  |
| 高级鼠标_移动 | MouseMove | 横坐标:整数型, 纵坐标:整数型 | 逻辑型 |  |
| 高级_设置触发鼠标触摸事件 | SetEmitTouchEventsForMouse | 启用:逻辑型, 配置:整数型 | 逻辑型 |  |
| 高级_网页截图 | Screenshot | 格式类型:文本型, 截图质量:整数型, 左:整数型, 上:整数型, 宽:整数型, 高:整数型, 缩放:整数型, 是否表面:逻辑型, 是否包括视窗以外:逻辑型, 文件路径:文本型 | 逻辑型 | 通过 CDP Page.captureScreenshot 截图并保存到文件；缩放为百分比(100=原大小) |
| 开发者消息_执行方法 | DevToolsExecuteMethod | 方法文本:文本型, 参数JSON:文本型 | 整数型 |  |
| 开发者消息_发送消息 | DevToolsSendMessage | 消息文本:文本型 | 逻辑型 |  |
| 开发者消息_启用监管者事件 | DevToolsEnableEvents |  | 逻辑型 |  |
| 开发者消息_关闭监管者事件 | DevToolsDisableEvents |  | 逻辑型 |  |
| 高级_调试启用 | DebugEnable |  | 逻辑型 | 启用 CDP Debugger 域并订阅暂停/恢复事件 |
| 高级_调试禁用 | DebugDisable |  | 逻辑型 | 禁用 CDP Debugger 域 |
| 高级_调试设置断点 | DebugSetBreakpoint | 脚本地址:文本型, 行号:整数型, 列号:整数型? | 文本型 | 按脚本地址与行号设置断点，返回断点ID |
| 高级_调试移除断点 | DebugRemoveBreakpoint | 断点ID:文本型 | 逻辑型 | 按断点ID移除断点 |
| 高级_调试异常暂停 | DebugPauseOnExceptions | 模式:整数型 | 逻辑型 | 异常暂停模式：0 不暂停；1 未捕获异常；2 全部异常 |
| 高级_调试继续 | DebugContinue |  | 逻辑型 | 继续执行被暂停的脚本 |
| 高级_调试暂停 | DebugPause |  | 逻辑型 | 请求暂停脚本执行 |
| 高级_调试单步跳过 | DebugStepOver |  | 逻辑型 | 单步跳过 |
| 高级_调试单步进入 | DebugStepInto |  | 逻辑型 | 单步进入 |
| 高级_调试单步跳出 | DebugStepOut |  | 逻辑型 | 单步跳出 |
| 高级_调试求值 | DebugEvaluate | 表达式:文本型, 调用帧索引:整数型? | 文本型 | 在暂停调用帧上求值表达式 |
| 高级_调试取暂停信息 | DebugGetPauseInfo |  | 文本型 |  |
| 高级_网络_模拟条件 | NetworkEmulateConditions | 离线:逻辑型, 延迟毫秒:整数型, 下载KBps:整数型, 上传KBps:整数型 | 逻辑型 | 模拟网络条件：离线、延迟毫秒、下载KBps、上传KBps（0 表示不限制） |
| 高级_网络_阻断地址 | NetworkSetBlockedURLs | 地址列表:文本型 | 逻辑型 | 设置/清空阻断 URL 列表，支持 * 通配符，多个地址用换行或逗号分隔 |
| 高级_网络_设置附加请求头 | NetworkSetExtraHeaders | 请求头JSON:文本型 | 逻辑型 | 设置附加 HTTP 请求头 JSON 对象 |
| 高级_网络_取响应体 | NetworkGetResponseBody | 请求ID:文本型 | 文本型 | 按请求ID读取响应体文本 |
| 高级_日志启用 | DebugLogEnable | 启用:逻辑型 | 逻辑型 | 启用/关闭 CDP 与网络结构化日志捕获（最多 2000 条，单条最多 4096 字节） |
| 高级_日志清空 | DebugLogClear |  | 逻辑型 | 清空结构化日志 |
| 高级_日志取 | DebugLogGet | 最大条数:整数型?, 关键字:文本型? | 文本型 | 取结构化日志 JSON；可按最大条数与关键字过滤 |
| 高级_日志导出 | DebugLogExport | 文件路径:文本型 | 逻辑型 | 导出结构化日志 JSON 文件（最多约 2MB） |
| 高级_日志导出HAR | DebugLogExportHAR | 文件路径:文本型 | 逻辑型 | 导出 HAR 1.2 网络日志文件 |
| 高级_日志置脱敏 | DebugLogSetRedact | 启用:逻辑型? | 逻辑型 | 设置捕获时是否对 Cookie/Authorization 等敏感请求头脱敏（默认启用） |
| 高级_性能启用 | PerformanceEnable | 启用:逻辑型 | 逻辑型 | 启用/关闭 CDP Performance 域 |
| 高级_性能取指标 | PerformanceGetMetrics |  | 文本型 | 取 CDP Performance 指标 JSON |
| 高级_页面性能取指标 | PagePerformanceMetrics |  | 文本型 | 取页面性能指标 JSON（loadMs/domMs/fcpMs/资源数量等） |
| 高级_文件选择启用 | FileChooserEnable | 启用:逻辑型 | 逻辑型 | 启用/关闭 CDP 文件选择对话框拦截（Page.setInterceptFileChooserDialog） |
| 高级_文件选择取状态 | FileChooserGetState |  | 文本型 | 取文件选择拦截状态 JSON：enabled/pending/mode/backendNodeId |
| 高级_文件选择设置文件 | FileChooserSetFiles | 文件列表JSON:文本型 | 逻辑型 | 为当前被拦截的文件选择设置文件列表（JSON 数组或单个/换行分隔路径） |
| 高级_文件选择取消 | FileChooserCancel |  | 逻辑型 | 取消当前被拦截的文件选择 |
| 启用Hook框架 | HookEnable | 目标列表:文本型, 复现模式:逻辑型?, 固定时间毫秒:文本型?, 随机种子:整数型? | 逻辑型 |  |
| 关闭Hook框架 | HookDisable |  | 逻辑型 |  |
| 是否启用Hook | HookIsEnabled |  | 逻辑型 |  |
| 清空Hook记录 | HookClearRecords |  | 逻辑型 |  |
| 取Hook记录JSON | HookGetRecordsJSON |  | 文本型 |  |
| 导出Hook记录文件 | HookExportRecords | 路径:文本型 | 逻辑型 |  |
| 置Hook替换函数 | HookSetReplace | 目标:文本型, 函数体:文本型 | 逻辑型 |  |
| 取Hook配置JSON | HookGetConfigJSON |  | 文本型 |  |
| 启用Worker调试 | WorkerEnable | 自动注入Hook:逻辑型? | 逻辑型 |  |
| 关闭Worker调试 | WorkerDisable |  | 逻辑型 |  |
| 取Worker目标JSON | WorkerListJSON |  | 文本型 |  |
| 附加Worker | WorkerAttach | 目标ID:文本型 | 逻辑型 |  |
| 分离Worker | WorkerDetach | 会话ID:文本型 | 逻辑型 |  |
| Worker执行JS | WorkerExec | 会话ID:文本型, 脚本:文本型 | 文本型 |  |
| 搜索Worker脚本 | WorkerSearchScripts | 会话ID:文本型, 关键字:文本型 | 文本型 |  |
| 取Worker脚本源码 | WorkerGetScriptSource | 会话ID:文本型, 脚本ID:文本型 | 文本型 |  |
| 设置Worker断点 | WorkerSetBreakpoint | 会话ID:文本型, 地址:文本型, 行号:整数型 | 文本型 |  |
| 移除Worker断点 | WorkerRemoveBreakpoint | 会话ID:文本型, 断点ID:文本型 | 逻辑型 |  |
| 取Worker状态JSON | WorkerGetStateJSON |  | 文本型 |  |
| 搜索页面脚本 | DebugSearchScripts | 关键字:文本型 | 文本型 |  |
| 取页面脚本源码 | DebugGetScriptSource | 脚本ID:文本型 | 文本型 |  |
| 设置条件断点 | DebugSetBreakpointEx | 地址:文本型, 行号:整数型, 条件:文本型?, 日志消息:文本型? | 文本型 |  |
| 取暂停调用栈JSON | DebugGetPauseStackJSON |  | 文本型 |  |
| 取暂停帧局部变量JSON | DebugGetLocalsJSON | 帧序号:整数型? | 文本型 |  |
| 设置黑盒脚本 | DebugSetBlackbox | 地址匹配:文本型, 启用:逻辑型? | 逻辑型 |  |
| 回放请求 | ReplayRequest | 请求JSON:文本型 | 文本型 |  |
| 回放对比 | ReplayCompare | 请求A JSON:文本型, 请求B JSON:文本型 | 文本型 |  |
| 计算签名 | SignCalc | 函数源码或路径:文本型, 参数JSON:文本型, 超时毫秒:整数型? | 文本型 |  |
| 导出签名计算器 | SignExport | 名称:文本型, 函数源码或路径:文本型, 参数示例JSON:文本型, 文件路径:文本型 | 逻辑型 |  |
| 运行签名文件 | SignRunFile | 文件路径:文本型, 参数JSON:文本型 | 文本型 |  |

### 填表框架 (FormFill)

填表框架对象（针对指定框架的元素读写、事件触发、滚动、焦点与JS执行）

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _填表框架构造 | FormFillCtor |  | WebView2浏览器 |  |
| _填表框架析构 | FormFillDtor |  | WebView2浏览器 |  |
| _填表框架拷贝 | FormFillCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 是否为空 | IsEmpty |  | 逻辑型 |  |
| 是否有效 | IsValid |  | 逻辑型 |  |
| 是否为主框架 | IsMain |  | 逻辑型 |  |
| 是否为焦点框架 | IsFocused |  | 逻辑型 |  |
| 取地址 | GetUrl |  | 文本型 |  |
| 取框架ID | GetIdentifier |  | 文本型 | 取框架ID：主框架为 main；子框架优先名称，否则 frame_句柄 |
| 取框架名 | GetName |  | 文本型 | 取框架名：主框架返回空文本 |
| 取浏览器 | GetBrowser |  | 浏览器 |  |
| 取框架 | GetFrame |  | 框架 |  |
| 取填表框架 | GetFormFill |  | 填表框架 |  |
| 置空 | Clear |  | 逻辑型 | 置空当前填表框架对象（释放底层框架引用，之后不可用） |
| 执行JS代码 | ExecuteJS | 执行代码:文本型, 脚本地址:文本型?, 开始行:整数型? | 逻辑型 | 在当前填表框架执行JS代码，忽略返回值，返回是否执行成功 |
| 执行JS代码_带返回值 | ExecuteJSWithResult | 执行代码:文本型, 脚本地址:文本型?, 开始行:整数型? | 文本型 | 在当前填表框架执行JS代码并返回结果文本 |
| 触发元素事件 | TriggerElementEvent | 选择器:文本型, 索引:整数型?, 事件名:文本型, 按键代码:整数型? | 逻辑型 | 触发元素事件；事件名可传 onclick/ondblclick/oncontextmenu/onmouseout/onmousedown/onmouseup/onmousemove/keydown/keyup/keypress/focus/blur/change/input 等；按键代码默认 13 回车 |
| 点击元素 | ClickElement | 选择器:文本型, 索引:整数型? | 逻辑型 |  |
| 滚动到元素 | ScrollToElement | 选择器:文本型, 索引:整数型?, 是否顶端对齐:逻辑型 | 逻辑型 | 滚动到元素；是否顶端对齐为真顶部对齐，假底部对齐 |
| 元素是否存在 | ElementExists | 选择器:文本型, 索引:整数型? | 逻辑型 |  |
| 取元素内代码 | GetInnerHTML | 选择器:文本型, 索引:整数型? | 文本型 |  |
| 取元素外代码 | GetOuterHTML | 选择器:文本型, 索引:整数型? | 文本型 |  |
| 取元素内容 | GetValue | 选择器:文本型, 索引:整数型? | 文本型 | 取元素 value（输入框/文本域/下拉框内容） |
| 取元素内文本 | GetInnerText | 选择器:文本型, 索引:整数型? | 文本型 |  |
| 取元素外文本 | GetOuterText | 选择器:文本型, 索引:整数型? | 文本型 |  |
| 取元素属性 | GetAttribute | 选择器:文本型, 索引:整数型?, 元素名:文本型 | 文本型 |  |
| 取元素选择框 | GetChecked | 选择器:文本型, 索引:整数型? | 逻辑型 |  |
| 取元素选择项 | GetSelectedIndex | 选择器:文本型, 索引:整数型? | 整数型 |  |
| 取元素坐标 | GetElementPoint | 选择器:文本型, 索引:整数型? | 文本型 | 取元素坐标，返回 JSON：{"x":中心X,"y":中心Y,"left":..,"top":..,"width":..,"height":..} |
| 置元素焦点 | SetFocus | 选择器:文本型, 索引:整数型?, 是否焦点:逻辑型 | 逻辑型 |  |
| 置元素内代码 | SetInnerHTML | 选择器:文本型, 索引:整数型?, 代码文本:文本型 | 逻辑型 |  |
| 置元素外代码 | SetOuterHTML | 选择器:文本型, 索引:整数型?, 代码文本:文本型 | 逻辑型 |  |
| 置元素内容 | SetValue | 选择器:文本型, 索引:整数型?, 内容:文本型 | 逻辑型 | 设置元素 value 并派发 input/change 事件（兼容常见前端框架） |
| 置元素内文本 | SetInnerText | 选择器:文本型, 索引:整数型?, 文本:文本型 | 逻辑型 |  |
| 置元素外文本 | SetOuterText | 选择器:文本型, 索引:整数型?, 文本:文本型 | 逻辑型 |  |
| 置元素属性 | SetAttribute | 选择器:文本型, 索引:整数型?, 元素名:文本型, 值:文本型 | 逻辑型 |  |
| 置元素选择框 | SetChecked | 选择器:文本型, 索引:整数型?, 选择:逻辑型 | 逻辑型 |  |
| 置元素选择项 | SetSelectedIndex | 选择器:文本型, 索引:整数型?, 选择项:整数型 | 逻辑型 |  |
| 创建定位器 | Locate | 定位描述JSON或选择器:文本型 | 定位器 |  |
| 批量填表 | FillJSON | 字段JSON:文本型, 超时毫秒:整数型? | 文本型 |  |

### 开发者DOM (DeveloperDOM)

开发者DOM对象（基于 CDP DOM 域的节点枚举、查询、属性/源码/节点增删改，支持穿透）

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _开发者DOM构造 | DeveloperDOMCtor |  | WebView2浏览器 |  |
| _开发者DOM析构 | DeveloperDOMDtor |  | WebView2浏览器 |  |
| _开发者DOM拷贝 | DeveloperDOMCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 是否为空 | IsEmpty |  | 逻辑型 |  |
| 置空 | Clear |  | 逻辑型 | 置空当前开发者DOM对象，之后不可使用 |
| 启用 | Enable | 包括空格:文本型? | 逻辑型 | 启用 CDP DOM 域；包括空格：none（默认）/ all（对应 includeWhitespace） |
| 禁用 | Disable |  | 逻辑型 |  |
| 枚举DOM | GetDocument | 深度:整数型, 穿透:逻辑型? | 文本型 | 枚举DOM（DOM.getDocument），返回包含 root 的 JSON；深度 -1 表示整棵子树，穿透=真时包含 shadow DOM/iframe |
| 取根节点ID | GetRootNodeId |  | 整数型 | 取最近一次 枚举DOM 得到的根节点 nodeId（后续节点ID传0时也会自动使用该根节点） |
| 取节点_查询选择器 | QuerySelector | 节点ID:整数型, 选择器:文本型 | 整数型 | DOM.querySelector，返回元素 nodeId，失败返回 0；节点ID传 0 使用根节点 |
| 取全部节点_查询选择器 | QuerySelectorAll | 节点ID:整数型, 选择器:文本型 | 文本型 | DOM.querySelectorAll，返回 JSON {"nodeIds":[...]}；节点ID传 0 使用根节点 |
| 取节点属性 | GetAttributes | 节点ID:整数型 | 文本型 | DOM.getAttributes，返回 JSON {"attributes":["name","value",...]} |
| 取节点源码 | GetOuterHTML | 节点ID:整数型 | 文本型 | DOM.getOuterHTML，返回 JSON {"outerHTML":"..."} |
| 取节点容器 | GetContainerForNode | 节点ID:整数型, 容器名:文本型? | 整数型 | DOM.getContainerForNode，返回容器 nodeId，失败返回 0（实验接口，取决于内核支持） |
| 移除节点 | RemoveNode | 节点ID:整数型 | 逻辑型 | DOM.removeNode 移除节点及子节点（不能移除根节点） |
| 移除节点属性 | RemoveAttribute | 节点ID:整数型, 属性名:文本型 | 逻辑型 | DOM.removeAttribute 移除节点属性 |
| 预查找文本 | PerformSearch | 查询文本:文本型, includeUserAgentShadowDOM:逻辑型? | 文本型 | DOM.performSearch，返回 JSON {"searchId":"...","resultCount":N}；返回的 searchId 会作为最近一次查找ID保存 |
| 取查找文本 | GetSearchResults | 查找ID:文本型, 开始索引:整数型, 结束索引:整数型 | 文本型 | DOM.getSearchResults，返回 JSON {"nodeIds":[...]}；查找ID为空时使用最近一次预查找的ID |
| 清除查找 | DiscardSearchResults | 查找ID:文本型 | 逻辑型 | DOM.discardSearchResults 释放查找结果；查找ID为空时使用最近一次查找ID |
| 置焦点元素 | Focus | 节点ID:整数型 | 逻辑型 | DOM.focus 置焦点元素（节点需为 Element） |
| 置节点名 | SetNodeName | 节点ID:整数型, 名:文本型 | 整数型 | DOM.setNodeName，返回修改后的新节点 nodeId，失败返回 0 |
| 置节点属性值 | SetAttributeValue | 节点ID:整数型, 属性名:文本型, 值:文本型 | 逻辑型 | DOM.setAttributeValue 设置节点属性值 |
| 置节点属性文本 | SetAttributesAsText | 节点ID:整数型, 属性名:文本型, 文本:文本型 | 逻辑型 | DOM.setAttributesAsText 按属性文本设置节点属性 |
| 置节点源码 | SetOuterHTML | 节点ID:整数型, 源码文本:文本型 | 逻辑型 | DOM.setOuterHTML 设置节点外代码 |
| 置节点值 | SetNodeValue | 节点ID:整数型, 值:文本型 | 逻辑型 | DOM.setNodeValue 设置节点值（主要用于文本节点） |
| 取计算样式 | GetComputedStyle | 节点ID:整数型 | 文本型 |  |
| 取匹配样式 | GetMatchedStyles | 节点ID:整数型 | 文本型 |  |
| 取盒模型 | GetBoxModel | 节点ID:整数型 | 文本型 |  |
| 取页面布局指标 | GetLayoutMetrics |  | 文本型 |  |
| 高亮节点 | HighlightNode | 节点ID:整数型, 持续时间毫秒:整数型? | 逻辑型 |  |
| 取消高亮 | HideHighlight |  | 逻辑型 |  |

### 键值表 (WebMap)

精简键值表对象（JSON对象的对象化容器，支持文本/整数/小数/逻辑/空值/嵌套键值表/列表）

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _键值表构造 | WebMapCtor |  | WebView2浏览器 |  |
| _键值表析构 | WebMapDtor |  | WebView2浏览器 |  |
| _键值表拷贝 | WebMapCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 是否为空 | IsEmpty |  | 逻辑型 |  |
| 清空 | Clear |  | 逻辑型 |  |
| 取数量 | Count |  | 整数型 |  |
| 是否存在 | Exists | 键:文本型 | 逻辑型 |  |
| 删除 | Delete | 键:文本型 | 逻辑型 |  |
| 取文本 | GetText | 键:文本型 | 文本型 |  |
| 取整数 | GetInt | 键:文本型 | 整数型 |  |
| 取小数 | GetDouble | 键:文本型 | 双精度小数型 |  |
| 取逻辑值 | GetBool | 键:文本型 | 逻辑型 |  |
| 取键列表 | GetKeys |  | 列表 |  |
| 取键值表 | GetMap | 键:文本型 | 键值表 |  |
| 取列表 | GetList | 键:文本型 | 列表 |  |
| 取JSON | GetJSON | 键:文本型 | 文本型 |  |
| 置文本 | SetText | 键:文本型, 值:文本型 | 逻辑型 |  |
| 置整数 | SetInt | 键:文本型, 值:整数型 | 逻辑型 |  |
| 置小数 | SetDouble | 键:文本型, 值:双精度小数型 | 逻辑型 |  |
| 置逻辑值 | SetBool | 键:文本型, 值:逻辑型 | 逻辑型 |  |
| 置空值 | SetNull | 键:文本型 | 逻辑型 |  |
| 置JSON | SetJSON | 键:文本型, JSON文本:文本型 | 逻辑型 |  |
| 从JSON载入 | FromJSON | JSON文本:文本型 | 逻辑型 |  |
| 到JSON | ToJSON |  | 文本型 |  |
| 到文本 | ToText |  | 文本型 |  |
| 合并 | Merge | 其他键值表:键值表 | 逻辑型 |  |

### 列表 (WebList)

精简列表对象（JSON数组的对象化容器，支持文本/整数/小数/逻辑/空值/嵌套键值表/列表）

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _列表构造 | WebListCtor |  | WebView2浏览器 |  |
| _列表析构 | WebListDtor |  | WebView2浏览器 |  |
| _列表拷贝 | WebListCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 是否为空 | IsEmpty |  | 逻辑型 |  |
| 清空 | Clear |  | 逻辑型 |  |
| 取数量 | Count |  | 整数型 |  |
| 添加文本 | AddText | 值:文本型 | 逻辑型 |  |
| 添加整数 | AddInt | 值:整数型 | 逻辑型 |  |
| 添加小数 | AddDouble | 值:双精度小数型 | 逻辑型 |  |
| 添加逻辑值 | AddBool | 值:逻辑型 | 逻辑型 |  |
| 添加空值 | AddNull |  | 逻辑型 |  |
| 添加JSON | AddJSON | JSON文本:文本型 | 逻辑型 |  |
| 插入文本 | InsertText | 索引:整数型, 值:文本型 | 逻辑型 |  |
| 插入整数 | InsertInt | 索引:整数型, 值:整数型 | 逻辑型 |  |
| 插入小数 | InsertDouble | 索引:整数型, 值:双精度小数型 | 逻辑型 |  |
| 插入逻辑值 | InsertBool | 索引:整数型, 值:逻辑型 | 逻辑型 |  |
| 取文本 | GetText | 索引:整数型 | 文本型 |  |
| 取整数 | GetInt | 索引:整数型 | 整数型 |  |
| 取小数 | GetDouble | 索引:整数型 | 双精度小数型 |  |
| 取逻辑值 | GetBool | 索引:整数型 | 逻辑型 |  |
| 取键值表 | GetMap | 索引:整数型 | 键值表 |  |
| 取列表 | GetList | 索引:整数型 | 列表 |  |
| 取JSON | GetJSON | 索引:整数型 | 文本型 |  |
| 置文本 | SetText | 索引:整数型, 值:文本型 | 逻辑型 |  |
| 置整数 | SetInt | 索引:整数型, 值:整数型 | 逻辑型 |  |
| 置小数 | SetDouble | 索引:整数型, 值:双精度小数型 | 逻辑型 |  |
| 置逻辑值 | SetBool | 索引:整数型, 值:逻辑型 | 逻辑型 |  |
| 置空值 | SetNull | 索引:整数型 | 逻辑型 |  |
| 置JSON | SetJSON | 索引:整数型, JSON文本:文本型 | 逻辑型 |  |
| 删除 | Delete | 索引:整数型 | 逻辑型 |  |
| 从JSON载入 | FromJSON | JSON文本:文本型 | 逻辑型 |  |
| 到JSON | ToJSON |  | 文本型 |  |
| 到文本 | ToText |  | 文本型 |  |
| 查找文本 | FindText | 值:文本型, 起始索引:整数型? | 整数型 |  |
| 连接文本 | JoinText | 分隔符:文本型 | 文本型 |  |

### 用户数据 (UserProfile)

浏览器用户数据/Profile 对象（名称、无痕、主题色、下载目录、跟踪防护、自动填充/密码、清理浏览数据、权限设置）

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _用户数据构造 | UserProfileCtor |  | WebView2浏览器 |  |
| _用户数据析构 | UserProfileDtor |  | WebView2浏览器 |  |
| _用户数据拷贝 | UserProfileCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 是否为空 | IsEmpty |  | 逻辑型 |  |
| 置空 | Clear |  | 逻辑型 |  |
| 取名称 | GetProfileName |  | 文本型 |  |
| 是否无痕 | IsInPrivateModeEnabled |  | 逻辑型 |  |
| 取路径 | GetProfilePath |  | 文本型 |  |
| 取默认下载目录 | GetDefaultDownloadFolderPath |  | 文本型 |  |
| 置默认下载目录 | SetDefaultDownloadFolderPath | 目录:文本型 | 逻辑型 |  |
| 取主题色 | GetPreferredColorScheme |  | 整数型 |  |
| 置主题色 | SetPreferredColorScheme | 主题色:整数型 | 逻辑型 |  |
| 取跟踪防护级别 | GetPreferredTrackingPreventionLevel |  | 整数型 |  |
| 置跟踪防护级别 | SetPreferredTrackingPreventionLevel | 级别:整数型 | 逻辑型 |  |
| 取密码保存 | GetPasswordAutosave |  | 逻辑型 |  |
| 置密码保存 | SetPasswordAutosave | 逻辑:逻辑型 | 逻辑型 |  |
| 取自动填充 | GetGeneralAutofill |  | 逻辑型 |  |
| 置自动填充 | SetGeneralAutofill | 逻辑:逻辑型 | 逻辑型 |  |
| 清理浏览数据 | ClearBrowsingData | 类型掩码:整数型 | 逻辑型 |  |
| 置权限状态 | SetPermissionState | 权限类型:整数型, 来源:文本型, 状态:整数型 | 逻辑型 |  |
| 取权限设置JSON | GetPermissionSettingsJSON |  | 文本型 |  |
| 添加扩展 | AddBrowserExtension | 目录:文本型 | 文本型 |  |
| 取扩展列表JSON | GetBrowserExtensionsJSON |  | 文本型 |  |
| 移除扩展 | RemoveBrowserExtension | 扩展ID:文本型 | 逻辑型 |  |
| 启用扩展 | EnableBrowserExtension | 扩展ID:文本型, 启用:逻辑型 | 逻辑型 |  |

### 打印设置 (PrintSettings)

WebView2 打印设置对象（方向、缩放、纸张、页边距、背景/页眉页脚、页码范围/份数/颜色/双面等）

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _打印设置构造 | PrintSettingsCtor |  | WebView2浏览器 |  |
| _打印设置析构 | PrintSettingsDtor |  | WebView2浏览器 |  |
| _打印设置拷贝 | PrintSettingsCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 是否为空 | IsEmpty |  | 逻辑型 |  |
| 置空 | Clear |  | 逻辑型 |  |
| 取方向 | GetOrientation |  | 整数型 |  |
| 置方向 | SetOrientation | 方向:整数型 | 逻辑型 |  |
| 取缩放比例 | GetScaleFactor |  | 双精度小数型 |  |
| 置缩放比例 | SetScaleFactor | 比例:双精度小数型 | 逻辑型 |  |
| 取页面宽度 | GetPageWidth |  | 双精度小数型 |  |
| 置页面宽度 | SetPageWidth | 宽度:双精度小数型 | 逻辑型 |  |
| 取页面高度 | GetPageHeight |  | 双精度小数型 |  |
| 置页面高度 | SetPageHeight | 高度:双精度小数型 | 逻辑型 |  |
| 取上边距 | GetMarginTop |  | 双精度小数型 |  |
| 置上边距 | SetMarginTop | 边距:双精度小数型 | 逻辑型 |  |
| 取下边距 | GetMarginBottom |  | 双精度小数型 |  |
| 置下边距 | SetMarginBottom | 边距:双精度小数型 | 逻辑型 |  |
| 取左边距 | GetMarginLeft |  | 双精度小数型 |  |
| 置左边距 | SetMarginLeft | 边距:双精度小数型 | 逻辑型 |  |
| 取右边距 | GetMarginRight |  | 双精度小数型 |  |
| 置右边距 | SetMarginRight | 边距:双精度小数型 | 逻辑型 |  |
| 取打印背景 | GetShouldPrintBackgrounds |  | 逻辑型 |  |
| 置打印背景 | SetShouldPrintBackgrounds | 逻辑:逻辑型 | 逻辑型 |  |
| 取仅打印选中 | GetShouldPrintSelectionOnly |  | 逻辑型 |  |
| 置仅打印选中 | SetShouldPrintSelectionOnly | 逻辑:逻辑型 | 逻辑型 |  |
| 取打印页眉页脚 | GetShouldPrintHeaderAndFooter |  | 逻辑型 |  |
| 置打印页眉页脚 | SetShouldPrintHeaderAndFooter | 逻辑:逻辑型 | 逻辑型 |  |
| 取页眉标题 | GetHeaderTitle |  | 文本型 |  |
| 置页眉标题 | SetHeaderTitle | 标题:文本型 | 逻辑型 |  |
| 取页脚地址 | GetFooterUri |  | 文本型 |  |
| 置页脚地址 | SetFooterUri | 地址:文本型 | 逻辑型 |  |
| 取页码范围 | GetPageRanges |  | 文本型 |  |
| 置页码范围 | SetPageRanges | 范围:文本型 | 逻辑型 |  |
| 取每面页数 | GetPagesPerSide |  | 整数型 |  |
| 置每面页数 | SetPagesPerSide | 数量:整数型 | 逻辑型 |  |
| 取份数 | GetCopies |  | 整数型 |  |
| 置份数 | SetCopies | 份数:整数型 | 逻辑型 |  |
| 取逐份 | GetCollation |  | 整数型 |  |
| 置逐份 | SetCollation | 模式:整数型 | 逻辑型 |  |
| 取颜色模式 | GetColorMode |  | 整数型 |  |
| 置颜色模式 | SetColorMode | 模式:整数型 | 逻辑型 |  |
| 取双面 | GetDuplex |  | 整数型 |  |
| 置双面 | SetDuplex | 模式:整数型 | 逻辑型 |  |
| 取介质大小 | GetMediaSize |  | 整数型 |  |
| 置介质大小 | SetMediaSize | 类型:整数型 | 逻辑型 |  |
| 取打印机名 | GetPrinterName |  | 文本型 |  |
| 置打印机名 | SetPrinterName | 名称:文本型 | 逻辑型 |  |

### 另存为请求 (SaveAsRequest)

WebView2 另存为界面请求对象（内容类型、类型、路径、取消、抑制默认对话框、允许覆盖）

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _另存为请求构造 | SaveAsRequestCtor |  | WebView2浏览器 |  |
| _另存为请求析构 | SaveAsRequestDtor |  | WebView2浏览器 |  |
| _另存为请求拷贝 | SaveAsRequestCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 取内容类型 | GetContentMimeType |  | 文本型 |  |
| 取类型 | GetKind |  | 整数型 |  |
| 取保存路径 | GetSaveAsFilePath |  | 文本型 |  |
| 置保存路径 | SetSaveAsFilePath | 路径:文本型 | 逻辑型 |  |
| 取是否取消 | GetCancel |  | 逻辑型 |  |
| 置取消 | SetCancel | 逻辑:逻辑型 | 逻辑型 |  |
| 取是否抑制默认对话框 | GetSuppressDefaultDialog |  | 逻辑型 |  |
| 抑制默认对话框 | SetSuppressDefaultDialog | 逻辑:逻辑型 | 逻辑型 |  |
| 取是否允许覆盖 | GetAllowReplace |  | 逻辑型 |  |
| 置允许覆盖 | SetAllowReplace | 逻辑:逻辑型 | 逻辑型 |  |

### 应用界面 (AppUI)

Vue/Web 应用界面外壳对象（窗口控制、JS RPC 桥、应用加载、主题与导航策略），不绑定具体前端 UI 库

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _应用界面构造 | AppUICtor |  | WebView2浏览器 |  |
| _应用界面析构 | AppUIDtor |  | WebView2浏览器 |  |
| _应用界面拷贝 | AppUICopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 加载应用 | LoadApp | 目录:文本型, 域名:文本型?, 入口:文本型? | 逻辑型 | 将本地前端构建目录映射到虚拟域名并导航入口；默认域名 app.local，默认入口 index.html；自动安装 JS 桥 |
| 打开开发地址 | OpenDevServerUrl | 地址:文本型 | 逻辑型 | 导航到开发服务器地址（如 Vite http://localhost:5173）；自动安装 JS 桥 |
| 安装JS桥 | InstallJSBridge |  | 逻辑型 | 注入 window.epl 的 JS 桥脚本（invoke/on/off/send），支持 Promise RPC 与事件推送 |
| 注册JS方法 | RegisterJSMethod | 方法名:文本型 | 逻辑型 | 注册允许 JS 调用的方法名；方法名 * 表示允许全部 |
| 取消JS方法 | UnregisterJSMethod | 方法名:文本型 | 逻辑型 | 取消已注册的 JS 方法名 |
| 取JS方法列表JSON | GetJSMethodsJSON |  | 文本型 | 取已注册 JS 方法列表 JSON |
| 回复JS | ReplyJS | 请求ID:文本型, 成功:逻辑型, 结果JSON:文本型?, 错误文本:文本型? | 逻辑型 | 回复 JS 调用：按请求ID返回结果JSON或错误文本 |
| 推送JS事件 | PushJSEvent | 事件名:文本型, 参数JSON:文本型? | 逻辑型 | 向页面推送事件，参数为事件名与参数JSON |
| 开始拖动 | WindowBeginDrag |  | 逻辑型 | 开始拖动宿主顶层窗口（用于 Vue 自定义标题栏） |
| 最小化 | WindowMinimize |  | 逻辑型 | 最小化宿主顶层窗口 |
| 最大化 | WindowMaximize |  | 逻辑型 | 最大化宿主顶层窗口 |
| 还原 | WindowRestore |  | 逻辑型 | 还原宿主顶层窗口 |
| 关闭 | WindowClose |  | 逻辑型 | 向宿主顶层窗口发送关闭消息 |
| 置置顶 | WindowSetTopmost | 置顶:逻辑型 | 逻辑型 | 设置/取消宿主窗口置顶 |
| 取是否置顶 | WindowIsTopmost |  | 逻辑型 | 取宿主窗口是否置顶 |
| 取窗口状态 | WindowGetState |  | 文本型 | 取宿主窗口状态：normal / maximized / minimized |
| 取窗口矩形JSON | WindowGetRectJSON |  | 文本型 | 取宿主窗口矩形与状态 JSON：x/y/width/height/state |
| 置窗口位置尺寸 | WindowSetRect | 左:整数型, 顶:整数型, 宽:整数型, 高:整数型 | 逻辑型 | 设置宿主窗口位置与尺寸 |
| 居中 | WindowCenter |  | 逻辑型 | 将宿主窗口居中到当前显示器工作区 |
| 置无边框 | WindowSetBorderless | 无边框:逻辑型 | 逻辑型 | 切换宿主窗口无边框模式（适合 Vue 自定义标题栏）；启用后浏览器铺满客户区，最大化按工作区适配 |
| 置暗色标题栏 | WindowSetDarkTitlebar | 暗色:逻辑型 | 逻辑型 | 设置/取消 Windows 暗色标题栏 |
| 置背景色 | WindowSetBackgroundColor | 颜色文本:文本型 | 逻辑型 | 设置 WebView2 默认背景色（#RRGGBB 或 #AARRGGBB），避免页面加载前白屏 |
| 置主题 | WindowSetTheme | 模式:整数型 | 逻辑型 | 设置界面主题：0 跟随系统，1 浅色，2 深色；同步页面 prefers-color-scheme 与暗色标题栏 |
| 置允许域名 | SetAllowedDomains | 域名列表:文本型 | 逻辑型 | 设置允许在主框架导航的域名白名单（逗号或换行分隔；空表示不限制） |
| 取允许域名 | GetAllowedDomains |  | 文本型 | 取允许导航域名白名单 |
| 置外部打开 | SetExternalOpen | 启用:逻辑型 | 逻辑型 | 主框架导航到白名单外地址时是否用系统浏览器打开 |
| 开启开发模式 | SetDevMode | 开启:逻辑型, 轮询毫秒:整数型? | 逻辑型 |  |
| 重新加载应用 | ReloadApp |  | 逻辑型 |  |
| 生成JSSDK | GenerateJSSDK |  | 文本型 |  |
| 生成TS声明 | GenerateTSDK |  | 文本型 |  |
| 置RPC默认超时 | SetInvokeTimeout | 毫秒:整数型 | 逻辑型 |  |
| 推送RPC进度 | PushProgress | 请求ID:文本型, 已加载:整数型, 总数:整数型?, 消息:文本型? | 逻辑型 |  |
| 分段回复JS | ReplyJSChunk | 请求ID:文本型, 文本:文本型, 结束:逻辑型 | 逻辑型 |  |
| 添加托盘图标 | TrayAdd | 提示:文本型?, 图标路径:文本型? | 逻辑型 |  |
| 置托盘提示 | TraySetTooltip | 提示:文本型 | 逻辑型 |  |
| 置托盘菜单 | TraySetMenu | 菜单JSON:文本型 | 逻辑型 |  |
| 移除托盘图标 | TrayRemove |  | 逻辑型 |  |
| 注册全局热键 | RegisterHotkey | 热键ID:整数型, 修饰键:整数型, 虚拟键:整数型 | 逻辑型 |  |
| 注销全局热键 | UnregisterHotkey | 热键ID:整数型 | 逻辑型 |  |
| 选择文件对话框 | OpenFileDialog | 标题:文本型?, 过滤器:文本型?, 多选:逻辑型? | 文本型 |  |
| 保存文件对话框 | SaveFileDialog | 标题:文本型?, 过滤器:文本型?, 默认名:文本型? | 文本型 |  |
| 选择目录对话框 | SelectFolderDialog | 标题:文本型? | 文本型 |  |
| 系统通知 | Notify | 标题:文本型, 内容:文本型 | 逻辑型 |  |
| 置剪贴板文本 | ClipboardSetText | 文本:文本型 | 逻辑型 |  |
| 取剪贴板文本 | ClipboardGetText |  | 文本型 |  |
| 单实例检测 | SingleInstance | 标识:文本型 | 逻辑型 |  |
| 发送单实例命令 | SendInstanceCommand | 标识:文本型, 参数文本:文本型 | 逻辑型 |  |
| 取命令行 | GetCommandLine |  | 文本型 |  |
| 取命令行JSON | GetCommandLineJSON |  | 文本型 |  |
| 置边缘缩放 | SetEdgeResize | 启用:逻辑型 | 逻辑型 |  |
| 开始缩放 | BeginResize | 边:文本型 | 逻辑型 |  |
| 置最大化按钮区域 | SetMaxButtonRect | 左:整数型, 顶:整数型, 宽:整数型, 高:整数型 | 逻辑型 |  |
| 取DPI | GetDPI |  | 整数型 |  |
| 保存窗口状态 | SaveWindowState | 路径:文本型 | 逻辑型 |  |
| 载入窗口状态 | LoadWindowState | 路径:文本型 | 逻辑型 |  |
| 置窗口状态文件 | SetWindowStateFile | 路径:文本型 | 逻辑型 |  |
| 置窗口标识 | SetWindowId | 标识:文本型 | 逻辑型 |  |
| 取窗口标识 | GetWindowId |  | 文本型 |  |
| 取应用窗口列表JSON | ListAppWindowsJSON |  | 文本型 |  |
| 附加属主窗口 | AttachOwner | 父窗口标识:文本型 | 逻辑型 |  |
| 置窗口模态 | SetModal | 模态:逻辑型 | 逻辑型 |  |
| 发送窗口消息 | SendWindowMessage | 目标标识:文本型, 事件名:文本型, 参数JSON:文本型? | 逻辑型 |  |
| 广播窗口消息 | BroadcastWindowMessage | 事件名:文本型, 参数JSON:文本型? | 逻辑型 |  |

### 环境模板 (EnvTemplate)

浏览器环境模板对象（Profile/代理/UA/语言/时区/视口/地理位置/扩展/权限/附加头），支持 JSON/文件导入导出并应用到浏览器

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _环境模板构造 | EnvTemplateCtor |  | WebView2浏览器 |  |
| _环境模板析构 | EnvTemplateDtor |  | WebView2浏览器 |  |
| _环境模板拷贝 | EnvTemplateCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 重置 | Reset |  | 逻辑型 |  |
| 置配置名称 | SetProfileName | 名称:文本型 | 逻辑型 |  |
| 取配置名称 | GetProfileName |  | 文本型 |  |
| 置缓存目录 | SetCacheDir | 路径:文本型 | 逻辑型 |  |
| 取缓存目录 | GetCacheDir |  | 文本型 |  |
| 置启动参数 | SetArgs | 参数:文本型 | 逻辑型 |  |
| 取启动参数 | GetArgs |  | 文本型 |  |
| 置代理 | SetProxy | 代理地址:文本型 | 逻辑型 |  |
| 取代理 | GetProxy |  | 文本型 |  |
| 置UserAgent | SetUserAgent | UserAgent:文本型 | 逻辑型 |  |
| 取UserAgent | GetUserAgent |  | 文本型 |  |
| 置语言 | SetLocale | 语言:文本型 | 逻辑型 |  |
| 取语言 | GetLocale |  | 文本型 |  |
| 置时区 | SetTimezone | 时区:文本型 | 逻辑型 |  |
| 取时区 | GetTimezone |  | 文本型 |  |
| 置视口 | SetViewport | 宽:整数型, 高:整数型, 缩放:双精度小数型?, 移动模式:逻辑型? | 逻辑型 |  |
| 取视口JSON | GetViewportJSON |  | 文本型 |  |
| 置地理位置 | SetGeolocation | 纬度:双精度小数型, 经度:双精度小数型, 精度:双精度小数型? | 逻辑型 |  |
| 取地理位置JSON | GetGeolocationJSON |  | 文本型 |  |
| 置下载目录 | SetDownloadDir | 目录:文本型 | 逻辑型 |  |
| 取下载目录 | GetDownloadDir |  | 文本型 |  |
| 置附加请求头JSON | SetExtraHeadersJSON | JSON对象:文本型 | 逻辑型 |  |
| 取附加请求头JSON | GetExtraHeadersJSON |  | 文本型 |  |
| 置权限列表JSON | SetPermissionsJSON | JSON数组:文本型 | 逻辑型 |  |
| 取权限列表JSON | GetPermissionsJSON |  | 文本型 |  |
| 置扩展列表JSON | SetExtensionsJSON | JSON数组:文本型 | 逻辑型 |  |
| 取扩展列表JSON | GetExtensionsJSON |  | 文本型 |  |
| 置用户标识 | SetUserTag | 标识:文本型 | 逻辑型 |  |
| 取用户标识 | GetUserTag |  | 文本型 |  |
| 置额外数据 | SetExtraData | JSON文本:文本型 | 逻辑型 |  |
| 取额外数据 | GetExtraData |  | 文本型 |  |
| 从JSON载入 | LoadJSON | JSON文本:文本型 | 逻辑型 |  |
| 导出JSON | ToJSON |  | 文本型 |  |
| 从文件载入 | LoadFile | 路径:文本型 | 逻辑型 |  |
| 保存到文件 | SaveFile | 路径:文本型 | 逻辑型 |  |
| 应用到浏览器 | Apply | 浏览器:浏览器 | 逻辑型 |  |

### 定位器 (Locator)

智能元素定位器（CSS/XPath/文本/角色/占位符/Label/testid、同源 iframe 链、Shadow DOM、自动等待可见/可编辑/稳定与重试）

| 名称 | 英文 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| _定位器构造 | LocatorCtor |  | WebView2浏览器 |  |
| _定位器析构 | LocatorDtor |  | WebView2浏览器 |  |
| _定位器拷贝 | LocatorCopy | 源对象:类型#2147483648 | WebView2浏览器 |  |
| 等待元素 | Wait | 超时毫秒:整数型? | 逻辑型 |  |
| 是否存在 | Exists |  | 逻辑型 |  |
| 是否可见 | IsVisible |  | 逻辑型 |  |
| 是否可操作 | IsEnabled |  | 逻辑型 |  |
| 匹配数量 | Count |  | 整数型 |  |
| 点击 | Click |  | 逻辑型 |  |
| 填充 | Fill | 值:文本型 | 逻辑型 |  |
| 选择 | Select | 值或文本:文本型 | 逻辑型 |  |
| 勾选 | Check | 勾选:逻辑型? | 逻辑型 |  |
| 上传文件 | UploadFile | 路径:文本型 | 逻辑型 |  |
| 触发事件 | Trigger | 事件名:文本型 | 逻辑型 |  |
| 取文本 | GetText |  | 文本型 |  |
| 取值 | GetValue |  | 文本型 |  |
| 取属性 | GetAttr | 属性名:文本型 | 文本型 |  |
| 置属性 | SetAttr | 属性名:文本型, 值:文本型 | 逻辑型 |  |
| 滚动到 | ScrollIntoView | 顶部对齐:逻辑型? | 逻辑型 |  |
| 取位置JSON | GetRectJSON |  | 文本型 |  |
| 置超时 | SetTimeout | 毫秒:整数型 | 逻辑型 |  |
| 取定位描述 | GetSpec |  | 文本型 |  |

## 事件

| 索引 | 名称 | 分组 | 参数 | 说明 |
|---|---|---|---|---|
| 0 | 浏览器创建完毕 | 生命周期 | 浏览器:浏览器 | 浏览器控制器创建完成 |
| 1 | 浏览器即将导航 | 导航 | 浏览器:浏览器, 框架:框架, 请求:请求 | 即将导航，可调用 请求.取消 / 请求.重定向 |
| 2 | 浏览器导航完成 | 导航 | 浏览器:浏览器, 框架:框架, 请求:请求, 是否成功:逻辑型, 错误码:整数型, HTTP状态码:整数型 | 导航完成 |
| 3 | 浏览器内容加载完成 | 导航 | 浏览器:浏览器, 框架:框架 | DOMContentLoaded 触发 |
| 4 | 浏览器地址改变 | 导航 | 浏览器:浏览器, 框架:框架, 地址:文本型 | 页面地址改变 |
| 5 | 浏览器标题改变 | 显示状态 | 浏览器:浏览器, 标题:文本型 | 页面标题改变 |
| 6 | 浏览器新窗口请求 | 窗口 | 浏览器:浏览器, 新窗口请求:新窗口请求 | 网页请求打开新窗口，可操作 新窗口请求 对象决定处理方式 |
| 7 | 消息接收 | 消息 | 浏览器:浏览器, 消息:文本型 | 网页通过 chrome.webview.postMessage 发送消息 |
| 8 | 脚本执行完成 | 脚本 | 浏览器:浏览器, 任务ID:整数型, 结果:文本型, 是否成功:逻辑型 | 执行脚本任务完成 |
| 9 | 浏览器进程异常 | 生命周期 | 浏览器:浏览器, 失败类型:整数型, 原因:整数型, 退出码:整数型, 描述:文本型 | 渲染进程异常退出 |
| 10 | 浏览器全屏改变 | 显示状态 | 浏览器:浏览器, 是否全屏:逻辑型 | 页面全屏状态改变 |
| 11 | 下载开始 | 下载 | 浏览器:浏览器, 文件路径:文本型, 地址:文本型 | 下载开始（兼容事件，路径和地址） |
| 12 | 下载完成 | 下载 | 浏览器:浏览器, 下载:下载, 成功:逻辑型 | 下载完成或中断，可通过 下载 对象读取完整信息 |
| 13 | 浏览器截图完成 | 任务 | 浏览器:浏览器, 文件路径:文本型, 是否成功:逻辑型 | 截图完成 |
| 14 | 浏览器PDF完成 | 任务 | 浏览器:浏览器, 文件路径:文本型, 是否成功:逻辑型 | 打印为 PDF 完成 |
| 15 | CDP结果 | 调试 | 浏览器:浏览器, 任务ID:整数型, 结果:文本型, 是否成功:逻辑型 | CDP 执行结果 |
| 16 | 浏览器窗口关闭请求 | 窗口 | 浏览器:浏览器 | 页面请求关闭窗口 |
| 17 | 浏览器权限请求 | 权限 | 浏览器:浏览器, 权限类型:文本型, 地址:文本型 | 页面请求权限（兼容事件，使用 权限请求 事件对象化处理） |
| 18 | 浏览器即将加载资源 | 资源 | 浏览器:浏览器, 框架:框架, 请求:请求 | 匹配拦截规则的资源请求发出前触发，可修改请求、取消或设置自定义响应 |
| 19 | 浏览器响应资源 | 资源 | 浏览器:浏览器, 框架:框架, 请求:请求, 响应:响应 | 匹配拦截规则的资源收到响应时触发，可读取响应体 |
| 20 | 浏览器获取资源过滤器 | 资源 | 浏览器:浏览器, 框架:框架, 请求:请求, 响应:响应, 过滤器:过滤器 | 匹配拦截规则的资源可在此设置自定义响应 |
| 21 | 浏览器即将关闭 | 生命周期 | 浏览器:浏览器 | 浏览器即将销毁关闭 |
| 22 | 浏览器进程退出 | 生命周期 | 浏览器:浏览器, 退出类型:整数型, 进程ID:整数型 | 浏览器进程退出 |
| 23 | 浏览器版本更新 | 生命周期 | 浏览器:浏览器, 版本:文本型 | 检测到新的 WebView2 运行时版本 |
| 24 | 浏览器内容开始加载 | 导航 | 浏览器:浏览器, 框架:框架 | 页面内容开始加载（ContentLoading） |
| 25 | 浏览器历史改变 | 导航 | 浏览器:浏览器 | 浏览器历史状态改变 |
| 26 | 浏览器载入状态改变 | 导航 | 浏览器:浏览器, 是否加载中:逻辑型, 能否后退:逻辑型, 能否前进:逻辑型 | 载入状态、能否后退/前进改变 |
| 27 | 浏览器载入错误 | 导航 | 浏览器:浏览器, 框架:框架, 错误码:整数型, 失败地址:文本型, 错误文本:文本型 | 导航失败 |
| 28 | 浏览器状态栏改变 | 显示状态 | 浏览器:浏览器, 文本:文本型 | 状态栏文本改变 |
| 29 | 浏览器图标改变 | 显示状态 | 浏览器:浏览器, 地址:文本型 | 网页图标地址改变 |
| 30 | 浏览器音频播放改变 | 显示状态 | 浏览器:浏览器, 是否播放:逻辑型 | 页面音频播放状态改变 |
| 31 | 浏览器静音改变 | 显示状态 | 浏览器:浏览器, 是否静音:逻辑型 | 浏览器静音状态改变 |
| 32 | 浏览器获得焦点 | 输入 | 浏览器:浏览器 | 浏览器获得焦点 |
| 33 | 浏览器失去焦点 | 输入 | 浏览器:浏览器 | 浏览器失去焦点 |
| 34 | 浏览器焦点移动 | 输入 | 浏览器:浏览器, 原因:整数型 | 浏览器请求移动焦点 |
| 35 | 浏览器按键按下 | 输入 | 浏览器:浏览器, 按键值:整数型, 事件类型:整数型, 附加参数:整数型 | 浏览器收到加速键 |
| 36 | 框架创建 | 框架 | 浏览器:浏览器, 框架:框架 | 子框架创建 |
| 37 | 框架销毁 | 框架 | 浏览器:浏览器, 框架:框架 | 子框架销毁 |
| 38 | 框架即将导航 | 框架 | 浏览器:浏览器, 框架:框架, 请求:请求 | 子框架即将导航，可调用 请求.取消 / 请求.重定向 |
| 39 | 框架导航完成 | 框架 | 浏览器:浏览器, 框架:框架, 请求:请求, 是否成功:逻辑型, 错误码:整数型 | 子框架导航完成 |
| 40 | 框架内容加载完成 | 框架 | 浏览器:浏览器, 框架:框架 | 子框架 DOMContentLoaded |
| 41 | 框架消息接收 | 框架 | 浏览器:浏览器, 框架:框架, 消息:文本型 | 子框架 WebMessageReceived |
| 42 | 下载即将开始 | 下载 | 浏览器:浏览器, 下载:下载 | 下载开始前，可调用 下载.置保存路径 / 下载.取消 |
| 43 | 下载状态改变 | 下载 | 浏览器:浏览器, 下载:下载 | 下载状态、进度或可继续状态改变 |
| 44 | 脚本对话框打开 | 对话框 | 浏览器:浏览器, 脚本对话框:脚本对话框 | 页面 alert/confirm/prompt 对话框，可接受/取消/置结果文本 |
| 45 | 权限请求 | 权限 | 浏览器:浏览器, 权限请求:权限请求 | 页面请求权限，可调用 权限请求.允许/拒绝/置状态 |
| 46 | 认证请求 | 认证 | 浏览器:浏览器, 认证请求:认证请求 | HTTP Basic 认证请求，可设置账号密码或取消 |
| 47 | 证书错误 | 证书 | 浏览器:浏览器, 证书错误:证书错误 | 服务端证书错误，可调用 证书错误.继续/取消 |
| 48 | 菜单请求 | 菜单 | 浏览器:浏览器, 菜单请求:菜单请求 | 右键菜单请求，可读取菜单目标和菜单项，可调用 菜单请求.阻止默认 抑制默认菜单 |
| 49 | 客户端证书请求 | 证书 | 浏览器:浏览器, 客户端证书请求:客户端证书请求 | TLS 客户端证书请求，可调用 客户端证书请求.选择证书/取消 |
| 50 | CDP事件 | 调试 | 浏览器:浏览器, 事件名:文本型, 参数JSON:文本型 | 自定义 CDP 事件订阅收到的事件参数 |
| 51 | 控制台消息 | 调试 | 浏览器:浏览器, 级别:文本型, 消息:文本型, 来源:文本型, 行号:整数型 | 页面 console 输出（基于 CDP Runtime.consoleAPICalled） |
| 52 | 脚本异常 | 脚本 | 浏览器:浏览器, 消息:文本型, 来源:文本型, 行号:整数型 | 页面未捕获脚本异常（基于 CDP Runtime.exceptionThrown） |
| 53 | WebSocket创建 | 网络 | 浏览器:浏览器, 请求ID:文本型, 地址:文本型 | 页面创建 WebSocket |
| 54 | WebSocket帧发送 | 网络 | 浏览器:浏览器, 请求ID:文本型, 数据类型:文本型, 数据:文本型 | 页面发送 WebSocket 帧 |
| 55 | WebSocket帧接收 | 网络 | 浏览器:浏览器, 请求ID:文本型, 数据类型:文本型, 数据:文本型 | 页面接收 WebSocket 帧 |
| 56 | WebSocket关闭 | 网络 | 浏览器:浏览器, 请求ID:文本型 | 页面 WebSocket 关闭 |
| 57 | 网络重定向 | 网络 | 浏览器:浏览器, 请求ID:文本型, 原地址:文本型, 新地址:文本型, 状态码:整数型 | 网络请求发生重定向（基于 CDP Network.requestWillBeSent） |
| 58 | 网络加载完成 | 网络 | 浏览器:浏览器, 请求ID:文本型, 已编码长度:文本型 | 网络请求加载完成（基于 CDP Network.loadingFinished） |
| 59 | 网络加载失败 | 网络 | 浏览器:浏览器, 请求ID:文本型, 错误文本:文本型, 是否取消:逻辑型 | 网络请求加载失败（基于 CDP Network.loadingFailed） |
| 60 | 浏览器缩放改变 | 显示状态 | 浏览器:浏览器, 缩放百分比:整数型 | 浏览器页面缩放比例改变 |
| 61 | 浏览器查找改变 | 调试 | 浏览器:浏览器, 匹配数量:整数型, 当前索引:整数型 | 页内查找的匹配数量或当前匹配索引改变 |
| 62 | 通知接收 | 权限 | 浏览器:浏览器, 来源:文本型, 标题:文本型, 内容:文本型, 标签:文本型, 是否静音:逻辑型 | 页面发送 Web Notification 通知（基于 NotificationReceived） |
| 63 | 外部协议启动 | 导航 | 浏览器:浏览器, 地址:文本型, 来源:文本型, 是否用户发起:逻辑型 | 页面请求启动外部协议（基于 LaunchingExternalUriScheme） |
| 64 | 屏幕捕获开始 | 权限 | 浏览器:浏览器 | 页面开始屏幕捕获（基于 ScreenCaptureStarting） |
| 65 | 另存为界面显示 | 窗口 | 浏览器:浏览器, 另存为请求:另存为请求 | 浏览器另存为界面即将显示，可调用 另存为请求 设置路径/取消/抑制默认对话框 |
| 66 | 任务状态改变 | 任务 | 浏览器:浏览器, 任务ID:整数型, 状态:整数型, 结果:文本型 | 任务队列中的任务完成/失败/取消（在 Owner 线程触发） |
| 67 | 调试暂停 | 调试 | 浏览器:浏览器, 原因:文本型, 参数JSON:文本型 | CDP Debugger.paused：脚本命中断点/异常暂停 |
| 68 | 文件选择请求 | 资源 | 浏览器:浏览器, 模式:文本型, 后台节点ID:整数型 | CDP Page.fileChooserOpened：文件选择对话框被拦截，可调用高级控制器.高级_文件选择设置文件/取消 |
| 69 | JS调用 | 脚本 | 浏览器:浏览器, 请求ID:文本型, 方法名:文本型, 参数JSON:文本型 | 页面通过 window.epl.invoke 发起 RPC 调用；可调用 应用界面.回复JS 返回结果 |
| 70 | 网络请求发起 | 网络 | 浏览器:浏览器, 请求ID:文本型, 地址:文本型, 请求方法:文本型, 发起者JSON:文本型, 调用栈JSON:文本型 | CDP Network.requestWillBeSent：包含发起者与 JS 调用栈信息 |
| 71 | JS钩子命中 | 调试 | 浏览器:浏览器, 钩子名:文本型, 操作:文本型, 参数JSON:文本型, 返回值JSON:文本型, 调用栈JSON:文本型, 时间戳:整数型 | Hook 框架记录到 JS API 调用；包含入参、返回值、调用栈与时间戳 |
| 72 | 托盘事件 | 窗口 | 浏览器:浏览器, 动作:文本型, 命令ID:整数型 | 托盘图标点击/双击或菜单命令 |
| 73 | 热键按下 | 窗口 | 浏览器:浏览器, 热键ID:整数型 | 全局热键触发 |
| 74 | 单实例命令 | 窗口 | 浏览器:浏览器, 参数文本:文本型 | 单实例主窗口收到第二个实例发送的命令文本 |
| 75 | 界面脚本错误 | 调试 | 浏览器:浏览器, 消息:文本型, 来源:文本型, 行号:整数型 | AppUI 开发模式捕获的页面脚本错误/未处理 Promise 异常 |
| 76 | JS调用取消 | 脚本 | 浏览器:浏览器, 请求ID:文本型, 方法名:文本型 | 页面取消未完成的 RPC 调用，可据此停止后台处理 |
| 77 | 窗口消息 | 窗口 | 浏览器:浏览器, 来源窗口ID:文本型, 事件名:文本型, 参数JSON:文本型 | AppUI 窗口之间发送的消息（来源窗口ID/事件名/参数JSON） |
| 78 | 人工接管请求 | 脚本 | 浏览器:浏览器, 原因:文本型 | 自动化/填表进入人工接管等待状态 |

## 常量

| 名称 | 英文 | 值 | 说明 |
|---|---|---|---|
| 地址匹配_完全匹配 | AddrMatch_Exact | 0 | 地址完全相等 |
| 地址匹配_模糊匹配 | AddrMatch_Contains | 1 | 地址包含目标文本 |
| 地址匹配_模糊头匹配 | AddrMatch_Suffix | 2 | 地址尾部与目标文本相同 |
| 地址匹配_模糊尾匹配 | AddrMatch_Prefix | 3 | 地址头部与目标文本相同 |
| 替换模式_修改首个 | ReplaceMode_First | 0 | 只修改第一个匹配 |
| 替换模式_修改全部 | ReplaceMode_All | 1 | 修改全部匹配 |
| 替换模式_插入首个 | ReplaceMode_InsertFirst | 2 | 在第一个匹配后插入 |
| 替换模式_插入全部 | ReplaceMode_InsertAll | 3 | 在全部匹配后插入 |
| 缓存模式_默认 | CacheMode_Default | 0 | 使用默认缓存 |
| 缓存模式_自定义目录 | CacheMode_CustomDir | 1 | 使用自定义缓存目录（独立用户数据） |
| 缓存模式_无痕 | CacheMode_Incognito | 2 | 无痕模式（InPrivate） |
| 缓存模式_禁用缓存 | CacheMode_Disabled | 3 | 禁用 HTTP 缓存 |
| 触摸类型_按下 | TouchType_Start | 0 | touchStart |
| 触摸类型_移动 | TouchType_Move | 1 | touchMove |
| 触摸类型_取消 | TouchType_Cancel | 2 | touchCancel |
| 触摸类型_放开 | TouchType_End | 3 | touchEnd |
| 鼠标按键_左键 | MouseButton_Left | 0 | 左键 |
| 鼠标按键_中键 | MouseButton_Middle | 1 | 中键 |
| 鼠标按键_右键 | MouseButton_Right | 2 | 右键 |
| 修饰键_Alt | Modifier_Alt | 1 | Alt 修饰键位 |
| 修饰键_Ctrl | Modifier_Ctrl | 2 | Ctrl 修饰键位 |
| 修饰键_Meta | Modifier_Meta | 4 | Meta/Command 修饰键位 |
| 修饰键_Shift | Modifier_Shift | 8 | Shift 修饰键位 |
| 触摸配置_Mobile | TouchConfig_Mobile | 0 | 移动端模式 |
| 触摸配置_Desktop | TouchConfig_Desktop | 1 | 桌面端模式 |
| 空白处理_不包含 | Whitespace_None | none | DOM.enable includeWhitespace=none |
| 空白处理_全部 | Whitespace_All | all | DOM.enable includeWhitespace=all |
| 事件_点击 | Event_Click | onclick | onclick |
| 事件_双击 | Event_DblClick | ondblclick | ondblclick |
| 事件_右键菜单 | Event_ContextMenu | oncontextmenu | oncontextmenu |
| 事件_鼠标移出 | Event_MouseOut | onmouseout | onmouseout |
| 事件_鼠标按下 | Event_MouseDown | onmousedown | onmousedown |
| 事件_鼠标抬起 | Event_MouseUp | onmouseup | onmouseup |
| 事件_鼠标移动 | Event_MouseMove | onmousemove | onmousemove |
| 事件_键盘按下 | Event_KeyDown | keydown | keydown |
| 事件_键盘抬起 | Event_KeyUp | keyup | keyup |
| 事件_键盘字符 | Event_KeyPress | keypress | keypress |
| 事件_获得焦点 | Event_Focus | focus | focus |
| 事件_失去焦点 | Event_Blur | blur | blur |
| 事件_改变 | Event_Change | change | change |
| 事件_输入 | Event_Input | input | input |
| 浏览数据_文件系统 | BrowseData_FileSystems | 1 | 文件系统 0x1 |
| 浏览数据_索引数据库 | BrowseData_IndexedDB | 2 | IndexedDB 0x2 |
| 浏览数据_本地存储 | BrowseData_LocalStorage | 4 | LocalStorage 0x4 |
| 浏览数据_缓存存储 | BrowseData_CacheStorage | 16 | CacheStorage 0x10 |
| 浏览数据_全部DOM存储 | BrowseData_AllDomStorage | 32 | DOM storage 0x20 |
| 浏览数据_Cookie | BrowseData_Cookies | 64 | Cookies 0x40 |
| 浏览数据_全部站点 | BrowseData_AllSite | 128 | 全部站点数据 0x80 |
| 浏览数据_磁盘缓存 | BrowseData_DiskCache | 256 | 磁盘缓存 0x100 |
| 浏览数据_下载历史 | BrowseData_DownloadHistory | 512 | 下载历史 0x200 |
| 浏览数据_自动填充 | BrowseData_Autofill | 1024 | 自动填充 0x400 |
| 浏览数据_密码 | BrowseData_Password | 2048 | 密码 0x800 |
| 浏览数据_历史记录 | BrowseData_History | 4096 | 历史记录 0x1000 |
| 浏览数据_设置 | BrowseData_Settings | 8192 | 设置 0x2000 |
| 浏览数据_全部配置 | BrowseData_AllProfile | 16384 | 全部配置数据 0x4000 |
| 浏览数据_ServiceWorker | BrowseData_ServiceWorkers | 32768 | ServiceWorker 0x8000 |
| Cookie同站_无 | CookieSameSite_None | 0 | SameSite=None |
| Cookie同站_宽松 | CookieSameSite_Lax | 1 | SameSite=Lax |
| Cookie同站_严格 | CookieSameSite_Strict | 2 | SameSite=Strict |
| 主题色_自动 | ColorScheme_Auto | 0 | 跟随系统 |
| 主题色_浅色 | ColorScheme_Light | 1 | 浅色 |
| 主题色_深色 | ColorScheme_Dark | 2 | 深色 |
| 跟踪防护_无 | Tracking_None | 0 | 不防护 |
| 跟踪防护_基本 | Tracking_Basic | 1 | 基本 |
| 跟踪防护_平衡 | Tracking_Balanced | 2 | 平衡 |
| 跟踪防护_严格 | Tracking_Strict | 3 | 严格 |
| 权限状态_默认 | PermissionState_Default | 0 | 默认 |
| 权限状态_允许 | PermissionState_Allow | 1 | 允许 |
| 权限状态_拒绝 | PermissionState_Deny | 2 | 拒绝 |
| 权限类型_麦克风 | Permission_Microphone | 1 | 麦克风 |
| 权限类型_摄像头 | Permission_Camera | 2 | 摄像头 |
| 权限类型_地理位置 | Permission_Geolocation | 3 | 地理位置 |
| 权限类型_通知 | Permission_Notifications | 4 | 通知 |
| 权限类型_剪贴板读取 | Permission_ClipboardRead | 6 | 读取剪贴板 |
| 权限类型_自动播放 | Permission_Autoplay | 9 | 自动播放 |
| 主机访问_拒绝 | HostAccess_Deny | 0 | 拒绝 |
| 主机访问_允许 | HostAccess_Allow | 1 | 允许 |
| 主机访问_拒绝CORS | HostAccess_DenyCors | 2 | 拒绝跨域 |
| 打印方向_纵向 | PrintOrientation_Portrait | 0 | 纵向 |
| 打印方向_横向 | PrintOrientation_Landscape | 1 | 横向 |
| 打印颜色_默认 | PrintColor_Default | 0 | 默认 |
| 打印颜色_彩色 | PrintColor_Color | 1 | 彩色 |
| 打印颜色_灰度 | PrintColor_Grayscale | 2 | 灰度 |
| 打印双面_默认 | PrintDuplex_Default | 0 | 默认 |
| 打印双面_单面 | PrintDuplex_OneSided | 1 | 单面 |
| 打印双面_长边翻转 | PrintDuplex_LongEdge | 2 | 双面长边翻转 |
| 打印双面_短边翻转 | PrintDuplex_ShortEdge | 3 | 双面短边翻转 |
| 打印逐份_默认 | PrintCollation_Default | 0 | 默认 |
| 打印逐份_逐份 | PrintCollation_Collated | 1 | 逐份 |
| 打印逐份_不逐份 | PrintCollation_Uncollated | 2 | 不逐份 |
| 打印界面_浏览器 | PrintDialog_Browser | 0 | 浏览器打印界面 |
| 打印界面_系统 | PrintDialog_System | 1 | 系统打印界面 |
| 另存为类型_默认 | SaveAsKind_Default | 0 | 默认 |
| 另存为类型_仅HTML | SaveAsKind_HtmlOnly | 1 | 仅 HTML |
| 另存为类型_单文件 | SaveAsKind_SingleFile | 2 | 单文件 |
| 另存为类型_完整 | SaveAsKind_Complete | 3 | 完整网页 |
| 错误码_成功 | ErrCode_Ok | 0 | 无错误 |
| 错误码_超时 | ErrCode_Timeout | -2147221503 | 操作超时 0x80040001 |
| 错误码_线程错误 | ErrCode_WrongThread | -2147221502 | 非 Owner 线程直接调用 0x80040002 |
| 错误码_未就绪 | ErrCode_NotReady | -2147221501 | 浏览器未就绪 0x80040003 |
| 错误码_忙 | ErrCode_Busy | -2147221500 | 操作忙 0x80040004 |
| 错误码_已取消 | ErrCode_Cancelled | -2147221499 | 操作已取消 0x80040005 |
| 错误码_参数错误 | ErrCode_InvalidArg | -2147221498 | 参数错误 0x80040006 |
| 错误码_失败 | ErrCode_Failed | -2147221497 | 通用失败 0x80040007 |
| 任务状态_等待中 | TaskStatus_Pending | 0 | 等待中 |
| 任务状态_执行中 | TaskStatus_Running | 1 | 执行中 |
| 任务状态_成功 | TaskStatus_Success | 2 | 成功 |
| 任务状态_失败 | TaskStatus_Failed | 3 | 失败 |
| 任务状态_已取消 | TaskStatus_Cancelled | 4 | 已取消 |
| 热键_Alt | Hotkey_Alt | 1 | 全局热键修饰键 Alt |
| 热键_Ctrl | Hotkey_Ctrl | 2 | 全局热键修饰键 Ctrl |
| 热键_Shift | Hotkey_Shift | 4 | 全局热键修饰键 Shift |
| 热键_Win | Hotkey_Win | 8 | 全局热键修饰键 Win |
