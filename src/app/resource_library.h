#pragma once

#include <QWidget>
#include <QPushButton>
#include <QPoint>
#include <QStringList>
#include <functional>
#include <vector>

class QLabel;
class QPushButton;
class QFrame;
class QDrag;
class QMouseEvent;

namespace apollo::app {

struct BuiltinResource {
    QString id;
    QString title;
    QString receiverVersion;
    QString description;
    QString badge;
    QString root;
    QString pythonFile;
    QString gpcFile;
    QStringList headers;
    QString receiverTitle;

    QString pythonPath() const;
    QString controllerReference() const;
    QString gpcAvailabilityError() const;
};

// Explicit roots are useful for isolated installations and tests. By default,
// prefer the application's bundled files, then a development ancestor.
std::vector<BuiltinResource> builtinResources(const QString& contentRoot = {});

// Built-in drags carry only an opaque controller ID, never a source/file URL.
class ResourceGpcButton : public QPushButton {
public:
    explicit ResourceGpcButton(BuiltinResource resource, QWidget* parent = nullptr);
    std::function<bool()> canBeginDrag;
    std::function<void()> onDragStarted;
    std::function<void(const QString&)> onDragStatus;
protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    // Focused tests replace only the native drag loop, inspecting its real
    // MIME payload/actions without invoking an OS drop or hardware operation.
    virtual Qt::DropAction executeDrag(QDrag& drag, Qt::DropActions supported, Qt::DropAction preferred);
private:
    BuiltinResource resource_;
    QPoint pressPosition_;
    bool mousePressed_{}, suppressRelease_{};
};

class ResourceLibrary final : public QWidget {
public:
    explicit ResourceLibrary(QWidget* parent = nullptr, const QString& contentRoot = {});

    std::function<void(const QString&)> onUseScript;
    std::function<void(const QString&,int,const QString&)> onInstallGpc;
    std::function<void()> onGpcDragStarted;

    void setSelectedScript(const QString& path);
    void setScriptSelectionAvailable(bool available, const QString& reason = {});
    void setTitanInstallAvailable(bool available, const QString& reason = {});
    void setActiveTitanSlot(int slot,const QString& installedTitle);
    void refreshResources();
    QString lastStatus() const;

private:
    struct Card {
        BuiltinResource resource;
        QFrame* frame{};
        QLabel* state{};
        QPushButton* use{};
        QPushButton* install{};
    };
    void updateCards();
    std::vector<Card> cards_;
    QString selectedScript_;
    QLabel* status_{};
    bool scriptAvailable_{true};
    bool titanAvailable_{true};
    QString scriptReason_;
    QString titanReason_;
    int activeTitanSlot_{};
    QString activeTitanTitle_;
};

} // namespace apollo::app
