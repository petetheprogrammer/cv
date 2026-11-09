#include "remote/stream_crypto.h"
#include "remote/crypto.h"
#include <QCryptographicHash>
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace apollo::remote;
void check(bool ok,const char* message){if(!ok){std::cerr<<message<<'\n';std::exit(1);}}
int main(){
#if defined(_WIN32) || defined(__APPLE__)
    const auto empty=crypto::aesGmac(QByteArray(16,'\0'),QByteArray(12,'\0'),{});
    check(empty && empty->toHex()=="58e2fccefa7e3061367f1d57a4e7455a","NIST empty GCM/GMAC vector failed");
    // Independent AESGCM (OpenSSL through cryptography 50.0.2) full tags for
    // key 00..0f, nonce 10..1f and AAD byte[i]=i%251. Exercise the portable
    // 128-bit nonce path even on Windows versions accepting it natively.
    const qsizetype gmacSizes[]={0,1,15,16,17,65,65536};
    const char* gmacTags[]={"48e8c88eadb042bfce785187d01fbdd4","fabb20176c617c00846be2ffa8ea05f2",
        "ac6fd3024a2e964efbd6b668a21e359f","76b1ddac37e23c93888e7daa55d5a740",
        "2c2c63aec04871003f7855abb8899e7d","22e3998387c3542797b8ba1f650795fa","09d6a792cc57947d937cbd1a437bf978"};
    for(int i=0;i<7;++i) {
        QByteArray data(gmacSizes[i],'\0');for(qsizetype j=0;j<data.size();++j)data[j]=char(j%251);
        const auto tag=crypto::aesGmac(QByteArray::fromHex("000102030405060708090a0b0c0d0e0f"),
            QByteArray::fromHex("101112131415161718191a1b1c1d1e1f"),data);
        check(tag && tag->toHex()==gmacTags[i],"128-bit nonce GMAC full-tag vector failed");
    }
    check(!crypto::aesGmac(QByteArray(16,'k'),QByteArray(16,'n'),QByteArray(65537,'a')),"Oversized GMAC input accepted");
    check(crypto::aesEcbBlocks(QByteArray::fromHex("000102030405060708090a0b0c0d0e0f"),QByteArray::fromHex("00112233445566778899aabbccddeeff"))==QByteArray::fromHex("69c4e0d86a7b0430d8cdb78070b4c55a"),"FIPS AES primitive vector failed");
    QByteArray handshake(16,'\0'),secret(32,'\0'),plain(97,'\0');
    for(int i=0;i<16;++i)handshake[i]=static_cast<char>(i);
    for(int i=0;i<32;++i)secret[i]=static_cast<char>(0xf0-i);
    for(int i=0;i<97;++i)plain[i]=static_cast<char>(i);
    const quint64 positions[]={0,1,15,16,17,44999,45000,45001,90000,90001,(quint64(1)<<32)+17,(quint64(1)<<40)+3};
    const qsizetype sizes[]={1,15,16,17,97};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for(quint8 dir=2;dir<=3;++dir){
        const auto crypt=StreamCrypto::derive(handshake,secret,dir);check(bool(crypt),"Stream key derivation failed");
        for(auto pos:positions)for(auto size:sizes){
            const auto input=plain.first(size);
            const auto cipher=crypt->transform(input,pos),tag=crypt->mac(input,pos);
            check(cipher && tag,"Stream crypto operation failed");hash.addData(*cipher);hash.addData(*tag);
            check(crypt->transform(*cipher,pos)==input && crypt->verify(input,pos,*tag),"Stream roundtrip or authentication failed");
            auto tampered=input;tampered[0]^=1;check(!crypt->verify(tampered,pos,*tag),"Altered packet passed authentication");
            for(int i=0;i<4;++i){auto wrong=*tag;wrong[i]^=1;check(!crypt->verify(input,pos,wrong),"Altered tag accepted");}
        }
        check(!crypt->transform("x",std::numeric_limits<quint64>::max()) && !crypt->transform(QByteArray(65505,'x'),0),"Stream limits ignored");
        check(!crypt->verify(plain,0,"short"),"Invalid authentication tag size accepted");
    }
    // Pinned chiaki-ng v1.10.0 independent encoder, 120 synthetic cases,
    // both directions, partial blocks, MAC key rotations, 32-bit wrap.
    check(hash.result().toHex()=="c6aac47a4db900110fd3b77ebb31598a2a9199ba23257361e8653080dfe722eb","Reference stream cipher/MAC mismatch");
    check(!StreamCrypto::derive(handshake,secret,0) && !StreamCrypto::derive(handshake.first(15),secret,2),"Invalid stream key input accepted");
    check(!crypto::aesGmac(handshake,"bad",plain) && !crypto::aesEcbBlocks(handshake,"unaligned"),"Invalid AES input accepted");
#endif
    std::cout<<"Remote Play stream encryption and packet authentication checks passed\n";
}
