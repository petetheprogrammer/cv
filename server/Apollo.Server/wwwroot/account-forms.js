"use strict";

(() => {
    const hidePasswords = [];
    document.querySelectorAll("button[data-password-toggle]").forEach(button => {
        const input = document.getElementById(button.dataset.passwordToggle);
        if (!input || input.type !== "password") return;
        const setVisible = visible => {
            input.type = visible ? "text" : "password";
            button.textContent = visible ? button.dataset.hideLabel : button.dataset.showLabel;
            button.setAttribute("aria-pressed", String(visible));
        };
        hidePasswords.push(() => setVisible(false));
        button.hidden = false;
        button.addEventListener("click", () => setVisible(input.type === "password"));
    });
    const mask = () => hidePasswords.forEach(hide => hide());
    window.addEventListener("pagehide", mask);
    window.addEventListener("pageshow", mask);
    document.querySelectorAll("form").forEach(form => form.addEventListener("submit", mask));

    document.querySelectorAll("form[data-confirm-registration]").forEach(form => {
        const email = form.elements.namedItem("email");
        const confirmation = form.elements.namedItem("confirmEmail");
        const password = form.elements.namedItem("password");
        const confirmedPassword = form.elements.namedItem("confirmPassword");
        if (!email || !confirmation || !password || !confirmedPassword) return;
        const validate = () => {
            confirmation.setCustomValidity(confirmation.value && email.value.trim().toUpperCase() !== confirmation.value.trim().toUpperCase()
                ? "Email addresses must match." : "");
            confirmedPassword.setCustomValidity(confirmedPassword.value && password.value !== confirmedPassword.value
                ? "Passwords must match." : "");
        };
        [email, confirmation, password, confirmedPassword].forEach(input => input.addEventListener("input", validate));
        validate();
    });
})();
