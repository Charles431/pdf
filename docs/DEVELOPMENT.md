# 构建、调试与发布

## 可复现的开发环境

本项目以 Windows x64 为目标。基线为 Python 3.13 x64、PowerShell 7、CMake 4.5.1、Ninja 1.13.2、Qt Base 6.10.3 MinGW x64、MinGW-w64 GCC 13.1.0 POSIX SEH、无 V8/XFA 的 PDFium 161.0.8206.0。测试生成样本依赖 Windows 字体等线、微软雅黑和 Arial。Python 仅用于下载、测试与包装。建议工作目录使用较短路径。

0.3.0 沿用 Tesseract 5.5.6 的 LSTM 识别、Leptonica 1.87.0 和 qpdf 12.4.4。依赖安装脚本在项目内校验归档、构建静态识别引擎并使用 qpdf 的 MinGW 动态库。脚本会取得用于测试及独立打包的两份 tessdata_fast 语言模型。选择这一组合是为了复用 Qt 和 PDFium 的图像管道，支持 Windows CPU 离线部署，避免引入额外的推理服务和显卡运行库。没有进行各引擎间的精度排名。

在源码根目录执行以下命令。首次下载开发依赖需要联网，程序运行不需要网络。

```powershell
pwsh -NoProfile -File scripts/build.ps1
```

工具默认位于 .deps，构建位于 build-release。构建脚本生成自制测试文档并运行 CTest、异常退出测试和独立结构核验，最后生成 portable 子目录和 ZIP。若 PATH 中存在 Poppler 的 pdftotext 和 pdftoppm，verify.py 还会检查独立渲染和文字提取。脚本不自动安装这些可选命令。建议保留正常测试流程，排查编译错误时可加 -SkipTests 或 -SkipPackage。重复发布请指定新的 -Destination，脚本会拒绝覆盖非空发布目录。

```powershell
pwsh -NoProfile -File scripts/build.ps1 -Offline -Destination build-release/second
pwsh -NoProfile -File tests/native_smoke.ps1 -Package build-release/second/PDFStudio-0.3.0-win-x64
```

-Offline 需要已准备好的依赖目录。脚本只改变当前进程环境。使用 -Deps、-Build 和 -Destination 可把依赖、构建和交付分离。本机开发分支在独立工作区，继续复用 12 月 20 日的依赖。若两个日期目录位置不变，在本次源码根目录可执行下列命令。

```powershell
$deps = (Resolve-Path '../../../../2026-12-20/c-pdf-windows-windows-pdf-pdf/work').Path
$env:PATH = "$deps\poppler\poppler-26.09.0\Library\bin;$env:PATH"
pwsh -NoProfile -File scripts/build.ps1 -Offline -Deps $deps -Build ../../work/release030 -SkipPackage
```

固定归档、模型和通告的 URL 及 SHA-256 见 scripts/deps.json。开发包镜像有生命周期，建议维护者保存全部匹配归档。在线构建的 Python 直接依赖版本见 scripts/requirements.txt，传递依赖未全部锁定。构建可复现指能够构建和验证同一版本，链接时间戳、随机字体子集前缀和 PDF 元数据会使字节摘要变化。离线模式仍需要 Python 和预备好的 pkgs 目录。

scripts/ocr-build.ps1 用五个编译任务构建 Leptonica 和 Tesseract。关闭了不需要的图像编解码器、训练、旧引擎、远程加载、OpenMP 和预编译头，在 MinGW 下使用普通头文件。此版 Leptonica 静态归档文件名带 .dll，链接后无需将它复制到程序目录。修改识别库版本或构建参数时，应更换依赖目录或同步更新脚本中的就绪标识并重建这两个库。

## 0.3.0 的编辑与渲染

