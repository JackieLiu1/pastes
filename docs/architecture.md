# Pastes 工程架构

Pastes 使用 C++17 和 Qt **6.3 及以上**。架构以剪贴板历史的生命周期划分职责：
数据和规则独立于界面，应用服务组织操作，存储与操作系统提供适配，窗口负责呈现。
每层都有对应的 CMake 目标，应用入口是组装具体实现的唯一位置。

## 目录与构建目标

| 目录 | CMake 目标 | 责任 |
| --- | --- | --- |
| `core/` | `pastes_core` | 条目、事件版本、确定性合并、可移植编码、MIME 与图片规则 |
| `application/` | `pastes_application` | 历史用例、删除与撤销、剪贴板采集与复制、仓库及原生通知接口 |
| `storage/` | `pastes_storage` | SQLite、跨线程值快照、事务、后台图片编码、关闭时排空写入 |
| `sync/` | `pastes_sync` | WebDAV 协议、网络工作线程、远端事件传输与缓存 |
| `platform/` | `pastes_platform` | Windows / macOS / Linux 的剪贴板来源、窗口、菜单、快捷键、粘贴目标和系统设置 |
| `ui/` | `pastes_ui` | 历史视图、卡片、手势、动画、窗口及弹窗 |
| `app/` | `pastes` | 进程入口、单实例、翻译、构造与连接具体实现 |
| `tests/` | 按合约注册的测试程序 | 核心、业务、存储、同步、界面和原生平台回归；按当前平台选择 |
| `cmake/` | 依赖检查 | 检查源码是否越过层级边界 |

每个源码模块的 `CMakeLists.txt` 管理自己的源文件、依赖和编译选项。
根 CMake 负责工具链基线、模块顺序、翻译、打包和验证入口，不维护模块的源文件清单。
`app/CMakeLists.txt` 管理可执行程序、应用包元数据与签名；平台库只管理系统适配器和系统库，
不反向配置应用目标。可执行程序仍输出在构建根目录。

UI 内部按功能归组，继续共用一个 `pastes_ui` 构建目标：

```text
ui/
├── window/    主窗口、托盘菜单及各功能的协调
├── history/   历史视图、搜索、键盘导航、手势与动画
├── cards/     条目卡片、标题栏和内容呈现
├── preview/   独立预览窗口
├── dialogs/   通用弹窗、设置及同步设置页
└── common/    圆角控件、来源图标与文件预览渲染工具
```

主窗口协调历史视图、预览和弹窗；历史视图使用卡片，功能组件共享 `common/` 的呈现工具。
公共呈现代码不依赖业务服务或具体功能，卡片不依赖历史视图，预览和设置也不反向引用主窗口。
跨目录引用写完整的模块路径，例如 `ui/cards/pasteitem.h`，不添加旧路径转发头或额外搜索目录。
新增代码优先放入已有责任目录，只有独立的依赖或生命周期需求才新增构建目标。

测试按被测模块组织为 `tests/core/`、`application/`、`storage/`、`sync/`、`ui/`、
`platform/` 和 `packaging/`；原生平台测试继续分到对应的系统子目录。
每个测试模块维护自己的目标和合约，根 `tests/CMakeLists.txt` 只提供统一注册函数和公共环境。
注册时显式选择 `headless`、`offscreen` 或 `desktop`，避免新增测试遗漏运行标签；
offscreen 组件归入 headless 标签。测试可执行文件仍输出在构建目录的 `tests/` 下。

`tests/support/` 只放通用断言、事件等待和颜色计算，不包含应用层接口。
条目构造夹具归属 `tests/core/entryfixtures.h`，内存仓库归属
`tests/application/memoryrepository.h`，WebDAV 假服务器归属 `tests/sync/davfixture.h`。
核心测试和公共测试工具沿用核心层的依赖检查，避免通过测试辅助头重新引入应用层依赖。

```mermaid
flowchart TD
    App[app: 组装与生命周期] --> UI[ui: 窗口和历史视图]
    App --> Storage[storage: SQLite 仓库]
    App --> Sync[sync: WebDAV 适配器]
    App --> Platform[platform: 原生适配]
    UI --> Application[application: 用例与接口]
    UI --> Platform
    Storage --> Application
    Sync --> Application
    Platform --> Application
    Application --> Core[core: 数据与规则]
```

