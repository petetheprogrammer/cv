#include "remote/key_exchange.h"
#include "remote/crypto.h"
#include <cstdlib>
#include <iostream>
using namespace apollo::remote;
void check(bool ok,const char* message) {if(!ok){std::cerr<<message<<'\n';std::exit(1);}}
int main() {
#if defined(_WIN32) || defined(__APPLE__)
    auto first=StreamKeyExchange::create(),second=StreamKeyExchange::create();
    check(first && second,"Windows secp256k1 key generation failed");
    const QByteArray handshake(16,'h');
    const auto a=first->publicKey(),b=second->publicKey();
    check(a.size()==65 && a[0]==4 && b.size()==65 && a!=b,"Invalid or reused ephemeral public key");
    const auto sigA=first->signature(handshake),sigB=second->signature(handshake);
    check(sigA && sigB && *sigA==crypto::hmacSha256(handshake,a),"Public key authentication failed");
    const auto secretA=first->sharedSecret(b,*sigB,handshake),secretB=second->sharedSecret(a,*sigA,handshake);
    check(secretA && secretB && secretA->size()==32 && secretA==secretB,"Shared secrets differ");
    // SEC 2 secp256k1 generator: a synthetic peer with private scalar 1.
    // d * G has exactly our own public X coordinate, independently checking
    // CNG's RAW_SECRET byte order without exporting any private key.
    const auto generator=QByteArray::fromHex("0479be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798"
        "483ada7726a3c4655da4fbfc0e1108a8fd17b448a68554199c47d08ffb10d4b8");
    check(first->sharedSecret(generator,crypto::hmacSha256(handshake,generator),handshake)==a.sliced(1,32),"Known generator agreement or byte order failed");
    for(int i=0;i<32;++i){auto wrong=*sigB;wrong[i]^=1;check(!first->sharedSecret(b,wrong,handshake),"Altered signature accepted");}
    check(!first->sharedSecret(b,*sigB,QByteArray(16,'x')),"Wrong handshake secret accepted");
    const auto invalidPoint=QByteArray(1,4)+QByteArray(64,'\0');
    check(!first->sharedSecret(invalidPoint,crypto::hmacSha256(handshake,invalidPoint),handshake),"Invalid curve point accepted");
    auto compressed=b;compressed[0]=2;
    check(!first->sharedSecret(compressed,crypto::hmacSha256(handshake,compressed),handshake),"Unsupported point encoding accepted");
    check(!first->signature("short") && !first->sharedSecret(b.first(64),*sigB,handshake) &&
        !first->sharedSecret(b,sigB->first(31),handshake),"Malformed key exchange accepted");
    auto moved=std::move(*first);
    check(first->publicKey().isEmpty() && !first->signature(handshake) && moved.publicKey()==a,"Moved key lifetime broken");
    check(moved.sharedSecret(b,*sigB,handshake)==secretA,"Moved key agreement failed");
#endif
    std::cout<<"Remote Play ephemeral authenticated key agreement checks passed\n";
}
