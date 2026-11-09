# Third-party dependencies

## macOS Remote Play local preview

The separate `macos/` target dynamically links Homebrew Qt Base 6.12.0,
OpenSSL 4.1.0, SDL 3.4.10, FFmpeg 8.1.2 and Opus 1.6.1. `macos/package.py`
retains installed dependency licenses, Homebrew SBOMs and a version inventory
inside the app's `Contents/Resources/licenses`. Homebrew FFmpeg includes GPL
components; do not describe the installed aggregate as an LGPL-only build.
Qt uses its applicable LGPL/GPL/commercial component terms; OpenSSL uses
Apache-2.0, SDL uses zlib, and Opus retains its BSD-style/patent notices.
These local binaries are not a commercially cleared or notarized release.
Official source projects: https://code.qt.io/cgit/qt/qtbase.git/,
https://github.com/openssl/openssl, https://github.com/libsdl-org/SDL,
https://ffmpeg.org/, https://opus-codec.org/.

The new media packet parsing extends Apollo's existing reference-informed
protocol implementation using the same pinned chiaki-ng v1.10.0 source
(`0c4a45df0cae2af2ba2daef84e881850b07038a3`, upstream
`LicenseRef-AGPL-3.0-only-OpenSSL`). No Chiaki client/library is linked. See
`docs/apollo-macos-remote-play.md` and `docs/apollo-native-remote-play.md` for
the exact scope and outstanding distribution/provenance review.

Customer Apollo Python extensions are generated with Cython 3.3.0 (Apache-2.0).
The owner build tools are not bundled. The unchanged upstream license is retained
at `third_party/cython/LICENSE.txt` and installed as `licenses/Cython.txt`.
Source: https://github.com/cython/cython/tree/3.3.0.
License SHA-256: `9568a2b155e66ac3e0ba1fd80b52b827b9460e6cf6f233125e7cbca8e206ddc3`.

Dataset Studio uses a separate local SAM 3 runtime (PyTorch, Transformers,
Hugging Face Hub, OpenCV and dependencies), pinned in
`tools/annotation/requirements-win64.lock`. `tools/annotation/sam3_conversion.py`
contains Apache-2.0 conversion mappings/functions from Hugging Face Transformers
commit `22278df3198c4219f033f2a4b0931da3e5c21af4`; copyright headers are retained.
The user selected the public `1038lab/sam3` mirror's original safetensors weights;
the mirror retains Meta's SAM license. Model files remain in `.deps/models/sam3`,
with `SOURCE_README.md` and `apollo-download.json`, outside the desktop bundle.
The tokenizer comes from `openai/clip-vit-base-patch32` at the pinned revision
recorded in that receipt. See `docs/dataset-studio.md` for sources and hashes.

