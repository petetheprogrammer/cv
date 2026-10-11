#include "remote/credential_store.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdlib>
#include <iostream>
using namespace apollo::remote;
namespace {
void check(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
QByteArray read(const QString& path) {
    QFile file(path); check(file.open(QIODevice::ReadOnly), "Read failed"); return file.readAll();
}
void write(const QString& path, const QByteArray& data) {
    QFile file(path); check(file.open(QIODevice::WriteOnly), "Write failed");
    check(file.write(data) == data.size(), "Write truncated");
}
}
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    check(temp.isValid(), "Temporary store unavailable");
    CredentialStore store(temp.path());
    const auto id = QUuid::createUuid(), other = QUuid::createUuid();
    const auto path = QDir(temp.path()).filePath(id.toString(QUuid::WithoutBraces) + ".dpapi");
    const auto otherPath = QDir(temp.path()).filePath(other.toString(QUuid::WithoutBraces) + ".dpapi");
    // Synthetic material only. Never load a real user's pairing in a test.
    constexpr char secretBytes[] = "synthetic-test-pairing-not-a-real-key\0binary";
    const QByteArray secret(secretBytes, sizeof(secretBytes) - 1);
    QString error;
    QByteArray plain;
    check(!store.save({}, secret, error), "Null record ID accepted");
    check(!CredentialStore("relative/path").save(id, secret, error), "Relative store accepted");
    check(!store.save(id, QByteArray(CredentialStore::RecordLimit + 1, 'x'), error), "Oversized record accepted");
    check(!store.save(id, {}, error), "Empty record accepted");
#ifdef _WIN32
    check(store.save(id, secret, error) && error.isEmpty(), "Protection failed");
    const auto first = read(path);
    check(!first.contains(secret) && !first.contains("synthetic-test"), "Plaintext present on disk");
    check(store.load(id, plain, error) && plain == secret && error.isEmpty(), "Round trip failed");
    check(store.save(id, secret, error) && read(path) != first, "Encryption must use fresh randomness");
    write(otherPath, first);
    plain = secret;
    check(!store.load(other, plain, error) && plain.isEmpty(), "Record identity swap accepted");
    auto tampered = first; tampered[tampered.size() - 1] ^= 1; write(path, tampered);
    check(!store.load(id, plain, error) && plain.isEmpty(), "Modified encrypted record accepted");
    write(path, first.first(12));
    check(!store.load(id, plain, error), "Truncated encrypted record accepted");
    write(path, QByteArray(30000, 'A'));
    check(!store.load(id, plain, error), "Oversized file accepted");
    write(path, first);
    check(!store.save(id, {}, error) && read(path) == first, "Invalid save damaged previous record");
    check(store.remove(id, error) && !QFile::exists(path), "Remove failed");
    plain = secret;
    check(!store.load(id, plain, error) && plain.isEmpty(), "Missing record reused old output");
    check(store.remove(id, error), "Removing already absent record must be harmless");
    check(QFile::exists(otherPath), "Removal affected another record");
#else
    check(!store.save(id, secret, error), "Unsupported platform wrote plaintext fallback");
    check(QDir(temp.path()).entryList(QDir::Files).isEmpty(), "Unsupported platform created a file");
#endif
    std::cout << "Remote Play protected credential checks passed\n";
}
