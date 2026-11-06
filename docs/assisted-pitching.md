# Assisted Pitching in Apollo

Local integration of the owner-tested R1 prototype. Open Auto Swing and choose its Assisted Pitching tab. There is no separate pitching window or Tools entry. Start verifies the existing Auto Swing license, connects Titan Two, prepares/selects the embedded Apollo Universal receiver in slot 1 and opens the selected capture card. Selecting the Pitching tab stops other script output but never starts hardware setup or pitching by itself.

The controls contain setup, tuning and status only. Watch pitching in Apollo's
normal **Live view**; there is no duplicate video inside the controls menu. The
same exclusive pitching reader forwards its authorized JPEGs to the existing
background preview decoder. This does not open a second capture or alter pitch
observations, controller ownership or licensing. The four-FPS display clears
after one second without a fresh image and immediately on stop or mode exit;
controller freshness deadlines are unchanged. Batting-only box overlays are not
drawn over the pitching preview.

November 6 local verification: the four selected `pinpoint_controls`, `cv_window`,
`desktop_smoke` and `layout_restart` suites passed. The exact tested EXE was
installed in the separate camera preview. A live reader/display check confirmed
the controls have no video and Stop clears the main preview; no pitch was sent.
Saved pitching tuning and the owner's timing/PCI calibration were preserved.
No GitHub CI, push, backend change or public release occurred.

Select a pitch in MLB The Show 26 and aim. Apollo reads one timed preview pass while aiming. R1/RB locks the left-stick position and validates the live cyan target; the final straight flick follows that target. Releasing or moving the left stick after locking does not redirect the pitch. R1 again, Circle/B, right-stick movement or Stop cancels. After each completed pitch, a new pitch selection and fresh R1 press are required.

Drawing duration defaults to 1.20 and release correction to -50 ms, as in the tested private preview. Both remain local tuning options. The old fixed four-seam cue editor is replaced. Remote Play pitching is not supported. Leaving the Pitching tab or closing Auto Swing stops pitching and releases capture. Start MLB vision selects Batting and waits for the pitching reader to close. Both modes reuse Apollo Universal in slot 1 without reprogramming or reloading it. The normal capture worker and pitching reader never intentionally open the same card together.

The route state machine is native C++; OpenCV supplies observations only. ProtectedExecution checks the matching Auto Swing run lease at every entry and cannot emit pitching output after stop, revocation or expiry. Fresh input/video, bounded routes, monotonic sequence numbers, per-lock observation epochs and receiver TTL limits remain enforced. The selected DirectShow device is freshly matched by native name/path before its index is passed to the reader; customer builds need no extra Python device-discovery dependency. The embedded Python executable allowlist includes the preview reader, so customer packaging does not require an exposed Python script.

Changing the engine identity requires a newly signed native Auto Swing descriptor and exact release metadata registration. It does not require a new entitlement or key redemption. Keep development bypass off. The November 1 Beta 0.4.11 candidate uses the already registered universal descriptor; publication is owner-authorized after complete local release checks and exact-artifact verification. See [desktop delivery](desktop-delivery.md) for release status.

Validation: focused native route/session/controls/licensing tests and the existing reader suite cover this integration. The owner confirmed the standalone R1 prototype works on October 29, 2026. Integrated-app gameplay acceptance is a separate check; do not infer it from unit tests.

Local acceptance (October 29): 10 focused native suites, 26 reader tests, 7 embedding tests and 10 receiver packaging tests passed. Staged Apollo smoke verification confirms no internal tools; all three native descriptors match, and the embedded reader entry runs. The host registered native-assisted-20261029.1 after backup restoration, signature verification and idempotence checks, preserving existing rows, services, schema and agent state. The integrated window was opened and inspected; the real existing account obtained access, Titan slot 1 was automatically programmed/selected and live capture started from this panel. No pitch was triggered during this integration check; integrated gameplay remains to be checked.

## Universal Titan receiver

All four built-in resources and Assisted Pitching install the same embedded Apollo Universal v1.00 bytecode. A first start migrates slot 1 from an older receiver; subsequent feature starts verify and reuse it. Unknown resources cannot select it implicitly. Remote Play retains its existing protocol/identity adapters.

The universal receiver routes the original validated APSW/APAI/APMG/APFI/APPL packets to one handler at a time. A mode change requires a fresh neutral packet and cancels all prior pending controls. Per-feature sequence/action counters survive switching. Auto Green keeps a completed Square release latched until the physical button is released, even across modes. License entitlement checks remain separate in the native protected runtime; the receiver is transport, not a shared license.

Local verification (October 29): 15 selected native suites passed, including 227 direct universal-receiver checks and all five startup mappings. Ten receiver distribution tests passed. A live check exposed the former close-window routine being called during mode entry; the capture handoff now preserves the menu, with an additional 347-check CV-window regression pass and updated staged startup smoke.

The host registered `native-universal-20261029.1` after restored-backup rehearsal, signature/idempotence checks and preservation assertions. The existing account obtained access. Apollo programmed and verified Universal v1.00 (6,636 bytes) in Titan slot 1, then started real pitching capture. Batting vision subsequently loaded the saved MLB model and became ready without any additional programming job or receiver reload. Gameplay for the combined receiver is not yet claimed; no pitch or swing was triggered during this integration check.

The local Apollo desktop shortcut opens this integrated build. The old pitching shortcut also opens this same app's Auto Swing tab. The published customer installation and feed are unchanged. No CI, push or public release occurred.
