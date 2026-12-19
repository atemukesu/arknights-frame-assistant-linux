#pragma once
#include <QtCore>

namespace lifecycle {
inline QString prefixPath(QString path) {
    path = path.trimmed();
    if (path.startsWith("~/"))
        path.replace(0, 1, QDir::homePath());
    if (path.isEmpty())
        return {};
    QDir dir(path);
    if (!dir.exists("system.reg") && dir.exists("pfx/system.reg"))
        dir.cd("pfx");
    return dir.canonicalPath();
}

inline QString protonLoader(const QString &prefix) {
    QFile file(prefix + "/config_info");
    if (!file.open(QIODevice::ReadOnly))
        return {};
    file.readLine();
    QString fonts = QString::fromUtf8(file.readLine()).trimmed();
    if (!fonts.endsWith("/files/share/fonts/"))
        return {};
    const QString runners = QDir::homePath() + "/.local/share/lutris/runners/wine/";
    auto path = QDir::cleanPath(fonts + "../../bin/wine");
    return path.startsWith(runners) ? path : QString{};
}

// Wine may report the pfx symlink instead of the Lutris directory.
inline bool running(const QString &prefix, const QString &proc = "/proc", bool anyWine = false) {
    if (prefix.isEmpty())
        return false;
    QDirIterator it(proc, QDir::Dirs | QDir::NoDotAndDotDot);
    while (it.hasNext()) {
        auto path = it.next();
        if (!it.fileName().toInt())
            continue;
        QFile comm(path + "/comm");
        if (!comm.open(QIODevice::ReadOnly))
            continue;
        auto name = comm.readLine().trimmed().toLower();
        if (name != "arknights.exe" && !(anyWine && (name.startsWith("wine") || name.contains(".exe") ||
            QFileInfo(path + "/exe").symLinkTarget().section('/', -1).startsWith("wine"))))
            continue;
        QFile env(path + "/environ");
        if (!env.open(QIODevice::ReadOnly))
            continue;
        QString value = QDir::homePath() + "/.wine";
        for (const auto &item : env.readAll().split('\0'))
            if (item.startsWith("WINEPREFIX="))
                value = QString::fromLocal8Bit(item.mid(11));
        if (prefixPath(value) == prefix)
            return true;
    }
    return false;
}

inline QString desktop() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
           "/autostart/afa-linux.desktop";
}

inline bool enable(bool on) {
    auto path = desktop();
    if (!on)
        return !QFile::exists(path) || QFile::remove(path);
    QSaveFile file(path);
    if (!QDir().mkpath(QFileInfo(path).path()) || !file.open(QIODevice::WriteOnly))
        return false;
    auto exe = QCoreApplication::applicationFilePath();
    exe.replace("%", "%%")
        .replace("\\", "\\\\\\\\")
        .replace("\"", "\\\\\"")
        .replace("$", "\\\\$")
        .replace("	", "\\t")
        .replace("\x60", "\\\\\x60");
    auto entry = QString("[Desktop Entry]\nType=Application\nName=AFA Linux\nExec=\"%1\" --watch\n")
                     .arg(exe)
                     .toUtf8();
    if (file.write(entry) != entry.size() || !file.commit())
        return false;
    return QProcess::startDetached(QCoreApplication::applicationFilePath(), {"--watch"});
}

inline QString lockPath(QString name) {
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/afa-" + name + ".lock";
}

inline int watch(QCoreApplication &app) {
    QLockFile lock(lockPath("watch"));
    if (!lock.tryLock())
        return 0;
    bool seen = false;
    QTimer timer;
    auto poll = [&] {
        if (!QFile::exists(desktop())) {
            app.quit();
            return;
        }
        QSettings prefs("AFA", "Linux");
        bool alive = running(prefixPath(prefs.value("prefix").toString()));
        if (alive && !seen)
            QProcess::startDetached(app.applicationFilePath(), {"--game"});
        seen = alive;
    };
    QObject::connect(&timer, &QTimer::timeout, &app, poll);
    timer.start(1500);
    QTimer::singleShot(0, &app, poll);
    return app.exec();
}
} // namespace lifecycle
