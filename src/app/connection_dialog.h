#pragma once
#include "remote/bridge.h"
#include <QDialog>
#include <memory>

namespace apollo::app {
// Caller releases the active output connection and disarms scripts first.
// The scoped controller-test bridge has no script profile.
class ConnectionDialog final:public QDialog {
public:
    ConnectionDialog(bool remote,const remote::Configuration&,QWidget* parent=nullptr,QString pairingDirectory={});
    ~ConnectionDialog() override;
    bool remoteSelected() const;
    remote::Configuration configuration() const;
    bool connectRequested() const;
    void reject() override;
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
}