箭头表示源码依赖。`HistoryRepository` 和 `ClipboardFeed` 是应用层拥有的接口，
分别由 `Database` 和 `ClipboardSource` 实现。应用服务接收接口引用，不创建 SQLite 连接、
卡片或原生适配器。核心和应用目标只依赖 Qt Core / Gui；SQL 和 Widgets 分别属于外层。

`cmake/check-dependencies.cmake` 检查禁止的 include：核心不能依赖外层，应用不能依赖
界面、存储或平台实现；存储、同步与平台适配器不能互相依赖；界面不能访问 SQL 或同步实现。
所有库禁止反向引用 `app/`，UI 功能目录之间的上述依赖方向也由同一检查约束。
这项检查注册为 CTest，新增依赖必须同时满足构建和检查。

## 主要职责

- `HistoryService` 是历史顺序和条目生命周期的唯一管理者。它负责加载、去重、过期清理、
  来源图标更新、图片编码完成匹配及最多 20 次、8 秒窗口内的撤销。它不知道卡片和动画。
- `ClipboardController` 负责原生通知的等待与同步、剪贴板快照、记录暂停与恢复、普通/纯文本复制。
  它通过 `ClipboardFeed` 请求来源图标，通过 `HistoryService` 提交快照。
- `HistoryView` 绑定服务事件，负责卡片呈现、搜索、选择、键盘导航、撤销按钮与动画编排。
  删除命令只传 `EntryId`；复制和预览命令传有明确生命周期的 `HistoryEntry`。
- `CardInteractionController` 只管理按下、浏览、上拖删除、取消和双击状态，不调用历史仓库。
  `CardSwipeOverlay` 和 `CardReflowOverlay` 继续只持有界面快照。
- `MainWindow` 负责窗口显示隐藏、目标粘贴、主题、托盘、菜单和弹窗，把历史操作交给视图与服务。
- `Database` 实现仓库接口，连接、SQL 和图片编码始终在一个持久工作线程中执行。

## 一次复制的数据流

1. `ClipboardSource` 通过 `ClipboardFeed` 发出通知。
2. `ClipboardController` 记录来源请求编号，并按平台等待时间安排快照。
   原生接口检查图片是否由来源声明，快照不读取系统为文件图标合成的位图格式。
3. 快照前后分别检查原生剪贴板是否更新；失效快照不会进入历史。
4. `ClipboardContent::fingerprint` 使用已有格式优先级与 MD5 输入生成身份。
5. `HistoryService` 删除重复/过期条目，保留已知来源图标，分配新的进程内 `EntryId`。
   图片附带单个本地路径时，还按像素内容比较，避免应用换一个临时路径就产生重复图片。
6. 仓库门面复制 `StoredEntry` 值快照；同一事务替换历史、保存毫秒时间和待上传状态。
   视图可先展示条目，但同步层只接收已提交的状态。启动去重通过不发布新操作的事务保留压缩原图。
7. 图片编码结果返回后，服务按唯一插入请求编号查找仍存在的条目，换成共享的压缩 MIME 数据。

启动加载期间收到的复制暂存在服务中，加载完成后再按到达顺序处理，避免初始数据覆盖新复制。

## 所有权与线程

`HistoryEntry` 是 `QSharedPointer<ItemData>`。历史服务是管理者，卡片、预览和撤销快照可以
持有独立引用；界面不修改历史条目。`ItemData` 用 `std::unique_ptr<QMimeData>`
独占 MIME 数据，替换和销毁时自动释放。MIME 工厂返回独占指针，读取时仅借用 `.get()`；
写入系统剪贴板时通过 `.release()` 明确交给 `QClipboard` 管理。
删除一张卡片不再等价于释放它所引用的数据，也不通过 `QVariant` 保存裸数据指针。
预览与撤销使用 `cloneEntry` 取得 MIME 副本；压缩图像字节利用 Qt 的隐式共享复用。
历史列表为每条记录保留布局、搜索和选择所需的数据。只有可见范围和两侧各三条记录、
前九个快捷粘贴目标及正在选择或操作的条目需要卡片控件。圆角背景共用 2 MiB 缓存，
卡片图片按显示尺寸共用 16 MiB 缓存，隐藏时释放对应缩略图。

所有 `ItemData` 和 MIME 对象都在 GUI 线程创建、读取和销毁。工作线程只接收 `StoredEntry`：
有序 MIME 字节、MD5、时间、`QImage` 和已编码图片字节，不持有卡片、`QPixmap` 或 MIME 对象。
GUI 在线程排队后可以安全删除或更新条目。数据库加载也先返回值快照，再由门面在 GUI 线程还原 MIME。

