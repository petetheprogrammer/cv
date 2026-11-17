#pragma once

#include <QFile>
#include <QString>

namespace apollo::licensing {

// Qt supplies the outer HTML/head/body. Keep this fragment self-contained: the
// callback listener closes after sign-in, so assets cannot need later requests.
// Receiving a browser callback does not confirm an account or a script license.
inline QString signInCallbackPage() {
    QFile icon(QStringLiteral(":/branding/apollo-icon.png"));
    const auto brandIcon = icon.open(QIODevice::ReadOnly)
        ? QStringLiteral("<img class=\"brand-icon\" src=\"data:image/png;base64,%1\" alt=\"\" width=\"40\" height=\"40\">")
              .arg(QString::fromLatin1(icon.readAll().toBase64()))
        : QString{};

    return QStringLiteral(R"HTML(
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="referrer" content="no-referrer">
<style>
  * { box-sizing: border-box; }
  html { color-scheme: light; background: #d3d6d4; }
  body {
    margin: 0; min-height: 100vh; min-height: 100svh;
    display: grid; place-items: center; padding: 48px 24px;
    background: radial-gradient(ellipse at 50% 10%, #cbdfe9 0, transparent 58%);
    color: #20262f; font: 16px/1.6 "Segoe UI", system-ui, sans-serif;
    -webkit-font-smoothing: antialiased;
  }
  .shell { width: 100%; max-width: 552px; }
  .brand { display: flex; align-items: center; gap: 12px; margin: 0 0 24px 4px; }
  .brand-icon { display: block; border-radius: 10px; }
  .wordmark { font-size: 15px; font-weight: 700; letter-spacing: .24em; }
  .brand-note { margin-left: auto; color: #495663; font-size: 13px; }
  .card {
    position: relative; overflow: hidden; padding: 40px;
    background: linear-gradient(145deg, #e5e7e3, #dfe3e2 65%);
    border: 1px solid #bbc3c2; border-radius: 24px;
    box-shadow: 0 24px 80px #17384d18;
  }
  .card::before {
    content: ""; position: absolute; top: 0; left: 15%; right: 15%; height: 1px;
    background: linear-gradient(90deg, transparent, #80c8f2, transparent);
  }
  .handoff { display: flex; align-items: center; gap: 14px; margin-bottom: 28px; }
  .tile {
    display: grid; place-items: center; width: 56px; height: 56px;
    border: 1px solid #bbc3c2; border-radius: 15px; color: #495663; background: #d5dfe1;
  }
  .tile-app { border-color: #659bbb; color: #18638c; background: #d5e6ee; }
  .arrow { color: #963e29; }
  .eyebrow { color: #18638c; font-size: 11px; font-weight: 600; letter-spacing: .13em; }
  h1 { margin: 10px 0 12px; font-size: 36px; line-height: 1.15; letter-spacing: -.035em; font-weight: 650; }
  .intro { margin: 0; color: #495663; }
  .next-step {
    display: flex; align-items: flex-start; gap: 14px; margin: 28px 0 24px;
    padding: 20px; background: #d5dfe1; border: 1px solid #bbc3c2; border-radius: 14px;
  }
  .next-step svg { flex: 0 0 20px; margin-top: 3px; color: #18638c; }
  h2 { margin: 0 0 5px; font-size: 16px; line-height: 1.5; font-weight: 600; }
  .next-step p { margin: 0; font-size: 14px; color: #495663; }
  .next-step strong { color: #20262f; font-weight: 600; }
  .close-note { margin: 0; color: #495663; font-size: 14px; text-align: center; }
  .help { margin-top: 28px; padding-top: 22px; border-top: 1px solid #bbc3c2; }
  .help h2 { font-size: 14px; }
  .help p { margin: 0; color: #495663; font-size: 13px; }
  @media (max-width: 480px) {
    body { padding: 28px 16px; }
    .brand { margin-left: 0; }
    .brand-note { font-size: 12px; }
    .card { padding: 28px 24px; border-radius: 20px; }
    h1 { font-size: 30px; }
    .next-step { padding: 16px; gap: 10px; }
  }
  @media (forced-colors: active) {
    .card, .tile, .next-step { border-color: CanvasText; }
  }
</style>
<main class="shell" lang="en" aria-labelledby="return-title">
  <header class="brand">
    %1<span class="wordmark">APOLLO</span>
    <span class="brand-note">Account connection</span>
  </header>
  <section class="card" aria-labelledby="return-title">
    <div class="handoff" aria-hidden="true">
      <div class="tile">
        <svg width="28" height="28" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5">
          <rect x="3" y="4" width="18" height="16" rx="3"/>
          <path d="M3 9h18M7 6.5h.01M10 6.5h.01" stroke-linecap="round"/>
        </svg>
      </div>
      <svg class="arrow" width="28" height="24" viewBox="0 0 28 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round">
        <path d="M3 12h21m-6-6 6 6-6 6"/>
      </svg>
      <div class="tile tile-app">
        <svg width="28" height="28" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round">
          <rect x="2.5" y="3" width="19" height="14" rx="2.5"/>
          <path d="M8 21h8m-4-4v4M8 10l2.5 2.5L16 7"/>
        </svg>
      </div>
    </div>
    <div class="eyebrow">BROWSER RESPONSE RECEIVED</div>
    <h1 id="return-title">Return to Apollo</h1>
    <p class="intro">Your browser has sent the sign-in response.<br>
      Apollo will finish verifying it in the app.</p>
    <section class="next-step" aria-labelledby="next-title">
      <svg aria-hidden="true" width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round">
        <path d="M7 17 17 7M7 7h10v10"/>
      </svg>
      <div>
        <h2 id="next-title">Switch back to the Apollo app</h2>
        <p>When verification finishes, you&rsquo;ll see <strong>Signed in as</strong>,
          your email and license status in <strong>Account</strong>.</p>
      </div>
    </section>
    <p class="close-note">You can safely close this browser tab.</p>
    <aside class="help" aria-labelledby="help-title">
      <h2 id="help-title">Not signed in yet?</h2>
      <p>If Apollo shows an error, start sign-in again from Account in the app.</p>
    </aside>
  </section>
</main>
)HTML").arg(brandIcon);
}

} // namespace apollo::licensing
