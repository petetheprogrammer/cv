# Changelog

## Beta 0.4.20

- Start the pitch recorder on demand, wake idle worker threads on new work
  or shutdown and release preview buffers promptly. Recorded clips retain
  the same JPEG contents, checksums and file format.

- Pause JPEG encoding and transfer while Live view is hidden or behind another
  tab. Capture, recording and feedback keep running. Bundled scripts skip
  unrequested overlays and recorders avoid redundant frame copies.

- Batch the owner directory's PC summaries per page and combine profile
  reads on account details. The 50-account PostgreSQL fixture now uses five
  database commands instead of 54, with the same display limits and filters.

- Skip redundant controller repaints and format connection diagnostics only
  for the visible tab and selected transport. Report timestamps keep advancing.

- Reduced Live view traffic by sending the original JPEG with its frame
  metadata when supported. Older workers and desktops retain base64 support.
  Desktop previews now refresh on decode completion and skip hidden capture
  views. Unchanged script logs and read-only capture previews avoid extra work.
  Offline tests and benchmark details are in [the CV reference](docs/apollo-cv-api.md).

## Beta 0.4.19

- Published on the public Beta feed as signed sequence 20.

- Show generated button presses in the Controller panel and count observed
  Auto X Clicker taps. Application tests were skipped.

## Beta 0.4.18

- Published on the public Beta feed as signed sequence 19.

- Replace the Auto Fishing tile with Roblox Auto X Clicker. It repeats Xbox X
  through Titan Two or PS5 Cross through Titan Two or PS5 Remote Play. Minecraft
  fishing remains available as a legacy custom script. Tests were skipped.

- Published Beta 0.4.17 on the public Beta feed as signed sequence 18.

- Aim Engine startup displays percentage progress for capture, model delivery, controller preparation and local model loading.

- Improved Auto Green's outlined-bar tracking when court lines break up a deep shot's meter. Recovery checks the current white fill, notch, head and rails and works with an invisible green window.

- Fixed two Auto Green outline dropouts in local testing. A tiny green cap can now sit over a wide or slightly offset ribbon, and an acquired meter can move above the initial court search area. Both paths require current visible meter pixels.

- Published Beta 0.4.16 with charcoal surfaces and cloud-white text across the desktop and sign-in return page. Sky blue highlights primary actions and selections, and amber-red marks stop and error states. Script tiles have individual icons. An orbital horizon fills the idle preview until capture supplies a frame. The public Beta feed serves signed sequence 17.

- Increase the local Fast profile to up to 16 independent Python, CTest and
  backend workers within the shared CPU/RAM budget. Let four isolated offscreen
  fixtures overlap while native desktop tests retain their lock. Verify persistent
  tool environments in parallel, preserve compatible installed caches, skip
  redundant warm pip preparation, and cache embedded-module object compilation.
  Clarify worker budgets and bundle timings. All integrity/release gates and
  hosted worker limits remain; see `docs/local-ci.md` for measured component
  results and full-run limitations.

- Add a faster local verification scheduler: up to 16 compiler workers and eight
  backend processors, with independent stages overlapping inside shared CPU/RAM
  reservations. Preserve desktop/build resource exclusion, every release check,
  exact-artifact evidence and hosted limits. Show worker allocations and memory
  in local progress; isolate concurrent logs/exports and stop admitting work on
  failure while active test wrappers finish cleanup. Retain a Serial comparison profile. See `docs/local-ci.md` for limits
  and validation; a release speedup requires a full-run measurement.

- Redesign the private Apollo Admin workspace with dedicated navigation, readable
  customer/key tables, consistent forms, Eastern dates and responsive layouts.
  Show the actual assigned model separately from staged version selection;
  collapse registration, identifiers and destructive model actions. Keep customer
  sign-in pages, licensing rules and owner authorization unchanged. Local browser
  and backend validation are recorded in `docs/admin-workspace.md`; deployment is
  separate from this UI change.

- Add Fortnite to the live server-managed Aim Engine game catalog using the
  encrypted expanded v2 player model. Apollo 0.4.15 discovers it without an app
  update; existing script licensing and per-game settings apply. Model integrity,
  inference, owner registration/assignment and eight public download/boundary
  checks passed. Live Fortnite gameplay and device-licensed loading remain
  unverified. Existing Overwatch/MLB assignments and host services are preserved.

- Publish Beta 0.4.15 with server-managed encrypted model delivery and the
  Aim Engine Game selector. Deploy the exact-tested backend, register/assign
  the selected Overwatch 30k model and assign MLB Retro v4. Preserve separate
  script licenses, local inference and compatible tuning. Repair the private
  PROX Apollo Admin shortcut with guarded relay recovery. Full local release
  verification passed: 2,113 Python tests (5 optional skips), 96 CTests and
  303 backend tests. Host and PROX publication/model checks passed; real customer
  upgrade, licensed loading and gameplay remain unverified. No GitHub Actions.

- Add a server-driven Game dropdown to managed Aim Engine controls. Selecting a
  game checks its owner assignment and prepares verified cached/downloaded
  ciphertext; Start vision rechecks the assignment. Save aim settings per game,
  migrate existing Overwatch tuning once, preserve separate transport timing,
  and lock game switching during vision. Catalog discovery does not unlock any
  script; device-bound Aim Engine licensing still gates model/key access.
  Included in the verified 0.4.15 rollout documented above.

- Package the native model-assignment compatibility tester with its Qt runtime
  and launch it beside the existing licensing tester. Require all server contract
  files before launch. Cover standalone execution without developer DLL paths
  and rejection of missing test executables/contracts; retain signature checks.

- Fix model-staging verification when Windows PowerShell inherits a different
  PowerShell engine's module path: import its own inbox hash/file/JSON commands.
  Add a real foreign-module-path fixture and verify corruption/immutable-version
  failures report their intended cause. Preserve all model integrity checks.

- Implement 0.4.15 server-assigned encrypted model delivery: owner-managed immutable
  versions and assignments on the existing host, device-bound signed inventories,
  automatic verified downloads with progress, and old cache cleanup only after a
  successful replacement load. Preserve per-script licensing, local inference,
  compatible calibration tuning and owner Studio workflows. Managed customer
  packages omit encrypted weights; Auto Green's color tracker needs no download.
  Auto Swing uses its default target; Aim Engine now selects named games.
  Deployed in the 0.4.15 rollout above; real customer acceptance remains separate.

- Publish Beta 0.4.14 with the staged NetX layout, isolated batting camera
  profiles, compact pitching box and Strike Zone 2 HUD fixes, and pitching video
  only in the main Live view. Include path-free reviewed SZ2 Titan/Cross timing
  and PCI defaults for the exact v4 model, including its encrypted customer
  manifest; preserve saved tuning and Retro defaults. Keep SZ2 experimental:
  mixed-pitch timing, other hitters/difficulties and Remote Play need calibration.
  Full local release verification passed: 2101 Python tests
  (5 optional skips), 95 CTests and
  293 backend tests. Exact tested artifacts published as signed
  sequence 15; host and PROX public checks passed. Customer upgrade and
  broader gameplay accuracy remain separate. No GitHub Actions.

- Remove the duplicate live video from Assisted Pitching controls and show its
  existing capture in Apollo's main Live view. Preserve exclusive capture,
  tuning, observations and licensed output. Decode off the UI thread, clear
  stopped/stale video and omit batting overlays while pitching. Local-only update.

- Equip a private Strike Zone 2 PCI placement reference independently of swing
  timing. Six reviewed pitches fit one shared depth; four held-out forecasts
  reduce median placement mismatch from 128.3 to 21.2 px at 1080p. Clear this
  camera's trial X/Y offsets and preserve the -35 ms button correction. A fresh
  licensed Titan run with Guerrero recorded six Perfect/Perfects and seven Good
  contacts in 13 swings; mixed-pitch timing still leans Early. Local owner data
  only, with automatic output left off; no binary change or publication.

- Equip a private experimental Strike Zone 2 / Titan / Cross calibration in
  the local camera preview, preserving Retro and licensing. Use three reviewed
  raw-image contact references with explicit measurement/output provenance after
  noisy native-box references failed the existing exporter. Keep its gates
  unchanged. An initial -15 ms correction produced late swings; retain -35 ms
  after a separate normal licensed-engine trial produced nine Good timings and
  one Just Early in ten observed swings. Contact quality still varies with pitch
  placement; other pitch types, difficulties and Remote Play remain unverified.
  Stop owner tools, restore Universal slot 1 and leave output off. No publication.

- Fix the local Strike Zone 2 search guide and recover translucent HUD borders
  split by field lines while retaining four-side checks and ambiguity rejection.
  Keep native confirmation/held-zone behavior unchanged. Make the pitching box a
  fixed 8% x 10%, preserve its saved center and keep left-stick positioning;
  right-stick resizing remains available for the strike zone. Preserve adjusted
  camera guides and saved alignment choices. Local replay improves from zero
  to 59 raw candidates over 136 sampled frames; this is not an accuracy score.
  Seven focused desktop suites, 149 Python tests, 15 model-crypto tests and
  24-module embedded-runtime checks passed. Update the separate local preview
  and verify a confirmed live zone plus the compact box at about 60 FPS.
  Automatic swings remain off pending SZ2 calibration. No public release.

- Stage Retro / Strike Zone 2 camera profiles in Auto Swing. Retain existing
  Retro settings and separate new-camera boxes, detector selection, crop, PCI
  corrections and timing by connection/model/button/difficulty. Keep switching
  unavailable during vision or box editing and output disarmed afterward.
  Require matching-camera calibration rather than silently reusing Retro
  measurements; the current detector can still preview the new camera. Supply
  equipped settings when opening the licensed MLB menu after a product switch.
  Six focused checks passed on the configured licensed preview after correcting
  a temporary JSON reference in the new test; the initial failed run is retained.
  Open the separate preview with live 1080p60 detection and output off pending
  new-camera calibration. Accuracy/calibration and gameplay remain unverified.
  The installed executable and public release are unchanged; no GitHub CI.

- Restyle NetX locally with Overview, Network and Timing tabs, compact metric
  cards, connection-state badges and a live 60-second PC RTT chart. Plot only
  valid measured replies, leaving gaps for timeouts, invalid values and sampling
  interruptions. Preserve monitoring opt-in, saved calibration and licensed
  timing/output gates. Four focused desktop suites passed in run 261103214142-ee9312;
  all three tabs fit at 330 px using native fonts. The isolated local preview
  is opened with controller connections disabled. Public 0.4.13 is unchanged.

- Publish Beta 0.4.13 with customer NetX traffic monitoring, calibrated one-time
  timing apply and experimental opt-in following. Keep Dataset Studio excluded.
  Opening/restoring NetX cannot start probes or timing changes; unstable readings
  pause following and manual/context changes disable it. Include the fresh
  visible-green-zone fadeaway fix and native release-point controls. Preserve
  script licensing, physical-hold/output gates and existing user tuning. Full
  local release verification passed: 2087 Python tests (5 optional skips),
  95 CTests and 293 backend tests. Exact tested artifacts published
  as signed sequence 14; host and PROX public checks passed. Customer upgrade
  and gameplay network-compensation acceptance remain separate. No GitHub Actions.

- Fix visible-green-zone flicker on moving fadeaway meters with two-to-four-pixel
  caps. Preserve fresh fill/notch/ambiguity validation and legacy detector defaults;
  use OR-pooled discovery with full-resolution refinement. The private recorded
  flickering interval improves from 73/120 to 120/120 detections; its median
  detector time falls from about 8.3 to 4.3 ms. Preserve the owner's timing tuning.
  Six focused Python files passed: 537 tests passed, 3 optional skips. Embedded
  runtime checks and a 120/120 replay through the installed worker passed.
  Install the local worker with rollback, preserving 55% / 4 ms tuning; live
  post-install shot accuracy remains unverified. No native package, licensing,
  public update or GitHub CI change.

