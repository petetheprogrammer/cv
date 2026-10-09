#pragma once
#include <QString>

namespace apollo::app {
struct VisionPreparation {
    enum State { Ready, Pending, Failed } state{Ready};
    QString detail;
};
}
