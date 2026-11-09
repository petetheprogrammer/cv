#include "psn_browser.h"
#include <QWidget>
#include <QPointer>
#include <QMetaObject>
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

@interface ApolloPsnDelegate:NSObject<WKNavigationDelegate,WKUIDelegate,NSWindowDelegate> {
@public
    std::function<void(QString,QString)> completion;
    BOOL active;
}
@property(nonatomic,strong) NSWindow* window;
@property(nonatomic,strong) WKWebView* web;
- (void)finish:(QString)callback error:(QString)error;
- (void)stop;
@end

@implementation ApolloPsnDelegate
- (void)stop {
    active=NO;self.web.navigationDelegate=nil;self.web.UIDelegate=nil;self.window.delegate=nil;
    [self.web stopLoading];
    if(self.window.sheetParent)[self.window.sheetParent endSheet:self.window];
    [self.window orderOut:nil];[self.window close];
    self.web=nil;self.window=nil;
}
- (void)finish:(QString)callback error:(QString)error {
    if(!active)return;auto done=std::move(completion);[self stop];if(done)done(std::move(callback),std::move(error));
}
- (void)windowWillClose:(NSNotification*)notification {
    (void)notification;[self finish:{} error:QStringLiteral("PlayStation sign-in canceled.")];
}
- (void)webView:(WKWebView*)web decidePolicyForNavigationAction:(WKNavigationAction*)action decisionHandler:(void (^)(WKNavigationActionPolicy))decision {
    (void)web;
    const QUrl url(QString::fromNSString(action.request.URL.absoluteString),QUrl::StrictMode);
    const bool main=!action.targetFrame||action.targetFrame.mainFrame;
    if(main&&url.scheme()=="https"&&url.host()=="remoteplay.dl.playstation.net"&&url.path()=="/remoteplay/redirect"){
        decision(WKNavigationActionPolicyCancel);
        [self finish:url.toString(QUrl::FullyEncoded) error:{}];return;
    }
    // Never forward unexpected schemes to another application from the login
    // page. Normal TLS handling stays with WebKit; no challenge override.
    if(url.scheme()!="https"&&url!=QUrl("about:blank")){decision(WKNavigationActionPolicyCancel);return;}
    decision(WKNavigationActionPolicyAllow);
}
- (WKWebView*)webView:(WKWebView*)web createWebViewWithConfiguration:(WKWebViewConfiguration*)configuration forNavigationAction:(WKNavigationAction*)action windowFeatures:(WKWindowFeatures*)features {
    (void)configuration;(void)features;
    if(!action.targetFrame&&[action.request.URL.scheme isEqualToString:@"https"])[web loadRequest:action.request];return nil;
}
- (void)webView:(WKWebView*)web didFailProvisionalNavigation:(WKNavigation*)navigation withError:(NSError*)error {
    (void)web;(void)navigation;
    if(error.code!=NSURLErrorCancelled)[self finish:{} error:QStringLiteral("The PlayStation sign-in page could not load. Try again, or use the external-browser option.")];
}
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)web {
    (void)web;[self finish:{} error:QStringLiteral("The sign-in window closed unexpectedly. Try signing in again.")];
}
@end

struct PsnBrowser::Impl { __strong ApolloPsnDelegate* delegate=nil; };
PsnBrowser::PsnBrowser():impl_(std::make_unique<Impl>()){}
PsnBrowser::~PsnBrowser(){cancel();}
void PsnBrowser::cancel(){if(impl_->delegate){impl_->delegate->completion={};[impl_->delegate stop];impl_->delegate=nil;}}
bool PsnBrowser::start(QWidget* parent,const QUrl& url,Completion completion){
    cancel();if(!parent||url.scheme()!="https")return false;
    auto* view=(__bridge NSView*)reinterpret_cast<void*>(parent->winId());NSWindow* anchor=view.window;
    if(!anchor)return false;
    auto delegate=[ApolloPsnDelegate new];delegate->active=YES;
    const QPointer<QWidget> guard(parent);
    delegate->completion=[guard,completion=std::move(completion)](QString callback,QString error){
        if(guard)QMetaObject::invokeMethod(guard,[guard,completion,callback,error]{if(guard)completion(callback,error);},Qt::QueuedConnection);
    };
    const auto screen=anchor.screen.visibleFrame;
    NSRect rect=NSMakeRect(0,0,620,MIN(720,screen.size.height-90));
    auto window=[[NSWindow alloc] initWithContentRect:rect styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
    window.title=@"Sign in to PlayStation · Apollo";window.releasedWhenClosed=NO;window.delegate=delegate;
    auto configuration=[WKWebViewConfiguration new];configuration.websiteDataStore=[WKWebsiteDataStore nonPersistentDataStore];
    auto web=[[WKWebView alloc] initWithFrame:rect configuration:configuration];
    web.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;web.navigationDelegate=delegate;web.UIDelegate=delegate;
    window.contentView=web;delegate.window=window;delegate.web=web;impl_->delegate=delegate;
    [anchor beginSheet:window completionHandler:nil];
    [web loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url.toString(QUrl::FullyEncoded).toNSString()]]];
    return true;
}
