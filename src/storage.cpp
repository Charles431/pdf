#include "features.h"
#include <QCryptographicHash>
#include <QTemporaryFile>
#include <QFileInfo>
#include <QDir>
#include <QSaveFile>
#include <QDateTime>
#include <windows.h>
#include <io.h>
namespace studio {
QByteArray readLocal(const QString& path) {
    auto info = QFileInfo(path);
    check(info.isFile() && info.size() > 0 && info.size() <= 1024LL * 1024 * 1024,
          "文件不存在、为空或超过 1 GiB。", "Missing or empty file, or larger than 1 GiB.");
    QFile f(path);
    if (!f.open(QFile::ReadOnly))
        throw f.errorString();
    auto data = f.readAll();
    check(data.size() == info.size(), "文件读取不完整。", "Incomplete file read.");
    return data;
}
QByteArray digest(const QByteArray& b) {
    return QCryptographicHash::hash(b, QCryptographicHash::Sha256);
}
void checkpoint(const QString& path, const QByteArray& bytes) {
    QSaveFile f(path);
    f.setDirectWriteFallback(false);
    check(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit(),
          "无法写入恢复副本，修改未应用。", "Recovery checkpoint failed. Changes were not applied.");
}
static std::wstring native(const QString& path) {
    auto p = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    if (p.startsWith("\\\\?\\"))
        return p.toStdWString();
    return (p.startsWith("\\\\") ? "\\\\?\\UNC\\" + p.mid(2) : "\\\\?\\" + p).toStdWString();
}
void safeSave(const QString& path, const Source& data, const QByteArray& expected, bool backup) {
    QFileInfo info(path);
    check(!info.isSymLink() && !info.isDir() && !info.fileName().contains(':'), "不支持此目标路径。",
          "Invalid destination path.");
    // QTemporaryFile::close() can keep a native handle until destruction.
    struct Cleanup {
        QString path;
        ~Cleanup() {
            if (!path.isEmpty())
                QFile::remove(path);
        }
    } cleanup;
    {
        QTemporaryFile temp(info.absoluteDir().filePath(".studio-XXXXXX.tmp"));
        check(temp.open() && temp.write(data.bytes) == data.bytes.size() && temp.flush(),
              "写入临时文件失败。", "Temporary write failed.");
        cleanup.path = temp.fileName();
        auto h = reinterpret_cast<HANDLE>(_get_osfhandle(temp.handle()));
        check(h != INVALID_HANDLE_VALUE && FlushFileBuffers(h), "磁盘刷新失败。", "Disk flush failed.");
        temp.setAutoRemove(false);
    }
    auto tmp = cleanup.path;
    auto bytes = readLocal(tmp);
    check(bytes == data.bytes, "磁盘内容校验失败。", "Disk verification failed.");
    Pdf verify({bytes, data.password});
    verify.page(0);
    verify.page(verify.count - 1);
    if (!expected.isEmpty()) {
        check(QFileInfo::exists(path) && digest(readLocal(path)) == expected,
              "目标文件已被外部修改，请另存为。", "Destination changed externally. Save elsewhere.");
        if (backup) {
            auto copy = path + "." + QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz") + ".bak";
            check(QFile::copy(path, copy), "无法备份原件，保存已取消。",
                  "Cannot back up original. Save aborted.");
        }
    }
    check(MoveFileExW(native(tmp).c_str(), native(path).c_str(),
                      MOVEFILE_WRITE_THROUGH | (expected.isEmpty() ? 0 : MOVEFILE_REPLACE_EXISTING)),
          "安全替换失败，目标可能已存在或被占用。", "Atomic save failed. Destination exists or is locked.");
    cleanup.path.clear();
}
} // namespace studio
