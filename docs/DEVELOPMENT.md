# 构建、调试与发布

## 可复现的开发环境

本项目以 Windows x64 为目标。基线为 Python 3.13 x64、CMake 4.5.1、Ninja 1.13.2、Qt Base 6.10.3 MinGW x64、MinGW-w64 GCC 13.1.0 POSIX SEH、无 V8/XFA 的 PDFium 161.0.8206.0。测试用中文字体依赖 Windows 的等线（Deng.ttf），可选字族按本机情况跳过。Python 仅用于下载、测试与包装。构建入口是 PowerShell 7。建议工作目录使用较短路径。

在源码根目录执行以下命令。首次下载开发依赖需要联网，程序运行不需要网络。

```powershell
pwsh -NoProfile -File scripts/build.ps1
```

工具默认位于 .deps，构建位于 build-release。构建脚本生成自制测试文档并运行 CTest、异常退出测试和独立结构核验，最后生成 portable 子目录和 ZIP。若 PATH 中存在 Poppler 的 pdftotext 和 pdftoppm，verify.py 还会检查独立渲染和文字提取。脚本不自动安装这些可选命令。建议保留正常测试流程，排查编译错误时可加 -SkipTests 或 -SkipPackage。重复发布请指定新的 -Destination，脚本会拒绝覆盖非空发布目录。

```powershell
pwsh -NoProfile -File scripts/build.ps1 -Offline -Destination build-release/second
pwsh -NoProfile -File tests/native_smoke.ps1 -Package build-release/second/PDFStudio-0.1.1-win-x64
```

-Offline 需要已准备好的依赖目录。脚本只改变当前进程环境。使用 -Deps、-Build 和 -Destination 可把依赖、构建和交付分离。本次工作区直接复用项目旁的 work。若在原工作区的源码目录继续开发，可执行下列命令。

```powershell
pwsh -NoProfile -File scripts/build.ps1 -Offline -Deps ../../work -Build ../../work/repro -SkipPackage
```

固定归档及 SHA-256 见 scripts/deps.json。依赖程序从 Qt 官方与备用开源镜像、PDFium 构建仓库下载，先校验再解包。开发包镜像有生命周期，建议维护者保存四份匹配归档。在线构建的 Python 直接依赖版本见 scripts/requirements.txt，传递依赖未全部锁定。构建可复现指能够构建和验证同一版本，链接时间戳、随机字体子集前缀、PDF 元数据会使字节摘要变化。

## 模块边界

| 模块 | 责任 |
|---|---|
| src/document.* | PDFium 生命周期、带源字节所有权的文档、对象与坐标、光栅化、序列化。 |
| src/edit.cpp | 文字替换与删除、图片插入、变换、TrueType 子集及显式 CID 映射、重开后校验。 |
| src/features.h，reader.cpp | 纯数据接口、目录、搜索、可见页快照、字形与文字选择。 |
| src/annotations.cpp，pages.cpp | 原生 PDF 批注增删改、页面操作。 |
| src/storage.cpp | 文件读取、同目录临时写入、校验、备份与原子替换、恢复点。 |
| src/jobs.h，view.* | 单工作线程、带代际标识的渲染、可见页 LRU 缓存、鼠标手势。 |
| src/window.h，interface.cpp，session.cpp，properties.cpp | 主窗口、导航、标签、操作历史、命令、属性面板和本地配置。 |
| tests/ | 自制样本生成、引擎和 GUI 测试、独立验证、原生启动检查。 |

### 重要约束

