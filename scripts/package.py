"""Assemble an allow-listed Release tree. No SDK, Python, fonts or test PDFs shipped."""
from pathlib import Path
import sys, shutil, hashlib, tarfile, re, json
deps,build,out=[Path(v).resolve() for v in sys.argv[1:4]]
root=Path(__file__).resolve().parents[1]
qt=deps/'qt'
mw=qt/'Tools/mingw1310_64'
package=out/'PDFStudio-0.3.1-win-x64'
models=out/'PDFStudio-OCR-0.3.1'
# Catch __FILE__ strings from a stale third-party SDK before packaging.
for executable in ('PDFStudio.exe','PDFStudioWorker.exe'):
    binary=(build/executable).read_bytes().lower()
    for directory in (deps,root,build,Path.home()):
        for prefix in (str(directory),directory.as_posix()):
            if len(prefix)>4 and any(prefix.lower().encode(codec) in binary for codec in ('utf-8','utf-16-le')):
                raise SystemExit(f'Build path found in {executable}. Rebuild with file prefix mapping.')
    del binary
if models.exists() or (out/(models.name+'.zip')).exists() or (out/(package.name+'.zip')).exists():
    raise SystemExit('Use a fresh destination for this version')
if package.exists() and any(package.iterdir()):
    raise SystemExit('Use a fresh output folder. Existing files will not be overwritten: '+str(package))
package.mkdir(parents=True,exist_ok=True)
notices=package/'licenses'
notices.mkdir(exist_ok=True)
def copy(src,rel=''):
    dst=package/rel
    dst.mkdir(parents=True,exist_ok=True)
    shutil.copy2(src,dst/src.name)
copy(build/'PDFStudio.exe')
copy(build/'PDFStudioWorker.exe')
copy(build/'qpdf30.dll')
copy(deps/'tesseract-5.5.6/LICENSE','licenses/tesseract')
copy(deps/'leptonica-1.87.0/leptonica-license.txt','licenses/leptonica')
for name in ['qpdf-LICENSE.txt','qpdf-NOTICE.txt','openssl-LICENSE.txt','jpeg-LICENSE.md','jpeg-README.ijg','zlib-LICENSE.txt']:
    copy(deps/name,'licenses/qpdf')
copy(deps/'pdfium/bin/pdfium.dll')
if hashlib.sha256((qt/'bin/Qt6PrintSupport.dll').read_bytes()).hexdigest().upper()!='BEF1D5AED0CF9EE50FEE48FB8484E130D65728E19138EA1CE005F88A3ACE5135':
    raise SystemExit('Unexpected QtPrintSupport binary')
for dll in ['Qt6Core','Qt6Gui','Qt6Widgets','Qt6PrintSupport']:copy(qt/'bin'/(dll+'.dll'))
for dll in ['libgcc_s_seh-1','libstdc++-6','libwinpthread-1']:copy(mw/'bin'/(dll+'.dll'))
for file in ['platforms/qwindows.dll','imageformats/qjpeg.dll','imageformats/qico.dll']:
    copy(qt/'plugins'/file,Path(file).parent)
(package/'qt.conf').write_text('[Paths]\nPrefix=.\nPlugins=.\n','ascii')
for name in ['LICENSE','README.md','THIRD_PARTY.md']:copy(root/name)
copy(deps/'pdfium/LICENSE','licenses/pdfium')
for p in (deps/'pdfium/licenses').iterdir():copy(p,'licenses/pdfium')
for part in ['gcc','mingw-w64','winpthreads']:
    for p in (mw/'licenses'/part).glob('COPYING*'):copy(p,'licenses/'+part)
copy(qt/'sbom/qtbase-6.10.3.spdx','licenses/qt')
copy(qt/'config_qtbase.opt','licenses/qt')
copy(qt/'config_qtbase.summary','licenses/qt')
src=deps/'qtbase-src.tar.xz'
expected=json.loads(Path(__file__).with_name('deps.json').read_text('utf-8'))[src.name][1]
with src.open('rb') as f:
    if hashlib.file_digest(f,'sha256').hexdigest().upper()!=expected:
        raise SystemExit('Qt source digest mismatch')
# Preserve notices even for Qt bundled sources compiled into other Qt DLLs.
with tarfile.open(src,'r|xz') as tar:
    for item in tar:
        if not item.isfile():continue
        name=item.name.partition('/')[2]
        p=Path(name)
        if not (name.startswith('LICENSES/') or (name.startswith(('src/','util/gradientgen/')) and
            re.search(r'license|licence|^COPYING|copyright|README\.ijg|qt_attribution\.json|^FTL\.TXT',p.name,re.I))):continue
        dest=(notices/'qt'/p).resolve()
        if not dest.is_relative_to(notices/'qt'):raise ValueError('Invalid archive path')
        dest.parent.mkdir(parents=True,exist_ok=True)
        dest.write_bytes(tar.extractfile(item).read())
qt_source=out/'qtbase-everywhere-src-6.10.3.tar.xz'
if not qt_source.exists():
    shutil.copyfile(src,qt_source)
elif hashlib.sha256(qt_source.read_bytes()).hexdigest().upper()!=expected:
    raise SystemExit('Different Qt archive already present')
for lang in ('chi_sim','eng'):
    copy(deps/(lang+'.traineddata'),'tessdata')
copy(deps/'LICENSE','licenses/tessdata_fast')
zipname=shutil.make_archive(str(package),'zip',root_dir=out,base_dir=package.name)
print('Packaged',zipname)
(models/'tessdata').mkdir(parents=True)
for lang in ('chi_sim','eng'):
    shutil.copy2(deps/(lang+'.traineddata'),models/'tessdata')
shutil.copy2(deps/'LICENSE',models/'LICENSE')
(models/'README.txt').write_text(
    'Tesseract tessdata_fast · Apache-2.0\nhttps://github.com/tesseract-ocr/tessdata_fast/tree/87416418657359cb625c412a48b6e1d6d41c29bd\n'
    '将整个目录与 PDFStudio-0.3.1-win-x64 并排解压，或在工具 → 文字识别 OCR → 导入模型中选择 tessdata 内的文件。\n'
    'Extract beside the app folder or use Tools > Offline OCR > Import models and select the files in tessdata.\n','utf-8-sig')
print('Packaged',shutil.make_archive(str(models),'zip',root_dir=out,base_dir=models.name))
