#include "document.h"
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
        return 0;
    }catch(const QString& s){qCritical().noquote()<<"FAIL"<<s;return 1;}
}
