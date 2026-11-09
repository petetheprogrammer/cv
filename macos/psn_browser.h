#pragma once
#include <QString>
#include <QUrl>
#include <functional>
#include <memory>
class QWidget;

// Native, ephemeral PlayStation sign-in. Observes only navigation URLs; never
// reads DOM fields, passwords, cookies or browser history. Caller validates state.
class PsnBrowser final {
public:
    using Completion=std::function<void(QString callback,QString error)>;
    PsnBrowser();~PsnBrowser();
    bool start(QWidget* parent,const QUrl& url,Completion completion);
    void cancel();
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
