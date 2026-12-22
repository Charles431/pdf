#include "window.h"
#include "batch.h"
namespace studio {
namespace {
QString stateKey(const QString& path) {
    return "docs/" + QString::fromLatin1(digest(path.toLower().toUtf8()).toHex()) + "/";
}
QString pdfName(QString p) {
    return p.isEmpty() || p.endsWith(".pdf", Qt::CaseInsensitive) ? p : p + ".pdf";
}
struct Loaded {
    Revision revision;
    QByteArray hash;
};
} // namespace
View* Studio::ready() {
    auto v = current();
    return v && v->count() && !v->busy ? v : nullptr;
}
void Studio::message(QString text) {
    status->setText(text);
    status->setToolTip(text);
}
void Studio::warn(QString text) {
    if (text == "!password")
        text = tr2("受保护的 PDF 需单独打开，无法导入。", "Protected PDF must be opened separately.");
    QMessageBox box(QMessageBox::Warning, "PDF Studio", text, QMessageBox::Ok, this);
    box.setTextFormat(Qt::PlainText);
    box.exec();
}
void Studio::populateHome() {
    recent->clear();
    for (auto path : settings.value("recent").toStringList()) {
        QFileInfo fi(path);
        auto item = new QListWidgetItem(fi.fileName() + "       " + fi.absolutePath(), recent);
        item->setData(Qt::UserRole, path);
        item->setToolTip(path);
    }
    if (!recent->count()) {
        auto item = new QListWidgetItem(
            tr2("打开过的本地文件将显示在这里", "Local files you open will appear here"), recent);
        item->setFlags(Qt::NoItemFlags);
    }
}
void Studio::openFile(QString path, bool recovered) {
    if (path.isEmpty()) {
        for (auto f : QFileDialog::getOpenFileNames(this, tr2("打开文档", "Open PDFs"), {}, "PDF (*.pdf)"))
            openFile(f);
        return;
    }
    if (path != ":blank") {
        path = QFileInfo(path).absoluteFilePath();
        for (int i = 0; i < tabs->count(); ++i)
            if (static_cast<View*>(tabs->widget(i))->path.compare(path, Qt::CaseInsensitive) == 0) {
                tabs->setCurrentIndex(i);
                return;
            }
    }
    if (!discardDraft())
        return;
    auto v = new View;
    v->setRuler(settings.value("ruler", true).toBool());
    if (!recovered && path != ":blank")
        v->path = path;
    v->recovery = recovered ? path : recoveryDir + "/" + QUuid::createUuid().toString(QUuid::Id128) + ".pdf";
    v->lock = std::make_unique<QLockFile>(v->recovery + ".lock");
    v->lock->setStaleLockTime(0);
    if (!v->lock->tryLock()) {
        delete v;
        warn(tr2("恢复位置不可写或已打开。", "Recovery location unavailable or locked."));
        return;
    }
    v->positionChanged = [this, v] {
        if (v == current())
            position();
    };
    v->beforeSelection = [this] { return discardDraft(); };
    v->notify = [this, v](const QString& e) {
        if (current() == v)
            message(e);
    };
    v->gesture = [this, v](Tool t, int i, const QPolygonF& pts) {
        if (v == ready())
            gesture(v, t, i, pts);
    };
    v->pastePicture = [this, v] {
        if (v == ready())
            pasteImage();
    };
    v->zoomed = [this](double factor) { changeZoom(factor); };
    v->busy = true;
    tabs->setCurrentIndex(tabs->addTab(v, tr2("加载中…", "Opening…")));
    load(v, path, {}, recovered);
}
void Studio::load(View* v, QString path, QByteArray password, bool recovered) {
    job(
        v,
        [path, password] {
            Source src{path == ":blank" ? blank() : readLocal(path), password};
            auto info = inspect(cached(src));
            return Loaded{{src, info, 0, 1}, digest(src.bytes)};
        },
        [this, v, path, recovered, password](Loaded out, QString err) {
            if (!err.isEmpty()) {
                if (err == "!password") {
                    bool ok = false;
                    auto answer = QInputDialog::getText(
                        this, tr2("解锁文档", "Unlock PDF"),
                        password.isEmpty() ? tr2("请输入密码", "Password")
                                           : tr2("密码错误，请重试", "Incorrect password. Try again"),
                        QLineEdit::Password, {}, &ok);
                    if (ok) {
                        load(v, path, answer.toUtf8(), recovered);
                        return;
                    }
                } else
                    warn(err);
                tabs->removeTab(tabs->indexOf(v));
                v->deleteLater();
                return;
            }
            v->busy = false;
            v->serial = 1;
            v->saved = v->path.isEmpty() ? 0 : 1;
            v->diskHash = out.hash;
            v->history.append(std::move(out.revision));
            int go = 0;
            if (!v->path.isEmpty()) {
                QString key = stateKey(v->path);
                go = settings.value(key + "page", 0).toInt();
                for (auto j : settings.value(key + "stars").toStringList())
                    if (j.toInt() >= 0 && j.toInt() < v->history[0].info.sizes.size())
                        v->bookmarks.insert(j.toInt());
            }
            v->showRevision(0, go);
            updateTab(v);
            updateRecent(v);
            if (v == current()) {
                sections->setCurrentIndex(1);
                switchTab();
                if (!v->rev().info.readOnly.isEmpty())
                    message(v->rev().info.readOnly);
                if (recovered)
                    message(tr2("已恢复草稿。请另存为新文件。", "Draft recovered. Save to a new file."));
                v->setFocus();
            }
        },
        4);
}
void Studio::saveProgress(View* v) {
    if (!v || v->path.isEmpty() || !v->count())
        return;
    auto key = stateKey(v->path);
    settings.setValue(key + "page", v->page);
    QStringList items;
    for (auto i : v->bookmarks)
        items << QString::number(i);
    settings.setValue(key + "stars", items);
}
void Studio::updateRecent(View* v) {
    if (v->path.isEmpty())
        return;
    auto list = settings.value("recent").toStringList();
    list.removeAll(v->path);
    list.prepend(v->path);
    while (list.size() > 12)
        list.removeLast();
    settings.setValue("recent", list);
}
void Studio::updateTab(View* v) {
    auto title = v->path.isEmpty() ? tr2("未命名.pdf", "Untitled.pdf") : QFileInfo(v->path).fileName();
    int i = tabs->indexOf(v);
    tabs->setTabText(i, (v->dirty() ? "• " : "") + title.replace("&", "&&"));
    tabs->setTabToolTip(i, v->path);
    if (v == current())
        setWindowTitle(title + "  —  PDF Studio");
}
void Studio::switchTab() {
    auto v = current();
    if (previous && previous != v) {
        if (tabs->indexOf(previous) >= 0 && !discardDraft()) {
            QSignalBlocker block(tabs);
            tabs->setCurrentWidget(previous);
            return;
        }
        saveProgress(previous);
        previous->trim(false);
    }
    previous = v;
    if (!v && fullscreen) {
        fullscreen = false;
        showNormal();
        top->show();
        tabs->tabBar()->show();
    }
    tabs->setVisible(v);
    home->setVisible(!v);
    sidebar->setVisible(v && showSide && !fullscreen);
    footer->setVisible(v && !fullscreen);
    inspector->hide();
    if (!v) {
        sections->setCurrentIndex(0);
        populateHome();
        setWindowTitle("PDF Studio");
        return;
    }
    if (v->count()) {
        updateTab(v);
        v->reflow();
        setTool(sections->currentIndex() == 2   ? Tool::Edit
                : sections->currentIndex() == 3 ? Tool::Pick
                                                : Tool::Read);
    } else
        message(tr2("正在读取…", "Reading…"));
    refreshSidebar();
    position();
}
void Studio::position() {
    auto v = current();
    if (!v || !v->count())
        return;
    QSignalBlocker block(pageField);
    pageField->setRange(1, v->count());
    pageField->setValue(v->page + 1);
    total->setText("/  " + QString::number(v->count()));
    zoomText->setText(QString::number(qRound(v->zoom * 100)) + "%");
    if (thumbs->count() == v->count() && thumbs->currentRow() != v->page)
        thumbs->setCurrentRow(v->page);
}
void Studio::refreshSidebar() {
    ++thumbEpoch;
    thumbJobs.clear();
    thumbIcons.clear();
    thumbs->clear();
    outline->clear();
    favorites->clear();
    results->clear();
    auto v = current();
    if (!v || !v->count())
        return;
    for (int i = 0; i < v->count(); ++i) {
        auto item = new QListWidgetItem(QString::number(i + 1), thumbs);
        item->setSizeHint({180, 169});
        if (v->bookmarks.contains(i)) {
            auto fav = new QListWidgetItem(tr2("第 %1 页", "Page %1").arg(i + 1), favorites);
            fav->setData(Qt::UserRole, i);
        }
    }
    for (auto& o : v->rev().info.outline) {
        auto item = new QListWidgetItem(QString(o.depth * 2, ' ') + o.title, outline);
        item->setToolTip(o.title);
        item->setData(Qt::UserRole, o.page);
    }
    for (auto& h : v->hits)
        results->addItem(QString::number(h.page + 1) + "   " + h.context);
    position();
    QTimer::singleShot(0, this, &Studio::thumbnails);
}
void Studio::thumbnails() {
    auto v = current();
    if (!v || !v->count() || thumbs->count() != v->count() || !thumbs->isVisible())
        return;
    int first = thumbs->indexAt({14, 10}).row();
    if (first < 0)
        first = qMax(0, thumbs->verticalScrollBar()->value() / 179);
    int last = qMin(v->count(), first + thumbs->height() / 165 + 3);
    auto old = thumbIcons;
    for (auto i : old)
        if (i < first - 6 || i > last + 6) {
            thumbs->item(i)->setIcon({});
            thumbIcons.remove(i);
        }
    for (int i = qMax(0, first - 1); i < last && thumbJobs.size() < 8; ++i) {
        if (thumbIcons.contains(i) || thumbJobs.contains(i))
            continue;
        auto size =
            v->rev().info.sizes[i].scaled({200, 244}, Qt::KeepAspectRatio).toSize().expandedTo({1, 1});
        thumbJobs.insert(i);
        job(
            v, [s = v->rev().src, i, size] { return cached(s).render(i, size); },
            [this, i, g = thumbEpoch](QImage image, QString) {
                if (g != thumbEpoch)
                    return;
                thumbJobs.remove(i);
                thumbIcons.insert(i);
                if (auto item = thumbs->item(i); item && !image.isNull())
                    item->setIcon(QPixmap::fromImage(image));
                QTimer::singleShot(0, this, &Studio::thumbnails);
            },
            -1);
    }
}
void Studio::markPage() {
    if (auto v = ready()) {
        if (!v->bookmarks.remove(v->page))
            v->bookmarks.insert(v->page);
        saveProgress(v);
        refreshSidebar();
        sideTabs->setCurrentIndex(2);
        sidebar->show();
        showSide = true;
    }
}
void Studio::runSearch() {
    auto v = ready();
    if (!v)
        return;
    results->clear();
    v->hits.clear();
    v->activeHit = -1;
    v->viewport()->update();
    int seq = ++v->searchSerial;
    if (!query->text().trimmed().isEmpty())
        scan(v, seq, query->text().trimmed(), 0);
}
void Studio::scan(View* v, int serial, QString word, int start) {
    auto limit = 2000 - v->hits.size();
    job(
        v,
        [s = v->rev().src, word, start, limit] { return search(cached(s), start, start + 8, word, limit); },
        [this, v, serial, word, start](QList<Hit> found, QString err) {
            if (v->searchSerial != serial)
                return;
            if (!err.isEmpty()) {
                if (v == current())
                    message(err);
                return;
            }
            v->hits += found;
            bool more = start + 8 < v->count() && v->hits.size() < 2000;
            if (v == current()) {
                for (auto& h : found)
                    results->addItem(QString::number(h.page + 1) + "   " + h.context);
                v->viewport()->update();
                message(more ? tr2("正在搜索…  %1", "Searching…  %1").arg(v->hits.size())
                             : tr2("找到 %1 处（最多显示 2000 处）", "%1 results (limit 2000)")
                                   .arg(v->hits.size()));
                if (v->activeHit < 0 && !found.isEmpty())
                    selectHit(0);
            }
            if (more)
                scan(v, serial, word, start + 8);
        });
}
void Studio::selectHit(int i) {
    if (auto v = ready(); v && i >= 0 && i < v->hits.size()) {
        auto& h = v->hits[i];
        v->activeHit = i;
        v->navigate(h.page, h.rects.value(0).top());
        results->setCurrentRow(i);
    }
}
void Studio::changeZoom(double factor) {
    if (auto v = ready()) {
        v->fit = 0;
        v->trim();
        v->zoom = qBound(.1, v->zoom * factor, 6.);
        v->reflow();
    }
}
void Studio::mode(Mode m) {
    if (auto v = ready()) {
        v->mode = m;
        v->reflow(false);
        v->navigate(v->page);
    }
}
void Studio::mutation(View* v, std::function<QByteArray(const Source&)> op, int go, int movedFrom) {
    if (!v || v->busy || !v->count())
        return;
    if (!v->rev().info.readOnly.isEmpty()) {
        warn(v->rev().info.readOnly);
        return;
    }
    v->busy = true;
    v->rev().page = v->page;
    if (editor && editor->view == v) {
        editor->setEnabled(false);
        editor->input->setReadOnly(true);
    }
    message(tr2("正在校验修改…", "Validating changes…"));
    job(
        v,
        [op = std::move(op), s = v->rev().src, recovery = v->recovery] {
            Source next{op(s)};
            auto info = inspect(cached(next));
            check(info.readOnly.isEmpty(), "新文件校验未通过。", "Updated file failed verification.");
            checkpoint(recovery, next.bytes);
            return Revision{next, info};
        },
        [this, v, go, movedFrom](Revision rev, QString err) {
            v->busy = false;
            if (!err.isEmpty()) {
                if (v->moving)
                    v->stopInteraction();
                if (editor && editor->view == v) {
                    editor->setEnabled(true);
                    editor->input->setReadOnly(false);
                }
                warn(err);
                if (v == current())
                    message(tr2("未应用修改", "Changes not applied"));
                return;
            }
            v->history.resize(v->cursor + 1);
            rev.id = ++v->serial;
            rev.page = go < 0 ? v->page : go;
            rev.pages.at = movedFrom < 0 ? rev.page : movedFrom;
            rev.pages.delta = int(rev.info.sizes.size()) - v->count();
            rev.pages.moveTo = movedFrom < 0 ? -1 : go;
            rev.pages.apply(v->bookmarks, true);
            v->history.append(rev);
            qint64 cost = 0;
            for (const auto& x : std::as_const(v->history))
                cost += x.src.bytes.size();
            while (v->history.size() > 2 && (v->history.size() > 25 || cost > 160 * 1024 * 1024)) {
                cost -= v->history.first().src.bytes.size();
                v->history.removeFirst();
                --v->cursor;
            }
            v->showRevision(v->history.size() - 1, rev.page, go >= 0);
            if (v->tool == Tool::Picture || v->tool == Tool::Signature)
                v->setTool(Tool::Edit);
            updateTab(v);
            if (v == current()) {
                finishText();
                inspector->hide();
                refreshSidebar();
                message(tr2("已应用 · 恢复副本已更新 · Ctrl+S 保存",
                            "Applied · checkpoint updated · Ctrl+S to save"));
                v->setFocus();
            }
        },
        5);
}
void Studio::undo(int step) {
    auto v = ready();
    if (!v)
        return;
    int next = v->cursor + step;
    if (next < 0 || next >= v->history.size() || !discardDraft())
        return;
    v->busy = true;
    v->rev().page = v->page;
    job(
        v,
        [path = v->recovery, data = v->history[next].src.bytes] {
            checkpoint(path, data);
            return true;
        },
        [this, v, next](bool, QString error) {
            v->busy = false;
            if (!error.isEmpty()) {
                warn(error);
                return;
            }
            v->history[qMax(next, v->cursor)].pages.apply(v->bookmarks, next > v->cursor);
            const auto& transition = v->history[qMax(next, v->cursor)].pages;
            v->showRevision(next, v->history[next].page,
                            transition.delta || transition.moveTo >= 0 ||
                                v->history[next].info.sizes != v->rev().info.sizes ||
                                v->page != v->history[next].page);
            if (!v->dirty())
                QFile::remove(v->recovery);
            updateTab(v);
            if (v == current()) {
                finishText();
                inspector->hide();
                refreshSidebar();
                message(tr2("已切换版本", "Revision restored"));
            }
        },
        4);
}
void Studio::pageAction(PageOp op, int target) {
    auto v = ready();
    if (!v || !discardDraft())
        return;
    int at = v->page;
    if (op == PageOp::Remove &&
        QMessageBox::question(this, "PDF Studio", tr2("删除当前页？", "Delete this page?")) !=
            QMessageBox::Yes)
        return;
    QString file;
    if (op == PageOp::Import) {
        file = QFileDialog::getOpenFileName(this, tr2("选择 PDF", "Choose PDF"), {}, "PDF (*.pdf)");
        if (file.isEmpty())
            return;
        at = target ? v->count() : at + 1;
    }
    if (op == PageOp::Blank)
        ++at;
    mutation(
        v,
        [=](const Source& s) {
            Pages e{op, at, target};
            if (!file.isEmpty())
                e.other.bytes = readLocal(file);
            return pages(s, e);
        },
        at);
}
void Studio::extract(bool split) {
    auto v = ready();
    if (!v)
        return;
    if (!v->rev().info.readOnly.isEmpty()) {
        warn(v->rev().info.readOnly);
        return;
    }
    bool ok = false;
    auto range = QInputDialog::getText(
        this, tr2("选择页面", "Page range"), tr2("页码，例如 1,3-5", "Pages, e.g. 1,3-5"), QLineEdit::Normal,
        split ? "1-" + QString::number(v->count()) : QString::number(v->page + 1), &ok);
    if (!ok)
        return;
    QList<int> indices;
    try {
        indices = parseRange(range, v->count());
    } catch (const QString& e) {
        warn(e);
        return;
    }
    auto output = split
                      ? QFileDialog::getExistingDirectory(this, tr2("选择输出目录", "Output folder"))
                      : pdfName(QFileDialog::getSaveFileName(this, tr2("提取到新文件", "Extract to new file"),
                                                             "Extract.pdf", "PDF (*.pdf)"));
    if (output.isEmpty())
        return;
    v->busy = true;
    message(tr2("正在导出…", "Exporting…"));
    job(
        v,
        [s = v->rev().src, indices, split, output] {
            if (!split)
                safeSave(output, {pages(s, {PageOp::Extract, 0, 0, indices})});
            else {
                auto prefix = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz");
                for (auto i : indices)
                    safeSave(QDir(output).filePath(prefix + QString("-%1.pdf").arg(i + 1, 4, 10, QChar('0'))),
                             {pages(s, {PageOp::Extract, 0, 0, {i}})});
            }
            return true;
        },
        [this, v](bool, QString err) {
            v->busy = false;
            if (!err.isEmpty())
                warn(err);
            message(err.isEmpty() ? tr2("页面导出完成", "Export completed")
                                  : tr2("导出中断，已写出的文件保留",
                                        "Export stopped. Previously exported files retained."));
        });
}
bool Studio::save(View* v, bool as) {
    if (!v || !v->count() || v->busy)
        return false;
    if (v == current() && ((editor && (creating || editor->modified())) ||
                           (inspector->isVisible() && (creating || draftValues != propertyValues())))) {
        warn(tr2("有待应用的修改。请先点击“应用”，或关闭编辑框放弃此次输入。",
                 "Apply pending changes first or close the editor to discard them."));
        return false;
    }
    if (!as && !v->dirty() && !v->path.isEmpty()) {
        message(tr2("没有未保存的修改", "No unsaved changes"));
        return true;
    }
    QString dest = v->path;
    if (as || dest.isEmpty()) {
        auto file = dest.isEmpty() ? tr2("新文档.pdf", "New document.pdf")
                                   : QFileInfo(dest).completeBaseName() + "-edited.pdf";
        dest = pdfName(QFileDialog::getSaveFileName(this, tr2("另存为", "Save as"), file, "PDF (*.pdf)",
                                                    nullptr, QFileDialog::DontConfirmOverwrite));
        if (dest.isEmpty())
            return false;
    }
    bool same = !v->path.isEmpty() && QFileInfo(dest) == QFileInfo(v->path);
    if (same && !v->rev().info.readOnly.isEmpty()) {
        warn(v->rev().info.readOnly);
        return false;
    }
    if (!same && QFileInfo::exists(dest)) {
        warn(tr2("为保护已有文件，请使用新文件名。", "Choose a new file name to protect the existing file."));
        return false;
    }
    if (same && QMessageBox::question(this, tr2("保存原件", "Save original"),
                                      tr2("将在原目录保留 .bak 备份，然后替换原文件。继续吗？",
                                          "Keep a .bak copy in the same folder and replace the original?")) !=
                    QMessageBox::Yes)
        return false;
    v->busy = true;
    QString error;
    QByteArray hash;
    QProgressDialog wait(tr2("正在校验并保存…", "Verifying and saving…"), {}, 0, 0, this);
    wait.setWindowModality(Qt::ApplicationModal);
    wait.setCancelButton(nullptr);
    wait.setMinimumDuration(0);
    QEventLoop loop;
    job(
        v,
        [dest, s = v->rev().src, same, expected = v->diskHash] {
            safeSave(dest, s, same ? expected : QByteArray(), same);
            return digest(s.bytes);
        },
        [&](QByteArray value, QString err) {
            hash = value;
            error = err;
            loop.quit();
        },
        6);
    wait.show();
    loop.exec(QEventLoop::ExcludeUserInputEvents);
    wait.hide();
    v->busy = false;
    if (!error.isEmpty()) {
        warn(error);
        return false;
    }
    v->saved = v->rev().id;
    v->path = dest;
    v->diskHash = hash;
    QFile::remove(v->recovery);
    updateTab(v);
    updateRecent(v);
    saveProgress(v);
    message(tr2("已保存  ", "Saved  ") + dest);
    return true;
}
bool Studio::discardDraft() {
    if (editor) {
        if (editor->modified() &&
            QMessageBox::question(
                this, "PDF Studio", tr2("放弃尚未应用的文字修改？", "Discard unapplied text changes?"),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
            return false;
        finishText();
    }
    if (!inspector->isVisible() || (!creating && draftValues == propertyValues()))
        return true;
    if (QMessageBox::question(
            this, "PDF Studio", tr2("放弃属性面板中尚未应用的输入？", "Discard unapplied inspector values?"),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
        return false;
    inspector->hide();
    return true;
}
bool Studio::confirm(View* v) {
    if (v->busy) {
        message(tr2("请等待当前操作完成", "Wait for the operation to finish"));
        return false;
    }
    if (v == current() && !discardDraft())
        return false;
    if (!v->dirty())
        return true;
    tabs->setCurrentWidget(v);
    auto choice = QMessageBox::question(this, "PDF Studio", tr2("保存当前文档的修改？", "Save changes?"),
                                        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                                        QMessageBox::Save);
    return choice == QMessageBox::Discard || (choice == QMessageBox::Save && save(v, false));
}
void Studio::closeTab(int i) {
    if (i < 0)
        return;
    auto v = static_cast<View*>(tabs->widget(i));
    if (!v || !confirm(v))
        return;
    saveProgress(v);
    QFile::remove(v->recovery);
    tabs->removeTab(tabs->indexOf(v));
    v->deleteLater();
}
void Studio::closeEvent(QCloseEvent* e) {
    if (batch && batch->running()) {
        batch->show();
        batch->raise();
        message(tr2("请等待队列完成或先取消任务。", "Wait for the queue or cancel it before closing."));
        e->ignore();
        return;
    }
    for (int i = 0; i < tabs->count(); ++i)
        if (!confirm(static_cast<View*>(tabs->widget(i)))) {
            e->ignore();
            return;
        }
    for (int i = 0; i < tabs->count(); ++i) {
        auto v = static_cast<View*>(tabs->widget(i));
        saveProgress(v);
        QFile::remove(v->recovery);
    }
    settings.sync();
    e->accept();
}
void Studio::recover() {
    for (auto name : QDir(recoveryDir).entryList({"*.pdf"}, QDir::Files | QDir::NoSymLinks)) {
        if (!QRegularExpression("^[0-9a-f]{32}\\.pdf$").match(name).hasMatch())
            continue;
        QString path = recoveryDir + "/" + name;
        QLockFile lock(path + ".lock");
        lock.setStaleLockTime(0);
        if (!lock.tryLock())
            continue;
        auto result = QMessageBox::question(
            this, tr2("恢复未保存的修改", "Recover changes"),
            tr2("发现 %1 的未保存副本，是否恢复？\n选择取消将保留副本。",
                "Recover draft from %1?\nCancel keeps it for later.")
                .arg(QFileInfo(path).lastModified().toString("yyyy-MM-dd HH:mm:ss")),
            QMessageBox::Yes | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Yes);
        if (result == QMessageBox::Discard)
            QFile::remove(path);
        if (result == QMessageBox::Yes) {
            lock.unlock();
            openFile(path, true);
        }
    }
}
void Studio::dragEnterEvent(QDragEnterEvent* e) {
    if (e->mimeData()->hasUrls())
        for (auto u : e->mimeData()->urls())
            if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
                e->acceptProposedAction();
                break;
            }
}
void Studio::dropEvent(QDropEvent* e) {
    for (auto u : e->mimeData()->urls())
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive))
            openFile(u.toLocalFile());
    e->acceptProposedAction();
}
} // namespace studio
