# Apollo plugin catalog API 1.0.0

This is an original Apollo schema and discovery implementation. It was designed from the project requirements; no Helios schema, binary interface, or private protocol is used. The current milestone discovers and validates metadata. It does not execute Python, load native DLLs, install dependencies, resolve dependency graphs, or give plugins access to devices or the network.

## Descriptor

Each plugin directory contains `plugin.json`. All fields below are mandatory; unknown top-level fields are rejected. Category and runtime names are case sensitive.

```json
{
  "id": "org.example.frame-diagnostic",
  "displayName": "Frame diagnostic",
  "version": "0.1.0",
  "apiVersion": "1.0.0",
  "category": "processing",
  "runtime": "python",
  "entrypoint": "worker.py",
  "architectures": ["x86_64"],
  "dependencies": [],
  "configurationSchema": {
    "type": "object",
    "properties": {},
    "additionalProperties": false
  },
  "requiredDevices": [],
  "capabilities": []
}
```

| Field | Meaning and validation |
| --- | --- |
| `id` | Stable lowercase dotted ID, at least three components, at most 128 characters. Each component begins with a letter; subsequent characters are letters, digits, or hyphens, except the first component permits no hyphens. The `apollo.*` namespace is reserved. |
| `displayName` | Human-readable name. Nonempty, at most 512 characters, no surrounding whitespace or ASCII control characters. |
| `version` | Semantic Versioning 2.0 syntax. Prerelease and build metadata are permitted; numeric prerelease identifiers cannot have leading zeroes. |
| `apiVersion` | Minimum required stable Apollo API. This host provides `1.0.0` and rejects other required versions, including a newer 1.x release or a different major. Build metadata is ignored for API matching. |
| `category` | One of `input`, `processing`, `output`, `capture`, `scripting`, `display`, `utility`. |
| `runtime` | `builtin`, `python`, or `native`. Runtime availability is separate from descriptor validity. |
| `entrypoint` | For Python/native, an existing regular file relative to the manifest directory, ending in `.py`/`.dll`. Forward slashes only; no drive prefix, alternate data stream, absolute path, empty component, `.` or `..` component, or trailing dot/space in a component. Canonical resolution must remain beneath the plugin directory; file symlinks and directory symlink escapes are rejected. For builtins, the compiled-in component ID. |
| `architectures` | Unique architecture names, currently `x86_64` and `arm64`. This Windows x64 build requires `x86_64` to be present. |
| `dependencies` | Unique IDs of other plugins; a plugin cannot depend on itself. Availability, version constraints, cycles, and activation order are not implemented yet. |
| `configurationSchema` | Object containing proposed configuration shape. Kept as metadata in this milestone; no JSON Schema draft compliance or instance validation is claimed. |
| `requiredDevices` | Unique descriptive device requirement strings. Discovery never connects to them. Device matching semantics will be versioned with the transport API. |
| `capabilities` | Unique values from the allowlist below. A declaration is a request, not consent or operating-system enforcement. |

Every string field is nonempty and bounded at 512 characters before more specific limits. Arrays contain at most 64 unique nonempty strings, each at most 256 characters, with no surrounding whitespace or ASCII control characters. The whole manifest is at most 64 KiB, 4,096 JSON values, and nesting depth 16 from the root. The root must be an object. JSON is parsed with Qt's JSON parser; duplicate object keys have Qt's last-value-wins behavior and should not be emitted by authors.

Discovery visits at most 1,024 directories, 8,192 directory entries, and 256 manifests, at directory depth 6 or less. Hidden entries and directory symlinks are not traversed. A diagnostic entry reports an incomplete catalog if a bound is reached. Results are sorted by manifest path after scanning. Every otherwise valid descriptor sharing a plugin ID is rejected, so discovery order cannot select a winner. A malformed plugin remains visible as a rejected entry with a reason and does not prevent discovery of its peers.

## Capabilities and execution boundary

| Declaration | Intended future access |
| --- | --- |
| `controller.input` | Read normalized controller state. |
| `controller.output` | Produce controller output; simulation and physical routing are distinct host decisions. |
| `keyboard.input` | Read explicitly enabled keyboard input. |
| `mouse.input` | Read explicitly enabled mouse input. |
| `video.capture` | Read enabled camera or capture frames. |
| `audio.capture` | Read enabled audio capture. |
| `filesystem.read` | Read host-authorized locations. |
| `filesystem.write` | Write host-authorized locations. |
| `network` | Use explicitly enabled network access. Disabled by default. |
| `gpu` | Use host-authorized GPU resources. |
| `subprocess` | Request host-authorized subprocess execution. |

The catalog grants none of these capabilities. Declaring `network` never enables networking. A process boundary alone is not a security sandbox, and a permission list alone does not restrict Windows system calls. Third-party activation must remain unavailable until the worker/host design provides actual isolation, resource bounds, permission enforcement, crash recovery, and explicit capability enablement. Native plugins must also be isolated if untrusted; loading an arbitrary DLL into the desktop process would bypass this boundary.

`valid == true` means the metadata is accepted and may be presented in the catalog. It does not mean trusted, loaded, running, or hardware compatible. The only current runnable components are original simulations compiled into Apollo, controlled by the host's existing simulation lifecycle. The two builtin descriptors are restricted to `apollo.input.simulated` with `controller.input`, and `apollo.output.simulated` with `controller.output`; they may not add dependencies, device requirements, or capabilities. Copying a descriptor does not add code to the application.

## C++ discovery interface

`src/plugins/catalog.h` exposes `Manifest`, `Entry`, `validateFile(path)`, and `discover(directory)` in `apollo::plugins`. The library depends only on Qt 6 Core. Each entry contains its absolute manifest path, parsed metadata when available, a validity flag, and a human-readable rejection reason. The UI should display untrusted strings as plain text, not rich text or executable links.

Before future activation, the host must reopen and revalidate the selected package and guard against changes between discovery and use. This catalog performs no later file use, so it does not claim to solve execution-time filesystem races, package provenance, signing, dependency installation, ABI compatibility, or malicious worker containment.

## Validation

`tests/unit/plugin_catalog_tests.cpp` is a standalone Qt Core executable. Link it with `src/plugins/catalog.cpp`, add `src` to include directories, and register the executable with CTest. It checks valid Python/native metadata without execution, malformed JSON and field types, required fields, API and architecture mismatch, semantic versions, unknown capabilities, path traversal, size/depth/node bounds, reserved builtin descriptors, duplicate IDs, continued discovery after rejection, missing directories, and directory-depth limits. Directory symlink tests run when the operating system permits creating the fixture; otherwise the test reports an explicit skip.
