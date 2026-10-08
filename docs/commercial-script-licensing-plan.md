# Commercial script subscriptions

Planning record: September 28, 2026. Nothing in this document is implemented or
deployed by this planning task. It extends [marketplace and updates](marketplace-and-updates.md).

Implementation update, October 2, 2026: [`server/`](../server/README.md) now
contains a loopback-only ASP.NET Core foundation, PostgreSQL schema/migration,
local setup scripts and self-contained Windows publishing. The next staging
milestone implements account/PKCE, device keys/transfer, owner-granted Auto Swing
leases and support diagnostics/tickets. See [operations](backend-operations.md)
and [verification](backend-verification.md) for current behavior and evidence.
Catalog publishing/download, billing, hardened paid packages and a public
deployment remain unimplemented; the proposals below must not be read as shipped
features. No production promotion or Windows-service registration has been made.

## Confirmed choices and proposed defaults

- Monthly subscription for each script.
- One active PC, with a self-service transfer option.
- Only the owner publishes initially; creators can be added later.
- A second Windows PC is available for the backend.
- Proposed: a free Apollo shell with separately entitled Auto Swing, Auto Green,
  Auto Fishing and Aim Engine packages. Bundles can grant several of those same
  entitlements without creating a second copy of any package.
- Proposed: one active PC per account across its paid scripts, so customers
  transfer their whole installation together. The one-PC scope can instead be
  per purchased script if that becomes a business requirement.

## Evidence and current state

Apollo's current Resources page is a local library of bundled scripts and embedded
compiled controller receivers (no bundled GPC source export). It is not an authenticated online marketplace. Paid runtime licensing,
billing, device activation and remote update delivery remain new work.

