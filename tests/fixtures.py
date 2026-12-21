"""Original synthetic PDFs. No customer documents are read."""
import sys, pathlib, os
from reportlab.pdfgen.canvas import Canvas
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.lib.colors import HexColor
from pypdf import PdfReader, PdfWriter
out=pathlib.Path(sys.argv[1]); out.mkdir(parents=True,exist_ok=True)
pdfmetrics.registerFont(TTFont('CJK',os.path.join(os.environ['WINDIR'],'Fonts','Deng.ttf')))
def sample(path):
    c=Canvas(str(path),pagesize=(540,720),invariant=1)
    c.setTitle('Studio | Type and chart')
    c.bookmarkPage('a');c.addOutlineEntry('Overview','a')
    c.setFillColor(HexColor('#e6f5f3'));c.rect(0,0,540,720,fill=1,stroke=0)
    c.setFillColor(HexColor('#163e51'));c.setFont('Helvetica-Bold',13);c.drawString(42,660,'FIELD NOTES    /    08')
    c.setFont('Helvetica',24);c.drawString(42,591,'Original 2026')
    c.setFillColor(HexColor('#047e79'));c.setFont('CJK',22);c.drawString(42,529,'年度分析，原始文字。')
    c.setStrokeColor(HexColor('#a1c9c8'))
    for y in range(145,440,55):c.line(42,y,493,y)
    for i,h in enumerate([90,125,110,164,207,193,230,267]):
        c.setFillColor(HexColor('#11958e' if i==7 else '#74bdb9'))
        c.roundRect(52+i*56,145,30,h,4,fill=1,stroke=0)
    c.setFont('Helvetica',12);c.setFillColor(HexColor('#163e51'));c.drawString(42,70,'Independent vector chart    /    001')
    c.showPage();c.bookmarkPage('b');c.addOutlineEntry('Appendix','b')
    c.setFont('Helvetica',18);c.drawString(40,540,'Second page')
    c.saveState();c.skew(23,0);c.drawString(50,205,'Skewed');c.restoreState()
    c.showPage();c.setFont('CJK',20);c.drawString(55,604,'第三页');c.save()
sample(out/'source.pdf')
for name in ['locked','rotated']:
    w=PdfWriter(clone_from=out/'source.pdf')
    if name=='locked':w.encrypt('studio')
    else:w.pages[0].rotate(90)
    w.write(out/(name+'.pdf'))

# A synthetic signature field tests read-only detection, not trust validation.
from pypdf.generic import DictionaryObject, NameObject, TextStringObject, ArrayObject, NumberObject, ByteStringObject
w=PdfWriter(clone_from=out/'source.pdf')
sig=DictionaryObject({NameObject('/Type'):NameObject('/Sig'), NameObject('/Contents'):ByteStringObject(b'fixture'),
                      NameObject('/ByteRange'):ArrayObject(map(NumberObject,[0,1,5,4]))})
field=DictionaryObject({NameObject('/FT'):NameObject('/Sig'), NameObject('/T'):TextStringObject('simulated'),
                        NameObject('/V'):w._add_object(sig)})
w._root_object[NameObject('/AcroForm')]=w._add_object(DictionaryObject({NameObject('/Fields'):ArrayObject([w._add_object(field)])}))
w.write(out/'signed-field.pdf')
long=Canvas(str(out/'long.pdf'),pagesize=(595,842),invariant=1)
for i in range(1,1001):
    long.drawString(45,790,'Page %04d'%i)
    long.drawString(45,740,'Large document test / final-needle' if i==1000 else 'Layout and scrolling')
    long.showPage()
long.save()
import random
from PIL import Image
from reportlab.lib.utils import ImageReader
large=Canvas(str(out/'large.pdf'),pagesize=(640,840),invariant=1)
r=random.Random(42)
for i in range(10):
    large.drawImage(ImageReader(Image.frombytes('RGB',(1024,1024),r.randbytes(1024*1024*3))),40,120,560,560)
    large.drawString(44,737,'Image test %02d'%i);large.showPage()
large.save()