- Stage owner-only NetX traffic monitoring with inbound/outbound byte and packet
  rates, local discard/error counters, and live meter processing/source-age
  readouts. Add explicit calibrated timing apply and opt-in bounded following;
  preserve next-shot settings and licensing/output gates, pause on unreliable
  readings, and avoid double-counting frame age. Customer tools remain withheld.
  Add explicit adapter selection so a shared PS5 Ethernet link can be measured
  independently of the ping target. Correct the MinGW Windows API target/header
  declarations after the initial build stopped before tests. Seven focused
  desktop suites passed in local run 261103182121-bafff5. Owner UI/runtime timing
  acceptance remains separate; no update installed or published by this change.

- Replace Auto Green in the owner's normal local Apollo for testing with the
  visible-green-zone candidate at 42% / 0 ms. Retain the prior app/profile for
  rollback. Verify the 24-module embedded runtime and register the matching
  signed Auto Green/Aim Engine descriptors after isolated restore rehearsal,
  preserving existing licenses, rows, schema and services. Verify the normal
  signed-in controls, licensed engine startup and live 1080p60 meter tracking.
  Controlled shot accuracy remains unverified. No public update, push or GitHub CI.

- Stage an opt-in visible-green-zone Auto Green detector and a native calibrated
  release-point percentage, with separate Titan/Remote Play values and next-shot
  changes. Preserve existing defaults, raw measurements, physical-hold gating
  and per-script licensing. A private center-court experiment produced three
  consecutive Excellent threes; wider court and normal customer acceptance
  remain unverified. Add pixel, native parity and control-persistence coverage.
  Five focused desktop CTests and 134 Python tests passed (3 optional skips).
  Universal was restored and confirmed active after private trials. The new
  customer controls remain staged; no publication or GitHub CI requested.

- Publish Beta 0.4.12: signed-in Start Vision/menu authorization keeps Account
  closed while the existing license checks finish. Preserve signed-out prompts,
  separate script permissions and manual Account access. Full local release
  verification passed: 2068 Python tests (5 optional skips),
  95 CTests and 293 backend tests. Exact tested artifacts were
  published as signed sequence 13; host and PROX public checks passed.
  Actual customer upgrade remains unverified. No GitHub Actions run.

- Keep Account closed when signed-in users start a script while its menu/license
  check is pending. Retain automatic sign-in prompts for signed-out users and
  avoid interrupting an existing browser login or saved-session restore. Manual
  Account access and all per-script authorization gates remain unchanged.
  Five focused desktop suites and installed smoke checks passed. The tested
  update is installed locally; a real signed-in menu check kept Account hidden.
  Included in the published Beta 0.4.12 update.

- Preserve remembered sign-in across IPv6 privacy-address changes within the
  same /64 network. New interactive sessions carry a signed binding version;
  IPv4 and older credentials retain exact-address checks. Preserve protected
  device proof, fixed seven-day expiry, revocation and per-script licensing.
  Eleven local policy tests passed. No desktop update or schema migration is
  required. Full local release checks passed (293 backend tests); exact
  tested backend deployed with restored-backup rehearsal and host/public checks.
  Fresh-login/reboot acceptance remains outstanding; no GitHub Actions run.

- Retry brief Windows sharing denials when atomically updating local test status
  and progress pages. Keep complete previous reports visible; persistent I/O
  errors still stop verification. Cover real Windows reader locks and bounded
  failure behavior. The interrupted 0.4.11 run remains failed; a fresh run is required.

- Correct the 0.4.11 Auto Swing package identity for clean LF release sources.
  The first release stopped safely at packaging because the preview descriptor
  was signed from CRLF files. Re-sign the exact compiled descriptor without
  weakening signature or source-identity checks. Preserve the existing preview
  registration; register the new version only after full local release checks.
  The replacement passed the full release checks and was registered before publication.

- Embed Assisted Pitching as a tab in Auto Swing and share one Apollo Universal Titan receiver across batting, pitching, Aim Engine, Auto Green and Auto Fishing. Mode changes cancel previous output while preserving per-script licenses and replay protections. Focused native, packaging and staged startup checks passed; live slot-1 installation and batting/pitching capture verified. Gameplay remains to be checked; no customer publication.

- Added local Assisted Pitching in Apollo: one-pass preview reading, R1/RB aim lock, licensed native playback and automatic Titan slot 1 preparation. No customer publication is implied.

- Restore R1/RB confirmation in the private Pitch Preview per the owner's
  correction. Keep confirmed aim fixed through left-stick release, rebound and
  later movement; retain R1/Circle/right-stick cancellation and stale-input stops.
  Pair with APPL/6 receiver v1.05 and preserve one-pass learning. Three focused
  CTests, 26 reader tests and staged smoke checks pass. Physical gameplay on this
  corrected build remains unverified; nothing is published.

- Keep the private Pitch Preview's last attempt/cancellation visible while the
  current readiness status changes. Record a bounded local input trace with the
  existing attempt event so physical R2 and stick-release issues can be diagnosed.
  Preserve controller/cancellation behavior; focused native checks and staged
  smoke verification pass. No customer release or new gameplay result is claimed.

- Change private assisted pitching to one observed timed route plus an independent
  cyan-target flick. Preserve partial reading while aiming; R2/RT locks and
  confirms the target without restarting learning. Replace two-loop/memory
  prerequisites, use analog-trigger hysteresis and APPL/5 receiver v1.04, retain
  stale-input and cancellation checks, and surface rejected-profile errors.
  Twenty-six reader tests and three focused CTests passed locally. A live
  one-pass prepared cycle started 160 ms after synthetic R2 confirmation and
  received Perfect / 97% accuracy. Physical R2 still needs user acceptance.
  Customer publication remains unchanged.

- Remember up to sixteen verified pitch drawings during a private preview
  session. Recognize a fresh complete drawing and short hold before reusing its
  timing, then direct the final movement at the live cyan ring. Refuse ambiguous
  matches; add Relearn pitches for changed pitchers/speeds. Extend interactive
  capture to six hours while retaining bounded memory, output deadlines and
  local-only status files. Thirty-four Python tests and three CTests passed.
  A live changed-target recall started in 945 ms and received Perfect release
  with 94% accuracy. Customer Apollo and publication remain unchanged.

- Shorten the private assisted-pitch wait by learning while the user aims,
  retaining verified motion when the cyan target moves, and validating fresh
  post-lock frames instead of discarding preparation. A prepared pitch needs
  a stable 120 ms target check and no demonstration-reset wait; unlearned pitches
  still require two matching loops. Keep menu/capture-loss invalidation and
  manual cancellation. Twenty-four Python tests and three CTests passed locally.
  A live prepared cycle started in 159 ms and received Perfect release (70%
  gesture accuracy). Add measured R1-to-motion latency to local diagnostics.
  No customer publication.

- Add manual assisted pitching to the private Pitch Preview: aim with the left
  stick, press R1/RB, then release the stick while Apollo holds that position,
  reads two fresh demonstrations and throws once. Preserve R1's pitch-menu
  action and require a new press for each pitch. Add cancellation, stale-input
  checks and the APPL/4 v1.03 receiver. Seventeen Python tests and three CTests
  passed locally. A live synthetic-R1 cycle held aim and achieved Perfect / 97%
  accuracy; a physical R1 press remains unverified. Nothing was published.

- Extend the private pitch-preview lab to follow the movable cyan release ring,
  read curved pitch paths and retain left-stick aim through pitching. Add local
  pitch records and separate drawing-duration/release tuning. Five Ohtani pitch
  types completed at varied locations; individual grades and failed attempts
  are documented in `docs/pinpoint-preview-lab.md`. Move status writes off the
  output loop and pause image painting during gestures. Keep the lab outside
  customer Apollo. Sixteen focused Python tests and three CTests passed locally.

- Add a private Pinpoint preview laboratory that reads two matching animated
  demonstrations and replays one bounded observed stick path through the
  separate Pitch Lab Titan receiver. Two corrected Ohtani four-seam practice
  attempts achieved Good release, 0.00 s timing error and 0-degree direction;
  gesture accuracy was 77% and 80%. Eight focused Python tests and three CTests
  passed. Keep the lab outside customer Apollo; other pitches, pitchers and
  transports remain unverified. See `docs/pinpoint-preview-lab.md`.

- Hide Pinpoint practice from Apollo's main menu while its pitching workflow is
  redesigned. Retain the implementation and saved settings; no automatic output.

## Unreleased

### Beta 0.4.11 publication - November 1, 2026

- Combine the screen-reading assisted pitcher with the customer startup fixes
  and loading indicator. Auto Swing now has Batting and Assisted Pitching tabs.
  The user selects the pitch and aims; R1/RB locks aim and performs the observed
  route with the live cyan-target finish. Pitching currently requires Titan Two.
- Built-in scripts share Apollo Universal in slot 1. Existing separate product
  licenses and automatic-output cancellation remain enforced. The registered
  `native-universal-20261029.1` descriptor and encrypted Retro v4 model are reused.
- The standalone motion was owner-tested; integrated capture, receiver setup
  and mode switching were verified locally. Universal-receiver gameplay and
  an actual customer upgrade are separate acceptance checks. All 2068 Python
  tests (5 optional skips), 95 CTests and 288 backend tests passed.
  Exact tested artifacts published as signed sequence 12; host and PROX public
  verification passed. No GitHub Actions run or backend/schema change.

### Script startup loading indicator - November 1, 2026

- Show an animated loading bar and current preparation stage in Scripts and
  script controls, including the wait for controller input after model loading.
  Pending stages tell users to wait; errors replace the animation and wait text.
- Add Cancel startup using the existing stop path. Preserve independent output
  enabling and all licensing, receiver, model and calibration requirements.
- Pending access says startup continues automatically; controller waiting also
  updates the Auto Swing control's explanation instead of requesting another Start.
- Four focused local CTests passed, including GUI regressions for delayed
  readiness, failures, recovery and cancellation. The local customer test copy
  was updated after normal Exit and passed installed smoke; the startup panel
  was visually checked with an isolated fixture. No GitHub CI or publication.

### Embedded-script Titan startup - November 1, 2026

- Fix Start vision silently skipping Titan slot-1 preparation for customer
  scripts compiled into the Python executable. Resolve their manifest entry and
  runtime identity while preserving exact matching for custom script paths.
- Add regressions for source-free install/activation, existing-receiver reuse,
  compiled aliases, separate installations and missing runtimes. Receiver
  bytecode and license requirements are unchanged; no customer publication.
- Four focused local CTests and installed smoke passed; physical Start vision
  automatically wrote/selected slot 1 and started vision with output off.
  Preserve the installed app's previously hidden Pinpoint practice menu.

### Seven-day sign-in backend deployed - November 1, 2026

- Deploy the retained Windows backend from `8508e8a`, local release run
  `261026232429-5e9cc3`, after the owner's explicit deployment approval. The
  exact package already passed all 288 backend tests, including fixed seven-day
  expiry, original one-day sessions, refresh rotation, product separation and
  live revocation. No rebuild, GitHub Actions run or desktop publication.
- The host switched from `187a03c` after a protected backup and isolated restore
  matched all 32 table snapshots. No migration, license/account mutation,
  signing-authority change, updater restart or Plex restart was performed.
- Post-deployment verification matched all 396 installed package files and
  confirmed private liveness/readiness. Host and independent PROX HTTPS checks
  passed for public sign-in and owner/health-route denial; the agent is healthy,
  enabled and has no pending operation or unresolved deployment journal.
- Compatible desktops need one fresh interactive login to obtain seven days;
  existing sessions retain their original deadlines. Actual customer login and
  PC-reboot restoration still require acceptance testing.

### Beta 0.4.10 publication - October 27, 2026

- Prepare the approved desktop update with one-click script/capture/controller
  startup, batting difficulty presets and the optional four-seam Pinpoint
  practice controls. Script output still needs explicit enabling.
