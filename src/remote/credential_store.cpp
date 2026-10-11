#include "credential_store.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#ifdef _WIN32
#include <windows.h>
#include <dpapi.h>
#endif

namespace apollo::remote {
namespace {
constexpr QByteArrayView Magic("APRPDP01");
constexpr qsizetype FileLimit = CredentialStore::RecordLimit + 8192;

#ifdef _WIN32
struct WindowsBlob {
    DATA_BLOB value{};
    ~WindowsBlob() {
        if (value.pbData) {
            SecureZeroMemory(value.pbData, value.cbData);
            LocalFree(value.pbData);
        }
    }
};
bool transform(const QUuid& id, const QByteArray& input, QByteArray& output, bool protect) {
    auto binding = QCryptographicHash::hash(
        QByteArray("Apollo.RemotePlay.Pairing.v1\n") + id.toRfc4122(), QCryptographicHash::Sha256);
    DATA_BLOB data{static_cast<DWORD>(input.size()),
        reinterpret_cast<BYTE*>(const_cast<char*>(input.constData()))};
    DATA_BLOB entropy{static_cast<DWORD>(binding.size()), reinterpret_cast<BYTE*>(binding.data())};
    WindowsBlob result;
    const bool success = protect
        ? CryptProtectData(&data, L"Apollo Remote Play", &entropy, nullptr, nullptr,
                           CRYPTPROTECT_UI_FORBIDDEN, &result.value)
        : CryptUnprotectData(&data, nullptr, &entropy, nullptr, nullptr,
                             CRYPTPROTECT_UI_FORBIDDEN, &result.value);
    if (!success || !result.value.cbData || result.value.cbData > FileLimit) return false;
    output = QByteArray(reinterpret_cast<const char*>(result.value.pbData), result.value.cbData);
    return true;
}
#endif
bool ordinaryFile(const QString& path) {
    const QFileInfo file(path);
    return !file.isSymbolicLink() && (!file.exists() || file.isFile());
}
}

CredentialStore::CredentialStore(QString directory) : directory_(std::move(directory)) {}

QString CredentialStore::path(const QUuid& recordId) const {
    if (recordId.isNull() || !QDir::isAbsolutePath(directory_)) return {};
    return QDir(directory_).filePath(recordId.toString(QUuid::WithoutBraces) + ".dpapi");
}

bool CredentialStore::save(const QUuid& recordId, const QByteArray& plaintext, QString& error) const {
    error.clear();
    const auto destination = path(recordId);
    if (destination.isEmpty() || plaintext.isEmpty() || plaintext.size() > RecordLimit) {
        error = "Invalid Remote Play credential record.";
        return false;
    }
#ifdef _WIN32
    QByteArray ciphertext;
    if (!transform(recordId, plaintext, ciphertext, true)) {
        error = "Windows could not protect the Remote Play credentials.";
        return false;
    }
    if (!ordinaryFile(destination) || !QDir().mkpath(directory_)) {
        error = "The Remote Play credential folder is unavailable.";
        return false;
    }
    QSaveFile file(destination);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(Magic.data(), Magic.size()) != Magic.size() ||
        file.write(ciphertext) != ciphertext.size() || !file.commit()) {
        error = "Could not save the protected Remote Play credentials.";
        return false;
    }
    return true;
#else
    error = "Protected Remote Play credential storage requires Windows.";
    return false;
#endif
}

bool CredentialStore::load(const QUuid& recordId, QByteArray& plaintext, QString& error) const {
    plaintext.clear();
    error.clear();
    const auto source = path(recordId);
    if (source.isEmpty() || !ordinaryFile(source)) {
        error = "Invalid Remote Play credential record.";
        return false;
    }
#ifdef _WIN32
    QFile file(source);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= Magic.size() || file.size() > FileLimit) {
        error = "Remote Play credentials are missing or invalid. Pair this console again.";
        return false;
    }
    const auto stored = file.read(FileLimit + 1);
    if (stored.size() > FileLimit || !stored.startsWith(Magic) || file.error() != QFile::NoError) {
        error = "The Remote Play credential file is invalid. Pair this console again.";
        return false;
    }
    QByteArray decoded;
    if (!transform(recordId, stored.sliced(Magic.size()), decoded, false) || decoded.size() > RecordLimit) {
        if (!decoded.isEmpty()) SecureZeroMemory(decoded.data(), decoded.size());
        error = "Windows could not unlock these Remote Play credentials. Pair this console again.";
        return false;
    }
    plaintext = std::move(decoded);
    return true;
#else
    error = "Protected Remote Play credential storage requires Windows.";
    return false;
#endif
}

bool CredentialStore::remove(const QUuid& recordId, QString& error) const {
    error.clear();
    const auto source = path(recordId);
    if (source.isEmpty() || !ordinaryFile(source)) {
        error = "Invalid Remote Play credential record.";
        return false;
    }
    if (QFileInfo::exists(source) && !QFile::remove(source)) {
        error = "Could not remove the Remote Play credential record.";
        return false;
    }
    return true;
}
}
