# XCap 项目规则（agent 必读）

> 本文件归档自 2026-11-30 的完整开发会话，供换机器 / 新开会话时保持一致的协作口径。
> 与产品口径冲突时，以 `docs/XCap-原型-v2-2026-11-29.html`（原型）为最高基准，其次
> `.trae/documents/XCap-Windows原生应用-分阶段实施计划.md`（计划）、`docs/截图工具-PRD-*.md`（PRD）、
> `docs/XCap-技术方案-*.md`（技术方案）。

## 1. 语言

- 对话、代码注释、提交信息、文档全部用**中文**；标识符用英文。
- 注释只解释"为什么这么做"，不复述代码在做什么；不为未改动代码补注释/类型标注。

## 2. 交付节奏（小任务 → 父任务）

- **提交粒度＝小任务**：每个小任务必须可独立构建、先写测试并看到红、自测全绿、**一次提交**；
  改动量 ≤3 个源文件或 ≤300 行，超了继续拆（拆后再各自单独提交）。
- **父任务＝一个分支 + 一次 `--no-ff` 合并**；分支名 `feat/<父任务ID>-<slug>` / `fix/<父任务ID>-<slug>`；
  合并提交首行固定 `合并 <父任务ID>：<简述>`（钩子对合并提交不要求四节正文）。
- 分支内的提交必须**按字母顺序**推进，每个提交都可构建、测试绿；合并前先 `git rebase main` 并重跑门禁。
- 合并后删除已合并分支；`main` 任何时刻可构建、测试全绿、可运行。

## 3. 提交信息（`.githooks/commit-msg` 强校验）

```
需求: <简述 ≤50 字>
<!-- 或 修复: <简述>；注意是英文冒号 + 空格 -->

为什么做：
<1-3 句，用户视角，说清现象与影响>

做了什么：
- <用户可见的变化 1>

验证：
- <真实跑过的命令> → <真实结果>

同步文档：<文件与章节，或「无」>
任务：<小任务 ID，如 T3.2a>
```

## 4. 测试策略（重要）

- **TDD 固定动作**：先在 `tests/core_tests/test_xxx.cpp` 写期望 → 跑出失败（编译失败也算红）→ 实现最小可行 → 跑绿 → 补边界。
- **不要每次都跑全量**：先评估改动影响面，只跑受影响的用例；**阶段收尾 / 合并前**才跑全量门禁。
- **跑测试不得改代码或文档**：测试期间发现的问题单独记录，再用独立提交修。
- 常规命令：
  ```powershell
  cmake -S . -B build                                   # 新增源文件后必须先配置（CONFIGURE_DEPENDS）
  cmake --build build --config Debug -- /m:1            # 并发会 MSB4166，永远 /m:1
  build\bin\xcap_core_tests.exe --filter=<子串>         # 单测/组件用例
  build\bin\xcap_e2e.exe --scenario=all --exe=build\bin\XCap.exe
  build\bin\xcap_e2e.exe --list
  ```

## 5. 文档同步协议

- 触发：原型与文档冲突 / 技术方案在本机不可行 / 实测需标定参数 / 范围调整 / 原型自身矛盾。
- 登记到计划 §2.1 偏差表（编号 `C-xx`），**文档同步是独立提交**：`需求: 同步 <文档> 与原型差异`；
  同一父任务最多一次；阶段收尾不允许留"待同步"。
- 只有主代理改 `docs/*.md` 与本计划；**不改原型文件**（原型自身有错时先停下来问用户）。

## 6. 真机交互测试（带界面的大任务）

- **阶段收尾 / 较大功能收尾**：必须扮演专业测试工程师，真机运行、真实鼠标键盘、逐屏看图判断是否符合预期，
  发现问题逐条修复（各单独提交）。
- **小任务不做**全套人工交互，但新 UI 至少截一张真机图与原型比对。
- 前提：**屏幕必须解锁**（锁屏下剪贴板用例必失败、SendInput 打不到桌面、截图只有锁屏壁纸）。

