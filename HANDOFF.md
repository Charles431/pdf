# PDF Studio · v0.3.0 交接

2026-12-22，Windows 11 x64。当前仓库位于本次工作区 outputs/PDFStudio，分支 codex/v0.3.0。发行标签 v0.3.0 指向 b375c8f，本交接文档为后续提交。继续从本分支 HEAD 开发。保留旧仓库 3e291a2、原件和两个版本的发行文件。勿自动发布或执行旧账号的关机任务。

## 已完成与关键约束

- **公式**　src/formula.cpp、edit.cpp、document.cpp、annotations.cpp 共用离线排版。正文用 Form，批注用带打印标志和正常外观的 FreeText。矢量曲线保证其他阅读器显示，另存源文用于重新编辑。普通文字保留字体子集和 ToUnicode。禁止执行外部宏。
- **批注**　src/reader.cpp、view.cpp 分离局部底图与透明前景。移动时保留上一帧，松手才提交一次，避免整页闪白和撤销历史膨胀。每进程串行调用 PDFium。
- **页内编辑和图片**　src/textpanel.cpp、properties.cpp、edit.cpp、session.cpp 支持浮动工具条、原文替换、拆分合并、图片文件及剪贴板。编辑时优先取文本。不要放宽回读校验、备份和异常恢复，也不要用遮盖替换原文。
- **导航与打印**　src/ruler.cpp、view.cpp、interface.cpp、print.cpp 实现毫米标尺、临时参考线、指针缩放、中键平移和打印预览。参考线仅属视图。打印走最高 300 dpi 位图，保存的公式仍为矢量。
- **发行**　src/batch.cpp、task_worker.cpp、scripts/package.py 绑定同版后台协议和随包中英文模型。未来改版同步更新两个 EXE、协议、模型位置与测试。保持 C++20、Qt Widgets、PDFium 和离线运行。

## 本轮复验

源码根目录用 PowerShell 7 执行。依赖沿用原机缓存，复测会重建合成样本。

```powershell
$deps = (Resolve-Path '../../../../2026-12-20/c-pdf-windows-windows-pdf-pdf/work').Path
$env:PATH = "$deps\poppler\poppler-26.09.0\Library\bin;$env:PATH"
pwsh -NoProfile -File scripts/build.ps1 -Offline -Deps $deps -Build ../../work/release030 -SkipPackage
```

增量构建退出 0，Ninja 无需重编。CTest 9/9 通过，24.72 秒。三组共 300 次拖动事件中整页请求、空白占位均为 0。独立结构和渲染验证、异常恢复、OCR、压缩和图片导出通过。7 个 Python 脚本语法通过，未运行独立静态类型检查。发行清单 15/15 匹配。详见本机 ../../work/handoff-check.log、TEST_REPORT.md 和 docs/evidence/v0.3.0/。

无失败测试。日志有可选 Vulkan 头文件缺失、Poppler 找不到 Symbol 和 ArialUnicode 显示字体的提示。故意异常退出测试出现 QThreadStorage 提示，退出码 27 符合预期，恢复退出 0。

## 已知边界及建议下一步

1. **优先复现连续空格回读失败**。在 tests/math_test.cpp 和 tests/verify_math.py 增加中文、英文及公式相邻空格的保存重开断言，排查 src/edit.cpp 和 src/formula.cpp。当前示例标题用单空格避开该问题。仅支持常见 TeX 子集，公式源文依赖私有字段，扁平化后可能无法重编。
2. **实测 Windows 中文输入法**。在 src/textpanel.cpp 对照 tests/ui_test.cpp，检查候选窗定位、翻页选词、组合期间按 Enter 和跨屏 DPI。现有测试仅发送 Qt 预编辑和提交事件。
3. **补打印及设备验收**。用上级目录的 PDFStudio-0.3.0-examples.pdf 核查 src/print.cpp 的打印范围、边缘裁切、正文和批注。已验证预览，实体出纸和干净 Windows 环境仍未测。
