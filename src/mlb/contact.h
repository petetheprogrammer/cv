#pragma once
#include <array>
#include <deque>
#include <optional>
#include <QJsonObject>
#include <QString>

namespace apollo::mlb {
using Point = std::array<double, 2>;
struct Observation { qint64 ns{}; Point center{}, size{}; };
struct Calibration {
    double radius{}, spread{}, commandMs{};
    int width{}, height{}, button{};
    bool focus{};
    std::optional<double> pciRadius;
    static std::optional<Calibration> read(const QJsonObject&, const QString& modelHash, QString& error);
    bool matches(int w, int h, bool cropped, int selectedButton, bool baseline) const;
};
struct Projection { Point point{}; double uncertainty{}; };
struct ContactFit {
    qint64 endNs{}, contactNs{};
    double spanMs{}, depthSlope{}, residual{}, timeErrorMs{}, radiusRate{};
    int height{};
    Point anchor{}, velocity{};
    std::array<double, 3> x{}, y{};
    std::optional<Projection> project(qint64 ns) const;
    std::optional<double> radiusAt(double reference, qint64 ns) const;
    std::optional<qint64> timeAtRadius(double reference, double target) const;
};
// Internal implementation. Only the licensed runtime is linked into the desktop;
// this library is not installed as an independently callable DLL or Python module.
std::optional<ContactFit> fitContact(const std::deque<Observation>&, const Calibration&, int height);
}
