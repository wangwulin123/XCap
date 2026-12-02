# XCap 1.0 实施计划（Windows 原生 · TDD · 分阶段 · 子代理并行）

> 计划日期：2026-11-30 ｜ 目标：把 `docs/XCap-原型-v2-2026-11-29.html` 描述的产品**真实交付**为可用截图工具
> 参考输入：`docs/截图工具-PRD-2026-11-29.md`、`docs/XCap-技术方案-2026-11-29.md`、`docs/XCap-原型-v2-2026-11-29.html`（同时是 UX 设计基准）
> **基准与修订**：产品原型的可交互行为与视觉是最高基准；PRD 与技术方案是参考。三者矛盾或方案不可行时按原型做最优决策，并**同步修订** PRD / 技术方案 / 本计划（协议见 §2.1）。

**修订记录**

| 日期 | 版本 | 变更 |
|---|---|---|
| 2026-11-30 | v1 | 初版：交付定义、架构决策、分阶段任务与测试策略 |
| 2026-11-30 | v2 | 加入 git 工作流：主线 + 每父任务分支 + worktree 并行 + 提交模板与校验钩子 |
| 2026-11-30 | v3 | 提交粒度细化为小任务（40 父任务 / 138 小任务），逐小任务提交 |
| 2026-11-30 | v4 | `.trae` 与 `docs` 全部入库；新增 §2.1 文档同步协议与偏差登记表 |

---

## 0. 交付定义与成功标准

| 维度 | 定义 |
|---|---|
| 交付物 | `XCap.exe`（x64，免管理员、免运行时、零联网）+ portable 目录；安装包为可选产出 |
| 视觉基准 | 原型 P01–P10 的每个状态像素级对齐；P11 设计规范逐条核对；走查脚本 15 条主路径 + 5 条异常路径全通过 |
| 功能基准 | PRD §10.1 的 F01–F18/F20/F21 全部可操作验证；PRD §9 非目标项一律不出现 |
| 性能 | 唤起 ≤300ms（目标 150ms）、常驻 ≤60MB、长截图 ≥5 帧/秒、剪贴板 4K <500ms、连续 100 次截图内存增长 ≤5MB |
| 质量门禁 | **提交粒度＝小任务**：每个小任务单元测试先红后绿 + 相关真实运行测试通过 + 视觉/像素比对通过 → 按 §3.4 模板提交（1 小任务 1 提交）；父任务全绿后 `--no-ff` 合并回 `main`；无红即不进入下一小任务 |
| 版本管理 | git：`main` 为唯一主线 + 每父任务 `feat|fix/<父任务ID>-<slug>` 分支（内含逐小任务提交）+ 独立 worktree 并行；主线任何时刻可构建、测试全绿、可运行 |
| 文档同步 | 原型是目标；PRD / 技术方案 / 本计划**随实现同步修订**（协议 §2.1）；每次偏差独立提交，文档与代码不失配 |

交付的"完美"以两条硬线判定：**① 原型里的每个可点状态都能在真实应用里复现；② 抓屏输出与屏幕逐像素 0 差异（不缩放、不错位）。**

---

## 1. 现状分析（Phase 1 探查结论）

### 1.1 工作区

```
c:\github\xcap\
  .trae\
    documents\XCap-Windows原生应用-分阶段实施计划.md   # 本计划（入库，随实现同步修订）
    documents\XCap-会话上下文-2026-11-30.md            # 会话交接快照（进度/命令/坑/脚本索引）
    rules\project_rules.md                             # agent 协作规则（提交/文档/测试/环境约定）
    lab\                                               # 真机测试脚本（截屏、输入注入、裁剪、窗口枚举）
  docs\
    XCap-原型-v2-2026-11-29.html        140KB / 2441 行  ← UX 基准（演示外壳 + 11 页 + P11 规范 + 走查脚本）
    XCap-技术方案-2026-11-29.md          技术方案（C++20 + Win32 + D2D 分层）
    截图工具-PRD-2026-11-29.md            需求与验收口径
    截图工具需求PRD v1 原始计划.md        早期版本（已被 v2 PRD 取代）
```

- **无源码、无 `CMakeLists.txt`、无 `.git`**，是全新工程（greenfield）。
- `.trae/` 与 `docs/` **全部纳入版本库**（含本计划与三份方案文档）；`build/`、`.worktrees/`、`artifacts/`、`.screenshots/` 不入库。
- 原型是"演示外壳"：左侧导航 + 模拟桌面 + 状态预览 chips + 走查面板（[原型 L841-L889](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L841-L889)），这些**不是产品 UI**，不搬迁到 C++；但其中的浮层、菜单、设置、Toast、布局算法是 1:1 复刻对象。

### 1.2 原型已给出的可直接落地数值（实现时作为唯一真值）

