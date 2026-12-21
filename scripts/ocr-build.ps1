param([Parameter(Mandatory=$true)][string]$Deps)
$ErrorActionPreference="Stop"
$Deps=[IO.Path]::GetFullPath($Deps)
$dest="$Deps/ocr-sdk"
$sourceRoot=$Deps.Replace('\','/')
function Invoke-OcrBuild([string]$Source,[string]$Folder,[string[]]$Flags) {
    cmake -S "$Deps/$Source" -B "$Deps/$Folder" -G Ninja "-DCMAKE_INSTALL_PREFIX=$dest" "-DCMAKE_PREFIX_PATH=$dest" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF "-DCMAKE_POLICY_VERSION_MINIMUM=3.5" @Flags
    if ($LASTEXITCODE){throw "$Source configure failed"}
    cmake --build "$Deps/$Folder" --parallel 5
    if ($LASTEXITCODE){throw "$Source build failed"}
    cmake --install "$Deps/$Folder"
    if ($LASTEXITCODE){throw "$Source install failed"}
}
# Qt/PDFium supply raw grayscale buffers. No image codecs or remote loaders are needed.
Invoke-OcrBuild leptonica-1.87.0 lept-build @(
    '-DSW_BUILD=OFF','-DBUILD_PROG=OFF','-DENABLE_ZLIB=OFF','-DENABLE_PNG=OFF','-DENABLE_GIF=OFF',
    '-DENABLE_JPEG=OFF','-DENABLE_TIFF=OFF','-DENABLE_WEBP=OFF','-DENABLE_OPENJPEG=OFF')
Invoke-OcrBuild tesseract-5.5.6 tess-build @(
    # Keep installation paths and the local account name out of diagnostic strings.
    "-DCMAKE_CXX_FLAGS=-DTESSERACT_DISABLE_DEBUG_FONTS -ffile-prefix-map=`"$sourceRoot`"=.",
    '-DENABLE_PRECOMPILED_HEADERS=OFF','-DOPENMP_BUILD=OFF','-DGRAPHICS_DISABLED=ON','-DDISABLED_LEGACY_ENGINE=ON','-DBUILD_TRAINING_TOOLS=OFF',
    '-DDISABLE_ARCHIVE=ON','-DDISABLE_CURL=ON','-DDISABLE_TIFF=ON','-DENABLE_NATIVE=OFF','-DENABLE_CCACHE=OFF')
Set-Content -LiteralPath "$dest/ready-5.5.6-1.87.0-mapped" -Value 'raw-grayscale-v2'
