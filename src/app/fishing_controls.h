#pragma once
#include <QWidget>
#include <QJsonObject>
#include <functional>
class QSettings;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QCheckBox;
class QLabel;
namespace apollo::app {
class FishingControls final:public QWidget {
public:
    explicit FishingControls(QSettings& settings,QWidget* parent=nullptr);
    QJsonObject settings() const;
    bool enabled() const;
    quint32 revision() const {return revision_;}
    void disarm(const QString& reason={});
    void resynchronize(const QString& reason);
    bool selectModel(const QString& path);
    void setAvailability(bool running,bool available,const QString& reason);
    void setStatus(const QString& text);
    std::function<void()> onSettingsChanged;
    std::function<void(bool)> onEnabledChanged;
    std::function<void(const QString&)> onStatusChanged;
private:
    void changed();
    QSettings& store_;
    QLineEdit* model_{};
    QPushButton* browse_{};
    QSpinBox *confidence_{},*recast_{},*drop_{};
    QCheckBox* enable_{};
    QLabel* status_{};
    quint32 revision_{1};
    bool available_{};
    bool availabilityInitialized_{},running_{},transportAvailable_{};
    QString availabilityReason_;
};
}
