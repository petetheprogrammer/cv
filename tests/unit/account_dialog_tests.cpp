#include "app/account_dialog.h"
#include "licensing/account_client.h"
#include "licensing/account_overview.h"
#include <QApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QFile>
#include <iostream>
#include <cstdlib>
namespace {int checks;void check(bool ok,const char* message){++checks;if(!ok){std::cerr<<message<<'\n';std::exit(1);}}}
int main(int argc,char** argv){
    QApplication app(argc,argv);QTemporaryDir settings;check(settings.isValid(),"isolated settings");
    apollo::licensing::AccountClient client(settings.path());apollo::app::AccountDialog dialog(client);dialog.show();app.processEvents();
    auto key=dialog.findChild<QLineEdit*>("licenseKey");auto use=dialog.findChild<QPushButton*>("useLicenseKey");
    check(key&&!key->isEnabled()&&key->echoMode()==QLineEdit::Password,"license entry is masked and requires sign-in");
    check(use&&!use->isEnabled(),"cannot submit a key before sign-in");
    auto tabs=dialog.findChild<QTabWidget*>("accountTabs");check(tabs&&tabs->count()==2&&tabs->tabText(0)=="My account"&&tabs->tabText(1)=="Support","account and support separated");
    const auto buttons=dialog.findChildren<QPushButton*>();
    for(const auto button:buttons)check(!button->text().contains("commercial",Qt::CaseInsensitive)&&button->text()!="Activate this PC"&&button->text()!="Transfer access to this PC","unfinished developer/activation controls absent");
    auto privacy=dialog.findChild<QDialog*>("accountPrivacyDialog");check(privacy&&!privacy->isVisible(),"privacy controls are secondary");
    auto withdraw=dialog.findChild<QPushButton*>("withdrawProfile");check(withdraw&&withdraw->window()==privacy,"withdrawal remains discoverable in privacy dialog");
    check(!dialog.findChild<QPushButton*>("moveLicense")->isVisible(),"transfer recovery hidden unless needed");
    dialog.findChild<QPushButton*>("accountPrivacy")->click();app.processEvents();check(privacy->isVisible(),"privacy controls accessible without hidden menu tricks");privacy->close();
    client.redeemKey("SV-inert-test-key");check(client.status().startsWith("Sign in first"),"no anonymous key submission");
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
    if(argc==2){dialog.resize(560,540);privacy->close();app.processEvents();check(dialog.grab().save(QString::fromLocal8Bit(argv[1])),"save isolated account preview");}
    std::cout<<"Account experience: "<<checks<<" checks passed; no login, database, network, device key or controller output.\n";
}
