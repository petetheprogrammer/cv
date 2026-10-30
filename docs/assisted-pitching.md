# Assisted Pitching in Apollo

Local integration of the owner-tested R1 prototype. Open Auto Swing > Assisted Pitching or Tools > Assisted Pitching. Start verifies the existing Auto Swing license, connects Titan Two, prepares/selects the embedded Assisted Pitch receiver in slot 1 and opens the selected capture card. Opening the panel stops other script output but never starts hardware setup or pitching by itself.

Select a pitch in MLB The Show 26 and aim. Apollo reads one timed preview pass while aiming. R1/RB locks the left-stick position and validates the live cyan target; the final straight flick follows that target. Releasing or moving the left stick after locking does not redirect the pitch. R1 again, Circle/B, right-stick movement or Stop cancels. After each completed pitch, a new pitch selection and fresh R1 press are required.

Drawing duration defaults to 1.20 and release correction to -50 ms, as in the tested private preview. Both remain local tuning options. The old fixed four-seam cue editor is replaced. Remote Play pitching is not supported. Closing the panel releases capture and output; Start MLB vision prepares the regular swing receiver again. The normal capture worker and pitching reader never intentionally open the same card together.

The route state machine is native C++; OpenCV supplies observations only. ProtectedExecution checks the matching Auto Swing run lease at every entry and cannot emit pitching output after stop, revocation or expiry. Fresh input/video, bounded routes, monotonic sequence numbers, per-lock observation epochs and receiver TTL limits remain enforced. The selected DirectShow device is freshly matched by native name/path before its index is passed to the reader; customer builds need no extra Python device-discovery dependency. The embedded Python executable allowlist includes the preview reader, so customer packaging does not require an exposed Python script.

Changing the engine identity requires a newly signed native Auto Swing descriptor and exact release metadata registration. It does not require a new entitlement or key redemption. Keep development bypass off. Build/install this integration locally; no public release or CI is requested by this task.

Validation: focused native route/session/controls/licensing tests and the existing reader suite cover this integration. The owner confirmed the standalone R1 prototype works on October 29, 2026. Integrated-app gameplay acceptance is a separate check; do not infer it from unit tests.
