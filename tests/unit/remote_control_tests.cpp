#include "remote/control.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <cstdlib>
#include <iostream>
using namespace apollo::remote;
void check(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
int main(int argc, char** argv) {
    QCoreApplication app(argc,argv);
    QByteArray storedId;
    const auto id = QByteArray(1,0x4a) + QByteArray(74,'a');
    check(acceptSessionId(storedId,id)==SessionIdResult::First && acceptSessionId(storedId,id)==SessionIdResult::Duplicate,
        "Identical session notification must be idempotent");
    check(acceptSessionId(storedId,QByteArray(1,0x4a)+QByteArray(74,'b'))==SessionIdResult::Rejected && storedId==id,
        "Conflicting session ID replaced accepted identity");
    check(acceptSessionId(storedId,"invalid")==SessionIdResult::Rejected && storedId==id,"Invalid duplicate mutated identity");
    check(validSessionId(QByteArray(1,16)+QByteArray(16,'a')),"Current PS5 short identifier rejected");
    check(!validSessionId(QByteArray(1,16)+QByteArray(17,'a')) &&
        !validSessionId(QByteArray(1,15)+QByteArray(15,'a')) &&
        !validSessionId(QByteArray(1,16)+QByteArray(16,'\0')),"Invalid short identifier accepted");
    HttpResponse denied{503,{{"rp-application-reason","80108b10"}}, {}, {}};
    check(sessionResponseError(denied).contains("Another Remote Play session") &&
        sessionResponseError(denied).contains("HTTP 503"),"Session refusal reason lost");
    denied.headers["rp-application-reason"]="private-server-text";
    check(!sessionResponseError(denied).contains("private-server-text"),"Untrusted server text leaked into diagnostics");
    HttpResponse malformed{200,{{"rp-nonce","synthetic-secret"}}, {}, {}};
    check(sessionResponseError(malformed).contains("malformed session nonce") &&
        !sessionResponseError(malformed).contains("synthetic-secret"),"Nonce diagnostics leaked data");
    malformed.headers.clear(); check(sessionResponseError(malformed).contains("missing"),"Missing nonce diagnosis wrong");
    check(!SessionSecrets::derive(QByteArray(15,'x'),QByteArray(16,'x')),"Short nonce accepted");
    check(!SessionSecrets::derive(QByteArray(16,'x'),QByteArray(17,'x')),"Long pairing key accepted");
    HttpResponseParser headers(HttpResponseParser::BodyMode::SessionHeadersOnly);
    check(headers.feed("HTTP/1.1 200 OK\r\nRP-Version: 1.0\r\n\r\nnext") == ParseState::Complete &&
        headers.response()->body.isEmpty() && headers.response()->trailing == "next","Header-only handoff failed");
    for (const auto suffix : {"Content-Length: 1\r\n\r\nx","Transfer-Encoding: chunked\r\n\r\n"}) {
        HttpResponseParser reject(HttpResponseParser::BodyMode::SessionHeadersOnly);
        check(reject.feed(QByteArray("HTTP/1.1 200 OK\r\n")+suffix) == ParseState::Rejected,"Header-only mode allowed a body");
    }
#if defined(_WIN32) || defined(__APPLE__)
    QByteArray key(16,'\0'),nonce(16,'\0'),plain(37,'\0');
    for (int i=0;i<16;++i) key[i]=static_cast<char>(0xf0-i*7);
    for (int i=0;i<37;++i) plain[i]=static_cast<char>(i);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const quint64 counters[] = {0,1,5,255,std::numeric_limits<quint64>::max()};
    for (int a=0;a<32;++a) for (int b=0;b<32;++b) {
        for (int i=0;i<16;++i) nonce[i]=static_cast<char>(i*17+9);
        nonce[0]=static_cast<char>((a<<3)|7); nonce[7]=static_cast<char>((b<<3)|3);
        const auto secrets=SessionSecrets::derive(nonce,key); check(bool(secrets),"Session derivation failed");
        hash.addData(secrets->cipherKey); hash.addData(secrets->ivSeed);
        for (const auto counter:counters) {
            const auto cipher=secrets->transform(plain,counter,true);
            check(bool(cipher),"Session encrypt failed"); hash.addData(*cipher);
            check(secrets->transform(*cipher,counter,false) == plain,"Session decrypt mismatch");
        }
    }
    // Independent chiaki-ng v1.10.0 encoder, all 1,024 selector combinations,
    // five counters each, synthetic data only. Includes partial CFB blocks.
    check(hash.result().toHex() == "26738450ff1f26b8721999fb6d0cbb4b16271691f24fbbca01d9cbe66ebd52d4", "Session reference vector mismatch");
    const auto secrets=*SessionSecrets::derive(nonce,key);
    ControlCodec sender(secrets,1,5);
    const auto first=*sender.encode(0x33,QByteArray(1,0x4a)+QByteArray(74,'a'));
    const auto heartbeat=*sender.encode(0xfe,{});
    const auto last=*sender.encode(0x99,plain);
    const auto wire=first+heartbeat+last;
    for (int split=0;split<=wire.size();++split) {
        ControlCodec receiver(secrets);
        const auto a=receiver.feed(wire.first(split)); const auto b=receiver.feed(wire.sliced(split));
        check(a && b,"Split control stream rejected");
        const auto messages=*a+*b;
        check(messages.size()==3 && messages[0].type==0x33 && validSessionId(messages[0].payload) &&
            messages[1].type==0xfe && messages[1].payload.isEmpty() && messages[2].payload==plain && receiver.finish(),
            "Fragmentation or heartbeat counter damaged payload");
    }
    ControlCodec singleBytes(secrets); int count=0;
    for (const auto c:wire) { const auto batch=singleBytes.feed(QByteArray(1,c)); check(bool(batch),"Bytewise frame rejected"); count+=batch->size(); }
    check(count==3 && singleBytes.finish(),"Bytewise stream incomplete");
    for (int truncation=1;truncation<first.size();++truncation) {
        ControlCodec receiver(secrets); receiver.feed(first.first(truncation));
        check(!receiver.finish() && !receiver.feed(first),"Truncated stream not poisoned");
    }
    for (const auto malformed : {QByteArray::fromHex("0000100100330000"),QByteArray::fromHex("0000000000330001"),QByteArray(65537,'x')}) {
        ControlCodec receiver(secrets);
        check(!receiver.feed(malformed) && receiver.failed() && !receiver.encode(1,{}),"Oversized or reserved frame accepted");
    }
    ControlCodec exhausted(secrets,std::numeric_limits<quint64>::max(),1);
    check(bool(exhausted.encode(0x1fe,{})),"Bodyless heartbeat consumed a counter");
    check(!exhausted.encode(0x99,"x") && exhausted.failed(),"Outgoing counter wrapped");
    ControlCodec incomingExhausted(secrets,5,std::numeric_limits<quint64>::max());
    check(!incomingExhausted.feed(first),"Incoming counter wrapped");
    check(!validSessionId(QByteArray(1,0x4a)+QByteArray(23,'a')) &&
        !validSessionId(QByteArray(1,0x4a)+QByteArray(79,'a')) &&
        !validSessionId(QByteArray(1,0x4a)+QByteArray(24,'!')),"Invalid session identifier accepted");
    PairingCredentials c; c.console=QHostAddress("10.0.0.42"); c.registrationKey=QByteArray::fromHex("11223344000000000000000000000000"); c.sessionKey=key;
    check(sessionInitRequest(c).contains("RP-Registkey: 11223344\r\n"),"Registration key serialization incorrect");
    auto publicAddress=c; publicAddress.console=QHostAddress("8.8.8.8");
    check(sessionInitRequest(publicAddress).isEmpty() && !controlRequest(publicAddress,secrets,QByteArray(16,'a')),"Public session target accepted");
    const auto request=controlRequest(c,secrets,QByteArray(16,'a'));
    check(request && request->contains("RP-Auth: "+secrets.transform(c.registrationKey,0,true)->toBase64()+"\r\n") &&
        request->contains("RP-OSType: "+secrets.transform(QByteArray("Win10.0.0\0",10),2,true)->toBase64()+"\r\n"),"Control header encryption/counter wrong");
    HttpResponse r{200,{{"rp-version","1.0"},{"rp-nonce",nonce.toBase64()}},{},{}};
    check(sessionNonce(r)==nonce,"Valid session nonce rejected");
    r.headers["rp-nonce"]="invalid"; check(!sessionNonce(r),"Invalid nonce accepted");
    r.headers["rp-server-type"]=secrets.transform(QByteArray(1,2)+QByteArray(15,'\0'),0,true)->toBase64();
    check(controlResponseAccepted(r,secrets),"Valid server type rejected");
    r.headers["rp-prohibit"]="1"; check(!controlResponseAccepted(r,secrets),"Remote Play prohibition ignored");
    r.headers["rp-prohibit"]="unknown"; check(!controlResponseAccepted(r,secrets),"Unknown prohibition accepted");
    r.headers.remove("rp-prohibit"); r.status=403; check(!controlResponseAccepted(r,secrets),"Denied control accepted");
    r.status=200; r.headers.remove("rp-server-type"); check(!controlResponseAccepted(r,secrets),"Missing server confirmation accepted");
    std::atomic_bool cancel{true};
    check(probeControl(c,cancel).error=="Connection canceled.","Canceled probe attempted a connection");
#endif
    std::cout << "Remote Play session and control checks passed\n";
}
