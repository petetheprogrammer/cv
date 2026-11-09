#include "remote/crypto.h"
#include <cstdlib>
#include <iostream>
using namespace apollo::remote;
void check(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
int main() {
    // RFC 4231 section 4.2, test case 1. No console/user material.
    check(crypto::hmacSha256(QByteArray(20, '\x0b'), "Hi There").toHex() ==
          "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", "HMAC known-answer failure");
#if defined(_WIN32) || defined(__APPLE__)
    // NIST SP 800-38A F.3.13 / F.3.14, CFB128-AES128.
    const auto key = QByteArray::fromHex("2b7e151628aed2a6abf7158809cf4f3c");
    const auto iv = QByteArray::fromHex("000102030405060708090a0b0c0d0e0f");
    const auto plain = QByteArray::fromHex("6bc1bee22e409f96e93d7e117393172a"
        "ae2d8a571e03ac9c9eb76fac45af8e51" "30c81c46a35ce411e5fbc1191a0a52ef" "f69f2445df4f9b17ad2b417be66c3710");
    const auto cipher = QByteArray::fromHex("3b3fd92eb72dad20333449f8e83cfb4a"
        "c8a64537a0b3a93fcde3cdad9f1ce58b" "26751f67a3cbb140b1808cf187a4f4df" "c04b05357c5d1c0eeac4c66f9ff7f2e6");
    for (qsizetype size = 0; size <= plain.size(); ++size) {
        const auto encrypted = crypto::aesCfb128(key, iv, plain.first(size), true);
        check(encrypted && *encrypted == cipher.first(size), "AES-CFB encryption known-answer failure");
        const auto decrypted = crypto::aesCfb128(key, iv, cipher.first(size), false);
        check(decrypted && *decrypted == plain.first(size), "AES-CFB decryption known-answer failure");
    }
    check(!crypto::aesCfb128(key.first(15), iv, plain, true), "Short key accepted");
    check(!crypto::aesCfb128(key, iv.first(15), plain, true), "Short IV accepted");
    check(!crypto::aesCfb128(key, iv, QByteArray(65537, 'x'), true), "Oversized input accepted");
    auto first = crypto::randomBytes(32), second = crypto::randomBytes(32);
    check(first && second && first->size() == 32 && *first != *second, "Windows RNG unavailable");
    check(!crypto::randomBytes(0) && !crypto::randomBytes(65537), "Unbounded RNG request accepted");
#endif
    std::cout << "Remote Play standard crypto known-answer checks passed\n";
}
