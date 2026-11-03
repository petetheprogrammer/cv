#include "app/account_dialog.h"
#include "licensing/account_client.h"
#include "licensing/account_overview.h"
#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QFile>
#include <iostream>
#include <cstdlib>
namespace {int checks;void check(bool ok,const char* message){++checks;if(!ok){std::cerr<<message<<'\n';std::exit(1);}}}
namespace apollo::licensing {
// UI state fixture only: no grant(), browser, token, device key or server request.
struct AccountClientTestAccess {
    static void waiting(AccountClient& client){client.timer_.stop();client.signingIn_=true;client.setStatus("Waiting for the browser.");}
    static void response(AccountClient& client){client.oauth_.statusChanged(QAbstractOAuth::Status::TemporaryCredentialsReceived);}
    static void timeout(AccountClient& client){check(QMetaObject::invokeMethod(&client.loginTimeout_,"timeout",Qt::DirectConnection),"invoke isolated timeout");}
    static void authenticatedWithPendingMenu(AccountClient& client){
        client.timer_.stop();client.signingIn_=client.restoringSession_=false;
        client.device_="inert-registered-device";client.oauth_.setToken("inert-ui-token");
        client.menuChecking_=true;client.setStatus("Checking script license and registered PC...");
    }
    static void restoring(AccountClient& client){client.timer_.stop();client.restoringSession_=client.signingIn_=true;client.setStatus("Restoring sign-in.");}
};
}
int main(int argc,char** argv){
    // Keep synthetic paste data in the offscreen plugin's clipboard, never the
    // user's Windows clipboard. No login, server or protected key is needed.
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);QTemporaryDir settings;check(settings.isValid(),"isolated settings");
    apollo::licensing::AccountClient client(settings.path());apollo::app::AccountDialog dialog(client);dialog.show();app.processEvents();
    auto key=dialog.findChild<QLineEdit*>("licenseKey");auto use=dialog.findChild<QPushButton*>("useLicenseKey");
    check(key&&key->isEnabled()&&key->echoMode()==QLineEdit::Password,"masked license draft is editable before sign-in");
    check(use&&!use->isEnabled(),"cannot submit a key before sign-in");
    auto paste=dialog.findChild<QPushButton*>("pasteLicenseKey");
    check(paste&&paste->isEnabled(),"explicit paste action is available before sign-in");
    const QString fixture="SV-INERT-PASTE-FIXTURE";
    QApplication::clipboard()->setText(fixture);key->setFocus();
    QKeyEvent ctrlV(QEvent::KeyPress,Qt::Key_V,Qt::ControlModifier);
    QApplication::sendEvent(key,&ctrlV);
    check(key->text()==fixture,"Ctrl+V pastes into masked license field");
    key->setText("old draft");paste->click();
    check(key->text()==fixture,"Paste key replaces a previous draft instead of appending");
    check(!use->isEnabled(),"pasting never enables anonymous redemption");
    use->click();check(key->text()==fixture,"disabled submission does not discard the draft");
    QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);QApplication::sendEvent(key,&enter);
    check(!client.signedIn()&&!client.busy()&&key->text()==fixture,"Enter cannot redeem or accidentally start browser sign-in while signed out");
    check(!dialog.findChild<QPushButton*>("sendSupportTicket")&&!dialog.findChild<QPushButton*>("openSupportPortal"),"account does not expose in-app ticket actions");
    const auto buttons=dialog.findChildren<QPushButton*>();
    for(const auto button:buttons)check(!button->text().contains("commercial",Qt::CaseInsensitive)&&button->text()!="Activate this PC"&&button->text()!="Transfer access to this PC","unfinished developer/activation controls absent");
    check(!dialog.findChild<QPushButton*>("accountPrivacy")&&!dialog.findChild<QDialog*>("accountPrivacyDialog")&&!dialog.findChild<QLabel*>("accountDeviceId"),"privacy and device-details UI is absent");
    auto move=dialog.findChild<QPushButton*>("moveLicense");
    check(move&&move->window()==&dialog&&!move->isVisible(),"transfer recovery remains in Account and hidden unless needed");
    client.redeemKey("SV-inert-test-key");check(client.status().startsWith("Sign in first"),"no anonymous key submission");
    check(key->text()==fixture,"status refresh while signed out preserves the pending key");
    QApplication::clipboard()->setText("SV-SECOND-INERT-FIXTURE");
    if(client.changed)client.changed();
    check(key->text()==fixture,"refresh never imports clipboard data without an explicit paste");
    auto identity=dialog.findChild<QLabel*>("accountIdentity");
    check(identity&&identity->text()=="Not signed in","idle sign-out is not shown as pending");
    using Access=apollo::licensing::AccountClientTestAccess;
    Access::waiting(client);
    check(client.signingIn()&&client.busy()&&!client.signedIn(),"pending browser sign-in is not authentication");
    check(identity->text()=="Signing in - finish in your browser","waiting state has a clear pending heading");
    check(!dialog.findChild<QPushButton*>("accountSignIn")->isEnabled()&&!use->isEnabled(),"pending flow cannot duplicate login or redeem");
    check(key->text()==fixture&&key->isEnabled(),"pending browser flow preserves the editable key draft");
    Access::response(client);
    check(client.status().contains("Verifying secure sign-in")&&!client.signedIn()&&!use->isEnabled(),"browser response is not presented as completed authentication");
    Access::timeout(client);
    check(!client.signingIn()&&!client.busy()&&!client.signedIn()&&identity->text()=="Not signed in","timeout resets the pending state without authentication");
    check(client.status().contains("timed out")&&dialog.findChild<QPushButton*>("accountSignIn")->isEnabled(),"timeout gives an actionable retry");
    Access::waiting(client);
    dialog.findChild<QPushButton*>("accountSignOut")->click();
    check(!client.signingIn()&&!client.signedIn()&&identity->text()=="Not signed in","cancel clears pending state without authenticating");
    check(key->text().isEmpty(),"explicit sign-out/cancel clears the pending key");
    paste->click();check(!key->text().isEmpty(),"draft can be entered again after sign-out");
    dialog.close();app.processEvents();check(key->text().isEmpty(),"closing account dialog clears the in-memory draft");
    dialog.show();app.processEvents();check(key->text().isEmpty(),"reopening does not restore a key");
    check(!client.executionAllowed()&&client.deviceId()=="Not initialized","opening account never provisions a key or authorizes execution");
    QFile ini(settings.path()+"/account.ini");check(!ini.exists(),"viewing dialog does not change existing settings or persist keys");
    using namespace apollo::licensing;
    check(accountRefreshIntervalMs==1800000,"account status checked every 30 minutes independently of signed leases");
    QJsonObject overview{{"activeHere",true},{"entitlements",QJsonArray{QJsonObject{{"product","auto-swing"},{"expiresAt","2030-01-01T00:00:00Z"}}}}};
    check(accountHasAccess(overview,1000)&&accountLicenseSummary(overview,1000).contains("linked to this PC"),"valid status shows linked account license");
    overview["executableAfter"]="2030-01-01T00:00:00Z";check(accountLicenseSummary(overview,1000).contains("Waiting for the previous PC"),"transfer wait is not presented as executable access");overview.remove("executableAfter");
    check(!accountHasAccess(overview,2000000000)&&accountLicenseSummary(overview,2000000000).startsWith("No active"),"cached expired status not displayed as active");
    overview["needsTransfer"]=true;check(accountLicenseSummary(overview,1000).contains("another PC"),"other-PC status offers contextual recovery");
    overview["entitlements"]=QJsonArray{QJsonObject{{"product","auto-swing"},{"expiresAt","invalid"}}};check(!accountHasAccess(overview,1000),"malformed expiry fails closed for display");
    overview["entitlements"]=QJsonArray{QJsonObject{{"product","auto-swing"},{"expiresAt",QJsonValue::Null}}};check(accountHasAccess(overview,1000),"explicit non-expiring grant is displayed");
    check(!client.executionAllowed(),"account display never becomes execution authorization");
    client.selectProduct("aim-engine");
    check(client.currentProduct()=="aim-engine"&&!client.executionAllowed()&&!client.swingMenuAllowed(),"switching to Aim Engine creates no license or menu access");
    client.requestSwingMenu();check(client.status().contains("Aim Engine")&&!client.executionPreparing(),"signed-out aim request names its required product");
    client.selectProduct("auto-green");client.requestSwingMenu();
    check(client.currentProduct()=="auto-green"&&client.status().contains("Auto Green")&&!client.executionAllowed(),"Auto Green has separate signed-out access");
    client.selectProduct("unknown");check(client.currentProduct()=="auto-green","unknown product cannot redirect account requests");
    client.selectProduct("auto-swing");check(!client.swingMenuAllowed()&&!client.executionAllowed(),"returning to Auto Swing never restores old access");
    {
        QTemporaryDir isolated;AccountClient pending(isolated.path());apollo::app::AccountDialog prompt(pending);
        check(!prompt.isVisible(),"Account starts hidden");
        Access::authenticatedWithPendingMenu(pending);app.processEvents();
        check(pending.signedIn()&&!pending.swingMenuAllowed(),"signed-in fixture still lacks a signed menu lease");
        for(const auto* product:{"auto-swing","aim-engine","auto-green"}){
            pending.selectProduct(product);prompt.showIfSignInRequired();app.processEvents();
            check(!prompt.isVisible(),"product license preparation does not open Account for a signed-in user");
            check(!pending.swingMenuAllowed()&&!pending.executionAllowed(),"suppressing the popup grants no product or execution permission");
        }
        pending.signOut();Access::restoring(pending);prompt.showIfSignInRequired();app.processEvents();
        check(!prompt.isVisible(),"saved-session restoration does not interrupt with Account");
        pending.signOut();prompt.showIfSignInRequired();app.processEvents();
        check(prompt.isVisible()&&!pending.signedIn(),"a genuinely signed-out start still opens the sign-in controls");
        prompt.hide();Access::waiting(pending);prompt.showIfSignInRequired();app.processEvents();
        check(!prompt.isVisible(),"an existing browser sign-in is not reopened by script start");
        pending.signOut();
    }
    if(argc==2){dialog.resize(560,540);app.processEvents();check(dialog.grab().save(QString::fromLocal8Bit(argv[1])),"save isolated account preview");}
    std::cout<<"Account experience: "<<checks<<" checks passed; no login, database, network, device key or controller output.\n";
}
