#include "core.hpp"
#include <QtWidgets>
#include "volume.hpp"
#include "binding_tips.hpp"
#include "lifecycle.hpp"
#include "prefix_patch.hpp"
#include <optional>

static const QMap<int, int> special = {
    {Qt::Key_Tab, 9},           {Qt::Key_Return, 13},     {Qt::Key_Enter, 13},
    {Qt::Key_Escape, 27},       {Qt::Key_Space, 32},      {Qt::Key_PageUp, 33},
    {Qt::Key_PageDown, 34},     {Qt::Key_End, 35},        {Qt::Key_Home, 36},
    {Qt::Key_Left, 37},         {Qt::Key_Up, 38},         {Qt::Key_Right, 39},
    {Qt::Key_Down, 40},         {Qt::Key_Insert, 45},     {Qt::Key_Semicolon, 186},
    {Qt::Key_Equal, 187},       {Qt::Key_Comma, 188},     {Qt::Key_Minus, 189},
    {Qt::Key_Period, 190},      {Qt::Key_Slash, 191},     {Qt::Key_QuoteLeft, 192},
    {Qt::Key_BracketLeft, 219}, {Qt::Key_Backslash, 220}, {Qt::Key_BracketRight, 221},
    {Qt::Key_Apostrophe, 222}};
static QString label(int vk) {
    static const QMap<int, QString> mouse = {{0, ""},         {2, "RBUTTON"},  {4, "MBUTTON"},
                                             {5, "XBUTTON1"}, {6, "XBUTTON2"}, {256, "滚轮 ↑"},
                                             {257, "滚轮 ↓"}, {258, "滚轮 →"}, {259, "滚轮 ←"}};
    if (mouse.contains(vk))
        return mouse[vk];
    if (vk >= 112 && vk <= 135)
        return "F" + QString::number(vk - 111);
    if (vk >= 96 && vk <= 105)
        return "Num " + QString::number(vk - 96);
    return QKeySequence(special.key(vk, vk)).toString().toUpper();
}
static int unityKey(QString name) {
    name = name.toLower();
    static const QMap<QString, int> named = {
        {"keyspace", 32},       {"keyesc", 27},           {"keytab", 9},
        {"keyenter", 13},       {"charminus", 189},       {"charequals", 187},
        {"charplus", 187},      {"charcomma", 188},       {"charperiod", 190},
        {"charslash", 191},     {"charbackslash", 220},   {"charsemicolon", 186},
        {"charquote", 222},     {"charleftbracket", 219}, {"charrightbracket", 221},
        {"charbackquote", 192}, {"charless", 188},        {"chargreater", 190}};
    if (named.contains(name))
        return named[name];
    if (name.startsWith("keyf")) {
        int n = name.mid(4).toInt();
        return n >= 1 && n <= 24 ? 111 + n : 0;
    }
    if (name.startsWith("alpha"))
        name.remove(0, 5);
    if (name.startsWith("num"))
        name.remove(0, 3);
    if (name.size() != 1)
        return 0;
    int v = name.front().toUpper().unicode();
    return ((v >= 'A' && v <= 'Z') || (v >= '0' && v <= '9')) ? v : 0;
}

// Wine persists Unity's binary JSON as wrapped, comma-separated hex.
static int importKeys(QIODevice &file, const QByteArray &section, Config &cfg) {
    static const QStringList ids = {"changeSpeed",     "releaseSkill",     "retreatChar",
                                    "pauseBattle",     "battleLeftPopup",  "autochessRefresh",
                                    "autochessFreeze", "autochessLevelUp", "autochessShop",
                                    "autochessReady",  "autochessSale",    "autochessViewEnemy"};
    bool active = false;
    while (!file.atEnd()) {
        auto line = file.readLine().trimmed();
        if (line.startsWith('['))
            active = line.toLower().startsWith("[software\\\\" + section.toLower() + "]");
        if (!active || !line.startsWith("\"KEYBOARD_SETTING_V") || !line.contains("=hex:"))
            continue;
        auto bytes = line.mid(line.indexOf("=hex:") + 5);
        while (bytes.endsWith('\\') && !file.atEnd() && bytes.size() < 1048576) {
            bytes.chop(1);
            bytes += file.readLine().trimmed();
        }
        auto json = QByteArray::fromHex(bytes);
        while (json.endsWith('\0'))
            json.chop(1);
        auto doc = QJsonDocument::fromJson(json);
        if (doc.isNull())
            continue;
        QSet<int> found;
        std::function<void(QJsonValue)> visit = [&](QJsonValue node) {
            if (node.isArray())
                for (auto item : node.toArray())
                    visit(item);
            auto obj = node.toObject();
            for (auto it = obj.begin(); it != obj.end(); ++it) {
                int i = ids.indexOf(it.key());
                if (i < 0) {
                    if (it->isObject() || it->isArray())
                        visit(*it);
                    continue;
                }
                auto id = it->toObject()["keyId"];
                if (id.isString()) {
                    cfg.out[i] = unityKey(id.toString());
                    found.insert(i);
                }
            }
        };
        visit(doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object()));
        if (!found.empty())
            return found.size();
    }
    return 0;
}

class Capture : public QPushButton {
    int &value;
    bool output;
    std::function<void()> changed;
    void finish(int key) {
        if (key >= 0 && (!output || !key || key >= 8))
            value = key;
        setChecked(false);
        setText(label(value));
        changed();
    }

  public:
    Capture(int &v, bool o, std::function<void()> fn)
        : QPushButton(label(v)), value(v), output(o), changed(fn) {
        setCheckable(true);
        setMinimumWidth(112);
        connect(this, &QPushButton::clicked, this,
                [this](bool on) { setText(on ? "请按键…" : label(value)); });
    }
    bool event(QEvent *e) override {
        if (isChecked()) {
            if (e->type() == QEvent::FocusOut)
                finish(-1);
            if (e->type() == QEvent::KeyPress) {
                auto k = static_cast<QKeyEvent *>(e);
                int q = k->key(), v = special.value(q, -1);
                if (q == Qt::Key_Delete || q == Qt::Key_Backspace)
                    v = 0;
                if (q >= Qt::Key_F1 && q <= Qt::Key_F24)
                    v = 112 + q - Qt::Key_F1;
                if (q >= 'A' && q <= 'Z')
                    v = q;
                if (q >= '0' && q <= '9')
                    v = q + ((k->modifiers() & Qt::KeypadModifier) ? 48 : 0);
                finish(v);
                return true;
            }
            if (!output && e->type() == QEvent::MouseButtonPress) {
                auto b = static_cast<QMouseEvent *>(e)->button();
                finish(b == Qt::RightButton     ? 2
                       : b == Qt::MiddleButton  ? 4
                       : b == Qt::BackButton    ? 5
                       : b == Qt::ForwardButton ? 6
                                                : -1);
                return true;
            }
            if (!output && e->type() == QEvent::Wheel) {
                auto d = static_cast<QWheelEvent *>(e)->angleDelta();
                finish(d.y() ? wheel + (d.y() < 0) : wheel + 2 + (d.x() < 0));
                return true;
            }
        }
        return QPushButton::event(e);
    }
};

