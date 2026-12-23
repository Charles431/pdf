#include "window.h"
namespace studio {
namespace {
class CanvasInput final : public QPlainTextEdit {
    Studio* window;

  public:
    bool composing = false;
    int preeditWidth = 0;
    CanvasInput(QWidget* parent, Studio* studio) : QPlainTextEdit(parent), window(studio) {}

  protected:
    void inputMethodEvent(QInputMethodEvent* e) override {
        const auto preedit = e ? e->preeditString() : QString{};
        composing = !preedit.isEmpty();
        preeditWidth = composing ? fontMetrics().horizontalAdvance(preedit) : 0;
        QPlainTextEdit::inputMethodEvent(e);
    }
    bool canInsertFromMimeData(const QMimeData* data) const override {
        return data && (data->hasText() || data->hasImage() || data->hasFormat("image/png"));
    }
    void insertFromMimeData(const QMimeData* data) override {
        if (!data)
            return;
        if (data->hasText() && !data->text().isEmpty())
            insertPlainText(data->text());
        else if (data->hasImage() || data->hasFormat("image/png"))
            window->pasteImage();
    }
};
} // namespace
TextPanel::TextPanel(Studio* w, View* v, const Change& e, bool mark, bool fresh)
    : QFrame(v->viewport()), color(e.color), view(v), initial(e), annotation(mark), creating(fresh),
      window(w) {
    setObjectName("typePanel");
    setAutoFillBackground(true);
    setStyleSheet("QFrame#typePanel{background:palette(base);border:1px solid #40998f;border-radius:6px;} "
                  "QFrame#typePanel QPushButton{padding:4px 7px;}"
                  "QFrame#typePanel QComboBox,QFrame#typePanel QDoubleSpinBox{padding:4px 2px;}");
    anchor = v->visibleFrame(e.page)->display.map(e.pos);
    toPage = QTransform::fromTranslate(anchor.x(), anchor.y());
    if (!fresh && !mark) {
        auto m = v->selected.m;
        toPage = QTransform(m.a, m.b, -m.c, -m.d, m.e, m.f) * v->visibleFrame(e.page)->display;
    }
    auto column = new QVBoxLayout(this);
    column->setContentsMargins(6, 5, 6, 5);
    column->setSpacing(4);
    auto row = new QHBoxLayout;
    column->addLayout(row);
    row->setSpacing(4);
    family = new QComboBox;
    for (int i = 0; i < w->fonts->count(); ++i)
        family->addItem(w->fonts->itemText(i), w->fonts->itemData(i));
    family->setCurrentIndex(qMax(0, family->findData(e.font)));
    family->setFixedWidth(99);
    row->addWidget(family);
    points = new QDoubleSpinBox;
    points->setRange(.5, 500);
    points->setDecimals(2);
    points->setValue(e.size);
    points->setToolTip(tr2("字号（磅）", "Font size in points"));
    points->setFixedWidth(68);
    row->addWidget(points);
    ink = new QPushButton("A");
    ink->setToolTip(tr2("颜色和不透明度", "Color and opacity"));
    row->addWidget(ink);
    connect(ink, &QPushButton::clicked, this, [this] {
        auto next = QColorDialog::getColor(color, this, tr2("文字颜色", "Text color"),
                                           QColorDialog::ShowAlphaChannel);
        if (next.isValid()) {
            color = next;
            refresh();
        }
    });
    leading = new QDoubleSpinBox;
    leading->setRange(0, 1000);
    leading->setDecimals(1);
    leading->setValue(e.leading);
    leading->setToolTip(tr2("多行基线间距下限（磅）", "Minimum line spacing in points"));
    leading->setSpecialValueText(tr2("行距", "Auto"));
    leading->setFixedWidth(65);
    row->addWidget(leading);
    mode = new QComboBox;
    mode->addItems({tr2("自动识别", "Auto"), tr2("纯文本", "Plain text"), tr2("公式", "Formula")});
    mode->setCurrentIndex(int(e.mode));
    mode->setFixedWidth(95);
    row->addWidget(mode);
    accept = new QPushButton(tr2("应用", "Apply"));
    accept->setObjectName("accent");
    row->addWidget(accept);
    accept->setToolTip("Ctrl + Enter");
    remove = new QPushButton(tr2("删除", "Delete"));
    row->addWidget(remove);
    remove->setVisible(!fresh);
    remove->setObjectName("danger");
    auto cancel = new QPushButton("×");
    cancel->setToolTip(tr2("取消", "Cancel"));
    row->addWidget(cancel);
    connect(cancel, &QPushButton::clicked, this, [this] {
        if (window->discardDraft())
            view->clearSelection();
    });
    connect(accept, &QPushButton::clicked, this, [this] { window->applyEdit(); });
    connect(remove, &QPushButton::clicked, this, [this] { window->applyEdit(true); });
    input = new CanvasInput(v->viewport(), w);
    input->document()->setDocumentMargin(1.0);
    input->setFrameShape(QFrame::NoFrame);
    input->setAttribute(Qt::WA_InputMethodEnabled);
    input->setCursorWidth(2);
    input->setObjectName("canvasInput");
    input->setTabChangesFocus(true);
    input->setAcceptDrops(false);
    input->setPlainText(e.text);
    input->setPlaceholderText(tr2("输入文字或粘贴公式", "Type or paste math"));
    feedback = new QLabel;
    feedback->setTextFormat(Qt::PlainText);
    feedback->setWordWrap(true);
    column->addWidget(feedback);
    connect(input, &QPlainTextEdit::textChanged, this, [this] { refresh(); });
    for (auto combo : {family, mode})
        connect(combo, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    for (auto spin : {points, leading})
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this] { refresh(); });
    for (auto seq : {"Ctrl+Return", "Ctrl+Enter"})
        new QShortcut(
            QKeySequence(seq), input,
            [this] {
                if (valid && !static_cast<CanvasInput*>(input)->composing)
                    window->applyEdit();
            },
            Qt::WidgetWithChildrenShortcut);
    connect(view->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] { arrange(); });
    connect(view->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { arrange(); });
    view->layoutChanged = [this] { arrange(); };
    view->replacing = true;
    refresh();
    show();
    raise();
    input->show();
    input->ensurePolished();
    arrange();
    input->raise();
    if (!fresh && !sourceMode) {
        auto local = input->viewport()->mapFrom(view->viewport(), view->clickPoint.toPoint());
        local.setY(qMax(2, input->fontMetrics().height() / 2));
        input->setTextCursor(input->cursorForPosition(local));
    }
    input->setFocus();
}
Change TextPanel::value() const {
    auto e = initial;
    e.text = input->toPlainText();
    e.color = color;
    e.font = family->currentData().toString();
    if (qAbs(e.size - points->value()) > .0051)
        e.size = points->value();
    e.mode = MathMode(mode->currentIndex());
    e.leading = leading->value();
    return e;
}
bool TextPanel::modified() const {
    auto e = value();
    return e.text != initial.text || e.font != initial.font || e.color != initial.color ||
           e.size != initial.size || e.mode != initial.mode || e.leading != initial.leading;
}
void TextPanel::refresh() {
    auto e = value();
    const QString inkStyle = "font-weight:bold;border-bottom:4px solid " + color.name() + ";";
    if (ink->styleSheet() != inkStyle)
        ink->setStyleSheet(inkStyle);
    if (static_cast<CanvasInput*>(input)->composing) {
        arrange();
        return;
    }
    valid = false;
    layoutData = {};
    feedback->hide();
    if (!e.text.trimmed().isEmpty()) {
        try {
            auto room = toPage.m11() > .001 && qAbs(toPage.m12()) < .001
                            ? (view->rev().info.sizes.value(e.page).width() - anchor.x()) / toPage.m11()
                            : 0.;
            layoutData = compose(e.text, e.size, e.mode, e.font, e.leading, room);
            valid = true;
        } catch (const QString& err) {
            feedback->setText(err);
            feedback->setStyleSheet("color:#bd501f;");
            feedback->show();
        }
    }
    sourceMode = layoutData.rich || !feedback->isHidden() || toPage.m11() <= 0 || qAbs(toPage.m12()) > .001 ||
                 qAbs(toPage.m21()) > .001;
    view->draftColor = color;
    view->draftInk = sourceMode && valid ? toPage.map(layoutData.outlines()) : QPainterPath{};
    view->viewport()->update();
    accept->setEnabled(valid);
    arrange();
}
void TextPanel::arrange() {
    auto bounds = view->viewport()->rect();
    auto pos = view->layoutPages.value(initial.page).topLeft() + anchor * view->zoom -
               QPointF(view->horizontalScrollBar()->value(), view->verticalScrollBar()->value());
    const auto e = value();
    setFixedWidth(qMax(300, qMin(554, bounds.width() - 4)));
    layout()->activate();
    adjustSize();
    int x = qBound(2, qRound(pos.x()) - 6, qMax(2, bounds.width() - width() - 2));
    auto setStyle = [this](QString style) {
        if (style != input->styleSheet())
            input->setStyleSheet(style);
    };
    if (sourceMode) {
        setStyle("QPlainTextEdit#canvasInput{padding:3px;font-size:14px;background:palette(base);"
                 "color:palette(text);border:1px solid #369887;border-radius:4px;}");
        input->setLineWrapMode(QPlainTextEdit::WidgetWidth);
        input->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        int h = qMin(116, 56 + qMin(3, e.text.count(QChar(10))) * 20);
        auto rect = toPage.mapRect(layoutData.box);
        int top = qRound(pos.y() + (rect.top() - anchor.y()) * view->zoom);
        int bottom = qRound(pos.y() + (rect.bottom() - anchor.y()) * view->zoom);
        if (rect.isEmpty()) {
            top = qRound(pos.y()) - 30;
            bottom = top + 40;
        }
        int y = top - height() - h - 8;
        if (y < 2)
            y = bottom + 8;
        y = qBound(2, y, qMax(2, bounds.height() - height() - h - 4));
        move(x, y);
        input->setGeometry(x, y + height(), width(), h);
    } else {
        static const QHash<QString, QString> families = {
            {"Deng", "DengXian"},        {"Dengb", "DengXian"},        {"simsun", "SimSun"},
            {"msyh", "Microsoft YaHei"}, {"simhei", "SimHei"},         {"simkai", "KaiTi"},
            {"simfang", "FangSong"},     {"times", "Times New Roman"}, {"cour", "Courier New"},
            {"arial", "Arial"},          {"arialbd", "Arial"}};
        auto base = view->selected.font.toLower();
        auto familyName = families.value(e.font);
        if (familyName.isEmpty()) {
            familyName = base.contains("helvetica") || base.contains("arial") ? "Arial"
                         : base.contains("simsun") || base.contains("宋体")   ? "SimSun"
                         : base.contains("times")                             ? "Times New Roman"
                         : base.contains("courier")                           ? "Courier New"
                         : base.contains("yahei")                             ? "Microsoft YaHei"
                                                                              : "DengXian";
        }
        int px = qBound(8, qRound(view->zoom * e.size * qAbs(toPage.m22())), 420);
        bool bold = e.font == "Dengb" || e.font == "arialbd" || (e.font.isEmpty() && base.contains("bold"));
        setStyle(
            QString(
                "QPlainTextEdit#canvasInput{font-family:'%1','Microsoft YaHei';font-weight:%2;"
                "font-size:%3px;padding:0px;background:transparent;color:%4;border:0;"
                "border-bottom:1px solid #00877b;selection-background-color:#007c72;selection-color:white;}")
                .arg(familyName)
                .arg(bold ? 700 : 400)
                .arg(px)
                .arg(color.name(QColor::HexArgb)));
        input->viewport()->setAutoFillBackground(false);
        input->setLineWrapMode(QPlainTextEdit::NoWrap);
        input->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        input->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        // Compute metrics at the target pixel size immediately so baseline positioning
        // and IME candidate anchoring do not lag behind stylesheet polishing on zoom.
        QFont probeFont = input->font();
        probeFont.setFamily(familyName);
        probeFont.setBold(bold);
        probeFont.setPixelSize(px);
        QFontMetrics fm(probeFont);
        int line = qMax(22, fm.height() + 7);
        int left = qRound(pos.x()) - 1, top = qRound(pos.y()) - fm.ascent() - 1;
        int available = qMax(50, bounds.width() - left - 6);
        int preeditPad = static_cast<CanvasInput*>(input)->preeditWidth;
        int w = qMin(available,
                     qMax(e.text.isEmpty() ? 360 : 100, fm.horizontalAdvance(e.text) + preeditPad + px + 8));
        input->setGeometry(left, top, w, line);
        int y = top - height() - 6;
        if (y < 2)
            y = top + line + 6;
        move(x, qBound(2, y, qMax(2, bounds.height() - height() - 2)));
    }
}
void Studio::finishText() {
    if (!editor)
        return;
    editor->view->layoutChanged = {};
    editor->view->stopInteraction();
    editor->input->hide();
    editor->input->deleteLater();
    editor->hide();
    editor->deleteLater();
    editor = nullptr;
}
void Studio::startText(View* view, bool mark, bool fresh) {
    finishText();
    editMark = mark;
    creating = fresh;
    editor = new TextPanel(this, view, draft, mark, fresh);
}
void Studio::commitText(bool erase) {
    auto v = ready();
    if (!v || !editor || editor->view != v || (erase && creating) || (!erase && !editor->valid))
        return;
    auto e = editor->value();
    if (editMark) {
        auto m = v->marked;
        m.note = e.text;
        m.anchor = e.pos;
        m.size = e.size;
        m.font = e.font;
        m.color = e.color;
        m.mode = e.mode;
        m.leading = e.leading;
        mutation(
            v, [page = e.page, m, erase](const Source& source) { return annotate(source, page, m, erase); });
    } else {
        if (erase)
            e.op = Op::Remove;
        mutation(v, [e](const Source& source) { return change(source, e); });
    }
}
} // namespace studio
