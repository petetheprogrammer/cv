# Microsoft publisher signing and installer acceptance

October 11 update: Windows publisher signing is optional for the owner's
explicit [unsigned beta channel](unsigned-beta-updates.md). This document
describes the prepared Microsoft signing path; beta updates and licensing need
no Azure subscription. Explicitly selecting Microsoft signing still fails closed.

Status: integration prepared, **not enrolled or live-signed**. Owner chose
Microsoft Artifact Signing on October 5, 2026; billing, identity validation and
the clean Windows test environment are not yet supplied. Nothing in this setup
publishes a release or changes the running hosting services.

## Owner setup (release/development PC, not the hosting PC)

1. Sign in directly at the [Azure portal](https://portal.azure.com/). Review and
   accept Azure billing/terms yourself. Do not put payment information, identity
   documents, passwords or tokens in chat or Git.
2. Follow Microsoft's [Artifact Signing quickstart](https://learn.microsoft.com/en-us/azure/artifact-signing/quickstart)
   to register `Microsoft.CodeSigning`, create an Artifact Signing account in a
   supported region, validate your individual/organization identity, then create
   a **Public Trust** certificate profile. Use the least-privilege signing role
   at profile scope; identity verification and signing are separate roles.
   Individual Public Trust eligibility currently covers the US/Canada. Check
   eligibility before committing money; validation is not automatic.
3. Review current [pricing/SKUs](https://learn.microsoft.com/en-us/azure/artifact-signing/how-to-change-sku).
   Basic currently costs US$9.99/month with 5,000 included signatures; overage is
   possible. No Azure account/resource or purchase was made by this task.
4. On the release PC, install Microsoft's Azure CLI and the x64 .NET 8 runtime
   required by the signing library; the packaging CLI also uses .NET 10. Run
   `az login` and complete authentication directly. Do not retrieve/paste an
   access token or create a client secret for this workflow.
5. Copy `distribution/windows-signing.example.json` to a local protected release
   configuration directory. Replace its three public values with your account
   endpoint, account name and Public Trust profile name. Record the **exact
   certificate subject** shown by the issued certificate. These are configuration
   identifiers, not credentials. Never add credentials to this JSON.

This implements Velopack's documented
[`--azureTrustedSignFile` integration](https://docs.velopack.io/packaging/signing),
using pinned Velopack 1.2.161 and its bundled signing tools. Authentication is
through the release operator's Azure credential chain, not embedded secrets.
Use a dedicated release session without unrelated Azure environment credentials.
Microsoft's [signing guidance](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/code-signing-options)
does not promise that signing immediately removes SmartScreen warnings. Do not
disable security software or install a self-signed root on customer PCs.

## Produce a signed private candidate

First verify the source commit and obtain its tested commit-addressed ZIP. A
configured staging build also needs `tools/prepare-update-access.ps1` and public
build-time `APOLLO_UPDATE_ACCESS_TEAM` / `APOLLO_UPDATE_ACCESS_AUD` inputs, with
`APOLLO_UPDATE_CHANNEL=staging`. Feed URL and dedicated staging manifest public
key must match the approved publication. Do not use the harmless fixture key as
a long-lived release authority or create production keys on the hosting PC.

```powershell
./tools/prepare-updater.ps1 -PackTool
./tools/package-updater.ps1 -VerifiedArchive <Apollo-COMMIT.zip> `
  -Commit <40-character-commit> -Version <x.y.z> -Channel staging `
  -Notes 'First change','Second change' -OutputDirectory <new-candidate-folder> `
  -PrivateTest -WindowsSigningMetadata <local-metadata.json> `
  -ExpectedPublisherSubject '<exact certificate subject>'
```

`-PrivateTest` remains mandatory even with a valid Windows signature. Signing
does not clear commercial readiness. PR jobs cannot invoke publisher signing;
no signing credentials are installed in CI. Inherited `VPK_*` overrides are
rejected. Signing metadata is allowlisted and copied without credentials;
arbitrary custom signing commands are not accepted. At most two files are sent
in each signing batch.

Velopack signs Apollo/native helper executables, its generated execution stub,
updater and final Setup. DLLs and `cloudflared-access.exe` retain their vendor
bytes; in particular Apollo's pinned SDK/helper hashes must not change. The
candidate receipt is written only after the actual packaged executables and
Setup have valid Authenticode signatures, trusted timestamps and the expected
publisher subject, and pinned dependencies match. Azure availability, trusted
certificate-chain validation and timestamps must pass; no silent unsigned fallback.
The signing service has not been exercised here because enrollment is pending.

Sign the **final** full package's hash using the separate P-256 manifest authority
after Windows signing. Never mutate it afterward. Publish immutable files first,
then the signed manifest atomically, only after owner approval and acceptance.
Pushing/merging `main` runs verification; it does **not** sign, publish or update
customers. The readiness flags and explicit promotion gate remain unchanged.

## Required clean-environment acceptance

Use a disposable Windows VM snapshot (preferred) or a dedicated standard Windows
test account with no existing Apollo installation/settings. A spare account
tests per-user behavior but does not prove clean-machine runtime prerequisites.
No such environment was available during this implementation. Do not use the
hosting account, its working `dist/Apollo`, PostgreSQL or tunnel services.

Record candidate commit/hash, Windows build, architecture, signature subject,
test date, each result and observed errors in an isolated evidence directory.
Never collect tokens, login codes or customer data as evidence. For each case,
record pass/fail/not-run; a missing environment is not a pass.

| Case | Required acceptance evidence |
| --- | --- |
| Fresh installation | Verify Setup SHA-256 against the tested candidate receipt and valid publisher/timestamp; install as a standard user; verify shortcut, Apps entry and successful launch without development dependencies. |
| Cancellation | Cancel before installation; verify no running app, usable shortcut or partially registered installation remains. If an elevation prompt is presented for the chosen location, cancel it separately; never auto-approve. |
| Private authentication | Explicit sign-in opens browser; denied login/cancel/timeout leaves installed app usable. Allow owner login, then verify manifest and full package over the protected HTTPS origin. Anonymous download must remain denied. |
| Update | Install version N, create synthetic settings/model-path sentinels, update to N+1; verify notes, checksum, apply/restart, stable shortcut, preserved settings and idle/disarmed output. No Titan connected. |
| Outage | Interrupt connectivity during check/download; verify bounded failure, cancellation, unchanged installation and successful retry. Never disable TLS or Access. |
| Repair | In the disposable snapshot only, simulate a missing application file and use the same trusted Setup to repair/reinstall; preserve external settings and models. Record the actual installer behavior rather than assuming a repair option exists. |
| Uninstall | Uninstall using the registered Windows entry; confirm process/shortcut/app files removed; verify documented settings/external data preservation, then reinstall and recheck. |
| Clean runtimes | Repeat in a VM without Qt/Python/CUDA/.NET SDK already installed; record missing runtime requirements as failures or explicit release blockers. GPU/physical Titan acceptance is a separate development-PC step. |

The repeatable harmless portable update test (`tools/test-updater.ps1`) and
interactive HTTPS fixture (`tools/test-private-update.ps1`) cover real updater
replacement, **not** customer Setup installation/repair/uninstall. Do not conflate
those results. Python/CUDA redistribution, paid native engine, production
identity/billing and final customer acceptance remain separate release gates.
