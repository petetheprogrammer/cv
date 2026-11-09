#include "remote/credential_store.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <iostream>
#include <cstdlib>
void check(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);QTemporaryDir directory;check(directory.isValid(),"No test directory");
    apollo::remote::CredentialStore store(directory.path());const auto id=QUuid::createUuid();
    struct Cleanup{apollo::remote::CredentialStore& store;QUuid id;~Cleanup(){QString error;store.remove(id,error);}} cleanup{store,id};
    QString error;QByteArray data;
    check(store.save(id,"synthetic-test-record",error),"Keychain add failed");
    check(store.load(id,data,error)&&data=="synthetic-test-record","Keychain read failed");
    check(store.save(id,"updated-synthetic-record",error),"Keychain update failed");
    check(store.load(id,data,error)&&data=="updated-synthetic-record","Keychain update did not persist");
    check(store.remove(id,error)&&!store.load(id,data,error)&&data.isEmpty(),"Keychain delete failed");
    check(!store.save({},"invalid",error),"Invalid keychain ID accepted");
    std::cout<<"Isolated macOS Keychain add/read/update/delete checks passed\n";
}
