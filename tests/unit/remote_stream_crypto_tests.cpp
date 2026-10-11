#include "remote/stream_crypto.h"
#include "remote/crypto.h"
#include <QCryptographicHash>
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace apollo::remote;
void check(bool ok,const char* message){if(!ok){std::cerr<<message<<'\n';std::exit(1);}}
int main(){
#ifdef _WIN32
    const auto empty=crypto::aesGmac(QByteArray(16,'\0'),QByteArray(12,'\0'),{});
    check(empty && empty->toHex()=="58e2fccefa7e3061367f1d57a4e7455a","NIST empty GCM/GMAC vector failed");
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
