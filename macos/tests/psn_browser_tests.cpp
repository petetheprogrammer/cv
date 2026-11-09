#include "psn_browser.h"
#include "remote/psn_account.h"
#include <QApplication>
#include <QTimer>
#include <QUrlQuery>
#include <QWidget>
#include <iostream>
#include <cstdlib>
void check(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
int main(int argc,char** argv){
    QApplication app(argc,argv);
    const QString state="synthetic-request",base="https://remoteplay.dl.playstation.net/remoteplay/redirect";
    QString error;using namespace apollo::remote;
    check(QUrlQuery(psnAuthorizationUrl(state)).queryItemValue("state")==state,"Sign-in state missing");
    for(const auto& bad:QStringList{base+"?code=x",base+"?code=x&state=wrong",base+"?code=x&code=y&state="+state,
        base+"?code=x&state="+state+"&state="+state,base+"?error=denied&code=x&state="+state,
        base+"?code=x&state="+state+"#fragment",base+"?code=%0A&state="+state,
        "http://remoteplay.dl.playstation.net/remoteplay/redirect?code=x&state="+state,
        "https://remoteplay.dl.playstation.net.evil.test/remoteplay/redirect?code=x&state="+state,
        "https://user@remoteplay.dl.playstation.net/remoteplay/redirect?code=x&state="+state})
        check(!psnAuthorizationCode(bad,state,error),"Unsafe authorization callback accepted");
    check(psnAccountId("72623859790382856")==QByteArray::fromHex("0807060504030201"),"Account byte order changed");
    std::atomic_bool canceled{true};check(!psnAccountFromCode("synthetic",canceled,error),"Canceled sign-in exchanged code");
    // Real WebKit navigation delegate intercepts this synthetic redirect before
    // any network request. Tests automatic completion through the Cocoa/Qt bridge.
    QWidget parent;parent.resize(640,680);parent.show();PsnBrowser browser;bool received=false;
    QTimer::singleShot(0,&parent,[&]{
        check(browser.start(&parent,QUrl(base+"?code=synthetic%2Bcode&state="+state),[&](QString callback,QString failure){
            check(failure.isEmpty(),"Native sign-in returned a failure");
            check(psnAuthorizationCode(callback,state,error)==QString("synthetic+code"),"Native callback did not reach validation");
            received=true;app.quit();
        }),"Native sign-in window did not open");
    });
    QTimer::singleShot(8000,&app,&QApplication::quit);app.exec();
    check(received,"Native automatic sign-in callback timed out");browser.cancel();
    std::cout<<"Real WebKit automatic callback, state validation and cancellation checks passed\n";
}