1. 画布只接触值对象与图片，不持有 PDFium 指针。主线程在启动和退出时初始化和销毁库。所有文档操作由最大并行度为 1 的专用队列串行处理。工作线程可缓存最近一份只读文档。重建、撤销或切换标签后丢弃过期渲染。搜索每 8 页让出队列。
2. 原始 PDF 点坐标与屏幕点坐标的关系从 FPDF_DeviceToPage 三点推导，覆盖 CropBox 和页面旋转。设备像素按高 DPI 放大。每页渲染不超过约 950 万像素，当前画布的缓存目标为 80 MiB，另有邻近缩略图。超大文件仍使用内存字节和完整修订快照。
3. 每次修改对独立文档执行。常规西文字体的 ASCII 修改可以原对象写入。其他情况按白名单加载本机字体，用 Windows CreateFontPackage 生成子集，重建 name 表并修正校验和，为每个子集分配独立六字母标识。通过 FPDFText_LoadCidType2Font 和 FPDFText_SetCharcodes 显式构造 CIDToGIDMap 和 ToUnicode，避免不同子集相撞或空格丢失。替换时释放旧对象，并把新对象插到原列表位置。调用 FPDFPage_GenerateContent，然后完整保存到内存。
4. 校验实际重开后的对象数、各文字对象内容、页面提取、删除位置是否残留旧文字和可见版面。对象边缘的自动分隔空白在比较时忽略，内部空白严格匹配。若替换内容包含旧词（例如增加后缀），原区域检查会跳过该子串。光栅对比按最长边 1200 像素，放宽编辑区周围 5 像素，区域外差异超过 60 个像素会回滚。这是启发式保护，不能证明所有图层或屏幕分辨率完全一致。
5. 保存前写入恢复点，历史保留上限为 25 份或约 160 MiB，至少保留两份以便撤销。正式保存将数据写入目标旁临时文件，FlushFileBuffers 后关闭句柄，逐字节复读并尝试打开首尾页。覆盖原件前校验打开时的 SHA-256，复制备份，再调用 MoveFileExW。文件并发写入仍有时间窗口，网络共享和掉电不在已验证范围内。
6. 后续 OCR 可通过实现接受 Frame 图像、返回按 PDF 坐标标注的识别结果接入独立工作队列，提交前复用 mutation 与回读验证。压缩可提供 Source 到候选 QByteArray 的独立转换并增加全页差异检查。当前不加载相应模型或库。

### Word 标题与字距回归

0.1.1 允许实线填充加描边（`2 Tr`）。读取填充与描边颜色、线宽、端点和连接样式，重写后重新打开核对。虚线、不可见或带文字裁剪的模式继续锁定。PDFium 重建页面时可能丢失 `Tc` 字距，因此在生成前记录每个有效字形的起点。用文本矩阵的逆变换换算到局部坐标，排除推测空白、非水平基线与非递增序列。生成后先回读，只有单行文字的起点确实变动时才用 `FPDFText_SetPositions` 恢复位置。未改动的相邻对象要求文字相同，替换的目标要求自动匹配、字号不变且新旧内容为等长汉字。最终继续执行文字、描边和编辑区外渲染校验。额外回读可能增加大文件的编辑耗时。

`tests/fixtures.py` 生成不依赖外部文档的 `stroke.pdf`。运行 `ctest --test-dir build-release -R "outlined_title|engine" --output-on-failure` 可复测。完整脚本还执行独立的 pypdf 检查，检测到 Poppler 时增加独立图像差分。

## 发布检查

- 依赖更新后重新核对 API、上游安全公告、许可与 SBOM。PDFium 具有实验接口，不能仅凭 DLL 文件名更换版本。
- 运行干净编译、CTest、verify.py 和独立 Windows 启动检查，再对 Windows 10/11 干净镜像、不同缩放和中文输入法做人工回归。
- 同一发布页面放置应用 ZIP、自有代码源码 ZIP、对应 Qt 源码归档及 SHA-256。保留 LGPL 和运行库通告，不得将库锁定为不可替换。脚本从白名单打包，不带测试文档、开发工具、系统字体或个人配置。
- 发布前检查项目名称、许可、代码签名与安全隔离。当前仓库仅在本地初始化，没有创建远程服务或上传文件。
