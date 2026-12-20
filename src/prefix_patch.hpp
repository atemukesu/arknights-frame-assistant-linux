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
inline constexpr auto localDll = "0a22f99553e52ba303f5997d1bc14ee68ce6cc2ebe22e715d89b6888534e1794";
enum State { Unsupported, Ready, Legacy, Repair, Installed, Compatible, Conflict };

// Wine rewrites section timestamps and ordering. Only manage our own app overrides.
struct Overrides {
    QByteArray data;
    int present = 0;
    bool missingTimestamp = false;
    bool conflict = false;
    explicit Overrides(const QString &path, bool remove = false) {
        QFile file(path);
        if (QFileInfo(path).isSymLink() || !file.open(QIODevice::ReadOnly)) {
            conflict = true;
            return;
        }
        data = file.readAll();
        if (!data.startsWith("WINE REGISTRY Version 2\n") || file.error()) {
            conflict = true;
            return;
        }
        const QByteArray value = "\"user32\"=\"native,builtin\"\n";
        // Lutris splits every key definition at "] " before Wine can normalize it.
        const auto timestamp = ' ' + QByteArray::number(QDateTime::currentSecsSinceEpoch());
        for (auto app : {"Arknights.exe", "afa-input.exe", "afa-input.exe.so"}) {
            QByteArray header = QByteArray("[Software\\\\Wine\\\\AppDefaults\\\\") + app + "\\\\DllOverrides]";
            auto lower = data.toLower();
            auto start = lower.indexOf('\n' + header.toLower());
            if (start < 0) {
                if (!remove)
                    data += '\n' + header + timestamp + '\n' + value;
                continue;
            }
            auto end = data.indexOf("\n[", start + 1);
            if (end < 0)
                end = data.size();
            auto line = lower.indexOf("\n\"user32\"=", start);
            if (line < 0 || line >= end) {
                if (!remove)
                    data.insert(end, '\n' + value);
                continue;
            }
            if (!QByteArrayView(data).sliced(line + 1).startsWith(value)) {
                conflict = true;
                continue;
            }
            ++present;
            auto afterHeader = start + 1 + header.size();
            if (data.at(afterHeader) == '\n') {
                missingTimestamp = true;
                if (!remove)
                    data.insert(afterHeader, timestamp);
            }
            if (remove) {
                // Drop a freshly added section verbatim. After Wine has rewritten
                // the file, preserve its metadata and any unrelated values.
                if (data.indexOf('\n', afterHeader) == line && line + 1 + value.size() == end)
                    data.remove(start, end - start);
                else
                    data.remove(line + 1, value.size());
            }
        }
    }
};
struct Patch {
    QString prefix, dir, dll, backup, registry;
    explicit Patch(QString path) : prefix(lifecycle::prefixPath(path)),
        dir(prefix + "/drive_c/windows/system32"), dll(dir + "/user32.dll"),
        backup(dll + ".afa-original"), registry(prefix + "/user.reg") {}
    State state() const {
        if (prefix.isEmpty() || !QFileInfo(prefix + "/system.reg").isFile() ||
            QDir(dir).canonicalPath() != dir)
            return Unsupported;
        auto current = digest(dll);
        auto saved = digest(backup);
        if (current == localDll && saved == stock)
            return Overrides(registry).missingTimestamp ? Repair : Installed;
        if (digest(dir + "/win32u.dll") != driver)
            return Unsupported;
        if (current == patched && saved != stock)
            return Compatible;
        if (current == patched && saved == stock)
            return Legacy;
        if (current != stock)
            return Unsupported;
        if ((QFileInfo(backup).isSymLink() || QFile::exists(backup)) && saved != stock)
            return Conflict;
        return Ready;
    }
    QString change(State expected, bool restoreLegacy = false) const {
        if (expected != Ready && expected != Installed && expected != Legacy && expected != Repair)
            return "仅支持匹配的 DW-Proton 11.0-14 前缀。请检查前缀和备份。";
        QLockFile lock(dir + "/.afa-touch.lock");
        if (!lock.tryLock(0) || state() != expected)
            return "前缀状态已变化或无法写入，请刷新后重试。";
        if (lifecycle::running(prefix, "/proc", true))
            return "请先关闭此前缀的游戏、启动器和 Wine 进程。";
        auto path = QFile::encodeName(dll), copy = QFile::encodeName(backup);
        if (expected == Legacy && restoreLegacy)
            return ::rename(copy, path) ? QString("还原失败，已保留备份。") : QString();
        bool restore = expected == Installed;
        Overrides overrides(registry, restore);
        if (overrides.conflict || (expected == Repair ? overrides.present != 3 : !restore && overrides.present))
            return "无法安全修改 user.reg，请检查文件及已有的 user32 加载设置。";
        QSaveFile reg(registry);
        if (!reg.open(QIODevice::WriteOnly) || reg.write(overrides.data) != overrides.data.size())
            return "无法写入 user.reg。";
        if (expected == Repair)
            return reg.commit() ? QString() : QString("修复 user.reg 失败。");
        if (restore) {
            if (!reg.commit())
                return "无法还原 user.reg。";
            return ::rename(copy, path) ? QString("还原失败，已保留备份，请重试。") : QString();
        }
        QTemporaryFile tmp(dir + "/.afa-touch-XXXXXX");
        QFile source(QCoreApplication::applicationDirPath() + "/afa-touch.bin");
        if (!source.open(QIODevice::ReadOnly))
            return "无法读取 afa-touch.bin。";
        auto bytes = source.readAll();
        if (QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != patched)
            return "触控补丁校验失败。";
        // With the Wine builtin marker the loader redirects even native-first
        // loads to the runner's stock user32. Change only the DOS stub.
        bytes.replace(64, 16, "AFA touch module");
        if (!tmp.open() || tmp.write(bytes) != bytes.size() || !tmp.flush() ||
            digest(tmp.fileName()) != localDll || !tmp.setPermissions(QFile::ReadOwner | QFile::ReadGroup |
                QFile::ReadOther | QFile::WriteOwner))
            return "补丁文件缺失、校验失败或前缀不可写。请检查 afa-touch.bin。";
        // link() saves the symlink itself. Never open the shared runner DLL for writing.
        if (::link(path, copy) && (errno != EEXIST || digest(backup) != stock))
            return "无法备份原文件，未安装。";
        if (::rename(QFile::encodeName(tmp.fileName()), path))
            return "替换失败，原文件仍在。";
        tmp.setAutoRemove(false);
        if (!reg.commit())
            return ::rename(copy, path) ? QString("加载设置写入失败，请还原补丁。") :
                                          QString("加载设置写入失败，已恢复原版。");
        return {};
    }
};
} // namespace prefixPatch
