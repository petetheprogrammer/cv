#include "remote/registration.h"
#include "remote/credential_store.h"
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDialog>
#include <QDir>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrent>
#include <QVBoxLayout>
#include <memory>

namespace {
struct Result { bool saved{}; QString error; QUuid recordId; };
class PairingDialog final : public QDialog {
public:
    explicit PairingDialog(QString initialAddress) {
        setWindowTitle("Apollo · PS5 pairing test");
        setMinimumWidth(560);
        auto* layout = new QVBoxLayout(this);
        auto* intro = new QLabel("Pair Apollo directly with your PS5. This test saves a new encrypted pairing; controller output is not implemented yet.");
        intro->setWordWrap(true); layout->addWidget(intro);
        auto* instructions = new QLabel("Close Sony Remote Play and Chiaki sessions. On the PS5, open Settings → System → Remote Play → Pair Device. Enter that eight-digit code below.");
        instructions->setWordWrap(true); layout->addWidget(instructions);
        auto* form = new QFormLayout;
        address_ = new QLineEdit(initialAddress); address_->setPlaceholderText("PS5's local IPv4 address");
        account_ = new QLineEdit; account_->setPlaceholderText("Base64 account ID, 12 characters"); account_->setMaxLength(12);
        pin_ = new QLineEdit; pin_->setMaxLength(8); pin_->setEchoMode(QLineEdit::Password);
        pin_->setValidator(new QRegularExpressionValidator(QRegularExpression("[0-9]{0,8}"), pin_));
        form->addRow("PS5 address", address_); form->addRow("PSN account ID", account_); form->addRow("Pair Device code", pin_);
        layout->addLayout(form);
        auto* accountHelp = new QLabel("Use the account ID for the PSN account on your PS5, as shown in Chiaki's registration screen. This is not your email, online name or password. No Sony or Chiaki credentials are imported.");
        accountHelp->setWordWrap(true); layout->addWidget(accountHelp);
        showPin_ = new QCheckBox("Show code"); layout->addWidget(showPin_);
        connect(showPin_, &QCheckBox::toggled, this, [this](bool show) { pin_->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password); });
        status_ = new QLabel("Ready to pair. Enter account information only in this window.");
        status_->setWordWrap(true); status_->setTextFormat(Qt::PlainText); layout->addWidget(status_);
        pair_ = new QPushButton("Pair PS5"); layout->addWidget(pair_);
        cancel_ = new QPushButton("Close"); layout->addWidget(cancel_);
        connect(cancel_, &QPushButton::clicked, this, [this] { if (running_) { cancelRequested_->store(true); status_->setText("Canceling pairing…"); } else close(); });
        connect(pair_, &QPushButton::clicked, this, [this] { start(); });
        connect(&watcher_, &QFutureWatcher<Result>::finished, this, [this] {
            const auto result = watcher_.result();
            running_ = false; setInputsEnabled(true); cancel_->setText("Close");
            pin_->clear();
            status_->setText(result.saved ? "PS5 pairing saved securely for this Windows user. Apollo has not connected a controller session yet." : result.error);
            writeStatus(result);
            if (closeRequested_) close();
        });
    }
protected:
    void closeEvent(QCloseEvent* event) override {
        if (!running_) { event->accept(); return; }
        cancelRequested_->store(true); closeRequested_ = true;
        status_->setText("Canceling pairing before closing…"); event->ignore();
    }
private:
    QString storageDirectory() const {
        return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/ApolloNativeRemotePlay/pairings";
    }
    void setInputsEnabled(bool enabled) {
        for (auto* input : {address_,account_,pin_}) input->setEnabled(enabled);
        showPin_->setEnabled(enabled); pair_->setEnabled(enabled);
    }
    void writeStatus(const Result& result) {
        // No account, console, PIN, key, raw response or remote error text.
        const auto root = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/ApolloNativeRemotePlay";
        if (!QDir().mkpath(root)) return;
        QSaveFile file(root + "/pairing-test-status.json");
        if (!file.open(QIODevice::WriteOnly)) return;
        const auto data = QJsonDocument(QJsonObject{{"paired",result.saved}, {"controllerOutputAvailable",false},
            {"recordId",result.saved ? result.recordId.toString(QUuid::WithoutBraces) : QString{}}, {"status",result.error}}).toJson();
        if (file.write(data) == data.size()) file.commit();
    }
    void start() {
        const auto encoded = account_->text().trimmed().toLatin1();
        const auto account = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
        if (!account || account.decoded.size() != 8 || account.decoded.toBase64() != encoded || pin_->text().size() != 8) {
            status_->setText("Enter a valid 12-character base64 account ID and eight-digit Pair Device code."); return;
        }
        PairingInput input{QHostAddress(address_->text().trimmed()), account.decoded, pin_->text()};
        cancelRequested_ = std::make_shared<std::atomic_bool>(false);
        const auto cancellation = cancelRequested_;
        const auto directory = storageDirectory();
        pin_->clear(); running_ = true; setInputsEnabled(false); cancel_->setText("Cancel pairing");
        status_->setText("Contacting the PS5 and registering Apollo…");
        watcher_.setFuture(QtConcurrent::run([input=std::move(input), cancellation, directory]() mutable {
            Result result;
            const auto credentials = apollo::remote::registerConsole(input, *cancellation, result.error);
            input.pin.fill(QChar('\0')); input.pin.clear();
            if (!credentials) return result;
            if (*cancellation) { result.error = "Pairing canceled. The PS5 may have registered this client; no local credentials were saved."; return result; }
            const auto id = QUuid::createUuid();
            auto bytes = apollo::remote::encodeCredentials(*credentials);
            result.saved = apollo::remote::CredentialStore(directory).save(id, bytes, result.error);
            bytes.fill('\0'); bytes.clear();
            if (result.saved) result.recordId = id;
            return result;
        }));
    }
    using PairingInput = apollo::remote::PairingInput;
    QLineEdit *address_{}, *account_{}, *pin_{};
    QCheckBox* showPin_{};
    QLabel* status_{};
    QPushButton *pair_{}, *cancel_{};
    QFutureWatcher<Result> watcher_;
    std::shared_ptr<std::atomic_bool> cancelRequested_;
    bool running_{}, closeRequested_{};
};
}

int main(int argc, char** argv) {
    QApplication app(argc,argv);
    QCoreApplication::setApplicationName("ApolloNativeRemotePlay");
    QCoreApplication::setOrganizationName("Apollo");
    PairingDialog dialog(app.arguments().value(1));
    dialog.show();
    return app.exec();
}
