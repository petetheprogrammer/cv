#include "app/resource_library.h"
#include "titan/builtin_controller.h"
#include "cv/python_module.h"

#include <QCoreApplication>
#include <QApplication>
#include <QDir>
#include <QDrag>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>

namespace apollo::app {
namespace {

// Keep resource actions inside narrow workspace panels.
class ActionFlow final : public QLayout {
public:
    ActionFlow() { setContentsMargins(0, 0, 0, 0); setSpacing(8); }
    ~ActionFlow() override {
        while (auto* item = takeAt(0)) delete item;
    }
    void addItem(QLayoutItem* item) override { items_.append(item); }
    int count() const override { return static_cast<int>(items_.size()); }
    QLayoutItem* itemAt(int index) const override { return items_.value(index, nullptr); }
    QLayoutItem* takeAt(int index) override {
        return index >= 0 && index < items_.size() ? items_.takeAt(index) : nullptr;
    }
    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange(QRect(0, 0, width, 0), false); }
    QSize sizeHint() const override { return minimumSize(); }
    QSize minimumSize() const override {
        QSize size;
        for (const auto* item : items_)
            if (!item->isEmpty()) size = size.expandedTo(item->minimumSize());
        return size;
    }
    void setGeometry(const QRect& rect) override {
        QLayout::setGeometry(rect);
        arrange(rect, true);
    }
private:
    int arrange(const QRect& rect, bool apply) const {
        int x = rect.x(), y = rect.y(), rowHeight = 0;
        for (auto* item : items_) {
            if (item->isEmpty()) continue;
            const auto size = item->sizeHint();
            if (rowHeight > 0 && x + size.width() > rect.right() + 1) {
                x = rect.x();
                y += rowHeight + spacing();
                rowHeight = 0;
            }
            if (apply) item->setGeometry(QRect(QPoint(x, y), size));
            x += size.width() + spacing();
            rowHeight = qMax(rowHeight, size.height());
        }
        return y + rowHeight - rect.y();
    }
    QList<QLayoutItem*> items_;
};

QString findRoot(const QString& specified) {
    if (!specified.isEmpty()) return QDir(specified).absolutePath();
    QDir candidate(QCoreApplication::applicationDirPath());
    for (int depth = 0; depth < 8; ++depth) {
        if (candidate.exists("scripts/cv"))
            return candidate.absolutePath();
        if (!candidate.cdUp()) break;
    }
    return QCoreApplication::applicationDirPath();
}

QString normalizedPath(const QString& path) {
    if (path.isEmpty()) return {};
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    QString result = canonical.isEmpty() ? info.absoluteFilePath() : canonical;
#ifdef Q_OS_WIN
    result = result.toCaseFolded();
#endif
    return QDir::cleanPath(result);
}

QLabel* label(const QString& text, const char* role, QWidget* parent = nullptr) {
    auto* result = new QLabel(text, parent);
    result->setTextFormat(Qt::PlainText);
    result->setProperty("role", role);
    result->setWordWrap(true);
    return result;
}


} // namespace

ResourceGpcButton::ResourceGpcButton(BuiltinResource resource, QWidget* parent)
    : QPushButton("Program active slot", parent), resource_(std::move(resource)) {
    setCursor(Qt::PointingHandCursor);
    setAccessibleName("Program " + resource_.title + " into the active Titan slot");
    setAccessibleDescription("Click or press Space to program the active Titan slot. Drag to choose another slot.");
}

void ResourceGpcButton::mousePressEvent(QMouseEvent* event) {
    mousePressed_ = event->button() == Qt::LeftButton && isEnabled() && hitButton(event->position().toPoint());
    suppressRelease_ = false;
    if (mousePressed_) pressPosition_ = event->position().toPoint();
    QPushButton::mousePressEvent(event);
}

