#pragma once
#include <cstddef>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace apollo::titan {
enum class ReportWriteState { Complete, CancelledAtDeadline, Failed };
struct ReportWriteResult {
    ReportWriteState state{ReportWriteState::Failed};
    DWORD error{}, transferred{};
    bool waitTimedOut{};
    explicit operator bool() const noexcept { return state==ReportWriteState::Complete; }
};

struct WindowsWriteApi {
    HANDLE event() const { return CreateEventW(nullptr,TRUE,FALSE,nullptr); }
    void close(HANDLE value) const { CloseHandle(value); }
    bool start(HANDLE device,const void* bytes,DWORD size,DWORD& transferred,OVERLAPPED& operation) const {
        return WriteFile(device,bytes,size,&transferred,&operation)!=FALSE;
    }
    DWORD wait(HANDLE event,DWORD timeout) const { return WaitForSingleObject(event,timeout); }
    void cancel(HANDLE device,OVERLAPPED& operation) const { CancelIoEx(device,&operation); }
    bool finish(HANDLE device,OVERLAPPED& operation,DWORD& transferred) const {
        return GetOverlappedResult(device,&operation,&transferred,TRUE)!=FALSE;
    }
    DWORD error() const { return GetLastError(); }
};

// A wait timeout is not the operation's completion result. Cancellation can
// race a successful write; always drain and inspect that exact OVERLAPPED.
// Api is injectable to exercise completion/cancellation races without USB.
template<class Api>
ReportWriteResult writeOverlappedReport(Api& api,HANDLE device,const void* bytes,DWORD size,DWORD timeout) {
    const auto event=api.event();
    if(!event) return {ReportWriteState::Failed,api.error()};
    OVERLAPPED operation{}; operation.hEvent=event;
    bool pending=false;
    struct Cleanup {
        Api& api; HANDLE device,event; OVERLAPPED& operation; bool& pending;
        ~Cleanup() {
            if(pending) {DWORD ignored{};api.cancel(device,operation);api.finish(device,operation,ignored);}
            api.close(event);
        }
    } cleanup{api,device,event,operation,pending};
    DWORD transferred{};
    bool timedOut=false;
    if(!api.start(device,bytes,size,transferred,operation)) {
        const auto startError=api.error();
        if(startError!=ERROR_IO_PENDING) return {ReportWriteState::Failed,startError,transferred};
        pending=true;
        const auto waited=api.wait(event,timeout);
        const auto waitError=waited==WAIT_FAILED?api.error():ERROR_GEN_FAILURE;
        timedOut=waited==WAIT_TIMEOUT;
        if(waited!=WAIT_OBJECT_0) api.cancel(device,operation);
        const auto completed=api.finish(device,operation,transferred);
        const auto completionError=completed?ERROR_SUCCESS:api.error();
        pending=false;
        if(waited!=WAIT_OBJECT_0 && !timedOut)
            return {ReportWriteState::Failed,waitError,transferred};
        if(!completed) {
            const auto state=timedOut && completionError==ERROR_OPERATION_ABORTED
                ? ReportWriteState::CancelledAtDeadline : ReportWriteState::Failed;
            return {state,completionError,transferred,timedOut};
        }
    }
    return {transferred==size?ReportWriteState::Complete:ReportWriteState::Failed,
            static_cast<DWORD>(transferred==size?ERROR_SUCCESS:ERROR_WRITE_FAULT),transferred,timedOut};
}

// A cancelled single-report message cannot leave a fragmented GCV assembly.
// No retries: the next fresh result supersedes it. Multi-report uncertainty
// and actual device/driver failures still require ending the connection.
inline bool canDropCancelledReport(const ReportWriteResult& result,std::size_t reports) noexcept {
    return reports==1 && result.state==ReportWriteState::CancelledAtDeadline && result.transferred==0;
}
}
#endif
