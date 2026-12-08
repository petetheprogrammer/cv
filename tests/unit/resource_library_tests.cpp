#include "app/resource_library.h"
#include "titan/builtin_controller.h"
#include "cv/python_module.h"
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
    QByteArray controllerId;
    bool uriList{}, visual{};
    std::function<void()> onExecute;
protected:
    Qt::DropAction executeDrag(QDrag& drag, Qt::DropActions supported, Qt::DropAction defaultAction) override {
        ++executions;
        actions = supported;
        preferred = defaultAction;
        uriList = drag.mimeData() && drag.mimeData()->hasFormat("text/uri-list");
        urls = drag.mimeData()->urls();
        controllerId=drag.mimeData()->data(apollo::titan::builtinControllerMime);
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
          resources[0].headers == QStringList{"include/apollo_universal_receiver.gph"}, "aim mapping");
    check(resources[1].id == "green-meter" && resources[1].pythonFile == "green_meter.py" &&
          resources[1].headers == QStringList{"include/apollo_universal_receiver.gph"}, "meter mapping");
    check(resources[2].id == "fishing" && resources[2].pythonFile == "minecraft_fishing.py" &&
          resources[2].headers == QStringList{"include/apollo_universal_receiver.gph"}, "fishing mapping");
    check(resources[3].id == "auto-swing" && resources[3].pythonFile == "mlb_auto_swing.py" &&
          resources[3].headers == QStringList{"include/apollo_universal_receiver.gph"}, "swing mapping");

    for (const auto& resource : resources) {
        write(resource.pythonPath(), "# fixture script\n");
        check(resource.gpcAvailabilityError().isEmpty(), "embedded resource works without source folder");
        const auto controller=apollo::titan::controllerFromReference(resource.controllerReference());
        check(controller && controller->id=="universal" && controller->version==resource.receiverVersion,
              "resource maps to the exact compiled receiver/version");
        check(!QFileInfo::exists(QDir(root).filePath("gpc")), "no controller files are extracted");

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
        check(!dragButton.uriList && dragButton.urls.isEmpty() && dragButton.controllerId=="universal",
              "drag carries an opaque controller ID, no file URL or script bytes");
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
        // A neighboring source file is not a fallback for embedded content.
        write(QDir(resource.root).filePath("gpc/" + resource.gpcFile), "// altered neighboring source");
        press(dragButton);movePastThreshold(dragButton);release(dragButton);
        check(dragButton.executions==3 && dragButton.controllerId=="universal",
              "neighboring modified source cannot redirect the built-in controller");

    }

    {
        QTemporaryDir embedded;
        write(embedded.filePath("python-runtime/apollo_python.exe"),"inert fixture");
        write(embedded.filePath("compiled-python.json"),R"({"schema":2,"executable":{"file":"python-runtime/apollo_python.exe"},"modules":[{"file":"scripts/cv/aim_engine.py"}]})");
        apollo::app::ResourceLibrary builtins(nullptr,embedded.path());
        auto* use=builtins.findChild<QPushButton*>("resource_aim_use");
        check(use&&use->isEnabled(),"embedded script card is enabled without a loose script file");
        QString equipped;
        builtins.onUseScript=[&](const QString& path){equipped=path;builtins.setSelectedScript(path);};
        use->click();
        check(equipped==embedded.filePath("scripts/cv/aim_engine.py")&&use->text()=="Equipped","embedded script card equips logical identity");
    }
    apollo::app::ResourceLibrary library(nullptr, root);
    check(library.findChild<QLabel*>("resourceCatalogOrigin")->text().contains("INCLUDED"), "catalog honestly labeled");
    check(!library.findChild<QPushButton*>("resource_fishing_use") && !library.findChild<QPushButton*>("resource_fishing_install"),
          "legacy fishing receiver has no public catalog card");
    QString selected, installed;
    library.onUseScript = [&](const QString& path) { selected = path; library.setSelectedScript(path); };
    int installedSlot{};QString replacedTitle;
    library.onInstallGpc = [&](const QString& path,int slot,const QString& title) { installed=path;installedSlot=slot;replacedTitle=title; };
    auto* aim = library.findChild<QPushButton*>("resource_aim_use");
    check(aim && aim->isEnabled(), "aim selection offered");
    aim->click();
    check(selected == resources[0].pythonPath() && aim->text() == "Equipped" && !aim->isEnabled(),
          "one click equips exact Python path");
    auto* program=library.findChild<QPushButton*>("resource_green-meter_install");
    check(program && !program->isEnabled(),"unknown active slot cannot offer programming");
    program->click();check(installed.isEmpty(),"unknown active target starts no operation");
    library.setActiveTitanSlot(3,"Apollo Green Meter v1.00");
    check(program->isEnabled()&&program->text()=="Program slot 3"&&program->toolTip().contains("Replaces Apollo Green Meter v1.00"),"button names active destination and replacement");
    program->click();
    check(dynamic_cast<apollo::app::ResourceGpcButton*>(program) != nullptr,
        "resource card uses the tested drag button implementation");
    check(installed==resources[1].controllerReference()&&installedSlot==3&&replacedTitle=="Apollo Green Meter v1.00"&&library.lastStatus().contains("Preparing"),
          "click passes displayed active slot and existing title without claiming completion");
    library.setActiveTitanSlot(2,"Apollo Aim Engine v1.03");program->click();
    check(program->text()=="Program slot 2"&&installedSlot==2&&replacedTitle=="Apollo Aim Engine v1.03","active slot changes update both label and captured click target");
    library.setActiveTitanSlot(0,{});check(!program->isEnabled(),"lost active identity disables programming");
    library.setActiveTitanSlot(3,"Apollo Green Meter v1.00");
    library.setScriptSelectionAvailable(false, "Stop vision first.");
    auto* meter = library.findChild<QPushButton*>("resource_green-meter_use");
    check(meter && !meter->isEnabled() && meter->toolTip() == "Stop vision first.", "selection availability enforced");
    library.setTitanInstallAvailable(false, "Connect Titan first.");
    check(!program->isEnabled(), "install availability enforced");
    check(!library.findChild<QPushButton*>("resource_green-meter_download") && !library.findChild<QPushButton*>("resource_green-meter_open"), "source download and folder actions are absent");

    library.setStyleSheet(library.styleSheet() + " QPushButton { min-width: 110px; padding: 8px 16px; }");
    library.resize(380, 900);library.show();app.processEvents();
    auto* resourceScroll=library.findChild<QScrollArea*>("resourceLibraryScroll");
    check(resourceScroll->horizontalScrollBar()->maximum()==0,"narrow source-free library has no horizontal overflow");
    library.hide();

    check(QFile::remove(resources[1].pythonPath()), "remove Python fixture");
    library.setScriptSelectionAvailable(true);library.refreshResources();
    check(!library.findChild<QPushButton*>("resource_green-meter_use")->isEnabled(), "missing Python cannot be equipped");
    check(resources[1].gpcAvailabilityError().isEmpty(),"embedded receiver does not depend on Python source");
    auto invalid=resources[0];invalid.id="../unsafe";
    check(!invalid.gpcAvailabilityError().isEmpty() && invalid.controllerReference().isEmpty(),"unknown/traversal controller IDs rejected");
    invalid=resources[0];invalid.receiverVersion="99.99";
    check(!invalid.gpcAvailabilityError().isEmpty(),"catalog/embedded version mismatch fails closed");
    ObservedDragButton invalidButton(invalid);invalidButton.resize(260,44);
    press(invalidButton);movePastThreshold(invalidButton);release(invalidButton);
    check(invalidButton.executions==0 && !invalidButton.isEnabled(),"invalid embedded resource cannot start a drag");
    if(argc>1)for(const auto& resource:apollo::app::builtinResources(QString::fromLocal8Bit(argv[1])))
        check(resource.gpcAvailabilityError().isEmpty() && apollo::cv::pythonModuleFile(resource.pythonPath()),"real resource mapping remains available");
    std::cout << "Resource library checks passed\n";
}
