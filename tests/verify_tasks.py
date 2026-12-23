"""Run actual stage-2 workers and verify the serialized files with independent readers."""
from pathlib import Path
from tempfile import TemporaryDirectory
from PIL import Image, ImageChops
from pypdf import PdfReader
from pypdf.generic import ContentStream
import hashlib
import json
import os
import psutil
import shutil
import subprocess
import sys
import time

build, models = map(lambda x: Path(x).resolve(), sys.argv[1:3])
fixtures = build / "fixtures"
exe = (Path(sys.argv[3]).resolve() if len(sys.argv)>3 else build) / "PDFStudioWorker.exe"
sample = fixtures / "mixed-scan.pdf"
truth = "中文识别测试\n年度报告\n财务数据\nPDF Studio 2026\nHello World\nDocument number 12345"

def require(value, message):
    if not value:
        raise AssertionError(message)
    print("PASS", message, flush=True)

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def run(tool, source, output, option, pages="all", expect_error=False, directory=models):
    original = digest(source)
    start = time.perf_counter()
    proc = subprocess.Popen([exe,tool,source,output,pages,option,directory,"0","en","studio-0.3.2"],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    memory = psutil.Process(proc.pid)
    peak = 0
    while proc.poll() is None:
        try:
            peak = max(peak,memory.memory_info().rss)
        except psutil.Error:
            pass
        if time.perf_counter()-start>100:
            proc.kill()
            raise TimeoutError(tool)
        time.sleep(.01)
    stdout, stderr = proc.communicate()
    duration = time.perf_counter()-start
    if stderr:
        print(stderr.decode("utf-8","replace")[:500])
    events = [json.loads(s) for s in stdout.splitlines() if s.strip()]
    assert events and digest(source)==original, (proc.returncode,tool)
    result = events[-1]
    if expect_error:
        require(proc.returncode==1 and "error" in result and not output.exists(), "error reported: "+result.get("error",""))
        return events
    assert proc.returncode==0 and result.get("finished"), events
    assert (output.exists() and result["output"]>0) or (not output.exists() and result["changed"]==0)
    print("BENCH",tool,source.name,option,pages,"input",result["input"],"output",result["output"],
          "worker_ms",result["ms"],"wall_ms",round(duration*1000),"peak_MiB",round(peak/1048576,1),flush=True)
    return events

def distance(a,b):
    row=list(range(len(b)+1))
    for i,c in enumerate(a,1):
        previous,row=row,[i]
        for j,d in enumerate(b,1):
            row.append(min(previous[j]+1,row[-1]+1,previous[j-1]+(c!=d)))
    return row[-1]

def visual(path,index,folder):
    stem=folder/(path.stem+str(index))
    subprocess.run(["pdftoppm","-scale-to","1600","-f",str(index),"-singlefile","-png",path,stem],check=True)
    return Image.open(str(stem)+".png").convert("RGB")

with TemporaryDirectory(dir=build) as tmp:
    root=Path(tmp)
    searchable=root/"搜索结果.pdf"
    events=run("ocr",sample,searchable,"chi_sim+eng")
    result=events[-1]
    require((result["changed"],result["skipped"],result["warnings"])==(2,1,1),"two scans, one text page, one empty-page warning")
    existing=PdfReader(sample)
    saved=PdfReader(searchable)
    for index in (0,2):
        page=saved.pages[index]
        words=page.extract_text().strip()
        ref=truth.replace("\n","")
        errors=distance(ref,words.replace("\n",""))
        print("OCR",index+1,"confidence",events[index+1]["confidence"],"edits",errors,"characters",len(ref),"CER",errors/len(ref))
        require(errors==0 and "中文识别测试" in words and "Hello World" in words, "ground truth matches OCR text after reopening")
        require(page.rotation==existing.pages[index].rotation and page.images[0].data==existing.pages[index].images[0].data,"original scan and rotation retained")
        overlay=page["/Resources"]["/XObject"]["/StudioText"]
        require(any(op==b"Tr" and vals[0]==3 for vals,op in ContentStream(overlay,saved).operations),"invisible text present")
        require(existing.pages[index].get_contents().get_data() in page.get_contents().get_data() and
                "/F1" in page["/Resources"]["/Font"],"source stream and original font resource retained")
        if shutil.which("pdftoppm"):
            require(not ImageChops.difference(visual(sample,index+1,root),visual(searchable,index+1,root)).getbbox(),"Poppler pixel equality")
    require(saved.pages[1].extract_text()==existing.pages[1].extract_text(),"existing text kept once")
    if shutil.which("pdftotext"):
        s=subprocess.check_output(["pdftotext","-enc","UTF-8","-layout",searchable,"-"]).decode("utf-8")
        require(s.count("中文识别测试")==2 and s.count("Hello World")==2,"independent text search")
    require(not run("ocr",searchable,root/"skip.pdf","eng","1-3")[-1]["changed"],"avoid duplicate layer")
    compressed_ocr=root/"after-ocr.pdf"
    run("compress",searchable,compressed_ocr,"1")
    again=PdfReader(compressed_ocr)
    require(all(p.extract_text()==q.extract_text() for p,q in zip(again.pages,saved.pages,strict=True)),
            "compression preserves OCR and digital text together")
    wrong_language=run("ocr",fixtures/"chinese-only.pdf",root/"review.pdf","eng")
    page=wrong_language[1]
    print("LANGUAGE MISMATCH confidence",page.get("confidence"))
    require(page["text"].strip() and page["confidence"]<65 and page["warning"]
            and wrong_language[-1]["warnings"]==1,"low confidence with nonempty OCR result flagged")
    numbered=root/"numbered.pdf"
    run("ocr",fixtures/"page-number.pdf",numbered,"chi_sim+eng")
    value=PdfReader(numbered).pages[0].extract_text()
    require("中文识别测试" in value and value.count("76")==1,"scan beneath isolated page number")
    for language,pages,phrase in [("chi_sim","1","财务数据"),("eng","1,3","Document number 12345")]:
        path=root/(language+".pdf")
        run("ocr",sample,path,language,pages)
        data=PdfReader(path)
        require(phrase in data.pages[0].extract_text() and (phrase in data.pages[2].extract_text())==(language=="eng"),language+" and explicit range")
    run("ocr",sample,root/"missing.pdf","eng","1",True,root)
    run("ocr",sample,root/"bad-range.pdf","eng","0-9",True)
    run("ocr",sample,root/"empty.pdf","eng","4",True)
    run("compress",fixtures/"locked.pdf",root/"locked-out.pdf","1","all",True)
    run("compress",fixtures/"signed-field.pdf",root/"signed-out.pdf","1","all",True)
    photo=fixtures/"photo.pdf"
    sizes=[]
    for quality in ("0","1","2"):
        output=root/("quality-"+quality+".pdf")
        stats=run("compress",photo,output,quality)[-1]
        require(stats["images"]==1,"shared JPEG processed once")
        sizes.append(output.stat().st_size)
        doc=PdfReader(output)
        require(len(doc.outline)==2 and len(doc.pages)==2 and all(len(p["/Annots"])==1 and "正文测试 Report 2026" in p.extract_text() for p in doc.pages),"outline, searchable text and annotations")
        pixels=doc.pages[0].images[0].image.size
        print("JPEG",quality,pixels,"reduction",round(100*(1-sizes[-1]/photo.stat().st_size),2))
        require(Path(str(output)+".before.png").is_file() and Path(str(output)+".after.png").is_file(),"compression previews")
    require(photo.stat().st_size>sizes[0]>sizes[1]>sizes[2],"three effective presets")
    require(not run("compress",output,root/"small-again.pdf","0")[-1]["changed"],"skip larger output")
    cleaned=root/"lossless.pdf"
    run("compress",sample,cleaned,"1")
    require(PdfReader(cleaned).pages[0].images[0].image.tobytes()==existing.pages[0].images[0].image.tobytes(),"lossless scan optimization")
    run("compress",fixtures/"large.pdf",root/"optimized.pdf","1")
    for ext in ("png","jpg"):
        folder=root/ext
        run(ext,sample,folder,"150","1,3,3")
        require(len(list(folder.iterdir()))==2,"deduplicated "+ext+" export")
        for path in folder.iterdir():
            with Image.open(path) as image:
                image.load()
                assert image.size==(900,1100)