- src/formula.cpp 负责识别分隔符、白名单数学语法、递归盒布局与 QRawFont 路径。公式相对第一行基线按 PDF 点计算，画布和写入共用布局。限制 4096 个 UTF-16 单元、递归深度 40、矩阵列数 32，路径元素、页界和嵌入标志均做检查。
- src/edit.cpp 的 makeBlock 组装独立 Form，普通文字用原有 CID 子集，数学曲线为填充路径。顶层 StudioMath 标记包含可逆 UTF-8 JSON 的 Base64 数据和基线原点。src/document.cpp 将可识别的组合当成单个编辑对象，替换时从原列表移除。保留普通文字的描边、字距恢复和外部像素校验。
- src/annotations.cpp 写入标准 FreeText、打印标志、DA 和带路径的正常外观流，按 PDFium 8206 的资源约定使用透明度。移动时更新 Rect、QuadPoints 或墨迹路径。便笺继续单独处理。
- src/reader.cpp 的 isolate 用独立文档分别渲染局部背景和透明目标。src/view.cpp 只在拖动期间重绘原、新位置，不从 UI 线程调用 PDFium。视图代际和交互序号分别过滤旧回调。保留帧缓存上限 80 MiB，独立于原页面缓存。属性浮层不改变画布宽度。
- src/textpanel.cpp 提供页内 QPlainTextEdit、源文区和浮动工具条。src/ruler.cpp 使用显示方向坐标画刻度和吸附线。src/print.cpp 通过串行任务逐页渲染屏幕预览和打印内容。工作进程参数末尾新增 studio-0.3.0。沿用程序目录内的绝对路径启动，两个 EXE 都含 0.3.0 版本资源。
- 自动化新增 formulas、canvas_math、markup_drag、picture_clipboard 和 ruler_navigation。另运行 tests/verify_math.py，要求 pypdf 和 Pillow，检测到 Poppler 时做第二次独立渲染。tests/verify.py 为每次异常恢复提供隔离目录。测试仅生成合成文档，不访问个人 PDF。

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
| src/batch.*，task_worker.cpp，tasks.h | 非模态工具窗口、进程调度、逐行 JSON 协议、任务暂存与提交、图片导出。 |
| src/ocr.cpp，overlay.cpp，edit.cpp | 文字层判断、识别、坐标和字体映射、不可见 Form 及回读检查。 |
| src/compress.cpp | 递归遍历图像资源、选择重编码、重写对象流及全页校验。 |
| tests/ | 自制样本生成、引擎和 GUI 测试、独立验证、原生启动检查。 |

### 重要约束

1. 画布只接触值对象与图片，不持有 PDFium 指针。主线程在启动和退出时初始化和销毁库。所有文档操作由最大并行度为 1 的专用队列串行处理。工作线程可缓存最近一份只读文档。重建、撤销或切换标签后丢弃过期渲染。搜索每 8 页让出队列。
2. 原始 PDF 点坐标与屏幕点坐标的关系从 FPDF_DeviceToPage 三点推导，覆盖 CropBox 和页面旋转。设备像素按高 DPI 放大。每页渲染不超过约 950 万像素，当前画布的主缓存目标为 80 MiB，另有邻近缩略图。超大文件仍使用内存字节和完整修订快照。
3. 每次修改对独立文档执行。常规西文字体的 ASCII 修改可以原对象写入。其他情况按白名单加载本机字体，用 Windows CreateFontPackage 生成子集，重建 name 表并修正校验和，为每个子集分配独立六字母标识。通过 FPDFText_LoadCidType2Font 和 FPDFText_SetCharcodes 显式构造 CIDToGIDMap 和 ToUnicode，避免不同子集相撞或空格丢失。替换时释放旧对象，并把新对象插到原列表位置。调用 FPDFPage_GenerateContent，然后完整保存到内存。
4. 校验实际重开后的对象数、各文字对象内容、页面提取、删除位置是否残留旧文字和可见版面。对象边缘的自动分隔空白在比较时忽略，内部空白严格匹配。若替换内容包含旧词（例如增加后缀），原区域检查会跳过该子串。光栅对比按最长边 1200 像素，放宽编辑区周围 5 像素，区域外差异超过 60 个像素会回滚。这是启发式保护，不能证明所有图层或屏幕分辨率完全一致。
5. 保存前写入恢复点，历史保留上限为 25 份或约 160 MiB，至少保留两份以便撤销。正式保存将数据写入目标旁临时文件，FlushFileBuffers 后关闭句柄，逐字节复读并尝试打开首尾页。覆盖原件前校验打开时的 SHA-256，复制备份，再调用 MoveFileExW。文件并发写入仍有时间窗口，网络共享和掉电不在已验证范围内。
6. 桌面程序和批处理进程各自独立初始化 PDFium。桌面程序的单线程文档队列与一个后台子进程可以同时工作。每份文件启一个新进程，按页处理，文件间释放识别器和 PDF 资源。任务目录位于输出目录内，父进程在收到成功状态并确认进程正常退出后才将结果改名提交。取消会终止当前子进程，父进程清理本次暂存目录。每个已完成的文件独立保留。

