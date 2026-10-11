#include "remote/control.h"
#include "remote/credential_store.h"
#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>
#include <memory>
using namespace apollo::remote;
namespace {
QString root() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)+"/ApolloNativeRemotePlay"; }
class ConnectionDialog final : public QDialog {
public:
    explicit ConnectionDialog(QUuid recordId,bool testOnce=false,bool checkDatagram=false,bool checkStream=false,bool manual=false) : recordId_(recordId),checkDatagram_(checkDatagram),checkStream_(checkStream),manual_(manual) {
        setWindowTitle("Apollo · PS5 connection test"); setMinimumWidth(550);
        auto* layout=new QVBoxLayout(this);
        auto* title=new QLabel("Test Apollo's PS5 connection");
        title->setStyleSheet("font-size: 20px; font-weight: 600;"); layout->addWidget(title);
        auto* description=new QLabel("Your pairing is saved. Keep the PS5 awake and close Sony Remote Play and Chiaki sessions. This test opens Apollo's encrypted control channel, checks it briefly, then disconnects. It does not send controller inputs, audio or microphone data.");
        description->setWordWrap(true); layout->addWidget(description);
        if(checkDatagram_) description->setText("This test checks the saved pairing, encrypted control connection and UDP controller-transport handshake, then disconnects. Keep the PS5 awake with other Remote Play sessions closed. It sends no controller inputs, audio or microphone data.");
        if(checkStream_) description->setText("This test authenticates Apollo's PS5 stream, checks acknowledgments and disconnects. Keep the PS5 awake with other Remote Play sessions closed. Video and audio are discarded. It sends no controller inputs or microphone data.");
        if(manual_) {
            setWindowTitle("Apollo · PS5 manual controller test");title->setText("Try your USB controller through Apollo");
            description->setText("Connect one standard DualSense directly to this PC by USB. Keep the PS5 at its home screen and close other Remote Play sessions. Start the test, release all controls once, then try D-pad left/right. Sticks, buttons and triggers are forwarded; scripts, motion and touch gestures are off. Watch your TV or capture card. The test stops after two minutes.");
        }
        status_=new QLabel(recordId_.isNull()?"No pairing selected.":"Ready. Select Test connection when the PS5 is available.");
        status_->setTextFormat(Qt::PlainText); status_->setWordWrap(true); layout->addWidget(status_);
        start_=new QPushButton("Test connection"); start_->setEnabled(!recordId_.isNull()); layout->addWidget(start_);
        if(manual_) start_->setText("Start manual controller test");
        close_=new QPushButton("Close"); layout->addWidget(close_);
        connect(start_,&QPushButton::clicked,this,[this]{ start(); });
        connect(close_,&QPushButton::clicked,this,[this]{ if(running_) { cancel_->store(true); status_->setText("Disconnecting..."); } else close(); });
        connect(&watcher_,&QFutureWatcher<ControlProbeResult>::finished,this,[this]{
            const auto result=watcher_.result(); running_=false; start_->setEnabled(true); close_->setText("Close");
            status_->setText(result.accepted ? (manual_ ?
                QString("Manual controller session closed. Read %1 USB reports. Confirm whether the D-pad moved the PS5 home screen; network success alone does not verify button mapping.").arg(result.usbReports) : result.streamAccepted ?
                "PS5 stream authentication passed, with verified keys, stream description and acknowledgments. Disconnected. No controller inputs were sent. Physical controller and script output still need implementation and testing." : result.datagramCookieExchanged ?
                "PS5 control connection and UDP handshake passed. Disconnected. Streaming authentication and controller output still need live verification." :
                QString("PS5 control connection passed. Received %1 heartbeat(s). Disconnected. Controller streaming and script output are still being implemented.").arg(result.heartbeats)) : result.error);
            saveStatus(result,false); if(closeRequested_) close();
        });
        // Explicit local test-harness option; one attempt, never a reconnect loop.
        if(testOnce && !recordId_.isNull()) QTimer::singleShot(0,this,[this]{start();});
    }
protected:
    void closeEvent(QCloseEvent* event) override {
        if(!running_) { event->accept(); return; }
        cancel_->store(true); closeRequested_=true; event->ignore();
    }
private:
    void saveStatus(const ControlProbeResult& result, bool running) {
        if(!QDir().mkpath(root())) return;
        QSaveFile file(root()+"/connection-test-status.json");
        if(!file.open(QIODevice::WriteOnly)) return;
        const auto bytes=QJsonDocument(QJsonObject{{"running",running},{"controlAccepted",result.accepted},
            {"controllerOutputAvailable",false},{"heartbeats",result.heartbeats},{"messages",result.messages},
            {"datagramCookieExchanged",result.datagramCookieExchanged},
            {"streamKeysVerified",result.streamKeysVerified},{"streamInfoAccepted",result.streamInfoAccepted},{"streamAccepted",result.streamAccepted},
            {"authenticatedDatagrams",static_cast<qint64>(result.authenticatedDatagrams)},
            {"authenticatedAcknowledgments",static_cast<qint64>(result.authenticatedAcknowledgments)},
            {"manualControllerSession",result.manualControllerSession},{"usbReports",static_cast<qint64>(result.usbReports)},
            {"status",result.error},{"checkedAt",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}}).toJson();
        if(file.write(bytes)==bytes.size()) file.commit();
    }
    void start() {
        running_=true; start_->setEnabled(false); close_->setText("Cancel test");
        if(manual_) close_->setText("Stop test");
        cancel_=std::make_shared<std::atomic_bool>(false);
        saveStatus({},true); status_->setText("Opening your saved pairing...");
        const auto cancel=cancel_; const auto id=recordId_; const auto directory=root()+"/pairings";
        const bool checkDatagram=checkDatagram_,checkStream=checkStream_,manual=manual_;
        watcher_.setFuture(QtConcurrent::run([this,cancel,id,directory,checkDatagram,checkStream,manual]{
            ControlProbeResult result; QByteArray record;
            if(!CredentialStore(directory).load(id,record,result.error)) return result;
            const auto credentials=decodeCredentials(record); record.fill('\0'); record.clear();
            if(!credentials) { result.error="The saved pairing is not a supported PS5 record."; return result; }
            return probeControl(*credentials,*cancel,[this](const QString& text){
                QMetaObject::invokeMethod(this,[this,text]{status_->setText(text);},Qt::QueuedConnection);
            },checkDatagram,checkStream,manual);
        }));
    }
    QUuid recordId_;
    QLabel* status_{}; QPushButton *start_{},*close_{};
    QFutureWatcher<ControlProbeResult> watcher_;
    std::shared_ptr<std::atomic_bool> cancel_;
    bool running_{},closeRequested_{};
    bool checkDatagram_{},checkStream_{},manual_{};
};
}
int main(int argc,char** argv) {
    QApplication app(argc,argv);
    QCoreApplication::setApplicationName("ApolloNativeRemotePlay");
    QCoreApplication::setOrganizationName("Apollo");
    const bool datagram=app.arguments().value(2)=="--udp-test-once";
    const bool stream=app.arguments().value(2)=="--stream-test-once";
    const bool manual=app.arguments().value(2)=="--manual-test";
    ConnectionDialog window(QUuid(app.arguments().value(1)),app.arguments().value(2)=="--test-once" || datagram || stream,datagram,stream,manual); window.show();
    return app.exec();
}
