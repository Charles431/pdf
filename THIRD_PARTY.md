# Third-party notices / 第三方组件

本项目自有源代码采用 MIT。发行包包含可独立替换的库。下面的清单记录实际选用的分发路径及其限制，不授予第三方商标权。公开发布前应按最终二进制复核通告、源码可得性和目标发布渠道的条款。

| 运行时 | 采用的许可与用途 | 随包材料 |
|---|---|---|
| [Tesseract 5.5.6](https://github.com/tesseract-ocr/tesseract/tree/5.5.6) | Apache-2.0。由官方源码构建静态 LSTM 引擎，使用 C++ API 和本地图像，编入后台程序。 | licenses/tesseract/LICENSE |
| [Leptonica 1.87.0](https://github.com/DanBloomberg/leptonica/tree/1.87.0) | BSD 两条款。以灰度像素输入，静态链接。 | licenses/leptonica/leptonica-license.txt |
| [qpdf 12.4.4](https://github.com/qpdf/qpdf/releases/tag/v12.4.4) | Apache-2.0。使用官方 mingw64 发行包的 C API 和 qpdf30.dll 处理对象流、图像以及 OCR 资源。保留上游 NOTICE 和 OpenSSL、JPEG、zlib 许可材料。 | licenses/qpdf |
| [tessdata_fast](https://github.com/tesseract-ocr/tessdata_fast/tree/87416418657359cb625c412a48b6e1d6d41c29bd) | Apache-2.0，完整版及独立可选包，官方 chi_sim、eng 模型。 | licenses/tessdata_fast/LICENSE 与 PDFStudio-OCR-0.3.0/LICENSE |
| [Qt Print Support 6.10.3](https://doc.qt.io/qt-6/qtprintsupport-index.html) | 使用既有 Qt Base 内的 Qt6PrintSupport.dll，动态链接，选 LGPL-3.0-only。用于 Windows 打印对话框。许可、源码与替换方式同下。 | licenses/qt |
| [Qt Base 6.10.3](https://doc.qt.io/qt-6.10/licensing.html) | 动态使用 LGPL-3.0-only 选项的 Qt Core、Gui、Widgets 及 qwindows、qjpeg、qico。Qt 自带的第三方代码按各自许可。未引入 Qt PDF、WebEngine 或需付费授权的模块。 | licenses/qt 包含 LGPL、GPL、Qt 许可目录、归属文件、构建选项、Qt Base SPDX 清单。清单覆盖上游整个基础包，实际安装范围以上述 DLL 为准。 |
| [PDFium 161.0.8206.0](https://pdfium.googlesource.com/pdfium/+/refs/heads/main/LICENSE) | BSD 风格三条款及其子组件许可。使用 [bblanchon 的 8206 Windows x64 构建](https://github.com/bblanchon/pdfium-binaries/releases/tag/chromium%2F8206)，包装项目 MIT。V8、XFA 均关闭。 | licenses/pdfium 原样保留包装许可及 PDFium、FreeType、HarfBuzz、ICU、JPEG、OpenJPEG、PNG、zlib 等上游通告。 |
| [MinGW-w64 GCC 13.1.0](https://gcc.gnu.org/onlinedocs/libstdc++/manual/license.html) | libgcc、libstdc++ 按 GPLv3 加 GCC Runtime Library Exception 3.1。MinGW-w64 运行时和 winpthreads 依各自宽松许可。 | licenses/gcc、licenses/mingw-w64、licenses/winpthreads |
| Windows 自带字体与 FontSub | Windows 系统服务。程序使用本机已安装的白名单字体，不随软件分发微软字体文件。运行时检查 OS/2 fsType，拒绝受限、只读、位图或禁止子集化的字体。 | 用户仍应确认所选字体在其场景中的嵌入权利，尤其是对外分发可编辑文件时。 |

Portions of this software are copyright © The FreeType Project (www.freetype.org). All rights reserved.
This software is based in part on the work of the Independent JPEG Group.

## 0.3.0 新增使用范围

- 数学解析及排版由本项目实现，无额外公式解释器、字体文件或网络依赖。Qt QRawFont 从本机白名单读取 Times New Roman、斜体、Segoe UI Symbol、等线等字形，按 OS/2 标志检查后生成文档中的矢量外观。正文仍用原字体子集链路。安装包不含 Windows 系统字体，不能从本程序许可推定任意第三方字体均可再分发。参阅 [Microsoft 字体使用与文档嵌入](https://learn.microsoft.com/en-us/typography/fonts/font-faq) 和 [fsType 规范](https://learn.microsoft.com/en-us/typography/opentype/spec/os2#fstype)。
- Qt Print Support 来自 scripts/deps.json 锁定的 6.10.3 归档。已核对该版本 qprinter.h 的 SPDX 可选许可和上游模块说明。DLL 的 SHA-256 为 BEF1D5AED0CF9EE50FEE48FB8484E130D65728E19138EA1CE005F88A3ACE5135。仅在组装本次发行包时验证，运行时不检查 DLL 摘要。保持动态替换，随附通告并配套提供对应 Qt 源码。没有引入 Qt PDF、WebEngine 或商业专用模块。

## Qt library replacement and source

This program uses unmodified Qt libraries under the GNU Lesser General Public License version 3. You may replace these DLLs and plugins with interface-compatible modified versions. Reverse engineering to debug those modifications is permitted. The license texts are under licenses/qt/LICENSES. No signature or integrity lock is imposed by PDF Studio on replacement libraries.

发行时在应用 ZIP 同一下载位置一并提供 **qtbase-everywhere-src-6.10.3.tar.xz**，其中包含这份 Qt 基础模块对应的上游源码与构建脚本。随包 config_qtbase.opt、config_qtbase.summary 记录上游配置。可用匹配的 MinGW 13.1、CMake、Ninja 构建共享库并替换同名 DLL。不要向接收者附加禁止更换库或阻碍调试这些修改的限制。[Qt 官方对应源码](https://download.qt.io/archive/qt/6.10/6.10.3/submodules/qtbase-everywhere-src-6.10.3.tar.xz) · [LGPL 分发说明](https://www.qt.io/development/open-source-lgpl-obligations)

## 构建和测试工具

CMake（BSD-3-Clause）、Ninja（Apache-2.0）、Git（GPL）、Python（PSF）、py7zr（LGPL-2.1-or-later）、Pillow（HPND）、reportlab（BSD）、pypdf（BSD）、cryptography（Apache-2.0 或 BSD）、psutil（BSD）、Qt Test（LGPL 选项）、clang-format（Apache-2.0 with LLVM exceptions）与可选的独立进程 Poppler（GPL）均不打包进应用。测试样本在本机生成。PDFium 的实验接口锁定构建号，升级需重新跑互操作验证。

[Windows 字体子集接口](https://learn.microsoft.com/en-us/windows/win32/api/fontsub/nf-fontsub-createfontpackage) · [OpenType 嵌入标志](https://learn.microsoft.com/en-us/typography/opentype/spec/os2#fstype) · [Qt 平台矩阵](https://doc.qt.io/qt-6.10/supported-platforms.html)