static Config readConfig(const QByteArray &data) {
    Config c;
    if (data.size() == sizeof c)
        memcpy(&c, data.constData(), sizeof c);
    else if (data.size() == offsetof(Config, interceptMouse))
        memcpy(reinterpret_cast<char *>(&c), data.constData(), data.size());
    else if (data.size() == offsetof(Config, server) - 4 * sizeof(int)) {
        // v1 has four fewer bindings and no region field.
        constexpr size_t split = offsetof(Config, keys) + ToggleKeys * sizeof(int);
        auto bytes = reinterpret_cast<char *>(&c);
        memcpy(bytes, data.constData(), split);
        memcpy(bytes + split + 4 * sizeof(int), data.constData() + split, data.size() - split);
        if (c.version != 1)
            return {};
        c.version = 3;
        for (int i = AutoBeginPauseSwitch; i <= AutoBeginPauseHold; i++)
            if (c.conflict(i))
                c.keys[i] = 0;
    }
    if (c.version == 2) {
        c.version = 3;
        c.interceptMouse = 0; // Discard the obsolete click spacing flag.
    }
    return c.valid() ? c : Config{};
}
class Panel : public QWidget {
    bool testing, syncing = false;
    Config c;
    QSettings prefs{"AFA", "Linux"};
    std::optional<QTemporaryDir> inputDir;
    QProcess backend;
    QTemporaryFile session;
    Capture *fields[Count]{}, *gameKeys[Outputs]{};
    QLineEdit *prefix = new QLineEdit;
    QComboBox *driver = new QComboBox, *rate = new QComboBox, *server = new QComboBox;
    QPlainTextEdit *log = new QPlainTextEdit;
    QLabel *status = new QLabel, *dirty = new QLabel;
    QLabel *frameLabels[3]{}, *customLabels[12]{};
    QPushButton *gear[12]{}, *nav[7]{};
    QTabBar *tabs = new QTabBar(this);
    QList<int> visiblePages;
    qreal scale = 1;
    int px(int unit) const { return qRound(unit * scale); }
    QPushButton *apply, *save, *reset, *add;
    QCheckBox *guard, *leave, *exitOnClose, *autoStart, *autoExit;
    QTimer gameTimer;
    QString activePrefix;
    bool seenGame = false, waiting = false;
    int missed = 0;
    QDoubleSpinBox *delays[4]{};
    QStackedWidget *pages = new QStackedWidget(this), *settings = new QStackedWidget;
    QWidget *frame = new QWidget(this);
    QListWidget *tabList = new QListWidget;
    QSystemTrayIcon *tray = nullptr;
    QAction *toggleAssistant = new QAction(this);
    QAction *toggleKeys = new QAction("启用/禁用热键", this);
    QPushButton *assistantButton;
    QDialog *editor = nullptr;
    QDoubleSpinBox *pickX = nullptr, *pickY = nullptr;
    QStringList names;
    QStringList titles = {"常规作战", "快捷操作", "卫戍协议", "自定义按键", "特殊操作", "其他设置"};
    QList<std::pair<QCheckBox *, int *>> checks;
    QByteArray baseline;
    GameAudio audio{[this](QString text) { notice(text); }};

