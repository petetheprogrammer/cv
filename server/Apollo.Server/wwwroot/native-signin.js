"use strict";
// Deliberately a new GET navigation, not form submission or fetch. Do not relax
// form-action, forward credentials, or accept a destination from the location.
const continuation = document.getElementById("nativeSignInContinue");
if (continuation) {
    const destination = new URL(continuation.href);
    if (destination.origin === window.location.origin &&
        destination.pathname === "/connect/authorize" &&
        !destination.username && !destination.password) {
        window.location.replace(destination.href);
    }
}