- Include the exact `native-practice-20261026.1` Auto Swing descriptor already
  registered on the licensing host. Preserve the encrypted Retro v4 model,
  calibration, Aim Engine/Auto Green descriptors and update signing authority.
- Source `7945c49` passed all 20 selected desktop regressions. The versioned
  candidate passed 2039 Python tests (5 optional skips),
  92 CTests and 288 backend tests. Published exact
  tested artifacts as signed sequence 11; host and independent PROX public
  verification passed. No Actions run or backend/database change occurred.
- Seven-day sign-in negotiation is present in the client, but the unchanged
  live backend continues its one-day policy. This desktop publication does not
  deploy that separate backend change. Physical Pinpoint accuracy and the new
  difficulty timing still require practice testing.

### One-click script startup (local, unpublished) - October 26, 2026

- Make Start vision available before capture starts and share the same setup
  flow with Start MLB vision: check the selected license, wait for pending access,
  equip the script, open the selected camera, verify fresh frames, and prepare
  the correct Titan receiver in slot 1 before loading vision.
- Connect a paired PS5 Remote Play session once when selected. Preserve model,
  calibration and independent output-enable checks. Add visible progress and
  cancellation across access, camera setup and model loading; never substitute
  a different camera or revive a stopped request after a late response.
- Focused development checks passed: 335 CV-window assertions and 85 Titan/Remote
  startup assertions, plus compilation of the updated application entry point.
  They reuse unchanged verified dependencies. Fresh desktop run
  `261026212340-c796a0` at `7945c49` passed the build and all 20 selected CTests.
  Cover product switching, transport-change restart and
  cancellation during both loading and unloading. The currently open practice
  preview has not been replaced. No CI, backend update, new native package or
  public publication is part of this change.

### Seven-day remembered sign-in (local, unpublished) - October 26, 2026

- Extend new compatible desktop/backend sign-ins to a fixed seven days from
  interactive authentication. Add explicit lifetime capability negotiation so
  old desktops and existing one-day credentials retain their original deadlines.
- Preserve device/profile/IP binding, encrypted token storage, rotation/replay
  checks, sensitive-action reauthentication and independent script licensing.
  A longer login never extends a shorter license or makes refresh slide expiry.
- Add exact seven-day boundary, migration, multi-day resume, product separation
  and shorter-license regression cases. Both app and backend rollout are needed;
  no migration, backend rollout, CI or customer publication has occurred.
- Focused Windows backend verification at `c76a4a2` passed all 57 native-session,
  account-security and security tests against disposable local PostgreSQL.
  Desktop run `261026175450-05bcc7` at `609a8c6` passed the build and all 19
  selected CTests, including remembered sign-in. A separate local practice
  preview now contains the client changes; the backend still uses one day.

### Auto Swing difficulty presets (local, unpublished) - October 26, 2026

- Add All-Star, Hall of Fame and Legend selection with separate calibrated fine
  adjustments per model, swing button and connection. Switching disarms output;
  existing settings retain the All-Star baseline and startup remains disarmed.
- Apply the owner's provisional 100% / 83.5% / 67% tolerance scales to prediction
  uncertainty, stability, queued drift and late acceptance. Continue measuring
  actual pitch arrival; no fixed frame countdown or blanket early offset.
- Add native speed/uncertainty and profile-migration regressions. These are
  practice presets, not verified game timing windows or live-game accuracy.
  Focused local checks passed: 378 native trajectory/policy assertions and the
  complete Swing controls executable, including the new profile cases.
  Integrated desktop run `261026060303-0dfe43` at `f6e2b6a` also passed its build
  and all 18 selected CTests (zero skipped).
  See `docs/auto-swing-difficulty.md`. On October 26 the exact signed practice
  descriptor was registered after backup/restore and isolated rehearsal, and a
  separate preview was opened with the existing settings backed up. Existing
  licenses/services and the public release were preserved; gameplay is unverified.

### MLB 26 Pinpoint practice (local, unpublished) - October 26, 2026

- Add an exclusive Titan Two practice mode for one manually triggered four-seam
  gesture, with saved visual release-cue calibration and bounded timing.
- Add the embedded Apollo Pinpoint receiver, native lease enforcement, manual
  cancellation, stale-frame/timing stops and replay/TTL checks. Auto Swing keeps
  its existing behavior when pitching is closed; other script licenses do not
  unlock pitching. The new signed MLB descriptor was registered for the local
  difficulty/Pinpoint preview on October 26; existing licenses remain required.
- Add engine/receiver, controls and protected-runtime regression coverage.
  The final desktop build and 16 selected CTests passed, plus 10 controller
  distribution checks. See `docs/pinpoint-practice.md`; physical pitch accuracy and customer
  publication remain unverified.

### Beta 0.4.9 fixed Auto Swing confidence - October 21, 2026

- Equip Auto Swing with a fixed 4% detection threshold and remove its confidence
  slider and number field. Replace legacy saved thresholds on opening controls;
  reopening, console changes and transport changes keep 4% without arming output.
- Preserve model/calibration selection, timing and script licensing. The native
  engine is unchanged, so this release reuses the registered 0.4.8 Auto Swing
  descriptor and existing encrypted MLB model. Aim Engine confidence is unchanged.
- Add customer-controls coverage for new profiles, upgrades and settings changes.
  Full local release verification passed: 2039 Python tests
  (5 optional skips), 89 CTests and 280 backend tests.
  Published exact tested artifacts as signed sequence 10; host and independent
  PROX HTTPS checks passed. No Actions run or backend/database change occurred.
  Actual customer upgrade and gameplay remain separate acceptance checks.

### Beta 0.4.8 publication - October 19, 2026

- Publish the owner's approved customer release with retained MLB strike-zone
  alignment while editing the pitching box and embedded Apollo Python modules.
  Use the last customer release plus those completed changes; the experimental
  Xbox Remote Play tester and private Dataset Studio work remain separate.
- Advance the application version and refresh only the signed Auto Swing engine
  descriptor. Preserve the encrypted Retro v4 model, calibration, other script
  descriptors, customer settings, licensing and update authorities.
- Exact snapshot `f68be3f` passed all 22 local release stages: 2,039 Python tests
  passed (five optional skips), 89 CTests and 280 backend tests passed. The final
  package matched the tested archive file by file; no application rebuild.
- Register the matching descriptor after backup/restore and idempotence rehearsal,
  preserving all existing rows. Publish signed sequence 9 over private SSH;
  57 host HTTP checks and separate PROX signature/download-range checks passed.
  GitHub observation `7170782818` reports Published for 0.4.8. No Actions run,
  main merge, schema change or backend restart occurred. Installed Apollo stayed
  untouched; actual customer upgrade and gameplay remain acceptance checks.

### Local test filter command binding - October 19, 2026

- Keep CTest/Python filter arguments on the intended command when a workflow
  block ends in a newline. Preserve literal argument quoting and failure status.
- Document Control Room's Local tests section separately from GitHub activity
  and desktop publication. Preserve the original failed launcher receipt even
  though its desktop build and 93 CTests passed.
- All 14 local-runner regression tests passed, including actual argument binding
  in Windows PowerShell and PowerShell 7. A corrected desktop rerun is separate.

### Preserve MLB strike-zone alignment during pitching-box edits - October 19, 2026

- Keep the last confirmed automatic strike zone while entering, moving and
  saving the pitching box. Show that same zone in the customer preview, so the
  next pitch does not need another visible HUD rectangle after re-enabling.
- Keep swing/PCI output paused during editing and require explicit re-enabling.
  Discard incomplete confirmation across edits; actual strike-zone, model,
  capture-resolution, auto-mode and session changes still invalidate alignment.
- Local native regression checks, 144 Python tests and all 2,189 native/reference
  frame comparisons passed. Customer installation/gameplay and release packaging
  remain unverified; this native change requires a newly signed and registered
  engine descriptor before customer installation. No push or GitHub CI.

### Eight local Python test workers - October 17, 2026

- Raise standalone local Python verification to eight independent test processes,
  as requested. Preserve per-file settings/results, serialized nested scheduler
  and dashboard fixtures, and the two-test native CTest limit. Hosted defaults,
  release checks and publishing approvals are unchanged.
- Extend the concurrency regression to exercise two batches at both two and
  eight workers, preserve failures, and reject worker counts outside 1â€“8.
  Validation: 16 targeted tests and four subtests passed. A full local Python
  timing check uses the existing progress dashboard.

### Faster local development checks - October 17, 2026

- Default local checks to development mode with optional Python-file, desktop
  CTest and backend scopes; reserve complete operational checks and customer
  packaging for explicit Release mode. Preserve native/backend licensing
  contracts, exact committed-source receipts and all release-mode gates.
- Reuse hash-verified installed Python tool/test environments at stable paths
  when interpreter and dependency inputs match. Run independent Python test
  files in two isolated processes, with separate settings/results and strict
  failure/no-evidence handling. Retain eight build jobs and two test jobs.
- Show coverage in the progress page/Control Room and provide separate local
  development/release shortcuts. No GitHub run, deployment or app publication.
- Validation: 28 targeted checks plus six subtests, shell syntax checks, and
  source `d393c0f` passed the full Python suite locally (2,031 passed, five
  optional skips) in 66 seconds versus the previous 108 seconds. Real installed
  environment integrity/reuse took 6.41 seconds without an installation.
  Initial acceptance exposed long temporary paths and an overlapping loopback
  fixture; short per-file temp paths and serialized special fixtures resolved
  both. Full release packaging/native/backend verification was not rerun.

### Embedded customer Python modules - October 17, 2026

- Link all 23 Apollo-owned Cython modules into one isolated Python worker EXE;
  remove loose Apollo `.pyd` files while retaining third-party runtimes and the
  normal source-based development workflow. Preserve existing script identities,
  saved paths, worker isolation, per-script licensing and encrypted model access.
- Verify source/launcher/executable hashes during staging, reject leftover code,
  and include the executable in Titan compiler review identities. Add real
  embedded-runtime import, crypto, compiler, profile, entry-point and commercial
  boundary checks plus installer tampering/migration and script-selection UI fixtures.
- Source `2e03c8d` passed all 22 local stages: 2,022 Python tests (five optional
  skips), 89 CTests and 280 backend tests, plus customer packaging, encrypted-model
  defaults, native licensing contracts and isolated update/restart checks.
- Staged locally only. No GitHub Actions, push, installed customer update, host
  change or publication; physical gameplay and real customer upgrade remain
  separate acceptance checks.

### Beta 0.4.7 publication - October 16, 2026

- Prepare the connection selectors and fixed PCI defaults for Beta 0.4.7.
  Refresh only the signed Auto Swing descriptor to match its native engine;
  retain the existing Aim Engine, Auto Green and encrypted model identities.
- Release snapshot `133322a` passed all 22 local stages: 2,015 Python tests
  (five optional skips), 89 CTests and 280 backend tests. Its exact tested files
  were packaged and signed, and the matching Auto Swing descriptor registered
  after backup/restore and idempotence rehearsal. Existing rows were preserved.
- Published sequence 8 through private SSH with 57 host HTTP checks and separate
  PROX signature/download-range checks. The host reports Published. Backend,
  database, keys and adjacent services were preserved; only the Beta updater
  restarted. No Actions run or main merge; the source is saved on a release
  branch. This session did not install the update or verify customer gameplay.

### Console and connection choices - October 16, 2026

- Replace the repeated Titan headings with one Connection panel containing
  PS5/Xbox and Titan Two/Remote Play buttons. Remember the selection, migrate
  existing label preferences, retain saved PS5 pairing, and use the selected
  console for Auto Swing labels without a duplicate selector in script controls.
- Xbox selects Titan and disables unsupported Remote Play. Setup opens only the
  selected method; an unpaired PS5 opens its guide. Switching stops scripts and
  the old connection before applying changes, without arming output. Preserve
  licensing, separate timing, slot visibility and existing dock layout IDs.