## 7. 依赖与目录

- 三方库统一放 `src` 同级的 `3rd/<name>`，以 git 子模块管理；当前只有 `3rd/spdlog`（header-only）。
- 除 spdlog 外不引入第三方二进制依赖（免运行时、免联网）。
- 中间脚本、草稿、调试产物一律放 `%TEMP%`，不进仓库；需要在机器间共享的测试工具放 `.trae/lab/`。

## 8. 实现约定（踩过的坑，务必遵守）

- **几何真值＝物理像素虚拟桌面坐标**；布局常量写 DIP，用 `tok::Scale/RoundToPx` 换算（150% 下不可直接当像素）。
- **每个分层浮层一套 `D2DRenderer`**：D2D 的 DC 渲染目标不可重入，共用会在并发重绘时崩。
- **D2D 在 DC 目标上描边不落像素** → `StrokeRoundRect` 用 4 条 `FillRect` 拼环；图标描边走 Widen 后 `FillGeometry`。
- 分层窗用 `UpdateLayeredWindow(ULW_ALPHA)` + 预乘 alpha；每个浮层 `Show` 结尾都要 `SetWindowPos(HWND_TOPMOST, SWP_NOACTIVATE)`。
- 浮层点击后必须 `OverlayHost::FocusOverlay()` 把键盘焦点抢回遮罩；否则 Esc/Enter/Ctrl+S 全失效。
- 系统模态对话框（另存为）前要临时隐藏置顶浮层，否则被压在下面（C-34）。
- 设置窗**不是分层窗**（后续要放原生 EDIT，分层窗子窗口不参与合成），用 D2D(IGNORE) + BitBlt + DWM 圆角。
- `--test-mode` 下不自动唤起遮罩、不注册真实交互副作用，保证 E2E 可重复；测试通道命令只在该模式下可用。

## 9. Windows / PowerShell 环境坑

- **PowerShell 5 脚本必须存成 UTF-8 带 BOM**，否则中文按 ANSI 读导致解析错误；`.trae/lab/` 下脚本不要用普通文本工具重写（会丢 BOM）。
- **编辑带 BOM 的文件时不要让工具再加一个 BOM**：出现 `C2014/C2143/C2086` 先查文件头是否两个 BOM。
- `LNK1168 无法打开 build\bin\XCap.exe`：先 `Get-Process XCap | Stop-Process -Force`。
- 新增源文件未被编译：`cmake -S . -B build` 重新配置（`file(GLOB ... CONFIGURE_DEPENDS)`）。
- Shell 命令结束会回收子进程：后台启动用 `Invoke-CimMethod Win32_Process Create` 分离；但**这种方式拉起的进程拿不到前台焦点**（`SetForegroundWindow` 被拒），键盘类断言需先点击窗口。
- 截图不含光标：光标状态用 `GetCursorInfo` 断言。
- 150% DPI 下测试进程 / PowerShell 必须 Per-Monitor V2（`SetProcessDpiAwarenessContext(-4)`，且要在加载 GDI+/WinForms 前调用）。
- PowerShell 5 不支持 `&&`、`||`、三元、`??`；`curl` 用 `curl.exe`。

## 10. 禁止事项

- 不擅自扩大范围（超出当前小任务的功能、重构、兼容层）；需要改变交付形态或联网/提权时先停下问用户。
- 不推送远程、不改全局 git 配置、不跳过钩子（`--no-verify`）、不强推 `main`。
- 不删除/弱化已有测试用例来"变绿"；不静默吞异常（关键分支必须有日志）。
- 不在 `docs/*.md` 之外的地方散落设计数值（一律用 `core/DesignTokens.h` 的令牌）。

## 11. 进度以什么为准

- 进度只信**计划 §5 任务表 + 实际 git 历史**；`.trae/documents/XCap-会话上下文-2026-11-30.md` 是交接快照，
  过期时以计划与代码为准，并顺手更新该快照。
