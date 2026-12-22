"""Provision checked, project-local development files. No machine-wide installation."""
from pathlib import Path
import sys, json, hashlib, urllib.request, shutil, tarfile, zipfile
import py7zr

root=Path(sys.argv[1]).resolve()
root.mkdir(parents=True,exist_ok=True)
archives=json.loads(Path(__file__).with_name('deps.json').read_text('utf-8'))
for name,(url,expected) in archives.items():
    file=root/name
    if not file.exists() and '--offline' not in sys.argv:
        mirrors=[url]
        if url.startswith('https://download.qt.io/'):
            mirrors.append(url.replace('https://download.qt.io','https://mirrors.tuna.tsinghua.edu.cn/qt'))
        for link in mirrors:
            try:
                print('Downloading',link,flush=True)
                temp=file.with_suffix('.part')
                with urllib.request.urlopen(link,timeout=150) as response,temp.open('wb') as dest:
                    shutil.copyfileobj(response,dest)
                temp.replace(file)
                break
            except OSError as e:
                print(e)
    with file.open('rb') as f:
        if hashlib.file_digest(f,'sha256').hexdigest().upper()!=expected:
            raise SystemExit('Checksum mismatch: '+str(file))
    print('Verified',name)
    if name in ('lept.tgz','tess.tgz'):
        folder='leptonica-1.87.0' if name=='lept.tgz' else 'tesseract-5.5.6'
        if not (root/folder/'CMakeLists.txt').exists():
            with tarfile.open(file,'r:gz') as tar: tar.extractall(root,filter='data')
    elif name=='qpdf.zip':
        if not (root/'qpdf-12.4.4-mingw64/bin/qpdf30.dll').exists():
            with zipfile.ZipFile(file) as z: z.extractall(root)
    elif name=='pdfium.tgz' and not (root/'pdfium/bin/pdfium.dll').exists():
        with tarfile.open(file,'r:gz') as tar: tar.extractall(root/'pdfium',filter='data')
    elif name.endswith('.7z'):
        exe='bin/qmake.exe' if name=='qtbase.7z' else 'Tools/mingw1310_64/bin/g++.exe'
        if not (root/'qt'/exe).exists():
            with py7zr.SevenZipFile(file) as archive: archive.extractall(path=root/'qt')
config=root/'qt/bin/qt.conf'
if not config.exists():
    config.write_text('[Paths]\nPrefix=..\n',encoding='ascii')