# A raster underlay with thin vector lines, independent text fragments,
# a cropped origin and identical text on a second page.
c=Canvas(str(out/'layers-input.pdf'),pagesize=(540,720),invariant=1)
grid=Image.new('RGB',(200,200))
grid.putdata([(160+x//3,210+y//6,216+(x+y)%25) for y in range(200) for x in range(200)])
c.drawImage(ImageReader(grid),20,20,500,680)
c.setStrokeColor(HexColor('#a3c6cd'))
for j in range(8):c.line(38,430+j*16,496,498+j*16)
c.setFont('Helvetica',18);c.setFillColor(HexColor('#173250'))
for x,t in [(48,'Prefix'),(140,'OLDFRAG'),(340,'Tail')]:c.drawString(x,505,t)
c.showPage();c.drawString(140,505,'OLDFRAG');c.save()
w=PdfWriter(clone_from=out/'layers-input.pdf')
w.pages[0].cropbox.lower_left=(20,20);w.pages[0].cropbox.upper_right=(520,700)
w.write(out/'layers.pdf')
duplicate=Canvas(str(out/'duplicate.pdf'),pagesize=(540,720),invariant=1)
duplicate.setFont('Helvetica',20)
for y in (620,621):
    duplicate.drawString(30,y,'DoubleText')
duplicate.save()

# Solid faux bold with explicit tracking in an independent neighbouring run.
c=Canvas(str(out/'stroke.pdf'),pagesize=(612,792),invariant=1)
def outlined(x,y,words,spacing,style,edge='#17365d',font='CJK'):
    c.saveState()
    c.setFillColor(HexColor('#17365d'));c.setStrokeColor(HexColor(edge))
    c.setLineWidth(.71314)
    if style=='dash':c.setDash([1.5,1])
    t=c.beginText(x,y);t.setFont(font,24.96);t.setCharSpace(spacing)
    t.setTextRenderMode(3 if style=='hidden' else 2);t.textOut(words)
    c.drawText(t);c.restoreState()
outlined(48,653.5,'资料库',.12,'solid')
outlined(215,653.5,'年度分析报告',.15,'solid')
outlined(48,550,'Outline',0,'solid','#e87f35','Helvetica')
outlined(48,480,'Dashed',0,'dash',font='Helvetica')
outlined(48,420,'Hidden',0,'hidden',font='Helvetica')
c.save()

# A scan-only bilingual page plus an existing text page, a second rotated
# scan and an empty page. Ground truth lives in the test, not the PDF.
from PIL import ImageDraw, ImageFont
font_dir=pathlib.Path(os.environ["WINDIR"])/"Fonts"
cn=ImageFont.truetype(str(font_dir/"msyh.ttc"),66)
en=ImageFont.truetype(str(font_dir/"arial.ttf"),66)
scan=Image.new("RGB",(1800,2200),"white")
draw=ImageDraw.Draw(scan)
for i,line in enumerate(["中文识别测试","年度报告","财务数据","PDF Studio 2026","Hello World","Document number 12345"]):
    draw.text((150,200+200*i),line,font=cn if i<3 else en,fill="#171d22")
c=Canvas(str(out/"mixed-scan.pdf"),pagesize=(432,528),invariant=1)
c.drawImage(ImageReader(scan),0,0,432,528)
c.showPage()
c.setFont("CJK",18)
c.drawString(40,450,"已有文字层 Searchable 2026")
c.showPage()
c.setPageRotation(90)
c.saveState()
c.translate(528,0)
c.rotate(90)
c.drawImage(ImageReader(scan),0,0,432,528)
c.restoreState()
c.showPage()
c.setPageRotation(0)
c.showPage()
c.save()

c=Canvas(str(out/"page-number.pdf"),pagesize=(432,528),invariant=1)
c.drawImage(ImageReader(scan),0,0,432,528)
c.drawString(212,10,"76")
c.save()

# Force a language mismatch to exercise the low-confidence path with real text.
other=Image.new("RGB",(1800,2200),"white")
pen=ImageDraw.Draw(other)
regular=ImageFont.truetype(str(font_dir/"msyh.ttc"),56)
for i,words in enumerate(["根据各项指标进行数据核验","软件开发计划和测试","年度报告提交时间",
                          "年度财务分析表","中文识别测试"]):
    pen.text((160,244+200*i),words,font=regular,fill="black")
c=Canvas(str(out/"chinese-only.pdf"),pagesize=(432,528),invariant=1)
c.drawImage(ImageReader(other),0,0,432,528)
c.save()

# A high-resolution photo-like raster, text, outlines, annotations, shared resource.
import io
randomizer=random.Random(159)
photo=Image.frombytes("L",(2100,2700),randomizer.randbytes(2100*2700)).point(lambda n:180+n//6)
photo=photo.convert("RGB")
ImageDraw.Draw(photo).text((120,260),"PDF Studio 2026",font=en,fill="black")
stream=io.BytesIO()
photo.save(stream,"JPEG",quality=98,subsampling=0)
stream.seek(0)
c=Canvas(str(out/"photo.pdf"),pagesize=(432,576),invariant=1)
for i in range(2):
    c.bookmarkPage("k"+str(i))
    c.addOutlineEntry("Scan "+str(i+1),"k"+str(i))
    c.drawImage(ImageReader(stream),10,15,410,512)
    c.setFont("CJK",16)
    c.drawString(32,546,"正文测试 Report 2026")
    c.textAnnotation("Review",Rect=(375,525,403,558))
    c.showPage()
c.save()