| 元素 | 关键数值（100% 缩放 DIP） | 出处 |
|---|---|---|
| 遮罩 | `rgba(4,8,16,.54)` + `saturate(.66) brightness(.80)`；拖拽态 `.62` | [L270-L278](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L270-L278) |
| 选区描边 | 1px `#2F6BF6` + 4px 光晕 + 24px 蓝辉；左上/右下 9×9 白色 2px 角标 | [L281-L291](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L281-L291) |
| 尺寸标签 | 高 24、圆角 6、mono 11.5、距选区上边 6；整屏时移入内部左移 76 | [L294-L301](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L294-L301)、[L1681-L1692](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L1681-L1692) |
| 顶部悬浮条 | 高 40、top 16、圆角 12、内边距 5、按钮高 30/内边距 12/图标 17、热键提示 mono 10.5 白 50% | [L319-L342](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L319-L342) |
| 决策条 | 高 44、圆角 12、内边距 5、尺寸 mono 12 白 60%、分隔线 1×20、图标键 34×34、主键宽 38 实心 `#2F6BF6`、图标 18 | [L344-L406](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L344-L406) |
| 决策条气泡 | 高 26、白底 97%、mono 键帽；条在"上方"时气泡翻到下方 | [L375-L393](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L375-L393) |
| 长截图预览条 | 宽 68、间隔 8、圆角 10、内边距 7、头部 10px、缩略图初始 90 + 每帧 16、底部 3px 蓝进度 | [L411-L436](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L411-L436)、[L1931-L1973](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L1931-L1973) |
| 引导卡片 / 状态胶囊 | 圆角 12 / 高 28 胶囊；胶囊距采集区顶 14 | [L437-L460](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L437-L460) |
| 托盘菜单 | 宽 226、项高 36、内边距 7、圆角 12、图标 17、勾选 16×16 靠右、分隔线上下各 5、退出项 hover 变危险色 | [L465-L495](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L465-L495) |
| 设置窗 | 宽 620（CSS 实际渲染值；P11 表写 600 → 取 620）、标题栏 44、正文左右 22、页脚 56+、圆角 16 | [L556-L640](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L556-L640)、[L1470](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L1470) |
| 组件细表 | 键帽 34/帽 11、分段控件 32/内 26、开关 40×22/球 18、Toast 最小宽 268/内边距 12·14/右下 16·52、迷你徽标 32×32 | [L1459-L1479](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L1459-L1479) |
| 布局仲裁 | 决策条 下 8 → 上 8 → 内嵌右下内缩 10；预览条 右 8 → 左 8 → 内嵌右上 8 → 32×32 迷你徽标；仲裁优先级 决策条 > 胶囊 > 预览条 | [L1877-L1960](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L1877-L1960)、[L1494-L1498](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L1494-L1498) |
| 状态机/按键 | Enter=确认、Esc/右键退出、双击不退出、<4px 静默回退、末尾提示不锁滚动、模式互切保留拼接缓存 | [L161-178](file:///c:/github/xcap/docs/截图工具-PRD-2026-11-29.md#L161-L178)、[L1851-L1875](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L1851-L1875) |
| 快捷键提示 | 决策条气泡声明 `保存 Ctrl S`，故 1.0 实现 Ctrl+S=保存 | [L1562](file:///c:/github/xcap/docs/XCap-原型-v2-2026-11-29.html#L1562) |

### 1.3 本机开发环境（实测）

| 项 | 结果 |
|---|---|
| OS | Windows 11 Enterprise 10.0.26300 |
| 显示器 | **单屏** 3440×1440，逻辑 2293×960 → **150% 缩放**（真实高分屏环境） |
| 编译器 | VS 2026 Community（MSVC 14.51/14.44）、VS 2022 BuildTools（14.43） |
| SDK | Windows SDK 10.0.26100 |
| 构建 | CMake 4.2.1；无 Ninja 独立安装（用 VS 生成器即可） |
| 其他 | Node 24 / Python 3.14（仅辅助脚本）；**无 Inno Setup**；网络可用 |
| 不可本地验证 | 双屏/混合 DPI、Win10 1809、RDP、ARM64、组策略禁自启 |

> 150% 单屏正好覆盖 PRD 最关键的"物理像素 ≠ 逻辑像素"验收；多屏用**注入式几何矩阵单测**覆盖，真机双屏列入交付后清单（不阻塞 1.0 判定）。

### 1.4 原型与文档的 3 处冲突（已定取舍，登记见 §2.1）

1. 原型 P09 页脚写"目录固定为 图片\Screenshots"，PRD §7.9/F11 要求"初始目录记忆上次成功目录" → **按 PRD**（原型 P09 本就声明"仅演示预填规则，不约束像素"）。
2. 原型决策条气泡给出 `Ctrl S` 保存快捷键，PRD 未写 → **实现 Ctrl+S**（对用户无副作用，且原型已承诺）。
3. 原型 P01 进入即"整桌面选中"并显示整屏尺寸标签，PRD §7.1 描述为"遮罩+悬浮条"默认态 → **按原型**（桌面即悬停目标，尺寸标签显示虚拟桌面物理尺寸）。

---

## 2. 关键决策（含与技术方案的偏差）

| # | 决策 | 理由 / 偏差说明 |
|---|---|---|
| D1 | **C++20 + Win32 + Direct2D/DirectWrite，全部自绘**（浮层、决策条、预览条、托盘菜单、设置窗、Toast） | 技术方案 §1.2 主选；20MB/60MB/300ms 只有这条路有余额。不引入 Qt/Electron/.NET |
| D2 | **抓屏主路径改为 GDI `BitBlt(CAPTUREBLT)`，1.0 不做 DXGI Duplication** | 偏差：技术方案 §5.1 以 DXGI 为主。理由：GDI 在 RDP/虚拟机/无 D3D 环境天然可用、零设备初始化、代码量减少约 600 行；3440×1440 单帧 BitBlt 实测目标 ≤40ms，远低于 300ms 预算。**止损门禁（T1.1）**：若整屏抓取 >60ms 或出现黑块，则补 DXGI 并对 RDP 回退 GDI |
| D3 | **遮罩两种渲染模式**：普通截图＝每屏一个**不透明快照窗**（画抓到的桌面快照 + 四向压暗，选区处原样）；长截图＝**分层窗 + 洞区 alpha=0**（实时透出被滚动的真实窗口） | 冻结态下不透明窗可 1:1 绘制快照，拖拽 60fps 不需逐像素混合；长截图必须让用户看见内容真实滚动，故必须真透明。技术方案 §4.1 "四向 dim + 中央不绘制"只在长截图模式成立，普通模式改为画快照（视觉等价且更稳） |
| D4 | 长截图逐帧抓取需排除自身浮层：`SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)`；<Win10 2004 回退"抓帧前 alpha=0 → 抓完恢复" | 否则会把压暗层拼进长图。Win11 开发机原生支持；老系统回退有 1 帧闪烁，写入已知限制 |
| D5 | **几何真值＝物理像素虚拟桌面坐标**；浮层布局在**锚定屏 DIP 坐标**内计算，只在边界换算一次 | 技术方案 §4.3 用"逻辑虚拟坐标"。改为物理真值可消除混合 DPI 下"跨屏矩形取整两次"的偏差；`gap=8` 等常量按 DIP 使用（原型即 CSS px），不再写 `round(8×scale)` 的物理换算 |
| D6 | 输出像素口径：**物理像素 1:1、零重采样**（不可协商） | 技术方案 §5.2；用"1px 参考线逐像素 0 差异"作为证明手段 |
| D7 | 按键：Enter=确认、Ctrl+S=保存、Esc/右键=静默退出、双击不响应；<4px 静默回退 | 原型走查 + PRD §5.3；Ctrl+S 见 §1.4 |
| D8 | 设置页：自绘外壳 + **原生无边框 `EDIT` 子控件承载"名字前缀"**；快捷键录制框自绘 | 自绘 EDIT 的 IME/中文输入/复制粘贴要重写一遍且必翻车；原生 EDIT 只承担文本，外观由父容器自绘（技术方案未涉及此细节） |
| D9 | 测试框架用**自带极简 TestRunner（约 150 行）**，不用 GoogleTest | 免构建期联网、免第三方库；接口保持 `TEST(name){...}` 风格，迁移无成本 |
| D10 | 真实运行测试通过 `--test-mode` 命名管道驱动 + `SendInput` 真输入双通道 | 托盘右键菜单、文件对话框无法稳定自动化，用同一命令处理函数的 IPC 入口断言；同时保留真 `SendInput` 路径验证遮罩/框选的端到端行为 |
| D11 | 安装包：本机无 Inno Setup → **D11a 交付 portable 目录（主程序 ≤20MB 指标以此为准）**；**D11b** 提供 `installer/xcap.iss` 脚本与体积检查，装不装 Inno 由用户决定 | 技术方案 §13 用 Inno；不阻塞功能交付 |
| D12 | 配置 `%AppData%\XCap\config.json` + 原子替换；日志环形仅异常；HKCU 自启 | 技术方案 §9 照搬 |
| D13 | 不创建 `mac/`、`linux/` 空目录；PAL 头文件与 Linux CI 约束先留接口，但 CI 脚本本地化（`scripts/ci.ps1`），不搭远程 CI | 本机无 CI；可移植性靠"core 不含 OS 头"的编译期检查（自定义 target 禁 include）保证 |
| D14 | 长截图不设独立"完成/取消"底栏；模式互切保留缓存；末尾提示不锁滚动 | 原型 §7.5 + PRD §5.3 硬要求 |
| D15 | 视觉不接受"近似"：颜色、圆角、字号、间距全部来自 `DesignTokens.h` 单一来源，禁止散落魔法数 | 原型 P11 已给交付级规格；集中常量才可断言 |

**明确不做**（PRD §9）：编辑工具/取色器、历史记录、自动更新、联网、OCR、贴图、账号、桌面快捷方式、托盘单击行为配置、保存路径配置项。

### 2.1 文档同步协议（原型为准，文档随实现演进）

**基准优先级**：产品原型的可交互行为与视觉 > PRD 文字 > 技术方案。冲突时按原型实现；原型自身前后不一致时，按"实际渲染值 + 走查脚本"取，并登记。

**为什么必须回写文档**：PRD 与技术方案已存在与原型不一致的地方（遮罩透明度、设置窗宽度、抓屏路线等）。只改代码不回写，文档会从"参考"变成"误导"——后来的人按过时的验收口径判断，返工成本比同步成本高一个量级。

**触发条件**（任一命中 → 登记 + 同步）：
1. 原型与 PRD / 技术方案冲突（行为、尺寸、文案、按键、验收口径）。
2. 技术方案在当前环境不可行或代价过高（需联网、需提权、性能不达标、无对应工具）。
3. 实测后需要标定参数（拼接阈值、去抖时间、布局常量、性能预算）。
4. 范围调整（新增、推迟、删除某项功能或任务）。
5. 发现原型自身矛盾（同一元素两处数值不同）。

**执行规则**：
- **只有主代理**能改 `docs/*.md` 与本计划；子代理只在回报里写"现象 + 原型依据 + 建议"，不得直接改文档。
- 改动最小化：只改相关段落或表格行；在 PRD §1.1 文档信息表、技术方案顶部说明处各追加一行修订记录（日期 / 触发任务 / 一句话原因）。
- **文档同步是独立提交**：`需求: 同步 <文档> 与原型差异`，`任务：` 填触发的小任务 ID；`同步文档：` 列出文件与章节；不与代码提交混在一起。同一父任务最多一次。
- 原型文件本身不改；确实需要改原型（例如原型自身画错）时，先停下来问用户。
- Phase 收尾做一次全量核对：§2.1 登记表里不允许留"待同步"。

**偏差登记表**（初始已登记已知项；实施中追加行，状态从"待同步"改为"已同步 `<短哈希>`"）：

| 编号 | 发现于 | 现象 | 原型/目标依据 | 决策 | 需同步文档 | 状态 |
|---|---|---|---|---|---|---|
| C-01 | 计划期 | PRD §13.1 写遮罩 0.40/0.55，原型为 0.54/0.62 | 原型 L270-L278 | 按原型 | PRD §13.1 | 已同步 2e86030 |
| C-02 | 计划期 | PRD 未写 Ctrl+S，原型决策条气泡声明 | 原型 L1562 | 实现 Ctrl+S | PRD §5.3、F08 验收 | 已同步 2e86030 |
| C-03 | 计划期 | 原型初始即整桌面选中并显示尺寸标签，PRD §7.1 未明确 | 原型 P01 默认态 | 按原型 | PRD §7.1 | 已同步 2e86030 |
| C-04 | 计划期 | 原型设置窗 CSS 620px，P11 规格表写 600px | 实际渲染 620 | 取 620 | 原型 P11 表（仅登记，原型不改） | 已一致（实现取 620） |
| C-05 | 计划期 | 技术方案 §5.1 以 DXGI 为主 | 本机 GDI 可用、代码量小 | 1.0 GDI 为主，60ms 止损 | 技术方案 §5.1 | 已同步 2e86030 |
| C-06 | 计划期 | 技术方案 §4.1 "四向 dim + 中央不绘制" | 普通态需冻结 1:1；长截图需真透明 | 双模式渲染 | 技术方案 §4.1 | 已同步 2e86030 |
| C-07 | 计划期 | 技术方案用"逻辑虚拟坐标"作几何真值 | 混合 DPI 下取整会偏 | 物理坐标为真值、布局在 DIP | 技术方案 §4.3/§5.2 | 已同步 2e86030 |
| C-08 | 计划期 | 技术方案 §12 用 GoogleTest | 免联网、零第三方依赖 | 自带极简 TestRunner | 技术方案 §12 | 已同步 2e86030 |
| C-09 | 计划期 | 技术方案 §13 Inno 安装包 | 本机无 Inno Setup | portable 优先，iss 可选 | 技术方案 §13 | 已同步 2e86030 |
| C-10 | 计划期 | 原型 P09 页脚"目录固定 图片\Screenshots" | PRD F11 记忆上次目录 | 按 PRD | 不改原型；在登记表说明 | 已一致 |
| C-11 | T1.1d | 技术方案 §4.1 的"四向 dim + 中央不绘制"在普通截图下会让描边/标签与桌面像素对不齐 | 原型 P01-P04 要求选区 1:1、描边与标签贴合像素 | 普通态用「GDI 冻结快照 + AlphaBlend 压暗挖洞」，描边/标签用 D2D(alpha IGNORE) 画进同一快照；长截图再切真透明 | 技术方案 §4.1（C-06 已覆盖口径） | 已同步 2e86030 |
| C-12 | T1.3c | D2D 的 `DrawRectangle/DrawRoundedRectangle` 在 DC 渲染目标上不落像素（实测） | 原型所有边框都是 1px 实线；软阴影需要模糊管线 | `StrokeRoundRect` 改为 4 条填充矩形拼环；圆角处与原型有亚像素直角差异 | 技术方案 §4.1 追加一条实现注记 | 已同步 aa8ba20 |
| C-13 | T1.3c | 150% DPI 下把 DIP 坐标直接当物理像素画，描边整体偏移约 1/3 屏 | 原型按物理像素绘制 | 遮罩内绘制统一用物理像素，只有交给布局仲裁的尺寸折回 DIP | 无需改文档（C-07 已定口径） | 已一致 |
| C-14 | T1.2c | 契约表没有"悬停清空"迁移，鼠标移出窗口后仍停在 HoverSelect | §4.2 未列该事件 | 保持现状（无可见差异），T2 长截图前若需要再补 `HoverCleared` 行 | 技术方案 §4.3（后续补行） | 已同步 aa8ba20 |
| C-15 | T1.10b | Ctrl+S 不产生状态迁移（保存后仍停在决策态） | §4.2 只定义 Enter 结束会话 | 保存保持会话，符合"可继续复制或进长截图" | 无需改文档 | 已一致 |
| C-16 | T1.5d | 决策条「长截图」键在 Phase 1 只迁移状态，未开始采集 | 长截图排在最后的功能阶段（原计划写 Phase 2，2026-11-30 顺序调整后为 Phase 3） | 由 T2.1/T2.4 接线，届时按键直接进 CapLong | 无需改文档 | 已一致 |
| C-17 | T1.8b | 系统另存为对话框只做了注入点覆盖，未自动化点击真实对话框 | 模态对话框无法在 CI 内驱动 | 真实对话框走查列入 T4 验收清单 | 计划 §6（T4 验收清单） | 已同步 aa8ba20 |
| C-18 | T1.11c | 三项视觉差异无法用现有原语实现：气泡软阴影、mono 键帽、圆角描边直角化 | 原型 box-shadow 0 8px 20px、键帽 monospace | 接受，已在 test_visual_checklist.cpp 文件头登记理由 | 技术方案 §4.1 追加注记 | 已同步 aa8ba20 |
| C-19 | T1.3b | 组件测试进程需与产品同为 PerMonitorV2，否则 150% 下坐标被虚拟化 | 产品清单即 PMv2 | 在 `tests/core_tests/main.cpp` 启动时声明 | 技术方案 §12 追加注记 | 已同步 aa8ba20 |
| C-20 | T1.5d | 为驱动真实进程闭环，测试通道新增 `activate/drag/key` 命令（仅 `--test-mode`） | 计划 §6.2 允许测试缝 | 命令只在 test-mode 注册，正常使用不监听 IPC | 技术方案 §12 追加注记 | 已同步 aa8ba20 |
| C-21 | T1.2g | 验收问题 1：唤起后会残留上次框选矩形；唤起瞬间没有按光标命中目标 | PRD F05/§7.1：悬停窗口选窗口、悬停桌面选整桌面 | `Show()` 清空上次选区与高亮；唤起后立即 `RefreshHoverFromCursor()`（绕过节流）；单击未拖动按按下时的命中目标进决策态 | PRD F05/§7.1 | 已同步 |
| C-22 | T1.2g | 任务栏带 `WS_EX_TOOLWINDOW`，被工具窗软排除规则让位给桌面层；且遮罩显示后系统把任务栏降到普通窗口之下（实测枚举序号 12 → 231），一块延伸到屏外的普通窗口会抢走任务栏区域 | PRD F05：悬停任务栏只选任务栏（用户明确接受"窗口真盖住任务栏则选窗口"） | 按类名识别任务栏并可单独选中；候选比较先分层（`WS_EX_TOPMOST`）再比 Z 序，任务栏按置顶层参与 | 技术方案 §4.2 | 已同步 |
| C-23 | T1.2g | 测试通道新增 `selection`（读当前选区）与 `click`（模拟单击未拖动）命令，E2E 新增 `overlay-invoke` 场景 | 计划 §6.2 允许测试缝；C-20 已定口径 | 只在 `--test-mode` 注册 | 技术方案 §12（沿用 C-20 注记） | 已同步 |
| C-24 | T0.9a | 技术方案 §1.2 原写"零第三方依赖"，用户要求引入 spdlog 做运行日志 | 用户明确要求；排查需要结构化日志 | 引入 `3rd/spdlog`（git 子模块、header-only，不产生 DLL/运行时）；依赖原则改为"零第三方二进制依赖 + 三方源码仅 spdlog" | 技术方案 §1.2/§2.2/§3.5 | 已同步 |
| C-25 | T0.9b | 日志目录/命名/宏口径此前无规范 | 用户要求：按启动进程号+日期分文件、级别宏放单头 | 目录 `%LocalAppData%\XCap\logs`；文件名 `xcap-YYYYMMDD-HHMMSS-p<pid>.log`；单头 `infra/Log.h` 直接用 spdlog 自带级别宏（不重复封装） | 技术方案 §3.5 | 已同步 |
| C-26 | T0.9d | 每次启动一个日志文件会累积，1.0 不删旧文件 | 排查需要保留历次启动记录 | 暂不做清理/轮转，登记为已知取舍，后续版本再定 | 技术方案 §3.5 | 已同步 |
| C-27 | T1.12a | 原型 `.outline` 有外侧光晕（4px 16%）与蓝辉（24px 22%），验收截图里表现为"框选有非预期蓝色阴影" | 人工验收要求"没有蓝色阴影"；原型为最高基准但此项被明确否决 | 只保留 1px 品牌蓝实线，删除两圈半透明描边与对应令牌 | PRD F05；技术方案 §4.1 | 已同步 |
| C-28 | T1.12b | 遮罩 `Show` 用 `SetWindowPos(HWND_TOPMOST)` 置顶，只 `ShowWindow` 的悬浮条/决策条被整屏遮罩盖住 → 用户看到"顶部悬浮栏缺失" | PRD §7.1/F08：唤起后必须有悬浮条、决策态必须有决策条 | 三个分层浮层 `Show` 结尾显式 `SetWindowPos(HWND_TOPMOST, SWP_NOACTIVATE)`；E2E 用 Z 序断言 | 技术方案 §4.1 | 已同步 |
| C-30 | T1.12d | 遮罩按下时先清空 hover/选区，`AppController` 在命中回调之后才读 hover → 单击瞬间拿到的是空目标，"单击未拖动＝选中光标下窗口"走不到 | 验收问题 5：单击悬停窗口必须进决策态（框选是正常的） | `OverlayHost::WM_LBUTTONDOWN` 先存 `hoverAtDown_`，`AppController` 用按下前的命中矩形判定单击目标；E2E 用真实鼠标单击回归（测试通道 `click` 绕过该路径，抓不到） | 技术方案 §4.1；PRD F05 | 已同步 |
| C-31 | T1.12e | 遮罩把"按下即清选区"当通用行为：已有确定选区时按下会清掉选区，松手因位移 <4px 走"误触回退"，把用户打回悬停等待抓取；决策条窗口的透明留白（气泡带）仍接受命中，吞掉本应落到遮罩的点击 | 验收问题 6：决策态左键点非按钮区应无响应（不重新框选、不回退悬停） | 决策态按下不进框选分支（选区内＝移动候选、选区外＝忽略）；`DecisionBar::WM_NCHITTEST` 在卡片外返回 `HTTRANSPARENT` | 技术方案 §4.1；PRD §7.4 | 已同步 |
| C-32 | T1.12f | 决策条窗口自己吞掉右键；遮罩与决策条都未注册 `CS_DBLCLKS`，双击退不出来（左键双击还被"决策态屏蔽左键"吃掉）；PRD/原型原写"双击不退出" | 验收问题 7：决策态右键（及左键双击、右键双击）＝直接退出截图（同 Esc），需重新唤起；原始 v1 PRD 的退出条件本就含左键双击 | 两窗加 `CS_DBLCLKS`，处理 `WM_*BUTTONDBLCLK` 与 `WM_RBUTTONUP` → 取消会话；不给单击加等待，双击只在第二下生效；测试通道加 `bar` 便于精确点到决策条 | 技术方案 §10.1；PRD §5.3/§7.3/§7.4 | 已同步 |
| C-33 | T1.12g | 决策态没有任何移动入口：选区框偏了、决策条挡住了要截的内容，只能 Esc 重来一次框选 | 验收问题 8：长按透明矩形拖动＝选区与决策条同步移动；拖决策条非按钮区＝只移动决策条（在矩形内时防遮挡） | `OverlayHost` 决策态选区内按下进入移动候选（4px 阈值、夹在虚拟桌面内）；`DecisionBar` 卡片非按钮区可拖动（夹在锚定屏内）；选区变化经 `SetOnSelectionChanged` 让决策条回到布局锚点跟随 | 技术方案 §4.1；PRD §7.4 | 已同步 |
| C-34 | T1.13a | 决策态按 Ctrl+S（或点「保存」）后，系统另存为对话框被压在置顶遮罩与浮层之下（EnumWindows 实测对话框 z=44、遮罩 z=15），界面像"按了没反应"；此时按 Enter 反而把看不见的对话框确认掉了 | 真机交互验收：P09 必须出现在最上层，能正常取消/确认 | `SaveDialogOptions` 增加 `ownerWindow`；打开前把遮罩/悬浮条/决策条临时 `ShowWindow` 隐藏（不重新抓屏、不动选区与快照），取消或失败后原样恢复并重摆决策条 | 技术方案 §4.1/§9；PRD §7.9 | 已同步 |
| C-35 | T1.13b | 决策条「长截图」在长截图阶段交付前直接切到 `ScrollSelect`：决策条消失、没有引导文案与预览条，只剩遮罩，等于死路（只能 Esc 退出）；悬浮条「长截图」此前根本没接回调 | 阶段内交互必须闭环：未开放功能要给明确反馈，不能把半成品状态暴露给用户 | 暂不切状态，改为信息提示「长截图 / 将在下一版提供」（新增 `ToastKind::Info`，品牌蓝圆点），两个入口同口径；状态机迁移表保留给长截图阶段（2026-11-30 顺序调整后为 Phase 3） | 技术方案 §4.1；PRD §7.5（长截图阶段交付后恢复原流程） | 已同步 |
| C-36 | T1.13c | 点过悬浮条或决策条之后，键盘焦点落在这些分层窗上，Esc/Enter/Ctrl+S 全部失效（只能再按一次全局热键） | 关键路径任何时刻都要能用键盘退出/确认 | 新增 `OverlayHost::FocusOverlay()`：不结束会话的浮层操作结束后把焦点抢回遮罩 | 技术方案 §4.1 | 已同步 |
| C-37 | T1.14 | 悬停命中窗口（P02 窗口选中态）时顶部悬浮条仍然显示，挡住被选窗口的标题栏区域；原型 P02 与 PRD 原写"悬停期间保持显示" | 验收问题 9：悬停选中窗口时悬浮条应隐藏（拖拽框选时的隐藏行为是对的） | 悬浮条显隐统一由 `OverlayHost::SyncFloatBar()` 决定：只有"纯悬停 + 悬停目标是整块桌面"（P01 默认态）才显示；命中窗口/任务栏、拖拽中、已有选区（P03/P04）一律隐藏 | PRD §7.1/§7.2；技术方案 §4.1 | 已被 C-48 取代 |
| C-38 | T1.15 | PRD §7.3 原写"四角控制点仅视觉提示，1.0 不支持二次调整"；决策态只能整体平移 | 用户要求：决策态按住矩形外框可拉伸放大/缩小，并用光标反馈"可移动/可拉伸" | 新增 `core/SelectionEditing`（命中区 + 拉伸纯函数）；遮罩决策态按下先判边框/角 → 拉伸，内部 → 移动；`OverlayWindow/DecisionBar` 按命中区返回手型或缩放光标；拉伸时选区变化驱动决策条重摆 | PRD §7.3/§7.4；技术方案 §4.1 | 已同步 |
| C-39 | T1.16 | 双击 exe 启动时热键被别的程序（实测 QQ 占用 `Ctrl+Shift+A`）占用，程序静默待在托盘，用户按快捷键毫无反应；热键可用时也只停在托盘。PRD 原口径为"仅首次启动进遮罩，之后常驻托盘" | 用户要求：占用时必须有提示（原型 P08）；无占用时双击启动直接进入截图捕获态（等同按了一次快捷键） | `core/StartupPolicy` 的启动上下文改为"测试模式 + 热键是否注册成功"，去掉"仅首次"条件；启动注册失败即弹 `XCap.ConflictDialog`（取消＝留托盘；「修改」在 T3.2/T3.3 交付前只给 Info 提示，届时接线到设置页）；`--test-mode` 仍不自动唤起，保证 E2E 可重复。T3.4 开机自启落地时必须带"最小化启动"参数，否则每次开机都会弹遮罩 | PRD F01/§7.1；技术方案 §4.1；本计划 §5 T1.16 | 已被 C-79 取代（启动进遮罩部分） |
| C-40 | T3.1 | 托盘菜单先落地，但「打开截图文件夹」（T3.5）、「设置」（T3.2）、「开机自启」（T3.4）尚未交付；齿轮图标原型是含 8 段异形圆弧的连续路径，17px 下逐段换算风险高于收益；菜单没有真实托盘锚点可用（`NOTIFYICONIDENTIFIER` 取图标矩形在部分外壳上失败） | 阶段内交互必须闭环（同 C-35）；原型为最高基准 | 四项动作先给 Info 提示「将在下一步提供」，右缘 12 DIP、下缘距任务栏 8 DIP 贴工作区右下（按原型 relative 值折算）；齿轮改用「圆环 + 8 齿 + 中心孔」近似，其余图标按原型路径绘制；菜单渲染无法复现 `backdrop-filter` 模糊，用 94% 白卡（原型 `.traymenu` 同值） | PRD §7.6（动作口径不变）；技术方案 §4.1 追加注记 | 已同步 |
| C-41 | T3.2 | 设置页要放原生 `EDIT`（中文输入法），分层窗的子窗口不参与合成，原型的圆角卡片也无法用分层窗实现；原型是 flex 布局，校验提示行出现/消失会让整窗高度变化并整体重排 | PRD §7.7 需要能输入中文前缀；真机测试发现窗口整体跳动会让"点恢复默认/关闭"落到移动后的位置 | 设置窗改为不透明 `WS_POPUP`（`WS_CLIPCHILDREN`），D2D 画到内存 DIB 后 `BitBlt`，Win11 用 `DWMWA_WINDOW_CORNER_PREFERENCE` 取圆角（Win10 保持方角）；首次显示在锚定屏居中，之后固定左上角，提示行只改窗口高度 | 技术方案 §4.1 | 已同步 |
| C-42 | T3.3 | 原型只写「录入后立即检测占用」，未定义检测方式；设置窗打开期间自身热键按 PRD §7.7 应挂起，若试注册成功后继续持有，录制时按新组合会把自己的遮罩盖到设置窗上 | 既要真实判定占用，又不能破坏"设置窗期间不响应自身热键" | 录制后 `TryRegister` 只做占用探测：成功立即释放（保持挂起），配置落库；关闭设置窗再正式注册，失败弹 P08 | PRD §7.7 | 已同步 |
| C-43 | T3.3 | 无法枚举"谁占用了某个热键"（系统不提供反向查询），原型 P08 也只写「已被其他程序占用」；但用户需要知道常见组合通常被谁占着 | 试注册失败要给出可理解的解释 | `core/HotkeyRules` 维护 QQ/微信/Windows 截图默认键的静态对照表，仅用于提示；是否被占用一律以 `RegisterHotKey` 返回值为准，未命中对照表时给通用文案 | PRD §7.7、原型 P07/P08 | 已同步 |
| C-44 | T3.2e | 原型「恢复默认」只回到五项默认值；上次保存目录与注册表自启项不在五项之内，但如果一并清掉，用户会找不到刚存过的截图，注册表也会残留自启项 | 恢复默认语义要可预期、无残留 | `core/ConfigModel::ResetConfigToDefaults` 保留 `lastSaveDir`；恢复默认同时调用 `AutoStartService::Disable` 撤销 Run 值（失败只记日志） | PRD §7.7 | 已同步 |
| C-45 | T3.5 | 原型没有"打开截图文件夹"的目标不存在/打开失败分支；首次使用（从未保存过）时 `图片\Screenshots` 尚不存在 | 点击后必须给出结果，不能弹系统"找不到路径" | `core/PathRules::ResolveOpenFolderTarget` 解析目标（UNC/相对/`..` 视为无记录）；打开前按需创建目录；`ShellExecute` 失败回退「图片」根目录再试一次；两次都失败才弹 Failed Toast；成功不打扰 | PRD §7.6 | 已同步 |
| C-46 | T3.2e/T3.4 | E2E 直接跑真实程序会改写用户 `%APPDATA%\XCap\config.json` 与 `HKCU\Run\XCap` | 测试必须可重复且不污染本机配置 | 新增测试钩子环境变量：`XCAP_CONFIG_PATH`（完整配置文件路径）、`XCAP_AUTOSTART_KEY`/`XCAP_AUTOSTART_VALUE`（HKCU 子键与值名）；不设置时行为与之前完全一致 | 本计划 §4 测试策略 | 已同步 |
| C-47 | T3.4b | 托盘菜单「开机自启」需要勾选态，原型 P06 未写状态来源；成功切换是否需要 Toast 也未定义 | 勾选态必须反映真实状态，不能与设置页/注册表不一致 | 勾选态与设置页共用 `AutoStartService::IsEnabledFor`（读注册表实际值）；切换成功不弹 Toast（菜单收起即可），失败给 Failed Toast | PRD §7.6 | 已同步 |
| C-48 | 2026-11-30 交互调整 | C-37 让悬浮条在悬停窗口时隐藏，导致抓取态下用户想切「截图/长截图」得先把光标挪回桌面；原型 P02 本身是"悬停期间保持显示" | 用户要求：唤起进入抓取态（含悬停窗口）顶部悬浮栏要显示；只有拖拽绘制矩形与进入决策态才不展示 | `OverlayHost::SyncFloatBar` 只看「是否有选区 + 是否拖拽」，删除 `hoverIsWindow_`；单测/E2E 断言改为"悬停窗口：悬浮条显示且压在遮罩之上，拖拽/决策态隐藏" | PRD §7.1/§7.2；原型 P01/P02 | 已同步 |
| C-49 | 2026-11-30 验收修复 | `res/xcap.ico` 仍是旧图标，系统托盘与「显示隐藏的图标」溢出区里显示的样子，与托盘菜单头部（品牌蓝圆角方块 + 白色双折角 BrandMark）是两套视觉 | 用户要求：托盘图标与托盘菜单左上角标记保持一致 | 按 `IconId::BrandMark` 同一套 24 网格路径重做 `res/xcap.ico`：蓝 #2F6BF6 圆角方块 + 居中白色双折角（62%、线宽 2.6、圆头）；16～64 用 32 位 DIB 帧，128/256 用 PNG 帧；帧头 `biPlanes`/`biBitCount` 必须写 16 位（写 32 位会让小尺寸帧非法） | 原型 P06/P07 品牌标记 | 已同步 |
| C-50 | 2026-11-30 验收修复 | 设置页改完「名字前缀」直接关窗会回弹默认值：隐藏窗口不给原生 EDIT 发 `EN_KILLFOCUS`，`Hide()` 前没有定稿；且输入过程中 `state_.prefix` 已跟随输入，原先"与 state 比较"的判定永不成立。另：点过前缀输入框后再点快捷键框，键盘焦点仍留在 EDIT，组合键全打进输入框 | 用户要求：前缀改动要立即生效并在关闭后保留；任何时刻点快捷键框都能录入 | `SettingsWindow::Hide` 先 `CommitPrefixOnBlur()`；新增 `committedPrefix_` 作为"已落库值"基准，只在清洗结果与它不同时回调落盘；`StartRecording` 与父窗 `WM_LBUTTONDOWN` 显式 `SetFocus(hwnd_)` | PRD §7.7 | 已同步 |
| C-51 | T2.4/T2.5 | 长截图要求"采集区实时可见、抓到的帧不含任何浮层"：遮罩不透明会挡住背后内容，整窗透明又看不到选区边界；隐藏浮层后立即 BitBlt，DWM 尚未合成，抓到的仍是上一帧（含浮层），拼接直接 Broken | 用户要求：进入长截图后选区内必须是实时内容；帧里不能有 UI | `OverlayWindow::SetHoleRect` 用 `SetWindowRgn` 在遮罩上挖出采集区（外扩 2px 去描边）；抓帧前隐藏浮层并显式 `DwmFlush()`，等合成完成再 BitBlt | 技术方案 §4.4 | 已同步 |
| C-52 | T2.3 | 技术方案只给 NCC 阈值 0.92；实测纯色/条纹页面（表格、色块网页）NCC 方差极小，真实位移的相关度只有 0.44 被判失败，长截图直接中断 | 拼接不能因为页面"没纹理"就失败 | `NccMatcher` 增加行剖面平均差兜底：候选位移上平均绝对差 ≤6.0 灰度级同样判为匹配；NCC 仍负责有纹理页面 | 技术方案 §4.4 | 已同步 |
| C-53 | T2.1b | 计划写"区内 `PostMessage(WM_MOUSEWHEEL)` 转发，失败回退 `SendInput`"。实测焦点在遮罩，`PostMessage` 到顶层窗口对自绘/子控件滚动程序（记事本、浏览器）一律无效；直接 `SendInput` 又按焦点窗口投递，滚动落在遮罩上 | 真滚轮必须像用户手动一样滚到目标窗口的深层子窗口 | 目标改 `WindowFromPoint` 取深层子窗口；真机路径为「临时 `SetForegroundWindow(目标顶层)` → SendInput → 还原前台」，注入事件写 `dwExtraInfo='XCAP'` 让钩子只跳自己注入的事件；`--test-mode` 保留 PostMessage 保证 E2E 可重复 | 技术方案 §4.4 | 已同步 |
| C-54 | T4.1b | Release 常驻工作集实测 65.6MB，超 60MB 预算：长截图三个浮层在启动时就各建一套 D2D 渲染器与窗口，未进长截图的用户也要承担 | 常驻内存必须落回 60MB 内 | 预览条/引导卡/状态胶囊改为首次进入长截图时创建（`EnsureLongShotUi`）；实测 65.6MB→54.5MB，线程 97→70，句柄 877→691 | 技术方案 §4.4 | 已同步 |
| C-55 | T4.1/T4.6 | Debug 与 Release 共用 `build\bin` 输出目录：切换配置后 MSBuild 可能认为产物已最新而不重链接，导致性能/打包拿到另一配置的 exe（曾把 5.02MB 的 Debug 产物当成 Release） | 性能与打包必须以真实 Release 产物为准 | `scripts/package.ps1` 发现 exe >3MB 直接报错并提示重链；`scripts/perf.ps1` 要求先构建 Release；后续如改 per-config 输出目录需同步全部脚本路径 | 本计划 §4 测试策略 | 已同步 |
| C-56 | T4.5c | 原型 P09 是模拟保存对话框（行内红字报错，A4），A5 是遮罩态弹 Toast；产品用系统另存为对话框，无法在 P09 行内出字，抓屏失败时留着黑遮罩也无意义 | 异常必须有明确反馈且不留死路 | A4 改为系统对话框 + 失败 Toast「目标文件写入失败」，原子写（临时文件 + 替换）保证不产生 0KB 文件；A5 抓屏失败弹 Toast「无法获取屏幕画面」并退回待机；新增测试钩子 `XCAP_FORCE_CAPTURE_FAIL=1` 与 E2E `capture-fail` 场景 | PRD §7.9、原型 A4/A5 | 已同步 |
| C-57 | T4.5c | P11 要求所有可点元素具备 Hover/Active/Focus 三态并键盘可达；浮层是瞬态遮罩，若加入 Tab 焦点链会与"遮罩抢焦点保证 Esc/Enter 生效"冲突 | 键盘路径以快捷键为准，不引入两套焦点模型 | 浮层提供 Hover/Active 与 Esc/Enter/Ctrl+S 快捷键；不实现 Tab 焦点环（设置窗使用原生控件，保留 Tab 顺序） | PRD §5.3、P11 交互状态 | 已同步 |
| C-58 | 2026-12-01 交互调整 | 原型 P05 重做了长截图交互：预览从「68 宽占位条 + 每帧 +16 + 头部帧数 + 底部进度」改为**真实长图的等比缩小版**（初始宽＝采集区 × 1/3，顶部蓝框标示原始选区位置，撞边锁高、等比收窄）；定位改为右→左→上→下→全屏内嵌五档；居中引导卡与状态胶囊合并为**采集区内部顶部横幅**（首帧收起、异常 3s 自动收）；决策条标识由「长截图中」改为「长截图」，并与预览分居上下两侧 | 原型是最高基准，旧实现与新交互不一致 | `LayoutArbiter` 长截图部分重写为「先定预览、决策条避让对侧」；`PreviewBar` 改用真实缩略图（`StitchWorker` 每帧按 1/3 宽增量降采样，`FrameBuffer::ReadRows` 支持跨内存/分片按行读取）；新增 `LongShotBanner` 取代 `GuideCard`/`StatePill`；中断/超长/末尾/区外文案与 3s 自动收起对齐原型；缩略生成与拼接都在工作线程 | 技术方案 §4.4；原型 P05/.lf-banner/.lf-preview | 已同步 |
| C-59 | 审查修复 | 技术方案 §7.2 写「3 条采样列带 + 行哈希 SAD」，实现只有中央单条采样带；判定兜底只要行均值差 ≤6 就接受（实测 NCC 0.055 的错位画面也被放行）；长图保存整幅 Materialize 进内存再编码 | 仅中央 60% 单带已避开滚动条/悬浮广告，3 条带的收益不抵复杂度；兜底口径不能绕过「画面确实是同一段内容」；超长图必须流式编码才不顶爆内存 | 粗筛改 1/2 金字塔 + 失败回原分辨率重试；兜底改为「逐点一致率 ≥90% 且行均值差 ≤6」；长图保存改逐行编码（`.tmp` + 原子替换）；同分候选固定取更小位移 | 技术方案 §6.2/§7.2/§12/§15 | 已同步 |
| C-60 | 2026-12-01 交互调整 | 原型 P05 内嵌档按 1/3 宽兜底（`maxH = 选区高 − 决策条高 − 32`）且只有内嵌态描边加亮；用户要求改为「吸顶采集区右上角、初始宽 × 1/4、拼接高到采集区高 1/2 后宽高等比缩小」，且预览外框五档统一与「初始位置矩形」同色 | 用户明确指定的交互调整，优先于原型 P05 的 inside 规则；1/2 上限保证吸顶预览不压掉太多采集内容，且不得越过内嵌决策条上沿（浮层不重叠） | `LayoutArbiter` 内嵌档改用 `kPreviewInsideRatio(1/4)` 与 `kPreviewInsideMaxHeightRatio(1/2)`，高度再夹住内嵌决策条上沿；`PreviewBar` 五档外框统一 `kSelBoxBorder`；界面呈现按新规则改用真机 computer-use 自测 | PRD §7.5；技术方案 §6 | 已同步 |
| C-61 | 2026-12-01 交互调整 | 原型档位判定用「左右 ≥ 1/3 宽、上下 ≥ 60 高」，且首帧时初始选区浅蓝填充盖满整张预览；长截图挖洞后选区蓝框被窗口区域裁掉，采集区没有蓝色外框 | 用户要求：档位判定改为「宽度缩到 1/3 时能否放下」（上下看对应的首帧高，不看当前累计高，否则越长越跳档）；首屏时预览不蒙蓝色遮罩；长截图采集区也要有和普通截图一样的蓝色外框 | 判定改用 `sel.w × 1/3` / `sel.h × 1/3`，删除 60 阈值令牌 `kPreviewMinH`；`PreviewBar` 只在长图超出首屏后画初始区域浅蓝遮罩；`OverlayWindow` 沿挖洞外沿补 1px 品牌蓝外框（挖洞外扩 2px 是为了帧里不带描边，因此框线比普通态外移约 1 DIP；选区贴屏边的那侧没有余量，框线画不出，已接受） | PRD §7.5；技术方案 §6 | 已同步 |
| C-62 | 2026-12-01 交互调整 | 长截图抓取期间 `SetLongShot` 主动隐藏顶部悬浮条（原理由是"悬浮条挡路"），用户看不到"截图后进入决策态"的入口标识 | 用户要求：长截图抓取期间显示桌面顶部悬浮条，它只用来标识截图后进入决策态 | `SyncFloatBar` 增加长截图期间显示分支；`SetLongShot` 改为重新摆条而不是隐藏，抢焦点后用 `RaiseFloatBar` 重新置顶；抓帧瞬间仅当悬浮条压在采集区里时用 `SetFloatBarHiddenForCapture` 临时隐藏（不重叠就常显，避免逐帧闪烁） | PRD §7.5；技术方案 §6 | 已被 C-64 取代 |
| C-63 | 2026-12-01 交互调整 | 悬浮条「长截图」按钮的高亮从未接线：`FloatBar::SetMode` 定义了却没人调用，点击也不能切换，托盘菜单进入长截图时按钮仍高亮「截图」；设置页也没有"快捷键唤起后直接进哪种模式"的配置 | 用户要求：点击悬浮条「长截图」能切换并高亮（托盘进入时同样高亮）；设置页在「唤起截图」下方加「快捷键唤起状态：截图/长截图」（与保存格式同款分段控件） | `ConfigModel` 新增 `hotkeyMode`（capture/longshot，JSON `hotkeyMode`，缺失/非法回退 capture）；设置窗快捷键组新增第二行分段控件并即时落盘；`ActivateOverlay`/`EnterLongShot`/`ExitLongShot`/悬浮条点击统一驱动 `FloatBar::SetMode`；快捷键与启动即进遮罩走 `ActivateOverlayForHotkey`，托盘与悬浮条显式「截图」强制普通模式 | PRD §7.7；技术方案 §9.1 | 已同步 |
| C-64 | 2026-12-01 交互调整 | C-62 让长截图抓取期间常显顶部悬浮条；但长截图复用决策条、观感就是决策态，悬浮条与普通决策态不一致 | 用户要求：长截图模式进入截图决策态后不展示桌面顶部悬浮条（和普通截图行为一致） | 撤销 C-62 的显示分支：`SyncFloatBar` 只看"无选区且非拖拽"，移除抓帧压制与置顶回补的悬浮条代码，长截图期间悬浮条恒隐藏；抓取态的模式高亮（C-63）保留 | PRD §7.5；技术方案 §6 | 已同步 |
| C-65 | 2026-12-01 交互修复 | 点长截图预览图会穿透到遮罩/目标窗口，出现过"决策条与预览消失、采集区仍展示"；长截图期间目标矩形仍可拖动/拉伸，决策条也能被拖走 | 用户要求：过滤预览图的点击；长截图决策态下目标矩形区、决策条、预览区禁用移动与点击；采集区外遮罩的右键/双击退出与普通截图一致 | 预览窗 `WM_NCHITTEST` 改 `HTCLIENT` 并吞掉鼠标键（不再穿透）；`OverlayHost::HandlePointer` 与指针回调在长截图时直接忽略，光标回到默认箭头；`DecisionBar` 长截图时禁用非按钮区拖动与手型；抓帧前先取锚定屏，取不到就不藏浮层（避免"藏了没人再显示"） | PRD §7.5；技术方案 §6 | 已同步 |
| C-66 | 2026-12-01 交互修复 | 长截图滚动抓帧时每帧都隐藏再显示决策条/预览条，10Hz 明显闪烁；原型要求滚动中预览实时增长 | 用户要求：滚动时不闪烁，且预览区在采集区内时不能被抓进长图；后续反馈决策条仍闪、预览可接受闪烁 | 抓帧只隐藏与采集区重叠的浮层（外扩 2px 判定），隐藏后保持到滚动停顿（增量清空且静默 ≥800ms）再恢复；决策条的重叠判定只用卡片本体、不用含 36 DIP 全透明气泡带的分层窗矩形（否则卡片在选区下方也会被逐帧隐藏＝持续闪烁）；抓帧后不再对未隐藏的浮层重复 Show（避免决策条按帧重绘闪）；`OnFrameStitched` 对隐藏中的浮层跳过 Show；另存为对话框期间暂停抓帧与恢复；恢复失败时保留隐藏标记并按拍重试（不把浮层永久留在隐藏态）；中断/退出复位隐藏标记 | PRD §7.5；技术方案 §6 | 已同步 |
| C-67 | 2026-12-01 交互调整 | 托盘图标左键单击固定直接进入截图（PRD §7.6 原口径） | 用户要求：点击托盘图标（含隐藏图标溢出区）改为唤起托盘菜单，不再直接截图 | 托盘左键与右键同走 `ShowTrayMenu()`；`TrayService` 用的是 `NOTIFYICON_VERSION_4`，回调需同时认 `NIN_SELECT` / `NIN_KEYSELECT` / `WM_CONTEXTMENU` 与 legacy 的 `WM_LBUTTONUP` / `WM_RBUTTONUP`，否则溢出区/新版外壳下点了没反应；入口保留托盘菜单「开始截图」与全局快捷键 | PRD F15/F18/§7.1/§7.6；技术方案 §3.3 | 已同步 |
| C-68 | 2026-12-01 交互修复 | C-66 之后用户仍反馈"滚动时决策条一直闪"，但日志里没有任何"决策条压进采集区"的隐藏记录，说明闪烁另有根因 | 用户要求：滚动时决策条不能闪（预览可接受） | 真机 Z 序探针定位根因：转发滚轮要临时切前台给目标窗口再切回遮罩，激活遮罩把它抬到置顶层最前，压住同为 TOPMOST 的预览/横幅/决策条；改为每个滚轮消息处理完（转发成功、失败回退、采集区外、暂停等全部路径）调用 `RaiseFloatingLayers()` 重新置顶，与点击遮罩时的既有置顶同一条路径；抓帧隐藏逻辑与 800ms 阈值不动 | PRD §7.5；技术方案 §4.4/§6 | 已同步 |
| C-69 | 2026-12-02 交互修复 | 托盘菜单弹出后再点托盘图标仍然只是重新弹出，菜单关不掉；系统托盘菜单的惯例是"再点即收" | 用户要求：二次点击托盘图标要隐藏托盘菜单 | 图标点击改为切换语义；真实点击会先让菜单失焦收起（`WM_KILLFOCUS`/`WA_INACTIVE`）再送图标消息，只判"是否可见"会立刻重弹，故新增 `core/TrayToggle::TrayClickHidesMenu`：本次可见、或 400ms 内刚因失焦收起，都按"收起"处理，时钟回拨时不吞点击；`TrayMenuWindow` 记录失焦收起时间，`AppController` 用 `ToggleTrayMenu()` 替代直接 `ShowTrayMenu()` | PRD F15/§7.6；技术方案 §3.3 | 已同步 |
| C-70 | 2026-12-02 缺陷修复 | 选区底部有不可滚动的固定区域时中间滚动区拼不上：固定行两帧逐像素相同，参与位移投票把位移拉向 0、NCC 与逐点一致率一起被拉垮；且长截图只会向下追加，向上滚动的画面无处安放 | 用户要求：①固定区域上下保持原样、中间滚动区必须能拼；②支持向上滚动，以及上下随机交替滚动 | 匹配改为有符号位移并自动识别贴着上下边缘的固定边带（不投票、不重复拼）；引擎按「文档行号」记账，向下追加到内容末尾、向上插到内容开头、滚回已拼区域不插行；长图＝首帧顶带 + 拼接内容 + 首帧底带；`FrameBuffer` 改为块的双端队列以支持头部插行；预览/导出/流式保存统一读合成后的长图 | PRD §7.5/F12；技术方案 §7.2/§7.3 | 已同步 |
| C-71 | 2026-12-02 缺陷修复 | C-69 之后托盘图标点一次菜单只闪一下就消失、再点也关不掉：一次物理点击会被外壳拆成多条回调（`NIN_SELECT` + `WM_CONTEXTMENU` 等），旧实现把每条都当一次点击，弹出后立刻又被收起；菜单刚弹出时外壳抢前台导致的失焦也会把菜单收掉 | 用户要求：点一次托盘图标要能正常打开菜单，再点一次收起 | 点击语义抽成 `core/TrayToggle::DecideTrayClick`：250ms 去重窗内只认第一条回调；菜单弹出的 350ms「激活安定期」内失焦不收起菜单；`AppController` 每个处理过的点击记时间 | PRD §7.6/F15；技术方案 §3.3/§4.4 | 已同步 |
| C-72 | 2026-12-02 缺陷修复 | 长截图预览条整块透明、后面的窗口直接透出来；向上滚动后「初始位置矩形」浅蓝遮罩永远贴在预览顶部，看不出它在长图里的真实位置 | 用户要求：预览是不透明的真实拼接缩小版；只有初始选区那块遮罩是半透明的，且要落在真实长图位置上 | GDI 的 `StretchDIBits` 把 32 位 BI_RGB 目标 alpha 写成 0，分层窗逐像素合成即全透明——画完缩略图后补回 0xFF（圆角内缩、角外保持透明吞点击）；引擎上报 `firstScreenTop`（顶带 + 向上插进来的行），预览按比例换算遮罩起点并夹住底边 | PRD §7.5；技术方案 §4.4 | 已同步 |
| C-73 | 2026-12-02 缺陷修复 | 预览里的底部固定区域（输入框/工具栏）一格一格重复出现，与保存下来的长图不一致；导出图本身正确 | 用户要求：预览必须是真实长图的等比缩小版，与保存结果完全一致 | 预览是增量生成的，而固定底带随内容增长整体下移：覆盖过底带的预览行会过期。`StitchWorker` 记录「预览可信到第几行源像素」与上次生成时的总高，每次追加后从「上次总高 − 底带高」处重新生成（向上滚动仍整张重画）；新增金标准用例：导出图按同一规则降采样后与预览逐块比对必须零差异 | PRD §7.5；技术方案 §4.4 | 已同步 |
| C-74 | 2026-12-02 交互口径修正 | 预览里的浅蓝矩形此前按「开始滚动前那一屏的位置」画，用户确认这是表达错误：矩形应是**当前视口**——截图的滚动区域此刻看到的是长图的哪一段，滚动时实时跟随上下移动 | 用户要求：遮罩始终与截图区域的视口实时对应（四周固定、仅中间可滚动时尤其明显） | 引擎改为上报 `viewportTop`（顶带 + 当前帧文档行号 − 缓冲起始行号）与 `viewportHeight`（可滚动内容窗高度）；预览按长图总高换算成起点/高度比例，矩形随每次抓帧实时移动，高度按视口比例画（不再用选区高度）；向下滚越过已拼范围时视口也照常跟随 | PRD §7.5；技术方案 §4.4 | 已同步 |
| C-75 | 2026-12-02 缺陷修复 | 连续滚动时截图视口与预览里的视口矩形对不上：抓帧策略是「滚轮停下 100ms 后才抓」，用户一直滚就一帧都不抓，预览与视口在整段滚动过程里完全不动，直到停手才跳一下；与四周是否有固定区域无关 | 用户要求：预览视口要和截图区域实时对应（滚多少跟多少） | `ScrollPolicy` 的去抖改为「每次滚轮后等 40ms 让目标重绘」+ 100ms 节流：连续滚动过程中也按节流持续抓帧（≤10 帧/秒），预览图与视口矩形随每帧更新；新增「持续滚动期间至少抓 6 帧」的策略用例 | PRD §7.5；技术方案 §7.1 | 已同步 |
| C-76 | 2026-12-02 缺陷修复 | C-75 之后出现"越改越糟"：某次抓帧抓在目标重绘之前就被记成已抓，用户停手后不再抓，最后一段滚动进不了长图，预览与视口停在旧位置；且 40ms 的安静点对"连续快速滚动"仍不可达 | 用户要求：我滚到哪，预览就要包含到哪 | 每次滚轮给 5 次抓帧机会（受 100ms 节流）：抓早了由后续补抓补上；预算用完即停，避免无内容时空转。补抓帧不计入「连续无变化 → 已到内容末尾」计数（否则每次停手都误报末尾）；`EnqueueFrame`/`AddFrame` 增加 `countNoChange` 参数贯通该语义。滚轮后的等待从 40ms 降到 16ms（约一帧），连续快速滚动也能持续抓帧 | PRD §7.5；技术方案 §7.1 | 已同步 |
| C-77 | 2026-12-02 缺陷修复 | 真机连续下拉时预览里的视口框偶发往上跳：重复内容（等距行/卡片）让"往回正好一个周期"的位移也几乎满分，匹配器把它当真成向上滚动，视口随之后退；导出长图同时会多拼一段重复内容 | 用户要求：向下滚动时视口只能往下走（向上滚动时才允许往回） | 匹配增加方向先验：滚轮向下只在 `offset>0` 里找、向上只在 `offset<0` 里找，不再退到反方向接受别名；先验方向匹配不上时跳过该帧（最多连续 3 帧）等下一帧，不往回跳也不中断，超过才判中断。另加单帧诊断日志（位移/分数/一致率/视口/边带/掉帧/滚轮增量/时间间隔）与方向异常告警 | PRD §7.5；技术方案 §7.2 | 已同步 |
| C-78 | 2026-12-02 缺陷修复 | 真实站点（知乎首页，4K、Release）真机拉通时发现吸顶栏「向下滚隐藏、回滚又出现」且高度不止一层：首帧锁定的边带高度对后续帧不再成立，隐藏时把正文当边带丢掉、出现时又把导航栏当正文拼进长图，长图出现一条多余导航栏、视口位置随之偏位 | 用户要求：真实网站也要能拼对 | 每帧判断锁定顶带/底带是否真的出现在这一帧，内容窗起点按本帧实际取；匹配器支持两帧使用不同内容窗（上一帧有顶栏、本帧没有也能算对位移）；「对不上」改为通用跳过策略（连续 3 帧才判中断）。仍存在的限制：吸顶栏本身分层且高度会变（知乎是 logo+搜索+导航+子导航多段），单值边带覆盖不全时仍会漏进一条；彻底解决需要每帧独立重估整条顶栏高度 | PRD §7.5；技术方案 §7.2 | 已同步 |
| C-79 | 2026-12-02 交互口径修正 | 用户反馈两点：①双击 exe 唤起时整屏突然变暗进入截图抓取状态，是意外打扰（C-39 的"启动即进遮罩"）；②截图完成（复制/保存成功）后右下角弹 Toast 提示，属于多余通知 | 用户要求：双击启动不要进截图抓取状态；截图完成不弹 Toast，对应提示代码可删 | 删除 `core/StartupPolicy` 及其单测，启动只常驻托盘（热键未注册且非 `--minimized` 时仍弹 P08），截图入口只剩快捷键与托盘菜单；复制/保存成功路径不再 `ShowToast`（连大图体积副文一并删除），失败/异常提示保留（`capture-fail` 等断言仍依赖它）。新增 E2E `startup-idle`（真实启动不进遮罩、按热键才进），`overlay-copy` 增加"复制成功不弹提示"断言；C-39 中"启动即进遮罩"部分作废，`--minimized` 现在只用于登录时不弹冲突提示 | PRD F01/F10/F11/§7.1/§7.9/§7.10/§10.1、§13 风险；技术方案 §3.1/§3.4/§5.2/§9.1/§10.1/§11/§15 | 已同步 |


---

## 3. 工程结构与构建

### 3.1 目录（落地后形态）

```
c:\github\xcap\
  CMakeLists.txt                     # 根：C++20、/MT、/W4、/utf-8、UNICODE、NOMINMAX
  cmake\
    warnings.cmake                   # /W4 /permissive- /Zc:__cplusplus /utf-8
    resources.cmake                  # rc + manifest + 图标
  src\
    core\                            # 纯 C++20，零 OS 头（含 windows.h 即编译失败，CMake 目标隔离）
      geometry.h geometry.cpp        # Point/Size/Rect 运算、FromPoints、Intersect、Union、Area
      result.h                       # Result<T> / ErrorCode
      event.h                        # KeyEvent/MouseEvent/WheelEvent（平台无关）
      DesignTokens.h                 # 颜色/尺寸/字号/圆角/动效时长（唯一真值）
      session.h SessionController.h/.cpp StateMachine.cpp
      LayoutArbiter.h/.cpp
      FileNameGenerator.h/.cpp
      ConfigModel.h/.cpp
      PathRules.h/.cpp               # IsSafeLocalAbsolutePath / 默认截图目录
      StitchEngine.h/.cpp NccMatcher.h/.cpp
      FrameBuffer.h/.cpp
      PixelComposer.h/.cpp
      ScrollPolicy.h/.cpp            # 滚轮去抖/合并/末尾判定（纯策略）
      HotkeyRules.h/.cpp             # 组合键合法性、占用对照表
    pal\                             # 纯接口头（禁止 OS 类型）
      IScreenCapture.h IMonitorService.h IOverlayWindow.h IRenderer.h
      IHotkeyService.h ITrayService.h IClipboardService.h ISaveDialog.h
      IAutoStartService.h IImageCodec.h IPaths.h IEventLoop.h ILogger.h IWindowHitTest.h
    win\
      app\    main.cpp SingleInstance.cpp AppController.cpp TestChannel.cpp
      shell\  TrayService.cpp TrayMenu.cpp HotkeyService.cpp AutoStartService.cpp ConflictDialog.cpp
      capture\ GdiCapture.cpp CaptureRouter.cpp WindowHitTest.cpp DpiHelper.cpp MonitorManager.cpp
      ui\     OverlayHost.cpp OverlayWindow.cpp FloatBar.cpp DecisionBar.cpp PreviewBar.cpp
              GuideCard.cpp StatePill.cpp Toast.cpp SettingsWindow.cpp D2DRenderer.cpp Icons.cpp
      output\ ClipboardService.cpp SaveService.cpp ImageCodecWic.cpp
      infra\  PathsWin.cpp EventLoopWin.cpp Log.cpp LoggerWin.cpp ConfigStoreWin.cpp ShellOpen.cpp
  3rd\                               # 三方源码，每个库一个 git 子模块（见 .gitmodules）
    spdlog\                          # spdlog v1.17.0，header-only 引入（运行日志，见 T0.9）
  tests\
    TestRunner.h                     # 极简断言/注册/过滤
    core_tests\  main.cpp test_geometry.cpp test_layout.cpp test_filename.cpp
                 test_config.cpp test_stitch.cpp test_scroll_policy.cpp test_path_rules.cpp
                 test_hotkey_rules.cpp test_state_machine.cpp test_tokens.cpp
    e2e\         main.cpp TargetWindow.cpp PipeClient.cpp PixelDiff.cpp
  res\           xcap.ico app.manifest version.rc
  scripts\       build.ps1 test.ps1 e2e.ps1 ci.ps1
  installer\     xcap.iss（可选）
  artifacts\     # 构建产物、截图比对结果（gitignore）
  .worktrees\    # 每个并行任务一个 git worktree（gitignore）
  .githooks\     commit-msg              # 提交信息格式校验（仅本仓库启用）
  .gitmessage-template                   # 提交模板（类型/简述/为什么做/做了什么/验证/任务）
  .gitmessage-init                       # 首次提交的完整文案（按模板填写，入库留档）
  .gitignore
```

> 与技术的差异：去掉 `mac/`、`linux/` 空目录（D13）；增加 `tests/e2e`、`TestChannel`、`ScrollPolicy`、`PathRules`、`HotkeyRules`（把可测逻辑从 win/ 提到 core/，让纯函数测试覆盖）。

### 3.2 CMake 目标

| 目标 | 类型 | 内容 | 说明 |
|---|---|---|---|
| `xcap_core` | STATIC | `src/core/*.cpp` | 只链 `pal` 接口头路径，**不链任何 Win 库** |
| `xcap_win` | STATIC | `src/win/**/*.cpp` | 链 d2d1 dwrite d3d11 dxgi shlwapi shell32 ole32 windowscodecs uxtheme dwmapi |
| `XCap` | WIN32 EXE | `src/win/app/main.cpp` + `xcap_win` | `/MT`，产物 `XCap.exe` |
| `xcap_core_tests` | CONSOLE | `tests/core_tests` + `xcap_core` | 注册到 ctest |
| `xcap_e2e` | CONSOLE | `tests/e2e` + `xcap_win` 的进程管理辅助 | 默认不进 ctest（需交互桌面），由 `scripts/e2e.ps1` 显式跑 |

编译约束：`/MT`(Release) `/MTd`(Debug)、`/W4 /WX`（core 与 tests 开 `/WX`，win 先 `/W4` 不 `/WX` 避免 SDK 告警阻塞）、`/utf-8`、`UNICODE`、`NOMINMAX`、`WIN32_LEAN_AND_MEAN`。
清单：`PerMonitorV2` + `longPathAware` + `gdiScaling=false`（禁止系统替我们缩放，否则像素不保真）。

### 3.3 构建与测试命令

```powershell
# 首次（3rd/ 下是子模块，必须一并拉取）
git clone --recursive <repo>
# 已经 clone 过的仓库补拉子模块
git submodule update --init --recursive
# 构建
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
# 日常
scripts\build.ps1 -Config Debug      # cmake --build build --config Debug -- /m
scripts\test.ps1                     # ctest --test-dir build -C Debug --output-on-failure
scripts\e2e.ps1 -Scenario normal     # 真实进程端到端
```

> **3rd/**：每个三方库是一个 git 子模块（`.gitmodules` 记录上游 URL，父仓库只存提交指针），升级＝切子模块到新 tag 再提交指针。构建时以 header-only 方式引入（`xcap_spdlog`），不编译三方 `src/`，与"免运行库 /MT"约束一致。

`scripts/build.ps1` 末尾打印：退出码、耗时、产物路径；`scripts/test.ps1` 输出通过/失败数与失败用例名（供子代理汇报）。所有脚本用"脚本所在仓库根"定位路径（`git rev-parse --show-toplevel`），保证在 worktree 内同样可用。

### 3.4 Git 工作流（分支 · 提交 · 合并）

**一次性初始化（主代理执行；只改本仓库配置，不动全局）**

```powershell
git init -b main                          # 仓库根＝c:\github\xcap
git config core.hooksPath .githooks       # 仅本仓库启用提交信息校验
git add -A
git commit -F .gitmessage-init            # 首条：需求: 初始化 XCap 工程骨架与 CMake 构建
```

> `.gitmessage-init` 是首条提交的完整正文（按模板四节填写），提交后保留入库，作为"提交规范"的活样例。

- 本机身份已存在（`wangwulin` / `wangwulin@wps.cn`），**禁止修改** `user.name`、`user.email`、`init.defaultBranch` 等全局配置。
- `.gitignore` 必须覆盖：`build/`、`.worktrees/`、`artifacts/`、`.screenshots/`、`.vs/`、`*.user`、`*.log`、`*.tmp`、运行时 `config.json` 等产物；**不得忽略** `docs/` 与 `.trae/`（三份方案文档、原型与本计划全部入库，并按 §2.1 持续同步）。
- 远端：当前无 remote，**不执行 push**；需要推送时等用户明确指令。

**分支模型**

| 分支 | 用途 | 写入者 |
|---|---|---|
| `main` | 唯一主线；任何时刻可构建、测试全绿、可运行 | 主代理（接收合并；共享契约文件的直接提交也落在这里） |
| `feat/<父任务ID>-<slug>` | 需求类父任务（新功能、构建、脚本、文档、基础设施）；分支内逐小任务提交 | 该父任务子代理 |
| `fix/<父任务ID>-<slug>` | 修复类父任务（缺陷、回归、性能不达标） | 该父任务子代理 |
| `qa/phase<N>-<slug>` | 阶段验收产物（比对图、基准数据、兼容清单） | 主代理 |

命名示例：`feat/T0.1-repo-skeleton`、`feat/T1.3-selection-drag`、`fix/T2.3-stitch-offset`。父任务 ID 与 §5 的父任务标题完全一致（大小写敏感）；slug 英文短横线、≤4 词。小任务不单独建分支，只在父任务分支上依次提交。
**分支从"依赖已合并后的 main"拉出**（依赖关系见 §5 与 §7.2），避免一条分支带着未定的接口开工。

**工作区隔离（worktree，给并行子代理）**

```powershell
git worktree add .worktrees/T1.3 -b feat/T1.3-selection-drag main
cmake -S .worktrees/T1.3 -B .worktrees/T1.3/build -G "Visual Studio 18 2026" -A x64
```

- 每个并行任务一个 worktree + 独立 build 目录，杜绝并发子代理互相覆盖源文件与构建产物。
- `.worktrees/` 进 `.gitignore`；任务合并后 `git worktree remove .worktrees/T1.3`。
- 串行任务（前一任务未合并则后一任务不能开工的）不必开 worktree，直接在 `main` 的工作区切分支亦可。

**小任务执行流程（强制，缺一步不算完成）**

1. 父任务开工：主代理建 worktree 与分支 `feat|fix/<父任务ID>-<slug>`（如 `feat/T1.3-selection-drag`）。
2. 子代理按 §5 的小任务字母顺序推进：写测试 → 跑红 → 实现 → 跑绿 → 跑相关 E2E/视觉核对。
3. `git status` 确认无构建产物/临时文件 → 按 §3.4 模板提交（**1 小任务 1 提交**，`任务：` 填小任务 ID，如 `T1.3b`）。
4. 每次提交后分支必须保持"可构建 + 本任务测试绿"；父任务内允许后续小任务尚未开始，但不允许留红。
5. 父任务全部小任务完成：`git rebase main` → 重新构建 + 全量 `ctest` + 相关 E2E；需要修补时追加一个 `fix` 语义的小任务提交（如 `T1.3e`），不修改已提交的历史。
6. 回报：分支名、每个小任务的短哈希列表、测试通过数、遗留问题、与计划的偏差。
7. 主代理检查 `git log --oneline main..<branch>` 与 `git diff --name-only main...<branch>`（只允许该父任务名下文件）→ `git merge --no-ff <branch> -m "合并 <父任务ID>：<简述>"`。
8. 合并后在 `main` 重跑完整门禁；绿则删 worktree 与已合并分支，并回填 §5（**逐小任务** ✅ + 偏差）。

**合并与冲突处理**

- 预防为主：§5 的"产出文件"即所有权边界；**共享文件只由主代理改**——`CMakeLists.txt`、`src/core/session.h`、`src/core/DesignTokens.h`、`src/win/ui/Icons.cpp`、`src/win/app/AppController.cpp`、`.githooks/*`、根 `scripts/*`。
- 父任务确需改共享文件：主代理先在 `main` 单独提交（`需求: 调整 <文件> 以支持 <父任务ID>`），再让任务分支 `rebase main`；禁止在分支里私改。
- 仍冲突：由**该任务子代理**在自己的 rebase 中解决，解决后必须重跑本任务全部测试；主代理只在"语义冲突"（两边都合理但需重新设计）时介入，介入方式是回退分支、把结论写入契约、重新派单。
- 禁止：`git merge -X ours/theirs` 掩盖冲突、`--no-verify` 跳过钩子、`git reset --hard` 覆盖主线、对已合并历史做 rebase。
- 合并后 `main` 若变红：立即 `git revert -m 1 <merge-commit>` 回滚该合并（保留历史），把问题退回子代理，用 `fix/<父任务ID>-<slug>` 修复。

**提交规范（统一模板 `.gitmessage-template`）**

```
<类型>: <简述>

为什么做：
<1–3 句，用户视角，说清现象与影响>

做了什么：
- <用户可见的变化 1>
- <用户可见的变化 2>

验证：
- <真实执行过的命令> → <真实结果>

同步文档：<无；或 PRD §x、技术方案 §y、本计划 §z + 登记编号 C-xx>
任务：<小任务 ID>
```

| 字段 | 要求 |
|---|---|
| 类型 | **只能是 `需求` 或 `修复`**。新功能/改进/构建/脚本/文档一律 `需求`；缺陷/回归/性能不达标一律 `修复`。不引入 `chore`/`docs`/`refactor` 等第三类 |
| 简述 | ≤50 字，动词开头，不用内部代号；不看代码也能懂 |
| 为什么做 | 通俗中文：写"用户在什么场景遇到什么问题、现在怎么解决"，禁止"重构了 XX 模块"式表述 |
| 做了什么 | 2–5 条，按用户可见行为写，不逐文件罗列 |
| 验证 | 必须写真实跑过的命令与结果（如 `scripts\test.ps1 → 42/42 通过`），禁止"已验证"这类空话 |
| 任务 | 对应 §5 的**小任务 ID**（如 `T1.3b`），用于回溯验收记录 |
| 同步文档 | 无偏差写"无"；有偏差写文件与章节 + §2.1 登记编号（如 `PRD §13.1 / C-01`）；文档改动本身作为独立提交 |

示例（需求）：

```
需求: 支持拖拽框选并实时显示截图尺寸

为什么做：
用户框出的区域就是要发出去的图，但过去看不到这块到底多大，粘到文档里常常尺寸不对。

做了什么：
- 按住左键进入框选，遮罩加深、顶部悬浮条隐藏
- 选区上方显示「宽 × 高」物理像素标签，随鼠标实时更新
- 松手小于 4px 视为误触，静默回到遮罩态，不弹提示

验证：
- scripts\build.ps1 -Config Debug → 成功
- scripts\test.ps1 → 38/38 通过
- scripts\e2e.ps1 -Scenario rect-drag → E2E-03、E2E-04 通过

同步文档：无
任务：T1.3c
```

示例（修复）：

```
修复: 修正 150% 缩放下尺寸标签偏左 2px

为什么做：
高分屏下标签没贴住选区左上角，看起来像错位。

做了什么：
- 标签定位改为实测文本宽度，按物理像素取整后再换算 DIP
- 补 150% / 200% 两个回归用例

验证：
- scripts\test.ps1 → 41/41 通过

任务：T1.5b
```

**提交信息校验钩子（`.githooks/commit-msg`）**

- 首行须匹配 `^(需求|修复): .{1,50}$`（统一英文冒号）。
- 正文须含四节：`为什么做：`、`做了什么：`、`验证：`、`任务：`；`同步文档：` 为可选项（有偏差时必填，内容见 §2.1）。
- 不满足 → 打印模板与失败原因并 `exit 1`，提交被拒；由 Git for Windows 自带 `sh` 执行，不依赖 WSL。

**标签与历史**

- 阶段合并完成打轻量标签：`phase0-base`、`phase1-normal-shot`、`phase2-shell`、`phase3-long-shot`、`phase4-rc`（标签名对应 §5 的阶段顺序：Phase 2＝外壳、Phase 3＝长截图）。
- `main` 只允许"绿"提交进入；回滚用 `revert`，不改写已合并历史。

---

## 4. 模块划分与接口契约

### 4.1 core 关键类型（先落地契约，再并行实现）

```cpp
// core/geometry.h —— 物理像素虚拟桌面坐标（D5）
struct Point { int x = 0, y = 0; };
struct Size  { int w = 0, h = 0; };
struct Rect  {
  int x = 0, y = 0, w = 0, h = 0;
  static Rect FromPoints(Point a, Point b);      // 反向拖拽自动归一
  bool  Empty() const;                            // w<=0 || h<=0
  Rect  Intersect(const Rect&) const;
  Rect  Union(const Rect&) const;                 // 空矩形视为单位元
  bool  Contains(Point) const;
  int   Right() const; int Bottom() const;
};

// core/DesignTokens.h —— 全部来自原型，DIP 单位
namespace tok {
  constexpr uint32_t kAccent       = 0x2F6BF6;
  constexpr float kDimAlpha        = 0.54f;   // 拖拽态 0.62
  constexpr float kDecisionH       = 44.f;
  constexpr float kDecisionGap     = 8.f;
  constexpr float kDecisionInset   = 10.f;
  constexpr float kSafe            = 4.f;
  constexpr float kPreviewW        = 68.f;
  constexpr float kPreviewGap      = 8.f;
  constexpr float kPreviewSafe     = 8.f;
  constexpr float kPreviewHead     = 36.f;
  constexpr float kPreviewBase     = 90.f;
  constexpr float kPreviewPerFrame = 16.f;
  constexpr float kFloatBarH       = 40.f;
  constexpr float kSizeTagH        = 24.f;
  constexpr float kMenuW           = 226.f;
  constexpr float kMenuItemH       = 36.f;
  constexpr float kSettingsW       = 620.f;
  constexpr float kToastMinW       = 268.f;
  /* …颜色/字号/圆角/动效时长全套，见原型 L13-L43、L1459-L1479 */
}

// core/session.h
enum class SessionState { Idle, Overlay, HoverSelect, Selecting, Decision,
                          ScrollSelect, CapLong, Scrolling };
struct MonitorInfo { Rect physicalBounds; Rect physicalWork; float scale; int id; bool primary; };
struct Session {
  SessionState state = SessionState::Idle;
  Rect selectionPhysical;                 // 物理虚拟桌面坐标
  int   anchorMonitorId = -1;             // 交集面积最大屏（并列取起始屏）
  BitmapPtr singleShot;                   // 普通截图产物
  std::unique_ptr<ScrollSession> scroll;  // 长截图任务（续拼载体）
  bool  guideShownOnce = false;
};

// core/LayoutArbiter.h —— 纯函数，输入锚定屏 DIP 几何 + 实测控件尺寸
struct LayoutInput {
  RectD  sel;            // 锚定屏 DIP 内的选区矩形
  RectD  workArea;       // 锚定屏工作区（DIP，已扣任务栏）
  SizeD  decisionBar;    // 实测（随"长截图中"标识变化）
  SizeD  preview;        // 实测（随帧数变化）
  SizeD  sizeTag;
  SizeD  statePill;
  bool   longMode = false;
};
struct LayoutOutput {
  PointD decisionPos;  enum class DBPlace { Below, Above, Inside } dbPlace;
  PointD previewPos;   enum class PVPlace { Right, Left, Inside, Mini } pvPlace;
  PointD pillPos;  PointD sizeTagPos;
};
LayoutOutput Solve(const LayoutInput&);   // 严格降级顺序，见原型 L1877-L1994
```

### 4.2 状态机契约（表驱动，UI 无状态）

| 当前态 | 事件 | 目标态 | 副作用 |
|---|---|---|---|
| Idle | 热键/托盘/菜单 | Overlay | 抓快照、建/显示各屏遮罩、显示悬浮条 |
| Overlay | 鼠标移动 | HoverSelect | 窗口命中 → 高亮框 + 尺寸标签 |
| Overlay/HoverSelect | 左键按下 | Selecting | 遮罩加深、悬浮条隐藏、起始屏 SetCapture |
| Selecting | 松开（≥4px） | Decision | 合成单图、标注锚定屏、仲裁决策条 |
| Selecting | 松开（<4px） | Overlay | **静默**，不提示 |
| Overlay/HoverSelect | 左键单击（未拖动） | Decision | 按悬停窗口矩形生成选区 |
| Overlay | 点「长截图」/托盘长截图 | ScrollSelect | 悬浮条"长截图"置选中 |
| ScrollSelect | 松开/单击 | CapLong | 保留选区，建 ScrollSession |
| Decision | 点「长截图」 | CapLong | 沿用选区（同选区存在缓存则恢复） |
| CapLong/Scrolling | 滚轮 | Scrolling | 去抖抓帧、拼接、更新预览与尺寸 |
| CapLong/Scrolling | 点「普通截图」 | Decision | 选区不变，缓存保留 |
| Decision/CapLong/Scrolling | Enter | Idle | 等价「确认」：写剪贴板 + Toast |
| 任意截图态 | Esc/右键/取消 | Idle | 静默隐回托盘、释放资源、删临时帧 |
| Overlay/HoverSelect/Selecting | Enter | 不变 | **无效**（不退出不确认） |

### 4.3 四个"必须纯函数"的模块（并行开发与 CI 的支点）

`LayoutArbiter`、`FileNameGenerator`、`StitchEngine`、`ScrollPolicy` —— 全部无窗口、无 OS 调用、输入输出均为值类型，因此可穷举矩阵断言，也可在子代理间并行开发而互不阻塞。

---

## 5. 分阶段任务分解

> **提交粒度＝小任务**。每个小任务必须满足：① 可独立构建；② 先写测试并看到红；③ 自测全绿；④ **一次提交**（模板见 §3.4）；⑤ 改动量 ≤3 个源文件或 ≤300 行，超过就继续拆。
> **父任务＝一个分支 + 一次 `--no-ff` 合并**；分支内小任务按下表字母顺序依次提交，父任务门禁通过后整体合并回 `main`。
> 表中"提交主题"是**约定的提交首行**，执行时照抄（措辞可微调，语义不可变），正文按模板补四节；`任务：` 字段填小任务 ID（如 `T1.3b`）。
> 同父任务内默认按字母顺序推进；跨父任务依赖见 §7.2。
> 规模：**46 个父任务 / 160 个小任务**（Phase 0 共 35、Phase 1 共 56、Phase 2 共 25、Phase 3 共 28、Phase 4 共 16），每个小任务对应一次提交。
> **阶段顺序（2026-11-30 调整，用户要求）**：Phase 2＝外壳与配置（托盘菜单、设置页等，任务 ID 前缀 `T3.x`），Phase 3＝长截图（放最后实现，任务 ID 前缀 `T2.x`）。任务 ID 沿用模块分组、不重编号，以保证 §2.1 偏差、§7.2 波次、§8 验收映射里已有的引用全部有效；读表时以本章的章节顺序为准。

### Phase 0 · 基座（目标：能构建、能测、能起托盘、能注册热键）

> **Phase 0 完成情况（2026-11-30）**：T0.1–T0.8 全部小任务 ✅ 完成并按 §3.4 逐小任务提交、按父任务 `--no-ff` 合并回 `main`。门禁：`scripts\test.ps1` → 144/144 通过；`scripts\e2e.ps1` 三个场景（target-window 6、app-smoke 23、pixel-diff 8）全通过；标签 `phase0-base`。
>
> 落地时的结构性补充（不改变契约语义，仅补齐实现所需文件）：
> - `src/core/Utf8.h`：按字符计数的截断工具（前缀 20 字符限制需要，`ConfigModel` 与 `FileNameGenerator` 共用）。
> - `src/win/app/AppMessages.h`、`src/win/app/ResourceIds.h`：窗口类名/自定义消息/图标 ID 常量，供 E2E 与组件测试定位。
> - 组件层测试与纯函数测试同二进制（`xcap_core_tests` 链接 `xcap_win`），对应 §6.2 的 L2「同 exe 内组件用例」。
> - 快捷键字符串解析（`Ctrl+Shift+A` → 修饰键+虚拟键）推迟到 T3.3a `HotkeyRules` 实现；T0.7d 只提供修饰键+虚拟键的注册接口，避免两处解析逻辑。
> - T0.7 的 E2E 断言以组件用例 + `app-smoke` 场景覆盖（真实进程、真实托盘、真实热键注册），`E2E-01` 的完整时延断言留到 T1.1/T4.1。

**T0.1 仓库骨架与构建｜分支 `main`（首个提交直接落主线，此后才有分支）**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T0.1a | 目录骨架 + `.gitignore` + 根 `CMakeLists.txt`（core / pal / win / tests 四目标可配置，先放空源文件） | `cmake -S . -B build` 配置成功；`cmake --build build --config Debug` 成功 | `需求: 初始化 XCap 工程骨架与 CMake 构建` |
| T0.1b | `tests/TestRunner.h`（TEST/EXPECT/ASSERT/过滤）+ `tests/core_tests/main.cpp` + ctest 注册 | smoke 用例 `1+1==2` 通过；故意把期望改错时 `ctest` 变红（证明测试真实生效） | `需求: 接入可离线运行的极简单元测试框架` |
| T0.1c | `scripts/build.ps1`、`scripts/test.ps1`（仓库根定位、参数、摘要输出） | 干净目录可跑；失败时退出码非 0；输出 `通过/失败` 计数 | `需求: 增加一键构建与测试脚本` |
| T0.1d | `res/app.manifest`（PerMonitorV2 + longPathAware + gdiScaling=false）、`res/version.rc`、`res/xcap.ico`、`cmake/resources.cmake` | 产物清单含 `PerMonitorV2` 与 `gdiScaling=false`（`mt.exe -inputresource` 或读取资源断言）；图标资源存在 | `需求: 配置高分屏感知清单与应用图标` |
| T0.1e | `.gitmessage-template`、`.gitmessage-init`、`.githooks/commit-msg`，并 `git config core.hooksPath .githooks` | 用 `chore: xx` 试提交被拒；用合规消息试提交通过（随后 `git reset --soft` 撤回试提交） | `需求: 建立提交模板与提交信息校验钩子` |

**T0.2 core 基础类型｜分支 `feat/T0.2-core-types`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T0.2a | `core/geometry.h/.cpp`：Point/Size/Rect 定义、`FromPoints`、归一、Right/Bottom | 反向拖拽四点序结果一致；单点矩形 w/h=0；超大坐标（±1e6）不溢出 | `需求: 实现矩形基础类型与反向拖拽归一` |
| T0.2b | 同文件：`Intersect`/`Union`/`Contains`/`Area`/`Empty` | 无交集返回空；空矩形与任意矩形并集＝后者；边界点包含判定；零面积 area | `需求: 实现矩形相交并集与包含判定` |
| T0.2c | `core/result.h`：`Result<T>`、`ErrorCode` 枚举、`Ok/Err` 工厂 | 成功/失败携带值；`ErrorCode` 覆盖剪贴板/保存/捕获/配置/热键五类 | `需求: 定义统一结果类型与错误码` |
| T0.2d | `core/event.h`：按键/鼠标/滚轮事件结构与构造辅助 | 修饰键组合解析；滚轮 delta 合并；事件类型完整 | `需求: 定义平台无关的输入事件结构` |

**T0.3 设计令牌｜分支 `feat/T0.3-design-tokens`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T0.3a | `core/DesignTokens.h`：Color 结构（BGRA/A8R8G8B8）+ 品牌/中性/语义色 | 关键色值逐一断言（`#2F6BF6`、`#0E1421` 等）；通道顺序正确 | `需求: 落地原型色彩令牌` |
| T0.3b | 同文件：间距/圆角/字号/控件尺寸常量（8/10/44/68/226/620/268…） | 逐项断言数值与原型一致（对照 §1.2 表） | `需求: 落地原型尺寸与字阶令牌` |
| T0.3c | 同文件：动效时长/曲线枚举 + `Dip(x)`/`Scale(x, dpi)` 辅助 | 100%/150%/200% 换算；取整规则（四舍五入到物理像素） | `需求: 增加动效常量与 DIP 换算工具` |

**T0.4 配置模型与存储｜分支 `feat/T0.4-config`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T0.4a | `core/Json.h/.cpp`：极简 JSON 读写（对象/数组/字符串/数字/布尔、容错、UTF-8） | 往返一致；非法 JSON 返回错误不崩；中文/转义/嵌套 | `需求: 实现无依赖的极简 JSON 读写` |
| T0.4b | `core/ConfigModel.h/.cpp`：schema（5 项 + lastSaveDir）、默认值、校验与回退 | 默认值；非法格式/后缀回退；前缀超长/非法字符处理；未知字段忽略 | `需求: 定义配置模型与默认值校验` |
| T0.4c | `win/infra/ConfigStoreWin.cpp`：读/写/临时文件+`MoveFileEx` 原子替换/损坏回退 | 往返读写；写一半损坏后读回默认且旧文件不丢；只读目录写入失败不改坏原文件 | `需求: 配置文件原子写入与损坏回退` |
| T0.4d | `win/infra/PathsWin.cpp`：`%AppData%\XCap`、临时目录、Pictures 已知文件夹 | 目录不存在时创建；路径为本地绝对路径；Unicode 用户名 | `需求: 提供配置与图片目录解析` |

**T0.5 文件名规则｜分支 `feat/T0.5-filename`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T0.5a | `core/FileNameGenerator.*`：日期后缀（注入时钟）+ 扩展名 | 固定时间戳输出 `截图_20260101_120000`；png/jpg 扩展名 | `需求: 实现日期后缀文件名生成` |
| T0.5b | 同文件：数字自增扫描（当前目录、忽略大小写、4 位补零） | 空目录→0001；已有 0009→0010；9999→回退日期；目录不可读→0001 | `需求: 实现数字自增后缀与序号扫描` |
| T0.5c | 同文件：前缀清洗（≤20 字符、9 个非法字符、空回退「截图」） | 中文/空格保留；非法字符拒绝或剥离；超长截断；空回退 | `需求: 校验并清洗文件名前缀` |

**T0.6 路径安全规则｜分支 `feat/T0.6-path-rules`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T0.6a | `core/PathRules.*`：`IsSafeLocalAbsolutePath` | `\\host\share`、`\\?\UNC\`、`..\..`、相对、`C:`、空、`C:\` 正常路径 → 逐例判定 | `需求: 实现本地路径安全校验` |
| T0.6b | 同文件：默认截图目录 `Pictures\Screenshots` 解析与"不存在则创建"策略 | 默认目录正确；自定义目录校验；创建失败回退 Pictures | `需求: 定义默认截图目录解析规则` |

**T0.7 应用外壳｜分支 `feat/T0.7-app-shell`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T0.7a | `win/app/SingleInstance.cpp`：命名 Mutex + 唤醒已有实例 | E2E：二次启动退出码 0、原进程存活 | `需求: 实现单实例运行与重复启动唤醒` |
| T0.7b | `win/app/AppController.cpp`、`EventLoopWin.cpp`：消息循环与生命周期 | E2E：启动常驻无主窗口；退出释放资源、进程结束 | `需求: 建立应用消息循环与生命周期` |
| T0.7c | `win/shell/TrayService.cpp`：Shell_NotifyIcon 添加/删除 + TaskbarCreated 恢复 | E2E：托盘存在；模拟广播后图标恢复（管道触发） | `需求: 加入系统托盘图标与重启恢复` |
| T0.7d | `win/shell/HotkeyService.cpp`：RegisterHotKey/Unregister + 失败返回 | E2E：注册成功触发回调；占用时返回 Conflict；退出后按键释放 | `需求: 实现全局快捷键注册与冲突返回` |
| T0.7e | 占位遮罩窗（黑色 50% 全屏）+ Esc 退出 | E2E：热键→占位窗出现；Esc→回待机（T1.1 将替换为真实遮罩） | `需求: 加入占位遮罩用于外壳联调` |

**T0.8 E2E 骨架与测试缝｜分支 `feat/T0.8-e2e-harness`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T0.8a | `win/app/TestChannel.cpp`：命名管道 + 命令协议（`ping`/`state`/`quit`） | E2E：`ping` 收到 `pong`；`state` 返回 Idle；`--test-mode` 外不监听 | `需求: 提供仅测试模式可用的控制通道` |
| T0.8b | `tests/e2e/TargetWindow.cpp`：确定性内容 + 滚轮滚动 + 上报滚动偏移 | E2E：窗口创建可见；滚轮后偏移变化并可查询 | `需求: 实现可自动化的目标窗口` |
| T0.8c | `tests/e2e/PipeClient.cpp` + `scripts/e2e.ps1` 场景框架 | 连续跑 3 次无残留进程；失败场景返回非 0 | `需求: 搭建端到端测试驱动与脚本` |
| T0.8d | `tests/e2e/PixelDiff.cpp`：BGRA 直比、差异图输出、剪贴板读取辅助 | 相同图 0 差异；改 1 像素能被检出；能读 CF_DIBV5 尺寸 | `需求: 增加像素比对与剪贴板读取工具` |
| T0.8e | `tests/e2e/main.cpp` 内存稳定性场景轮次抽成 `kLoopIterations`（默认 5，发版前改回 100） | 断言全部按常量计算（比例阈值、末轮采样）；单场景约 1.4s、全量 E2E 约 9s | `需求: 缩短 E2E 轮次以加快调试` |

> **为什么要可调而不是直接砍到 5 轮**：5 轮能在提交前快速发现"每轮泄漏一点"的显性问题（每轮都会抓一块整屏快照），而 100 轮才能暴露缓慢增长的隐性问题。默认值按"开发调试快"取 5，发版前把 `kLoopIterations` 改回 100 跑一次完整回归——阈值与采样点都按常量推导，改数字即可，不需要改断言。

### 基座补充 · 运行日志（T0.9，2026-11-30 追加）

> 验收与排查需要"出问题时有据可查"。本节为 Phase 1 之后追加的基座任务，不改变任何用户可见行为。

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T0.9a | `3rd/spdlog`（git 子模块，v1.17.0）+ `CMakeLists.txt` 的 `xcap_spdlog` INTERFACE 目标（SYSTEM 包含、SPDLOG_HEADER_ONLY） | `cmake --build` 全绿；`git submodule status` 显示 `3rd/spdlog (v1.17.0)` | `需求: 引入 spdlog 子模块并接入构建` |
| T0.9b | `core/LogFile.h/.cpp`（`MakeLogFileName`）+ `infra/PathsWin` 的 `EnsureLogsDirectory()` | 文件名＝`xcap-YYYYMMDD-HHMMSS-p<pid>.log`；同日不同 pid / 同 pid 不同秒都不重名；日志目录在 `%LocalAppData%\XCap\logs` 且可创建 | `需求: 规范运行日志的目录与文件命名` |
| T0.9c | `infra/Log.h`（单头：初始化/关闭/路径/`ToUtf8`）+ `Log.cpp`（文件 sink、级别、flush、错误回调）+ `main.cpp` 接入 | 文件真的写出来且含 info/warning/error 标签与中文；重复初始化不产生第二个文件；目录不可用时返回 false 且打日志不崩 | `需求: 提供统一日志头并接入进程启停` |
| T0.9d | 现有代码关键/异常分支埋点：启动与外壳、遮罩与命中、抓屏、剪贴板、另存为、配置、托盘、消息循环 | 单测/E2E 全绿；E2E 跑完能在日志里看到启动、唤起命中、选中、决策、退出；逐帧路径无日志 | `需求: 关键与异常分支补齐运行日志` |

### Phase 1 · 普通截图闭环（目标：唤起→选中/框选→决策→复制/保存→Toast 真实可用）

> **Phase 1 完成情况（2026-11-30）**：T1.1–T1.11 全部父任务与小任务 ✅ 完成并按 §3.4 逐小任务提交、按父任务 `--no-ff` 合并回 `main`。门禁：`scripts\test.ps1` → **349/349 通过**；`scripts\e2e.ps1` → **93/93 通过**（场景 target-window / app-smoke / pixel-diff / capture / overlay-dim / overlay-chrome / overlay-hover / overlay-loop / overlay-copy）；标签 `phase1-normal-shot`。
>
> 交付的可用闭环（真机已验证）：`Ctrl+Shift+A` 唤起 → 悬停窗口高亮（16ms 节流）→ 单击或拖拽框选（<4px 静默回退、越界裁剪、跨屏连续）→ 决策条（三档自适应 + 悬停气泡）→ Enter 复制（剪贴板 320×240 与选区一致）/ Ctrl+S 另存为 / Esc 取消 → 右下角 Toast 反馈；连续 100 次复制会话工作集增长 264KB、GDI/USER/句柄零波动。
>
> 落地时的结构性补充（不改变契约语义）：
> - `core/SessionController.*` + `StateMachine.cpp`：§4.2 迁移表 27 条 + 按键门控；`AppController` 把遮罩事件全部喂给状态机，`state` 命令输出真实会话状态。
> - `win/ui/Icons.*`：24 网格图标用 PathGeometry + Widen + FillGeometry（绕开 DC 渲染目标不落描边的问题）。
> - `win/ui/DecisionBar.*`、`win/ui/Toast.*`、`win/output/SaveService.*`：决策条、结果提示、另存为（默认名/目录记忆/原子写）。
> - 测试缝：`OverlayHost::SetHitTest` 注入命中、`FloatBar/DecisionBar/Toast` 的 `surfaceBitsForTest` 像素回读、测试通道 `activate/drag/key/hover/state` 命令（仅 `--test-mode`）。
> - 偏差登记：C-11–C-20（详见 §2.1）。Phase 1 收尾时已全部同步完毕（C-01–C-03、C-05–C-09 → `2e86030`；C-11–C-20 → `aa8ba20`），表中不再有"待同步"。

**T1.1 显示器/DPI + 快照遮罩 + 抓屏｜分支 `feat/T1.1-overlay-capture`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.1a | `win/capture/MonitorManager.*`、`DpiHelper.*`：枚举显示器/工作区/scale、物理↔DIP 换算 | 注入式几何：1.25/1.5/2 缩放、负坐标副屏、主屏非原点；换算往返误差 0；锚定屏＝交集最大（并列取起始） | `需求: 实现显示器枚举与 DPI 坐标换算` |
| T1.1b | `win/capture/GdiCapture.cpp`、`CaptureRouter.cpp`：整屏 BitBlt(CAPTUREBLT) | E2E：抓屏尺寸＝物理分辨率；与目标窗内容逐像素一致；单帧打印耗时 ≤60ms | `需求: 接入 GDI 屏幕捕获并测量单帧耗时` |
| T1.1c | `win/ui/OverlayHost.*`、`OverlayWindow.*`：每屏一窗、创建/销毁/显示/隐藏、热插拔重建 | E2E：遮罩窗数＝屏数；唤起 ≤300ms 可见；退出后窗口销毁、句柄回落 | `需求: 为每块显示器创建遮罩窗口` |
| T1.1d | `win/ui/D2DRenderer.cpp`：快照绘制 + 四向压暗 + 选区处 1:1 | 像素取样：选区外亮度降幅符合 0.54 遮罩；选区内与桌面快照 0 差异 | `需求: 遮罩上绘制桌面快照并挖出选区` |
| T1.1e | `win/ui/FloatBar.cpp` 静态骨架（热键文案 + 截图/长截图两键，先只显示） | 截图比对：top 16、水平居中、高 40、圆角 12；文案与原型一致 | `需求: 加入顶部悬浮条骨架` |

**T1.2 窗口命中｜分支 `feat/T1.2-window-hit-test`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.2a | `core/WindowCandidates.h`：候选过滤纯函数（Z 序、排除自身/不可见/最小化/cloaked/透明层） | ≥15 断言：每类排除命中；Z 序取最上；空列表返回空；点不在矩形内不命中 | `需求: 实现窗口候选过滤规则` |
| T1.2b | `win/capture/WindowHitTest.cpp`：EnumWindows + `DWMWA_EXTENDED_FRAME_BOUNDS` + 桌面回退 | E2E：悬停目标窗→矩形与 DWM 矩形 ±1px；空白处→虚拟桌面 | `需求: 接入窗口枚举与 DWM 扩展边框` |
| T1.2c | 接线悬停：`OverlayHost` 重算（16ms 节流）+ 高亮框绘制 | E2E：移动鼠标高亮框跟随；重算耗时 ≤16ms（管道上报） | `需求: 悬停即高亮目标窗口` |
| T1.2d | 悬停态尺寸标签渲染与跟随（物理像素数值） | 截图比对：标签在选区上方 6px、格式 `宽 × 高`、等宽数字 | `需求: 悬停时显示选区尺寸标签` |

**T1.3 框选交互｜分支 `feat/T1.3-selection-drag`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.3a | `OverlayHost` 拖拽路径：按下/移动/松开、起始屏 `SetCapture`、虚拟桌面坐标 | 单测：FromPoints 归一；E2E：SendInput 拖拽→`state=Decision` | `需求: 支持按住左键拖拽框选` |
| T1.3b | 同文件：<4px 误触判定、越界裁剪、<4px 静默回退 | 单测阈值 3/4/5px；E2E：2px 拖拽回 Overlay 且无 Toast | `需求: 处理误触与越界拖拽` |
| T1.3c | 拖拽视觉：遮罩加深至 0.62、悬浮条隐藏、尺寸标签实时跟随 | 像素取样遮罩 alpha；E2E 拖拽中标签数值递增；截图比对悬浮条不可见 | `需求: 框选过程中更新遮罩与尺寸标签` |
| T1.3d | 跨屏拖拽：起始屏接管、坐标连续、锚定屏切换 | 注入双屏几何单测；真机单屏验证不回归；跨屏真机列入 T4.4 清单 | `需求: 支持跨显示器连续拖拽框选` |

**T1.4 布局仲裁｜分支 `feat/T1.4-layout-arbiter`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.4a | `core/LayoutArbiter.*`：决策条 Below→Above→Inside 三档 + 水平 clamp | 每档边界值（恰好放下/差 1px）；左右不越界；右对齐选区 | `需求: 实现决策条三档自适应定位` |
| T1.4b | 同文件：尺寸标签定位（上方 6px，整屏时移入内部） | 贴顶时移到内部；整屏时内缩 + 左移 76；不越界 | `需求: 实现尺寸标签避让定位` |
| T1.4c | 同文件：预览条 Right→Left→Inside→Mini 四档 + 高度公式 | 每档判定；高度 `90+f×16` 且不超采集区高；Mini 触发条件 | `需求: 实现预览条四档定位与高度规则` |
| T1.4d | 同文件：仲裁优先级（决策条 > 胶囊 > 预览条）+ golden 矩阵 | ≥200 组合：不裁切、不压任务栏、互不重叠；golden 与原型逐例一致 | `需求: 完成浮层仲裁优先级与矩阵回归` |

**T1.5 决策条｜分支 `feat/T1.5-decision-bar`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.5a | `win/ui/Icons.cpp`：24 网格图标路径（长截图/保存/取消/确认/截图/长截图） | 每个图标可渲染且包围盒在 24 网格内；截图与原型叠加差可接受 | `需求: 绘制决策条与悬浮条图标` |
| T1.5b | `win/ui/DecisionBar.cpp`：尺寸元信息/分隔线/4 键/主键实心蓝/圆角 12/高 44 | 实测宽高与原型 100%/150% 对照；主键宽 38；图标 18 | `需求: 实现决策条渲染` |
| T1.5c | 同文件：命中区、hover 高亮、气泡（名称 + 快捷键）、条在上方时气泡翻转 | 单测命中区；截图比对三处气泡位置；hover 态高亮 | `需求: 增加决策条悬停提示与命中区` |
| T1.5d | 同文件 + `SessionController`：Enter/Ctrl+S/Esc 路由与四键动作接线 | 单测键位映射；E2E：各键行为正确（复制/保存/取消/进长截图） | `需求: 接通决策条键盘与按钮动作` |

**T1.6 像素合成｜分支 `feat/T1.6-pixel-composer`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.6a | `core/PixelComposer.*`：单屏裁剪（物理像素，无缩放） | 合成图尺寸＝选区物理尺寸；逐像素等于源切片 | `需求: 实现单屏选区裁剪合成` |
| T1.6b | 同文件：跨屏拼合（各屏 scale/偏移不同） | 双帧不同 scale：偏移正确、缝处无重复/缺行；无插值断言 | `需求: 实现跨屏物理像素拼合` |
| T1.6c | 同文件：空交集/负坐标/越界 | 空交集返回错误码；负原点正确换算；越界裁剪 | `需求: 处理合成边界与异常输入` |

**T1.7 剪贴板｜分支 `feat/T1.7-clipboard`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.7a | `win/output/ClipboardService.cpp`：CF_DIBV5 构造（头/stride/alpha） | 头字段与 stride 正确；alpha 通道保留；尺寸与像素一致 | `需求: 以 CF_DIBV5 写入剪贴板` |
| T1.7b | `win/output/ImageCodecWic.cpp`：PNG 编码 + 后台线程完成后一次提交 | PNG 可被 WIC 解码回原图；4K 编码 <500ms；不长时间占用剪贴板锁 | `需求: 增加 PNG 剪贴板格式与后台编码` |
| T1.7c | 同文件：占用重试 2×100ms + 失败错误码 | 注入失败 0/1/2/3 次：≤2 次重试成功，3 次返回 Failure；不阻塞 UI | `需求: 实现剪贴板占用重试与失败返回` |

**T1.8 另存为｜分支 `feat/T1.8-save-dialog`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.8a | `win/output/SaveService.cpp`：默认名（FileNameGenerator）+ 默认目录 + lastSaveDir 读取 | 默认名规则；目录为空→Pictures\Screenshots；失效目录→回退默认 | `需求: 生成默认文件名与初始目录` |
| T1.8b | 同文件：`IFileSaveDialog` 封装 + 类型/扩展名联动 | 切换 JPG 扩展名联动；取消返回 Cancel；test-mode 预置路径跳过对话框 | `需求: 接入系统另存为对话框` |
| T1.8c | 同文件：临时文件 + `MoveFileEx` 原子写、失败提示、记忆目录落盘 | 成功文件可解码；失败无 0KB 残留；lastSaveDir 更新并跨进程保持 | `需求: 实现原子保存与目录记忆` |

**T1.9 Toast｜分支 `feat/T1.9-toast`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.9a | `win/ui/Toast.cpp`：右下 16/52、最小宽 268、图标/标题/副文、2px 进度条 | 截图比对位置与尺寸；成功/失败两套图标；最多两行 | `需求: 实现右下角结果轻提示` |
| T1.9b | 同文件：3s 计时（可注入时钟）、新提示替换旧提示、无按钮不悬停暂停 | 注入时钟：3s 到点消失；连续两次提示只留一条 | `需求: 实现提示自动消失与替换` |

**T1.10 会话状态机整合｜分支 `feat/T1.10-session-integration`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.10a | `core/SessionController.*`、`StateMachine.cpp`：表驱动 + `Dispatch` | 迁移表逐项（含非法事件保持原态） | `需求: 实现会话状态机表驱动迁移` |
| T1.10b | 同文件：按键语义门控（Enter 仅在决策/长截图有效） | 全状态×Enter/Esc/右键断言；Overlay/Selecting 下 Enter 不改状态 | `需求: 实现按键语义按状态门控` |
| T1.10c | 同文件：会话结束释放位图/临时帧/重置字段 | 结束态断言无残留（singleShot 空、scroll 空、Toast 空） | `需求: 会话结束时释放截图资源` |
| T1.10d | `tests/e2e`：100 次复制会话循环 + 内存采样 | 工作集增长 ≤5MB；句柄波动 ≤50 | `需求: 增加连续截图内存稳定性测试` |

**T1.11 P01–P04 视觉对齐｜分支 `feat/T1.11-visual-p01-p04`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.11a | 校准 P01/P02：遮罩色、描边/角标、悬浮条、悬停高亮与标签 | 20 项核对表前 8 项；几何差 ≤1px；文案逐字一致 | `需求: 校准截图主界面与窗口选中视觉` |
| T1.11b | 校准 P03/P04：拖拽态遮罩、决策条、气泡、尺寸元信息 | 核对表 9–16 项；三档位置截图各一张 | `需求: 校准框选态与决策态视觉` |
| T1.11c | 差异清单逐条修复并复检 | 差异清单清零（或标注"接受"并写明理由） | `需求: 修复原型视觉差异并复检` |

### 验收修复（第 2 轮，2026-11-30 追加）｜分支 `fix/T1.12-acceptance-round2`

> 来源：`xcap验收.xlsx` 的三个问题（框选蓝阴影、顶部悬浮栏缺失、首次启动直接唤起）。每项独立提交、按父任务 `--no-ff` 合并。

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.12a | `win/ui/OverlayWindow.cpp` 去掉外侧光晕/蓝辉；`core/DesignTokens.h` 删除 `kOutlineGlow/kOutlineHalo` | `visual_p01_outline_has_no_glow`：描边外 2 DIP 与 28 DIP 像素一致且 B-R<20；描边仍为品牌蓝 | `修复: 去掉选区描边外侧的蓝色阴影` |
| T1.12b | `FloatBar/DecisionBar/Toast::Show` 结尾 `SetWindowPos(HWND_TOPMOST, SWP_NOACTIVATE)` | E2E `overlay-invoke`：EnumWindows 里 FloatBar/DecisionBar 的 Z 序号小于 Overlay | `修复: 悬浮条与决策条被遮罩盖住` |
| T1.12c | `core/StartupPolicy.*` + `AppController::Initialize` 首次启动判定与自动唤起 | 单测四组（首次/已配置/热键冲突/测试模式）；真机首次启动日志出现"首次启动：直接进入截图遮罩"，第二次启动仅托盘 | `需求: 首次启动直接进入截图遮罩` |

### 验收修复（第 3 轮，2026-11-30 追加）｜分支 `fix/T1.12-acceptance-round3`

> 来源：`xcap验收.xlsx` 第 5–8 行四个问题（单击悬停窗口不进决策态、决策态左键行为、决策态右键/双击不退出、决策态无法拖动移动）。每项独立提交、按父任务 `--no-ff` 合并。

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.12d | `win/ui/OverlayHost.*` 按下时先存命中目标（`hoverAtDown_`）；`win/app/AppController.cpp` 用按下前的命中矩形判定单击 | E2E `overlay-invoke`：真实鼠标单击悬停窗口 → `state=Decision` | `修复: 鼠标左键单击悬停窗口无法进入决策态` |
| T1.12e | `OverlayHost::HandlePointer` 决策态按下分支；`win/ui/DecisionBar.cpp` 的 `WM_NCHITTEST`（卡片外 `HTTRANSPARENT`） | E2E：决策态真实左键点选区内空白 → 状态与选区都不变 | `修复: 决策态左键点击不再回退到悬停等待抓取` |
| T1.12f | 遮罩/决策条类注册 `CS_DBLCLKS`，处理双击与右键消息 → 取消会话；测试通道 `bar` 命令 | E2E：决策条上右键退出、选区内右键退出、左键双击退出 | `修复: 决策态右键与双击不退出截图` |
| T1.12g | `OverlayHost` 决策态选区内拖动平移选区（夹在虚拟桌面内）；`DecisionBar` 卡片非按钮区拖动（夹在锚定屏内）；`AppController` 选区变化时重摆决策条 | E2E：选区内拖动 (+100,+80) → 选区平移且决策条同步；决策条单独拖 (+60,+40) → 选区不变；选区拖回原点 → 决策条回锚点 | `修复: 决策态可拖动移动选区与决策条` |

### 真机交互验收修复（Phase 1 收尾，2026-11-30 追加）｜分支 `fix/T1.13-manual-interaction`

> 来源：按"阶段收尾必须模拟人工做整体交互测试"的规则，用真实鼠标键盘在 3440×1440 / 150% 上走完 P01→P04→复制/保存/取消/误触/长截图入口后发现的三个问题（自动化用例覆盖不到的层级与焦点问题）。一个提交收口、按父任务 `--no-ff` 合并。

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.13a | `output/SaveService.*` 的 `ownerWindow`；`ui/OverlayHost.*` 的 `SetTemporarilyHidden/anchorWindowHandle`；`app/AppController.cpp` 保存前临时隐藏、失败/取消后恢复 | 真机：Ctrl+S 对话框可见并可取消；取消后遮罩/选区/决策条恢复、Enter 仍可复制；点「保存」文件落盘且图片内容正确 | `修复: 真机交互验收发现的三个问题` |
| T1.13b | `ui/Toast.*` 增加 `ToastKind::Info`；`AppController` 两个长截图入口改为信息提示并保持状态 | 真机：决策条与悬浮条点「长截图」→ 提示出现、状态不变（不进入无决策条的半成品状态） | 同上 |
| T1.13c | `OverlayHost::FocusOverlay`；`AppController` 在悬浮条/决策条非结束类操作后调用 | 真机：点悬浮条后再按 Esc 立刻退出（修复前 Esc 完全无响应） | 同上 |

### 真机交互验收修复（第 2 轮，2026-11-30 追加）｜分支 `fix/T1.14-floatbar-hover`

> 来源：验收问题 9——悬停命中窗口时顶部悬浮条没有隐藏，挡住被选窗口标题栏；拖拽框选的隐藏行为符合预期。

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.14 | `ui/OverlayHost.*`：新增 `SyncFloatBar()` 统一决定悬浮条显隐（纯悬停 + 整块桌面才显示）；`UpdateHover` 记录悬停是否命中具体窗口；`Show/SetSelection/误触回退/临时隐藏恢复` 都改走同一处判定 | E2E `overlay-invoke`：悬停窗口 → `XCap.FloatBar` 查不到；悬停桌面 → 悬浮条可见且压在遮罩之上；决策态 → 悬浮条隐藏 | `修复: 悬停选中窗口时隐藏顶部悬浮条` |

### 决策态选区可拉伸（2026-11-30 追加）｜分支 `feat/T1.15-selection-resize`

> 需求：决策态按住矩形外框可拉伸放大/缩小；矩形内与决策条上显示手型（可移动），边框处显示缩放光标（可拉伸）；拉伸期间决策条同步跟随。对应计划 §2.1 C-38。

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.15a | `core/SelectionEditing.*`：`SelectionZoneAt`（内部/四边/四角，角优先、带宽内、空选区）与 `ResizeSelection`（只动被抓的边、夹屏内、最小 8px、不翻转） | 13 条单测：容差带内外、单边只改一维、拖过对边停在最小尺寸、越界夹紧 | `需求: 实现决策态选区边框与角的命中判定与拉伸` |
| T1.15b | `ui/OverlayHost.*`：决策态按下先判命中区（边框→拉伸 / 内部→移动 / 外部→忽略），`CursorForPoint` 决定光标；`ui/OverlayWindow.cpp` 处理 `WM_SETCURSOR` | E2E：拖右边框 +100 只改宽度且决策条右对齐跟随；拖右下角同时收缩宽高；拉伸后仍在决策态 | `需求: 决策态支持拖动边框与角拉伸选区` |
| T1.15c | `ui/DecisionBar.cpp`：卡片上 `WM_SETCURSOR` 返回手型 | E2E：鼠标在决策条卡片上光标为手型 | 同上 |

### 启动即进遮罩与快捷键冲突提示（2026-11-30 追加）｜分支 `feat/T1.16-conflict-dialog`

> 需求：双击 exe 启动时，若热键已被别的程序占用要给出提示（原型 P08），未被占用则直接进入截图捕获态（等同按了一次快捷键）。对应计划 §2.1 C-39。

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T1.16a | `core/StartupPolicy.*`：启动上下文改为「测试模式 + 热键是否注册成功」，去掉"仅首次启动"条件 | 3 条单测：热键可用→进遮罩、冲突→留托盘、测试模式→不自动唤起 | `需求: 启动时热键被占用弹出冲突提示，可用则直接进入截图遮罩` |
| T1.16b | `ui/ConflictDialog.*`（新）：原型 P08 布局（标题栏/警告键盘图形/键帽 chips/两行正文/底栏两键），Esc＝取消、Enter＝修改，按钮手型；`core/DesignTokens.h` 补对话框令牌 | 视觉与原型逐项比对；E2E 用按钮矩形中心断言命中 | 同上 |
| T1.16c | `app/AppController.*`：注册失败→弹窗、成功→`ActivateOverlay()`；`tests/e2e` 新增 `hotkey-conflict` 场景（`testMode=false` 真实启动路径） | E2E：占用时弹窗可见、不进遮罩、Esc 关闭后进程仍在托盘；`--scenario=all` 全绿 | 同上 |

### Phase 2 · 外壳与配置（目标：托盘 6 项、设置页 5 项、冲突弹窗、自启、打开文件夹）

> **为什么提前**：托盘菜单与设置页是"能不能日常用"的骨架（截图入口 4 条里 2 条在托盘、改键/自启/打开目录都在设置页），
> 且冲突弹窗的「修改快捷键」正等着设置页接线（C-39）；长截图是独立能力，晚做不影响其余闭环。
>
> **执行提示**：本章 T3.7（全链路整合 + 全量回归）依赖长截图，实际放在 Phase 3 结束后执行，编号不动；T3.1–T3.6 按字母顺序推进。
>
> **进度（2026-11-30）**：T3.1–T3.6 全部完成；T3.7 已在 Phase 3 收尾后执行完毕（退出清理 + 全量回归，见 Phase 3 进度块）。
>
> - T3.1 自绘托盘菜单：六项模型、六图标、悬停/键盘、命令接线、DPI 重算
> - T3.2 设置页：布局骨架、录制器、开关与分段、前缀 EDIT 与命名示例联动、改动即时落盘与恢复默认
> - T3.3 快捷键：合法性/系统保留/占用对照 → `TryRegister` 失败回滚 → 设置窗挂起恢复与关闭冲突回报 P08
> - T3.4 开机自启：Run 值（带 `--minimized`）、真实读写与回显、失败回滚提示；`--minimized` 启动不再铺遮罩
> - T3.5 打开截图文件夹：目录解析链、`ShellExecute` 打开与失败回退、零联网安全用例
> - T3.6b 冲突弹窗「修改」→ 设置页并直接进入录制态（T3.6a/c 由 T1.16 提前覆盖）
>
> 门禁：`xcap_core_tests` 439/439；`xcap_e2e --scenario=all` 188/188（新增 `settings` 场景 13 条断言）。
> C-40 中的四项占位提示已全部替换为真实动作（设置 / 开机自启 / 打开截图文件夹），详见 §2.1 C-41～C-47。

**T3.1 自绘托盘菜单｜分支 `feat/T3.1-tray-menu`**

> **进度（2026-11-30）**：T3.1a–T3.1e ✅ 全部完成并逐小任务提交（模型 → 六图标 → 自绘界面 → 悬停/键盘 → 命令接线 → DPI 适配）。
> 门禁：`xcap_core_tests` 385/385；`xcap_e2e --scenario=all` 175/175（新增 `tray-menu`）。四项未交付动作按 C-40 给占位提示。

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T3.1a | `win/shell/TrayMenu.cpp`：菜单模型（6 项/两组分隔/勾选态来源） | 单测模型：项数/顺序/分隔/勾选读注册表值；无版本号项 | `需求: 定义托盘菜单模型` |
| T3.1b | 同文件：自绘渲染（宽 226/项高 36/内边距 7/圆角 12/图标 17） | 截图比对尺寸与配色；勾选 16×16 靠右 | `需求: 自绘托盘菜单界面` |
| T3.1c | 同文件：悬停/键盘 ↑↓ Enter Esc/外部点击关闭 | 键盘索引循环；Esc 关闭；点外部关闭 | `需求: 托盘菜单键盘与关闭行为` |
| T3.1d | 同文件：命令分发（截图/长截图/打开文件夹/设置/自启/退出） | E2E：六项各触发一次，行为与状态正确；退出码 0 | `需求: 接通托盘菜单六项命令` |
| T3.1e | 同文件：DPI 变化重算尺寸与位置 | 模拟 `WM_DPICHANGED` 后宽高按 scale 变化且不越界 | `需求: 托盘菜单适配 DPI 变化` |

**T3.2 设置窗｜分支 `feat/T3.2-settings-window`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T3.2a | `win/ui/SettingsWindow.cpp`：窗口骨架（宽 620、圆角 16、标题栏 44、页脚）+ 三组布局 | 截图比对分组/间距/字号；高度自适应且 ≤86% 屏高 | `需求: 搭建设置页窗口与分组布局` |
| T3.2b | 同文件：快捷键录制器（键帽渲染、录制光环、必须含修饰键） | 单键→红框提示且不落库；组合键→显示键帽；录制中不响应自身热键 | `需求: 实现快捷键录制控件` |
| T3.2c | 同文件：开机自启开关 + 保存格式分段控件 | 开关 40×22/球 18；分段控件 32/内 26；点击即时生效 | `需求: 实现设置页开关与分段控件` |
| T3.2d | 同文件：前缀 EDIT（原生）+ 非法字符校验 + 命名示例联动 | 中文/空格可输入；非法字符红框；示例随前缀/后缀/格式实时变化 | `需求: 实现文件名前缀编辑与示例联动` |
| T3.2e | 同文件：改动即时落盘 + 恢复默认（含自启撤销） | 重启进程后配置保持；恢复默认后 5 项与注册表一致 | `需求: 设置改动即时保存与恢复默认` |

**T3.3 快捷键试注册｜分支 `feat/T3.3-hotkey-tryregister`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T3.3a | `core/HotkeyRules.*`：组合合法性、系统保留黑名单、占用对照表 | 单键非法；`Ctrl+Alt+Del` 拒绝；常见占用组合能给出占用者名 | `需求: 定义快捷键合法性与占用规则` |
| T3.3b | `HotkeyService::TryRegister`：先释放→试注册→失败回滚→成功落库 | 单测流程；E2E：被占→不落库且旧组合仍生效；成功→立即可唤起 | `需求: 实现快捷键试注册与失败回滚` |
| T3.3c | 设置窗挂起/关闭恢复 + 关闭时冲突回报 | E2E：打开设置窗后按旧组合无遮罩；关闭后恢复；冲突则弹 P08 | `需求: 设置窗期间挂起全局快捷键` |

**T3.4 开机自启｜分支 `feat/T3.4-autostart`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T3.4a | `core/AutoStartRules.*`：Run 键值构造/解析（含 `--minimized`） | 路径含空格引号正确；解析回原路径；空值处理 | `需求: 定义开机自启注册表规则` |
| T3.4b | `win/shell/AutoStartService.cpp`：写/删 HKCU\Run、读实际值回显 | E2E：开关后注册表值与 UI 一致；重复开关仅一条 | `需求: 实现开机自启读写与回显` |
| T3.4c | 同文件：策略禁止时回滚 + 提示 | 注入写入失败→开关回滚、提示文案正确 | `需求: 自启失败时回滚开关并提示` |

**T3.5 打开截图文件夹｜分支 `feat/T3.5-open-folder`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T3.5a | `win/infra/ShellOpen.cpp`：目录解析链（记忆目录/非法/不存在/无记录） | 六类输入逐例：UNC/相对/`..` 视为无记录；中文/长路径正常 | `需求: 解析打开截图文件夹的目标目录` |
| T3.5b | 同文件：ShellExecute 打开 + 失败回退 Pictures + 一次提示 | E2E：保存到自定义目录后打开该目录；成功无 Toast | `需求: 用资源管理器打开截图目录` |
| T3.5c | 安全用例：配置写入 `\\evil\share` 后点击菜单 | 抓包/连接快照 0 出站；按无记录打开默认目录 | `需求: 增加打开目录的零联网安全测试` |

**T3.6 快捷键冲突弹窗｜分支 `feat/T3.6-conflict-dialog`**

> T3.6a/T3.6c 已在 T1.16 提前落地（弹窗组件 + 启动注入用例；见 §2.1 C-39）。所以本父任务只剩 T3.6b：把「修改」真正接到设置页（T3.2）并把设置页的试注册冲突（T3.3）回传到本弹窗；T3.6a/c 复跑确认即可。

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T3.6a | `win/shell/ConflictDialog.cpp`：布局/文案/键帽展示（**已由 T1.16 提前完成，落地在 `win/ui/ConflictDialog.cpp`**） | 截图比对 P08；文案含组合键 | `需求: 实现快捷键冲突提示窗` |
| T3.6b | 同文件：「修改」跳设置页聚焦录制框；「取消」/Esc 隐藏托盘 | E2E：两条路径行为正确；取消后托盘菜单可截图 | `需求: 接通冲突窗修改与取消动作` |
| T3.6c | 启动注入注册失败场景（**已由 T1.16 的 E2E `hotkey-conflict` 覆盖**） | E2E：启动即弹窗（无需按键）；改键后新组合生效 | `需求: 覆盖启动期热键冲突流程` |

**T3.7 全链路整合｜分支 `feat/T3.7-full-integration`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T3.7a | `AppController` 收口：启动序列/退出序列/服务装配 | 启动顺序符合 §3.1；退出释放热键/托盘/临时帧 | `需求: 收口应用启动与退出序列` |
| T3.7b | E2E 全量回归（E2E-01…E2E-15） | 全部通过；失败项为 0 | `需求: 完成端到端全量回归` |
| T3.7c | 收尾：句柄/线程/临时目录检查 | 退出后无残留进程、无临时目录、句柄数回落 | `需求: 清理退出后的残留资源` |

**T3.8 托盘二次点击收起｜分支 `fix/T3.8-tray-menu-toggle`（2026-12-02 验收修复）**

> 交付后反馈：菜单弹出后再点托盘图标只重新弹出、关不掉（C-69）。

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T3.8a | `core/TrayToggle.cpp` + `shell/TrayMenu` 记录失焦收起时间 + `AppController::ToggleTrayMenu` | 纯函数四例（可见/久已收起/刚失焦收起/时钟回拨）；组件测试给消息窗口发两次托盘点击 → 第一次 visible、第二次不可见 | `修复: 再次点击托盘图标时收起菜单` |

### Phase 3 · 长截图（目标：真滚轮、真拼接、真长图输出）

> **最后实现**：本阶段之前，长截图的入口（悬浮条「长截图」、决策条首键）保持占位提示（C-35），不暴露半成品状态；
> 本阶段落地后按 C-16 接线，状态机迁移表已预留 `ScrollSelect/CapLong/Scrolling`。
> 依赖提醒：本阶段串行排在托盘/设置页之后，若上游需要的抓帧/图元能力在 Phase 2 有修订，先在 `main` 落契约再开工。
>
> **进度（2026-12-01）**：T2.1–T2.8 全部完成并已合入 `main`（滚轮驱动 `e216c91`、帧缓冲 `556c14b`、拼接引擎 `e9dea74`，
> UI/采集/输出三笔 `9626f9a`/`a7844ab`/`855d005`，状态回落 `fd55f91`，视觉校准 `a19cc90`/`5eac961`）。
> T2.8 按原型 P05 复核：引导卡标题改回「向下拼接长图」、底部改画 chevron、长截图决策条气泡改「保存长图/复制长图」；
> 预览条三档定位（右 8 → 左 8 → 选区内右上 8）与走查 9–11 项已用真机截图复核（`%TEMP%\xcap_lab\t28*.png`）。
> T3.7 完成：退出时先收回长截图会话再销毁窗口（`f44653a`），全量门禁 core 476/476、E2E `--scenario=all` 219/219，
> 退出后无残留进程与 `cap_*` 临时分片目录。

**T2.1 滚轮驱动｜分支 `feat/T2.1-scroll-driver`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T2.1a | `win/capture/ScrollDriver.cpp`：`WH_MOUSE_LL` 安装/卸载 + 指针是否在采集区判定 | 进会话装钩子、结束卸载；区内/区外判定逐例；不注入 DLL | `需求: 安装低级鼠标钩子接管滚轮` |
| T2.1b | 同文件：区内 `PostMessage(WM_MOUSEWHEEL)` 转发 + 失败回退 `SendInput` | E2E：目标窗滚动偏移随滚轮变化；回退路径可触发（注入不可转发窗口） | `需求: 把滚轮转发给采集区背后的窗口` |
| T2.1c | `core/ScrollPolicy.*`：去抖 100ms、delta 合并、抓帧节流 | 纯函数：快速连滚合并为 1 帧；两次滚动间隔 <100ms 只抓 1 次；帧率上限 10 | `需求: 实现滚轮去抖与帧率节流` |
| T2.1d | 区外滚动/不可滚动提示接线 | E2E：区外滚动→Toast「请在采集区内滚动」；目标不支持→提示改用普通截图 | `需求: 增加滚轮区外与不支持提示` |

**T2.2 帧缓冲｜分支 `feat/T2.2-frame-buffer`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T2.2a | `core/FrameBuffer.*`：内存追加 + 累计高度 | 追加 3 帧高度累加正确；取出与写入逐像素一致 | `需求: 实现长截图内存帧缓冲` |
| T2.2b | 同文件：超 15000px 分片落盘（2048/片）+ 读回 | 15001px 触发分片；分片数正确；读回拼合逐像素一致 | `需求: 超长图分片落盘与读回` |
| T2.2c | 同文件：会话结束清理 + 启动清扫残留 | 清理后目录为空；伪造残留目录在启动时被删 | `需求: 清理临时帧与残留目录` |

**T2.3 拼接引擎｜分支 `feat/T2.3-stitch-engine`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T2.3a | `core/NccMatcher.*`：灰度化 + 1/2 降采样 | 灰度公式正确；降采样尺寸与像素抽样断言 | `需求: 实现拼接前的灰度与降采样` |
| T2.3b | 同文件：行哈希粗筛（4px 步长、3 条列带、中央 60%） | 合成帧固定位移 37px 能在候选集内命中；噪声帧不误命中 | `需求: 实现行哈希粗筛候选位移` |
| T2.3c | 同文件：NCC 精配 + 阈值 0.92 + 原分辨率重试 | 位移 1px 精度；相关度低于阈值返回失败；重试路径被调用 | `需求: 实现 NCC 精配与阈值判定` |
| T2.3d | `core/StitchEngine.*`：粘性头排除 64px、无变化计数、中断保留 | 粘性头不参与位移投票；3 帧无变化返回 NoChange；失败返回 Broken 且不追加 | `需求: 实现粘性头排除与中断判定` |
| T2.3e | 性能基准用例（1080p 帧） | 单帧匹配 ≤25ms（Debug 允许 ≤40ms，Release ≤25ms） | `需求: 补充拼接性能基准测试` |

**T2.4 长截图 UI｜分支 `feat/T2.4-longshot-ui`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T2.4a | `win/ui/PreviewBar.cpp`：宽 68、头部「预览 / N 屏」、缩略图、底部 3px 进度 | 高度公式 `90+f×16`；上限采集区高；截图比对头部字号与内边距 | `需求: 实现长截图预览条渲染` |
| T2.4b | 同文件：四档定位接线 + 迷你徽标 32×32 | 单测复用 T1.4c；E2E 三档位置；徽标降级触发正确 | `需求: 预览条四档定位与迷你徽标` |
| T2.4c | `win/ui/GuideCard.cpp`：引导卡文案 + 呼吸圆点 + 首帧后消失 | 文案逐字；首帧后不再出现；本次会话只出现一次 | `需求: 增加长截图引导卡片` |
| T2.4d | `win/ui/StatePill.cpp` + 决策条长截图变体（「长截图中」+ 首键「普通截图」） | 胶囊位置与文案；首键语义；条宽随标识变化后仍不裁切 | `需求: 长截图状态胶囊与决策条变体` |

**T2.5 模式互切与缓存｜分支 `feat/T2.5-mode-switch-cache`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T2.5a | `SessionController`：`ScrollSession` 缓存载体（帧/高度/预览） | 进入/退出不清缓存；会话结束清空 | `需求: 为长截图任务增加会话缓存` |
| T2.5b | 同文件：同选区恢复、选区变更销毁 | 同选区恢复帧数；选区变 1px 即销毁重建 | `需求: 实现模式互切时的拼接恢复规则` |
| T2.5c | E2E：普通↔长截图各 5 次 | 选区/帧数/预览位置/决策条位置均不漂移 | `需求: 增加模式互切稳定性测试` |

**T2.6 异常兜底｜分支 `feat/T2.6-longshot-fallbacks`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T2.6a | 末尾提示：3 帧无变化→胶囊文案；继续滚有新内容则恢复 | E2E：提示出现后仍可继续采集；新内容时提示消失、计数清零 | `需求: 内容末尾提示且不锁定滚动` |
| T2.6b | 中断保留：Broken→停采、保留 N 屏、提示 | E2E：中断后保存得到前 N 屏长图；不出现错位图 | `需求: 拼接中断时保留已采集部分` |
| T2.6c | 超长提示：>15000px→警告胶囊、不阻断 | E2E：超过阈值仍继续拼接；提示文案与颜色正确 | `需求: 超长图性能提示不阻断拼接` |
| T2.6d | 首帧抓取失败提示 + 允许重试 | E2E：注入抓帧失败→提示且不崩；再次滚动可恢复 | `需求: 处理首帧抓取失败` |

**T2.7 长图输出｜分支 `feat/T2.7-longshot-output`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T2.7a | `PixelComposer` 长图路径：分片流式合成 | 分片读回顺序正确；高度＝累计；无缩放 | `需求: 合成超长图并流式输出` |
| T2.7b | 保存/复制长图接线 + 尺寸口径 | 保存可解码；复制 dims＝w×totalH；Toast 文案正确 | `需求: 支持保存与复制长截图` |
| T2.7c | E2E：滚 5 屏→保存→与解析式期望长图逐像素比对 | 0 差异（重叠区按算法定义一致） | `需求: 增加长图输出像素级比对` |

**T2.8 P05 视觉对齐｜分支 `feat/T2.8-visual-p05`**

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T2.8a | 校准 P05：预览条/引导卡/胶囊/长截图决策条 | 核对表 17–20 项；三档位置截图 | `需求: 校准长截图模式视觉` |
| T2.8b | 走查 9–11 项完整复跑 | 三项全通过并留截图 | `需求: 完成长截图走查项` |

**T2.9 固定边带与双向拼接｜分支 `fix/T2.9-longshot-band-bidir`（2026-12-02 缺陷修复）**

> 交付后反馈：选区底部有固定区域时中间滚动区拼不上；长截图只支持向下滚动，向上滚动出现的内容拼不进来（C-70）。

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T2.9a | `core/FrameBuffer`：内存块/分片改「块的双端队列」+ `PrependFrame` | 头部插入行序正确；已落盘后插头部跨接缝仍连续；无临时目录时仍受 15000 行上限 | `需求: 帧缓冲支持头部插入新增行` |
| T2.9b | `core/NccMatcher`：固定上下边带检测 + 有符号位移（粗筛/精配/核验） | 底部固定带/上下双带仍求出滚动位移；向上滚为负位移；纯滚动不误判边带；1080p 单帧 ≤25ms（Debug 40ms） | `需求: 拼接匹配支持固定边带与向上位移` |
| T2.9c | `core/StitchEngine`：边带锁定、文档行号记账、向下追加/向上插头、合成输出 | 长图＝顶带+内容+底带；向上插到内容之前；交替方向正确；滚回已拼区域不插行 | `需求: 长截图引擎按固定边带与滚动方向拼接` |
| T2.9d | `core/StitchWorker`：预览图、导出、流式读取改读合成输出 | 带边带时导出高度、跨接缝流式读取、缩略图尺寸均按最终长图 | `需求: 长截图导出与预览改用合成后的长图` |

**T3.9 托盘点击与长截图预览回归修复｜分支 `fix/T3.9-tray-preview`（2026-12-02 缺陷修复）**

> 交付后反馈：托盘图标点一次菜单闪一下就消失、再点关不掉；长截图预览整块透明，初始位置遮罩向上滚动后仍贴顶（C-71/C-72）。

| 小任务 | 做什么（文件） | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T3.9a | `core/TrayToggle` 改为 `DecideTrayClick`（去重窗 + 收起判定）、`TrayMenuWindow` 激活安定期、`AppController` 接线 | 纯函数四例（重复回调/首次弹出/再点收起/时钟回拨）；组件测试连发两条回调只弹一次、隔开再点才收起 | `修复: 托盘菜单一闪就消失` |
| T3.9b | `ui/PreviewBar` 补回不透明 alpha + 遮罩按比例下移；`StitchEngine/StitchWorker` 上报 `firstScreenTop` | 预览表面 alpha＝0xFF；遮罩上方仍是缩略图原色、遮罩内被浅蓝覆盖且不透明 | `修复: 长截图预览透明与初始位置框位置` |
| T3.9c | `core/StitchWorker` 缩略图增量生成的过期行回收（固定底带整体下移） | 底部带固定页脚滚 5 帧后，导出图按同一规则降采样与预览逐块比对零差异 | `修复: 长截图预览重复显示底部固定区域` |
| T3.9d | `core/StitchEngine` 上报 `viewportTop`/`viewportHeight`；`ui/PreviewBar` 按视口比例画矩形 | 视口在长图中间时上下仍是缩略图原色、中间被浅蓝盖住；滚到顶/底时矩形贴顶/贴底；滚回已拼区域视口照常跟随 | `修复: 预览遮罩改为当前视口` |

| T3.9e | `core/ScrollPolicy` 抓帧节奏改为滚动中持续抓 | 持续滚动 1.7 秒期间至少抓 6 帧（旧策略只在停手后抓 1 帧） | `修复: 滚动过程中预览与视口不跟随` |
| T3.9f | `core/ScrollPolicy` 每轮滚轮给补抓预算、`StitchEngine/StitchWorker` 补抓帧不计入无变化计数 | 抓早后仍能补抓到真正滚动后的画面且预算有上限；补抓帧无变化时计数不增加 | `修复: 滚动最后一段漏抓与视口不跟随` |

### Phase 4 · 加固与验收

> **进度（2026-12-01）**：T4.1–T4.6 全部完成，T4.5 主路径与异常路径已按留存截图/断言复核（见 `artifacts/perf.md`、
> `artifacts/package-report.md`、`artifacts/compat-checklist.md`、`artifacts/walkthrough.md`）。
> 性能：唤起中位 62ms / p95 63ms、常驻 54.3MB、exe 0.96MB、4K 剪贴板 109ms、1080p 匹配 7.8ms（≈128 帧/秒）。
> 打包：`scripts/package.ps1` 产出 0.43MB 便携包，解压后 app-smoke 23/23；安装包脚本 `installer/xcap.iss` 为可选。
> 门禁：core **481/481**、E2E `--scenario=all` **225/225**（新增 `capture-fail`，覆盖 A5 抓屏失败提示）。
> P11 逐条核对与 20 项视觉核对表见 `artifacts/visual-checklist.md`（接受差异：C-04/C-18/C-28/C-57）。
> 未覆盖项：真实系统「另存为」中文输入、Win10/双屏混合/RDP/ARM64 需按兼容性清单在对应机器复核。

**T4.x 统一走分支 `qa/phase4-hardening`（只允许改测试、脚本、`artifacts/` 与文档，不改产品代码；产品问题回到 Phase 1–3 用 `fix/*` 分支修）**

| 小任务 | 做什么 | 测试先行（断言） | 提交主题 |
|---|---|---|---|
| T4.1a | 唤起时延 ×20 采样（管道时间戳） | p95 ≤300ms，中位 ≤150ms；输出 `artifacts/perf.md` | `需求: 测量并记录唤起时延` |
| T4.1b | 空闲内存 + 安装体积测量 | 常驻 ≤60MB；exe ≤20MB；写入报告 | `需求: 测量常驻内存与产物体积` |
| T4.1c | 长截图 fps + 4K 剪贴板耗时 | 拼接 ≥5 帧/秒；4K 复制 <500ms | `需求: 测量长截图吞吐与剪贴板耗时` |
| T4.2a | 150% 下 1px 横/竖参考线逐像素比对 | 0 差异；差异图存档 | `需求: 增加 1px 参考线像素回归` |
| T4.2b | 跨屏拼接缝（注入帧）上下各 3 行比对 | 0 重复/0 缺失；0 差异 | `需求: 增加跨屏拼接缝像素回归` |
| T4.3a | 100 次截图内存/句柄曲线 | 增长 ≤5MB；句柄波动 ≤50 | `需求: 完成连续截图稳定性测试` |
| T4.3b | 20000px 长图压力 | 不 OOM、可分片保存、耗时记录 | `需求: 完成超长图压力测试` |
| T4.3c | 资源管理器重启后托盘恢复 + 崩溃残留清扫 | 图标自动恢复；下次启动清空临时帧 | `需求: 验证托盘恢复与残留清扫` |
| T4.4a | 本机矩阵实测（Win11/单屏/150%/100% 模拟） | 记录每项结果与截图 | `需求: 记录本机兼容性实测结果` |
| T4.4b | 不可测项手工清单（Win10 1809/双屏混合/RDP/ARM64/组策略、**真实系统另存为对话框走查**） | 每条含步骤、预期、判定标准 | `需求: 输出不可测环境验证清单` |
| T4.5a | 走查主路径 1–8 | 全通过并留截图 | `需求: 完成主路径走查上半段` |
| T4.5b | 走查主路径 9–15 | 全通过并留截图 | `需求: 完成主路径走查下半段` |
| T4.5c | 走查异常路径 A1–A5 + P11 规范逐条 | 全通过；差异清零 | `需求: 完成异常路径与规范走查` |
| T4.6a | portable 打包脚本 + 干净机器验证 | 解压即用、无 VC 运行库依赖 | `需求: 产出免安装可运行包` |
| T4.6b | `installer/xcap.iss`（可选构建） | 有 Inno 时能编译出安装包；无则跳过并记录 | `需求: 提供可选安装包脚本` |
| T4.6c | 体积与依赖报告 | 主程序 ≤20MB；依赖清单为空 | `需求: 输出产物体积与依赖报告` |

---

## 6. 测试策略（TDD 的具体执行方式）

### 6.1 红-绿-重构的固定动作

1. 在对应 `tests/core_tests/test_xxx.cpp` 写用例（先只写期望，不写实现）。
2. 跑 `scripts\test.ps1` → 必须看到**编译失败或断言失败**（证明测试有效）。
3. 实现最小可行代码 → 跑绿。
4. 补边界用例 → 再绿。
5. 涉及 UI 的任务追加 E2E（`scripts\e2e.ps1 -Scenario ...`）。
6. 涉及视觉的任务加截图比对（见 §6.3）。

**禁止**：先写实现后补测试；测试与其他任务共享可变全局状态；用 `Sleep` 代替可注入时钟。

### 6.2 四层测试

| 层 | 范围 | 手段 | 运行时机 |
|---|---|---|---|
| L1 单元 | core 纯函数（几何、布局、命名、配置、拼接、滚轮策略、路径、快捷键规则、状态机） | 自带 TestRunner，`ctest` | 每次构建 |
| L2 组件 | win 层服务（剪贴板/保存/自启/配置存储）以接口注入假实现 | 同 exe 内 `[component]` 用例 | 每次构建 |
| L3 真实进程 E2E | 启动 `XCap.exe --test-mode`，创建 `TargetWindow`，`SendInput` 真热键/鼠标，管道断言状态与产物 | `xcap_e2e` + `scripts/e2e.ps1` | 每个 Phase 门禁 + T3.7 全量 |
| L4 像素/视觉 | 输出逐像素比对；浮层截图 vs 原型 | `PixelDiff`（BGRA 直比，输出差异图）+ 人工核对表 | Phase 1/2 收尾、T4.2、T4.5 |

### 6.3 E2E 场景清单（可执行断言）

| 场景 | 步骤 | 断言 |
|---|---|---|
| E2E-01 唤起 | SendInput `Ctrl+Shift+A` | ≤300ms 内 `state=Overlay`（管道时间戳）；遮罩窗数＝屏数 |
| E2E-02 窗口抓取 | 鼠标移到目标窗中心 → 单击 | `state=Decision`；选区＝目标窗 DWM 矩形 ±1px；决策条位置＝Solve 期望 |
| E2E-03 框选 | 按下→拖 600×400→松开 | 图像尺寸＝物理 900×600（150%）；逐像素等于目标窗内容 |
| E2E-04 误触 | 按下→拖 2px→松开 | `state=Overlay`；无 Toast（管道查询 Toast 空） |
| E2E-05 复制 | 决策态 Enter | 剪贴板含 CF_DIBV5 与 PNG；dims/hash 一致；Toast「已复制」 |
| E2E-06 保存 | test-mode 预置路径 → 点保存 | 文件存在、WIC 可解码、尺寸一致、`lastSaveDir` 更新 |
| E2E-07 复制失败 | 父进程占住剪贴板 | 重试 2 次后 Toast 失败文案 |
| E2E-08 长截图入口 | 决策态点「长截图」 | 选区不变；`state=CapLong`；引导卡可见；预览条在右侧 8px |
| E2E-09 长截图采集 | 在采集区发 5 次滚轮 | 目标窗滚动偏移递增；帧数 5；尺寸＝w×(h+5Δ)；预览条高度按公式增长 |
| E2E-10 模式互切 | 普通↔长截图各 5 次 | 选区/帧数/预览位置/决策条位置不变 |
| E2E-11 末尾/中断/超长 | 三种注入页面 | 三条提示文案正确；末尾后继续滚可恢复采集 |
| E2E-12 托盘 | `tray` 弹出菜单 → 真实鼠标点项 | 六项矩形都在菜单内、菜单贴工作区右下（右 12 / 下 8 DIP）；点「开始截图」进遮罩、点「长截图」进入抓取态并在选定区域后直接进长截图、点「退出」退出码 0；打开文件夹/设置/自启三项也已接真实动作并断言 |
| E2E-13 设置 | 改格式/前缀/自增/自启 | 即时生效并落盘；重启进程后仍生效 |
| E2E-14 热键冲突 | 启动前占住组合 | 启动即弹窗；改键成功；取消后托盘可用 |
| E2E-15 稳定性 | 100 次 E2E-05 循环 | 工作集增长 ≤5MB；无句柄泄漏（句柄数波动 ≤50） |

> 异常路径 A5 另有 `capture-fail` 场景：以 `XCAP_FORCE_CAPTURE_FAIL=1` 注入抓屏失败，断言不进入抓取态、无残留遮罩、弹出失败提示。

### 6.4 视觉核对表（与原型逐项比对）

按原型 P01–P10 建立 20 项检查（遮罩色/描边/角标/尺寸标签位置、悬浮条尺寸与热键文案、决策条 4 键顺序与尺寸/分隔线/主键、气泡内容与翻转、预览条宽高/头部/底部进度、引导卡文案、状态胶囊、托盘菜单 6 项与分隔、设置页三个分组与控件尺寸、冲突弹窗、另存为（系统原生，仅核对预填/联动）、Toast 尺寸/位置/进度条/3s、动效时长）。

判定：同一 1920×1080（或 3440×1440）截屏下，浮层几何差 ≤1px；颜色差 ≤2/255（浮层背景受桌面内容影响，允许此项）；文案逐字一致。

---

## 7. 子代理并行编排

### 7.1 分工原则

- **主代理**：写契约（`core` 头文件、`pal` 接口）、划分任务、建/删 worktree 与分支、**唯一合并者**、跑主线门禁、做视觉仲裁、维护计划与标签。**不把"理解与判断"外包**：每个子代理只拿"文件 + 断言 + 命令"。
- **子代理**：一次只做 1 个任务；在自己的 worktree/分支里工作；只允许改自己名下的文件与自己的测试文件；**禁止** commit 到 `main`、rebase 别人的分支、修改共享文件、推送远程。完成后按 §3.4 模板本地提交并回报 ① 分支名 ② 提交短哈希 ③ 改动文件 ④ 测试通过数 ⑤ 遗留问题。
- **文件所有权**：§5 小任务"做什么"里列出的文件即所有权边界；跨任务需要改同一文件时，由主代理先合并契约再串行派发。
- **共享文件独占**：`CMakeLists.txt`、`src/core/session.h`、`src/core/DesignTokens.h`、`src/win/ui/Icons.cpp`、`src/win/app/AppController.cpp`、`.githooks/*`、根 `scripts/*` 只由主代理改；派单时在任务说明里再次列出"禁止修改清单"。
- **提交与合并纪律**：**1 小任务 1 提交**（小任务 ≤3 个源文件或 ≤300 行，超了继续拆）；父任务＝1 个分支 + 1 次 `--no-ff` 合并；分支内每个提交都必须可构建、测试绿；合并前父任务整体 `rebase main` 并重跑测试；冲突由任务作者在 rebase 阶段解决；合并点保留，便于按父任务定点 revert。
- **文档同步**：`docs/*.md` 与本计划**只由主代理改**；子代理发现矛盾/不可行/需标定，必须在回报里给出"现象 + 原型依据 + 建议"，由主代理按 §2.1 登记并独立提交同步。
- **合并前检查**：`git log --oneline main..<branch>` 与 `git diff --name-only main...<branch>` 必须只出现该父任务名下的文件（文档同步提交除外）；出现共享代码文件即拒绝合并，退回子代理。

### 7.2 波次（同一波次可并行，波次间有门禁）

> **阶段顺序调整后（2026-11-30）的执行顺序**：W0–W5（基座 + 普通截图）→ W11、W12（Phase 2 外壳与配置）→ W6–W10（Phase 3 长截图）→ W13（整合与加固）。
> 波次编号按模块依赖编制，**不再代表先后**；每个波次结束仍按下一段的门禁动作收口。

| 波 | 并行任务（分支） | 合并顺序 | 门禁（主代理在 main 执行） |
|---|---|---|---|
| W0 | `main`：T0.1（首个提交，直接在主线）→ `feat/T0.2-core-types` ‖ `feat/T0.3-design-tokens` | T0.2 → T0.3 | 构建绿 + smoke 绿 |
| W1 | `feat/T0.4-config` ‖ `feat/T0.5-filename` ‖ `feat/T0.6-path-rules`；依赖合入后再开 `feat/T0.7-app-shell` | T0.4 → T0.5 → T0.6 → T0.7 | `ctest` 全绿 + E2E-S1 |
| W2 | `feat/T0.8-e2e-harness` ‖ `feat/T1.4-layout-arbiter` ‖ `feat/T1.6-pixel-composer` | 三条互不依赖，任一顺序 | 布局/合成矩阵绿；e2e 可重复跑 |
| W3 | `feat/T1.1-overlay-capture` ‖ `feat/T1.7-clipboard` | T1.1 → T1.7（T1.7 只依赖 T1.6） | 抓屏 ≤60ms + 像素比对绿 |
| W4 | `feat/T1.2-window-hit-test` ‖ `feat/T1.9-toast` | 任一顺序（T1.2 与 T1.3 分属两波，串行改 `OverlayHost`，避免同文件并发） | E2E-01/02 绿 |
| W5 | `feat/T1.3-selection-drag` ‖ `feat/T1.8-save-dialog` | 任一顺序 | E2E-03/04/06 绿 |
| W6 | `feat/T1.5-decision-bar` | — | E2E-05/07 绿 + 视觉 P04 |
| W7 | `feat/T1.10-session-integration` → `feat/T1.11-visual-p01-p04` | 串行 | E2E 普通截图全量绿 + 走查 1–8 |
| W8 | `feat/T2.1-scroll-driver` ‖ `feat/T2.2-frame-buffer` ‖ `feat/T2.3-stitch-engine` | 三条互不依赖 | 滚动/缓冲/拼接单测绿 |
| W9 | `feat/T2.4-longshot-ui` ‖ `feat/T2.7-longshot-output` | 任一顺序 | E2E-08/09 绿 |
| W10 | `feat/T2.5-mode-switch-cache` ‖ `feat/T2.6-longshot-fallbacks` | 任一顺序 | E2E-10/11 绿 + 视觉 P05 |
| W11 | `feat/T3.1-tray-menu` ‖ `feat/T3.3-hotkey-tryregister` ‖ `feat/T3.4-autostart` ‖ `feat/T3.5-open-folder` | 任一顺序（共享 `TrayService` 的部分由主代理先合契约） | E2E-12 部分绿 |
| W12 | `feat/T3.2-settings-window` ‖ `feat/T3.6-conflict-dialog` | 任一顺序 | E2E-13/14 绿 + 视觉 P06–P09 |
| W13 | `feat/T3.7-full-integration` → `qa/phase4-hardening`（T4.1–T4.6） | 串行 | §6.3 全绿 + 走查全通过 + 标签 `phase4-rc` |

> 每个波次结束主代理必须：合并全部该波分支 → 在 `main` 上 `scripts\build.ps1 -Config Debug` → `scripts\test.ps1` → 相关 E2E → 把结果写回计划（任务 ✅ + 偏差记录）→ 删已合并分支与 worktree。任何一项红，先 revert 对应合并、不进入下一波。

---

## 8. 验收映射（PRD §10.1 → 任务/测试）

| 功能 | 任务 | 主验证 |
|---|---|---|
| F01 启动与托盘常驻 | T0.7/T3.1 | E2E-01、资源管理器重启后托盘恢复（T4.3） |
| F02 全局快捷键 | T0.7 | E2E-01（≤300ms） |
| F03 冲突检测 | T3.3/T3.6 | E2E-14 |
| F04 多屏遮罩/跨屏框选 | T1.1/T1.3/T1.4 | 单测矩阵 + 真机单屏；跨屏列 T4.4 清单 |
| F05 窗口/桌面命中 | T1.2 | E2E-02 + 单测筛选 |
| F06 框选绘制 | T1.3 | E2E-03/04 |
| F07 尺寸标签 | T1.3/T1.4 | 视觉 + E2E 尺寸值 |
| F08 决策条 4 键/自适应 | T1.4/T1.5 | E2E-02 + 视觉 P04 |
| F09 捕获与成图 | T1.1/T1.6 | 像素 0 差异（T4.2） |
| F10 剪贴板 | T1.7 | E2E-05/07 |
| F11 另存为 | T1.8 | E2E-06 |
| F12 长截图采集 | T2.1/T2.4 | E2E-08/09 |
| F13 预览条/模式切换 | T2.4/T2.5 | E2E-10 + 视觉 P05 |
| F14 异常兜底 | T2.6 | E2E-11 |
| F15 托盘菜单 | T3.1 | E2E-12 + 视觉 P06 |
| F16 快捷键配置 | T3.2/T3.3 | E2E-13 + 视觉 P07 |
| F17 开机自启 | T3.4 | E2E-13 + 注册表断言 |
| F18 保存格式 | T1.8/T3.2 | E2E-06/13 |
| F20 文件名规则 | T0.5/T1.8 | 单测矩阵 |
| F21 打开截图文件夹 | T3.5 | E2E-12 + 抓包 0 包 |

---

## 9. 风险与兜底

| 风险 | 影响 | 兜底 |
|---|---|---|
| GDI 抓屏在 4K/多屏超时或黑块 | 唤起超标 | T1.1 门禁实测；超标即补 DXGI（已留 `CaptureRouter` 抽象，替换不动上层） |
| 分层窗长截图洞区性能 | 预览卡顿 | 只在拼接结果变化时 `UpdateLayeredWindow` 并传脏矩形；仍卡则改"预览条独立窗 + 洞区静态窗" |
| `WH_MOUSE_LL` 被安全软件拦/拖慢 | 滚轮丢帧 | 钩子回调内只入队，不在钩子里抓帧；88ms 去抖；失败提示"该区域不支持滚动" |
| 部分自绘程序不响应 `WM_MOUSEWHEEL` | 长截图滚不动 | 回退 `SendInput` + 明确提示，不硬拼 |
| 150% 下文字度量导致决策条宽度变化 | 定位偏差 | 尺寸全部实测（DWrite layout），仲裁输入即实测宽高；视觉差 ≤1px |
| IME 中文输入 | 前缀录入失败 | 原生 EDIT 子控件（D8） |
| 单屏环境无法真验双屏 | 跨屏缺陷漏检 | 注入式 MonitorInfo 矩阵单测（T1.4/T1.6）+ 交付清单 |
| 无 Inno/无签名 | 无安装包 | D11：portable 先交付；签名/安装包列为可选 |
| 长截图拼错位 | 信任崩坏 | 阈值从严（NCC≥0.92）、失败即中断保留已拼部分，禁止整屏硬拼（T2.3 断言） |
| 并发 worktree 占盘、构建缓存翻倍 | 磁盘吃紧、构建变慢 | 每任务独立 build 目录；合并后立即 `git worktree remove`；最多保留 2 个在飞 worktree |
| 合并冲突或语义冲突 | 主线变红、返工 | 文件所有权 + 共享文件主代理独占 + 分支 rebase 后重跑 + `--no-ff` 保留合并点；语义冲突回退分支重派 |
| 提交信息不合规、难读 | 历史不可追溯 | `.githooks/commit-msg` 强校验（类型二选一 + 四节正文）+ 模板 + 正反示例 |
| 子代理私自改共享文件 | 契约漂移、冲突 | 派单写明禁止清单；合并前 `git diff --name-only main...<branch>` 校验，越界即拒 |
| 小任务拆得过粗（一次提交含多个功能）或过细（不可构建的中间态） | 无法定点回滚 / 历史噪音 | 小任务 ≤3 文件、≤300 行；1 小任务 1 提交；每个提交必须可构建可测；拆分过细时合并回父任务的一次提交 |
| 文档与实现漂移（原型细节多、PRD/技术方案有过时描述） | 验收口径错误、返工 | §2.1 偏差登记 + 独立同步提交；Phase 收尾核对登记表，不留"待同步" |
| 文档同步提交与代码提交混杂 | 难以定点回滚 | 文档同步单独提交（`需求: 同步 <文档> 与原型差异`），一个父任务最多一次 |

---

## 10. 执行顺序（批准后立即开始）

1. **建仓库（主代理，T0.1）**：`git init -b main` → 写 `.gitignore`（含 `docs/`、`.trae/` 入库规则）/ `.githooks/commit-msg` / `.gitmessage-template` / `.gitmessage-init` → 工程骨架 + smoke 测试 → 首个提交（`需求: 初始化 XCap 工程骨架与 CMake 构建`）→ `ctest` 1/1 绿。
2. **落契约（主代理直接提交到 main）**：`core/geometry.h`、`core/session.h`、`pal/*.h`、`DesignTokens.h`；每条契约一个提交，提交后 `main` 仍可构建。
3. **按 §7.2 波次推进**：父任务建 worktree/分支 → 子代理按小任务顺序 TDD（每个小任务：测试红 → 实现绿 → 按模板提交）→ 回报提交列表与偏差 → 主代理校验文件边界 → 父任务 `rebase main` → `merge --no-ff` → main 重跑门禁 → 回填计划（逐小任务 ✅ + 偏差）→ 删 worktree/分支。
4. **文档同步（贯穿全程，§2.1）**：父任务收尾时主代理核对登记表，有偏差则登记、改 `docs/*.md` 或本计划、以 `需求: 同步 <文档> 与原型差异` 独立提交，再合并；**阶段收尾不允许残留"待同步"**。
5. **Phase 1 结束**：打标签 `phase1-normal-shot`，做一次"真实手动体验"——用 XCap 给自己截图 10 次、保存/复制各 5 次，确认手感（原型交付感的核心，不能只看测试）。
6. **Phase 2 结束（外壳与配置，已提前）**：打标签 `phase2-shell`，按原型走查托盘菜单、设置页、冲突弹窗（P06–P09），并把冲突弹窗的「修改快捷键」真正接到设置页。
7. **Phase 3 结束（长截图，最后实现）**：打标签 `phase3-long-shot`，用真实长网页 / 长聊天记录做 3 次长截图，人工检查拼接缝；再按原型走查脚本 1–15 完整走一遍。
8. **Phase 4**：出 `artifacts/perf.md`、`artifacts/visual-diff/`、`artifacts/compat-checklist.md`；对照原型与 P11 规范做最后一次全量文档核对，打标签 `phase4-rc` 并交付。
9. **任何阶段主线变红**：立即 `git revert -m 1 <merge>` → 用 `fix/<父任务ID>-<slug>` 修复 → 重新合并，禁止带着红的主线继续下一波。

**停止条件**：出现"需要改变交付形态"或"必须联网/提权才能继续"的判断时，先停下来问你，不擅自扩大范围；git 侧只做本地操作，不推送远程、不改全局配置。