### 对象拆分与合并

reshapeText 在编辑前抓取字形位置。合并要求两个对象在内容流中相邻、基线一致、字体和样式相符，并且间距合理。拆分时保留原文局部基线坐标，换行时沿局部纵轴平移第二段并检查它与其他文字的相交情况。按对象更新显示列表，回读后逐字核对位置、对象内容与描边，再比较页面内外像素。一个操作只占一份修订。PageTransition 将本地书签随插删、调序和撤销重做一起更新。

### 识别及压缩

识别按设备显示方向渲染不含批注的灰度输入。已有有效字母或数字的正文页会跳过。若有效文字不超过 24 字且全部落在页顶或页底 10% 内，同时有覆盖正文一半以上的顶层图片，则只对图像中间区域识别。逐页复用识别器，平均置信度为零时补做稀疏文字识别。每页创建一个字体子集，按行将文字映射回原始页面坐标。qpdf 在原内容前引入独立 Form，使用不可见的文字绘制模式 3，避免重建原页字体与绘图命令。回读后验证去除空白的文本摘要及 115 dpi 目标下页面逐像素一致。

压缩以间接对象编号去重，遍历页面和最多 12 层表单资源。对合格的位图尝试降采样和 JPEG 编码，非 JPEG 输入同时考虑 Flate 无损编码。只替换至少约节省 2% 的图像流。启用压缩对象流，删除未引用对象。检查页数、目录标题及目标、每页文字、批注数量、旋转和尺寸，并用最长边 720 像素的缩略图计算平均通道差。三档允许值依次为 4、8、14。此检查不能覆盖小字、细线或每个表单控件的变化。

tests/verify_tasks.py 会执行真实后台程序，用 pypdf 和 Pillow 解析输出，若找到 Poppler 则交叉核验渲染与搜索。参数依次为构建目录、含 traineddata 的目录、可选的已解压发行目录。tests/ui_test.cpp 的 --batch 模式覆盖界面操作和临时文件生命周期。测试日志的内存值为采样工作集。

### Word 标题与字距回归

0.1.1 允许实线填充加描边（`2 Tr`）。读取填充与描边颜色、线宽、端点和连接样式，重写后重新打开核对。虚线、不可见或带文字裁剪的模式继续锁定。PDFium 重建页面时可能丢失 `Tc` 字距，因此在生成前记录每个有效字形的起点。用文本矩阵的逆变换换算到局部坐标，排除推测空白、非水平基线与非递增序列。生成后先回读，只有单行文字的起点确实变动时才用 `FPDFText_SetPositions` 恢复位置。未改动的相邻对象要求文字相同，替换的目标要求自动匹配、字号不变且新旧内容为等长汉字。最终继续执行文字、描边和编辑区外渲染校验。额外回读可能增加大文件的编辑耗时。

`tests/fixtures.py` 生成不依赖外部文档的 `stroke.pdf`。运行 `ctest --test-dir build-release -R "outlined_title|engine" --output-on-failure` 可复测。完整脚本还执行独立的 pypdf 检查，检测到 Poppler 时增加独立图像差分。

## 发布检查

- 依赖更新后重新核对 API、上游安全公告、许可与 SBOM。PDFium 具有实验接口，不能仅凭 DLL 文件名更换版本。
- 运行干净编译、CTest、verify.py、verify_tasks.py 和独立 Windows 启动检查，再对 Windows 10/11 干净镜像、不同缩放和中文输入法做人工回归。
- 同一发布页面放置应用 ZIP、可选 OCR 语言包、自有代码源码 ZIP、对应 Qt 源码归档及 SHA-256。保留 LGPL 和运行库通告，不得将库锁定为不可替换。脚本从白名单打包，不带测试文档、开发工具、系统字体或个人配置。
- 发布前检查项目名称、许可、代码签名与安全隔离。当前仓库仅在本地初始化，没有创建远程服务或上传文件。