- Local build, connection/setup checks, swing controls, offscreen/native layout
  tests and native Windows disconnected startup/restart checks passed. Reviewed
  rendered PS5/Titan/Xbox panels and setup screens. The initial offscreen app
  smoke failed its exact-size geometry assertion; the native Windows checks
  passed. No live controller test, installed-app replacement, CI or publication.

### Equip PCI ranges without sliders - October 16, 2026

- Use 85% horizontal and 86% vertical PCI range for new profiles and remove both
  range controls. Keep saved tuning active and persisted in the background;
  align native and Python fallbacks. Swing timing and license gates are unchanged.
- Local validation: 132 Python swing tests, native configuration and offscreen
  control tests passed; native/Python parity matched 61 scenarios and 2,189 frame
  decisions. No GitHub CI, installed-app replacement or publication performed.

### Xbox through Titan Two confirmation - October 16, 2026

- Record the owner's confirmation that Xbox works with Apollo through Titan Two.
  Update the compatibility reference and README; exact hardware/build details
  and individual acceptance checks were not supplied. Documentation only, with
  no new automated or physical tests performed.

### Private host remote shell - October 16, 2026

- Enable and verify owner-authorized SSH/SFTP from PROX to the existing host,
  using a pinned host key, a dedicated client key, and narrowly scoped LAN access.
  Password login and forwarding remain disabled; host services were preserved.
- Document direct operations, address-change limits and revocation in
  `docs/host-remote-shell.md`. No GitHub Actions or deployment-gate changes.

### Customer swing totals and Apollo versions - October 16, 2026

- Add owner-only per-account/per-device Auto Swing trigger totals, Apollo version
  filtering and Eastern-time report timestamps, with legacy diagnostic fallback.
- Count unique accepted scheduled commands for Titan Two and PS5 Remote Play;
  persist numeric retry counters and authenticate reports with device proof and
  the matching Auto Swing lease. No contact/hit or historical-swing claims.
- Add the additive CustomerActivity migration and update collection disclosures.
  Preserve per-script licensing and stop/delete reporting on sharing withdrawal.
- Local verification at `1548313` passed all 21 stages: 2,015 Python passes
  (5 optional skips), 89 CTests and 280 backend tests; owner-page browser and
  focused maintenance checks also passed. No GitHub Actions were used.
- Prepare customer version 0.4.6 with the pinned encrypted MLB model for the
  owner's approved rollout. Backend migration/deployment and desktop publication
  remain pending until independently verified on the host/public feed.
- Release snapshot `187a03c` passed all 22 local stages, including the encrypted
  model/defaults check: 2,015 Python passes (5 optional skips), 89 CTests and 280
  backend tests. A progress-file sharing violation interrupted the first attempt;
  its receipt/logs were retained and the interrupted build and remaining checks
  rerun against unchanged source. Five isolated schema transaction/retry/rollback
  checks also passed. Source is saved on a release branch without GitHub Actions;
  host execution and customer publication remain pending.
- Prepared signed Beta 0.4.6 / sequence 7 and the one-time backend/schema transfer;
  exact desktop reconstruction and a complete read-back of the 85.5 MB private
  GitHub transfer passed. Draft release `415383668` and the Desktop handoff are
  ready for host execution. This upload did not change the live backend/feed.
- Subsequently deployed exact commit `187a03c` and the additive migration over
  private SSH, with a 31-table backup/restore verification, repeat schema rehearsal
  and healthy scheduled backend reporting. Published Beta 0.4.6 / sequence 7;
  57 host HTTP checks and independent PROX manifest/signature/size/range checks
  passed. Corrected operational probe/account-ACL assumptions with a verified
  rollback before final publication; release bytes stayed unchanged. Customer
  upgrade/activity-upload acceptance remains unverified. No GitHub Actions used.

### Eight-character minimum for new accounts - October 16, 2026

- Lower signup validation and both password inputs from 12 to 8 characters;
  retain case, digit, symbol and confirmation requirements.
- Preserve existing passwords and sign-in sessions without a database migration
  or forced reset. Password resets keep the existing 12-character minimum.
- Validation: 56 focused account/security tests passed, followed by all 21 local
  verification stages: 2,015 Python passes (five optional skips), 87 CTests and
  271 backend passes with no backend skips. No GitHub Actions run was started.
- Deployed tested commit `bc3cb22` to the primary backend through the existing
  remote connection with owner authorization. Exact package verification, fresh
  backup/isolated restore, health and service-preservation checks passed; the
  public signup page and normal host heartbeat confirm the update. Main was not
  merged and the installed agent's future approval rules remain unchanged.

### Include the licensed MLB model in customer installers - October 15, 2026

- Equip the reviewed encrypted Retro v4 model on fresh customer profiles, with
  matching calibration and separate Titan / Remote Play timing. Preserve valid
  existing model selections and never restore automatic controller output.
- Use public inference metadata without owner training paths. Keep the original
  model/calibration pairing supported; the customer calibration changes only its
  manifest hash. Encrypted weights and DPAPI keys remain outside Git.
- Add optional local-verification model input: snapshot pinned encrypted bytes,
  stage only the approved model/manifest, test fresh Xbox defaults, then archive
  the exact bundle. No plaintext models, training checkpoints or vaults ship.
- Validation: all 22 local stages passed against `2086a03`: 2,015 Python tests
  passed (5 optional skips), all 87 CTests and 262 backend tests passed. The real
  encrypted input matched its inventory and passed fresh Xbox-profile selection.
  The compiled loader's CPU inference exactly matched the original, refused a
  missing key and rejected tampering without writing plaintext model files.
- Imported the single wrapped customer Auto Swing model through the authenticated
  private owner registry; its expected ID/hash is Available. Prepared Beta 0.4.5
  from the exact tested archive and verified the signed publication. The host
  restored its existing 0.4.4 feed; PROX verified the public manifest signature
  and installer HEAD. Live customer key issuance, clean-PC/real upgrade acceptance,
  Xbox gameplay and 0.4.5 publication remain pending. At preparation, no Actions
  run, source push or new publication had occurred. The host still requires GitHub
  evidence; local verification does not authorize bypassing its publication gate.
- The owner subsequently approved one manual 0.4.5 Beta publication without
  GitHub CI. Saved the exact tested source on a dedicated release branch and
  uploaded a private transport draft; a full read-back matched its SHA-256.
  The handoff preserves normal future agent gates. Host publication is pending;
  the approval/upload does not mean customer downloads have switched versions.
- Host completion received October 15: Beta 0.4.5 / sequence 6 is published and
  the scheduled agent reports healthy publication. PROX independently verified
  the public manifest with the existing pin, both artifact lengths, and six exact
  HTTPS byte ranges. No full remote artifact download or customer runtime/upgrade,
  live model-key load, or physical Xbox gameplay acceptance is claimed.

### Run the full verification suite locally - October 15, 2026

- Add a standalone PROX runner with an isolated committed checkout, disposable
  PostgreSQL, full Windows/Python/backend suites, native sign-in, migration and
  recovery checks, real updater tests and fresh desktop/backend contracts.
- Keep caches, logs and exact tested archives on PROX; no Actions job or artifact
  upload. Show live stage progress on a local page and in Control Room. Preserve
  eight compilation jobs, two CTests and the native interactive display checks.
- Local verification covers Windows, not Linux or physical gameplay. It records
  source and package hashes but does not authorize publishing; existing host
  release checks and source workflows are retained.
- Validation: 38 targeted tests and eight subtests passed, including real
  PowerShell 5/7 launcher checks. The installed Control Room displayed live
  local progress. The first complete run is in progress against `6b8b706`;
  this entry does not claim that the full suite has passed.

### Recover from PostgreSQL registry throttling in CI - October 13, 2026

- Move the disposable Linux test database out of automatic service initialization
  and into an explicit setup step. If ECR Public fails or times out, pull from
  Docker Hub with the identical PostgreSQL 17.11 SHA-256 pin and platform.
- Require a healthy loopback database and the expected server version before
  testing. Save startup failures and container logs with backend evidence, then
  remove only this run's labeled container and anonymous data volume.
- Preserve full PR tests, fresh main licensing contracts, backup/restore,
  migration checks, exact artifact verification and release approval gates.
- Local validation: 53 tests and 134 subtests passed. HTTPS index and linux/amd64
  manifest hashes matched on both registries. Real hosted Docker startup remains
  a CI check; no production database, account or host service was changed.

### Beta 0.4.5 release preparation - October 13, 2026

- Prepare the shared Titan timing, simplified Auto Swing controls and security
  fixes below as version 0.4.5. The owner authorized hybrid CI, merge after
  passing verification and immediate publication on October 13.
- Keep heavy Windows checks on PROX and backend/compatibility checks on GitHub.
  Promote only the exact verified main artifact through the existing signed
  manifest and host publication gates. Preparation is not evidence of publication.
- The previous 0.4.4 publication is complete. No backend schema or native script
  descriptor change is included in this batch. Clean-PC installation and actual
  tester gameplay remain distinct acceptance checks.

### Security review before tester onboarding - October 13, 2026

- Reject model references to network/device paths, traversal, alternate streams
  and redirected files before opening them. Feed ONNX Runtime the exact bounded
  bytes whose hash was checked; unsupported external tensor sidecars fail closed.
- Upgrade the Windows Qt kit from 6.10.3 to 6.11.3 and ONNX from 1.19.1 to 1.23.2
  for published security fixes. Preserve dependency checksums, update build and
  packaging paths, and include the Qt repository adapter in cache identities.
- Correct obsolete account/network/diagnostic claims in `SECURITY.md` and record
  findings, local verification and tester acceptance limits in
  [the security review](docs/security-review-2026-10-13.md).
- Local validation: 61 native tests across the main run and desktop rerun,
  118 backend security tests, actual native sign-in, 58 Python checks, ten cache
  checks and real CUDA inference passed. Updated Python lock and backend/update
  host NuGet audits reported no known vulnerabilities on the review date.
  All 23 customer modules compiled; 17 model-security checks also passed using
  the compiled `.pyd` loader.
  No push, GitHub CI, installation, deployment or publication for this change.

### Hide fixed Auto Swing timing controls - October 13, 2026

- Keep Calibrated timing adjustment visible while hiding the complete
  Button-to-contact lead, legacy Timing adjustment, Button hold, Late detection
  grace and Wait between swings rows. Also hide the disabled PCI contact
  adjustment and Capture delay for PCI rows.
- Preserve every existing value, default, bound, persistence key and worker
  setting in the background. Detection, swing-button and active PCI controls
  remain available; engine behavior and licensing are unchanged.
- Local Release build and the existing SwingControls/CV-window suites passed.
  Reviewed rendered Batting/PCI pages using isolated settings and inert scripts.
  Staged locally with shared Titan timing; no installation, push, CI or release.

### Share Titan timing between PlayStation and Xbox - October 13, 2026

- Use one Titan calibration registry for both consoles. The MLB selector now
  changes button labels; it preserves the equipped reference, swing button and
  timing adjustment. Switching labels still disarms output. The Retro default
  can equip on a fresh Xbox setup without pretending its pitches were measured
  on Xbox. Source measurement metadata remains unchanged.
- Migrate valid legacy PlayStation/Xbox settings on use, retaining their original
  copies. Prefer the previously selected console when entries conflict; preserve
  per-button baseline tuning and use shared saved values on subsequent loads.
  Remote Play retains separate timing. Model, capture and license gates remain.
- Local Release customer-configuration build, both SwingControls/CV-window CTests
  and isolated equipped-Retro acceptance passed, including fresh Xbox startup,
  all three legacy registry formats, restart and license denial. The acceptance
  reads the installed manifest without executing a model or sending input.
- Committed locally only; no installation, CI, push or publication for this
  change. Xbox authentication/output/gameplay remain unverified. This is separate
  from the frozen 0.4.4 publication; native engine and package identities unchanged.

### Clean staging-test junctions before the next CI checkout - October 12, 2026