void ResourceGpcButton::mouseMoveEvent(QMouseEvent* event) {
    if (!mousePressed_ || !(event->buttons() & Qt::LeftButton) ||
        (event->position().toPoint() - pressPosition_).manhattanLength() < QApplication::startDragDistance()) {
        QPushButton::mouseMoveEvent(event);
        return;
    }
    mousePressed_ = false;
    suppressRelease_ = true;
    setDown(false);
    event->accept();
    if (!isEnabled() || (canBeginDrag && !canBeginDrag())) {
        if (onDragStatus) onDragStatus("Titan setup is unavailable. Connect the Titan and wait for current programming to finish.");
        return;
    }
    const auto error = resource_.gpcAvailabilityError();
    if (!error.isEmpty()) {
        setEnabled(false);
        setToolTip(error);
        if (onDragStatus) onDragStatus("Cannot drag " + resource_.title + ": " + error);
        return;
    }
    auto* drag = new QDrag(this);
    drag->setObjectName("gpcDrag_" + resource_.id);
    auto* mime = new QMimeData;
    const auto controller=titan::controllerFromReference(resource_.controllerReference());
    if(!controller){delete mime;delete drag;return;}
    mime->setData(titan::builtinControllerMime, controller->id.toUtf8());
    drag->setMimeData(mime);
    const int width = qMax(220, fontMetrics().horizontalAdvance(resource_.title) + 32);
    QPixmap thumbnail(width, 60);
    thumbnail.fill(Qt::transparent);
    {
        QPainter painter(&thumbnail);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QColor("#81c9f3"));
        painter.setBrush(QColor("#223b4c"));
        painter.drawRoundedRect(thumbnail.rect().adjusted(1, 1, -1, -1), 8, 8);
        painter.setFont(font());
        painter.setPen(QColor("#edf1f4"));
        painter.drawText(thumbnail.rect().adjusted(14, 7, -14, -7), Qt::AlignVCenter | Qt::AlignLeft,
            resource_.title + "\nGPC · Titan Two");
    }
    drag->setPixmap(thumbnail);
    drag->setHotSpot(QPoint(16, 30));
    const QPointer<ResourceGpcButton> guard(this);
    if (onDragStatus) onDragStatus("Drop " + resource_.title + " onto a Titan memory slot.");
    if (!guard) return;
    if (onDragStarted) onDragStarted();
    if (!guard) return;
    if (!isEnabled() || (canBeginDrag && !canBeginDrag())) {
        drag->deleteLater();
        if (onDragStatus) onDragStatus("GPC drag cancelled because Titan setup became unavailable.");
        return;
    }
    const auto action = executeDrag(*drag, Qt::CopyAction, Qt::CopyAction);
    if (!guard) return;
    drag->deleteLater();
    setDown(false);
    if (onDragStatus) onDragStatus(action == Qt::CopyAction ?
        "GPC drop accepted. Check the selected memory slot for its next step." : "GPC drag cancelled.");
}

void ResourceGpcButton::mouseReleaseEvent(QMouseEvent* event) {
    mousePressed_ = false;
    if (event->button() == Qt::LeftButton && suppressRelease_) {
        suppressRelease_ = false;
        setDown(false);
        event->accept();
        return;
    }
    QPushButton::mouseReleaseEvent(event);
}

Qt::DropAction ResourceGpcButton::executeDrag(QDrag& drag, Qt::DropActions supported, Qt::DropAction preferred) {
    return drag.exec(supported, preferred);
}

QString BuiltinResource::pythonPath() const {
    const auto source=QDir(root).filePath("scripts/cv/" + pythonFile);
    const auto module=cv::pythonModulePath(source);return module.isEmpty()?source:module;
}

QString BuiltinResource::controllerReference() const {
    const auto controller=(id=="aim"||id=="green-meter"||id=="fishing"||id=="auto-swing")?titan::builtinController("universal"):std::nullopt;
    return controller ? controller->reference() : QString{};
}

QString BuiltinResource::gpcAvailabilityError() const {
    const auto controller=(id=="aim"||id=="green-meter"||id=="fishing"||id=="auto-swing")?titan::builtinController("universal"):std::nullopt;
    return controller && controller->version==receiverVersion ? QString{} :
        QString("The embedded controller is missing or its version is inconsistent. Repair Apollo.");
}

std::vector<BuiltinResource> builtinResources(const QString& contentRoot) {
    const auto root = findRoot(contentRoot);
    return {
        {"aim", "Aim Engine", "1.00",
         "Detect and track targets with your model. Tune aim assistance and optional R2 recoil resistance in script settings.",
         "AI", root, "aim_engine.py", "apollo_universal.gpc", {"include/apollo_universal_receiver.gph"}, "Apollo Universal"},
        {"green-meter", "Auto Green", "1.00",
         "Track the shooting meter and adjust Square release timing for your shots.",
         "GM", root, "green_meter.py", "apollo_universal.gpc", {"include/apollo_universal_receiver.gph"}, "Apollo Universal"},
        {"fishing", "Auto Fishing", "1.00",
         "Track the Minecraft bobber, detect a bite, and cast and reel through Titan Two.",
         "AF", root, "minecraft_fishing.py", "apollo_universal.gpc", {"include/apollo_universal_receiver.gph"}, "Apollo Universal"},
        {"auto-swing", "Auto Swing", "1.00",
         "Track the baseball, time swings, and optionally move the PCI in Zone hitting with manual stick override.",
         "AS", root, "mlb_auto_swing.py", "apollo_universal.gpc", {"include/apollo_universal_receiver.gph"}, "Apollo Universal"}
    };
}

