"""Check actual PDF objects and print appearance, independently of the UI preview."""
from pathlib import Path
from pypdf import PdfReader
from PIL import Image, ImageChops
import shutil, sys, subprocess

root = Path(sys.argv[1]).resolve() / 'fixtures'
def require(ok, message):
    if not ok: raise AssertionError(message)
    print("PASS",message)
doc = PdfReader(root/'formulas.pdf')
page = doc.pages[0]
forms = list(page['/Resources']['/XObject'].values())
require(len(forms)==8 and all(f.get_object()['/Subtype']=='/Form' for f in forms),"8 body Form XObjects")
require(all(b' c' in f.get_object().get_data() for f in forms),"body vector cubic paths")
require(len(page['/Annots'])==8, "8 markup annotations")
for ref in page['/Annots']:
    a=ref.get_object()
    assert a['/Subtype']=='/FreeText' and a['/F']&4 and '/DA' in a and '/PSStyle' in a
    ap=a['/AP']['/N']
    assert ap['/Subtype']=='/Form' and b' c' in ap.get_data() and '/Image' not in ap
require('求半径' in page.extract_text() and 'frac' not in page.extract_text(),"prose extracted without TeX")
print("PASS printable FreeText, normal vector appearances")
for filename, phrase in [('math-replaced.pdf','更新'),('testing/canvas-math.pdf','计算')]:
    saved=PdfReader(root/filename).pages[0]
    content=saved.extract_text()
    require('Original' not in content and phrase in content,filename+" replaced original text")
    require(sum(op==b're' for _,op in saved.get_contents().operations)==
            sum(op==b're' for _,op in PdfReader(root/'source.pdf').pages[0].get_contents().operations),
            "no rectangle added")
def check_columns(image, name):
    gray=image.convert('L')
    for row in range(8):
        y=int((24+89*row)*image.height/842)
        for col in (0,1):
            region=gray.crop((col*image.width//2,y,(col+1)*image.width//2,y+int(image.height*80/842)))
            assert region.getextrema()[0]<195, (name,row,col)
    print("PASS",name,"16 occupied math regions")
paste=PdfReader(root/'math-paste.pdf').pages[0]
comment=paste['/Annots'][0].get_object()
appearance=comment['/AP']['/N']
require(abs(appearance['/Resources']['/ExtGState']['/GS']['/ca'] - 155/255)<0.001 and b'/GS gs' in appearance.get_data(),"FreeText opacity is applied")
require(len(paste['/Resources']['/XObject'])==1 and len(paste['/Annots'])==1,"multiline paste in body and markup")
spaces_text = PdfReader(root/'spaces.pdf').pages[0].extract_text()
for expected in [
    "正文  /  可编辑公式",
    "中文  测试   三空格",
    "PDF Studio  0.3.1",
    "A   B C  D",
    "标题  副标",
    "甲   乙",
    "x  y",
    "Hello  World",
    "已知  ",
    "  求半径。",
    "更新  ",
    "   内容",
]:
    require(expected in spaces_text, f"spaces.pdf preserves {expected!r}")
helv_text = PdfReader(root/'spaces-helvetica.pdf').pages[0].extract_text()
require("Edited  2026   OK" in helv_text and "Original" not in helv_text,
        "spaces-helvetica.pdf preserves consecutive spaces")
check_columns(Image.open(root/'print-300dpi.png'), "PDFium print preview 300dpi")
if shutil.which("pdftoppm") and shutil.which("pdftotext"):
    subprocess.run(['pdftoppm','-png','-singlefile','-scale-to','2526',root/'formulas.pdf',root/'formula-check'],check=True)
    check_columns(Image.open(root/'formula-check.png'), "Poppler")
    for name,term in [('formulas','求半径'),('math-revised','更新'),('math-replaced','更新'),('testing/canvas-math','计算')]:
        text=subprocess.check_output(['pdftotext','-enc','UTF-8',root/(name+'.pdf'),'-']).decode()
        require(term in text and 'Original' not in text, "Poppler "+name)
else: print("SKIP Poppler (unavailable)")