Helios publicly documents account-based restricted-resource grants, expiration
and revocation. Its privacy policy describes account authentication and local
vision processing. These sources do not establish that every paid service
requires an exact IP/HWID match, or reveal its private anti-tamper implementation.
Sources: [Online Resources API](https://www.inputsense.com/products/helios/docs/api-reference/online-resources/),
[privacy policy](https://inputsense.com/legal/privacy/).

## Customer experience

1. Install the free shell and sign in through the system browser. Use a maintained
   authentication provider and a native-app authorization flow with PKCE, without
   a shared desktop client secret. See [RFC 8252](https://www.rfc-editor.org/rfc/rfc8252).
2. Browse script cards showing Subscribe, Install, Update or Open, plus renewal
   and access status. Settings panels can remain visible when access expires,
   with a clear explanation of why running the paid script is unavailable.
3. Complete hosted checkout. The backend confirms the payment/subscription state
   before granting access; returning to a success page alone grants nothing.
4. Register this PC, download the authorized package and verify its publisher,
   version and contents before loading it.
5. Open the script's controls and run its local worker. Capture, CUDA inference,
   prediction and Titan output remain on the customer's PC.
6. Manage subscriptions and use Transfer to this PC from the account screen.

Installing a script does not need to install an administrator-level Windows
service. The existing supervised user-level worker approach can host paid native
modules. The server backend is the component that runs as a Windows service.

## Infrastructure

| Component | Proposed responsibility and location |
|---|---|
| Apollo desktop | Login UI, resource catalog, package verification, entitlement verification, local worker supervision and updates |
| HTTPS backend | Catalog, device registration, entitlement grants, run leases, authorized download links; ASP.NET Core on the second Windows PC |
| Database | PostgreSQL for accounts, billing references, script access, devices, releases and lease state; initially beside the backend |
| Private package storage | S3-compatible object storage, such as R2, for application packages, native script modules and optional models |
| Hosted checkout | A payment provider supporting monthly products; Stripe is a candidate, subject to account/product approval |
| Owner dashboard | Publish versions, grant/revoke access, view renewal status, reset devices and diagnose failed activations; MFA for publishing/admin access |
| Release signing | Separate build/release authority, with signing keys kept away from the public web application |

ASP.NET Core supports [Windows service hosting](https://learn.microsoft.com/en-us/aspnet/core/host-and-deploy/windows-service?view=aspnetcore-10.0).
A domain and HTTPS front the API; a [Cloudflare Tunnel Windows service](https://developers.cloudflare.com/cloudflare-one/networks/connectors/cloudflare-tunnel/do-more-with-tunnels/local-management/as-a-service/windows/)
is an option for a home-hosted backend. Keep database ports private. Serve large
packages from private storage instead of tying every download to home upload
bandwidth. R2 supports [expiring presigned downloads](https://developers.cloudflare.com/r2/api/s3/presigned-urls/);
these links are bearer credentials, not a replacement for runtime licensing.

Use one backend application initially, with separate modules for billing,
licensing, catalog and publishing. Microservices are unnecessary for launch.
Back up the database and package inventory off that PC, test restoration, monitor
availability and keep automatic restart enabled. Home power/network loss can
block activation and lease renewal; moving the same API/database to hosted
infrastructure later should not change the desktop protocol.

## Purchases and access

Give each script a stable product ID and version releases separately. Store the
right to use that product as an entitlement belonging to an account. Keep
subscription IDs and paid-through dates separate from downloaded versions.

For billing integration, verify webhook signatures, process each event
idempotently, and reconcile against the provider's current subscription state.
Events can arrive twice or out of order; a late payment-failure event must not
undo a subsequently renewed entitlement. See [Stripe webhook guidance](https://docs.stripe.com/webhooks).

Proposed launch policy: cancelling renewal preserves access through the paid
period; expiration stops new authorizations. Refunds/disputes and failed-renewal
grace need an explicit business policy. An administrator can grant test access
without manufacturing a payment. Never put billing/admin credentials in Apollo.

Suggested records: accounts, products, prices, subscriptions, entitlements,
device registrations, active-device assignment, run leases, resource releases,
processed billing events and administrative audit events.

## Device binding, IP checks and one-PC enforcement

Register a device public key and require proof of possession during activation
and lease renewal. Prefer a non-exportable TPM-backed key on supported Windows
machines. Hardware fingerprints can support abuse detection and account recovery;
they should not be treated as an unforgeable password. Define a software-key
fallback policy before supporting machines without a suitable TPM.
Microsoft documents [TPM key protection](https://learn.microsoft.com/en-us/windows/security/hardware-security/tpm/how-windows-uses-the-tpm).
Claiming a remote key is hardware-backed requires attestation; selecting the
provider locally alone does not establish that fact to the server.

Do not require an exact persistent public IP match. Customers can change
networks or share a public IP. Use unusual IP/location changes as a signal for
reauthentication or investigation. IP equality is not device identity, as also
explained by [OWASP's session guidance](https://cheatsheetseries.owasp.org/cheatsheets/Session_Management_Cheat_Sheet.html).

Proposed initial run authorization:

- A fresh online authorization is required to start a paid worker.
- Return a signed, device-bound lease containing account/device/product IDs,
  allowed package version or digest, lease ID, assignment generation, issuance
  and expiration, and verification key ID.
- Start with a maximum 15-minute validity, never extending beyond entitlement
  expiry, renewed asynchronously about every five minutes with jitter.
- Keep all network requests off frame-processing and controller threads.
- During an outage, an already running session can use its remaining lease.
  Warn before expiration, then cancel queued output and stop paid execution
  cleanly. Keep the user's settings, capture preview and files available.
- Store trusted server time and use monotonic elapsed time within the session;
  do not rely solely on the editable Windows wall clock. Restart requires a
  fresh authorization. Local checks still cannot defeat a patched executable.

The server holds the license-signing private key; Apollo contains verification
public keys. Signed authorization snapshots are an established licensing
pattern; see [Keygen's license-file documentation](https://keygen.sh/docs/choosing-a-licensing-model/offline-licenses/).
Use maintained cryptographic libraries and distinct keys for licensing and releases.

Self-service transfer reauthenticates the account, stops issuing leases to the
old device, increments the assignment generation and activates the replacement.
If the old device is online, request clean shutdown. If it is offline, delay
new-device paid execution until the old lease expires: at most 15 minutes under
the proposed policy. A database transaction prevents concurrent activations.
Revocation cannot instantly erase an offline cached authorization. Immediate
transfer plus long offline operation would allow overlapping use, so do not
promise both strict one-PC operation and unrestricted offline grace.

Use a disclosed transfer cooldown/rate limit and a recovery route for lost PCs,
reinstalls and TPM resets. Normal GPU/RAM changes should not invalidate an
otherwise functioning device key.

## Protecting the product

Hiding the HUD is presentation, not enforcement. Check access on the server when
granting downloads/leases and locally before starting the paid worker. The paid
module and native runtime should validate the lease, including product/device
binding and expiry, rather than trusting a Python boolean or a GUI checkbox.

Apollo currently ships readable Python. Move commercially valuable prediction
and control logic into compiled native modules/workers before a paid release.
Keep a thin UI/API layer if useful. Package encryption and obfuscation can add
friction but cannot make locally executed code or model weights unextractable;
the customer controls the machine and can patch or inspect its processes.
TPM keys protect device credentials, not every byte processed by the application.

Keep the Titan GPC as a small receiver. Licensing the GPC or hiding its source
cannot protect the PC-side vision algorithm. Likewise, a native authorization
check around the generic Titan bridge is not sufficient if valuable scripts are
still distributed as unrestricted Python. An unauthorized reimplementation is a
different threat from someone simply copying an installation folder.

Protect ongoing access to official updates, support, models and account services
as well as the distributed package. The realistic goals are deterring casual
copying/account sharing, increasing extraction effort and detecting abuse—not
an uncrackable client or hidden invasive software.

## Publishing and updates

Build each resource separately: metadata, settings schema, native module, optional
model references and matching GPC. Record supported Apollo/runtime/API versions,
architecture, package sizes, hashes and release notes. Keep shared GPU runtimes
and models separate so a small script update does not redownload everything.

Publish immutable signed packages to private storage; promote tested releases
from beta to stable through the owner dashboard. The client stages and verifies
downloads, installs between sessions and preserves settings. Application-shell
updates and paid-resource updates have independent versioning.

Use maintained update verification with authenticated metadata, expiration and
rollback protection, such as [TUF](https://theupdateframework.io/docs/overview/).
Code-sign Windows executables/installers. Test failed-download recovery and
settings migration recovery; use a newly authorized release for rollback rather
than disabling anti-downgrade checks. Update signatures prove publisher/content
integrity and do not by themselves prevent piracy.

## Implementation order and acceptance

1. Separate one paid package from the shell; define stable product IDs and a
   consistent entitlement interface. Retain the development/custom-script workflow.
2. Implement sign-in, device registration and one-PC leases with owner-granted
   test access. Demonstrate denial for an unentitled account and copied token on
   another device, correct Circle/toggle shutdown, and no per-frame network work.
3. Add private installation and signed resource updates. Test tampering, interrupted
   downloads, incompatible versions and a script update with no model redownload.
4. Add monthly checkout, renewal/cancellation webhooks, reconciliation and the
   customer billing/device-transfer screens. Test duplicate/out-of-order events,
   expiry, refunds under the chosen policy, and transfer with the old PC offline.
5. Pilot on a second PC with Auto Swing, then apply the same mechanism to the
   remaining resources. Exercise server outage and database recovery before launch.

Before bundling existing models, review their actual dataset/model/runtime rights.
The [Overwatch queue record](OVERWATCH_TRAINING_QUEUE.md) already flags
noncommercial dataset ancestry; do not assume those weights are cleared for sale.
This is a known asset-inventory issue, not a finding about every Apollo model.

Still to decide: monthly prices, payment provider, domain, authentication provider,
transfer cooldown, supported TPM fallback and failed-payment grace. The 15/5-minute
lease policy, account-wide device assignment and free-shell pricing are proposals,
not additional user-confirmed requirements.
