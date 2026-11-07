# Repository workflow

The owner requires documentation for every completed change. Push changes and
start GitHub CI only when the owner requests it.

- As of October 17, 2026, use focused local development checks during iteration:
  `tools/Start-LocalVerification.ps1 -Scope Python -PythonTest <file_tests.py>`
  or `-Scope Desktop -CTestRegex <pattern>`, or `-Scope Backend`. Omit the scope
  for all development checks. Select affected tests and shared contracts; use
  broader coverage for shared, licensing, packaging or uncertain changes.
  Use `-Mode Release` once for a release candidate, with reviewed customer model
  inputs where required. Publish its exact tested artifacts instead of rebuilding.
  A development pass is not full release evidence. After launching a long run,
  give the progress page and end the turn unless active debugging is necessary;
  the Control Room monitors it without a persistent chat.
  Use a clean committed source snapshot; do not start an
  Actions run merely to test a feature. Read `docs/local-ci.md` for retained
  evidence and platform coverage. A local pass is not authorization to bypass
  the existing host's GitHub release approval or artifact trust requirements.

- Update the relevant reference in `docs/` or README and add a concise entry to
  `CHANGELOG.md`. Explain behavior, compatibility or migration details, validation,
  and material limitations. Mark proposals as proposals.
- Run checks appropriate to the change. Report what actually passed; distinguish
  local tests, GitHub CI, and physical-device verification.
- Review the diff and commit the intended source/tests/documentation. When the
  owner authorizes CI, push the working branch and open a pull request. Do not
  force-push or include unrelated user changes. Once CI is queued, report its
  link and end the chat rather than keeping it open to poll for completion.
- Standard verification: PRs run the full suite. Main may reuse a successful PR
  only through the identical-source and artifact checks in
  `tools/ci_verification.py`; otherwise run full verification. Preserve fresh
  main backend packaging, licensing compatibility checks and owner approval.
  Never replace this with an unconditional skip of main verification.
- Never commit customer/account data, private keys, settings, datasets, model
  weights, captures, local diagnostic artifacts, or generated build directories.
- A code push is not a customer release. Keep the existing tested-artifact and
  owner-promotion workflow; do not mark unfinished commercial packaging ready.
- On this development PC, the owner approved higher local concurrency on
  November 6–7, 2026. Use the local verifier's Fast profile: up to 16 compilation
  jobs, backend processors and independent Python/CTest workers,
  sharing 20 CPU reservations on the 24-core PC, with a 4 GiB memory reserve.
  Record actual worker allocations; memory pressure can reduce them. Use Serial
  for comparisons or diagnosing concurrency problems. Do not change hosted caps.
  Keep the nested-scheduler/dashboard Python fixtures outside the worker pool.
  Keep native desktop tests serialized by their desktop resource lock. Reviewed
  offscreen fixtures with separate temporary state may run concurrently. Keep
  hosted worker limits unchanged. Verify cached dependency contents; never cache
  passing test results. See docs/local-ci.md for cold/warm validation limits.
  Preserve its owner
  development bundle: do not deploy customer packaging over the working owner
  Auto Swing scripts. Use an isolated release staging directory for packaging.

If a push or check cannot complete, explain the exact remaining step rather than
claiming that GitHub or a deployment is up to date.