- The staging-service safety test now removes its exact temporary junction in
  `finally`, including when an assertion fails. Its inert target files and test
  evidence remain. The installed checkout guard still rejects unexpected links.
- Repaired the inspected leftover from the previous PROX run by unlinking only
  that junction; verified target hashes and a link-free checkout afterward.
- Passed 25 local CI-policy/runner tests and 28 subtests, including real Windows
  success/failure cleanup checks. Full hybrid verification remains required.

### Correct owner-key timestamp verification - October 12, 2026

- Check each redeemed key's machine-readable UTC expiry independently of the
  dashboard's Eastern calendar date. The old UTC-date assertion failed during
  evening Eastern hours when UTC had already crossed midnight.
- Add rendered list/detail coverage with literal expected dates for EST/EDT,
  previous-day rollover and both occurrences of the autumn 1:30 AM hour.
  Authentication time stays unchanged; fixtures use disposable grant dates.
- Reproduced the original failure locally, then passed all 16 owner-key/report
  tests against isolated PostgreSQL. Production code, licensing deadlines and
  dashboard formatting are unchanged; the complete CI run remains required.

### Beta 0.4.4 release preparation - October 12, 2026

- Advance the desktop version for automatic Retro calibration and clearer
  disabled Auto Swing status. Preserve the Beta feed, trust pins, native script
  descriptors and reusable-runtime updater introduced in 0.4.3.
- Owner authorized hybrid verification, then merge and immediate publication on
  success. Windows build/tests use PROX; backend and compatibility jobs remain
  on GitHub. Publish only the exact successful main-verification artifact through
  the existing signed-manifest and desktop host approval workflow.
- This entry records preparation and authorization, not a passed CI run or live
  release. The separately prepared 0.4.3 artifact remains immutable.

### Equip MLB calibration automatically - staged locally, October 12, 2026

- Remove the calibration import/file section from Auto Swing controls; keep
  calibrated timing adjustment. Embed the reviewed Retro v4 PlayStation reference
  so a matching fresh profile needs no manual calibration-file selection.
- Preserve valid saved profiles and per-button tuning. New Titan and Remote Play
  profiles use separate +27 ms / +40 ms defaults; recover missing default copies
  without arming output. Other models and Xbox do not inherit this calibration.
- Preserve model/capture/license checks and keep disabled-control explanations
  visible instead of overwriting them with generic native preview status.
- Local customer build, SwingControls/CV-window regressions and isolated acceptance
  with the installed Retro model passed. No new gameplay test, CI, push or release;
  this is separate from the frozen 0.4.3 publication and current customer install.

### Beta 0.4.3 owner-authorized local release - October 12, 2026

- Advance the desktop version for reusable GPU-library update downloads.
- The owner explicitly authorized merging and publishing this version without
  GitHub CI. Record the local build/tests and signed artifact hashes separately;
  do not describe this release as CI-verified or reuse an older verification run.
- This is a one-release exception. Normal CI and automated publication checks
  are unchanged. The installed host agent cannot accept a non-CI release, so
  publication and the range-capable origin upgrade require the owner's separate
  host session. Merge alone does not activate the release.

### Reuse GPU libraries during update downloads - staged locally, October 12, 2026

- Reconstruct the next full update from unchanged cached vision-runtime ZIP
  records and HTTPS ranges. Verify the complete signed package before installation;
  fall back to a full download on unsupported ranges/layouts or damaged cache.
- Add immutable single-range downloads to the update origin without changing
  manifest trust, public paths, publication approval, model or script licenses.
- Local real-package reconstruction transferred 44.2 MB instead of 2.13 GB
  (97.9% less) with the exact approved SHA-256. New downloader/origin regressions
  and isolated Windows updater fixtures cover reconstruction, corruption,
  cancellation, full-download fallback and restart; see the verification guide.
- Not activated: needs owner-authorized CI, a reviewed origin-service upgrade
  and a new desktop release. First installs and older-client transition updates
  remain full downloads; release storage and installed disk use are unchanged.

### Beta 0.4.2 desktop update preparation - October 12, 2026

- Advance the desktop version from 0.4.1 to 0.4.2 so installed Beta clients can
  recognize the styled sign-in return page as a newer release. Keep the existing
  Beta feed, trust pins and signed native script descriptors.
- The current customer install stays on 0.4.1 until the exact verified desktop
  artifact is packaged, signed and published through Desktop releases. CI and
  merging alone do not publish an update; no in-session forced restart is added.

### Styled sign-in return page - staged locally, October 12, 2026

- Replace the plain browser callback with Apollo branding, a dark responsive
  layout, browser-to-app illustration and clear Account/retry instructions.
  The page confirms receipt only; account and script-license verification still
  finish in Apollo through the existing sign-in flow.
- Embed styles, illustrations and the existing app icon in the callback response;
  no external assets, JavaScript or new browser-to-app launch mechanism.
- Local validation: changed AccountClient translation unit compile check and
  actual Qt loopback callback passed. Chromium previews at desktop, 320px and
  200% CSS zoom passed without JavaScript, external requests or horizontal
  overflow; screenshots were visually reviewed.
- Source staged only. No CI, push, installed-app replacement or desktop release;
  updating the backend alone does not change this desktop-generated page.

### Recover full host observation records - staged locally, October 12, 2026

- Backend and desktop publication agents create a replacement observation when
  GitHub explicitly rejects a full deployment-status record. Preserve historical
  reports, commit/host identity, queues, pause state and all approval boundaries.
- Rotate at most once per poll; never rotate on unrelated validation, permission
  or uncertain network errors. Failed replacement status writes retain their new
  record without claiming fresh health, allowing the next poll to recover.
- Local validation: 11 new reporting regressions, 7 host-operation checks,
  15 host-agent fixtures, 9 desktop publication checks, 9 desktop-agent fixtures,
  and 64 Python checks / 36 subtests passed, including actual Windows PowerShell
  handling of loopback HTTP errors. No production or GitHub mutations occurred.
- Installed agents still need the reviewed reporting-file update after approved
  CI/merge. No push, CI, host repair, backend deployment, schema maintenance or
  native package registration has been performed by this change.

### Optional PROX Windows CI runner - October 12, 2026

- Add an owner/private-repository-only PROX runner option with a hosted override;
  keep every required test, exact-source artifact check and deployment approval.
- The owner's existing, non-elevated Windows session uses a separate checkout, verified
  local dependency copies and compiler cache, and up to eight compilation jobs.
  Tests stay at two jobs. Never change the local display or run CI as admin.
- Add guarded tool setup, unused-account migration, SID checks, routing/cache regressions
  and `docs/local-ci.md`. No account switching; native test windows may appear.
  Local validation passed 39 tests / 123 subtests, PowerShell syntax checks and
  the compiled read-only 1920x1080 desktop probe. Official ZIP hashes and the
  Python signature passed verification. Current-session migration, the installed
  preflight and GitHub online/idle registration were verified on PROX; the unused
  account was disabled and the temporary registration ticket removed.
  Rollout still requires a passing full Actions run and selecting local routing;
  workflow changes alone do not activate the runner or establish a speedup.

### Beta release approval fix - staged locally, October 12, 2026

- Scope draft-access permission to the owner-dispatched desktop approval job on
  main; keep PR verification and host permissions unchanged and reject GitHub
  writes from the approval CLI.
- Correct Actions artifact content negotiation (the old request reproducibly
  returned HTTP 415), preserving release-asset downloads, credential-free storage
  redirects, size limits and exact tested-artifact/signature checks.
- Show the failing preparation stage and safe HTTP diagnostics. Initial request
  validation no longer claims that the package signature has already passed.
- Local regression checks and real read-only release/Actions downloads with
  SHA-256 verification passed. The original hosted error hid its HTTP details;
  corrected hosted approval, CI/merge and host installation remain pending.
  No push, workflow dispatch, host change or draft republishing performed.

### Beta delivery preparation - staged locally, October 11, 2026

- Configure 0.4.1 Beta for `updates-beta.sleetvision.com`, preserving separate
  update, lease and package authorities. Bundle a hash-pinned portable Python
  runtime and verified public descriptors for all three licensed native scripts.
- Add reviewed desktop publishing in Control Room, including Eastern-time
  scheduling, pause/resume/cancel, private draft transport, exact tested-artifact
  checks and a separate host publication/recovery agent. Existing backend
  deployment remains independent. See `docs/desktop-delivery.md` for activation.
- Local build, affected native suites, compiled portable-runtime/GPU checks,
  offline publication/agent tests and browser acceptance passed. Public route,
  host setup, CI/merge, native package registration and clean-PC upgrades remain
  pending; the running preview and live host were not changed.

### Output sequence display cleanup - staged locally, October 11, 2026

- Remove received/report sequence numbers from Output's Connection tab for
  Titan and PS5 Remote Play. Internal sequence handling is unchanged.
- Release build and staged desktop smoke passed.
- Local staging only; no push, CI, host changes or installed-app replacement.

### Bottom-left Controller default - staged locally, October 11, 2026

- Put Controller below Files in the default workspace, visible alongside Live
  view. Reset layout restores this arrangement; existing saved layouts retain
  their positions and sizes.
- Release build, both workspace layout suites, and staged desktop smoke/restart
  passed; the rendered default workspace was visually checked.
- Local staging only; no push, CI, host changes or installed-app replacement.

### MLB controls cleanup and lower confidence - staged locally, October 11, 2026

- Keep the Auto Swing controls open when Start MLB vision selects or starts the
  script; repeated starts preserve capture, and denied starts remain visible.
  Menu revocation still hides the window and disarms output.
- Remove the model path/picker from these controls while restoring the existing
  saved model and calibration internally. Preserve model validation and the
  restriction on switching models during vision or box editing.
- Allow 1â€“95% detection confidence in one-percent steps across the UI, customer
  detector, owner prototype and native engine, including saved low values.
- Release build, five native/UI/parity suites, 142 Python tests, 23 compiled-module
  checks and staged desktop smoke passed. A matching signed native package is
  staged; its new engine identity requires server registration before installation.
  Owner chose local staging: no push, CI, host change or installed-app replacement.

### Reuse identical PR verification on main - October 11, 2026

- Check the full tested PR merge tree, latest successful attempt, required jobs
  and immutable artifact digests before reusing desktop/backend test evidence
  after merge. Fall back to full verification when evidence is ineligible or
  unavailable. PR and manual runs continue testing fully.
- Preserve the tested desktop archive's bytes and release-readiness flags, publish
  a fresh exact-main backend, and require fresh backend/native licensing contracts.
  Keep existing host approval and artifact checks; no host-agent upgrade required.
- Link reused results in job summaries and retain source/run/digest receipts.
  Local validation: 40 focused tests / 128 subtests, workflow lint, two disposable
  backend contract tests and 14 native contract assertions passed; real artifact
  download/promotion rehearsal passed. Owner authorized PR/CI to adopt this as
  the standard workflow; activation requires successful verification and merge.
  Record the CI-on-request and no-chat-polling preferences in repository guidance.
  No production deployment is part of this change.

### Release integration review - October 11, 2026

- Load publication hashing/JSON commands from the executing PowerShell's inbox
  Utility module, avoiding inherited PowerShell 7 module paths in Windows CI.
  All 33 local publication checks passed across normal/restricted module lookup;
  rejection tests now require the intended validation error, not just any failure.
- Handle the PS5 protocol's 128-bit GMAC nonce on older Windows CNG providers
  using standard GHASH and Windows AES. Preserve wire tags and add independent
  full-tag vectors covering empty, partial, aligned and maximum-size messages.
- Recognize compiled customer scripts when selecting the Remote Play receiver,
  preserving separate Auto Swing, Aim Engine and Auto Green profiles. Add
  regression coverage for source/compiled paths and unsupported files.
- Submit the accumulated local preview, remembered sign-in, encrypted-model
  licensing and unsigned beta updater work for CI and main review. Earlier
  local-only entries below record their original validation checkpoints;
  merging this code does not migrate or deploy the host, register models or
  publish a customer desktop release.
