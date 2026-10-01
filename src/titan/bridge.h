#pragma once

#include "core/controller_state.h"
#include <QObject>
#include <QString>
#include <cstdint>
#include <memory>

namespace apollo::titan {
enum class State { Disconnected, Waiting, Connected, Stale, Fault };

struct Status {
    State state{State::Disconnected};
    bool receiverActive{};
    bool helperConnected{};
    bool connected{}; // Fresh Titan connection reported by the helper.
    bool hasControllerData{};
    std::uint64_t sequence{};
    std::uint64_t lastFrameTimestampNs{}; // monotonicTimestampMs()*1e6; not the native QPC clock.
    core::ControllerState input;
    core::ControllerState output;
    QString detail{QStringLiteral("Connect to Titan Two to view live controller data.")};
};

// Event-loop-thread object. Receives original Apollo JSON from the Gtuner
// helper over a same-user local pipe. It does not open USB or send commands.
class Bridge final : public QObject {
public:
    explicit Bridge(QObject* parent = nullptr);
    ~Bridge() override;
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;
    // Opens a unique receiver session. Empty name means listen failed.
    [[nodiscard]] QString connectReceiver();
    void disconnect();
    [[nodiscard]] Status status() const;
    [[nodiscard]] QString serverName() const;
    // Extra Windows peer check after QProcess reports its process ID. Zero
    // retains the local server's same-user access restriction alone.
    void setExpectedClientProcessId(qint64 processId);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

[[nodiscard]] const char* stateName(State state) noexcept;
// Shared monotonic clock domain for the helper schema and receiver tests.
[[nodiscard]] std::uint64_t monotonicTimestampMs() noexcept;
} // namespace apollo::titan
