param([string]$Deps = "", [string]$Build = "", [string]$Destination = "",
      [switch]$Offline, [switch]$SkipTests, [switch]$SkipPackage)
$ErrorActionPreference = "Stop"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
if (!$Deps) { $Deps = Join-Path $Root ".deps" }
if (!$Build) { $Build = Join-Path $Root "build-release" }
if (!$Destination) { $Destination = Join-Path $Build "portable" }
$Deps = [IO.Path]::GetFullPath($Deps)
$Build = [IO.Path]::GetFullPath($Build)
$Destination = [IO.Path]::GetFullPath($Destination)
function Confirm-ToolSuccess { if ($LASTEXITCODE -ne 0) { throw "Tool exited with $LASTEXITCODE" } }
$Packages = Join-Path $Deps "pkgs"
$env:PYTHONPATH = $Packages
$env:PYTHONUTF8 = "1"
if (!$Offline) {
    if (!(Test-Path "$Packages\cmake\data\bin\cmake.exe")) {
        python -m pip install --disable-pip-version-check --target $Packages -r "$PSScriptRoot\requirements.txt"
        Confirm-ToolSuccess
    }
    python "$PSScriptRoot\dependencies.py" $Deps
    Confirm-ToolSuccess
} else {
    python "$PSScriptRoot\dependencies.py" $Deps --offline
    Confirm-ToolSuccess
}
$Qt = Join-Path $Deps "qt"
$env:PATH = "$Qt\Tools\mingw1310_64\bin;$Qt\bin;$Deps\pdfium\bin;$Packages\cmake\data\bin;$Packages\bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$Qt\plugins"
$env:QT_QPA_PLATFORM = "offscreen"
$env:QT_FORCE_STDERR_LOGGING = "1"
$env:QT_QPA_FONTDIR = "$Build\test-fonts"
if (!(Test-Path -LiteralPath "$Deps/ocr-sdk/ready-5.5.6-1.87.0-mapped")) {
    & "$PSScriptRoot/ocr-build.ps1" -Deps $Deps
}
New-Item -ItemType Directory -Force -Path $env:QT_QPA_FONTDIR | Out-Null
$Testing = if ($SkipTests) { "OFF" } else { "ON" }
cmake -S $Root -B $Build -G Ninja "-DCMAKE_BUILD_TYPE=Release" "-DCMAKE_PREFIX_PATH=$Qt" "-DPDFium_DIR=$Deps\pdfium" "-DSTUDIO_DEPS=$Deps" "-DBUILD_TESTING=$Testing"
Confirm-ToolSuccess
cmake --build $Build --parallel 5
Confirm-ToolSuccess
if (!$SkipTests) {
    python "$Root\tests\fixtures.py" "$Build\fixtures"
    Confirm-ToolSuccess
    ctest --test-dir $Build --output-on-failure
    Confirm-ToolSuccess
    python "$Root\tests\verify.py" $Build
    Confirm-ToolSuccess
    python "$Root\tests\verify_math.py" $Build
    Confirm-ToolSuccess
    python "$Root\tests\verify_tasks.py" $Build $Deps
    Confirm-ToolSuccess
}
if (!$SkipPackage) {
    python "$PSScriptRoot\package.py" $Deps $Build $Destination
    Confirm-ToolSuccess
}
