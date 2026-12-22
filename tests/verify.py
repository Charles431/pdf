"""Independent byte/structure checks, crash restart, optional Poppler cross-check."""
from pathlib import Path
from pypdf import PdfReader
import os,sys,subprocess,shutil,time,psutil
build=Path(sys.argv[1]).resolve()
files=build/'fixtures'
def require(ok,msg):
    if not ok:raise AssertionError(msg)
    print('PASS',msg,flush=True)
def invoke(exe,args=(),expected=0):
    log=build/(exe+(''.join(args) or '-run')+'.log')
    start=time.monotonic()
    with log.open('wb') as out:
        proc=subprocess.Popen([build/(exe+'.exe'),files,*args],stdout=out,stderr=out)
        stats=psutil.Process(proc.pid);peak=0
        while proc.poll() is None:
            try:peak=max(peak,stats.memory_info().rss)
            except psutil.Error:pass
            if time.monotonic()-start>75:
                proc.terminate();raise TimeoutError(exe)
            time.sleep(.02)
    print(log.read_text('utf-8',errors='replace').strip())
    require(proc.returncode==expected,exe+' '+' '.join(args)+' exit '+str(expected))
    print('Wall %.3f s, peak sampled working set %.1f MiB'% (time.monotonic()-start,peak/1048576))
os.environ.update(QT_FORCE_STDERR_LOGGING='1',QT_QPA_PLATFORM='offscreen')
invoke('engine_test')
from tempfile import TemporaryDirectory
with TemporaryDirectory(prefix="crash-",dir=build) as tmp:
    os.environ["STUDIO_TEST_CRASH_DIR"]=tmp
    invoke('ui_test',['--crash'],27)
    invoke('ui_test',['--recover'])
    del os.environ["STUDIO_TEST_CRASH_DIR"]
os.environ['QT_SCALE_FACTOR']='1.5'
invoke('ui_test',['--english'])
os.environ['QT_SCALE_FACTOR']='1'
invoke('ui_test')
def count(p):
    return sum(op==b're' for args,op in p.get_contents().operations)
def raster(tag):
    cmd=['pdftoppm','-scale-to','1080','-singlefile','-png',files/(tag+'.pdf'),files/tag]
    subprocess.run(cmd,check=True)
poppler=shutil.which('pdftotext') and shutil.which('pdftoppm')
if poppler:
    from PIL import Image,ImageChops
for name in ['source','rotated']:
    source=PdfReader(files/(name+'.pdf')).pages[0]
    saved=PdfReader(files/(name+'-saved.pdf')).pages[0]
    text=saved.extract_text()
    require(all(w in text for w in ['最新结果：增长 25%','季度报告 2027']) and not any(w in text for w in ['原始文字','Original','Edited']),name+' pypdf text')
    require(source.rotation==saved.rotation,name+' page rotation')
    require(count(saved)==count(source),name+' no inserted rectangle')
    type0=[f.get_object() for f in saved['/Resources']['/Font'].values() if f.get_object().get('/Subtype')=='/Type0']
    require(len(type0)>=2 and all('/ToUnicode' in f for f in type0),name+' independent ToUnicode maps')
    if poppler:
        raster(name);raster(name+'-saved')
        text=subprocess.check_output(['pdftotext','-enc','UTF-8','-layout',files/(name+'-saved.pdf'),'-']).decode('utf-8')
        require('最新结果' in text and '季度报告' in text and '原始文字' not in text and 'Original' not in text,name+' Poppler text')
        a,b=[Image.open(files/(n+'.png')).convert('RGB') for n in (name,name+'-saved')]
        if name=='rotated':a,b=a.rotate(90,expand=True),b.rotate(90,expand=True)
        rect=(0,435,a.width,a.height)
        require(ImageChops.difference(a.crop(rect),b.crop(rect)).getbbox() is None,name+' chart + footer pixels identical')
require('财务报告 98' in PdfReader(files/'testing/编辑副本.pdf').pages[0].extract_text(),'desktop-edited PDF in pypdf')
original=PdfReader(files/'stroke.pdf').pages[0]
updated=PdfReader(files/'stroke-saved.pdf').pages[0]
words=updated.extract_text()
require('年度审核指南' in words and '年度分析报告' not in words and '资料库' in words,'outlined title pypdf text')
require(count(original)==count(updated),'outlined title no inserted rectangle')
if poppler:
    words=subprocess.check_output(['pdftotext','-enc','UTF-8','-layout',files/'stroke-saved.pdf','-']).decode('utf-8')
    require('年度审核指南' in words and '年度分析报告' not in words,'outlined title Poppler text')
    raster('stroke')
    raster('stroke-saved')
    a,b=[Image.open(files/(name+'.png')).convert('RGB') for name in ['stroke','stroke-saved']]
    changed=ImageChops.difference(a,b).getbbox()
    require(changed and changed[0]>=288 and changed[1]>=145 and changed[2]<=510 and changed[3]<=205,
            'outlined title Poppler differences confined to edited text')
layered=PdfReader(files/'layers-saved.pdf')
require('OLDFRAG' not in layered.pages[0].extract_text() and 'OLDFRAG' in layered.pages[1].extract_text(),'same word retained on other page')
require(layered.pages[0].images[0].data==PdfReader(files/'layers.pdf').pages[0].images[0].data,'raster underlay retained')
