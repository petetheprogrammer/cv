#pragma once
#include "titan/native_bridge.h"
#include <QWidget>
#include <QElapsedTimer>
#include <QDeadlineTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QTimer>
#include <functional>
#include <memory>
#include <vector>

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QMimeData;

namespace apollo::app {
class TitanSlotsWindow final : public QWidget {
public:
    explicit TitanSlotsWindow(QString dataDirectory, QWidget* parent=nullptr);
    ~TitanSlotsWindow() override;
    std::function<void()> onSuspendTitan;
    std::function<void()> onResumeTitan;
    std::function<void()> onReadSlots;
    std::function<bool(int)> onActivateSlot;
    void setNativeSlotStatus(const titan::NativeSlotStatus& status);
    void setActiveSlot(int number);
    [[nodiscard]] bool busy() const { return process_.state()!=QProcess::NotRunning || completionPending_ || autoInstallDrop_; }
    [[nodiscard]] bool requestClose();
    void importSource(const QString& path,int slot,bool autoInstallDrop=false);
    void programActiveSource(const QString& path,int slot,const QString& expectedTitle);
    // Start vision explicitly authorizes replacing internal slot 1. The fresh
    // importer inspection still binds replacement to the observed old contents.
    bool programStartupSource(const QString& path,const QString& expectedTitle);
    void cancelStartupProgram();
    std::optional<bool> startupProgramResult() const { return startupProgramResult_; }
    QString programmingDetail() const;
protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* object,QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
private:
    friend struct TitanSlotsWindowTestAccess;
    struct ProgrammerProcess;
    void refreshSlots();
    void program();
    void beginImport(const QString& path,int slot,bool automatic,bool activeRequest,const QString& expectedTitle,bool fixedSlot=false);
    void run(const QString& action);
    void complete(int code);
    void finishCompletion();
    void releaseTitan();
    void resumeInstalledScript(const titan::NativeSlotStatus& state);
    void suspendTitanFor(const QString& action);
    bool canProgramSelectedSlot() const;
    bool canReplaceSelectedSlot() const;
    bool reviewReplacement();
    bool replacementApproved() const;
    QJsonObject replacementToken() const;
    QString preparedTitle() const;
    QStringList programmingArguments() const;
    void pollProgrammerRelease();
    void readEvents();
    bool trackProgrammer(qint64 pid,const QString& path,const QString& creationTime);
    bool programmersReleased() const;
    void showProgrammer();
    void requestProgrammerClose();
    void updateActions();
    void renderSlots(const QJsonArray& values);
    QString droppedSource(const QMimeData* data) const;
    int dropRow(const QPointF& position,bool viewport) const;
    QString dropRejection(const QMimeData* data,int row,Qt::DropActions actions) const;
    void previewDrop(QDropEvent* event,bool viewport);
    void finishDropPreview(bool restoreSelection);
    void acceptDrop(QDropEvent* event,bool viewport);
    QJsonObject selectedSlot() const;
    QString dataDirectory_,resultPath_,action_,sourcePath_,preparedSource_,sourceHash_,packageHash_,bytecodeHash_,compilerHash_,programmerPath_;
    bool compiled_{},deviceSuspended_{},completionPending_{},completionReceived_{},uncertain_{},timedOut_{},programmingStarted_{},autoInstallDrop_{};
    // Internal test seam: offline workflow tests observe the next operation
    // without launching compiler/programmer processes or any hardware operation.
    std::function<void(const QString&)> operationOverride_;
    std::function<bool(const QJsonObject&)> replacementReviewOverride_;
    QJsonObject replacementApproval_;
    int activeProgramSlot_{};
    QString activeProgramTitle_;
    bool activeProgramInvalidated_{};
    bool fixedProgramRequest_{}, startupCancelled_{};
    std::optional<bool> startupProgramResult_;
    int reloadSlot_{};
    QString reloadTitle_;
    std::uint64_t reloadAfterReceivedNs_{};
    QDeadlineTimer reloadDeadline_;
    quint64 generation_{};
    int completionCode_{};
    QJsonObject completionResult_;
    std::vector<std::unique_ptr<ProgrammerProcess>> programmers_;
    int targetSlot_{1};
    QJsonArray slots_;
    titan::NativeSlotStatus nativeStatus_;
    bool nativeStatusInitialized_{},nativeReadPending_{};
    int activeSlot_{};
    bool dragPreview_{};
    int dragOriginalRow_{-1};
    QString dragOriginalStatus_;
    QProcess process_;
    QTimer deadline_;
    QTimer releasePoll_;
    QElapsedTimer slotsAge_;
    QByteArray standardOutput_;
    QLabel *status_{},*sourceLabel_{},*slotReadStatus_{};
    QTableWidget* table_{};
    QPlainTextEdit* diagnostics_{};
    QPushButton *refresh_{},*choose_{},*program_{},*showProgrammer_{},*details_{};
};
}
