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
