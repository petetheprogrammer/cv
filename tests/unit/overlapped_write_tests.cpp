#include "titan/overlapped_write.h"
#include <array>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using namespace apollo::titan;
namespace {
int checks{};
void check(bool value,const char* message) {
    ++checks;
    if(!value){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}
}
struct FakeApi {
    bool createOkay=true,startOkay=false,finishOkay=true;
    DWORD startError=ERROR_IO_PENDING,finishError=ERROR_SUCCESS,waitResult=WAIT_OBJECT_0;
    DWORD transferred=65,lastError{};
    bool pending=false,closed=false;
    OVERLAPPED* exactOperation{};
    std::vector<std::string> calls;
    HANDLE event(){calls.push_back("event");lastError=ERROR_NOT_ENOUGH_MEMORY;return createOkay?reinterpret_cast<HANDLE>(2):nullptr;}
    void close(HANDLE){check(!pending,"Event/buffer lifetime extends through completed cancellation");calls.push_back("close");closed=true;}
    bool start(HANDLE,const void*,DWORD,DWORD& bytes,OVERLAPPED& operation){
        calls.push_back("start");exactOperation=&operation;lastError=startError;
        pending=!startOkay&&startError==ERROR_IO_PENDING;
        if(startOkay)bytes=transferred;
        return startOkay;
    }
    DWORD wait(HANDLE,DWORD){calls.push_back("wait");lastError=ERROR_INVALID_HANDLE;return waitResult;}
    void cancel(HANDLE,OVERLAPPED& operation){
        check(&operation==exactOperation,"Cancellation addresses only this write, never an outstanding input read");
        calls.push_back("cancel");lastError=ERROR_NOT_FOUND; // completion may win the cancellation race
    }
    bool finish(HANDLE,OVERLAPPED& operation,DWORD& bytes){
        check(&operation==exactOperation,"Completion is drained for the exact submitted write");
        calls.push_back("finish");pending=false;bytes=transferred;lastError=finishError;return finishOkay;
    }
    DWORD error(){return lastError;}
};
ReportWriteResult write(FakeApi& api){
    const std::array<unsigned char,65> report{};
    return writeOverlappedReport(api,reinterpret_cast<HANDLE>(1),report.data(),65,1);
}
}
int main(){
    {
        FakeApi api;api.startOkay=true;const auto result=write(api);
        check(bool(result)&&!result.waitTimedOut&&result.transferred==65,"Synchronous full report completes");
        check(api.calls==std::vector<std::string>{"event","start","close"},"Synchronous completion never waits or cancels");
    }
    {
        FakeApi api;const auto result=write(api);
        check(bool(result)&&!result.waitTimedOut,"Ordinary overlapped write completes");
        check(api.calls==std::vector<std::string>{"event","start","wait","finish","close"},"Normal completion is drained before freeing its event");
    }
    {
        FakeApi api;api.waitResult=WAIT_TIMEOUT;const auto result=write(api);
        check(bool(result)&&result.waitTimedOut&&result.error==ERROR_SUCCESS,"A completed write that raced cancellation is not a false USB disconnect");
        check(api.calls==std::vector<std::string>{"event","start","wait","cancel","finish","close"},"Timeout cancellation is explicitly drained and checked");
    }
    {
        FakeApi api;api.waitResult=WAIT_TIMEOUT;api.finishOkay=false;api.finishError=ERROR_OPERATION_ABORTED;api.transferred=0;
        const auto result=write(api);
        check(result.state==ReportWriteState::CancelledAtDeadline&&result.error==ERROR_OPERATION_ABORTED,"Confirmed deadline cancellation stays distinguishable from a driver error");
        check(canDropCancelledReport(result,1),"Cancelled single-report aim/meter feedback is dropped without closing input monitoring");
        check(!canDropCancelledReport(result,2),"Uncertain fragmented payload still ends its transport session");
        auto partial=result;partial.transferred=1;
        check(!canDropCancelledReport(partial,1),"A partial byte count is never accepted as a clean cancellation");
    }
    for(const DWORD waited:std::array<DWORD,2>{WAIT_OBJECT_0,WAIT_TIMEOUT}){
        FakeApi api;api.waitResult=waited;api.finishOkay=false;api.finishError=ERROR_DEVICE_NOT_CONNECTED;api.transferred=0;
        const auto result=write(api);
        check(result.state==ReportWriteState::Failed&&result.error==ERROR_DEVICE_NOT_CONNECTED,"Actual device removal remains a transport fault even after a wait timeout");
        check(!canDropCancelledReport(result,1),"Device removal never becomes a normal feedback drop");
    }
    {
        FakeApi api;api.startError=ERROR_ACCESS_DENIED;const auto result=write(api);
        check(!result&&result.error==ERROR_ACCESS_DENIED,"Immediate driver error retains its Windows code");
        check(api.calls==std::vector<std::string>{"event","start","close"},"An operation that was not submitted is never cancelled or drained");
    }
    {
        FakeApi api;api.waitResult=WAIT_FAILED;const auto result=write(api);
        check(!result&&result.error==ERROR_INVALID_HANDLE,"Wait failure is retained after cancellation changes GetLastError");
        check(api.closed&&!api.pending,"A failed wait still drains the outstanding operation");
    }
    {
        FakeApi api;api.transferred=64;const auto result=write(api);
        check(!result&&result.error==ERROR_WRITE_FAULT&&result.transferred==64,"Short completion is never reported as a complete HID report");
    }
    {
        FakeApi api;api.createOkay=false;const auto result=write(api);
        check(!result&&result.error==ERROR_NOT_ENOUGH_MEMORY&&api.calls==std::vector<std::string>{"event"},"Event allocation failure never submits USB work");
    }
    std::cout<<"PASS: "<<checks<<" overlapped write completion/cancellation checks (injected Windows outcomes; no hardware).\n";
}
