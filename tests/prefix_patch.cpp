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
        assert(QFile::link(original.dll, dir + "/user32.dll"));
        assert(QFile::link(original.dir + "/win32u.dll", dir + "/win32u.dll"));
        return Patch(path);
    };
    auto a = makePrefix("game"), b = makePrefix("other");
    auto checkOther = [&] {
        assert(b.state() == Ready && QFileInfo(b.dll).isSymLink());
        assert(!QFileInfo(b.backup).exists() && original.state() == Ready);
    };
    for (int i = 0; i < 2; i++) {
        assert(a.change(Ready).isEmpty());
        assert(a.state() == Installed && !QFileInfo(a.dll).isSymLink());
        assert(QFileInfo(a.backup).isSymLink());
        assert(!a.change(Ready).isEmpty());
        checkOther();
        assert(a.change(Installed).isEmpty());
        assert(QFileInfo(a.dll).symLinkTarget() == original.dll && a.state() == Ready);
        checkOther();
    }
    assert(QFile(a.backup).open(QIODevice::WriteOnly));
    assert(a.state() == Conflict && !a.change(Ready).isEmpty());
    checkOther();
    auto alias = temp.filePath("alias");
    assert(QDir().mkpath(alias) && QFile(alias + "/system.reg").open(QIODevice::WriteOnly));
    assert(QFile::link(b.prefix + "/drive_c", alias + "/drive_c"));
    assert(Patch(alias).state() == Unsupported);
    checkOther();
}
