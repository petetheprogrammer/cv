# Apollo Admin workspace

The private `/owner` pages use `_OwnerLayout.cshtml` and `owner.css`. Customer
account and support pages continue using the existing layout and stylesheet.
The shared owner navigation contains Overview, License keys, Customers, Models
and Sign-in checks, highlights the current section and retains a CSRF-protected
sign-out form. Navigation and sign-out remain accessible on small screens.

## Presentation

- Customer email is the primary identity. Record IDs and less common operations
  sit in disclosures; device reports and tables retain their existing fields.
- Key creation, encrypted reveal/copy, customer search, report filters and
  revocation use their existing endpoints, field names and antiforgery tokens.
- Model cards show the **actual assignment** independently of the available
  version selector. An unassigned game starts with a required empty option, so
  the first staged version cannot be mistaken for a customer assignment. Only
  submitting Assign to customers changes the selection on the server.
- Model registration and identity/revocation details are expandable. No key
  material is added to the page. Registry rows identify hosted games and versions,
  with a short public ID ending to distinguish unhosted records. Counts describe the returned records
  (the existing controller limit is 500), not a new unlimited query.
- Dates still use `OwnerTime` and Eastern daylight-saving rules. Device/version
  reports remain historical observations; the UI does not claim a PC is online.
- Tables scroll within their region on small screens. Forms have explicit
  labels, keyboard focus indicators and a skip link. Navigation, disclosure and
  form submission work without JavaScript. Existing progressive copy support
  remains in `owner-keys.js`. No external fonts or UI dependencies are added.

## Validation and rollout

Razor compilation and local browser/backend regression checks are required before
deployment. The browser fixtures use temporary HTTPS servers, disposable local
PostgreSQL databases and synthetic accounts. Screenshot output is opt-in through
`APOLLO_TEST_OWNER_REPORTS_SCREENSHOTS` and `APOLLO_TEST_OWNER_KEYS_SCREENSHOTS`;
these outputs are local artifacts, not production customer data.

The model browser fixture verifies staged-versus-assigned state, an actual mobile
assignment POST, preservation of another game's assignment and registration-form
access. Existing key/customer browser tests cover reveal/copy/hide with and
without JavaScript, filters, reporting and page overflow at 390 px.

Local validation: Razor build passed with no warnings or errors. All 103 focused
owner, browser, model, public-ingress and account-security tests passed with no
skips on disposable PostgreSQL. Real Chromium screenshots were reviewed at
1440 px and 390 px. After the final model-label and sign-out spacing polish, all
four affected browser cases passed again, with refreshed screenshots. This is
focused development evidence, not full release verification; no GitHub Actions
were used. Local evidence is in `artifacts/admin-polish/` (ignored by Git).

No schema migration, desktop update, account mutation or model reassignment is
needed to deploy this UI. A tested backend deployment is still needed before
the existing Apollo Admin shortcut shows it. This change does not publish a
customer release or start GitHub CI.
