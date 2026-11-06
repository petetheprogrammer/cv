#pragma once
#include <QWidget>
#include <QJsonObject>
#include <QJsonArray>
#include <functional>
class QSettings;
class QLineEdit;
class QComboBox;
class QSpinBox;
class QPushButton;
class QCheckBox;
class QLabel;
namespace apollo::app {
class AimControls final : public QWidget {
public:
    explicit AimControls(QSettings& settings, QWidget* parent=nullptr);
    QJsonObject settings() const;
    void setRemotePlay(bool remote);
    unsigned button() const;
    quint32 revision() const { return revision_; }
    bool enabled() const;
    bool recoilEnabled() const;
    int recoilX() const;
    int recoilY() const;
    void disarm();
    bool acceptsModel(const QString& path) const;
    bool selectModel(const QString& path);
    void useManagedModels();
    QString gameTarget() const { return managed_?selectedGame_:QString{}; }
    void setGames(const QJsonArray& games,const QString& error={});
    void requestGames();
    void setGameSelectionLocked(bool locked,bool allowInitialCatalog=false);
    bool gamesPending() const { return catalogPending_; }
    void setGameModelStatus(const QString& text);
    std::function<void()> onGamesRequested;
    std::function<void()> onGameChanged;
    void setAvailability(bool running, bool available, const QString& reason);
    void setStatus(const QString& status);
    std::function<void()> onSettingsChanged;
    std::function<void()> onHoldButtonChanged;
    std::function<void()> onRecoilToggled;
    std::function<void(bool)> onEnabledChanged;
private:
    void showEvent(QShowEvent* event) override;
    void loadGame();
    QString settingKey(const QString& key,bool transport=false) const;
    void changed();
    void updateModelSummary();
    QSettings& store_;
    QLineEdit* model_{};
    QPushButton* browse_{};
    QComboBox* button_{};
    QComboBox* teamFilter_{};
    QComboBox* game_{};
    QPushButton* refreshGames_{};
    QLabel* gameStatus_{};
    QString selectedGame_;
    bool managed_{},loadingProfile_{},gameLocked_{},catalogPending_{},allowInitialCatalog_{};
    QSpinBox *point_{}, *strength_{}, *radius_{}, *smoothing_{}, *confidence_{}, *lead_{}, *deadzone_{}, *settle_{};
    QCheckBox* enable_{};
    QCheckBox* recoil_{};
    QSpinBox *recoilX_{}, *recoilY_{};
    QLabel* status_{};
    QLabel* modelSummary_{};
    quint32 revision_{1};
    bool available_{};
    bool remotePlay_{};
};
}
