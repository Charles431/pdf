#include "document.h"
#include "features.h"
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QGuiApplication>
#include <QFile>
#include <QDir>
#include <QDebug>
using namespace studio;
QByteArray read(const QString& path){QFile f(path);if(!f.open(QFile::ReadOnly))throw QString("missing ")+path;return f.readAll();}
void write(const QString& path,const QByteArray& b){QFile f(path);if(!f.open(QFile::WriteOnly)||f.write(b)!=b.size()) throw QString("write");}
void require(bool b,QString what){if(!b)throw what;qInfo().noquote()<<"PASS"<<what;}
Object findText(const Source& src, QString part,int page=0){
    Pdf d(src);auto p=d.page(page);
    for(auto& o:objects(p.get()))if(o.text.contains(part))return o;
    throw QString("missing ")+part+" in "+pageText(p.get());
}
Change replace(const Object& o,QString s){
    return {Op::Replace,0,o.index,s,{},o.size,o.color,{o.m.e,o.m.f}};
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);Library lib;english=true;
    qInstallMessageHandler([](QtMsgType,const QMessageLogContext&,const QString& s){fprintf(stderr,"%s\n",s.toUtf8().constData());});
    try{
        QDir::setCurrent(app.arguments().at(1));
        for(QString file:{"source","rotated"}){
            Source original{read(file+".pdf")};
            auto a=findText(original,"Original");
            Source first{change(original,replace(a,"Edited 42"))};
            auto b=findText(first,"原始文字");
            Source second{change(first,replace(b,"最新结果：增长 25%"))};
            auto c=findText(second,"Edited");
            auto data=change(second,replace(c,"季度报告 2027"));
            write(file+"-saved.pdf",data);
            Pdf saved({read(file+"-saved.pdf")});
            auto text=pageText(saved.page(0).get());
            qInfo().noquote()<<file<<data.size()<<text;
            require(text.contains("最新结果：增长 25%")&&text.contains("季度报告 2027")&&!text.contains("Original")&&!text.contains("Edited")&&!text.contains("原始文字"),file+" reopen mixed text");
            require(read(file+".pdf")==original.bytes,file+" input unchanged");
            auto cmd=replace(findText(saved.src,"季度报告"),"");cmd.op=Op::Remove;
            Pdf erased({change(saved.src,cmd)});
            require(!pageText(erased.page(0).get()).contains("季度报告"),"deleted");
        }
        Source src{read("source.pdf")};
        auto rejects=[](auto f){try{f();return false;}catch(const QString&){return true;}};
        require(rejects([]{Pdf d({"%PDF-1.7\ninvalid"});}),"corrupt PDF rejected");
        require(rejects([]{Pdf d({read("locked.pdf"),"bad"});}),"wrong password rejected");
        Pdf lock({read("locked.pdf"),"studio"});
        require(lock.encrypted&&lock.count==3&&rejects([&]{lock.editable();}),"password open and edit lock");
        require(!findText(src,"Skewed",1).reason.isEmpty(),"skew locked");
        auto insertion=Change{Op::Insert,0,-1,"额外文字 36","Deng",16,QColor(20,30,40,120),{300,625}};
        Source added{change(src,insertion)};
        auto obj=findText(added,"额外文字");
        auto bad=replace(obj,"中文");bad.font="arial";
        require(rejects([&]{change(added,bad);}),"missing glyph rolls back");
        auto moved=Change{Op::Transform,0,obj.index};moved.pos={8,10};moved.scale=1.1;
        Source shifted{change(added,moved)};
        require(qAbs(findText(shifted,"额外文字").m.e-308)<.05,"text add + move + scale");
        Change image;image.op=Op::Image;image.pos={190,24};image.width=40;
        image.image=QImage(48,32,QImage::Format_ARGB32);image.image.fill(QColor(60,126,245,120));
        Source photo{change(src,image)};
        auto last=objects(Pdf(photo).page(0).get()).last();
        require(last.kind==FPDF_PAGEOBJ_IMAGE,"transparent image insert");
        moved.index=last.index;
        Source changed{change(photo,moved)};
        require(qAbs(objects(Pdf(changed).page(0).get()).last().box.width()-44)<.1,"image drag and scale");
        auto deleted=change(changed,{Op::Remove,0,last.index});
        require(objects(Pdf({deleted}).page(0).get()).last().kind==FPDF_PAGEOBJ_TEXT,"image removed");
        Source annotated=src;
        int k=0;
        for(int type:{9,10,12,1,5,6,15,15}){
            Mark m{-1,type,{45.,585.-k*47,130,24},QColor(220,60,30,160),"备注 123"};
            m.stroke={m.box.topLeft(),m.box.center()+QPointF(0,9),m.box.bottomRight()};
            m.arrow=k==7;
            auto prev=Pdf(annotated).render(0,{540,720});
            annotated={annotate(annotated,0,m)};
            auto after=Pdf(annotated).render(0,{540,720});
            qInfo()<<"Annotation"<<type<<"visible"<<(prev!=after);
            require(prev!=after,QString("render annotation %1").arg(k));
            ++k;
        }
        write("annotated.pdf",annotated.bytes);
        auto m=marks(Pdf(annotated).page(0).get()).at(3);
        m.note="修改后的批注";m.color=QColor(50,80,200,155);
        auto updated=annotate(annotated,0,m);
        require(marks(Pdf({updated}).page(0).get()).at(3).note==m.note,"note update");
        require(marks(Pdf({annotate({updated},0,m,true)}).page(0).get()).size()==7,"note removal");
        auto rotated=pages(src,{PageOp::Rotate,0,1});
        require(Pdf({rotated}).render(0,{720,540}).width()==720&&inspect(Pdf({rotated})).sizes.first().width()==720,"rotate page");
        Source merged{pages(src,{PageOp::Import,3,0,{},src})};
        require(Pdf(merged).count==6,"merge");
        auto extracted=pages(merged,{PageOp::Extract,0,0,parseRange("3,1-2",6)});
        require(pageText(Pdf({extracted}).page(0).get()).contains("第三页"),"extract order");
        require(pageText(Pdf({pages(src,{PageOp::Move,1,0})}).page(0).get()).contains("Second"),"reorder");
        require(Pdf({pages(src,{PageOp::Blank,1})}).count==4&&Pdf({pages(src,{PageOp::Remove,1})}).count==2,"insert/delete page");
        require(Pdf({blank()}).count==1,"new document");
        Pdf original(src);
        auto f=frame(original,0,{540,720});
        require(inspect(original).outline.size()==2&&!f.glyphs.isEmpty()&&search(original,0,3,"原始文字").size()==1,"outline, glyph selection, search");
        QTemporaryDir dir;
        auto folder=dir.path()+"/中文/"+QString("测试路径/").repeated(52);
        require(QDir().mkpath(folder),"long directory");
        auto path=folder+"副本.pdf";
        safeSave(path,src);
        require(readLocal(path)==src.bytes,"safe save long path");
        require(rejects([&]{safeSave(path,added,"stale",true);})&&readLocal(path)==src.bytes,"external edit protection");
        require(rejects([&]{safeSave(path,{"broken"},digest(src.bytes),true);})&&readLocal(path)==src.bytes,"invalid output preserves input");
        safeSave(path,added,digest(src.bytes),true);
        require(readLocal(path)==added.bytes&&QDir(folder).entryList({"*.bak"}).size()==1,"safe overwrite with backup");
        checkpoint(dir.filePath("recovery.pdf"),shifted.bytes);
        require(findText({readLocal(dir.filePath("recovery.pdf"))},"额外文字").index>=0,"checkpoint reopen");
        return 0;
    }catch(const QString& s){qCritical().noquote()<<"FAIL"<<s;return 1;}
}
