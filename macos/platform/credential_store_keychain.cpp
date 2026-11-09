#include "remote/credential_store.h"
#include <QCryptographicHash>
#include <QDir>
#include <Security/Security.h>

namespace apollo::remote {
namespace {
CFMutableDictionaryRef query(const QString& directory, const QUuid& id) {
    auto dict = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    const auto account = (QCryptographicHash::hash(directory.toUtf8(), QCryptographicHash::Sha256).toHex() + ":" + id.toByteArray(QUuid::WithoutBraces));
    auto name = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(account.constData()), account.size(), kCFStringEncodingUTF8, false);
    CFDictionarySetValue(dict, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(dict, kSecAttrService, CFSTR("io.apollo.remoteplay.mac.pairing"));
    CFDictionarySetValue(dict, kSecAttrAccount, name);
    CFDictionarySetValue(dict, kSecAttrSynchronizable, kCFBooleanFalse);
    CFRelease(name); return dict;
}
QString failure(OSStatus status) {
    if (status == errSecItemNotFound) return "No saved PS5 pairing was found. Pair your PS5 first.";
    if (status == errSecInteractionNotAllowed || status == errSecAuthFailed) return "Unlock your Mac login keychain, then try again.";
    return QString("macOS Keychain could not access the PS5 pairing (error %1).").arg(status);
}
}
CredentialStore::CredentialStore(QString directory) : directory_(QDir::cleanPath(directory)) {}
QString CredentialStore::path(const QUuid& id) const {
    return !id.isNull() && QDir::isAbsolutePath(directory_) ? id.toString(QUuid::WithoutBraces) : QString{};
}
bool CredentialStore::save(const QUuid& id, const QByteArray& plain, QString& error) const {
    error.clear();
    if (path(id).isEmpty() || plain.isEmpty() || plain.size() > RecordLimit) {error="Invalid PS5 pairing record."; return false;}
    auto q = query(directory_, id);
    auto value = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(plain.constData()), plain.size());
    CFDictionarySetValue(q, kSecValueData, value);
    CFDictionarySetValue(q, kSecAttrLabel, CFSTR("Apollo Remote Play — PS5 pairing"));
    auto result = SecItemAdd(q, nullptr);
    if (result == errSecDuplicateItem) {
        CFDictionaryRemoveValue(q, kSecValueData); CFDictionaryRemoveValue(q, kSecAttrLabel);
        auto attrs = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFDictionarySetValue(attrs, kSecValueData, value);
        result = SecItemUpdate(q, attrs); CFRelease(attrs);
    }
    CFRelease(value); CFRelease(q);
    if (result != errSecSuccess) error = failure(result);
    return result == errSecSuccess;
}
bool CredentialStore::load(const QUuid& id, QByteArray& plain, QString& error) const {
    plain.clear(); error.clear();
    if (path(id).isEmpty()) {error="Invalid PS5 pairing record."; return false;}
    auto q = query(directory_, id);
    CFDictionarySetValue(q, kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(q, kSecMatchLimit, kSecMatchLimitOne);
    CFTypeRef value = nullptr; const auto result = SecItemCopyMatching(q, &value); CFRelease(q);
    if (result != errSecSuccess) {error=failure(result); return false;}
    const bool valid = value && CFGetTypeID(value) == CFDataGetTypeID() && CFDataGetLength(static_cast<CFDataRef>(value)) > 0 && CFDataGetLength(static_cast<CFDataRef>(value)) <= RecordLimit;
    if (valid) plain = QByteArray(reinterpret_cast<const char*>(CFDataGetBytePtr(static_cast<CFDataRef>(value))), CFDataGetLength(static_cast<CFDataRef>(value)));
    if (value) CFRelease(value);
    if (!valid) error="The saved PS5 pairing is invalid. Pair the console again.";
    return valid;
}
bool CredentialStore::remove(const QUuid& id, QString& error) const {
    error.clear(); if(path(id).isEmpty()){error="Invalid PS5 pairing record.";return false;}
    auto q=query(directory_,id); const auto result=SecItemDelete(q); CFRelease(q);
    if(result==errSecSuccess || result==errSecItemNotFound) return true;
    error=failure(result);return false;
}
}
