#include "window.h"
#include "batch.h"
namespace studio {
namespace {
template <class Layout> Layout* line(QWidget* w, int x = 0, int y = 0, int gap = 4) {
    auto l = new Layout(w);
    l->setContentsMargins(x, y, x, y);
    l->setSpacing(gap);
    return l;
}
auto row(QWidget* w, int x = 0, int y = 0, int gap = 4) {
    return line<QHBoxLayout>(w, x, y, gap);
}
auto col(QWidget* w, int x = 0, int y = 0, int gap = 4) {
    return line<QVBoxLayout>(w, x, y, gap);
}
QPushButton* button(QBoxLayout* layout, QString text, std::function<void()> fn, QString name = {}) {
    auto b = new QPushButton(text);
    b->setCursor(Qt::PointingHandCursor);
    b->setObjectName(name);
    layout->addWidget(b);
    QObject::connect(b, &QPushButton::clicked, b, [fn] { fn(); });
    return b;
}
QLabel* label(QString text, QString name = {}) {
    auto l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(name);
    return l;
}
} // namespace
Studio::Studio(QString dataFolder) {
    recoveryDir =
        (dataFolder.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                              : dataFolder) +
        "/recovery";
    QDir().mkpath(recoveryDir);
    setWindowTitle("PDF Studio");
    resize(1280, 850);
    setMinimumSize(900, 580);
    setAcceptDrops(true);
    setupUi();
    setTheme(settings.value("dark", false).toBool());
    switchTab();
}
void Studio::tools(int kind) {
    if (!batch)
        batch = new BatchDialog(this);
    batch->choose(kind);
}
void Studio::setupUi() {
    auto shell = new QWidget;
    setCentralWidget(shell);
    auto base = col(shell, 0, 0, 0);
    top = new QWidget;
    top->setObjectName("top");
    base->addWidget(top);
    auto head = col(top, 0, 0, 0);
    auto bar = new QWidget;
    auto header = row(bar, 14, 5, 6);
    head->addWidget(bar);
    auto logo = label("  PDF Studio  ", "brand");
    logo->setPixmap(windowIcon().pixmap(26, 26));
    header->addWidget(logo);
    header->addWidget(label("PDF Studio   ", "brand"));
    sections = new QTabBar;
    for (auto s : {tr2("文件", "File"), tr2("阅读", "Read"), tr2("编辑", "Edit"), tr2("批注", "Annotate"),
                   tr2("页面", "Pages"), tr2("工具", "Tools")})
        sections->addTab(s);
    sections->setDrawBase(false);
    sections->setExpanding(false);
    header->addWidget(sections);
    header->addStretch();
    button(header, tr2("撤销", "Undo"), [this] { undo(-1); })->setToolTip("Ctrl+Z");
    button(header, tr2("重做", "Redo"), [this] { undo(1); })->setToolTip("Ctrl+Y");
    theme = button(header, "", [this] { setTheme(!dark); });
    button(header, english ? "中文" : "EN", [this] {
        settings.setValue("english", !settings.value("english", english).toBool());
        QMessageBox::information(
            this, "PDF Studio",
            tr2("语言设置已保存，重启后生效。", "Restart PDF Studio to change language."));
    });
    button(header, tr2("保存", "Save"), [this] { save(ready(), false); }, "accent")->setToolTip("Ctrl+S");
    ribbon = new QStackedWidget;
    head->addWidget(ribbon);
    auto strip = [&]() {
        auto w = new QWidget;
        w->setObjectName("strip");
        ribbon->addWidget(w);
        return row(w, 13, 5, 3);
    };
    auto f = strip();
    button(f, tr2("打开 PDF", "Open PDF"), [this] { openFile(); }, "primary");
    button(f, tr2("新建空白文档", "New blank PDF"), [this] { openFile(":blank"); });
    button(f, tr2("另存为…", "Save as…"), [this] { save(ready(), true); });
    button(f, tr2("最近打开", "Recent"), [this] {
        QMenu menu(this);
        for (auto path : settings.value("recent").toStringList())
            menu.addAction(path, [this, path] { openFile(path); });
        if (!menu.actions().isEmpty())
            menu.addSeparator();
        menu.addAction(tr2("清空最近记录", "Clear recent list"), [this] {
            settings.remove("recent");
            populateHome();
        });
        menu.exec(QCursor::pos());
    });
    button(f, tr2("关闭文档", "Close"), [this] { closeTab(tabs->currentIndex()); });
    f->addStretch();
    button(f, tr2("关于与许可", "About"), [this] {
        QMessageBox::about(
            this, "PDF Studio 0.3.0",
            tr2("本地 PDF 阅读与编辑 · MIT\nQt 6.10.3（LGPL v3） · PDFium 8206\n第三方许可与源码说明见随附 "
                "licenses 目录。\n图像签名不提供证书认证。",
                "Offline PDF reader and editor · MIT\nQt 6.10.3 (LGPL v3) · PDFium 8206\nSee licenses for "
                "notices and source information.\nImage signatures are visual only."));
    });
    auto r = strip();
    button(r, tr2("选择文字", "Select"), [this] { setTool(Tool::Read); });
    button(r, tr2("连续", "Continuous"), [this] { mode(Mode::Continuous); });
    button(r, tr2("单页", "Single"), [this] { mode(Mode::Single); });
    button(r, tr2("双页", "Facing"), [this] { mode(Mode::Facing); });
    button(r, tr2("适应宽度", "Fit width"), [this] {
        if (auto v = ready()) {
            v->fit = 1;
            v->reflow();
        }
    });
    button(r, tr2("适应窗口", "Fit page"), [this] {
        if (auto v = ready()) {
            v->fit = 2;
            v->reflow();
        }
    });
    auto rulerButton = button(
        r, tr2("标尺", "Ruler"),
        [this] {
            bool enabled = !settings.value("ruler", true).toBool();
            settings.setValue("ruler", enabled);
            for (int i = 0; i < tabs->count(); ++i)
                static_cast<View*>(tabs->widget(i))->setRuler(enabled);
        },
        "toggleRuler");
    rulerButton->setCheckable(true);
    rulerButton->setChecked(settings.value("ruler", true).toBool());
    rulerButton->setToolTip(tr2("显示或隐藏毫米标尺及参考线", "Show or hide ruler and guides"));
    button(r, tr2("查找", "Find"), [this] {
        showSide = true;
        sidebar->show();
        sideTabs->setCurrentIndex(3);
        query->setFocus();
        query->selectAll();
    });
    button(r, tr2("切换书签", "Bookmark"), [this] { markPage(); });
    r->addStretch();
    button(r, tr2("全屏  F11", "Full screen  F11"), [this] { toggleFull(); });
    auto e = strip();
    auto toolButton = [&](QBoxLayout* l, QString text, Tool t, QString id = {}) {
        return button(l, text, [this, t] { setTool(t); }, id);
    };
    toolButton(e, tr2("编辑原文 / 对象", "Edit text & images"), Tool::Edit, "primary");
    toolButton(e, tr2("添加文字", "Add text"), Tool::Text);
    auto images = new QPushButton(tr2("插入图片", "Insert image"));
    images->setObjectName("insertPicture");
    images->setCursor(Qt::PointingHandCursor);
    e->addWidget(images);
    auto choicesImage = new QMenu(images);
    choicesImage->addAction(tr2("粘贴剪贴板图片    Ctrl+V", "Paste clipboard image    Ctrl+V"),
                            [this] { pasteImage(); });
    choicesImage->addAction(tr2("从本地选择…", "Choose local file…"), [this] { chooseImage(false); });
    images->setMenu(choicesImage);
    toolButton(e, tr2("文字水印", "Watermark"), Tool::Watermark);
    button(e, tr2("图片签名", "Image signature"), [this] { chooseImage(true); });
    button(e, tr2("删除对象", "Delete object"), [this] { applyEdit(true); });
    button(e, tr2("拆分文字", "Split text"), [this] { restructure(false); })->setObjectName("splitRun");
    button(e, tr2("向后合并", "Join next"), [this] { restructure(true); })->setObjectName("joinRun");
    e->addStretch();
    auto a = strip();
    toolButton(a, tr2("选择批注", "Select"), Tool::Pick, "primary");
    toolButton(a, tr2("高亮", "Highlight"), Tool::Highlight);
    toolButton(a, tr2("下划线", "Underline"), Tool::Underline);
    toolButton(a, tr2("删除线", "Strike"), Tool::Strike);
    toolButton(a, tr2("文本框", "Text box"), Tool::FreeText, "freeText");
    toolButton(a, tr2("便笺", "Note"), Tool::Note);
    toolButton(a, tr2("矩形", "Box"), Tool::Rectangle);
    toolButton(a, tr2("圆形", "Oval"), Tool::Ellipse);
    toolButton(a, tr2("箭头", "Arrow"), Tool::Arrow);
    toolButton(a, tr2("画笔", "Pen"), Tool::Ink);
    button(a, tr2("颜色 / 透明度", "Color / opacity"), [this] {
        auto c = QColorDialog::getColor(markColor, this, tr2("批注颜色", "Annotation color"),
                                        QColorDialog::ShowAlphaChannel);
        if (c.isValid())
            markColor = c;
    });
    a->addStretch();
    auto p = strip();
    button(p, tr2("插入空白页", "Add blank"), [this] { pageAction(PageOp::Blank); });
    button(p, tr2("插入 PDF", "Insert PDF"), [this] { pageAction(PageOp::Import); });
    button(p, tr2("合并 PDF", "Append PDF"), [this] { pageAction(PageOp::Import, 1); });
    button(p, tr2("向左旋转", "Rotate left"), [this] { pageAction(PageOp::Rotate, -1); });
    button(p, tr2("向右旋转", "Rotate right"), [this] { pageAction(PageOp::Rotate, 1); });
    button(p, tr2("提取页面", "Extract"), [this] { extract(false); });
    button(p, tr2("逐页拆分", "Split"), [this] { extract(true); });
    button(p, tr2("删除页", "Delete page"), [this] { pageAction(PageOp::Remove); }, "danger");
    p->addStretch();
    auto utilities = strip();
    button(
        utilities, tr2("文字识别 OCR", "Offline OCR"), [this] { tools(0); }, "primary")
        ->setObjectName("launchOcr");
    button(utilities, tr2("压缩 PDF", "Compress PDF"), [this] { tools(1); });
    button(utilities, tr2("导出图片", "Export images"), [this] { tools(2); });
    button(utilities, tr2("批量队列", "Batch queue"), [this] {
        if (!batch)
            tools(0);
        else {
            batch->show();
            batch->raise();
            batch->activateWindow();
        }
    });
    utilities->addStretch();
    ribbon->setFixedHeight(44);
    auto mid = new QWidget;
    base->addWidget(mid, 1);
    auto center = row(mid, 0, 0, 0);
    sidebar = new QWidget;
    sidebar->setObjectName("side");
    sidebar->setFixedWidth(235);
    center->addWidget(sidebar);
    auto left = col(sidebar, 7, 7, 6);
    sideTabs = new QTabBar;
    sideTabs->setObjectName("sides");
    sideTabs->setDrawBase(false);
    sideTabs->setUsesScrollButtons(false);
    for (auto t : {tr2("页面", "Pages"), tr2("目录", "Outline"), tr2("书签", "Stars"), tr2("搜索", "Find")})
        sideTabs->addTab(t);
    left->addWidget(sideTabs);
    panels = new QStackedWidget;
    left->addWidget(panels, 1);
    thumbs = new PageList;
    thumbs->setIconSize({126, 154});
    thumbs->setSpacing(5);
    thumbs->setDragDropMode(QAbstractItemView::InternalMove);
    thumbs->setDefaultDropAction(Qt::MoveAction);
    thumbs->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    thumbs->setUniformItemSizes(true);
    thumbs->setToolTip(tr2("拖动页面缩略图更改顺序", "Drag thumbnails to reorder pages"));
    panels->addWidget(thumbs);
    outline = new QListWidget;
    panels->addWidget(outline);
    auto bookmarks = new QWidget;
    auto stack = col(bookmarks);
    button(stack, tr2("添加 / 移除本页书签", "Toggle page bookmark"), [this] { markPage(); }, "primary");
    favorites = new QListWidget;
    stack->addWidget(favorites);
    panels->addWidget(bookmarks);
    auto find = new QWidget;
    panels->addWidget(find);
    auto fl = col(find);
    query = new QLineEdit;
    query->setPlaceholderText(tr2("输入关键词，按回车", "Search and press Enter"));
    query->setClearButtonEnabled(true);
    fl->addWidget(query);
    button(fl, tr2("搜索全文", "Find all"), [this] { runSearch(); }, "primary");
    results = new QListWidget;
    results->setWordWrap(true);
    fl->addWidget(results);
    tabs = new QTabWidget;
    tabs->setTabsClosable(true);
    tabs->setMovable(true);
    tabs->setDocumentMode(true);
    center->addWidget(tabs, 1);
    home = new QWidget;
    home->setObjectName("home");
    center->addWidget(home, 1);
    auto landing = col(home, 30, 20, 12);
    landing->addStretch();
    auto card = new QWidget;
    card->setFixedWidth(610);
    auto welcome = col(card, 20, 16, 11);
    auto emblem = label("");
    emblem->setPixmap(windowIcon().pixmap(52, 52));
    welcome->addWidget(emblem);
    welcome->addWidget(label(tr2("打开一份 PDF", "Open a PDF"), "hero"));
    welcome->addWidget(label(tr2("拖入本地文件，或从最近阅读的位置继续。",
                                 "Drop a local file here, or pick up where you left off."),
                             "sub"));
    auto choices = new QHBoxLayout;
    welcome->addLayout(choices);
    button(choices, tr2("打开文件     Ctrl+O", "Open file     Ctrl+O"), [this] { openFile(); }, "accent");
    button(
        choices, tr2("＋  新建空白文档", "+  New blank document"), [this] { openFile(":blank"); }, "primary");
    choices->addStretch();
    welcome->addSpacing(15);
    welcome->addWidget(label(tr2("最近打开", "Recent files"), "title"));
    recent = new QListWidget;
    recent->setObjectName("recent");
    recent->setFixedHeight(185);
    welcome->addWidget(recent);
    landing->addWidget(card, 0, Qt::AlignHCenter);
    landing->addStretch(2);
    buildInspector();
    inspector->setParent(this);
    footer = new QWidget;
    footer->setObjectName("bottom");
    base->addWidget(footer);
    auto foot = row(footer, 9, 3, 5);
    button(foot, tr2("侧栏", "Panel"), [this] {
        showSide = !showSide;
        sidebar->setVisible(showSide);
    });
    button(foot, "‹", [this] {
        if (auto v = ready())
            v->navigate(v->page - 1);
    });
    pageField = new QSpinBox;
    pageField->setButtonSymbols(QSpinBox::NoButtons);
    pageField->setAlignment(Qt::AlignCenter);
    pageField->setFixedWidth(57);
    foot->addWidget(pageField);
    total = label("");
    foot->addWidget(total);
    button(foot, "›", [this] {
        if (auto v = ready())
            v->navigate(v->page + 1);
    });
    status = label("", "sub");
    status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    foot->addWidget(status, 1);
    button(foot, "−", [this] { changeZoom(1 / 1.2); });
    zoomText = label("");
    zoomText->setAlignment(Qt::AlignCenter);
    zoomText->setFixedWidth(55);
    foot->addWidget(zoomText);
    button(foot, "+", [this] { changeZoom(1.2); });
    connect(pageField, &QSpinBox::editingFinished, this, [this] {
        if (auto v = ready())
            v->navigate(pageField->value() - 1);
    });
    connect(tabs, &QTabWidget::tabCloseRequested, this, &Studio::closeTab);
    connect(tabs, &QTabWidget::currentChanged, this, [this] { switchTab(); });
    connect(recent, &QListWidget::itemClicked, this,
            [this](auto item) { openFile(item->data(Qt::UserRole).toString()); });
    connect(thumbs, &QListWidget::itemClicked, this, [this](auto item) {
        if (auto v = ready())
            v->navigate(thumbs->row(item));
    });
    connect(thumbs->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { thumbnails(); });
    thumbs->movePage = [this](int from, int to) {
        if (auto v = ready(); v && discardDraft())
            mutation(v, [=](const Source& s) { return pages(s, {PageOp::Move, from, to}); }, to, from);
    };
    for (auto list : {outline, favorites})
        connect(list, &QListWidget::itemClicked, this, [this](auto item) {
            if (auto v = ready())
                v->navigate(item->data(Qt::UserRole).toInt());
        });
    connect(results, &QListWidget::itemClicked, this, [this](auto i) { selectHit(results->row(i)); });
    connect(query, &QLineEdit::returnPressed, this, &Studio::runSearch);
    connect(sideTabs, &QTabBar::currentChanged, panels, &QStackedWidget::setCurrentIndex);
    connect(sideTabs, &QTabBar::currentChanged, this, [this](int i) {
        if (i == 0)
            thumbnails();
        if (i == 3)
            query->setFocus();
    });
    connect(sections, &QTabBar::currentChanged, ribbon, &QStackedWidget::setCurrentIndex);
    connect(sections, &QTabBar::currentChanged, this, [this](int i) {
        if (i == 4) {
            showSide = true;
            sidebar->setVisible(current() != nullptr);
            sideTabs->setCurrentIndex(0);
        }
        setTool(i == 2 ? Tool::Edit : i == 3 ? Tool::Pick : Tool::Read);
    });
    auto key = [this](QKeySequence k, auto fn) { new QShortcut(k, this, fn); };
    key(QKeySequence::Open, [this] { openFile(); });
    key(QKeySequence::New, [this] { openFile(":blank"); });
    key(QKeySequence::Save, [this] { save(ready(), false); });
    key(QKeySequence::SaveAs, [this] { save(ready(), true); });
    key(QKeySequence("Ctrl+W"), [this] { closeTab(tabs->currentIndex()); });
    key(QKeySequence("Ctrl+Z"), [this] { undo(-1); });
    key(QKeySequence("Ctrl+Y"), [this] { undo(1); });
    key(QKeySequence("Ctrl+D"), [this] { markPage(); });
    key(QKeySequence("Ctrl+F"), [this] {
        if (!current())
            return;
        showSide = true;
        sidebar->show();
        sideTabs->setCurrentIndex(3);
        query->setFocus();
        query->selectAll();
    });
    key(QKeySequence("Ctrl+C"), [this] {
        if (auto v = ready(); v && !v->selection.isEmpty()) {
            if (!v->rev().info.copy) {
                message(tr2("文档限制复制", "Copying restricted"));
                return;
            }
            QApplication::clipboard()->setText(v->selection);
            message(tr2("已复制", "Copied"));
        }
    });
    key(QKeySequence("Ctrl+="), [this] { changeZoom(1.2); });
    key(QKeySequence("Ctrl+-"), [this] { changeZoom(1 / 1.2); });
    key(QKeySequence("Ctrl+0"), [this] {
        if (auto v = ready()) {
            v->fit = 2;
            v->reflow();
        }
    });
    key(QKeySequence("F11"), [this] { toggleFull(); });
    key(QKeySequence("Escape"), [this] {
        if (fullscreen)
            toggleFull();
        else {
            sections->setCurrentIndex(1);
            setTool(Tool::Read);
        }
    });
    key(QKeySequence("Delete"), [this] {
        if (!creating && (editor || inspector->isVisible()))
            applyEdit(true);
    });
    key(QKeySequence("F3"), [this] {
        if (auto v = ready(); v && !v->hits.isEmpty())
            selectHit((v->activeHit + 1) % v->hits.size());
    });
    key(QKeySequence("Ctrl+G"), [this] {
        pageField->setFocus();
        pageField->selectAll();
    });
}
void Studio::setTheme(bool value) {
    dark = value;
    settings.setValue("dark", dark);
    theme->setText(dark ? tr2("浅色", "Light") : tr2("深色", "Dark"));
    QString bg = dark ? "#202731" : "#ffffff", surface = dark ? "#293340" : "#f4f7fa",
            border = dark ? "#394557" : "#dbe3ec", fg = dark ? "#eff3fa" : "#203247",
            muted = dark ? "#b3c0d0" : "#556a80", active = dark ? "#104e4e" : "#dbf3ef",
            accent = dark ? "#71ded0" : "#006c65";
    QPalette pal = qApp->style()->standardPalette();
    for (auto r : {QPalette::Window, QPalette::Base, QPalette::Button})
        pal.setColor(r, QColor(bg));
    for (auto r : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText})
        pal.setColor(r, QColor(fg));
    pal.setColor(QPalette::Highlight, QColor("#058778"));
    pal.setColor(QPalette::HighlightedText, Qt::white);
    pal.setColor(QPalette::PlaceholderText, QColor(muted));
    qApp->setPalette(pal);
    qApp->setStyleSheet(QString(R"(
        QWidget { color:%4; font-family:"Microsoft YaHei UI","Segoe UI"; font-size:13px; }
        QMainWindow, QWidget#side, QWidget#top, QWidget#bottom, QWidget#inspector { background:%1; }
        QWidget#home, QWidget#strip, QTabWidget::pane {background:%2; border:0;}
        QWidget#strip {border-top:1px solid %3; border-bottom:1px solid %3;}
        QWidget#side {border-right:1px solid %3;} QWidget#inspector {border-left:1px solid %3;}
        QLabel#brand {font-size:16px;font-weight:700;} QLabel#hero{font-size:30px;font-weight:700;}
        QLabel#title {font-size:15px;font-weight:600;} QLabel#sub{color:%5;}
        QPushButton {border:1px solid transparent; padding:6px 10px; border-radius:5px; background:transparent;}
        QPushButton:hover,QPushButton:checked,QPushButton#primary,QTabBar::tab:selected {color:%7; background:%6;}
        QPushButton:pressed,QPushButton#primary:hover {border:1px solid %7;}
        QPushButton#accent{background:#007c72;color:white;padding:7px 17px;font-weight:600;}
        QPushButton#accent:hover{background:#00665e;} QPushButton#danger{color:#e05252;}
        QTabBar::tab{padding:8px 14px; margin-right:2px; border-radius:5px;}
        QTabBar::tab:hover:!selected{background:%2;} QTabBar#sides::tab{padding:7px 4px; font-size:12px;}
        QTabWidget QTabBar::tab{background:%2; padding:7px 12px;max-width:245px;}
        QTabWidget QTabBar::tab:selected{background:%1;border-bottom:2px solid %7;}
        QLineEdit,QComboBox,QAbstractSpinBox{background:%1;border:1px solid %3;padding:6px 5px;border-radius:4px;selection-background-color:#007c72;}
        QLineEdit:focus,QComboBox:focus,QAbstractSpinBox:focus{border:1px solid %7;}
        QListWidget{border:0;background:transparent;outline:0;}QListWidget::item{padding:8px 6px;border-radius:5px;}
        QListWidget::item:selected{background:%6;color:%7;}QListWidget::item:hover:!selected{background:%2;}
        QListWidget#recent::item{padding:10px 12px;margin-bottom:3px;background:%1;}
        QListWidget#recent::item:hover{background:%6;}
        QScrollBar:vertical{background:%2;width:12px;margin:0;}QScrollBar::handle:vertical{background:%5;border-radius:4px;min-height:30px;margin:2px;}
        QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}
    )")
                            .arg(bg, surface, border, fg, muted, active, accent));
    if (current())
        current()->viewport()->update();
}
void Studio::toggleFull() {
    if (!current() || !discardDraft())
        return;
    fullscreen = !fullscreen;
    top->setVisible(!fullscreen);
    sidebar->setVisible(!fullscreen && showSide);
    footer->setVisible(!fullscreen);
    tabs->tabBar()->setVisible(!fullscreen);
    inspector->hide();
    if (fullscreen) {
        setTool(Tool::Read);
        showFullScreen();
    } else
        showNormal();
}
} // namespace studio
