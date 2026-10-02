#include "device_key.h"
#include <QCryptographicHash>
#include <cstring>
#include <mutex>
#ifdef _WIN32
#include <windows.h>
#include <ncrypt.h>
#include <bcrypt.h>
#endif
namespace apollo::licensing {
namespace {
// DER SubjectPublicKeyInfo prefix for an uncompressed NIST P-256 point.
const QByteArray prefix=QByteArray::fromHex("3059301306072a8648ce3d020106082a8648ce3d03010703420004");
}
struct DeviceKey::Impl {
    mutable std::recursive_mutex mutex;
    QString name, protection;
#ifdef _WIN32
    NCRYPT_PROV_HANDLE provider{}; NCRYPT_KEY_HANDLE key{};
    void reset() { if(key)NCryptFreeObject(key); if(provider)NCryptFreeObject(provider); key=provider=0; }
    ~Impl(){reset();}
#endif
};
DeviceKey::DeviceKey():impl_(std::make_unique<Impl>()){}
DeviceKey::~DeviceKey()=default;
bool DeviceKey::open(const QString& name,bool softwareOnly) {
    std::lock_guard guard(impl_->mutex);
#ifdef _WIN32
    impl_->reset(); impl_->name=name;
    const auto wide=name.toStdWString();
    // Check BOTH stores before creating, preserving a software fallback after TPM upgrades.
    for(int create=0;create<2;++create)for(int software=softwareOnly?1:0;software<2;++software) {
        impl_->reset();
        if(NCryptOpenStorageProvider(&impl_->provider,software?MS_KEY_STORAGE_PROVIDER:MS_PLATFORM_CRYPTO_PROVIDER,0))continue;
        auto result=NCryptOpenKey(impl_->provider,&impl_->key,wide.c_str(),0,NCRYPT_SILENT_FLAG);
        if(result && create && result==NTE_BAD_KEYSET) {
            result=NCryptCreatePersistedKey(impl_->provider,&impl_->key,NCRYPT_ECDSA_P256_ALGORITHM,wide.c_str(),0,0);
            DWORD policy=0;
            if(!result)result=NCryptSetProperty(impl_->key,NCRYPT_EXPORT_POLICY_PROPERTY,reinterpret_cast<PBYTE>(&policy),sizeof(policy),0);
            if(!result)result=NCryptFinalizeKey(impl_->key,NCRYPT_SILENT_FLAG);
        }
        if(!result && !exportable() && publicSpki().size()==91) {
            impl_->protection=software?"software":"tpm"; return true;
        }
    }
    impl_->reset();
#endif
    return false;
}
QByteArray DeviceKey::publicSpki() const {
    std::lock_guard guard(impl_->mutex);
#ifdef _WIN32
    QByteArray blob(72,0); DWORD size=0;
    if(!impl_->key || NCryptExportKey(impl_->key,0,BCRYPT_ECCPUBLIC_BLOB,nullptr,reinterpret_cast<PBYTE>(blob.data()),blob.size(),&size,0) || size!=72)return {};
    BCRYPT_ECCKEY_BLOB header{};std::memcpy(&header,blob.constData(),sizeof(header));
    if(header.dwMagic!=BCRYPT_ECDSA_PUBLIC_P256_MAGIC || header.cbKey!=32)return {};
    return prefix+blob.mid(8);
#else
    return {};
#endif
}
QString DeviceKey::id() const {return QString::fromLatin1(QCryptographicHash::hash(publicSpki(),QCryptographicHash::Sha256).toHex());}
QString DeviceKey::protection() const {std::lock_guard guard(impl_->mutex);return impl_->protection;}
bool DeviceKey::exportable() const {
    std::lock_guard guard(impl_->mutex);
#ifdef _WIN32
    DWORD policy=0,size=0;
    return !impl_->key || NCryptGetProperty(impl_->key,NCRYPT_EXPORT_POLICY_PROPERTY,reinterpret_cast<PBYTE>(&policy),sizeof(policy),&size,0) || policy!=0;
#else
    return true;
#endif
}
QByteArray DeviceKey::sign(const QByteArray& message) const {
    std::lock_guard guard(impl_->mutex);
#ifdef _WIN32
    auto digest=QCryptographicHash::hash(message,QCryptographicHash::Sha256);
    QByteArray signature(64,0);DWORD size=0;
    if(!impl_->key || NCryptSignHash(impl_->key,nullptr,reinterpret_cast<PBYTE>(digest.data()),digest.size(),reinterpret_cast<PBYTE>(signature.data()),signature.size(),&size,NCRYPT_SILENT_FLAG) || size!=64)return {};
    return signature;
#else
    return {};
#endif
}
bool DeviceKey::verify(const QByteArray& spki,const QByteArray& message,const QByteArray& signature) {
#ifdef _WIN32
    if(spki.size()!=91 || !spki.startsWith(prefix) || signature.size()!=64)return false;
    BCRYPT_ALG_HANDLE algorithm{};BCRYPT_KEY_HANDLE key{};
    if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_ECDSA_P256_ALGORITHM,nullptr,0))return false;
    BCRYPT_ECCKEY_BLOB header{BCRYPT_ECDSA_PUBLIC_P256_MAGIC,32};
    QByteArray blob(reinterpret_cast<const char*>(&header),sizeof(header));blob+=spki.right(64);
    auto digest=QCryptographicHash::hash(message,QCryptographicHash::Sha256);
    const bool valid=!BCryptImportKeyPair(algorithm,nullptr,BCRYPT_ECCPUBLIC_BLOB,&key,reinterpret_cast<PUCHAR>(blob.data()),blob.size(),0) &&
        !BCryptVerifySignature(key,nullptr,reinterpret_cast<PUCHAR>(digest.data()),digest.size(),reinterpret_cast<PUCHAR>(const_cast<char*>(signature.constData())),signature.size(),0);
    if(key)BCryptDestroyKey(key);BCryptCloseAlgorithmProvider(algorithm,0);return valid;
#else
    return false;
#endif
}
bool DeviceKey::deleteTestKey() {
    std::lock_guard guard(impl_->mutex);
#ifdef _WIN32
    if(!impl_->name.startsWith("Apollo.AutomatedTest.") || !impl_->key)return false;
    if(NCryptDeleteKey(impl_->key,0))return false;impl_->key=0;return true;
#else
    return false;
#endif
}
}