    template <class T> T *place(T *control, QWidget *parent, int x, int y, int w, int h) {
        control->setParent(parent);
        control->setGeometry(px(x), px(y), px(w), px(h));
        return control;
    }
    QLabel *text(QWidget *parent, QString title, int x, int y, int width,
                 Qt::Alignment align = Qt::AlignLeft, const char *role = "", int height = 24) {
        auto l = place(new QLabel(title), parent, x, y, width, height);
        l->setAlignment(align | Qt::AlignVCenter);
        auto kind = QLatin1String(role);
        if (kind == "rule" || kind == "bar" || kind == "muted") {
            l->setAutoFillBackground(true);
            l->setBackgroundRole(kind == "rule"  ? QPalette::Mid
                                 : kind == "bar" ? QPalette::Highlight
                                                 : QPalette::Window);
        }
        if (kind == "warn") {
            auto f = l->font();
            f.setBold(true);
            l->setFont(f);
        }
        l->setTextFormat(Qt::PlainText);
        return l;
    }
    QPushButton *button(QWidget *parent, QString title, int x, int y, int w, int h, const char *role = "") {
        auto b = place(new QPushButton(title), parent, x, y, w, h);
        b->setFlat(QLatin1String(role) == "nav" || QLatin1String(role) == "gear");
        b->setStatusTip(title);
        return b;
    }
    void section(QWidget *page, int y, QString title, int x = 0, int width = 530) {
        text(page, "", x, y, width, Qt::AlignLeft, "rule", 1);
        auto t = text(page, "  " + title + "  ", x + 40, y - 10, 180, Qt::AlignLeft, "muted", 20);
        t->setFixedWidth(t->sizeHint().width() + 6);
    }
    QCheckBox *option(QWidget *page, QString name, int x, int y, int &v, int width = 450) {
        auto b = place(new QCheckBox(name), page, x, y, width, 24);
        b->setStatusTip(name);
        checks.append({b, &v});
        connect(b, &QCheckBox::toggled, this, [this, &v](bool on) {
            if (!syncing) {
                v = on;
                validate();
            }
        });
        return b;
    }
    Capture *bind(QWidget *page, int i, int x, int y) {
        auto b = place(new Capture(c.keys[i], false, [this] { validate(); }), page, x, y, 130, 25);
        b->setStatusTip(bindingTip(i));
        return fields[i] = b;
    }
    void notice(QString msg) {
        status->setText(msg);
        log->appendPlainText(QTime::currentTime().toString("HH:mm:ss  ") + msg);
        if (tray)
            tray->setToolTip("AFA · " + msg);
    }
    bool event(QEvent *e) override {
        if (e->type() == QEvent::StatusTip) {
            auto hint = static_cast<QStatusTipEvent *>(e)->tip();
            status->setText(hint.isEmpty() ? log->document()->lastBlock().text().mid(10) : hint);
            return true;
        }
        return QWidget::event(e);
    }
    void control(char op) {
        if (backend.state() != QProcess::Running)
            return;
        QFile f(session.fileName());
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::ExistingOnly))
            f.putChar(op);
    }
    QStringList order() const {
        QStringList out;
        for (int i = 0; i < tabList->count(); i++) {
            auto item = tabList->item(i);
            out << QString::number(item->data(Qt::UserRole).toInt()) +
                       (item->checkState() == Qt::Checked ? "" : "-");
        }
        return out;
    }
    void layoutTabs() {
        QSignalBlocker blocker(tabs);
        while (tabs->count())
            tabs->removeTab(0);
        visiblePages.clear();
        for (const auto &tag : order()) {
            if (tag.endsWith('-'))
                continue;
            int id = tag.left(1).toInt();
            visiblePages.append(id);
            tabs->addTab(titles[id]);
        }
        tabs->setCurrentIndex(visiblePages.indexOf(pages->currentIndex()));
    }
    void select(int index, bool notify = true) {
        if (index <= Strong)
            currentStrong = index == Strong;
        if (index <= Strong && notify)
            control(index == Strong ? 'S' : 'C');
        QSignalBlocker blocker(tabs);
        tabs->setCurrentIndex(visiblePages.indexOf(index));
        pages->setCurrentIndex(index);
        frame->setVisible(index < 4);
        guard->setVisible(index == Combat);
        leave->setVisible(index == Quick);
        reset->setVisible(index != 5);
    }
    QByteArray snapshot() {
        QByteArray bytes;
        QDataStream ds(&bytes, QIODevice::WriteOnly);
        ds << QByteArray((char *)&c, sizeof c) << prefix->text() << driver->currentIndex() << names
           << order() << exitOnClose->isChecked() << autoStart->isChecked() << autoExit->isChecked();
        return bytes;
    }
    void validate() {
        if (syncing)
            return;
        bool conflict = false;
        for (int i = 0; i < Count; i++)
            if (fields[i]) {
                bool bad = c.conflict(i);
                conflict |= bad;
                fields[i]->setIcon(bad ? style()->standardIcon(QStyle::SP_MessageBoxWarning) : QIcon());
            }
        bool changed = snapshot() != baseline;
        dirty->setText(conflict     ? "存在按键冲突"
                       : !c.valid() ? "请检查暂停键、放弃键和按住键"
                       : changed    ? "修改尚未保存或应用！"
                                    : "");
        bool ok = c.valid() && (changed || backend.state() == QProcess::NotRunning);
        apply->setEnabled(ok);
        save->setEnabled(ok);
    }
    void refreshCustom() {
        add->setEnabled(names.size() < 12);
        for (int i = 0; i < 12; i++) {
            bool show = i < names.size();
            customLabels[i]->setVisible(show);
            fields[Custom + i]->setVisible(show);
            gear[i]->setVisible(show);
            customLabels[i]->setText(
                customLabels[i]->fontMetrics().elidedText(names.value(i), Qt::ElideRight, px(132)));
            customLabels[i]->setStatusTip(names.value(i));
        }
    }
    void refreshKeys() {
        for (int i = 0; i < Count; i++)
            fields[i]->setText(label(c.keys[i]));
        for (int i = 0; i < Outputs; i++)
            gameKeys[i]->setText(label(c.out[i]));
        refreshCustom();
    }
    void loadSettings() {
        syncing = true;
        auto pref = [this](QString key, QVariant fallback) {
            return testing ? fallback : prefs.value(key, fallback);
        };
        c = readConfig(pref("config", QByteArray{}).toByteArray());
        names = pref("names", QStringList{}).toStringList().mid(0, 12);
        for (int i = 0; i < 12; i++)
            if (c.keys[Custom + i] || c.spots[i].x != 500000 || c.spots[i].y != 500000)
                while (names.size() <= i)
                    names << "自定义按键 " + QString::number(names.size() + 1);
        prefix->setText(
            pref("prefix", qEnvironmentVariable("WINEPREFIX", QDir::homePath() + "/.wine")).toString());
        driver->setCurrentIndex(pref("driver", 0).toInt());
        exitOnClose->setChecked(pref("exitOnClose", false).toBool());
        autoStart->setChecked(!testing && QFile::exists(lifecycle::desktop()));
        autoExit->setChecked(pref("autoExit", true).toBool());
        server->setCurrentIndex(c.server);
        rate->setCurrentIndex(c.rate + 1);
        for (auto [box, value] : checks)
            box->setChecked(*value);
        for (int i = 0; i < 4; i++)
            delays[i]->setValue((i ? c.skip[i - 1] : c.click) / 1000.);
        tabList->clear();
        auto list = pref("order", QStringList{}).toStringList();
        list << QStringList{"0", "1", "2", "3", "4", "5"};
        QSet<int> added;
        for (auto tag : list) {
            int i = tag.left(1).toInt();
            if (i < 0 || i > 5 || added.contains(i))
                continue;
            added.insert(i);
            auto item = new QListWidgetItem("☰    " + titles[i] + (i == 0 || i == 5 ? "（无法隐藏）" : ""),
                                            tabList);
            item->setData(Qt::UserRole, i);
            item->setCheckState(tag.endsWith('-') && i != 0 && i != 5 ? Qt::Unchecked : Qt::Checked);
            item->setFlags(item->flags() & ~Qt::ItemIsDropEnabled);
            if (i == 0 || i == 5)
                item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
        }
        refreshKeys();
        layoutTabs();
        syncing = false;
        baseline = snapshot();
        validate();
    }
    bool assistantActive() const {
        return waiting || backend.state() != QProcess::NotRunning;
    }
    void updateAssistantControls() {
        toggleAssistant->setText(assistantActive() ? "停止助手" : "启动助手");
        assistantButton->setText(toggleAssistant->text());
        toggleKeys->setEnabled(backend.state() == QProcess::Running);
    }
    void stop() {
        waiting = false;
        if (!session.fileName().isEmpty())
            session.remove();
        if (backend.state() != QProcess::NotRunning && !backend.waitForFinished(1800)) {
            backend.terminate();
            if (!backend.waitForFinished(800)) {
                backend.kill();
                backend.waitForFinished(800);
            }
        }
        notice("已停止");
        updateAssistantControls();
    }
    void start(bool savePrefs = true) {
        const Config config = savePrefs ? c : readConfig(prefs.value("config").toByteArray());
        const QString path = lifecycle::prefixPath(savePrefs ? prefix->text() : prefs.value("prefix").toString());
        if ((!savePrefs && !prefs.contains("config")) || !config.valid() || path.isEmpty() ||
            !QFileInfo(path + "/system.reg").isFile()) {
            select(5, false);
            nav[2]->click();
            reopen();
            notice("请检查按键和 Wine 前缀（包含 system.reg），然后点击「应用设置」");
            return;
        }
        if (!testing && savePrefs) {
            prefs.setValue("config", QByteArray((char *)&c, sizeof c));
            prefs.setValue("prefix", path);
            prefs.setValue("autoExit", autoExit->isChecked());
            prefs.setValue("driver", driver->currentIndex());
            prefs.setValue("names", names);
            prefs.setValue("exitOnClose", exitOnClose->isChecked());
            prefs.setValue("order", order());
            prefs.sync();
            if (prefs.status() != QSettings::NoError) {
                notice("保存失败，请检查配置目录权限");
                return;
            }
            layoutTabs();
            if (autoStart->isChecked() != QFile::exists(lifecycle::desktop()) &&
                !lifecycle::enable(autoStart->isChecked())) {
                notice("无法更新登录自启动项，请检查配置目录权限");
                return;
            }
            baseline = snapshot();
            validate();
        }
        stop();
        activePrefix = path;
        seenGame = !testing && lifecycle::running(path);
        missed = 0;
        if (!testing && !seenGame && (QFile::exists(lifecycle::desktop()) || QFile::exists(path + "/config_info"))) {
            waiting = true;
            updateAssistantControls();
            notice("已就绪，等待该前缀的 Arknights.exe 启动");
            if (closeAfterStart && tray)
                hide();
            return;
        }
        launchInput(config, savePrefs ? driver->currentIndex() : prefs.value("driver").toInt());
    }
    QString inputLauncher() {
        if (!inputDir) {
            inputDir.emplace(QDir::tempPath() + "/afa-input-XXXXXX");
            if (!inputDir->isValid() ||
                !QFile::copy(":/afa/afa-input.exe", inputDir->filePath("afa-input.exe")) ||
                !QFile::copy(":/afa/afa-input.exe.so", inputDir->filePath("afa-input.exe.so")) ||
                !QFile::setPermissions(inputDir->filePath("afa-input.exe"),
                                       QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) {
                inputDir.reset();
                return {};
            }
        }
        return inputDir->filePath("afa-input.exe");
    }
    void launchInput(const Config &config, int displayDriver) {
        QString path = activePrefix;
        auto loader = lifecycle::protonLoader(path);
        if (!testing && QFile::exists(path + "/config_info") && !QFileInfo(loader).isExecutable()) {
            notice("找不到此前缀的 Lutris Proton 运行器，已停止连接");
            reopen();
            return;
        }
        const auto launcher = inputLauncher();
        if (launcher.isEmpty()) {
            notice("无法在临时目录解包内置 Wine 输入后端");
            reopen();
            return;
        }
        if (!session.open() || session.write((const char *)&config, sizeof config) != sizeof config ||
            !session.flush()) {
            notice("写入会话配置失败");
            return;
        }
        session.close();
        auto env = QProcessEnvironment::systemEnvironment();
        if (!loader.isEmpty()) {
            env.insert("WINELOADER", loader);
            env.insert("WINESERVER", loader + "server");
        }
        env.insert("WINEPREFIX", path);
        env.insert("AFA_PARENT", QString::number(QCoreApplication::applicationPid()));
        if (displayDriver == 1)
            env.remove("DISPLAY");
        if (displayDriver == 2)
            env.remove("WAYLAND_DISPLAY");
        backend.setProcessEnvironment(env);
        notice("正在连接 Wine…");
        backend.start(launcher, {session.fileName()});
        control(currentStrong ? 'S' : 'C');
        validate();
        if (closeAfterStart)
            dismiss();
    }

  public:
    ~Panel() { stop(); }
    bool integration() {
        prefix->setText(qEnvironmentVariable("WINEPREFIX"));
        for (int i = 0; i < 2; ++i) {
            start();
            if (!backend.waitForStarted() || !backend.waitForReadyRead(20000) ||
                !status->text().startsWith("等待")) {
                qWarning() << status->text();
                return false;
            }
            auto expect = [this](QString value) {
                QElapsedTimer t;
                t.start();
                while (!status->text().contains(value) && t.elapsed() < 2000)
                    backend.waitForReadyRead(100);
                return status->text().contains(value);
            };
            select(2);
            if (!expect("卫戍协议"))
                return false;
            control('T');
            if (!expect("热键已停用"))
                return false;
            select(0);
            if (!expect("常规作战"))
                return false;
            session.remove();
            if (!backend.waitForFinished(3000) || backend.exitCode() != 0)
                return false;
        }
        return true;
    }

    void editCustom(int i) {
        bool fresh = i == names.size();
        QDialog d(this);
        d.setWindowTitle("编辑按键");
        d.setFixedSize(px(460), px(228));
        text(&d, "按键命名", 20, 10, 70);
        auto name =
            place(new QLineEdit(names.value(i, QString("自定义按键 %1").arg(i + 1))), &d, 100, 10, 340, 24);
        text(&d, "按键类型", 20, 46, 70);
        auto group = place(new QComboBox, &d, 100, 46, 160, 24);
        group->addItems({"常规作战类", "快捷操作类", "卫戍协议类", "全局按键"});
        group->setCurrentIndex(c.spots[i].group);
        text(&d, "按键功能", 20, 82, 70);
        place(new QComboBox, &d, 100, 82, 160, 24)->addItem("单击");
        text(&d,
             backend.state() == QProcess::Running ? "坐标（点击游戏窗口即可直接获取）"
                                                  : "坐标（启用助手后可点击游戏窗口获取）",
             20, 114, 420);
        auto spin = [&](int x, int v) {
            auto b = place(new QDoubleSpinBox, &d, x, 143, 125, 24);
            b->setDecimals(4);
            b->setRange(0, 100);
            b->setSuffix(" %");
            b->setValue(v / 10000.);
            return b;
        };
        pickX = spin(20, c.spots[i].x);
        pickY = spin(155, c.spots[i].y);
        auto del = button(&d, "删除", 20, 185, 80, 28);
        del->setEnabled(!fresh);
        connect(del, &QPushButton::clicked, &d, [&] { d.done(2); });
        connect(button(&d, "保存", 270, 185, 80, 28), &QPushButton::clicked, &d, &QDialog::accept);
        connect(button(&d, "取消", 360, 185, 80, 28), &QPushButton::clicked, &d, &QDialog::reject);
        editor = &d;
        control('P');
        int result = d.exec();
        control('E');
        editor = nullptr;
        if (result == 2) {
            names.removeAt(i);
            for (int j = i; j < 11; j++) {
                c.keys[Custom + j] = c.keys[Custom + j + 1];
                c.spots[j] = c.spots[j + 1];
            }
            c.keys[Custom + 11] = 0;
            c.spots[11] = {};
        } else if (result == 1) {
            if (fresh)
                names << QString();
            names[i] = name->text().trimmed();
            if (names[i].isEmpty())
                names[i] = QString("自定义按键 %1").arg(i + 1);
            c.spots[i] = {qRound(pickX->value() * 10000), qRound(pickY->value() * 10000),
                          group->currentIndex()};
        }
        refreshKeys();
        validate();
    }
    QLabel *touchWarning = nullptr, *patchStatus = nullptr;
    QPushButton *patchButton = nullptr;
    prefixPatch::State patchState = prefixPatch::Unsupported;
    void refreshPatch() {
        using namespace prefixPatch;
        Patch p(prefix->text());
        patchState = p.state();
        bool ok = patchState == Installed || patchState == Compatible;
        if (patchState == Installed)
            ok = Overrides(p.registry).present == 3;
        patchButton->setEnabled(patchState == prefixPatch::Ready || patchState == Installed ||
                                patchState == Legacy || patchState == Repair);
        patchButton->setText(patchState == Repair ? "修复注册表" :
                             patchState == Installed ? "一键还原补丁" :
                             patchState == Legacy ? "更新或还原补丁" : "一键安装补丁");
        patchButton->setToolTip(p.prefix);
        patchStatus->setText(patchState == prefixPatch::Ready ? "未打补丁，暂停触控不可用" :
            patchState == Repair ? "缺少时间戳，Lutris 无法启动游戏" :
            patchState == Legacy ? "旧版补丁未设置加载顺序，请更新" :
            patchState == Installed ? (ok ? "触控补丁已安装" : "加载设置不完整，请还原后重装") :
            patchState == Compatible ? "运行器已支持触控，无需安装" :
            patchState == Conflict ? "备份冲突，已禁止覆盖" :
            "请选用匹配的 DW-Proton 11.0-14 前缀");
        patchStatus->setStyleSheet(ok ? "" : "background:#ffdf94;color:#532900;font-weight:bold;");
        touchWarning->setStyleSheet(ok ? "" : "background:#ffdf94;color:#532900;font-weight:bold;");
        touchWarning->setText(ok ? "点击输入框修改按键，使用【BACKSPACE/DELETE】清除按键" :
            "暂停触控不可用　请到「其他设置 → 启动与退出」检查触控补丁");
    }
    void createBindingPages() {
        for (int g : {Combat, Quick, Strong}) {
            auto page = pages->widget(g);
            QList<int> ids;
            for (int i = 0; i < Custom; i++)
                if (c.group(i) == g)
                    ids << i;
            int half = (ids.size() + (g != Strong)) / 2;
            for (int j = 0; j < ids.size(); ++j) {
                int i = ids[j], x = j < half ? 25 : 335, y = 11 + 29 * (j < half ? j : j - half);
                auto t = text(page, bindings[i].label, x + 1, y, 134, Qt::AlignRight);
                auto edit = bind(page, i, x + 145, y);
                t->setStatusTip(edit->statusTip());
                if (i >= Frame16 && i <= Frame166)
                    frameLabels[i - Frame16] = t;
            }
            int h = 16 + (ids.size() - half) * 29;
            auto hint = text(page, "点击输入框修改按键，使用【BACKSPACE/DELETE】清除按键",
                             25, h, 670, Qt::AlignCenter, "accent");
            if (g == Combat)
                touchWarning = hint;
            text(page,
                 g == Strong ? "为避免冲突，切换到此页面时“常规作战”、“快捷操作”按键将被禁用"
                             : "为避免冲突，切换到此页面时“卫戍协议”按键将被禁用",
                 0, h + 25, 720, Qt::AlignCenter, "warn");
        }
        auto custom = pages->widget(3);
        add = button(custom, "新增按键", 30, 14, 110, 24);
        connect(add, &QPushButton::clicked, this, [this] {
            if (names.size() < 12)
                editCustom(names.size());
        });
        for (int i = 0; i < 12; i++) {
            int x = 360 * (i / 6), y = 44 + i % 6 * 29;
            customLabels[i] = text(custom, "", x, y, 135, Qt::AlignRight);
            bind(custom, Custom + i, x + 155, y);
            gear[i] = button(custom, "⚙", x + 301, y, 24, 24, "gear");
            gear[i]->setStatusTip("编辑该自定义按键：名称、类型、功能与坐标");
            connect(gear[i], &QPushButton::clicked, this, [this, i] { editCustom(i); });
        }
        text(custom, "按键类型决定生效范围：全局按键始终生效；常规作战类可由关卡识别控制；", 0, 220, 720,
             Qt::AlignCenter, "accent");
        text(custom, "快捷操作类在未启用卫戍协议方案时全局生效；卫戍协议类仅在启用卫戍协议方案时生效", 0,
             245, 720, Qt::AlignCenter, "accent");
        frame->setGeometry(0, px(306), width(), px(108));
        text(frame, "", 30, 0, 660, Qt::AlignLeft, "rule", 1);
        text(frame, "游戏内帧率", 0, 17, 135, Qt::AlignRight);
        place(rate, frame, 155, 17, 140, 24);
        rate->addItem("自动适配");
        for (int n : fps)
            rate->addItem(QString::number(n) + (n == 240 ? "+" : ""));
        connect(rate, &QComboBox::currentIndexChanged, this, [this](int i) {
            if (!syncing) {
                c.rate = i - 1;
                validate();
            }
        });
        guard = option(frame, "仅在关卡内启用常规作战热键（实验性）", 404, 17, c.guard, 310);
        leave = option(frame, "使用“返回上级菜单”放弃行动", 404, 17, c.backLeave, 310);
        text(frame, "选择“自动适配”时，AFA 会自动读取游戏内帧率与屏幕刷新率", 0, 52, 720, Qt::AlignCenter,
             "accent");
        text(frame, "手动选择档位时，请确保与游戏实际帧率一致；开启垂直同步时请按屏幕刷新率选择", 0, 77,
             720, Qt::AlignCenter, "accent");

        auto ops = pages->widget(4);
        section(ops, 22, "开局暂停", 30, 660);
        section(ops, 154, "开局二倍速", 30, 660);
        section(ops, 253, "游戏音量控制", 30, 660);
        option(ops, "启用开局自动暂停", 30, 40, c.autoPause);
        option(ops, "启用开局自动二倍速", 30, 172, c.autoSpeed);
        auto row = [&](int i, int y, QString name) {
            int width = fontMetrics().horizontalAdvance(name) / scale + 5;
            text(ops, name, 30, y, width)->setStatusTip(bindingTip(i));
            bind(ops, i, 50 + width, y);
        };
        row(AutoBeginPauseSwitch, 69, "「启用/禁用开局自动暂停」快捷键");
        row(AutoBeginPauseHold, 102, "「按住开局暂停」快捷键");
        row(AutoBeginSpeedSwitch, 201, "「启用/禁用开局自动二倍速」快捷键");
        row(VolumeUp, 273, "提高游戏音量");
        row(VolumeDown, 306, "降低游戏音量");
        row(VolumeMute, 339, "静音");
    }

    void createSettings() {
        auto page = pages->widget(5);
        text(page, "", 130, 12, 1, Qt::AlignLeft, "rule", 376);
        place(settings, page, 160, 0, 530, 388);
        QStringList labels = {"通用", "显示", "启动与退出", "更新", "自定义", "日志", "关于"};
        auto navGroup = new QButtonGroup(this);
        for (int i = 0; i < 7; i++) {
            nav[i] = button(page, labels[i], 0, 12 + i * 33, 130, 22, "nav");
            nav[i]->setCheckable(true);
            navGroup->addButton(nav[i], i);
            auto p = new QWidget;
            settings->addWidget(p);
            section(p, 22, labels[i] + (i < 5 ? "设置" : ""));
        }
        nav[0]->setChecked(true);
        connect(navGroup, &QButtonGroup::idClicked, settings, &QStackedWidget::setCurrentIndex);
        auto general = settings->widget(0);
        text(general, "界面语言", 0, 42, 75);
        text(general, "简体中文", 90, 42, 140);
        section(general, 92, "游戏原键");
        place(server, general, 0, 112, 145, 24);
        server->addItems({"国服 / B 服", "繁中服", "日服", "韩服", "国际服"});
        connect(server, &QComboBox::currentIndexChanged, this, [this](int i) {
            if (!syncing) {
                c.server = i;
                validate();
            }
        });
        auto load = button(general, "从 Wine 前缀导入", 163, 112, 140, 24);
        for (int i = 0; i < Outputs; i++) {
            int x = 265 * (i / 6), y = 148 + i % 6 * 30;
            text(general, outputs[i], x, y, 80, Qt::AlignRight);
            gameKeys[i] =
                place(new Capture(c.out[i], true, [this] { validate(); }), general, x + 95, y, 140, 24);
        }
        text(general, "区服同时用于帧率自动适配。游戏原键请与客户端设置保持一致。", 0, 352, 530,
             Qt::AlignLeft, "accent");
        connect(load, &QPushButton::clicked, this, [this] {
            static const QByteArray sections[] = {"HyperGryph\\\\Arknights", "Gryphline\\\\Arknights_TC",
                                                  "Yostar\\\\Arknights_JP", "Yostar\\\\Arknights_KR",
                                                  "Yostar\\\\Arknights_EN"};
            QFile file(lifecycle::prefixPath(prefix->text()) + "/user.reg");
            int n =
                file.open(QIODevice::ReadOnly) ? importKeys(file, sections[server->currentIndex()], c) : 0;
            for (int i = 0; i < Outputs; ++i)
                gameKeys[i]->setText(label(c.out[i]));
            validate();
            notice(n ? QString("导入 %1 项，其他按键保持原值，请核对后保存").arg(n)
                     : "未读到按键，请检查前缀、区服或手动设置");
        });

        auto display = settings->widget(1);
        text(display, "界面主题", 0, 43, 75);
        text(display, style()->objectName(), 85, 43, 350);
        text(display, "顶部标签页", 0, 85, 180);
        place(tabList, display, 0, 115, 280, 195);
        tabList->setDragDropMode(QAbstractItemView::InternalMove);
        tabList->setDefaultDropAction(Qt::MoveAction);
        connect(tabList, &QListWidget::itemChanged, this, [this] { validate(); });
        connect(tabList->model(), &QAbstractItemModel::rowsMoved, this, [this] { validate(); });
        text(display, "拖动调整顺序，取消勾选可隐藏标签。保存或应用后生效。", 0, 320, 530, Qt::AlignLeft,
             "accent");
        auto launch = settings->widget(2);
        exitOnClose = place(new QCheckBox("点击关闭窗口按钮时退出 AFA"), launch, 0, 41, 430, 24);
        connect(exitOnClose, &QCheckBox::toggled, this, [this] { validate(); });
        option(launch, "默认启用卫戍协议方案", 0, 76, c.strong);
        autoStart = place(new QCheckBox("随明日方舟启动 AFA（登录时启动检测）"), launch, 0, 320, 520, 24);
        autoExit = place(new QCheckBox("游戏退出时关闭 AFA"), launch, 0, 350, 520, 24);
        for (auto box : {autoStart, autoExit})
            connect(box, &QCheckBox::toggled, this, [this] { validate(); });
        section(launch, 126, "Linux 运行环境");
        text(launch, "Wine 前缀", 0, 151, 78);
        place(prefix, launch, 85, 151, 345, 24);
        connect(prefix, &QLineEdit::textChanged, this, [this] { validate(); });
        connect(button(launch, "选择…", 440, 151, 90, 24), &QPushButton::clicked, this, [this] {
            auto path = QFileDialog::getExistingDirectory(this, "选择游戏前缀", prefix->text());
            if (!path.isEmpty())
                prefix->setText(path);
        });
        text(launch, "显示驱动", 0, 190, 78);
        place(driver, launch, 85, 190, 150, 24);
        driver->addItems({"跟随 Wine", "Wayland", "X11 / XWayland"});
        connect(driver, &QComboBox::currentIndexChanged, this, [this] { validate(); });
        patchStatus = text(launch, "", 0, 220, 365, Qt::AlignCenter, "warn", 29);
        patchButton = button(launch, "", 375, 220, 155, 29);
        text(launch, "修改前缀的 user32.dll 和 user.reg。请先退出游戏、启动器并停止助手。", 0, 249, 530);
        connect(prefix, &QLineEdit::textChanged, this, [this] { refreshPatch(); });
        connect(settings, &QStackedWidget::currentChanged, this, [this](int index) {
            if (index == 2)
                refreshPatch();
        });
        connect(patchButton, &QPushButton::clicked, this, [this] {
            auto expected = patchState;
            prefixPatch::Patch p(prefix->text());
            bool restore = expected == prefixPatch::Installed;
            if (expected == prefixPatch::Legacy) {
                QMessageBox dialog(QMessageBox::Question, "旧版触控补丁",
                    "更新会修改此前缀的 user32.dll 和 user.reg，让游戏和助手优先加载补丁。",
                    QMessageBox::Cancel, this);
                auto update = dialog.addButton("更新补丁", QMessageBox::AcceptRole);
                auto undo = dialog.addButton("还原原版", QMessageBox::DestructiveRole);
                dialog.exec();
                restore = dialog.clickedButton() == undo;
                if (!restore && dialog.clickedButton() != update)
                    return;
            }
            QString error = p.change(expected, restore);
            refreshPatch();
            if (!error.isEmpty()) {
                notice(error);
                QMessageBox::warning(this, "触控补丁", error + "\n" + p.prefix);
            } else {
                notice((expected == prefixPatch::Repair ? "已修复触控注册表时间戳 · " :
                        restore ? "已还原原始文件 · " : "已安装触控补丁 · ") + p.prefix);
            }
        });
        refreshPatch();
        assistantButton = button(launch, "启动助手", 0, 275, 100, 30);
        connect(assistantButton, &QPushButton::clicked, toggleAssistant, &QAction::trigger);
        connect(toggleAssistant, &QAction::triggered, this, [this] {
            if (assistantActive()) {
                stop();
                validate();
            } else {
                start(false);
            }
        });
        connect(button(launch, "退出 AFA", 115, 275, 100, 30), &QPushButton::clicked, qApp,
                &QApplication::quit);
        auto update = settings->widget(3);
        text(update, "当前移植基准　v2.3.5　·　d747205", 0, 46, 530);
        text(update, "Linux 版不自动联网检查或下载更新。", 0, 82, 530, Qt::AlignLeft, "accent");
        auto tune = settings->widget(4);
        option(tune, "拦截鼠标热键原操作（低级钩子可能导致光标卡顿）", 0, 310, c.interceptMouse, 530);
        text(tune, "「启用/禁用热键」快捷键", 0, 80, 200);
        bind(tune, ToggleKeys, 205, 80);
        text(tune, "「切换常规/卫戍方案」快捷键", 0, 117, 200);
        bind(tune, SwitchMode, 205, 117);
        for (int i = 0; i < 4; i++) {
            int y = i ? 140 + 39 * i : 43;
            text(tune, i ? QString("过帧档位 %1").arg(i) : "点击延迟", 0, y, 120);
            auto spin = delays[i] = place(new QDoubleSpinBox, tune, 125, y, 140, 24);
            spin->setDecimals(3);
            spin->setRange(i ? 1 : 0, 500);
            spin->setSuffix(" ms");
            connect(spin, &QDoubleSpinBox::valueChanged, this, [this, i](double v) {
                if (i) {
                    c.skip[i - 1] = qRound(v * 1000);
                    auto tip = bindingTip(Frame16 + i - 1).replace("{1}", QString::number(v));
                    frameLabels[i - 1]->setText(QString("前进 %1ms").arg(v));
                    frameLabels[i - 1]->setStatusTip(tip);
                    fields[Frame16 + i - 1]->setStatusTip(tip);
                } else
                    c.click = qRound(v * 1000);
                validate();
            });
        }
        auto logs = settings->widget(5);
        place(log, logs, 0, 43, 530, 298);
        log->setReadOnly(true);
        log->setMaximumBlockCount(500);
        connect(button(logs, "导出日志", 0, 354, 100, 28), &QPushButton::clicked, this, [this] {
            auto path = QFileDialog::getSaveFileName(this, "导出日志", "afa.log");
            if (path.isEmpty())
                return;
            QSaveFile out(path);
            if (!out.open(QIODevice::WriteOnly) || out.write(log->toPlainText().toUtf8()) < 0 ||
                !out.commit())
                notice("导出日志失败");
        });
        auto about = settings->widget(6);
        auto logo = place(new QLabel, about, 0, 52, 84, 84);
        logo->setPixmap(windowIcon().pixmap(84, 84));
        text(about, "明日方舟帧操小助手 ArknightsFrameAssistant", 110, 60, 420);
        text(about, "Linux · C++20 / Qt 6 / Wine    |    GPL-3.0", 110, 94, 420);
        text(about, "基于 CloudTracey / arknights-frame-assistant v2.3.5 移植", 0, 164, 530);
        text(about, "移植 Atemukesu with GPT 6.3 Astra", 0, 236, 530);
        text(about, "暂停选中、暂停技能、暂停撤退和视角切换均需触控。", 0, 200, 530, Qt::AlignLeft, "accent");
    }

    void reopen() {
        showNormal();
        raise();
        activateWindow();
    }
    void dismiss() {
        if (tray)
            hide();
        else if (backend.state() != QProcess::NotRunning)
            showMinimized();
        else
            close();
    }
    void closeEvent(QCloseEvent *e) override {
        if (tray && !prefs.value("exitOnClose", false).toBool()) {
            loadSettings();
            hide();
            e->ignore();
        } else
            e->accept();
    }
    void incoming() {
        while (backend.canReadLine()) {
            auto line = QString::fromUtf8(backend.readLine()).trimmed();
            if (line.startsWith("@volume "))
                audio.change(line.mid(8).toInt(), backend.processEnvironment().value("WINEPREFIX"));
            else if (line.startsWith("@pick ")) {
                auto parts = line.split(" ");
                if (editor && parts.size() == 3) {
                    pickX->setValue(parts[1].toInt() / 10000.);
                    pickY->setValue(parts[2].toInt() / 10000.);
                    editor->raise();
                    editor->activateWindow();
                }
            } else if (line.startsWith("@mode ")) {
                currentStrong = line.endsWith("1");
                if (pages->currentIndex() <= 2 && (!currentStrong || visiblePages.contains(2)))
                    select(currentStrong ? 2 : 0, false);
            } else
                notice(line);
        }
    }
    Panel(bool test) : testing(test) {
        setWindowTitle(QStringLiteral("明日方舟帧操小助手 ArknightsFrameAssistant - v" AFA_VERSION " · Linux"));
        setWindowIcon(QIcon(":/afa/logo.png"));
        // Scale the original layout against the desktop font and native control metrics.
        scale = std::max({1.0, fontMetrics().horizontalAdvance(QStringLiteral("舟")) / 13.0,
                          QComboBox().sizeHint().height() / 29.0});
        setFixedSize(px(720), px(486));
        tabs->setGeometry(0, 0, width(), px(28));
        tabs->setExpanding(true);
        for (int i = 0; i < 6; ++i)
            pages->addWidget(new QWidget);
        connect(tabs, &QTabBar::currentChanged, this, [this](int i) {
            if (i >= 0)
                select(visiblePages.at(i));
        });
        pages->setGeometry(0, px(28), width(), px(388));
        createBindingPages();
        createSettings();
        reset = button(this, "重置按键", 30, 422, 100, 32);
        save = button(this, "保存并关闭", 360, 422, 100, 32);
        apply = button(this, "应用设置", 475, 422, 100, 32);
        auto cancel = button(this, "取消", 590, 422, 100, 32);
        reset->setStatusTip("恢复除自定义按键外的全部按键设置为默认值");
        apply->setStatusTip("保存全部修改并立即生效（窗口不关闭）");
        save->setStatusTip("保存全部修改并关闭设置窗口");
        cancel->setStatusTip("放弃本次未保存的修改并关闭窗口");
        dirty = place(dirty, this, 135, 426, 215, 24);
        dirty->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        text(this, "", 0, 466, 28, Qt::AlignLeft, "bar", 13);
        place(status, this, 32, 460, 684, 24);
        status->setTextFormat(Qt::PlainText);
        connect(reset, &QPushButton::clicked, this, [this] {
            for (int i = 0; i < Custom; i++)
                c.keys[i] = bindings[i].key;
            refreshKeys();
            validate();
        });
        connect(cancel, &QPushButton::clicked, this, [this] {
            loadSettings();
            dismiss();
        });
        connect(apply, &QPushButton::clicked, this, [this] { start(); });
        connect(save, &QPushButton::clicked, this, [this] {
            closeAfterStart = true;
            start();
            closeAfterStart = false;
        });
        backend.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        connect(&backend, &QProcess::stateChanged, this, &Panel::updateAssistantControls);
        connect(toggleKeys, &QAction::triggered, this, [this] { control('T'); });
        updateAssistantControls();
        connect(&backend, &QProcess::readyReadStandardOutput, this, &Panel::incoming);
        connect(&backend, &QProcess::errorOccurred, this, [this] {
            notice(backend.errorString());
            validate();
            if (!testing)
                reopen();
        });
        connect(&backend, &QProcess::finished, this, [this](int code) {
            notice(code == 3 ? "该前缀已有 AFA 在运行" : QString("输入进程已退出（%1）").arg(code));
            validate();
            if (code && !testing)
                reopen();
        });
        if (!testing && QSystemTrayIcon::isSystemTrayAvailable()) {
            tray = new QSystemTrayIcon(windowIcon(), this);
            auto menu = new QMenu(this);
            menu->addAction("打开设置界面", this, &Panel::reopen);
            menu->addAction(toggleKeys);
            menu->addAction(toggleAssistant);
            menu->addAction("退出", qApp, &QApplication::quit);
            tray->setContextMenu(menu);
            connect(tray, &QSystemTrayIcon::activated, this, [this](auto reason) {
                if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
                    reopen();
            });
            tray->show();
        }
        loadSettings();
        select(c.strong && visiblePages.contains(2) ? 2 : 0, false);
        notice("悬停到任意控件即可查看功能说明");
        connect(&gameTimer, &QTimer::timeout, this, [this] {
            if (activePrefix.isEmpty())
                return;
            if (lifecycle::running(activePrefix)) {
                seenGame = true;
                missed = 0;
                if (waiting) {
                    waiting = false;
                    updateAssistantControls();
                    launchInput(readConfig(prefs.value("config").toByteArray()),
                                prefs.value("driver").toInt());
                }
            } else if (seenGame && ++missed >= 2) {
                seenGame = false;
                if (prefs.value("autoExit", true).toBool())
                    qApp->quit();
            }
        });
        if (!test)
            gameTimer.start(1000);
        if (!test && prefs.contains("config") && QFileInfo(prefix->text() + "/system.reg").isFile())
            start(false);
        else if (!test)
            notice("首次使用请在「其他设置 → 启动与退出」选择 Wine 前缀，然后应用设置");
    }
    bool closeAfterStart = false;
    bool currentStrong = false;
    bool checkUi(QString directory) {
        if (!directory.isEmpty())
            QDir().mkpath(directory);
        for (int i = 0; i < 12; i++) {
            select(qMin(i, 5));
            if (i >= 5)
                nav[i - 5]->click();
            QApplication::processEvents();
            if (!directory.isEmpty() && !grab().save(directory + "/" + QString::number(i) + ".png"))
                return false;
        }
        select(0);

        if (!guard->isVisible() || leave->isVisible() || !fields[PauseSelect]->isVisible())
            return false;
        fields[Frame16]->click();
        QKeyEvent key(QEvent::KeyPress, Qt::Key_R, Qt::NoModifier);
        QApplication::sendEvent(fields[Frame16], &key);
        if (apply->isEnabled())
            return false;
        reset->click();
        if (!apply->isEnabled())
            return false;
        select(1);
        if (!leave->isVisible() || guard->isVisible())
            return false;
        select(3);
        QTimer::singleShot(0, this, [this] {
            if (editor)
                editor->accept();
        });
        add->click();
        if (names.size() != 1 || !gear[0]->isVisible())
            return false;
        select(4);
        if (frame->isVisible() || !fields[VolumeMute]->isVisible())
            return false;
        loadSettings();
        return names.isEmpty() && c.valid();
    }
};
int main(int argc, char **argv) {
    if (argc == 2 && QByteArray(argv[1]) == "--watch") {
        QCoreApplication watcher(argc, argv);
        return lifecycle::watch(watcher);
    }
    QApplication app(argc, argv);
    if (app.arguments().contains("--read-prefix")) {
        QFile f(lifecycle::prefixPath(app.arguments().last()) + "/user.reg");
        Config config;
        int n = f.open(QIODevice::ReadOnly) ? importKeys(f, "HyperGryph\\\\Arknights", config) : 0;
        printf("Imported %d/%d, skill=%s, retreat=%s, runner=%s\n", n, int(Outputs),
               qPrintable(label(config.out[Cast])), qPrintable(label(config.out[Withdraw])),
               qPrintable(lifecycle::protonLoader(lifecycle::prefixPath(app.arguments().last()))));
        return n == Outputs ? 0 : 1;
    }
    bool test = app.arguments().contains("--self-test");
    if (test) {
        if (QPixmap(":/afa/logo.png").isNull() || prefixPatch::digest(":/afa/afa-touch.bin") != prefixPatch::patched)
            return 1;
        QByteArray data = "[Software\\\\HyperGryph\\\\Arknights] 1\n\"KEYBOARD_SETTING_V2_h1\"=hex:";
        data +=
            QByteArray(
                "{\"map\":{\"pauseBattle\":{\"keyId\":\"alphaP\"},\"releaseSkill\":{\"keyId\":\"keyF2\"},"
                "\"retreatChar\":{\"keyId\":\"charLess\"}}}")
                .toHex(',');
        data.insert(data.lastIndexOf(',') + 1, "\\\n  ");
        QBuffer file(&data);
        Config c;
        if (!file.open(QIODevice::ReadOnly) || importKeys(file, "Hypergryph\\\\Arknights", c) != 3 ||
            c.out[Pause] != 'P' || c.out[Cast] != 113 || c.out[Withdraw] != 188)
            return 1;
        c.version = 2;
        c.interceptMouse = 1;
        c.server = 3;
        QByteArray previous((char *)&c, offsetof(Config, interceptMouse));
        if (readConfig(previous).interceptMouse || readConfig(previous).server != 3 ||
            readConfig(QByteArray((char *)&c, sizeof c)).interceptMouse)
            return 1;
        c.version = 1;
        c.keys[Custom + 11] = 'J';
        c.spots[11].x = 123456;
        c.rate = 5;
        QByteArray old((char *)&c, offsetof(Config, server));
        old.remove(offsetof(Config, keys) + ToggleKeys * sizeof(int), 4 * sizeof(int));
        auto migrated = readConfig(old);
        if (migrated.keys[Custom + 11] != 'J' || migrated.spots[11].x != 123456 ||
            migrated.out[Pause] != 'P' || migrated.rate != 5 || migrated.version != 3 ||
            migrated.keys[VolumeUp])
            return 1;
        QJsonArray streams;
        for (auto exe : {"Arknights.exe", "PlatformProcess.exe", "other.exe", "Arknights.exe"}) {
            int id = streams.size() + 1;
            streams.append(QJsonObject{{"index", id},
                                       {"mute", false},
                                       {"volume", QJsonObject{{"mono", QJsonObject{{"value", 32768}}}}},
                                       {"properties", QJsonObject{{"application.process.binary", exe},
                                                                  {"application.process.id", id}}}});
        }
        QQueue<QStringList> writes;
        GameAudio::changes(streams, 1, writes, [](int pid) { return pid != 4; });
        if (writes.size() != 4 || writes[0][2] != "60%" || writes[2][1] != "2")
            return 1;
        writes.clear();
        GameAudio::changes(streams, 0, writes, [](int pid) { return pid == 1; });
        if (writes.size() != 2 || writes[1][2] != "1")
            return 1;
    }
    bool integration = app.arguments().contains("--test-session");
    QLockFile lock(lifecycle::lockPath("panel"));
    if (!test && !integration && !lock.tryLock())
        return 0;
    Panel panel(test || integration);
    if (integration)
        return panel.integration() ? 0 : 1;
    if (app.arguments().contains("--game") && QSystemTrayIcon::isSystemTrayAvailable())
        panel.hide();
    else
        panel.show();
    if (test)
        return panel.checkUi(qEnvironmentVariable("AFA_PREVIEWS")) ? 0 : 1;
    return app.exec();
}
