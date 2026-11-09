#include "remote/registration.h"
#include "remote/crypto.h"
#include <QCryptographicHash>
#include <cstdlib>
#include <iostream>
using namespace apollo::remote;
void check(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
int main() {
    const QHostAddress console("10.0.0.42");
    check(registrationDiscoveryReply(QByteArray("RES3\0\x01\x02",7),console,9295,console), "Extended discovery reply rejected");
    check(!registrationDiscoveryReply("RES3",QHostAddress("10.0.0.43"),9295,console), "Unrequested console accepted");
    check(!registrationDiscoveryReply("RES3",console,9302,console), "Wrong discovery port accepted");
    check(!registrationDiscoveryReply("RES",console,9295,console), "Truncated discovery accepted");
    check(!registrationDiscoveryReply(QByteArray("RES3")+QByteArray(253,'x'),console,9295,console), "Oversized discovery accepted");
#if defined(_WIN32) || defined(__APPLE__)
    PairingInput input{QHostAddress("10.0.0.42"), QByteArray::fromHex("0102030405060708"), "12345678"};
    const auto nonce = QByteArray::fromHex("000102030405060708090a0b0c0d0e0f");
    const auto message = encodeRegistration(input, nonce, QByteArray(480,'A'));
    check(message.has_value(), "Registration encoding failed");
    check(message->body.size() == 587, "Unexpected registration payload length");
    // Independently generated with the pinned reference client's encoder;
    // synthetic nonce/account/PIN, never a live capture or customer secret.
    check(QCryptographicHash::hash(message->body,QCryptographicHash::Sha256).toHex() ==
        "c95b022c7fc5180c4bbdae074325a8ca8c16ac6c846466b9fe06c6de6689b638", "Reference payload mismatch");
    check(message->body.first(480).contains(input.accountId.toBase64()) == false, "Account leaked into public prefix");
    auto bad = input; bad.pin = "1234abcd";
    check(!encodeRegistration(bad, nonce, QByteArray(480,'A')), "Nonnumeric PIN accepted");
    bad = input; bad.console = QHostAddress("8.8.8.8");
    check(!encodeRegistration(bad, nonce, QByteArray(480,'A')), "Public console address accepted");
    bad = input; bad.accountId = "short";
    check(!encodeRegistration(bad, nonce, QByteArray(480,'A')), "Malformed account accepted");
    check(!encodeRegistration(input, nonce.first(15), QByteArray(480,'A')), "Short nonce accepted");
    check(!encodeRegistration(input, nonce, QByteArray(479,'A')), "Short prefix accepted");
    const auto decodedInner = crypto::aesCfb128(message->cipherKey, message->iv, message->body.sliced(480), false);
    check(decodedInner && decodedInner->endsWith("Np-AccountId: AQIDBAUGBwg=\r\n"), "Pairing account encoding incorrect");
    const QByteArray reply = "PS5-Mac: 010203040506\r\nPS5-Nickname: Synthetic PS5\r\n"
        "PS5-RegistKey: 11223344\r\nRP-KeyType: 2\r\nRP-Key: 000102030405060708090a0b0c0d0e0f\r\n";
    const auto makeReply = [&](const QByteArray& body) {
        return HttpResponse{200, {{"rp-version","1.0"}}, *crypto::aesCfb128(message->cipherKey, message->iv, body, true), {}};
    };
    auto response = makeReply(reply);
    const auto paired = decodeRegistration(input, *message, response);
    check(paired && paired->consoleMac.toHex() == "010203040506" && paired->registrationKey.size() == 16 &&
        paired->registrationKey.first(4).toHex() == "11223344" && paired->nickname == "Synthetic PS5", "Valid pairing reply rejected");
    const auto stored = encodeCredentials(*paired);
    check(!stored.contains(input.pin.toUtf8()), "Link Device PIN must never be persisted");
    const auto restored = decodeCredentials(stored);
    check(restored && restored->sessionKey == paired->sessionKey && restored->accountId == input.accountId, "Credential encoding failed");
    check(!decodeCredentials("{}"), "Empty credential object accepted");
    check(!decodeCredentials(stored + "x"), "Trailing JSON garbage accepted");
    auto wrongSchema = stored; wrongSchema.replace("\"schema\":1", "\"schema\":2");
    check(!decodeCredentials(wrongSchema), "Unknown credential version accepted");
    response.status = 403;
    check(!decodeRegistration(input, *message, response), "Denied pairing accepted");
    response = makeReply(reply + "RP-Key: 000102030405060708090a0b0c0d0e0f\r\n");
    check(!decodeRegistration(input, *message, response), "Duplicate secret field accepted");
    auto badReply = reply; badReply.replace("PS5-Mac", "PS4-Mac");
    check(!decodeRegistration(input, *message, makeReply(badReply)), "Wrong console response accepted");
    badReply = reply; badReply.replace("11223344", "zzzzzzzz");
    check(!decodeRegistration(input, *message, makeReply(badReply)), "Malformed key accepted");
    response = makeReply(reply); response.trailing = "unexpected";
    check(!decodeRegistration(input, *message, response), "Unexpected trailing protocol accepted");
    std::atomic_bool cancel{true}; QString error;
    check(!registerConsole(input, cancel, error) && error == "Pairing canceled.", "Cancellation attempted a connection");
#endif
    std::cout << "Remote Play registration codec checks passed\n";
}