- Local Release build and all 60 configured C++/UI suites passed. Backend
  integration, native browser sign-in and maintenance checks passed in disposable
  PostgreSQL; packaging/workflow checks and all nine model-crypto checks passed.
  GitHub's full verification remains the merge gate.

### Self-hosted unsigned beta updates - local implementation, October 11, 2026

- Add explicit beta packaging without Windows publisher signing, while retaining
  pinned release signatures, HTTPS, checksums, compiled Python/model privacy
  gates and separation from private/stable releases. Verify both package and
  Setup against the candidate before preparing immutable publication files.
- Add read-only native manifest verification and explicit beta origin mode.
  One-time beta host setup accepts prepublished binaries, avoiding host builds
  and preserving the private updater and licensing services. Nothing is hosted
  or uploaded automatically; no root certificate is installed.
- Local two-version unsigned update/restart, startup gate, tamper/cancel/active
  work guards, 55 packaging checks, 22 origin checks, two C++ suites and actual
  isolated HTTP download/restart passed. See `docs/unsigned-beta-updates.md` for
  pending release configuration, clean-PC acceptance and hosting activation.
  No push, GitHub CI or production change was performed.

### Model encryption and compiled customer Python - local staging, October 11, 2026

- Add authenticated Apollo `.ennx` model copies, individual keys protected in an
  owner DPAPI vault, RSA-wrapped owner registration, and a protected backend model
  registry. Key release requires the matching script entitlement, active device
  and current run lease. Add the `ProtectedModelKeys` migration; production
  deployment and model registration remain pending.
- Load authenticated ONNX bytes in memory through cancellable worker IPC; keep
  exact manifest bytes so existing calibration identities remain valid. Preserve
  all original owner models/checkpoints and keep private archives out of customer
  key registration. Existing output licensing rules remain in effect.
- Compile the 23 bundled Apollo Python modules to CPython 3.12 x64 `.pyd`, retain
  module/source hashes, adapt script and Titan helper loading, and reject source
  or plaintext model leakage at final packaging. Keep owner development sources
  and third-party runtime modules intact.
- Local backend, C++/Python, compiled-bundle and real-model equivalence checks
  passed; see `docs/model-and-python-protection.md`. Encryption and compilation
  do not prevent extraction from an authorized customer's memory. No CI, push or
  live backend changes were authorized for this step.

### Connection panel cleanup - local preview, October 11, 2026

- Remove the Script readiness heading and Connection/Controller/License/Model/
  Timing/Vision summary from the connection panel, plus its display-only refresh
  work. Update setup guidance to point to script selection. Script controls and
  connection status continue to show their existing messages and enforce access.
- Release build, four existing local UI suites and packaged startup smoke passed;
  the rendered Remote Play panel was checked. Local-only UI update; no backend
  change, push or GitHub CI requested.

### Remembered sign-in - local implementation, October 11, 2026

- Remember native sign-in for a fixed 24 hours using a rotating refresh token
  encrypted for the current Windows user. Require the same protected device
  key, server-observed public IP and stable PC-details digest; show the local
  expiry in Account. Ordinary closure retains it; Sign out forgets it.
- Add signed resume for an existing registered PC without registration,
  activation, transfer, redemption or automatic script startup. Keep separate
  Auto Swing/Aim Engine/Auto Green entitlements, fresh menu/run authorizations,
  revocation and sensitive-operation recent-login checks. Refresh does not
  extend the original deadline. Reject expiry, invalid credentials and changed
  details; retain bounded encrypted credentials across temporary outages.
- No database migration or signing-key change. Updated clients on older servers
  keep interactive sign-in until the backend enables the session contract;
  existing clients retain their previous policy. See the technical-profile
  policy for storage, compatibility and disclosure details.
- Local Release build and four desktop suites passed, including the 82-check
  encrypted-store/Qt reopen flow. The focused disposable-database backend run
  passed 37 tests covering expiry, IP/device mismatch, replay, account security,
  withdrawal, product isolation and revocation. Packaged disconnected startup
  passed; installed and reopened the isolated preview after a normal shutdown,
  preserving its settings and the separate owner executable. No push, GitHub CI
  or production backend deployment is included; live remembered sign-in remains
  unverified until the backend is released.

### First-launch device profile â€” local preview, October 11, 2026

- Prepare the protected device identity and an allowlisted technical profile
  asynchronously on ordinary first launch. Keep the unlinked profile in memory
  until verified sign-in/device registration and existing upload acceptance;
  attach only the server-registered device, preserving collection time.
- Preserve a pending startup scan across browser sign-in, discard it on cancel,
  sign-out or withdrawal, and prevent late results from reviving after another
  sign-in. Keep existing upload throttling and respect saved local withdrawal.
- Add a copy-ready Discord download disclosure and regression coverage for
  startup/account linking, cancellation, withdrawal, stale results, redaction,
  memory-only storage and asynchronous collector completion. No new backend
  endpoint, account acceptance bypass or cloud settings backup is introduced.
- The Release build, three targeted local suites, staged collector check and
  disconnected startup smoke passed. Installed in the isolated Remote Play
  preview with existing settings preserved. The Discord notice is prepared,
  not posted; no GitHub CI, push or host deployment was requested.

### Automatic Titan slot 1 startup â€” local preview, October 11, 2026

- Starting a bundled script with Titan selected connects the device, checks
  slot 1, installs its matching receiver when needed, equips slot 1 and waits
  for the verified running receiver before vision starts. Matching installed
  receivers are reused. The former automatic slot-3 destination is retained
  only in historical test records; existing slots are not migrated on update.
- Show the slot-1 replacement behavior beside Start vision. Keep Remote Play
  on its own receiver path, explicit Resources/drag-drop destinations intact,
  and all existing licensing, cancellation and flash-verification checks.
- Add regression coverage for the full disconnected-to-ready startup, an old
  matching receiver in slot 3, fixed slot-1 importer targeting independent of
  table selection, and the transport-specific UI notice. The Release build and
  four targeted local suites passed. Physical slot-1
  programming remains unverified for this change; no push or CI was requested.

### Connection setup and script readiness â€” local preview, October 11, 2026

- Give Titan Two and PS5 Remote Play distinct connection presentation. Hide
  Titan memory slots and setup actions in Remote Play, including after layout
  resets; restore the user's Titan slot visibility when switching back.
- Add guided native PS5 discovery, browser PlayStation account linking, pairing
  and a bounded manual-controller test inside Apollo. Reuse existing DPAPI
  pairings, offer explicit connect-after-save and optional one-attempt startup
  reconnect, and leave scripts disarmed after setup or reconnect.
- Show selected-script license, controller, model/detector, vision and timing
  readiness. Preserve separate Auto Swing calibration and Auto Green delay;
  also separate Aim Engine lead/smoothing by connection. Show imported Titan
  swing timing as a Remote Play baseline, not a measured Remote Play result.
- Local Release build and ten targeted suites passed. New browser sign-in and
  fresh pairing through the integrated wizard still need live user acceptance;
  prior native pairing and full-swing gameplay results remain separate evidence.
  No DLL migration, push, GitHub CI or host deployment is part of this change.

### Native PS5 Remote Play foundation â€” local work, October 10, 2026

- Start the owner's requested original protocol implementation with a bounded
  LAN discovery probe and original Apollo receiver/USB DualSense tests.
- Verify real PS5 discovery and native pairing locally; protect the newly issued
  pairing with current-user Windows DPAPI. Fix pairing discovery to bind UDP
  9295 and accept the console's bounded extended reply.
- Add strict HTTP framing, Windows CNG encryption, session negotiation and a
  bounded standalone encrypted control/heartbeat test. Seven local test suites
  passed, including NIST vectors and synthetic reference-client comparisons.
  Real encrypted control/heartbeat and UDP cookie negotiation passed October 11.
  Add bounded datagram framing, CNG ECDH and stream-crypto primitives with local
  malformed-input, tampering and synthetic reference comparisons. Real streaming
  key verification, authenticated metadata/ACKs and clean disconnect passed.
- Add an explicit wired DualSense manual test with authenticated feedback,
  bounded reliability, stale-input release and neutral stop. The user confirmed
  left/right input on the actual PS5 home screen; its two-minute session ended
  cleanly. Integrate a native output selector and existing licensed Swing/Aim/
  Green routing, with cancellation serialized through writes and separate Remote
  Play timing. Twelve native suites, licensing/control UI tests and staged smoke
  passed. A separate customer-mode local preview is staged; integrated gameplay,
  timing and live revocation acceptance remain pending. The installed app has
  not been replaced; no push, CI or host deployment occurred.
- Confirm the integrated preview's PS5 connection and customer Auto Swing
  entitlement after user redemption. Repair the local preview's missing capture
  runtime by linking its existing checked environment; gameplay and Remote Play
  timing still require acceptance. Live capture and licensed MLB detection now
  run in the preview; the matching v4 baseline is stored separately and the
  Auto Swing enable control is available for deliberate practice testing.
- Fix Remote Play check-swing interruption when delayed vision or an expired
  queued update cleared an active swing. Finish its original bounded hold while
  canceling waiting actions and PCI; retain immediate Stop/revocation, Circle,
  disconnect and profile-change cancellation. Duration/cancellation regressions,
  four targeted local suites and the Release build passed. The user confirmed
  full swings in the follow-up practice test; local sampled output holds are
  consistent with 600 ms. Initial scripted swings had mostly Good timing.
- Verify the scoped local recording helper against Sony's established session
  and reconnect; fix recognition of Windows' empty filter list. Record redacted
  protocol observations and limits in `docs/apollo-native-remote-play.md`.
  Captures stay local; no push or CI run.

### Host automation from PROX â€” local work, October 10, 2026

- Add reviewed Control Room approvals with immediate/Eastern scheduled timing,
  single-use previews and automatic host reports. The host never builds code.
- Add explicit compatible-schema maintenance and signed native metadata
  registration, consistent restore-tested backups, preservation checks,
  transactional/idempotent writes and interruption journals. No grant/key or
  owner/public-route bypass is added.
- Provide a verified-source Windows agent upgrade. The owner authorized push,
  CI and production rollout on October 10. Host-agent activation and live
  acceptance remain separate from a passing workflow or merge.
- Document the separate-house XPS as a proposed standby with tested off-site
  recovery and one writable database. No second host/failover is configured.

### Release candidate preparation - October 10, 2026

- Consolidate the recent local native-engine, model-library, control styling,
  account UI, Xbox-preview and owner-dashboard changes into one reviewable
  version. The owner has now authorized push/CI and immediate backend deployment
  after approved checks. Earlier local-only entries below describe their original
  implementation sessions, not the current deployment state.
- Preserve separate script keys, private owner routes and the existing deployment
  gates. A passing PR still needs merge and successful main-push verification.
  The host must register the two reviewed Aim/Green package hashes separately;
  automated backend deployment does not publish a customer desktop release.
- Physical Aim/Green gameplay/revocation, Xbox acceptance and customer update
  delivery remain outstanding. Keep `customerReleaseReady=false`.
- Make mocked queue-launcher tests independent of a developer's installed
  training runtime by using an isolated repository-shaped fixture. No training
  process is launched by these tests.

### Readable owner reports and separate script licenses - local work, October 10, 2026

- Replace the UUID-heavy report table with customer/PC cards, latest report per
  PC by default, email search, optional history and expandable device identifiers.
  Show readable Eastern dates with correct EST/EDT across owner reports, keys,
  accounts and sign-in checks; keep stored timestamps and expiry calculations UTC.
- Add separate Aim Engine and Auto Green products to key issuance, menu access
  and package-bound leases. Move aim tracking and meter release planning into
  native licensed execution; customer Python supplies bounded measurements only.
  Clear permissions on product switches and cancel output on denial or expiry.
- Local backend/browser tests, native authorization/controls/protocol tests and
  detector regressions passed. Native parity covers 431 reference scenarios and
  10,219 decisions. Three optional Python meter fixtures remain skipped.
