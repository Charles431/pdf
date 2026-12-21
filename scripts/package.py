"""Assemble an allow-listed Release tree. No SDK, Python, fonts or test PDFs shipped."""
from pathlib import Path
import sys, shutil, hashlib, tarfile, re, json
deps,build,out=[Path(v).resolve() for v in sys.argv[1:4]]
root=Path(__file__).resolve().parents[1]
qt=deps/'qt'
mw=qt/'Tools/mingw1310_64'
package=out/'PDFStudio-0.1.1-win-x64'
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
copy(deps/'pdfium/bin/pdfium.dll')
for dll in ['Qt6Core','Qt6Gui','Qt6Widgets']:copy(qt/'bin'/(dll+'.dll'))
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
shutil.copyfile(src,out/'qtbase-everywhere-src-6.10.3.tar.xz')
zipname=shutil.make_archive(str(package),'zip',root_dir=out,base_dir=package.name)
print('Packaged',zipname)
