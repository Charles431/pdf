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