- No push, GitHub CI, host deployment or live entitlement change. Live Aim/Green
  package registration and physical/gameplay/revocation acceptance are still
  required. Customer release readiness remains false; see
  `docs/licensed-products.md` for the deployment and acceptance sequence.

### MLB automatic-zone preview - local work, October 10, 2026

- Fix the customer Live view drawing the saved manual strike zone even after
  native automatic alignment confirmed a different rectangle. Draw the confirmed
  zone with the native 20% edge allowance, and distinguish searching, editing and
  manual mode with visible labels. Preserve the manual search guide, detection
  crop, raw feedback and licensed native execution.
- Reproduced the old overlay in regression tests; all nine local detector tests
  and four commercial-boundary tests pass. Installed the adapter locally and
  verified Live view progresses from the gray searching guide to a resized cyan
  confirmed zone against the running game. Vision was restarted with output
  left off; Apollo stayed signed in. No push, GitHub CI or backend change.

### MLB detector startup recovery - local work, October 10, 2026

- Fix rejected or empty detector feedback permanently clearing the native setup
  and leaving Auto Swing disabled with a misleading missing-model message.
  Retain validated configuration in memory, discard pending output and tracking,
  and recover only on fresh input for the matching model and settings revision.
- Recovery keeps swing and PCI output off until explicit enablement. Missing
  calibration, lease expiry, package verification and device binding still block
  execution. No model or calibration file is reread in the frame callback.
- Reproduced the stuck state in a regression test, then passed the local desktop
  build and four focused CTest suites, including recovery, neutral output,
  mismatched model, loading detector, missing calibration and lease expiry.
  Installed locally with the signed package unchanged. After fresh sign-in and
  capture startup, verified both Auto Swing controls become available in the
  running app; output was left off. Gameplay timing is still unverified.
  No push, GitHub CI or backend deployment.

### Script controls styling - local work, October 9, 2026

- Give Auto Swing, Aim Engine, Auto Green and Auto Fishing a shared dark theme
  with violet accents, section cards, clearer headings, status messages and
  distinct enabled, disabled, hover and focus states.
- Group detection and timing controls and improve spacing. Retain existing
  settings, calibration, licensing and controller behavior; no migration needed.
- The local desktop build and three focused CTest suites pass. Inspected isolated
  screenshots of all four panels, every Swing page and compact dialog sizes.
  Installed into the current local bundle and reopened normally with the same
  profile; the signed engine package is unchanged.
  No push, GitHub CI, backend deployment or physical-device verification.

### Xbox through Titan preview - local work, October 9, 2026

- Add Xbox labels to shared Titan controls and an in-app Xbox setup guide. Preserve
  existing wire/receiver IDs; label View on its actual touch-click slot.
- Add an MLB console selector with independent Xbox swing-button/calibrated-timing
  storage. Preserve PlayStation settings and disarm when changing consoles; never
  automatically reuse PlayStation timing on Xbox.
- The local desktop build and eight focused CTest suites pass. No Xbox hardware is available,
  so console authentication, input/output and gameplay remain unverified. Remote
  Play is a separate future feature. Installed into the current local bundle and
  reopened normally; the signed engine package is unchanged. No push or GitHub CI.

### Device-details UI removal - local work, October 9, 2026

- Remove the desktop Privacy & device details button and dialog for now. Keep
  contextual license transfer in Account with its existing confirmation.
- Preserve device identity, observed-IP recording, accepted technical-profile
  collection and consent enforcement. Browser privacy controls remain available;
  an existing local withdrawal still blocks sharing and has no reacceptance UI in
  this build. No stored settings or server behavior are changed.
- Local desktop build and all 45 account-dialog checks pass. Installed in the
  current local bundle after a normal app close and reopened using the same
  profile; the signed engine package is unchanged. No push or GitHub CI.

### Account window - local work, October 9, 2026

- Remove the desktop Support tab, ticket form and ticket-portal button; customer
  support is handled in Discord. Rename Account / Support to Account and present
  account controls directly. Preserve sign-in, license redemption, status and
  privacy/device controls. No server or stored support records are changed.
- The desktop build and 52 existing account-dialog checks passed. Installed the
  update in the current local bundle after a normal close; the registered engine
  package is unchanged. No push or GitHub CI is part of this change.

### Licensed native MLB implementation - local work, October 9, 2026

- Compile calibrated contact tracking, swing scheduling and PCI into Apollo;
  retain GPU detection as a measurements-only adapter. Verify matching signed
  package, device possession and run lease at the native execution boundary.
- Add explicit Start MLB vision and explain missing engine authorization/setup
  at the disabled checkbox. Preserve disarming, receiver and freshness checks.
- Add a local nonexportable-key package signer and bounded calibration evidence
  recording. Preserve model/calibration formats and the separate owner prototype.
- Validate 61 replay scenarios / 2,189 frame decisions plus local native, licensing,
  controls, CV-window and detection tests. Check the selected model's CUDA loading.
- Carry forward the existing local model-library filtering/deletion changes into
  this isolated test checkout; the original dirty workspace is unchanged.
- Recover the original Retro v4 calibration from the USB backup and verify its
  model fingerprint. Stage a separate licensed test app/profile with those saved
  settings; preserve the currently running installation and its settings.
- Eight relevant local CTests and the staged desktop smoke check pass. No push,
  CI or host deployment. The host subsequently reported signed test-package
  registration, and PROX verified the matching local hash. The user confirmed
  successful model loading and enabled Auto Swing through the licensed UI;
  application events confirm enablement. Actual pitch/timing acceptance remains
  pending; customerReleaseReady is false.

### Pull-request consolidation - October 9, 2026

- Integrate the pending compact workspace and slot-3 startup coordinator with
  current embedded controllers, licensed MLB settings and startup-update gates.
  Retain the newer MLB tabs and output checks instead of the older expandable UI.
  Built-in startup verifies embedded receiver identity and does not export source.
- Bring the Control Room dashboard into the current cached, parallel verification
  workflow while retaining the newer browser sign-in assertions.
- Recheck script authorization before Titan preparation and every pending step;
  cancel setup on revocation. Preserve the dedicated licensed Swing menu.
- Integrate the historical tunnel/staging provisioning helpers and run their inert
  fixture checks in the full CI pipeline. Retain the current backend test runner
  and update delivery implementation; do not restore old selective CI shortcuts.
- Update CPU test dependencies to pytest 9.1.1, ONNX Runtime 1.30.0, Ultralytics
  8.4.165 and the compatible PyTorch 2.14.0 / TorchVision 0.29.0 pair, including
  exact new transitive pins. Keep the separately locked CUDA annotation runtime
  at its verified 2.7.1 / 0.22.1 pair. Update bootstrap idna to 3.20.
- Fix the worker cleanup regression test to await the descendant process signal
  with a bounded deadline; do not assume Windows signals parent and child exits
  simultaneously. Keep the prompt-stop and no-leaked-child assertions.
- Separate the GUI IPC identity assertion from the 75 ms output-freshness gate
  tests, so hosted display/encoding load is not treated as a protocol failure.
  Preserve production expiry and all stale/released-input rejection checks.
- Fetch the CI PostgreSQL container from Docker's official ECR Public mirror
  after repeated Docker Hub rate limits. Keep the identical 17.11 content digest
  and all migration/backup verification; no registry credentials are required.
- These are source integrations; they do not deploy to the host, apply database
  migrations, install a customer desktop update or verify physical Titan behavior.

### Owner license-key overview - October 9, 2026

- Show customer email links, product, key ending, days added, status and access
  expiration in separate columns. Move record IDs and labeled UTC dates into
  key details, with an explicit revocation confirmation.
- Save future keys encrypted using the existing certificate-protected key ring;
  owners can reveal and copy them through an audited, antiforgery-protected POST.
  Keep public ingress, customer and missing-MFA access blocked. Older keys remain
  usable but cannot be recovered in full.
- Add a nullable recovery-copy column with migration/preservation tests. The
  application-only deployment agent still requires a separate schema rollout.

### Automatic Titan connection - October 9, 2026

- Connect normal desktop sessions to the discovered Titan Two automatically
  after the startup update gate. If initially absent, wait for discovery.
- Keep Disconnect final for that session; failed attempts use the existing
  error/retry controls. Never connect during no-hardware verification, device
  maintenance or update preparation, and keep capture/assistance opt-in.
- Cover connection scheduling, late attachment, maintenance, manual disconnect,
  duplicate sessions and hardware-free verification with isolated tests.

### Required updates at startup - October 9, 2026

- Check configured Setup installations before opening the desktop or starting
  hardware controls. A verified newer release offers Update or Exit, then
  downloads, verifies and restarts automatically when Update is selected.
- Open the installed version during an outage unless an update was already
  confirmed. Retain signed requirements across relaunch and metadata expiry;
  continue requiring fresh verification before download and installation.
- Test startup dismissal, offline recovery, failed downloads, expired/corrupt
  saved state, trusted withdrawal and a real isolated two-version restart.
  Manual in-session updates retain Later and existing safe-restart guards.

### PROX CI and deployment dashboard - October 9, 2026

- Add an Apollo Control Room desktop shortcut with a local browser dashboard
  for live GitHub workflow jobs/steps, main/PR/deployment filters, follow-latest,
  failures and direct live-console links. No chat session or AI calls required.
- Show public sign-in API reachability and distinguish a queued approval from
  an installed version. Import a redacted host receipt as an explicitly dated
  snapshot; publish a small validated schedule summary on future approvals.
- Keep credentials in the local helper and deployment controls in the existing
  GitHub workflow. Verify local-session/origin isolation, digest checks, stale
  results, credential redaction and browser behavior with isolated fixtures.
- Explain failed checks with the failing test, result counts, error/source
  excerpt, direct failed-step link and copyable report. Split backend restore,
  build, browser setup, tests and migration checks into distinct CI steps.
- Fix a browser sign-in test timeout by observing the committed redirect and
  visible signed-in page during website session setup, before the native flow.

### Public-host rollout checks - October 8, 2026

- Connect the explicitly authorized API testing hostname after successful hosted
  checks, restored host-local backup, owner MFA/email acceptance and HTTPS redirect
  verification. Preserve existing accounts/keys and updater Access; keep owner
  routes/database private. Record 17 public checks plus five encoded-path denials
  and provide the public PROX setup handoff. Real PROX acceptance remains pending.
- Preserve the existing Kestrel endpoint name during the public transition and
  preflight merged published defaults. A rejected activation recovered privately;
  regressions keep the two-loopback-listener guard intact.
- Add actual Qt/Chromium/ASP.NET PKCE token exchange and Windows CNG registration
  verification with disposable PostgreSQL, certificates, callback ports and
  settings; require it in Windows CI. No customer device key or diagnostics used.
- Add bounded owner-only sign-in request outcomes and a desktop support reference;
  retain only stage/status/time/random reference in memory for 20 minutes. Keep
  owner/MFA/ingress controls, and never retain credentials, full URLs or bodies.
- Replace the missing authenticator access-denied destination with a real 403
  page and clearer setup instructions; no password, MFA or lockout bypass.
- Fix BOM-bearing Windows console encodings corrupting binary tar/age input;
  test UTF-8/UTF-16 alongside allowlisting, short aliases and redirection rejection.
- Add a separate guarded public-origin transition using existing keys/accounts,
  restore evidence, unchanged private-upgrade guards and rollback. Public DNS and
  tunnel routing remain distinct owner-authorized operations. Off-PC backup is
  explicitly deferred again for production testing, not marked verified.

### Native sign-in browser redirect repair - October 8, 2026

- Fix Chromium blocking successful password/signup/MFA/profile POST redirects
  to Apollo's loopback callback. Return a same-origin continuation document and
  start a separate authorization GET, with a manual link fallback. Keep strict
  `form-action 'self'`, PKCE, state, antiforgery, device proof and account policy.