ResourceLibrary::ResourceLibrary(QWidget* parent, const QString& contentRoot) : QWidget(parent) {
    setObjectName("resourceLibrary");
    setStyleSheet(R"(
        QWidget#resourceLibraryBody { background: #20262d; }
        QFrame[role='resourceCard'][selected='true'] { border: 1px solid #81c9f3; }
        QLabel[role='resourceBadge'] { background: #223b4c; color: #81c9f3; border-radius: 10px; font-weight: 700; font-size: 15px; }
        QLabel[role='resourceStatus'] { color: #b2bec9; font-size: 12px; }
        QFrame[selected='true'] QLabel[role='resourceStatus'] { color: #81c9f3; }
    )");
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(12);
    auto* heading = label("Resource library", "title");
    layout->addWidget(heading);
    layout->addWidget(label("Your Apollo scripts, ready to use.", "muted"));
    auto* available = label("INCLUDED WITH APOLLO", "caption");
    available->setObjectName("resourceCatalogOrigin");
    layout->addWidget(available);

    auto* scroll = new QScrollArea;
    scroll->setObjectName("resourceLibraryScroll");
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    auto* body = new QWidget;
    body->setObjectName("resourceLibraryBody");
    body->setAttribute(Qt::WA_StyledBackground);
    auto* rows = new QVBoxLayout(body);
    rows->setContentsMargins(0, 0, 8, 0);
    rows->setSpacing(12);
    for (auto resource : builtinResources(contentRoot)) {
        // Keep the receiver mapping for existing custom scripts.
        if (resource.id == "fishing") continue;
        const auto index = cards_.size();
        Card card;
        card.resource = std::move(resource);
        const auto prefix = "resource_" + card.resource.id;
        card.frame = new QFrame;
        card.frame->setObjectName(prefix);
        card.frame->setProperty("role", "resourceCard");
        auto* content = new QVBoxLayout(card.frame);
        content->setContentsMargins(18, 16, 18, 16);
        content->setSpacing(10);
        auto* top = new QHBoxLayout;
        auto* badge = label(card.resource.badge, "resourceBadge");
        badge->setAlignment(Qt::AlignCenter);
        badge->setFixedSize(46, 46);
        top->addWidget(badge);
        auto* names = new QVBoxLayout;
        names->setSpacing(3);
        names->addWidget(label(card.resource.title, "heading"));
        names->addWidget(label("Apollo  ·  Titan receiver v" + card.resource.receiverVersion, "caption"));
        top->addLayout(names, 1);
        card.state = label("Ready", "resourceStatus");
        card.state->setObjectName(prefix + "_status");
        top->addWidget(card.state);
        content->addLayout(top);
        content->addWidget(label(card.resource.description, "muted"));

        auto* actions = new ActionFlow;
        card.use = new QPushButton("Use script");
        card.use->setObjectName(prefix + "_use");
        card.use->setProperty("role", "primary");
        card.use->setToolTip("Equip the Python vision script. Your model and settings are kept.");
        auto* install = new ResourceGpcButton(card.resource);
        card.install = install;
        card.install->setObjectName(prefix + "_install");
        card.install->setProperty("role", "secondary");
        card.install->setToolTip("Install the embedded compiled receiver into the Titan's active memory slot. Source is not exported.");
        install->canBeginDrag = [this] { return titanAvailable_; };
        install->onDragStarted = [this] { if (onGpcDragStarted) onGpcDragStarted(); };
        install->onDragStatus = [this](const QString& message) { status_->setText(message); };
        actions->addWidget(card.use);
        actions->addWidget(card.install);
        content->addLayout(actions);
        connect(card.use, &QPushButton::clicked, this, [this, index] {
            if (onUseScript) onUseScript(cards_[index].resource.pythonPath());
            else status_->setText("Script selection is not available yet.");
        });
        connect(card.install, &QPushButton::clicked, this, [this, index] {
            const auto error = cards_[index].resource.gpcAvailabilityError();
            if (!titanAvailable_ || activeTitanSlot_==0 || !error.isEmpty()) {
                status_->setText(!error.isEmpty() ? error : !titanAvailable_?titanReason_:"Connect Titan and select an active memory slot first.");
                updateCards();
                return;
            }
            if (onInstallGpc) {
                const int slot=activeTitanSlot_;const auto title=activeTitanTitle_;
                status_->setText(QString("Preparing %1 for Titan slot %2. Follow installation progress in Memory slots.").arg(cards_[index].resource.title).arg(slot));
                onInstallGpc(cards_[index].resource.controllerReference(),slot,title);
            }
            else status_->setText("Titan installation is not available yet.");
        });
        rows->addWidget(card.frame);
        cards_.push_back(std::move(card));
    }
    rows->addStretch(1);
    scroll->setWidget(body);
    layout->addWidget(scroll, 1);
    status_ = label("Use script equips Python vision. Program slot replaces the receiver in the Titan's currently active slot.", "muted");
    status_->setObjectName("resourceLibraryStatus");
    status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(status_);
    updateCards();
}

void ResourceLibrary::setSelectedScript(const QString& path) {
    const auto selected = normalizedPath(path);
    if (selectedScript_ == selected) return;
    selectedScript_ = selected;
    updateCards();
}

void ResourceLibrary::setScriptSelectionAvailable(bool available, const QString& reason) {
    if (scriptAvailable_ == available && scriptReason_ == reason) return;
    scriptAvailable_ = available;
    scriptReason_ = reason;
    updateCards();
}

void ResourceLibrary::setTitanInstallAvailable(bool available, const QString& reason) {
    if (titanAvailable_ == available && titanReason_ == reason) return;
    titanAvailable_ = available;
    titanReason_ = reason;
    updateCards();
}

void ResourceLibrary::refreshResources() { updateCards(); }
void ResourceLibrary::setActiveTitanSlot(int slot,const QString& installedTitle) {
    if(slot<1||slot>9)slot=0;
    const auto title=slot?installedTitle:QString{};
    if(activeTitanSlot_==slot&&activeTitanTitle_==title)return;
    activeTitanSlot_=slot;activeTitanTitle_=title;updateCards();
}

QString ResourceLibrary::lastStatus() const { return status_->text(); }

void ResourceLibrary::updateCards() {
    for (auto& card : cards_) {
        const bool scriptExists = cv::pythonModuleFile(card.resource.pythonPath());
        const QString gpcError = card.resource.gpcAvailabilityError();
        const bool selected = scriptExists && normalizedPath(card.resource.pythonPath()) == selectedScript_;
        if (!card.frame->property("selected").isValid() || card.frame->property("selected").toBool() != selected) {
            card.frame->setProperty("selected", selected);
            card.frame->style()->unpolish(card.frame);
            card.frame->style()->polish(card.frame);
        }
        card.use->setText(selected ? "Equipped" : "Use script");
        card.use->setEnabled(scriptExists && scriptAvailable_ && !selected);
        card.use->setToolTip(!scriptExists ? "Python script is missing from the Apollo installation." :
            !scriptAvailable_ ? scriptReason_ : selected ? "This Python script is already equipped." :
            "Equip the Python vision script. Your model and settings are kept.");
        card.install->setText(activeTitanSlot_?QString("Program slot %1").arg(activeTitanSlot_):"Program active slot");
        card.install->setAccessibleName(activeTitanSlot_?QString("Program %1 into active Titan slot %2").arg(card.resource.title).arg(activeTitanSlot_):"Program active Titan slot");
        card.install->setEnabled(gpcError.isEmpty() && titanAvailable_ && activeTitanSlot_!=0);
        card.install->setToolTip(!gpcError.isEmpty() ? gpcError : !titanAvailable_ ? titanReason_ :
            !activeTitanSlot_?"Connect Titan and select an active memory slot first.":
            QString("Program %1 into active slot %2. %3 Drag to a memory-slot row to choose a different destination.")
                .arg(card.resource.title).arg(activeTitanSlot_).arg(activeTitanTitle_.isEmpty()?QString("This slot is empty."):QString("Replaces %1.").arg(activeTitanTitle_)));
        card.state->setText(selected ? "Equipped" : scriptExists && gpcError.isEmpty() ? "Ready" : "Files missing");
        card.state->setToolTip(!scriptExists ? "Python script is missing from the Apollo installation." : gpcError);
    }
}


} // namespace apollo::app
