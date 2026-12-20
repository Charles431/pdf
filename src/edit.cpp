#include "document.h"
#include <QDir>
#include <QFile>
#include <QRawFont>
#include <QRandomGenerator>
#include <QtEndian>
#include <windows.h>
#include <fontsub.h>
#include <cmath>
namespace studio {
namespace {
// PDFium coalesces fonts by base name when it regenerates a stream.
// Give each subset a separate identity, retaining the original glyph indices.
QByteArray identifySubset(QByteArray ttf){
    auto valid=[&](qint64 offset,qint64 size){
        check(offset>=0 && offset+size<=ttf.size(),"字体子集结构异常。","Invalid subset table.");
    };
    auto u16=[&](qint64 at){valid(at,2);return qFromBigEndian<quint16>(ttf.constData()+at);};
    auto u32=[&](qint64 at){valid(at,4);return qFromBigEndian<quint32>(ttf.constData()+at);};
    auto set32=[&](qint64 at,quint32 val){valid(at,4);qToBigEndian(val,ttf.data()+at);};
    auto sum=[&](qint64 from,qint64 len){
        quint32 s=0;for(qint64 k=from;k<from+len;k+=4)s+=u32(k);return s;
    };
    QByteArray tag;
    for(int i=0;i<6;++i)tag.append(char('A'+QRandomGenerator::global()->bounded(26)));
    tag.append('+');
    int rec=0;
    qint64 head=0;
    for(int i=0;i<u16(4);++i){
        int at=12+16*i;valid(at,16);
        if(ttf.mid(at,4)=="name")rec=at;
        if(ttf.mid(at,4)=="head")head=u32(at+8);
    }
    check(rec&&head,"字体缺少名称表。","Missing font tables.");
    qint64 base=u32(rec+8), len=u32(rec+12);
    valid(base,len);
    auto count=u16(base+2),offset=u16(base+4);
    check(6+12*count<=offset&&offset<=len,"字体命名异常。","Malformed name records.");
    QByteArray table=ttf.mid(base,len);
    for(int i=0;i<count;++i){
        int r=6+i*12;
        auto id=u16(base+r+6);
        if(id!=1&&id!=3&&id!=4&&id!=6&&id!=16&&id!=21)continue;
        int start=offset+u16(base+r+10),size=u16(base+r+8);
        check(start+size<=len&&table.size()+size+14<65536,"名称表越界。","Name table overflow.");
        QByteArray name;
        for(char ch:tag){
            if(u16(base+r)!=1)name.append('\0');
            name.append(ch);
        }
        name+=table.mid(start,size);
        qToBigEndian<quint16>(name.size(),table.data()+r+8);
        qToBigEndian<quint16>(table.size()-offset,table.data()+r+10);
        table+=name;
    }
    while(ttf.size()%4)ttf.append('\0');
    auto dest=ttf.size();ttf+=table;
    while(ttf.size()%4)ttf.append('\0');
    set32(rec+4,sum(dest,table.size()));set32(rec+8,dest);set32(rec+12,table.size());
    set32(head+8,0);set32(head+8,0xB1B0AFBAu-sum(0,ttf.size()));
    return ttf;
}
QByteArray subset(QString name, const QString& text){
    // Select only known installed Windows fonts. No file paths from a PDF.
    const QStringList allowed={"Deng","Dengb","simhei","simkai","simfang","arial","arialbd","times","cour","calibri","simsun","msyh"};
    check(allowed.contains(name),"所选字体不在支持列表内。","Unsupported font.");
    bool collection=name=="simsun"||name=="msyh";
    QFile file(QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/"+name+(collection?".ttc":".ttf")));
    check(file.open(QIODevice::ReadOnly),"本机缺少所选字体，请更换字体。","Selected font is not installed.");
    QByteArray raw=file.readAll();
    QRawFont font(raw,20);
    auto os=font.fontTable("OS/2");
    check(font.isValid() && os.size()>=10 && (qFromBigEndian<quint16>(os.constData()+8)&0x0306)==0,
          "字体不允许可编辑嵌入或子集化，请更换字体。","Font embedding or subsetting is unavailable.");
    for(auto c:text)
        check(c.isPrint()&&!c.isSurrogate() && font.supportsCharacter(c.unicode()),
              "字体缺字或含不支持的字符，请换用等线或黑体。","Missing glyph or unsupported character. Try DengXian.");
    unsigned char* data=nullptr;
    ULONG capacity=0,written=0;
    auto error=CreateFontPackage(reinterpret_cast<const unsigned char*>(raw.constData()),raw.size(),&data,&capacity,&written,
        TTFCFP_FLAGS_SUBSET | (collection?TTFCFP_FLAGS_TTC:0),0,TTFCFP_SUBSET,0,
        TTFCFP_MS_PLATFORMID,TTFCFP_UNICODE_CHAR_SET,text.utf16(),text.size(),malloc,realloc,free,nullptr);
    std::unique_ptr<unsigned char,decltype(&free)> result(data,free);
    check(!error&&data&&written>0&&written<=capacity,"无法生成字体子集，请更换字体。","Font subsetting failed.");
    return identifySubset(QByteArray(reinterpret_cast<char*>(data),written));
}
QString matchedFont(QString base,const QString& text){
    auto name=base.toLower();
    bool latin=text.toLatin1()==text && !text.contains('?');
    if(latin && name.contains("times")) return "times";
    if(latin && name.contains("courier"))return "cour";
    if(latin && (name.contains("arial")||name.contains("helvetica")))return name.contains("bold")?"arialbd":"arial";
    for(QString f:{"simsun","simhei","simkai","simfang","msyh"}) if(name.contains(f))return f;
    return name.contains("bold")?"Dengb":"Deng";
}
void place(FPDF_PAGE p,Obj& obj,int index,const FS_MATRIX& m) {
    check(obj&&FPDFPageObj_SetMatrix(obj.get(),&m),"无法设置对象位置。","Cannot position object.");
    check(FPDFPage_InsertObjectAtIndex(p,obj.get(),index),"无法插入对象。","Cannot insert object.");
    obj.release();
}
QString compact(QString s){return s.simplified().remove(' ');}
}
QByteArray change(const Source& input,const Change& e){
    Pdf pdf(input);pdf.editable();
    auto p=pdf.page(e.page);
    auto list=objects(p.get());
    bool adding=e.op==Op::Insert||e.op==Op::Image;
    int n=FPDFPage_CountObjects(p.get()),idx=adding?n:e.index;
    Object old;
    if(!adding){
        for(auto& o:list) if(o.index==idx) old=o;
        check(old.index>=0,"目标不再存在，请重新选择。","Select the object again.");
        if(!old.reason.isEmpty()) throw old.reason;
    }
    auto original=adding?nullptr:FPDFPage_GetObject(p.get(),idx);
    auto transform=toDisplay(p.get());
    QSizeF pts(FPDF_GetPageWidthF(p.get()),FPDF_GetPageHeightF(p.get()));
    auto pixels=pts.scaled({1200,1200},Qt::KeepAspectRatio).toSize().expandedTo({1,1});
    auto before=pdf.render(e.page,pixels);
    auto expected=list;
    auto remove=[&]{
        check(FPDFPage_RemoveObject(p.get(),original),"无法移除原对象。","Cannot remove original object.");
        FPDFPageObj_Destroy(original);
        expected.removeIf([&](const Object& o){return o.index==idx;});
    };
    auto m=old.m;
    if(e.op==Op::Remove) remove();
    else if(e.op==Op::Transform){
        check(e.scale>=.05 && e.scale<=20,"缩放比例超出范围。","Scale out of range.");
        m.a*=e.scale;m.b*=e.scale;m.c*=e.scale;m.d*=e.scale;
        m.e+=e.pos.x();m.f+=e.pos.y();
        check(FPDFPageObj_SetMatrix(original,&m),"移动失败。","Transform failed.");
    }else if(e.op==Op::Image){
        auto img=e.image.convertToFormat(QImage::Format_ARGB32);
        check(!img.isNull()&&qint64(img.width())*img.height()<=24000000 && e.width>0,"图片无效或过大。","Invalid or oversized image.");
        Handle<FPDF_BITMAP,FPDFBitmap_Destroy> bitmap(FPDFBitmap_CreateEx(img.width(),img.height(),FPDFBitmap_BGRA,img.bits(),img.bytesPerLine()));
        Obj obj(FPDFPageObj_NewImageObj(pdf.doc.get()));
        check(bitmap && obj && FPDFImageObj_SetBitmap(nullptr,0,obj.get(),bitmap.get()),"嵌入图片失败。","Image embedding failed.");
        m={float(e.width),0,0,float(e.width*img.height()/img.width()),float(e.pos.x()),float(e.pos.y())};
        place(p.get(),obj,idx,m);
        expected.append(Object{idx,FPDF_PAGEOBJ_IMAGE});
    }else{
        check((adding||old.kind==FPDF_PAGEOBJ_TEXT)&&!e.text.trimmed().isEmpty()&&e.text.size()<=4096&&e.size>=.5&&e.size<=500,
              "请输入 1 至 4096 个单行字符，字号 0.5 至 500。","Use 1–4096 characters on one line and size 0.5–500.");
        if(adding) m={1,0,0,1,0,0};
        m.e=e.pos.x();m.f=e.pos.y();
        // Reuse unsubsetted standard font only for simple ASCII, otherwise embed
        // a real TrueType subset with PDFium's CID widths and ToUnicode mapping.
        bool standard=e.font.isEmpty()&&!adding&&
            (old.font.startsWith("Helvetica")||old.font.startsWith("Times-")||old.font.startsWith("Courier"))&&
            std::all_of(e.text.begin(),e.text.end(),[](QChar c){return c.unicode()>=32&&c.unicode()<127;});
        Font embedded;
        FPDF_PAGEOBJECT target=original;
        Obj created;
        if(!standard){
            auto data=subset(e.font.isEmpty()?matchedFont(old.font,e.text):e.font,e.text);
            embedded.reset(FPDFText_LoadFont(pdf.doc.get(),reinterpret_cast<const uint8_t*>(data.constData()),data.size(),FPDF_FONT_TRUETYPE,1));
            check(bool(embedded),"字体嵌入失败。","Could not embed font.");
            created.reset(FPDFPageObj_CreateTextObj(pdf.doc.get(),embedded.get(),e.size));
            target=created.get();
        }
        check(target&&FPDFTextObj_SetFontSize(target,e.size)&&FPDFText_SetText(target,wide(e.text))&&
              FPDFPageObj_SetFillColor(target,e.color.red(),e.color.green(),e.color.blue(),e.color.alpha()),
              "无法写入文字，请更换字体。","Cannot write text. Try another font.");
        if(created){
            if(!adding) remove();
            place(p.get(),created,idx,m);
            expected.append(Object{idx,FPDF_PAGEOBJ_TEXT,e.text});
            std::sort(expected.begin(),expected.end(),[](const Object& a,const Object& b){return a.index<b.index;});
        }else{
            check(FPDFPageObj_SetMatrix(target,&m),"文字定位失败。","Text positioning failed.");
            for(auto& o:expected) if(o.index==idx)o.text=e.text;
        }
    }
    check(FPDFPage_GenerateContent(p.get()),"页面内容流重建失败。","Cannot regenerate content stream.");
    p.reset();
    auto bytes=serialize(pdf.doc.get());
    Pdf verify({bytes});verify.editable();
    auto result=verify.page(e.page);
    auto actual=objects(result.get());
    check(verify.count==pdf.count && actual.size()==expected.size(),"重开后对象数量不符，修改已取消。","Unexpected object count after save.");
    QRectF changed=transform.mapRect(old.box);
    for(qsizetype j=0;j<actual.size();++j){
        auto& a=actual[j];auto& b=expected[j];
        check(a.kind==b.kind && a.text==b.text,"重开后文字提取不符，修改已取消。请尝试另一字体。","Text did not round-trip. Try a different font.");
        if(a.index==idx&&e.op!=Op::Remove){
            auto box=transform.mapRect(a.box);
            check(QRectF(QPointF(),pts).intersects(box),"对象超出页面，修改已取消。","Object outside page.");
            changed=changed.united(box);
        }
    }
    if(e.op==Op::Insert||e.op==Op::Replace){
        check(compact(pageText(result.get())).contains(compact(e.text)),"新文字无法从页面提取，修改已取消。","New text failed extraction.");
    }
    QImage after=verify.render(e.page,pixels);
    auto region=QTransform::fromScale(pixels.width()/pts.width(),pixels.height()/pts.height()).mapRect(changed).toAlignedRect().adjusted(-5,-5,5,5);
    int diff=0;
    for(int y=0;y<after.height();++y){
        const auto a=reinterpret_cast<const QRgb*>(after.constScanLine(y));
        const auto b=reinterpret_cast<const QRgb*>(before.constScanLine(y));
        for(int x=0;x<after.width();++x)
            if(a[x]!=b[x]&&!region.contains(x,y)&&++diff>60)
                throw tr2("编辑区域外的画面发生变化，已取消以保护排版。","Pixels outside the edit changed. Rolled back.");
    }
    return bytes;
}
}