每个仓库实例有独立 SQL 连接名。插入条目和它的 MIME 行、删除两张表的行均在事务中执行。
析构时，在工作线程队列末尾安排关闭操作，等待此前写入完成，在原线程关闭并移除连接，再停止线程。
历史与待上传状态同事务提交；远端应用结果与已应用标记同事务提交。
仓库通过请求编号返回 `committed` 或 `commitFailed`，服务保留失败请求供重试；
同步状态等待数据库提交，不能把排队或网络完成当作保存成功。
存储错误同时通过 `HistoryRepository::failed` 返回，由入口记录。

## 身份与撤销

`md5` 是本机内容身份，`contentKey` 是跨平台内容身份，`EntryId` 是当前进程内的条目身份。
`EventState::copy` 是持久复制事件身份，设备身份与逻辑时钟由 SQLite 保存。
来源观测、删除和收藏字段各有独立版本，异步回调、重试及同步合并不增加复制版本。
同内容重新复制会得到新 `EntryId`。来源请求和图片请求映射由历史服务管理，不保存在卡片动态属性中。
迟到的结果不会更新已经删除、重新复制或撤销后新建的条目。

撤销记录原来的行和所有邻居的 MD5/时间。恢复时优先放到最近的、未被重新复制的原邻居旁边；
邻居全部变化时才按原行及新条目数量调整。相同时间的首行和连续删除也能保持位置。
如果内容已经被重新复制，撤销选中新的条目，不重复插入。动画编号由视图单独保存，业务服务不依赖动画。

## 历史选择与唤出

普通唤出由主窗口通知 `HistoryView::focusOnShow`。首次唤出选中当前第一条；
窗口隐藏期间，同步带来的新复制事件成为历史首项时，只标记下次唤出选择最新条目，
不在后台激活窗口或改变当前选择。窗口已经展开时，同步新增条目保留当前选中内容
和浏览位置；随后没有后台新首项的再次唤出也保留选择。

判定依据是复制事件，而不是同步完成、行号变化或对象重建。同一复制事件的重放、
来源图标、收藏元数据及可移植 MIME 归一化不触发回到第一条；新的复制事件即使
内容相同，也可以触发下一次唤出选择最新。更早的历史补录不触发。

面板展开时，后台更新保留搜索查询、页签及当前选中内容，搜索输入框保留键盘焦点。
面板失焦收起或主动隐藏时清空搜索文字并取消搜索筛选，下次唤出不恢复上次查询；
收藏页签仍然保留。在搜索框、卡片和预览之间切换焦点不会清空搜索。
选中条目并粘贴时立即隐藏面板，再清空搜索和写入剪贴板，避免关闭动画期间显示
筛选重置、滚动或重新复制带来的条目前移；普通关闭仍保留收起动画。
预览关闭时恢复被预览内容，不经过普通唤出的选择规则。删除当前项时选择附近的
可见条目；空列表不保留无效选择。选择与窗口激活分开处理，后台同步不请求系统焦点。

