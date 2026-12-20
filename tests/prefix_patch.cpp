#include "prefix_patch.hpp"
#include <cassert>
using namespace prefixPatch;

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    assert(argc == 2);
    Patch original(app.arguments()[1]);
    assert(original.state() == Ready);
    QTemporaryDir temp;
    assert(temp.isValid());
    auto makePrefix = [&](QString name) {
        auto path = temp.filePath(name);
        QString dir = path + "/drive_c/windows/system32";
        assert(QDir().mkpath(dir));
        assert(QFile(path + "/system.reg").open(QIODevice::WriteOnly));
        QFile reg(path + "/user.reg");
        assert(reg.open(QIODevice::WriteOnly));
        reg.write("WINE REGISTRY Version 2\n\n[Other] 1\n\"user32\"=\"builtin\"\n");
        assert(QFile::link(original.dll, dir + "/user32.dll"));
        assert(QFile::link(original.dir + "/win32u.dll", dir + "/win32u.dll"));
        return Patch(path);
    };
    auto a = makePrefix("game"), b = makePrefix("other");
    const auto registryHash = digest(a.registry);
    auto checkOther = [&] {
        assert(b.state() == Ready && QFileInfo(b.dll).isSymLink());
        assert(!QFileInfo(b.backup).exists() && original.state() == Ready);
    };
    for (int i = 0; i < 2; i++) {
        assert(Overrides(a.registry).present == 0);
        assert(a.change(Ready).isEmpty());
        assert(Overrides(a.registry).present == 3);
        assert(a.state() == Installed && !QFileInfo(a.dll).isSymLink());
        QFile reg(a.registry);
        assert(reg.open(QIODevice::ReadOnly));
        auto bytes = reg.readAll();
        reg.close();
        QRegularExpression stamp(R"(\] [0-9]+\n)");
        assert(QString::fromUtf8(bytes).count(stamp) == 4);
        if (!i) {
            auto old = QString::fromUtf8(bytes).replace(
                QRegularExpression(R"(DllOverrides\] [0-9]+\n)"), "DllOverrides]\n").toUtf8();
            assert(reg.open(QIODevice::WriteOnly) && reg.write(old) == old.size());
            reg.close();
            assert(a.state() == Repair && a.change(Repair).isEmpty());
            assert(a.state() == Installed && digest(a.dll) == localDll);
            assert(reg.open(QIODevice::ReadOnly));
            assert(QString::fromUtf8(reg.readAll()).count(stamp) == 4);
            reg.close();
        }
        assert(QFileInfo(a.backup).isSymLink());
        assert(!a.change(Ready).isEmpty());
        checkOther();
        assert(a.change(Installed).isEmpty());
        assert(digest(a.registry) == registryHash);
        assert(Overrides(a.registry).present == 0);
        assert(QFileInfo(a.dll).symLinkTarget() == original.dll && a.state() == Ready);
        checkOther();
    }
    assert(QFile::rename(a.dll, a.backup));
    assert(QFile::copy(app.applicationDirPath() + "/afa-touch.bin", a.dll));
    assert(a.state() == Legacy && a.change(Legacy).isEmpty());
    assert(a.state() == Installed && Overrides(a.registry).present == 3);
    assert(a.change(Installed).isEmpty() && a.state() == Ready);
    assert(QFile(a.backup).open(QIODevice::WriteOnly));
    assert(a.state() == Conflict && !a.change(Ready).isEmpty());
    checkOther();
    auto alias = temp.filePath("alias");
    assert(QDir().mkpath(alias) && QFile(alias + "/system.reg").open(QIODevice::WriteOnly));
    assert(QFile::link(b.prefix + "/drive_c", alias + "/drive_c"));
    assert(Patch(alias).state() == Unsupported);
    checkOther();
}
