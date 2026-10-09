#include "titan/startup_connection.h"
#include <cstdlib>
#include <iostream>

using apollo::titan::StartupConnection;
namespace {
int checks{};
void check(bool okay, const char* message) {
    ++checks;
    if (!okay) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
}
int main() {
    StartupConnection startup(true);
    check(!startup.takeRequest(false,false,false), "No USB open while Titan is absent");
    check(!startup.takeRequest(false,false,false), "Repeated absent discoveries retain startup intent");
    check(startup.takeRequest(true,false,false), "Attached or later plugged-in Titan connects automatically");
    check(!startup.takeRequest(true,false,true), "Successful session is not opened twice");
    check(!startup.takeRequest(true,false,false), "Fault or disconnect does not trigger repeated connection attempts");

    StartupConnection maintenance(true);
    check(!maintenance.takeRequest(true,true,false), "Programming/update preparation defers startup connection");
    check(maintenance.takeRequest(true,false,false), "Connection can proceed once the device is available");

    StartupConnection userStopped(true);
    userStopped.cancel();
    check(!userStopped.takeRequest(true,false,false), "Manual Disconnect cancels a pending startup connection");

    StartupConnection alreadyConnected(true);
    check(!alreadyConnected.takeRequest(true,false,true), "Manual or explicit connection supersedes automatic connection");
    check(!alreadyConnected.takeRequest(true,false,false), "Losing that session does not restore startup intent");

    StartupConnection verification(false);
    check(!verification.takeRequest(true,false,false), "No-hardware verification never connects even if Titan is present");
    std::cout << checks << " startup connection checks passed.\n";
}
