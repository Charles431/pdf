#include "batch.h"
#include "window.h"
namespace studio {
namespace {
QString humanSize(qint64 n) {
    return QLocale().formattedDataSize(n, 2, QLocale::DataSizeTraditionalFormat);
}
QPushButton* push(QBoxLayout* row, const QString& name, const QString& id, std::function<void()> fn) {
    auto b = new QPushButton(name);
    b->setObjectName(id);
    b->setCursor(Qt::PointingHandCursor);
    row->addWidget(b);
    QObject::connect(b, &QPushButton::clicked, b, std::move(fn));
    return b;
}
QString stateName(int state) {
    return QStringList{tr2("等待", "Queued"),    tr2("处理中", "Running"), tr2("完成", "Done"),
                       tr2("已跳过", "Skipped"), tr2("失败", "Failed"),    tr2("已取消", "Cancelled"),
                       tr2("已预览", "Preview")}
        .value(state);
}
QLabel* plainLabel() {
    auto label = new QLabel;
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}
} // namespace
BatchDialog::BatchDialog(Studio* owner) : QDialog(owner), studio(owner) {
    setWindowTitle(tr2("PDF Studio · 批量工具", "PDF Studio · Batch tools"));
    resize(1080, 730);
    setWindowFlag(Qt::WindowMinMaxButtonsHint);
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(18, 15, 18, 15);
    root->setSpacing(10);
    setup = new QWidget;
    root->addWidget(setup);
    auto form = new QVBoxLayout(setup);
    form->setContentsMargins(0, 0, 0, 0);
    auto header = new QHBoxLayout;
    form->addLayout(header);
    action = new QComboBox;
    action->setObjectName("operation");
    action->addItems({tr2("文字识别 OCR", "Offline OCR"), tr2("压缩 PDF", "Compress PDF"),
                      tr2("导出 PNG", "Export PNG"), tr2("导出 JPEG", "Export JPEG")});
    header->addWidget(action);
    option = new QComboBox;
    option->setObjectName("taskOption");
    header->addWidget(option);
    range = new QComboBox;
    range->setObjectName("taskRange");
    range->addItems(
        {tr2("全部页面", "All pages"), tr2("当前页", "Current page"), tr2("指定页码", "Page range")});
    header->addWidget(range);
    custom = new QLineEdit;
    custom->setObjectName("customRange");
    custom->setMaximumWidth(148);
    custom->setPlaceholderText("1,3-5");
    header->addWidget(custom);
    header->addStretch();
    push(header, tr2("添加文件", "Add files"), "addFiles", [this] {
        for (auto path :
             QFileDialog::getOpenFileNames(this, tr2("选择文档", "Select PDFs"), {}, "PDF (*.pdf)"))
            enqueue(path);
    });
    push(header, tr2("移除所选", "Remove"), "removeTask", [this] {
        int row = table->currentRow();
        if (row < 0)
            return;
        files.removeAt(row);
        table->removeRow(row);
        refreshDetails();
        updateSummary();
    });
    push(header, tr2("清空", "Clear"), "clearQueue", [this] {
        files.clear();
        table->setRowCount(0);
        refreshDetails();
        updateSummary();
    });
    auto output = new QHBoxLayout;
    form->addLayout(output);
    output->addWidget(new QLabel(tr2("输出目录", "Output folder")));
    folder = new QLineEdit;
    folder->setObjectName("outputFolder");
    folder->setPlaceholderText(tr2("默认在各原文件旁生成新副本", "New copies beside each source by default"));
    output->addWidget(folder, 1);
    push(output, tr2("浏览…", "Browse…"), "browse", [this] {
        auto dir = QFileDialog::getExistingDirectory(this, tr2("输出到", "Export to"), folder->text());
        if (!dir.isEmpty())
            folder->setText(dir);
    });
    auto language = new QHBoxLayout;
    form->addLayout(language);
    models = plainLabel();
    language->addWidget(models, 1);
    import = push(language, tr2("导入模型…", "Import models…"), "importModels", [this] { importModels(); });
    auto splitter = new QSplitter(Qt::Horizontal);
    root->addWidget(splitter, 1);
    table = new QTableWidget(0, 3);
    table->setObjectName("tasks");
    table->setHorizontalHeaderLabels({tr2("文件", "File"), tr2("状态", "Status"), tr2("处理结果", "Result")});
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setShowGrid(false);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(42);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(0, 160);
    splitter->addWidget(table);
    auto details = new QWidget;
    auto layout = new QVBoxLayout(details);
    layout->setContentsMargins(8, 0, 0, 0);
    viewer = new QStackedWidget;
    layout->addWidget(viewer, 1);
    auto words = new QWidget;
    auto wordLayout = new QVBoxLayout(words);
    wordLayout->setContentsMargins(0, 0, 0, 0);
    auto searchRow = new QHBoxLayout;
    wordLayout->addLayout(searchRow);
    find = new QLineEdit;
    find->setPlaceholderText(tr2("搜索识别结果", "Search recognized text"));
    find->setObjectName("ocrQuery");
    searchRow->addWidget(find, 1);
    text = new QPlainTextEdit;
    text->setReadOnly(true);
    text->setObjectName("ocrText");
    auto findNext = [this] {
        if (find->text().isEmpty())
            return;
        if (!text->find(find->text())) {
            text->moveCursor(QTextCursor::Start);
            if (!text->find(find->text()))
                status->setText(tr2("未找到", "No matches"));
        }
    };
    push(searchRow, tr2("查找", "Find"), "findOcr", findNext);
    connect(find, &QLineEdit::returnPressed, this, findNext);
    push(searchRow, tr2("复制全部", "Copy all"), "copyOcr",
         [this] { QApplication::clipboard()->setText(text->toPlainText()); });
    wordLayout->addWidget(text, 1);
    viewer->addWidget(words);
    auto comparison = new QWidget;
    auto pair = new QHBoxLayout(comparison);
    pair->setContentsMargins(0, 0, 0, 0);
    for (int i = 0; i < 2; ++i) {
        auto stack = new QVBoxLayout;
        pair->addLayout(stack, 1);
        stack->addWidget(new QLabel(i ? tr2("压缩后", "After") : tr2("原页面", "Before")));
        auto label = new QLabel;
        label->setAlignment(Qt::AlignCenter);
        label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        stack->addWidget(label, 1);
        (i ? after : before) = label;
    }
    viewer->addWidget(comparison);
    auto empty = plainLabel();
    empty->setText(tr2("选择文件查看处理结果", "Select a file to inspect results"));
    empty->setAlignment(Qt::AlignCenter);
    viewer->addWidget(empty);
    info = plainLabel();
    info->setMaximumHeight(112);
    layout->addWidget(info);
    auto actions = new QHBoxLayout;
    layout->addLayout(actions);
    actions->addStretch();
    inspect = push(actions, tr2("放大对比", "Zoom comparison"), "compare", [this] { fullComparison(); });
    open = push(actions, tr2("打开结果 PDF", "Open result"), "openResult", [this] {
        int row = table->currentRow();
        if (row >= 0 && row < files.size() && files[row].output.endsWith(".pdf"))
            studio->openFile(files[row].output);
    });
    splitter->addWidget(details);
    splitter->setSizes({480, 560});
    status = plainLabel();
    root->addWidget(status);
    progress = new QProgressBar;
    progress->setRange(0, 1);
    progress->setValue(0);
    root->addWidget(progress);
    auto bottom = new QHBoxLayout;
    root->addLayout(bottom);
    summary = plainLabel();
    bottom->addWidget(summary, 1);
    preview = push(bottom, tr2("预览所选", "Preview selected"), "preview", [this] { begin(false, true); });
    retry =
        push(bottom, tr2("重试失败或取消项", "Retry incomplete"), "retry", [this] { begin(true, false); });
    cancel = push(bottom, tr2("取消队列", "Cancel queue"), "cancelJobs", [this] { stop(); });
    start = push(bottom, tr2("处理全部", "Start all"), "accent", [this] { begin(false, false); });
    for (auto b : findChildren<QPushButton*>())
        b->setAutoDefault(false);
    connect(action, &QComboBox::currentIndexChanged, this, [this] { refreshOptions(); });
    connect(range, &QComboBox::currentIndexChanged, this,
            [this] { custom->setVisible(range->currentIndex() == 2); });
    connect(table, &QTableWidget::currentCellChanged, this, [this] { refreshDetails(); });
    connect(&process, &QProcess::readyReadStandardOutput, this, [this] { readOutput(); });
    connect(&process, &QProcess::readyReadStandardError, this, [this] { process.readAllStandardError(); });
    connect(&process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus state) {
        finish(code == 0 && state == QProcess::NormalExit);
    });
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            workerError = process.errorString();
            finish(false);
        }
    });
    refreshOptions();
    setBusy(false);
}
BatchDialog::~BatchDialog() {
    process.disconnect(this);
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(5000);
    }
}
void BatchDialog::reject() {
    if (busy) {
        hide();
        return;
    }
    QDialog::reject();
}
void BatchDialog::choose(int kind) {
    if (!busy) {
        action->setCurrentIndex(kind);
        auto v = studio->ready();
        if (v && !v->path.isEmpty() && !v->dirty())
            enqueue(v->path, v->page);
        else if (v && v->dirty())
            status->setText(
                tr2("请保存修改后加入当前文档。队列读取磁盘文件。",
                    "Save changes before adding the current document. The queue reads disk files."));
    }
    show();
    raise();
    activateWindow();
}
QString BatchDialog::modelFolder() const {
    auto folder = studio->settings.value("ocr/models").toString();
    if (!folder.isEmpty() && QDir(folder).exists())
        return folder;
    auto base = QCoreApplication::applicationDirPath();
    if (QDir(base + "/tessdata").exists())
        return base + "/tessdata";
    for (auto rel : {"../PDFStudio-OCR-0.3.2/tessdata", "../PDFStudio-OCR-0.3.1/tessdata",
                     "../PDFStudio-OCR-0.3.0/tessdata", "../PDFStudio-OCR-0.2.0/tessdata"}) {
        auto nearby = QDir(base).absoluteFilePath(rel);
        if (QDir(nearby).exists())
            return nearby;
    }
    return QDir(base).absoluteFilePath("../PDFStudio-OCR-0.3.2/tessdata");
}
void BatchDialog::refreshModels() {
    if (action->currentIndex() != 0)
        return;
    auto dir = QDir(modelFolder());
    auto available = dir.entryList({"chi_sim.traineddata", "eng.traineddata"}, QDir::Files);
    models->setText(available.isEmpty()
                        ? tr2("导入离线语言模型后即可识别。已有文字层的页面将跳过。",
                              "Import offline models to recognize scans. Pages with text are skipped.")
                        : tr2("本地模型  ", "Local models  ") + available.join("  ·  ") +
                              tr2("    自动跳过已有文字层的页面", "    Pages with text are skipped"));
    models->setToolTip(dir.absolutePath());
}
void BatchDialog::importModels() {
    auto names = QFileDialog::getOpenFileNames(
        this, tr2("选择同一目录中的语言文件", "Select language files in one folder"), modelFolder(),
        "Tesseract (chi_sim.traineddata eng.traineddata)");
    if (names.isEmpty())
        return;
    studio->settings.setValue("ocr/models", QFileInfo(names.first()).absolutePath());
    refreshModels();
}
void BatchDialog::refreshOptions() {
    int kind = action->currentIndex();
    option->clear();
    if (kind == 0) {
        option->addItem(tr2("简体中文 + English", "Chinese + English"), "chi_sim+eng");
        option->addItem(tr2("简体中文", "Simplified Chinese"), "chi_sim");
        option->addItem("English", "eng");
        refreshModels();
    } else if (kind == 1) {
        option->addItem(tr2("高质量", "High quality"), "0");
        option->addItem(tr2("均衡", "Balanced"), "1");
        option->addItem(tr2("高压缩", "Small file"), "2");
        option->setCurrentIndex(1);
        models->setText(tr2("预览所选文件的当前页。开始处理后将压缩整份文档并另存。",
                            "Preview the selected page. Start compresses the whole document to a new file."));
    } else {
        for (int dpi : {96, 150, 300})
            option->addItem(QString::number(dpi) + " dpi", QString::number(dpi));
        option->setCurrentIndex(1);
        models->setText(tr2("每份文档导出到独立文件夹，每页一张图片。",
                            "Export one image per page into a separate folder for each PDF."));
    }
    import->setVisible(kind == 0);
    preview->setVisible(kind == 1);
    range->setVisible(kind != 1);
    custom->setVisible(kind != 1 && range->currentIndex() == 2);
    status->setText(tr2("当前页按加入队列时的页码计算，外部文件从第 1 页开始。",
                        "Current page is captured when added. External files start on page 1."));
    refreshDetails();
}
void BatchDialog::enqueue(QString path, int page) {
    if (busy)
        return;
    path = QFileInfo(path).absoluteFilePath();
    int i = 0;
    for (; i < files.size(); ++i)
        if (!files[i].path.compare(path, Qt::CaseInsensitive))
            break;
    if (i == files.size()) {
        files.append(Item{path, page});
        table->insertRow(i);
        for (int j = 0; j < 3; ++j)
            table->setItem(i, j, new QTableWidgetItem);
    } else
        files[i].page = page;
    updateRow(i);
    table->setCurrentCell(i, 0);
    updateSummary();
}
void BatchDialog::updateRow(int row) {
    const auto& item = files[row];
    table->item(row, 0)->setText(QFileInfo(item.path).fileName());
    table->item(row, 0)->setToolTip(QDir::toNativeSeparators(item.path));
    table->item(row, 1)->setText(stateName(item.state));
    table->item(row, 2)->setText(item.message);
    table->item(row, 2)->setToolTip(item.message + "\n" + item.output);
    if (row == table->currentRow())
        refreshDetails();
}
void BatchDialog::showImage(QLabel* label, const QString& path) {
    QPixmap pix(path);
    if (pix.isNull())
        label->clear();
    else
        label->setPixmap(
            pix.scaled(label->size().expandedTo({64, 64}), Qt::KeepAspectRatio, Qt::SmoothTransformation));
}
void BatchDialog::resizeEvent(QResizeEvent* e) {
    QDialog::resizeEvent(e);
    if (viewer->currentIndex() == 1)
        QTimer::singleShot(0, this, [this] {
            if (viewer->currentIndex() == 1)
                refreshDetails();
        });
}
void BatchDialog::fullComparison() {
    int row = table->currentRow();
    if (row < 0 || files[row].previewBase.isEmpty())
        return;
    auto base = files[row].previewBase;
    QDialog dialog(this);
    dialog.setWindowTitle(
        tr2("原页面与压缩结果 · 同步滚动", "Original and compressed · synchronized scrolling"));
    auto layout = new QHBoxLayout(&dialog);
    QScrollArea* first = nullptr;
    for (QString tail : {".before.png", ".after.png"}) {
        auto column = new QVBoxLayout;
        layout->addLayout(column, 1);
        column->addWidget(new QLabel(first ? tr2("压缩后", "After") : tr2("原页面", "Before")));
        auto scroll = new QScrollArea;
        column->addWidget(scroll, 1);
        auto label = new QLabel;
        label->setPixmap(QPixmap(base + tail));
        label->adjustSize();
        scroll->setWidget(label);
        if (first) {
            auto sync = [](QScrollBar* a, QScrollBar* b) {
                QObject::connect(a, &QScrollBar::valueChanged, b, &QScrollBar::setValue);
                QObject::connect(b, &QScrollBar::valueChanged, a, &QScrollBar::setValue);
            };
            sync(first->horizontalScrollBar(), scroll->horizontalScrollBar());
            sync(first->verticalScrollBar(), scroll->verticalScrollBar());
        } else
            first = scroll;
    }
    dialog.resize(size());
    dialog.exec();
}
void BatchDialog::refreshDetails() {
    int i = table->currentRow();
    const auto item = (i >= 0 && i < files.size()) ? files.at(i) : Item{};
    bool fresh = item.state == Waiting;
    int kind = fresh ? action->currentIndex() : item.kind;
    viewer->setCurrentIndex(qMin(kind, 2));
    text->setPlainText(item.text);
    if (kind == 1) {
        before->clear();
        after->clear();
        if (!item.previewBase.isEmpty()) {
            showImage(before, item.previewBase + ".before.png");
            showImage(after, item.previewBase + ".after.png");
        }
    }
    info->setText(item.message + "\n" + QDir::toNativeSeparators(item.output));
    inspect->setVisible(!item.previewBase.isEmpty());
    open->setVisible(kind <= 1 && item.state == Success);
}
void BatchDialog::updateSummary() {
    int done = 0, failed = 0, skip = 0, cancelled = 0;
    for (const auto& job : std::as_const(files)) {
        done += job.state == Success;
        failed += job.state == Failed;
        skip += job.state == Skipped;
        cancelled += job.state == Cancelled;
    }
    retry->setEnabled(!busy && (failed || cancelled));
    summary->setText(tr2("共 %1 份   完成 %2   跳过 %3   失败 %4   取消 %5",
                         "Files %1   Done %2   Skipped %3   Failed %4   Cancelled %5")
                         .arg(files.size())
                         .arg(done)
                         .arg(skip)
                         .arg(failed)
                         .arg(cancelled));
}
void BatchDialog::setBusy(bool value) {
    busy = value;
    setup->setEnabled(!busy);
    start->setEnabled(!busy);
    preview->setEnabled(!busy);
    cancel->setEnabled(busy);
    updateSummary();
}
void BatchDialog::begin(bool retryOnly, bool justPreview) {
    if (busy || files.empty() || (justPreview && table->currentRow() < 0)) {
        status->setText(tr2("请先加入并选择文件。", "Add and select a file first."));
        return;
    }
    if (!folder->text().trimmed().isEmpty() && !QDir(folder->text().trimmed()).exists()) {
        status->setText(tr2("请先选择存在的输出目录。", "Choose an existing destination."));
        return;
    }
    if (action->currentIndex() != 1 && range->currentIndex() == 2 && custom->text().trimmed().isEmpty()) {
        status->setText(tr2("请输入页码范围。", "Enter a page range."));
        return;
    }
    previewOnly = justPreview;
    stopping = false;
    active = -1;
    for (int i = 0; i < files.size(); ++i) {
        auto& file = files[i];
        if ((justPreview && i != table->currentRow()) ||
            (retryOnly && file.state != Failed && file.state != Cancelled))
            continue;
        file = Item{file.path, file.page};
        file.kind = action->currentIndex();
        file.setting = option->currentData().toString();
        file.area = file.kind == 1 || range->currentIndex() == 0 ? "all"
                    : range->currentIndex() == 1                 ? QString::number(file.page + 1)
                                                                 : custom->text().trimmed();
        updateRow(i);
    }
    setBusy(true);
    advance();
}
void BatchDialog::advance() {
    if (!busy)
        return;
    while (++active < files.size()) {
        auto& job = files[active];
        if (job.state != Waiting || job.area.isEmpty())
            continue;
        if (stopping) {
            job.state = Cancelled;
            updateRow(active);
            continue;
        }
        job.state = Running;
        destination = folder->text().trimmed();
        if (destination.isEmpty())
            destination = QFileInfo(job.path).absolutePath();
        destination = QDir(destination).absolutePath();
        stage = std::make_unique<QTemporaryDir>(QDir(destination).filePath(".pdfstudio-XXXXXX"));
        if (!stage->isValid()) {
            job.state = Failed;
            job.message = stage->errorString();
            updateRow(active);
            updateSummary();
            continue;
        }
        stagePath = stage->filePath(job.kind < 2 ? "result.pdf" : "pages");
        table->setCurrentCell(active, 0);
        updateRow(active);
        progress->setRange(0, 0);
        status->setText(tr2("正在读取  ", "Opening  ") + QFileInfo(job.path).fileName());
        response = {};
        workerError.clear();
        QString kind = QStringList{"ocr", "compress", "png", "jpg"}[job.kind];
        process.start(QCoreApplication::applicationDirPath() + "/PDFStudioWorker.exe",
                      {kind, job.path, stagePath, job.area, job.setting, modelFolder(),
                       QString::number(job.page), english ? "en" : "zh", "studio-0.3.2"});
        return;
    }
    active = -1;
    stage.reset();
    progress->setRange(0, 1);
    progress->setValue(stopping ? 0 : 1);
    status->setText(stopping
                        ? tr2("队列已取消。", "Queue cancelled.")
                        : tr2("处理结束，选择文件查看结果。", "Finished. Select a file to see its results."));
    setBusy(false);
}
void BatchDialog::readOutput() {
    if (active < 0 || active >= files.size())
        return;
    auto& job = files[active];
    while (process.canReadLine()) {
        auto msg = QJsonDocument::fromJson(process.readLine()).object();
        if (msg.contains("error"))
            workerError = msg["error"].toString();
        if (msg.contains("candidate"))
            job.message = humanSize(QFileInfo(job.path).size()) + " → " +
                          humanSize(msg["candidate"].toInteger()) + "  ";
        if (msg.contains("finished"))
            response = msg;
        if (msg.contains("total")) {
            progress->setRange(0, msg["total"].toInt());
            progress->setValue(msg["done"].toInt());
        }
        if (msg.contains("checking"))
            status->setText(tr2("正在回读验证…", "Verifying output…"));
        if (!msg.contains("page"))
            continue;
        int page = msg["page"].toInt();
        auto label = tr2("第 %1 页", "Page %1").arg(page);
        status->setText(QFileInfo(job.path).fileName() + "    " + label);
        if (job.kind == 0) {
            auto heading = msg["skip"].toBool()
                               ? tr2("已有文字，已跳过", "Existing text, skipped")
                               : tr2("置信度 %1%", "Confidence %1%").arg(msg["confidence"].toInt());
            if (msg["warning"].toBool())
                heading += msg["text"].toString().isEmpty() ? tr2(" · 未识别到文字", " · No text")
                                                            : tr2(" · 请复核", " · Review");
            auto part = label + "    " + heading + "\n" + msg["text"].toString() + "\n";
            if (job.text.size() < 2000000) {
                job.text += part;
                if (job.text.size() >= 2000000)
                    job.text += tr2("预览已截断，完整文字请查阅结果 PDF。",
                                    "Preview truncated. Open PDF for full text.");
                if (active == table->currentRow())
                    text->appendPlainText(part);
            }
        }
    }
}
QString BatchDialog::publish(Item& item) {
    const QString tag = QStringList{"-OCR", "-compressed", "-PNG", "-JPEG"}[item.kind];
    auto base = QFileInfo(item.path).completeBaseName() + tag;
    // Rename within the destination volume. No overwrite flag, even in a race.
    for (int suffix = 0; suffix < 10000; ++suffix) {
        const auto name =
            base + (suffix ? "-" + QString::number(suffix) : QString()) + (item.kind < 2 ? ".pdf" : "");
        const auto target = QDir(destination).filePath(name);
        if (QFileInfo::exists(target))
            continue;
        if (QDir().rename(stagePath, target))
            return target;
        if (!QFileInfo::exists(target))
            break;
    }
    throw tr2("无法写入新文件。请检查输出目录。", "Cannot publish the new output. Check the folder.");
}
void BatchDialog::finish(bool ok) {
    if (!busy || active < 0 || active >= files.size())
        return;
    readOutput();
    auto& item = files[active];
    int changed = response["changed"].toInt();
    if (stopping)
        item.state = Cancelled;
    else if (!ok || !response["finished"].toBool()) {
        item.state = Failed;
        item.message =
            workerError.isEmpty() ? tr2("后台进程异常退出。", "Worker stopped unexpectedly.") : workerError;
    } else if (!changed) {
        item.state = Skipped;
        item.message += item.kind == 1 ? tr2("没有缩小，已跳过输出。", "No size reduction. Output skipped.")
                                       : tr2("已有文字层，已跳过。", "Pages already contain text.");
    } else
        try {
            auto in = response["input"].toInteger(), out = response["output"].toInteger();
            if (item.kind == 1) {
                item.message =
                    tr2("%1 → %2   节省 %3%   已优化 %4 张图片", "%1 → %2   Saved %3%   %4 images optimized")
                        .arg(humanSize(in), humanSize(out))
                        .arg(100. * (in - out) / in, 0, 'f', 1)
                        .arg(response["images"].toInt());
                check(previews.isValid(), "预览目录不可用。", "Preview directory unavailable.");
                item.previewBase = previews.filePath(QString::number(++previewId));
                for (QString ext : {".before.png", ".after.png"})
                    check(QFile::copy(stagePath + ext, item.previewBase + ext), "预览写入失败。",
                          "Preview unavailable.");
            } else if (item.kind == 0) {
                item.message = tr2("识别 %1 页，跳过 %2 页，请复核 %3 页", "OCR %1 · skipped %2 · review %3")
                                   .arg(changed)
                                   .arg(response["skipped"].toInt())
                                   .arg(response["warnings"].toInt());
            } else
                item.message = tr2("%1 张图片  ", "%1 images  ").arg(changed) + humanSize(out);
            item.message += QString("   %1 s").arg(response["ms"].toDouble() / 1000, 0, 'f', 2);
            if (!previewOnly)
                item.output = publish(item);
            item.state = previewOnly ? Previewed : Success;
        } catch (const QString& error) {
            item.state = Failed;
            item.message = error;
        }
    updateRow(active);
    updateSummary();
    stage.reset();
    QTimer::singleShot(0, this, [this] { advance(); });
}
void BatchDialog::stop() {
    if (!busy)
        return;
    stopping = true;
    cancel->setEnabled(false);
    if (process.state() != QProcess::NotRunning)
        process.kill();
}
} // namespace studio
