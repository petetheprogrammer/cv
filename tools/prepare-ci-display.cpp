#include <windows.h>
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace {
bool environmentEquals(const char* key, const char* expected) {
    const auto* value = std::getenv(key);
    return value && std::strcmp(value, expected) == 0;
}
DEVMODEW currentMode() {
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (!EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode)) {
        std::cerr << "Cannot query native display mode\n";
        std::exit(1);
    }
    return mode;
}
}

int main(int argc, char** argv) {
    SetProcessDPIAware();
    const auto before = currentMode();
    std::cout << "Native display before: " << before.dmPelsWidth << 'x' << before.dmPelsHeight << '\n';
    if (argc == 2 && std::strcmp(argv[1], "--check") == 0) {
        // A local runner must already have the real desktop used by these tests.
        // Never switch resolution or silently substitute an offscreen backend.
        const auto desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
        if (!desktop) {
            std::cerr << "An unlocked interactive desktop is required for native UI verification\n";
            return 1;
        }
        CloseDesktop(desktop);
        if (before.dmPelsWidth != 1920 || before.dmPelsHeight != 1080 ||
            GetSystemMetrics(SM_CXSCREEN) != 1920 || GetSystemMetrics(SM_CYSCREEN) != 1080) {
            std::cerr << "Set the dedicated CI desktop to 1920x1080 before running verification\n";
            return 1;
        }
        return 0;
    }
    if (argc != 1 || !environmentEquals("GITHUB_ACTIONS", "true") ||
        !environmentEquals("RUNNER_ENVIRONMENT", "github-hosted")) {
        std::cerr << "Display changes are restricted to disposable GitHub-hosted runners\n";
        return 2;
    }
    // Match the captured native Qt fixture; keep all geometry assertions intact.
    // Enumerate supported modes instead of fabricating driver-specific fields.
    DEVMODEW selected{};
    for (DWORD index = 0;; ++index) {
        DEVMODEW candidate{};
        candidate.dmSize = sizeof(candidate);
        if (!EnumDisplaySettingsW(nullptr, index, &candidate)) break;
        if (candidate.dmPelsWidth == 1920 && candidate.dmPelsHeight == 1080 &&
            candidate.dmBitsPerPel == 32 && candidate.dmDisplayOrientation == DMDO_DEFAULT) {
            selected = candidate;
            break;
        }
    }
    if (!selected.dmSize || ChangeDisplaySettingsW(&selected, CDS_TEST) != DISP_CHANGE_SUCCESSFUL ||
        ChangeDisplaySettingsW(&selected, 0) != DISP_CHANGE_SUCCESSFUL) {
        std::cerr << "Runner cannot provide the required native 1920x1080 test display\n";
        return 1;
    }
    // No CDS_UPDATEREGISTRY: this only changes the disposable session.
    const auto after = currentMode();
    std::cout << "Native display after: " << after.dmPelsWidth << 'x' << after.dmPelsHeight << '\n';
    return after.dmPelsWidth == 1920 && after.dmPelsHeight == 1080 &&
           GetSystemMetrics(SM_CXSCREEN) == 1920 && GetSystemMetrics(SM_CYSCREEN) == 1080 ? 0 : 1;
}
