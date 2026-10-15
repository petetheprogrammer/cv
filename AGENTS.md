# Repository workflow

The owner requires documentation for every completed change. Push changes and
start GitHub CI only when the owner requests it.

- As of October 15, 2026, prefer `tools/Start-LocalVerification.ps1` for the full
  test suite on PROX. Use a clean committed source snapshot; do not start an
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
- On this development PC, the owner approved up to eight compilation jobs on
  October 12, 2026. Keep test concurrency at two and hosted builds at two.
  Preserve its owner
  development bundle: do not deploy customer packaging over the working owner
  Auto Swing scripts. Use an isolated release staging directory for packaging.

If a push or check cannot complete, explain the exact remaining step rather than
claiming that GitHub or a deployment is up to date.
