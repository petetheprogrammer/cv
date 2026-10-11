#include "app/connection_dialog.h"
#include "app/main_window.h"
#include "remote/psn_account.h"
#include "remote/credential_store.h"
#include "remote/registration.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QFontDatabase>
#include <QDir>
#include <QTabWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <cstdlib>
#include <iostream>
using namespace apollo;
void check(bool value,const char* message){if(!value){std::cerr<<message<<'\n';std::exit(1);}}
int main(int argc,char** argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");QApplication app(argc,argv);QTemporaryDir directory;
    app.setStyle("Fusion");
    if(argc==2) {
        const QString output=QString::fromLocal8Bit(argv[1]);QDir().mkpath(output);
        for(const auto* face:{"segoeui.ttf","segoeuib.ttf","seguisb.ttf"})QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR")+"/Fonts/"+face);
        app::MainWindow window(directory.path()+"/render-profile");window.setRemotePlay(true);
        window.installPanels(new QWidget,new QWidget,new QWidget,new QWidget);window.show();QApplication::processEvents();
        window.setBridgeStatus("Disconnected","Connect your saved PS5 when ready.",false,true);
        window.setDeviceIdentity("PS5 Remote Play · USB DualSense");
        QApplication::processEvents();
        check(window.grab().save(output+"/remote-workspace.png"),"Workspace rendering saved");
        app::ConnectionDialog dialog(true,{},&window,directory.path()+"/empty");dialog.show();QApplication::processEvents();
        for(int page=0;page<4;++page){dialog.findChild<QTabWidget*>("remoteSetupSteps")->setCurrentIndex(page);QApplication::processEvents();check(dialog.grab().save(output+QString("/setup-%1.png").arg(page)),"Setup rendering saved");}
        dialog.reject();window.close();
    }
    QString error;const QString state="synthetic-request",base="https://remoteplay.dl.playstation.net/remoteplay/redirect";
    check(remote::psnAuthorizationUrl(state).scheme()=="https"&&QUrlQuery(remote::psnAuthorizationUrl(state)).queryItemValue("state")==state,"Sign-in binds a browser request to its state");
    check(remote::psnAuthorizationCode(base+"?code=synthetic%2Bcode&state="+state,state,error)==QString("synthetic+code"),"Valid exact callback accepted");
    for(const auto& bad:QStringList{base+"?code=x",base+"?code=x&state=other",base+"?code=x&code=y&state="+state,
        base+"?code=x&state="+state+"&state="+state,base+"?error=denied&code=x&state="+state,
        base+"?code=x&state="+state+"#fragment",base+"?code=%0A&state="+state,
        "http://remoteplay.dl.playstation.net/remoteplay/redirect?code=x&state="+state,
        "https://remoteplay.dl.playstation.net.evil.test/remoteplay/redirect?code=x&state="+state,
        "https://user@remoteplay.dl.playstation.net/remoteplay/redirect?code=x&state="+state,
        "https://remoteplay.dl.playstation.net:443/remoteplay/redirect?code=x&state="+state})
        check(!remote::psnAuthorizationCode(bad,state,error)&&!error.contains("synthetic"),"Unsafe callback rejected without echoing credentials");
    check(remote::psnAccountId("72623859790382856")==QByteArray::fromHex("0807060504030201"),"Account ID uses eight little-endian bytes");
    check(remote::psnAccountId("18446744073709551615")==QByteArray(8,'\xff'),"Unsigned 64-bit account ID preserved");
    for(const auto& bad:{"0","-1","1e8"," 1","18446744073709551616"})check(!remote::psnAccountId(bad),"Malformed account ID refused");
    std::atomic_bool canceled{true};check(!remote::psnAccountFromCode("synthetic",canceled,error)&&error.contains("canceled"),"Canceled sign-in performs no request");
    {
        app::ConnectionDialog dialog(true,{},nullptr,directory.path());
        dialog.show();QApplication::processEvents();
        check(dialog.remoteSelected()&&dialog.configuration().pairingId.isNull()&&!dialog.configuration().autoConnect&&!dialog.connectRequested(),"Empty setup cannot connect or enable reconnect silently");
        check(dialog.findChild<QLineEdit*>("psnCallback")->echoMode()==QLineEdit::Password&&dialog.findChild<QLineEdit*>("ps5PairingPin")->echoMode()==QLineEdit::Password,"PIN and callback masked");
        dialog.findChild<QPushButton*>("saveConnectionSetup")->click();
        check(dialog.isVisible()&&dialog.findChild<QLabel*>("connectionSetupStatus")->text().contains("Pair"),"Remote selection cannot save without a pairing");
        dialog.findChild<QPushButton*>("startRemoteControllerTest")->click();
        check(dialog.findChild<QLabel*>("connectionSetupStatus")->text().contains("pairing"),"Controller test refuses missing pairing before network use");
        dialog.findChild<QComboBox*>("connectionTransport")->setCurrentIndex(0);
        dialog.findChild<QPushButton*>("saveConnectionSetup")->click();check(dialog.result()==QDialog::Accepted,"Titan setup does not require a PS5 pairing");
    }
#ifdef _WIN32
    const auto id=QUuid::createUuid();
    remote::PairingCredentials credentials{QHostAddress("10.0.0.42"),QByteArray(8,'a'),QByteArray::fromHex("aabbccddeeff"),QByteArray(16,'r'),QByteArray(16,'s'),1,"Synthetic PS5"};
    check(remote::CredentialStore(directory.path()).save(id,remote::encodeCredentials(credentials),error),"Synthetic DPAPI pairing saved in temporary folder");
    {
        app::ConnectionDialog dialog(true,{id,true},nullptr,directory.path());
        check(dialog.configuration().pairingId==id&&dialog.configuration().autoConnect,"Existing pairing and reconnect preference restored");
        dialog.findChild<QComboBox*>("connectionTransport")->setCurrentIndex(0);
        dialog.findChild<QComboBox*>("connectionTransport")->setCurrentIndex(1);
        check(dialog.configuration().pairingId==id,"Transport selection retains saved PS5 without re-pairing");
        dialog.reject();QByteArray record;check(remote::CredentialStore(directory.path()).load(id,record,error),"Cancel never deletes saved pairing");
    }
#endif
    std::cout<<"Remote setup, account callback and saved pairing checks passed (no live connections).\n";
}
