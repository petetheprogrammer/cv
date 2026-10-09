"use strict";

(() => {
    const key = document.getElementById("license-key");
    const button = document.querySelector("button[data-copy-key]");
    const status = document.getElementById("key-copy-status");
    if (!key || !button || !status) return;
    button.hidden = false;
    button.addEventListener("click", async () => {
        try {
            await navigator.clipboard.writeText(key.value);
            status.textContent = "Key copied.";
        } catch {
            key.focus();
            key.select();
            status.textContent = "The key is selected. Use your device's Copy command.";
        }
    });
})();
