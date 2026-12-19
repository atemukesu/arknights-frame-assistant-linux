#pragma once
#include "lifecycle.hpp"
#include <unistd.h>

namespace prefixPatch {
inline constexpr auto stock = "697cd34b6a05206e1b6377f16f11e43b00a1c14a9428a5aa5533fe2ae17baac4";
inline constexpr auto patched = "ca6d4ccceab4354d6c56333e692379ecf5b1193c10fc455a74ec445f246fe0e4";
inline constexpr auto driver = "a0e799b9163bb3514be97fff25ae097bc0c7d2d85f0eebd18d487882d98a9894";
inline QByteArray digest(const QString &file) {
    QFile f(file);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!QFileInfo(file).isFile() || !f.open(QIODevice::ReadOnly) || !hash.addData(&f))
        return {};
    return hash.result().toHex();
}
enum State { Unsupported, Ready, Installed, Compatible, Conflict };
struct Patch {
    QString prefix, dir, dll, backup;
    explicit Patch(QString path) : prefix(lifecycle::prefixPath(path)),
        dir(prefix + "/drive_c/windows/system32"), dll(dir + "/user32.dll"),
        backup(dll + ".afa-original") {}
    State state() const {
        if (prefix.isEmpty() || !QFileInfo(prefix + "/system.reg").isFile() ||
            QDir(dir).canonicalPath() != dir)
            return Unsupported;
        auto current = digest(dll);
        auto saved = digest(backup);
        if (current == patched && saved == stock)
            return Installed;
        if (digest(dir + "/win32u.dll") != driver)
            return Unsupported;
        if (current == patched)
            return Compatible;
        if (current != stock)
            return Unsupported;
        if ((QFileInfo(backup).isSymLink() || QFile::exists(backup)) && saved != stock)
            return Conflict;
        return Ready;
    }
    QString change(State expected) const {
        if (expected != Ready && expected != Installed)
            return "仅支持匹配的 DW-Proton 11.0-14 前缀。请检查前缀和备份。";
        QLockFile lock(dir + "/.afa-touch.lock");
        if (!lock.tryLock(0) || state() != expected)
            return "前缀状态已变化或无法写入，请刷新后重试。";
        if (lifecycle::running(prefix, "/proc", true))
            return "请先关闭此前缀的游戏、启动器和 Wine 进程。";
        auto path = QFile::encodeName(dll), copy = QFile::encodeName(backup);
        if (expected == Installed)
            return ::rename(copy, path) ? QString("还原失败，已保留备份。") : QString();
        QTemporaryFile tmp(dir + "/.afa-touch-XXXXXX");
        QFile source(QCoreApplication::applicationDirPath() + "/afa-touch.bin");
        if (!source.open(QIODevice::ReadOnly) || !tmp.open() ||
            tmp.write(source.readAll()) != source.size() || !tmp.flush() ||
            digest(tmp.fileName()) != patched || !tmp.setPermissions(QFile::ReadOwner | QFile::ReadGroup |
                QFile::ReadOther | QFile::WriteOwner))
            return "补丁文件缺失、校验失败或前缀不可写。请检查 afa-touch.bin。";
        // link() saves the symlink itself. Never open the shared runner DLL for writing.
        if (::link(path, copy) && (errno != EEXIST || digest(backup) != stock))
            return "无法备份原文件，未安装。";
        if (::rename(QFile::encodeName(tmp.fileName()), path))
            return "替换失败，原文件仍在。";
        tmp.setAutoRemove(false);
        return {};
    }
};
} // namespace prefixPatch
