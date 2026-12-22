#include "window.h"
namespace studio {
TextPanel::TextPanel(Studio* w, View* v, const Change& e, bool mark, bool fresh)
    : QFrame(v->viewport()), color(e.color), view(v), initial(e), annotation(mark), creating(fresh),
      window(w) {
    setObjectName("typePanel");
    setAutoFillBackground(true);
    setStyleSheet("QFrame#typePanel{border:1px solid #40998f;border-radius:6px;} "
                  "QFrame#typePanel QPushButton{padding:4px 7px;}"
                  "QFrame#typePanel QComboBox,QFrame#typePanel QDoubleSpinBox{padding:4px 2px;}");
    anchor = v->visibleFrame(e.page)->display.map(e.pos);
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
    input = new QPlainTextEdit;
    input->setObjectName("canvasInput");
    input->setTabChangesFocus(true);
    input->setAcceptDrops(false);
    input->setPlainText(e.text);
    input->setFixedHeight(63);
    input->setPlaceholderText(
        tr2("输入文字或粘贴公式，例如 $x^2$", "Type or paste text with math, e.g. $x^2$"));
    column->addWidget(input);
    preview = new QLabel;
    preview->setStyleSheet("background:#ffffff;border-radius:3px;");
    column->addWidget(preview);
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
            QKeySequence(seq), this,
            [this] {
                if (valid)
                    window->applyEdit();
            },
            Qt::WidgetWithChildrenShortcut);
    connect(view->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] { arrange(); });
    connect(view->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { arrange(); });
    refresh();
    show();
    raise();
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
    ink->setStyleSheet("font-weight:bold;border-bottom:4px solid " + color.name() + ";");
    valid = false;
    preview->hide();
    feedback->hide();
    if (!e.text.trimmed().isEmpty()) {
        try {
            layoutData = compose(e.text, e.size, e.mode, e.font, e.leading);
            valid = true;
            if (layoutData.rich) {
                auto r = layoutData.box;
                double scale = std::min({view->zoom, 490. / r.width(), 178. / r.height()});
                QSize sz(504, qBound(35, qCeil(r.height() * scale + 10), 195));
                QPixmap pix(sz * devicePixelRatioF());
                pix.setDevicePixelRatio(devicePixelRatioF());
                pix.fill(Qt::white);
                QPainter painter(&pix);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.translate(6, 5);
                painter.scale(scale, scale);
                painter.translate(-r.topLeft());
                painter.fillPath(layoutData.outlines(), color);
                painter.end();
                preview->setPixmap(pix);
                preview->show();
            }
        } catch (const QString& err) {
            feedback->setText(err);
            feedback->setStyleSheet("color:#bd501f;");
            feedback->show();
        }
    }
    accept->setEnabled(valid);
    arrange();
}
void TextPanel::arrange() {
    auto bounds = view->viewport()->rect();
    auto pos = view->layoutPages.value(initial.page).topLeft() + anchor * view->zoom -
               QPointF(view->horizontalScrollBar()->value(), view->verticalScrollBar()->value());
    setFixedWidth(qMin(554, bounds.width() - 4));
    layout()->activate();
    adjustSize();
    int x = qBound(2, qRound(pos.x()) - 8, qMax(2, bounds.width() - width() - 2));
    int y = qBound(2, qRound(pos.y()) + 8, qMax(2, bounds.height() - height() - 2));
    move(x, y);
}
void Studio::finishText() {
    if (!editor)
        return;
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
