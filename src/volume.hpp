#pragma once
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QProcess>
#include <QFile>
#include <QDir>
#include <QQueue>

// Only touch application streams in the selected Wine prefix, never the default sink.
class GameAudio : public QObject {
    QProcess command;
    QQueue<QStringList> writes;
    bool running = false, failed = false;
    QString result;
    std::function<void(QString)> report;

    static bool belongs(int pid, const QString &prefix) {
        if (pid <= 0)
            return false;
        QFile env(QString("/proc/%1/environ").arg(pid));
        if (!env.open(QIODevice::ReadOnly))
            return false;
        QString path = QDir::homePath() + "/.wine";
        for (auto &entry : env.readAll().split('\0'))
            if (entry.startsWith("WINEPREFIX=")) {
                path = QString::fromLocal8Bit(entry.mid(11));
                break;
            }
        return QDir(path).canonicalPath() == QDir(prefix).canonicalPath();
    }

    void next() {
        if (writes.isEmpty()) {
            running = false;
            report(failed ? "游戏音量调整失败" : result);
            return;
        }
        command.start("pactl", writes.dequeue());
    }

  public:
    static QString changes(const QJsonArray &list, int step, QQueue<QStringList> &out,
                           const std::function<bool(int)> &matches) {
        QStringList streams;
        int percent = -1;
        bool anySound = false;
        for (auto item : list) {
            auto stream = item.toObject();
            auto props = stream["properties"].toObject();
            QString exe = props["application.process.binary"].toString().toLower();
            QString name = props["application.name"].toString().toLower();
            bool game = exe == "arknights.exe" || name == "arknights.exe";
            bool web = exe == "platformprocess.exe" || name == "platformprocess.exe";
            if (!game && !web)
                continue;
            int index = stream["index"].toInt(-1);
            if (index < 0 || !matches(props["application.process.id"].toVariant().toInt()))
                continue;
            auto channels = stream["volume"].toObject();
            if (channels.isEmpty())
                continue;
            auto channel = channels.constBegin().value().toObject();
            int raw = channel["value"].toInt(-1);
            if (raw < 0)
                continue;
            if (percent < 0 || game)
                percent = qBound(0, qRound(raw * 100. / 65536), 100);
            streams << QString::number(index);
            anySound |= !stream["mute"].toBool();
        }
        if (streams.isEmpty())
            return "未找到当前前缀的游戏音频流";
        percent = qBound(0, percent + 10 * step, 100);
        bool muted = step == 0 && anySound;
        for (const auto &id : streams) {
            out.enqueue({"set-sink-input-volume", id, QString::number(percent) + "%"});
            out.enqueue({"set-sink-input-mute", id, muted ? "1" : "0"});
        }
        return muted ? QString("游戏已静音") : QString("游戏音量 %1%").arg(percent);
    }

    explicit GameAudio(std::function<void(QString)> fn) : report(std::move(fn)) {
        connect(&command, &QProcess::finished, this, [this](int code) {
            if (code != 0)
                failed = true;
            else if (command.arguments().contains("list")) {
                auto list = QJsonDocument::fromJson(command.readAllStandardOutput()).array();
                result = changes(list, direction, writes,
                                 [this](int pid) { return belongs(pid, currentPrefix); });
            }
            next();
        });
        connect(&command, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                running = false;
                writes.clear();
                report("无法启动 pactl，请检查音量工具");
            }
        });
    }
    void change(int step, const QString &prefix) {
        if (running)
            return;
        running = true;
        failed = false;
        currentPrefix = prefix;
        direction = step;
        command.start("pactl", {"--format=json", "list", "sink-inputs"});
    }

  private:
    QString currentPrefix;
    int direction = 0;
};
