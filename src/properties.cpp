#include "window.h"
namespace studio {
void Studio::buildInspector() {
    inspector = new QWidget;
    inspector->setObjectName("inspector");
    inspector->setFixedWidth(270);
    auto layout = new QVBoxLayout(inspector);
    layout->setContentsMargins(16, 17, 16, 12);
    layout->setSpacing(12);
    auto row = new QHBoxLayout;
    layout->addLayout(row);
    row->addWidget(title = new QLabel);
    title->setObjectName("title");
    row->addStretch();
    auto close = new QPushButton("×");
    row->addWidget(close);
    connect(close, &QPushButton::clicked, this, [this] {
        if (!discardDraft())
            return;
        inspector->hide();
        if (auto v = ready())
            v->clearSelection();
    });
    details = new QLabel;
    details->setObjectName("sub");
    details->setTextFormat(Qt::PlainText);
    details->setWordWrap(true);
    layout->addWidget(details);
    form = new QFormLayout;
    layout->addLayout(form);
    form->setVerticalSpacing(10);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    content = new QLineEdit;
    content->setMaxLength(4096);
    content->setClearButtonEnabled(true);
    content->setObjectName("textInput");
    form->addRow(tr2("内容", "Text"), content);
    connect(content, &QLineEdit::returnPressed, this, [this] { applyEdit(); });
    fonts = new QComboBox;
    fonts->addItem(tr2("自动匹配", "Auto match"), "");
    for (auto s : QStringList{"Deng|等线|DengXian", "Dengb|等线 粗体|DengXian Bold", "msyh|微软雅黑|YaHei",
                              "simsun|宋体|SimSun", "simhei|黑体|SimHei", "simkai|楷体|KaiTi",
                              "simfang|仿宋|FangSong", "arial|Arial|Arial", "arialbd|Arial Bold|Arial Bold",
                              "times|Times New Roman|Times New Roman", "cour|Courier New|Courier New"}) {
        auto f = s.split('|');
        if (QFileInfo::exists(qEnvironmentVariable("WINDIR") + "/Fonts/" + f[0] +
                              ((f[0] == "msyh" || f[0] == "simsun") ? ".ttc" : ".ttf")))
            fonts->addItem(f[english ? 2 : 1], f[0]);
    }
    form->addRow(tr2("字体", "Font"), fonts);
    auto number = [this](QString label, double lo, double hi, QString unit) {
        auto box = new QDoubleSpinBox;
        box->setRange(lo, hi);
        box->setDecimals(2);
        box->setSuffix(unit);
        form->addRow(label, box);
        return box;
    };
    sizeField = number(tr2("字号", "Size"), .5, 500, " pt");
    xField = number("X", -100000, 100000, " pt");
    yField = number("Y", -100000, 100000, " pt");
    scaleField = number(tr2("缩放", "Scale"), 5, 2000, " %");
    inkColor = new QPushButton;
    form->addRow(tr2("颜色", "Color"), inkColor);
    connect(inkColor, &QPushButton::clicked, this, [this] {
        auto c = QColorDialog::getColor(color, this);
        if (c.isValid()) {
            color = c;
            inkColor->setText(c.name());
            inkColor->setStyleSheet("border:2px solid " + c.name());
        }
    });
    alpha = new QSpinBox;
    alpha->setRange(1, 100);
    alpha->setSuffix(" %");
    form->addRow(tr2("不透明度", "Opacity"), alpha);
    hint = new QLabel;
    hint->setObjectName("sub");
    hint->setWordWrap(true);
    hint->setTextFormat(Qt::PlainText);
    layout->addWidget(hint);
    layout->addStretch();
    apply = new QPushButton(tr2("应用修改", "Apply changes"));
    apply->setObjectName("accent");
    layout->addWidget(apply);
    del = new QPushButton(tr2("删除所选对象", "Delete selection"));
    del->setObjectName("danger");
    layout->addWidget(del);
    connect(apply, &QPushButton::clicked, this, [this] { applyEdit(); });
    connect(del, &QPushButton::clicked, this, [this] { applyEdit(true); });
    inspector->hide();
}
void Studio::setTool(Tool t) {
    auto v = ready();
    if (!discardDraft()) {
        QSignalBlocker block(sections);
        int tab = editMark ? 3 : 2;
        sections->setCurrentIndex(tab);
        ribbon->setCurrentIndex(tab);
        return;
    }
    inspector->hide();
    if (!v)
        return;
    if (t != Tool::Read && !v->rev().info.readOnly.isEmpty()) {
        v->setTool(Tool::Read);
        message(v->rev().info.readOnly);
        return;
    }
    v->setTool(t);
    v->setFocus();
    QString info;
    switch (t) {
    case Tool::Read:
        info = tr2("拖选复制 · 滚轮缩放 · 中键平移 · Page Up / Down 翻页",
                   "Select to copy · Wheel to zoom · Middle button to pan · Page Up / Down");
        break;
    case Tool::Edit:
        info = tr2("点击虚线框内的原文进行编辑，或拖动文字和图片",
                   "Click outlined text to edit, or drag text and images");
        break;
    case Tool::Pick:
        info = tr2("点击批注修改或删除，拖动可移动", "Click to edit or delete markup, drag to move");
        break;
    case Tool::FreeText:
    case Tool::Note:
    case Tool::Text:
    case Tool::Picture:
    case Tool::Signature:
    case Tool::Watermark:
        info = tr2("点击页面设置插入位置", "Click the page to place the object");
        break;
    default:
        info = tr2("在页面上拖动绘制。用“选择批注”调整颜色或删除。",
                   "Drag on page. Select to recolor or remove.");
        break;
    }
    message(v->rev().info.readOnly.isEmpty() ? info : v->rev().info.readOnly);
}
void Studio::chooseImage(bool signature) {
    auto v = ready();
    if (!v)
        return;
    auto file = QFileDialog::getOpenFileName(
        this,
        signature ? tr2("选择签名图片（无证书）", "Select signature image (no certificate)")
                  : tr2("选择图片", "Insert image"),
        {}, "Images (*.png *.jpg *.jpeg *.bmp)");
    if (file.isEmpty())
        return;
    QImageReader image(file);
    image.setAutoTransform(true);
    auto sz = image.size();
    if (!sz.isValid() || qint64(sz.width()) * sz.height() > 24000000) {
        warn(tr2("图片无法读取或超过 2400 万像素。", "Invalid image or over 24 megapixels."));
        return;
    }
    auto decoded = image.read();
    if (decoded.isNull()) {
        warn(image.errorString());
        return;
    }
    stageImage(decoded, signature, false);
}
void Studio::pasteImage(bool placeNow) {
    if (!ready())
        return;
    if ((editor && editor->modified()) ||
        (inspector->isVisible() && (creating || propertyValues() != draftValues))) {
        message(tr2("请先应用当前输入，再粘贴图片。", "Apply current edits before pasting an image."));
        return;
    }
    auto clipboard = QApplication::clipboard();
    auto data = clipboard->mimeData();
    if (!data || (!data->hasImage() && !data->hasFormat("image/png"))) {
        message(tr2("剪贴板中没有图片。", "There is no image on the clipboard."));
        return;
    }
    QImage image;
    if (data->hasFormat("image/png")) {
        auto bytes = data->data("image/png");
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, "png");
        auto size = reader.size();
        if (size.isValid() && qint64(size.width()) * size.height() <= 24000000)
            image = reader.read();
    } else
        image = clipboard->image();
    stageImage(image, false, placeNow);
}
void Studio::stageImage(QImage image, bool signature, bool placeNow) {
    auto v = ready();
    if (!v)
        return;
    if (image.isNull() || qint64(image.width()) * image.height() > 24000000) {
        message(tr2("图片无效或超过 2400 万像素。", "Invalid image or over 24 megapixels."));
        return;
    }
    if (!v->rev().info.readOnly.isEmpty()) {
        message(v->rev().info.readOnly);
        return;
    }
    if (!discardDraft())
        return;
    pendingImage = image;
    if (!placeNow) {
        setTool(signature ? Tool::Signature : Tool::Picture);
        return;
    }
    auto f = v->visibleFrame(v->page);
    if (!f) {
        setTool(Tool::Picture);
        return;
    }
    auto rect = v->layoutPages[v->page];
    auto visible =
        rect.intersected(QRectF(v->viewport()->rect())
                             .translated(v->horizontalScrollBar()->value(), v->verticalScrollBar()->value()));
    auto center = ((visible.isEmpty() ? rect : visible).center() - rect.topLeft()) / v->zoom;
    auto sz = image.deviceIndependentSize() * .75;
    auto limit = rect.size() * (.72 / v->zoom);
    if (sz.width() > limit.width() || sz.height() > limit.height())
        sz.scale(limit, Qt::KeepAspectRatio);
    double w = rect.width() / v->zoom, h = rect.height() / v->zoom;
    QPointF anchor(qBound(0., center.x() - sz.width() / 2, w - sz.width()),
                   qBound(sz.height(), center.y() + sz.height() / 2, h));
    auto at = f->display.inverted().map(anchor);
    sections->setCurrentIndex(2);
    setTool(Tool::Edit);
    Change e{Op::Image, v->page};
    e.width = sz.width();
    e.pos = at;
    e.image = image;
    mutation(v, [e](const Source& s) { return change(s, e); });
}
void Studio::gesture(View* v, Tool t, int page, const QPolygonF& pts) {
    if (pts.isEmpty())
        return;
    inspector->hide();
    auto pt = pts.first(), end = pts.last();
    if (t == Tool::Edit) {
        auto& obj = v->selected;
        if (obj.index < 0) {
            message(tr2("未找到可编辑对象。扫描件、轮廓字和嵌套表单暂不支持。",
                        "No editable object. Scans, outlines and nested forms are unsupported."));
            return;
        }
        if (!obj.reason.isEmpty()) {
            warn(obj.reason);
            return;
        }
        if (QLineF(pt, end).length() * v->zoom > 4) {
            Change e{Op::Transform, page, obj.index};
            e.pos = end - pt;
            mutation(v, [e](const Source& s) { return change(s, e); });
            return;
        }
        draft = {Op::Replace, page, obj.index, obj.text, {}, obj.size, obj.color, {obj.m.e, obj.m.f}};
        if (obj.kind == FPDF_PAGEOBJ_TEXT) {
            if (obj.composed) {
                draft.font = obj.font;
                draft.mode = obj.mode;
                draft.leading = obj.leading;
            }
            startText(v, false, false);
        } else
            inspectSelection(v, false, false);
        return;
    }
    if (t == Tool::Pick && v->marked.index >= 0 && QLineF(pt, end).length() * v->zoom > 4) {
        auto m = v->marked;
        if (!m.owned) {
            message(tr2("外部批注不支持移动。", "Moving external markup is unavailable."));
            return;
        }
        m.box.translate(end - pt);
        m.anchor += end - pt;
        mutation(v, [m, page](const Source& s) { return annotate(s, page, m); });
        return;
    }
    if (t == Tool::FreeText || (t == Tool::Pick && v->marked.type == FPDF_ANNOT_FREETEXT)) {
        if (t == Tool::FreeText) {
            v->marked = Mark{-1, FPDF_ANNOT_FREETEXT, {}, QColor(13, 104, 99)};
            v->marked.anchor = pt;
        }
        const auto& m = v->marked;
        draft = {Op::Insert, page, m.index, m.note, m.font, m.size, m.color, m.anchor};
        draft.mode = m.mode;
        draft.leading = m.leading;
        startText(v, true, t == Tool::FreeText);
        return;
    }
    if (t == Tool::Pick || t == Tool::Note) {
        if (t == Tool::Note)
            v->marked = Mark{-1, FPDF_ANNOT_TEXT, QRectF(pt, QSizeF(23, 23)), markColor};
        else if (v->marked.index < 0) {
            message(tr2("此处没有可选批注", "No supported markup here"));
            return;
        }
        draft = {};
        draft.page = page;
        inspectSelection(v, true, t == Tool::Note);
        return;
    }
    if (t == Tool::Text || t == Tool::Watermark || t == Tool::Picture || t == Tool::Signature) {
        draft = {};
        draft.op = Op::Insert;
        draft.page = page;
        draft.pos = pt;
        if (t == Tool::Watermark) {
            draft.size = 38;
            draft.color = QColor(53, 89, 113, 70);
            draft.text = tr2("内部资料", "DRAFT");
        }
        if (t == Tool::Picture || t == Tool::Signature) {
            draft.op = Op::Image;
            draft.image = pendingImage;
            draft.width = t == Tool::Signature ? 112 : 180;
        }
        if (draft.op == Op::Image)
            inspectSelection(v, false, true);
        else
            startText(v, false, true);
        return;
    }
    if (QLineF(pt, end).length() < 2 && t != Tool::Ink)
        return;
    Mark m;
    m.color = markColor;
    m.box = QRectF(pt, end).normalized();
    switch (t) {
    case Tool::Rectangle:
        m.type = FPDF_ANNOT_SQUARE;
        break;
    case Tool::Ellipse:
        m.type = FPDF_ANNOT_CIRCLE;
        break;
    case Tool::Highlight:
        m.type = FPDF_ANNOT_HIGHLIGHT;
        break;
    case Tool::Underline:
        m.type = FPDF_ANNOT_UNDERLINE;
        break;
    case Tool::Strike:
        m.type = FPDF_ANNOT_STRIKEOUT;
        break;
    case Tool::Ink:
    case Tool::Arrow:
        m.type = FPDF_ANNOT_INK;
        m.arrow = t == Tool::Arrow;
        m.stroke = pts;
        break;
    default:
        return;
    }
    if (t >= Tool::Highlight && t <= Tool::Strike) {
        // Snap a single dragged line to its glyphs when possible.
        auto f = v->visibleFrame(page);
        auto area = f->display.mapRect(m.box).adjusted(-1, -2, 1, 2);
        QRectF glyphs;
        for (const auto& g : f->glyphs)
            if (area.intersects(g.rect))
                glyphs = glyphs.united(g.rect);
        if (!glyphs.isEmpty())
            m.box = f->display.inverted().mapRect(glyphs).adjusted(-1, -1, 1, 1);
    }
    mutation(v, [page, m](const Source& s) { return annotate(s, page, m); });
}
void Studio::inspectSelection(View* v, bool isMark, bool isNew) {
    editMark = isMark;
    creating = isNew;
    bool image = !isMark;
    title->setText(isMark ? tr2("批注属性", "Annotation") : tr2("图片属性", "Image"));
    details->setText(isMark ? tr2("编辑批注内容、颜色和透明度", "Edit contents, color and opacity")
                     : v->tool == Tool::Signature
                         ? tr2("仅为图片签名，不含数字证书。", "Visual signature only.")
                         : tr2("等比例缩放", "Proportional scaling"));
    form->setRowVisible(content, isMark);
    form->setRowVisible(fonts, false);
    form->setRowVisible(sizeField, false);
    form->setRowVisible(xField, !isMark);
    form->setRowVisible(yField, !isMark);
    form->setRowVisible(scaleField, image);
    form->setRowVisible(inkColor, !image);
    form->setRowVisible(alpha, !image);
    content->setText(isMark ? v->marked.note : draft.text);
    fonts->setCurrentIndex(0);
    sizeField->setValue(draft.size);
    xField->setValue(draft.pos.x());
    yField->setValue(draft.pos.y());
    scaleField->setValue(100);
    color = isMark ? v->marked.color : draft.color;
    inkColor->setText(color.name());
    inkColor->setStyleSheet("border:2px solid " + color.name());
    alpha->setValue(qRound(color.alphaF() * 100));
    del->setVisible(!creating);
    hint->setText(isMark ? tr2("修改后点击应用。", "Apply to commit changes.")
                         : tr2("位置为图片左下角。X 向右，Y 向上。", "Lower-left corner. X right, Y up."));
    draftValues = propertyValues();
    auto area = QRect(v->viewport()->mapTo(this, QPoint()), v->viewport()->size()).adjusted(6, 6, -6, -6);
    auto frame = v->visibleFrame(draft.page);
    QPointF at = (isMark ? v->marked.box.center() : v->selected.box.center());
    if (creating && !isMark)
        at = draft.pos;
    auto point = v->layoutPages[draft.page].topLeft() + frame->display.map(at) * v->zoom -
                 QPointF(v->horizontalScrollBar()->value(), v->verticalScrollBar()->value());
    int left = point.x() > area.width() / 2 ? area.left() : area.right() - inspector->width();
    inspector->setGeometry(left, area.top(), 270,
                           qMin(area.height(), qMax(340, inspector->sizeHint().height())));
    inspector->show();
    inspector->raise();
    if (!image) {
        content->setFocus();
        content->selectAll();
    }
}
QVariantList Studio::propertyValues() const {
    return {content->text(), fonts->currentIndex(), sizeField->value(),
            xField->value(), yField->value(),       scaleField->value(),
            color,           alpha->value()};
}
void Studio::restructure(bool merge) {
    auto v = ready();
    if (!v || !editor || creating || editMark || v->selected.kind != FPDF_PAGEOBJ_TEXT) {
        warn(tr2("请先在编辑模式下选中一段原文。", "Select an existing text object first."));
        return;
    }
    if (editor->modified()) {
        warn(tr2("请先应用当前属性修改。", "Apply pending property changes first."));
        return;
    }
    int cut = 0;
    double leading = 0;
    if (!merge) {
        cut = editor->input->textCursor().position();
        if (editor->input->textCursor().hasSelection() || cut <= 0 ||
            cut >= editor->input->toPlainText().size()) {
            warn(tr2("请在画布内点击要拆分的位置。", "Click between characters in the Text field first."));
            editor->input->setFocus();
            return;
        }
        bool ok = false;
        leading = QInputDialog::getDouble(this, tr2("拆分文字", "Split text"),
                                          tr2("第二段的行距（磅）\n0 表示保留在原行，正值表示另起一行。",
                                              "Line spacing in points\n0 keeps both runs on the same line."),
                                          0, 0, 1000, 2, &ok);
        if (!ok)
            return;
    }
    mutation(v, [page = draft.page, index = draft.index, cut, leading](const Source& s) {
        return reshapeText(s, page, index, cut, leading);
    });
}
void Studio::applyEdit(bool erase) {
    if (editor) {
        commitText(erase);
        return;
    }
    auto v = ready();
    if (!v || !inspector->isVisible() || (creating && erase) || v->selectionPage != draft.page)
        return;
    auto tint = color;
    if (alpha->value() != qRound(color.alphaF() * 100))
        tint.setAlphaF(alpha->value() / 100.);
    if (editMark) {
        auto m = v->marked;
        m.color = tint;
        m.note = content->text();
        if (m.type == FPDF_ANNOT_TEXT && m.note.trimmed().isEmpty() && !erase) {
            content->setFocus();
            return;
        }
        if (creating)
            markColor = tint;
        mutation(v, [m, erase, i = draft.page](const Source& s) { return annotate(s, i, m, erase); });
        return;
    }
    auto e = draft;
    e.pos = {xField->value(), yField->value()};
    if (qAbs(e.pos.x() - draft.pos.x()) < .0051)
        e.pos.setX(draft.pos.x());
    if (qAbs(e.pos.y() - draft.pos.y()) < .0051)
        e.pos.setY(draft.pos.y());
    if (erase)
        e.op = Op::Remove;
    else if (e.op == Op::Image)
        e.width *= scaleField->value() / 100.;
    else if (v->selected.kind == FPDF_PAGEOBJ_IMAGE) {
        e.op = Op::Transform;
        e.pos -= draft.pos;
        e.scale = scaleField->value() / 100.;
    } else {
        return;
    }
    mutation(v, [e](const Source& s) { return change(s, e); });
}
} // namespace studio
