# ADR 0001: Independent project-local Windows kit

Date: 2026-09-07. Status: accepted for the development milestone.

## Context

The workspace was empty. CMake 3.29.2, Ninja 1.12.0, Git, Python 3.12.10, GCC 11.2 and a Strawberry compiler were present. No usable Qt development kit or modern Visual Studio C++ installation was found. The running reference has its own Qt runtime, which cannot become an Apollo dependency.

## Decision

Use C++20, Qt 6.10.3 qtbase and the matching Qt-distributed MinGW-w64 13.1 toolchain, downloaded through aqtinstall 3.3.0. Pin bootstrap Python packages, Qt version and compiler variant. Keep dependencies in ignored project-local directories. Use existing Python 3.12 only for dependency bootstrap; retain Python 3.11 as the planned worker runtime.

The available repository index listed Qt 6.11.2, but its Updates.xml checksum fetch failed using this aqt version. Qt 6.10.3 metadata and archives downloaded and validated successfully. This is a reproducible working pin, not an assertion that it is the newest release. Reassess the kit before production packaging.

## Alternatives

vcpkg/source-build Qt or MSVC 2022 would require a larger compiler/dependency setup. An interactive Qt installer would need an account or user involvement. The public archive workflow is sufficient for the current Widgets milestone.

## Consequences

No system-wide compiler/PATH changes and no reference binaries. Version pins and upstream archive checks are reproducible; byte-for-byte offline builds still need retained artifact hashes/mirrors. CMake/Ninja are documented prerequisites rather than downloaded dependencies. Future packaging must include complete applicable third-party notices and source/relink provisions.
