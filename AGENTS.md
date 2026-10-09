# Repository workflow

The owner requires documentation and a GitHub push for every completed change.

- Update the relevant reference in `docs/` or README and add a concise entry to
  `CHANGELOG.md`. Explain behavior, compatibility or migration details, validation,
  and material limitations. Mark proposals as proposals.
- Run checks appropriate to the change. Report what actually passed; distinguish
  local tests, GitHub CI, and physical-device verification.
- Review the diff, commit the intended source/tests/documentation, and push the
  working branch to GitHub. Use a pull request to run the existing verification
  workflow. Do not force-push or include unrelated user changes.
- Never commit customer/account data, private keys, settings, datasets, model
  weights, captures, local diagnostic artifacts, or generated build directories.
- A code push is not a customer release. Keep the existing tested-artifact and
  owner-promotion workflow; do not mark unfinished commercial packaging ready.
- On this development PC, limit builds to two parallel jobs. Preserve its owner
  development bundle: do not deploy customer packaging over the working owner
  Auto Swing scripts. Use an isolated release staging directory for packaging.

If a push or check cannot complete, explain the exact remaining step rather than
claiming that GitHub or a deployment is up to date.