参考 [CopyQ 的列表插入处理](https://github.com/hluk/CopyQ/blob/master/src/gui/clipboardbrowser.cpp#L736-L744)：
它区分正在使用列表和隐藏或未激活的窗口，并在后台收到新首项时跟随新内容。
Pastes 采用同一原则，将后台变化推迟到普通唤出时处理，前台同步保持当前粘贴目标稳定。
这不是逐项复刻 CopyQ 的行为；CopyQ 在用户原本停留首项时也可能立即跟随新首项。

## 保持的兼容约定

- 最低 Qt 版本是 6.3；不为这次重构增加 Qt 版本条件编译。
- `item` / `data` 表结构、数据库位置和翻译位置不变，现有历史无需迁移。
- URL、HTML、图像、文本的指纹优先级与原始 MD5 字节保持一致。
- 图片使用额外的缓存像素标识去重，不改变数据库 MD5 或复制时的原始 MIME。
  启动合并相同的已编码原图，不解码完整历史；新复制仅对相同尺寸的图片按需比较像素。
  普通 RGB 图片的有效色彩空间不同时，按原尺寸转到 sRGB 后逐通道比较，
  每个颜色通道最多允许一个 8 位刻度的舍入误差，透明度必须完全一致。
  相同色彩空间、无色彩标记、灰度和高精度图片不放宽误差；保留更新复制的原图和来源。
  合并涉及不同的可移植内容标识时，旧标识的删除记录与新条目同事务保存并进入待同步日志，
  重试沿用原复制版本，避免旧格式在重放或删除后复活。已有历史在再次复制时按需合并。
- 30 天期限、空条目清理、加载排序、纯文本复制和内部复制的来源图标保持原有约定。
- 卡片缩略图仍有尺寸上限；原图保持 PNG 字节，复制和预览按需解码。
  灰度、高精度和超过解码内存上限的当前图片继续保留展开图。
- 原生平台行为继续由现有适配器提供；参见 [平台接口说明](platform-architecture.md)。

## 验证与开发

```sh
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
```

无需 Qt Test 模块。测试通过假仓库/原生通知接口和临时 SQLite 文件验证行为，不读写用户数据库。
GUI 组件测试使用 offscreen 平台验证数据与命令，不能代替原生焦点、全屏或输入注入验证。
Windows 测试的 Qt 运行目录由 CMake 从 Qt 导入目标取得。

CTest 按运行环境提供两个标签，所有测试仍注册在完整测试入口中：

```sh
# 日常回归：纯逻辑、临时数据库、本机假服务器与 offscreen 组件
ctest --test-dir build -L headless --output-on-failure
# 原生桌面回归：可能显示窗口、改变焦点或发送键盘输入
ctest --test-dir build -L desktop --output-on-failure
```

`QApplication` 和测试中的 `show()` 用于驱动控件布局、绘制与事件生命周期，
不代表一定会在屏幕上显示窗口；组件测试由 `QT_QPA_PLATFORM=offscreen` 隔离。
Windows 的 `pastetarget_windows_contract`、macOS 托盘菜单和 Linux 原生快捷键测试
属于 `desktop`，需要可交互桌面。Linux 的独立 Xvfb 剪贴板和目标粘贴测试属于
`headless`：它们验证真实 X11 协议，但窗口只存在于虚拟显示服务器。
新增测试必须标明运行环境，不能把 offscreen 的结果当作原生焦点或输入注入的覆盖。

新增或移动面向用户的字符串后，运行 `cmake --build build --target update_translations`，
它扫描各层及各平台的 C++ / Objective-C++ 源码。正常构建只运行 `lrelease` 生成翻译，
不会自动修改已维护的 `.ts` 文件。

| 测试 | 检查内容 |
| --- | --- |
| `history_contract` | 共享数据释放与独立快照、指纹、30 天边界、启动期间复制、来源身份、首行与相邻撤销、重新复制、迟到图片结果 |
| `database_contract` | 值快照独立性、退出排空、二进制 MIME、图片重载、独立连接 |
| `clipboard_contract` | 剪贴板所有权交接与同步通知中的再次替换、纯文本副本、暂停/恢复、内部复制、原生同步导致快照失效、采集排除与后续复制恢复 |
| `diagnostics_contract` | 公共日志元数据、快照去重、两代大小轮换、记录上限和写入失败 |
| `clipboard_macos_contract` | 独立原生剪贴板的临时/自动/保密标记、多条目标记、延迟载荷不被读取；仅 macOS |
| `shortcut_linux_contract` | Win+V 与锁定键、长按只触发一次、无显示服务时回退、立即退出、注册冲突及连接释放；输入不泄漏检查需要支持 XTest 的 X11 服务 |
| `pastetarget_linux_contract` | 独立 Xvfb 中跨进程粘贴、隐藏后恢复焦点、按键与鼠标释放、取消及请求替换、切换应用和目标退出、历史回采及临时 SQLite 重载；需要 xvfb-run |
| `historyview_contract` | 卡片绑定、复制/删除/撤销、搜索恢复、空条目清理、拖动方向锁定、回弹及即时撤销 |
| `architecture_dependencies` | 各层禁止的源码依赖 |

以当前平台 `ctest --test-dir build -N` 注册的全部测试为准，不固定测试程序或用例数量。
各次任务的实际构建与冒烟结果保留在任务回复或本地测试日志；
Ubuntu 20.04 + Qt 6.3、Linux 原生输入和 macOS 原生窗口行为需要在对应环境验证。

## WebDAV 同步适配器

`pastes_sync` 依赖 `pastes_application`、QtNetwork，不依赖窗口、数据库实现或系统 SDK。
入口注入 `SyncService` 和平台 `SecretStore`，设置界面仅使用应用层接口。
同步按条目和原始时间恢复，不上传数据库快照。协议及验证见 [WebDAV 同步](webdav-sync.md)。
