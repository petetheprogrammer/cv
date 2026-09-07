# Third-party dependencies

Apollo's original source is separate from its third-party runtime dependencies. No project-wide publication license has been selected on the user's behalf. This milestone is a local development bundle, not a released installer.

- **Qt 6.10.3 qtbase**, dynamically linked Core/Gui/Widgets and Qt platform/style/image plugins, obtained from the public Qt archive through aqtinstall. Source and component licensing are available in the [Qt Base repository, v6.10.3](https://code.qt.io/cgit/qt/qtbase.git/tree/?h=v6.10.3). The SDK's `sbom` directory contains upstream component/license inventory, including bundled third-party code. Review all applicable license obligations before distributing a release; retain replaceable Qt DLLs and the corresponding source/relink arrangements.
- **MinGW-w64 GCC 13.1 runtime**, obtained from Qt's public tools archive. Runtime/component notices are included in `.deps/Qt/Tools/mingw1310_64/licenses`. GCC runtime terms include the [GCC Runtime Library Exception](https://www.gnu.org/licenses/gcc-exception-3.1.html); component licenses differ.
- **aqtinstall 3.3.0 and Python packages**, development/bootstrap tools only; pinned in `tools/bootstrap-requirements.txt`. Project documentation: [aqtinstall](https://aqtinstall.readthedocs.io/en/stable/).
- **Windows system libraries**, including SetupAPI, HID and the Windows UI/runtime, provided by Windows.

OpenCV and Python plugin runtimes are not bundled yet. Helios and Gtuner binaries are never used as Apollo dependencies. The local build script retains the Qt SBOM and compiler licenses with the bundle; complete release notices and source delivery are part of Phase 7.
