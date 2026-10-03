#include "app/resource_library.h"
#include <QApplication>
#include <QDir>
#include <QDrag>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QUrl>
#include <cstdlib>
#include <iostream>

namespace {
void check(bool value, const char* message) {
    if (!value) { std::cerr << message << '\n'; std::exit(1); }
}
void write(const QString& path, const QByteArray& contents) {
    check(QDir().mkpath(QFileInfo(path).absolutePath()), "create fixture parent");
    QFile file(path);
    check(file.open(QIODevice::WriteOnly), "open fixture");
    check(file.write(contents) == contents.size(), "write fixture");
}
QByteArray read(const QString& path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "open exported file");
    return file.readAll();
}
class ObservedDragButton final : public apollo::app::ResourceGpcButton {
public:
    using ResourceGpcButton::ResourceGpcButton;
    int executions{};
    Qt::DropAction result{Qt::IgnoreAction};
    Qt::DropActions actions{};
    Qt::DropAction preferred{Qt::IgnoreAction};
    QList<QUrl> urls;
    QString dragName;
    bool uriList{}, visual{};
    std::function<void()> onExecute;
protected:
    Qt::DropAction executeDrag(QDrag& drag, Qt::DropActions supported, Qt::DropAction defaultAction) override {
        ++executions;
        actions = supported;
        preferred = defaultAction;
        uriList = drag.mimeData() && drag.mimeData()->hasFormat("text/uri-list");
        urls = drag.mimeData()->urls();
        dragName = drag.objectName();
        visual = !drag.pixmap().isNull();
        if (onExecute) onExecute();
        return result;
    }
};
void mouse(QWidget& widget, QEvent::Type type, QPoint position, Qt::MouseButton button, Qt::MouseButtons buttons) {
    QMouseEvent event(type, QPointF(position), QPointF(widget.mapToGlobal(position)), button, buttons, Qt::NoModifier);
    QApplication::sendEvent(&widget, &event);
}
void press(QWidget& widget) { mouse(widget, QEvent::MouseButtonPress, {12, 12}, Qt::LeftButton, Qt::LeftButton); }
void movePastThreshold(QWidget& widget) {
    mouse(widget, QEvent::MouseMove, {12 + QApplication::startDragDistance(), 12}, Qt::NoButton, Qt::LeftButton);
}
void release(QWidget& widget) { mouse(widget, QEvent::MouseButtonRelease, {12, 12}, Qt::LeftButton, Qt::NoButton); }
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QTemporaryDir temp;
    check(temp.isValid(), "temporary root available");
    const auto root = temp.path() + "/installation";
    const auto destination = temp.path() + "/Downloads/Apollo Scripts";
    const auto resources = apollo::app::builtinResources(root);
    check(resources.size() == 4, "four built-in resources");
    check(resources[0].id == "aim" && resources[0].pythonFile == "aim_engine.py" &&
          resources[0].headers == QStringList{"include/apollo_aim_receiver.gph"}, "aim mapping");
    check(resources[1].id == "green-meter" && resources[1].pythonFile == "green_meter.py" &&
          resources[1].headers == QStringList{"include/apollo_meter_receiver.gph"}, "meter mapping");
    check(resources[2].id == "fishing" && resources[2].pythonFile == "minecraft_fishing.py" &&
          resources[2].headers == QStringList{"include/apollo_fishing_receiver.gph"}, "fishing mapping");
    check(resources[3].id == "auto-swing" && resources[3].pythonFile == "mlb_auto_swing.py" &&
          resources[3].headers == QStringList{"include/apollo_swing_receiver.gph"}, "swing mapping");

    for (const auto& resource : resources) {
        write(resource.pythonPath(), "# fixture script\n");
        write(resource.gpcPath(), "#include <ps4.gph>\n#include \"" + resource.headers.front().toUtf8() + "\"\n");
        for (const auto& header : resource.headers)
            write(QDir(root).filePath("gpc/" + header), ("// " + resource.id + " receiver\n").toUtf8());
        check(resource.gpcAvailabilityError().isEmpty(), "complete resource available");
        QString error;
        const auto exported = apollo::app::exportGpcBundle(resource, destination, &error);
        check(!exported.isEmpty() && error.isEmpty(), "bundle export succeeds");
        check(read(QDir(exported).filePath(resource.gpcFile)) == read(resource.gpcPath()), "entrypoint byte exact");
        for (const auto& header : resource.headers)
            check(read(QDir(exported).filePath(header)) == read(QDir(root).filePath("gpc/" + header)),
                  "correct include path and content retained");
        const auto manifest = QJsonDocument::fromJson(read(exported + "/resource.json")).object();
        check(manifest["id"].toString() == resource.id && manifest["origin"].toString() == "bundled",
              "bundle provenance identifies local resource");
        check(read(exported + "/README.txt").contains("ps4.gph"), "standard compiler header requirement explained");
        write(QDir(exported).filePath(resource.gpcFile), "// personal edits\n");
        const auto second = apollo::app::exportGpcBundle(resource, destination, &error);
        check(!second.isEmpty() && second != exported, "repeated exports get another folder");
        check(read(QDir(exported).filePath(resource.gpcFile)) == "// personal edits\n", "user edits preserved");
    }

    // Drive the same mouse event path used by production buttons, replacing
    // only QDrag's native execution loop. No OS drop or slot write occurs.
    for (const auto& resource : resources) {
        ObservedDragButton dragButton(resource);
        dragButton.resize(260, 44);
        int clicks{};
        QStringList order;
        bool available = true;
        dragButton.canBeginDrag = [&] { return available; };
        dragButton.onDragStarted = [&] { order.append("reveal"); };
        dragButton.onExecute = [&] { order.append("execute"); };
        QObject::connect(&dragButton, &QPushButton::clicked, [&] { ++clicks; });
        press(dragButton);
        mouse(dragButton, QEvent::MouseMove, {12 + QApplication::startDragDistance() - 1, 12}, Qt::NoButton, Qt::LeftButton);
        check(dragButton.executions == 0, "movement below platform threshold does not drag");
        release(dragButton);
        check(clicks == 1, "short gesture remains accessible click fallback");
        press(dragButton);
        movePastThreshold(dragButton);
        check(dragButton.executions == 1 && order == QStringList{"reveal", "execute"}, "dock reveal immediately precedes actual drag execution");
        check(dragButton.uriList && dragButton.urls.size() == 1 && dragButton.urls[0].isLocalFile() &&
            dragButton.urls[0].toLocalFile() == QFileInfo(resource.gpcPath()).absoluteFilePath(), "drag carries one real absolute GPC file URI");
        check(dragButton.actions == Qt::CopyAction && dragButton.preferred == Qt::CopyAction, "only copy drops permitted");
        check(dragButton.visual && dragButton.dragName == "gpcDrag_" + resource.id, "resource drag has named visual feedback");
        release(dragButton);
        check(clicks == 1, "cancelled drag cannot fall through to installation click");
        press(dragButton);
        dragButton.result = Qt::CopyAction;
        movePastThreshold(dragButton);
        release(dragButton);
        check(dragButton.executions == 2 && clicks == 1, "accepted drop also suppresses button click on release");
        QKeyEvent spaceDown(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
        QKeyEvent spaceUp(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
        QApplication::sendEvent(&dragButton, &spaceDown);
        QApplication::sendEvent(&dragButton, &spaceUp);
        check(clicks == 2 && dragButton.executions == 2, "keyboard fallback remains available after drag");
        press(dragButton);
        available = false;
        movePastThreshold(dragButton);
        release(dragButton);
        check(dragButton.executions == 2 && clicks == 2, "busy or disconnected transition blocks drag and fallback click");
        available = true;
        dragButton.setEnabled(false);
        press(dragButton);
        movePastThreshold(dragButton);
        release(dragButton);
        check(dragButton.executions == 2 && clicks == 2, "disabled button cannot drag");
        dragButton.setEnabled(true);
        const auto header = QDir(resource.root).filePath("gpc/" + resource.headers.front());
        const auto headerBytes = read(header);
        press(dragButton);
        check(QFile::remove(header), "remove header after button press");
        movePastThreshold(dragButton);
        release(dragButton);
        check(dragButton.executions == 2 && clicks == 2 && !dragButton.isEnabled(), "missing include rechecked when drag actually starts");
        write(header, headerBytes);
    }

    apollo::app::ResourceLibrary library(nullptr, root);
    check(library.findChild<QLabel*>("resourceCatalogOrigin")->text().contains("INCLUDED"), "catalog honestly labeled");
    QString selected, installed;
    library.onUseScript = [&](const QString& path) { selected = path; library.setSelectedScript(path); };
    int installedSlot{};QString replacedTitle;
    library.onInstallGpc = [&](const QString& path,int slot,const QString& title) { installed=path;installedSlot=slot;replacedTitle=title; };
    auto* aim = library.findChild<QPushButton*>("resource_aim_use");
    check(aim && aim->isEnabled(), "aim selection offered");
    aim->click();
    check(selected == resources[0].pythonPath() && aim->text() == "Equipped" && !aim->isEnabled(),
          "one click equips exact Python path");
    auto* program=library.findChild<QPushButton*>("resource_fishing_install");
    check(!program->isEnabled(),"unknown active slot cannot offer programming");
    program->click();check(installed.isEmpty(),"unknown active target starts no operation");
    library.setActiveTitanSlot(3,"Apollo Green Meter v1.00");
    check(program->isEnabled()&&program->text()=="Program slot 3"&&program->toolTip().contains("Replaces Apollo Green Meter v1.00"),"button names active destination and replacement");
    program->click();
    check(dynamic_cast<apollo::app::ResourceGpcButton*>(library.findChild<QPushButton*>("resource_fishing_install")) != nullptr,
        "resource card uses the tested drag button implementation");
    check(installed==resources[2].gpcPath()&&installedSlot==3&&replacedTitle=="Apollo Green Meter v1.00"&&library.lastStatus().contains("Preparing"),
          "click passes displayed active slot and existing title without claiming completion");
    library.setActiveTitanSlot(2,"Apollo Aim Engine v1.03");program->click();
    check(program->text()=="Program slot 2"&&installedSlot==2&&replacedTitle=="Apollo Aim Engine v1.03","active slot changes update both label and captured click target");
    library.setActiveTitanSlot(0,{});check(!program->isEnabled(),"lost active identity disables programming");
    library.setActiveTitanSlot(3,"Apollo Green Meter v1.00");
    library.setScriptSelectionAvailable(false, "Stop vision first.");
    auto* fishing = library.findChild<QPushButton*>("resource_fishing_use");
    check(!fishing->isEnabled() && fishing->toolTip() == "Stop vision first.", "selection availability enforced");
    library.setTitanInstallAvailable(false, "Connect Titan first.");
    check(!library.findChild<QPushButton*>("resource_fishing_install")->isEnabled(), "install availability enforced");
    check(library.findChild<QPushButton*>("resource_fishing_download")->isEnabled(), "offline GPC copy remains available");

    // Match a narrow center panel with all four actions exposed after export.
    // The Open folder action must wrap, rather than introducing side scrolling.
    library.setStyleSheet(library.styleSheet() + " QPushButton { min-width: 110px; padding: 8px 16px; }");
    auto* openFolder = library.findChild<QPushButton*>("resource_aim_open");
    openFolder->show();
    library.resize(580, 900);
    library.show();
    app.processEvents();
    auto* resourceScroll = library.findChild<QScrollArea*>("resourceLibraryScroll");
    check(resourceScroll->horizontalScrollBar()->maximum() == 0, "narrow library has no horizontal overflow");
    check(openFolder->geometry().top() > aim->geometry().top(), "fourth action wraps onto another row");
    const auto openRight = openFolder->mapTo(resourceScroll->viewport(), QPoint(openFolder->width(), 0)).x();
    check(openRight <= resourceScroll->viewport()->width(), "Open folder remains inside viewport");
    library.hide();

    // Missing own headers must fail before a partial package is presented.
    const auto missingHeader = QDir(root).filePath("gpc/" + resources[2].headers.front());
    check(QFile::remove(missingHeader), "remove header fixture");
    const auto before = QDir(destination).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    QString error;
    check(apollo::app::exportGpcBundle(resources[2], destination, &error).isEmpty() &&
          error.contains(resources[2].headers.front()), "missing include prevents export with actionable error");
    check(QDir(destination).entryList(QDir::Dirs | QDir::NoDotAndDotDot) == before, "no incomplete export folder created");
    library.refreshResources();
    check(!library.findChild<QPushButton*>("resource_fishing_download")->isEnabled(), "missing files reflected in card");
    check(QFile::remove(resources[1].pythonPath()), "remove Python fixture");
    library.setScriptSelectionAvailable(true);
    library.refreshResources();
    check(!library.findChild<QPushButton*>("resource_green-meter_use")->isEnabled(), "missing Python cannot be equipped");
    check(library.findChild<QPushButton*>("resource_green-meter_download")->isEnabled(), "Python not required for independent GPC export");

    write(temp.path() + "/not-a-folder", "blocked\n");
    check(apollo::app::exportGpcBundle(resources[0], temp.path() + "/not-a-folder", &error).isEmpty() &&
          !error.isEmpty(), "unwritable destination reports failure");
    auto invalid = resources[0];
    invalid.headers = {"../../private.gph"};
    check(apollo::app::exportGpcBundle(invalid, destination, &error).isEmpty(), "invalid relative include rejected");
    invalid = resources[0];
    invalid.id = "../unsafe";
    check(apollo::app::exportGpcBundle(invalid, destination, &error).isEmpty(), "invalid bundle directory rejected");

    if (argc > 1) {
        for (const auto& resource : apollo::app::builtinResources(QString::fromLocal8Bit(argv[1]))) {
            check(resource.gpcAvailabilityError().isEmpty() && QFileInfo::exists(resource.pythonPath()),
                  "real source distribution includes required files");
            const auto metadata=QRegularExpression("#pragma\\s+METAINFO\\s*\\(\\s*\"([^\"]+)\"\\s*,\\s*(\\d+)\\s*,\\s*(\\d+)")
                .match(QString::fromUtf8(read(resource.gpcPath())));
            const auto version=resource.receiverVersion.split('.');
            check(metadata.hasMatch() && metadata.captured(1)==resource.receiverTitle &&
                metadata.captured(2).toInt()==version.value(0).toInt() && metadata.captured(3).toInt()==version.value(1).toInt(),
                "startup receiver identity matches the bundled GPC metadata");
            for (const auto& header : resource.headers)
                check(read(resource.gpcPath()).contains(header.toUtf8()), "source GPC uses mapped include");
        }
    }
    std::cout << "Resource library checks passed\n";
}