The optional aim runtime adds ONNX Runtime GPU 1.23.2, ONNX 1.19.1, NVIDIA CUDA 12
and cuDNN 9 wheels and their Python dependencies to the separate Apollo virtual
environment. Exact versions and official PyPI wheel hashes are retained in
`tools/aim/requirements-win64.lock`. Upstream licenses/notices remain in the
installed packages; these binaries are not copied into the desktop bundle.
[ONNX Runtime](https://github.com/microsoft/onnxruntime),
[ONNX](https://github.com/onnx/onnx),
[NVIDIA cuDNN](https://docs.nvidia.com/deeplearning/cudnn/installation/latest/windows.html).

The optional training utility calls separately installed Ultralytics/PyTorch.
Neither a trained Overwatch model nor the Roboflow dataset is bundled. The user's
local Overwatch version 2 export declares CC BY 4.0; its original README and
Roboflow attribution remain in `artifacts/datasets/overwatch-v2`.
Source: https://universe.roboflow.com/overwatch-qxknc/overwatch-vcenc/dataset/2.
Ultralytics publishes
AGPL/Enterprise terms covering its software and trained models; the ONNX file
format does not change those terms. Model acquisition/training and distribution
must retain their own provenance. [Ultralytics terms](https://www.ultralytics.com/license).

Apollo 0.4's original source is separate from its third-party runtime dependencies. No project-wide publication license has been selected on the user's behalf. This is a local development bundle, not a released installer.

- **Qt 6.10.3 qtbase**, dynamically linked Core/Gui/Widgets/**Network** and Qt platform/style/image plugins, obtained from the public Qt archive through aqtinstall. Network supplies the local named-pipe classes. Source and component licensing are available in the [Qt Base repository, v6.10.3](https://code.qt.io/cgit/qt/qtbase.git/tree/?h=v6.10.3). The SDK's `sbom` directory contains upstream component/license inventory, including bundled third-party code. Review applicable license obligations before distributing a release; retain replaceable Qt DLLs and the corresponding source/relink arrangements.
- **MinGW-w64 GCC 13.1 runtime**, obtained from Qt's public tools archive. Runtime/component notices are included in `.deps/Qt/Tools/mingw1310_64/licenses`. GCC runtime terms include the [GCC Runtime Library Exception](https://www.gnu.org/licenses/gcc-exception-3.1.html); component licenses differ.
- **aqtinstall 3.3.0 and Python packages**, development/bootstrap tools only; pinned in `tools/bootstrap-requirements.txt`. Project documentation: [aqtinstall](https://aqtinstall.readthedocs.io/en/stable/).
- **Windows system libraries**, including SetupAPI, HID, named pipes, Windows UI Automation, and the Windows UI/runtime, provided by Windows. Windows PowerShell hosts Apollo's original helper supervisor.
- **Wireshark 4.6.8 and USBPcap 1.5.4.0**, separately installed development tools for the user's authorized Titan USB investigation. They are not Apollo runtime dependencies and are not included in the application bundle. Original distributions and licensing: [Wireshark](https://www.wireshark.org/), [USBPcap](https://github.com/desowin/usbpcap). The original offline analyzer reads USBPcap's published capture-file format.

The **Apollo CV environment** is separate from all Gtuner compatibility dependencies. `tools/setup-cv.ps1` creates `.deps/ApolloPython` from a local Python 3.11+ interpreter (tested 3.12.10) and verifies pinned wheel hashes before installing NumPy **2.3.5** and opencv-python **4.13.0.92** (OpenCV 4.13.0). The interpreter and environment are not copied into `dist/Apollo`. Package/component notices remain in the environment's `Lib/site-packages/*dist-info` and `cv2` directories. Python's base installation retains its own license. Primary release metadata: [NumPy 2.3.5](https://pypi.org/project/numpy/2.3.5/), [opencv-python 4.13.0.92](https://pypi.org/project/opencv-python/4.13.0.92/). No Torch, ONNX Runtime or model weights are installed automatically.

The **optional Gtuner fallback** requires the following separate local dependencies; the default direct HID connection requires none of them. They remain under `.deps/GtunerIV` and `.deps/GtunerPython38`; deployment copies Apollo's original adapter/supervisor scripts into `dist/Apollo/bridge`, not these vendor/runtime directories. The GPC import feature also uses Gtuner, through a dedicated local `.deps/GtunerImport` copy, without using its Python runtime. No Gtuner DLL is linked or loaded into Apollo.

- **Gtuner IV 1.11**, executable file version 1.11.3.1, from the [official Titan Two downloads](https://www.consoletuner.com/titan-two-downloads/). Gtuner and its Gpython process execute the original Apollo adapter through the vendor's supported Python host. The vendor package contains its own dependencies and public input-reference headers; Apollo uses their published control identifiers. This local installation does not establish rights to repackage or redistribute the vendor software.
- **CPython 3.8.10, Windows x64**, the compatibility interpreter used by Gtuner. Upstream package and release information: [Python 3.8.10](https://www.python.org/downloads/release/python-3810/). Its license and bundled-component notices are retained at `.deps/GtunerPython38/LICENSE.txt`.
- **NumPy 1.19.5**, used by the Gtuner compatibility environment. Upstream source/license: [NumPy v1.19.5](https://github.com/numpy/numpy/tree/v1.19.5). Local notices are retained under `.deps/GtunerPython38/Lib/site-packages/numpy-1.19.5.dist-info/` and `numpy/LICENSE.txt`; bundled binary components have additional notices.
- **opencv-python 4.2.0.34 / OpenCV 4.2**, used by Gtuner's GCV host even though Apollo selects null video input. Package release: [opencv-python 4.2.0.34](https://pypi.org/project/opencv-python/4.2.0.34/). The installed wheel's packaging license is MIT; its OpenCV and bundled third-party notices are retained in `cv2/LICENSE.txt` and `cv2/LICENSE-3RD-PARTY.txt` under that same site-packages directory. Component terms are not interchangeable.

Gtuner's older compatibility Python/OpenCV stack is separate from Apollo's modern Python CV runtime. Helios binaries and assets are not dependencies. Apollo's adapter and local JSON framing are original project code. Its native Titan input protocol implementation derives from authorized USB observations. The local build script retains the Qt SBOM and compiler licenses with the desktop bundle; complete release notices, vendor distribution permissions, and source delivery remain release work.
## Velopack update runtime

Apollo's updater uses **Velopack 1.2.161**, MIT licensed. The unchanged generated
native C header and upstream license are retained at `third_party/velopack`.
`tools/prepare-updater.ps1` downloads the official SDK and optional `vpk` tool with
pinned SHA-256 verification. Only the Windows x64 native DLL ships with the
desktop; the packaging tool is development/CI tooling. Installed packages retain
the MIT notice at `licenses/Velopack.txt`.
Source/release: https://github.com/velopack/velopack/releases/tag/1.2.161.

## Private staging authentication helper

Configured private staging builds additionally carry Cloudflare's official
**cloudflared 2026.9.3** Windows x64 executable for interactive Access login,
renamed `cloudflared-access.exe`. It is not installed as a service. The binary
and Apache-2.0 license are SHA-256-pinned by `tools/prepare-update-access.ps1`;
CMake retains the upstream license as `licenses/Cloudflared.txt`. Stable builds
do not bundle this optional helper. Source and component notices:
https://github.com/cloudflare/cloudflared/tree/2026.9.3.
