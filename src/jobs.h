#pragma once
#include "features.h"
#include <QCoreApplication>
#include <QThreadPool>
#include <QPointer>
#include <optional>
#include <atomic>
namespace studio {
// One lane for all PDFium calls including document destruction. Only value
// types cross into GUI callbacks. Old callbacks never own the target widget.
inline QThreadPool& worker() {
    static QThreadPool queue;
    return queue;
}
inline Pdf& cached(const Source& source) {
    thread_local std::unique_ptr<Pdf> doc;
    if (!doc || doc->src.bytes.constData() != source.bytes.constData() ||
        doc->src.password != source.password)
        doc = std::make_unique<Pdf>(source);
    return *doc;
}
template <class Fn, class Callback> void job(QObject* owner, Fn work, Callback done, int priority = 0) {
    QPointer<QObject> guard(owner);
    worker().start(
        [guard, work = std::move(work), done = std::move(done)]() mutable {
            using T = decltype(work());
            std::optional<T> out;
            QString error;
            try {
                out.emplace(work());
            } catch (const QString& e) {
                error = e;
            } catch (...) {
                error = tr2("处理失败，内存可能不足。", "Processing failed. Check available memory.");
            }
            QMetaObject::invokeMethod(
                qApp,
                [guard, done = std::move(done), out = std::move(out), error]() mutable {
                    if (guard)
                        done(out ? std::move(*out) : T{}, error);
                },
                Qt::QueuedConnection);
        },
        priority);
}
} // namespace studio