- Add required real-Chromium regression tests with disposable accounts, databases,
  certificates and callback ports, including JavaScript-disabled fallback. Pin
  the browser-test package/lockfile and install its matching browser in local/CI
  verification. No desktop binary, database schema or signing-key change.

### Browser-to-desktop sign-in clarification - October 7, 2026

- Stop showing website-cookie success above an unfinished native login, account
  creation, authenticator or technical-profile step. Native login now clearly
  asks the user to finish connecting Apollo; website-only sessions are labeled
  separately and never claim the desktop has authenticated.
- Show a pending sign-in heading and verification/PC-connection progress in the
  desktop. Preserve masked license drafts, cancellation, timeouts and all existing
  PKCE, state, recent-password, policy, device-proof and licensing checks.
- Add isolated regression coverage for an already-authenticated browser, wrong
  password retry, the full rendered-form/PKCE/device-registration handoff, code
  replay rejection and pending UI states. No database migration or key rotation.
- October 8: install the tested desktop/private backend with owner approval,
  verified recovery backup and controlled restart. Preserve records, keys, settings
  and adjacent services. Installed startup/layout checks pass; real user sign-in
  acceptance and the existing hosted encrypted-backup test failure remain open.

### License-key paste fix - October 7, 2026

- Keep the masked key field editable before/during browser sign-in and add an
  explicit Paste key button. Refreshes no longer erase a pending signed-out draft.
- Redemption still requires authenticated device-bound server validation. Drafts
  stay in memory only and clear on submission, explicit sign-out/cancel, session
  loss or closing the account dialog. Clipboard data is read only on user paste.
- Cover Ctrl+V, button paste, refresh preservation, anonymous submission denial
  and draft cleanup using synthetic data in an isolated test clipboard.

### Licensed MLB menu - October 7, 2026

- Add a compact modeless Auto Swing menu with General, Detection, Batting and PCI
  navigation, preserving existing settings and free/custom-script workflows.
- Require a server-signed, short-lived menu permission tied to active entitlement,
  account/device-key proof and current profile acceptance. Renew asynchronously;
  lock on expiry/sign-out without starting hardware or granting execution.
- Test denial, replay, device binding, withdrawal, expiry, UI navigation and real
  ASP.NET-to-native menu signatures. CI requires both menu and execution fixtures.
- Keep IP as a server-observed signal, not a fragile exact-match hardware lock.
  Commercial native execution and customer-release readiness remain blocked.

### Owner user directory - October 7, 2026

- Add a searchable, paginated owner-only Users & accounts directory, including
  accounts with no device registrations or support reports. Display account email,
  verification, role/status, created time and license/PC counts.
- Add individual account pages with license history, registered device IDs,
  authenticator/lockout status, profile-policy acceptance, linked Discord ID and
  support-ticket links. Use explicit display fields, audited reads, no-store
  responses, bounded results and existing private-ingress/owner-MFA protections.
- Never display passwords, hashes, stamps, reset tokens or full license keys;
  explain the existing customer-controlled email verification/password-reset flow.
  Viewing accounts sends no mail and changes no account credentials or permissions.
- Install the directory on the private backend after protected restore verification
  and Windows approval; preserve original records/keys and verify health/restart.
  No desktop update, public route or customer-release promotion.

### Simplified account and license setup - October 7, 2026

- Separate My account and Support; replace manual activation with license-key
  entry and atomic server redemption/device assignment. Retain proof of possession,
  one-PC rules, recent sign-in, rate limits and non-consuming conflict failures.
- Show the signed-in email clearly in Apollo and the browser, with return-to-app
  guidance and visible Sign out. Remove unfinished package/execution buttons.
- Move privacy withdrawal/deletion and Device ID to secondary details; show a
  confirmed device move only when another PC is linked. Preserve consent policy.
- Refresh account display every 30 minutes via asynchronous HTTPS, independently
  of unchanged short-lived signed leases, expiry shutdown and output cancellation.
- Install the matched, locally tested desktop/private backend after owner approval;
  verify controlled backend restart, unchanged records/keys/settings, installed
  bundle integrity and isolated desktop startup/restart. Retain the old bundle
  for rollback. No public rollout or finished commercial engine is claimed.

### Public-hosting preparation and manual keys - October 7, 2026

- Enable Resend on the owner-approved private backend after isolated database
  restore/migration verification. Preserve records, signing keys, non-mail settings
  and neighboring services; verify genuine health and a controlled restart.
- Fix Windows PowerShell atomic config replacement passing an empty backup path;
  add real replacement/rollback/ACL/locked-target coverage and temporary-file
  cleanup. Real inbox delivery and public deployment remain separate acceptance.
- Fix successful PowerShell safety suites leaking expected rejection exit codes
  into GitHub Actions. Add Windows runner-epilogue and assertion-failure regression
  coverage without relaxing any preflight checks.
- Isolate nested Windows PowerShell test processes from PowerShell 7 module paths;
  retain built-in security checks and add a foreign-module-path regression.
- Configure a verified sending-only Resend subdomain with owner-selected enforced
  TLS; preserve existing forwarding/website/tunnel records. Add masked local key
  entry, private DPAPI credential staging and an explicit simulated provider test.
  Backend activation and actual inbox delivery are separate verification steps.
- Add an owner-approved private mail activation helper using the guarded
  restore-tested backend upgrade, preserved config ACL/keys, controlled restarts
  and mail-config recovery. It never enables a public listener or route.
- Add random single-use access keys, owner issuance/revocation, browser/native
  redemption, account-bound expiry/extensions and shared Discord eligibility.
  Keep existing device proof, policy acceptance, package and lease boundaries.
- Prepare separate loopback HTTPS ingress/admin sockets, exact-host validation,
  trusted-proxy handling and fail-closed public startup requirements.
- Add Identity email verification/password recovery, encrypted bounded mail queue,
  owner authenticator/recovery codes and security-stamp revocation of native sessions.
- Add pinned age encrypted-backup export and inert roundtrip tests. No customer
  routes/deployment, off-PC backup destination or customer readiness is claimed:
  the owner deferred second-PC setup. See the sender-setup progress above.

### Private staging synchronization and onboarding - October 7, 2026

- Replace repetitive technical-profile text/prompts with a compact summary,
  expandable disclosure and a public policy page. Keep explicit unchecked
  acceptance, withdrawal/deletion and the exact field allowlist; a Discord
  notice does not silently authorize collection.
- Continue native PKCE sign-in immediately after account creation, and provide
  explicit current-policy acceptance for older/withdrawn accounts. Hide redundant
  desktop/portal acceptance controls without forgetting local withdrawal.
- Add protected full-database backup/isolated restore, migration/previous-binary
  compatibility checks and a guarded private staging-service upgrade. Preserve
  existing accounts/keys and loopback-only hosting; never deploy from CI.
- Fix verification shutdown hangs by keeping real HID discovery out of smoke,
  layout and no-hardware test modes. Reject conflicting hardware CLI options;
  normal device communication and controller behavior are unchanged.

### Local staging availability - October 7, 2026

- Restore the existing local licensing database/backend without replacing its
  release, accounts, configuration or keys; install separate least-privilege
  automatic Windows services with dependency ordering and restart-on-failure.
- Add read-only deployment validation, ten isolated preflight checks, and a
  readiness-gated Admin/Restart launcher for desktop shortcuts. Keep listeners
  loopback-only and preserve Cloudflare and update hosting. The restart-test
  elevation was cancelled; reboot/crash recovery remain unverified. This is not
  customer-release promotion.

### Private update integration â€” October 5, 2026

- Add explicit staging-only browser authentication for native HTTPS updates using
  the pinned official Cloudflare helper, protected throwaway credential profile,
  memory-only session forwarding, same-origin restrictions and cancellation.
- Prepare Microsoft Artifact Signing in private candidate packaging; verify final
  publisher/timestamp signatures and preserve pinned vendor bytes. Keep enrollment,
  live signing, clean-Windows installer acceptance and commercial promotion blocked
  until their actual requirements are met; no automatic release on a main push.
- Install the separate loopback update service and connect the owner-approved
  staging hostname behind Cloudflare Access/JWT enforcement. Verify service
  restart, exact fixture downloads and anonymous denial; customer installers
  and authenticated native HTTPS acceptance remain unfinished. Wait for actual
  HTTP readiness after service startup instead of relying on SCM state alone.
- Fix packaging invoked through PowerShell 7/Python/Windows PowerShell: load the
  running engine's inbox hashing/archive modules instead of resolving incompatible
  inherited module paths. Retain archive and checksum assertions; add inherited-
  environment and successful-extraction/distribution-guard regression coverage.
- Integrate the signed Velopack updater with hidden Dataset Studio/NetX and
  source-free controller distribution. Disarm/disconnect before replacement;
  failed apply never re-arms controller output.
- Require explicit private-test packaging while Windows signing is unavailable;
  reject unsafe ZIP entries and owner/internal-tool/controller source bundles.
  Separate stable/staging channels and retain all customer-readiness gates.
- Add a standalone, read-only ASP.NET update origin with loopback-only binding,
  immutable hash-checked allowlisted files, no directory/backend routes or
  request/credential logs. Add an opt-in LocalService installation script and
  isolated origin/restart/security tests. It is not deployed by CI.
- Document owner-only Cloudflare staging setup and remaining installer/signing/
  HTTPS acceptance. Only the approved update staging hostname is routed; no
  licensing exposure, production release, signing-key replacement or installed
  desktop update is made by this integration.

- Withhold Dataset Studio and NetX from normal/customer builds: no panels,
  menus, saved-layout reopening or CLI launch routes. Omit their implementations
  and training/annotation helpers from customer bundles; reject stale helper
  files at packaging. Keep private development tools behind an explicit Debug-only
  build option, without changing licensing. Preserve existing data, models and
  script settings, with regression tests for layout, startup and packaging.

### Local application updater â€” October 3, 2026

- Add **Apollo â†’ Check for updates**, concise release notes, download progress,
  cancellation and **Restart to update**. Save reviews and wait for active
  training, annotation, pitch recording and Titan programming before restarting.
- Verify signed, expiring release metadata and package SHA-256 before handing a
  full update to the pinned Velopack launcher. Preserve settings and external
  projects/models; refuse to overwrite development/ZIP copies.
- Add signing/candidate-packaging tools and an isolated two-version Windows
  update test in CI. Public HTTPS, Windows signing and customer runtime release
  readiness remain separate unfinished deployment steps. See [updates](docs/app-updates.md).

- Embed the four bundled Titan receivers as reproducibly compiled bytecode in
  Apollo and its native installer. Remove bundled GPC source exports and reject
  loose controller sources, includes, listings and bytecode during packaging.
- Add an ID-only resource drag/install path with offline image/installer checks,
  fresh slot review and existing safe cancellation. Preserve custom GPC imports
  and original private sources; no Titan programming is performed by tests.
  Source-free delivery is not encryption, paid-access enforcement or standalone
  subscription revocation; commercial release readiness remains blocked.

- Keep the verified setup bot visible in private Discord categories through a
  bot-member View Channel override, without granting Administrator or Subscriber.
  Add bounded, secret-free local failure diagnostics and expand setup coverage to
  70 checks; document owner repair for an already-created private category.
- Fix Discord setup to verify the selected Server ID and confirm its current
  display name instead of requiring an exact name. Correct Windows PowerShell
  REST-array handling for safe role/channel matching and idempotent retries;
  expand offline setup coverage to 42 checks.
- Prepare disabled-by-default SleetVision Discord linking and one shared
  Subscriber role, using verified paid-through subscriptions (not owner test
  grants). Preserve other roles; queue expiry/revocation/disconnect removals and
  retry outages/rate limits asynchronously.
- Use ASP.NET OAuth with account-bound one-use linking; persist no Discord tokens
  or messages. Add isolated backend/migration/transport security tests and setup
  documentation. No running deployment, payment launch or public-route change.
