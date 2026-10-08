// Independent, bounded internal-slot installer. Never updates firmware,
// selects an output protocol, erases another slot, or automatically retries.
#include "titan/program_protocol.h"
#include "titan/builtin_controller.h"
#include "titan/overlapped_write.h"
#include <QCoreApplication>
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QElapsedTimer>
#include <algorithm>
#include <cstdio>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>
extern "C" {
#include <hidsdi.h>
#include <hidpi.h>
}
#endif
using namespace apollo::titan;
namespace {
QString digest(const QByteArray& bytes) {return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());}
void emitJson(const QJsonObject& value) {const auto line=QJsonDocument(value).toJson(QJsonDocument::Compact);std::fwrite(line.data(),1,line.size(),stdout);std::fputc('\n',stdout);std::fflush(stdout);}
#ifdef _WIN32
struct Handle { HANDLE value{INVALID_HANDLE_VALUE}; ~Handle(){if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value);} };
struct DeviceSet {HDEVINFO value;~DeviceSet(){if(value!=INVALID_HANDLE_VALUE)SetupDiDestroyDeviceInfoList(value);}};
struct Device {
    Handle handle;
    bool subscribed{};
    Device() {
        GUID guid{};HidD_GetHidGuid(&guid);
        DeviceSet set{SetupDiGetClassDevsW(&guid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE)};
        std::wstring path;
        for(DWORD index=0;;++index) {
            SP_DEVICE_INTERFACE_DATA item{};item.cbSize=sizeof(item);
            if(!SetupDiEnumDeviceInterfaces(set.value,nullptr,&guid,index,&item))break;
            DWORD size{};SetupDiGetDeviceInterfaceDetailW(set.value,&item,nullptr,0,&size,nullptr);
            if(size<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)||size>65536)continue;
            std::vector<std::byte> buffer(size);auto* detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.data());detail->cbSize=sizeof(*detail);
            if(!SetupDiGetDeviceInterfaceDetailW(set.value,&item,detail,size,nullptr,nullptr))continue;
            Handle metadata{CreateFileW(detail->DevicePath,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr)};
            HIDD_ATTRIBUTES attrs{};attrs.Size=sizeof(attrs);
            if(metadata.value==INVALID_HANDLE_VALUE||!HidD_GetAttributes(metadata.value,&attrs)||attrs.VendorID!=0x2508||attrs.ProductID!=0x0032)continue;
            PHIDP_PREPARSED_DATA prep{};if(!HidD_GetPreparsedData(metadata.value,&prep))continue;
            HIDP_CAPS caps{};auto ok=HidP_GetCaps(prep,&caps);HidD_FreePreparsedData(prep);
            if(ok!=HIDP_STATUS_SUCCESS||caps.UsagePage!=0xffff||caps.Usage!=1||caps.InputReportByteLength!=65||caps.OutputReportByteLength!=65)continue;
            if(!path.empty())throw QString("Connect only one Titan Two PROG device for installation.");
            path=detail->DevicePath;
        }
        if(path.empty())throw QString("Titan Two is unavailable or another application owns PROG.");
        handle.value=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
        if(handle.value==INVALID_HANDLE_VALUE)throw QString("Titan Two PROG is busy. Disconnect its current owner first.");
        if(!HidD_FlushQueue(handle.value))throw QString("Could not flush stale Titan reports.");
    }
    ~Device(){if(subscribed){try{command(0xf1);}catch(...){}}}
    void write(const GcvHidReport& report) {
        WindowsWriteApi api;
        const auto result=writeOverlappedReport(api,handle.value,report.data(),DWORD(report.size()),500);
        if(!result)throw QString("Titan USB write failed (%1). Do not retry an uncertain installation automatically.").arg(result.error);
    }
    void command(std::uint8_t kind){GcvHidReport r{};r[1]=kind;write(r);}
    std::optional<GcvHidReport> read(DWORD ms) {
        GcvHidReport r{};Handle event{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
        if(!event.value)throw QString("Could not allocate USB read event.");
        OVERLAPPED ov{};ov.hEvent=event.value;DWORD got{};
        if(!ReadFile(handle.value,r.data(),DWORD(r.size()),&got,&ov)) {
            if(GetLastError()!=ERROR_IO_PENDING)throw QString("Titan USB read failed.");
            const auto wait=WaitForSingleObject(event.value,ms);
            if(wait!=WAIT_OBJECT_0) {
                CancelIoEx(handle.value,&ov);
                const bool completed=GetOverlappedResult(handle.value,&ov,&got,TRUE)!=FALSE;
                if(!completed&&GetLastError()==ERROR_OPERATION_ABORTED&&wait==WAIT_TIMEOUT)return {};
                if(!completed)throw QString("Titan USB read could not be completed.");
            } else if(!GetOverlappedResult(handle.value,&ov,&got,TRUE))throw QString("Titan disconnected during maintenance.");
        }
        if(got!=65||r[0]!=0)throw QString("Unexpected Titan HID report size.");
        return r;
    }
};
struct Directory {
    SlotDirectory entries;
    std::array<QByteArray,9> raw;
};
Directory decodeDirectory(const QByteArray& bytes) {
    const auto parsed=parseSlotDirectory(std::span(reinterpret_cast<const std::uint8_t*>(bytes.constData()),bytes.size()));
    if(!parsed)throw QString("Unsupported Titan slot/translator directory. Nothing was programmed.");
    Directory result{*parsed,{}};int p=0;
    for(int n=0;n<9;++n) {
        const auto start=p;p+=3;
        if(result.entries[n].hasScript){p+=4;p=bytes.indexOf('\0',p)+3;p=bytes.indexOf('\0',p)+1;}
        result.raw[n]=bytes.mid(start,p-start);
    }
    return result;
}
std::optional<Directory> readDirectory(Device& dev,unsigned timeoutMs) {
    QByteArray payload;int length=0,index=0;QElapsedTimer timer;timer.start();
    while(timer.elapsed()<timeoutMs) {
        const auto r=dev.read(50);if(!r||(*r)[1]!=3)continue;
        const auto size=(int((*r)[2])<<8)|(*r)[3];const auto fragment=(*r)[4];
        if(size<27||size>4096||int(fragment)*60>=size)throw QString("Malformed slot response.");
        if(fragment==0){length=size;index=0;payload.clear();}
        if(size!=length||fragment!=index++)throw QString("Out-of-order slot response.");
        const auto amount=std::min(60,length-int(payload.size()));
        payload.append(reinterpret_cast<const char*>(r->data()+5),amount);
        if(payload.size()==length)return decodeDirectory(payload);
    }
    return {};
}
QString fingerprint(const Directory& dir,int slot,const QString& device){return digest(device.toUtf8()+QByteArray(1,'\0')+dir.raw[slot-1]);}
QJsonArray rows(const Directory& dir,const QString& device) {
    QJsonArray out;
    for(int n=0;n<9;++n) {
        const auto& s=dir.entries[n];
        const auto title=s.hasScript?QString("%1 v%2.%3").arg(QString::fromStdString(s.title)).arg(s.majorVersion).arg(s.minorVersion,2,10,QChar('0')):QString{};
        out.append(QJsonObject{{"number",n+1},{"status",n>=3?"unavailable":s.hasScript?"occupied":"empty"},
            {"title",s.hasScript?title:QStringLiteral("Empty")},{"info",QString::fromStdString(s.author)}, {"fingerprint",n<3?fingerprint(dir,n+1,device):QString{}},
            {"hasTranslator",false}});
    }
    return out;
}
#endif
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);QCommandLineParser parser;parser.addHelpOption();
    parser.addOptions({{"inspect","Read internal slot metadata only"},{"builtin","Install an embedded receiver","id"},
        {"describe-builtin","Verify embedded receiver offline; never opens USB","id"},{"prepare-action","Offline receipt stage","action"},{"program","Program a reviewed GBC image","path"},
        {"slot","Internal slot number","number"},{"expected-slot","Fresh slot fingerprint","sha256"},
        {"expected-image","Reviewed bytecode hash","sha256"},{"result","New JSON receipt path","path"}});
    parser.process(app);
    QJsonObject result{{"success",false},{"vendorHelperUsed",false},{"programmerReleased",true},{"programmingUncertain",false}};
    bool started=false;int code=1;
    const bool describe=parser.isSet("describe-builtin");
    const bool programming=parser.isSet("program")||parser.isSet("builtin");
    result["action"]=describe?parser.value("prepare-action"):programming?"ProgramSlot":"InspectSlots";
    try {
        if(int(parser.isSet("inspect"))+int(parser.isSet("program"))+int(parser.isSet("builtin"))+int(describe)!=1||!parser.isSet("result"))
            throw QString("Choose exactly one operation and a new receipt path.");
        if(parser.isSet("prepare-action")&&!describe)throw QString("prepare-action is only valid for offline description.");
        QByteArray data;
        if(describe||parser.isSet("builtin")) {
            const auto controller=builtinController(parser.value(describe?"describe-builtin":"builtin"));
            if(!controller)throw QString("Unknown embedded controller ID.");
            if(describe && parser.value("prepare-action")!="Prepare" && parser.value("prepare-action")!="Compile")
                throw QString("Choose Prepare or Compile for offline description.");
            const auto fields=controller->receipt(result["action"].toString());
            for(auto it=fields.begin();it!=fields.end();++it)result[it.key()]=it.value();
            result["compilerHash"]=unredirectedFileHash(QCoreApplication::applicationFilePath());
            if(result["compilerHash"].toString().isEmpty())throw QString("Native installer identity could not be verified.");
            data=controller->bytecode;
        } else if(parser.isSet("program")) {
            QFile file(parser.value("program"));
            if(!file.open(QIODevice::ReadOnly)||file.size()<13||file.size()>8192)throw QString("Invalid bytecode file size.");
            data=file.readAll();
        }
        if(programming && digest(data)!=parser.value("expected-image"))throw QString("Bytecode changed since review.");
        if(programming) {
            bool valid=false;const auto slot=parser.value("slot").toInt(&valid);
            if(!valid||slot<1||slot>3||parser.value("expected-slot").size()!=64)
                throw QString("A reviewed internal slot and fingerprint are required.");
        }
        if(QFile::exists(parser.value("result")))throw QString("Receipt exists; use a new path.");
        if(describe) {
            result["success"]=true;code=0;
            result["message"]="Embedded compiled controller verified; no source or bytecode file was extracted.";
        } else {
        if(qEnvironmentVariable("APOLLO_TEST_NO_HARDWARE")=="1")
            throw QString("Hardware access is disabled for this test process.");
#ifdef _WIN32
        FILETIME creation{},exit{},kernel{},user{};
        if(GetProcessTimes(GetCurrentProcess(),&creation,&exit,&kernel,&user)) {
            const auto stamp=(quint64(creation.dwHighDateTime)<<32)|creation.dwLowDateTime;
            emitJson(QJsonObject{{"event","host_started"},{"processId",qint64(GetCurrentProcessId())},
                {"processPath",QCoreApplication::applicationFilePath()},{"creationFileTime",QString::number(stamp)}});
        }
        Device dev;dev.command(1);QElapsedTimer timer;timer.start();QByteArray identity;
        while(timer.elapsed()<2000) {
            auto r=dev.read(100);if(!r||(*r)[1]!=1)continue;
            if((*r)[2]!=0||(*r)[3]!=34||(*r)[4]!=0)throw QString("Unsupported Titan identity report.");
            identity=QByteArray(reinterpret_cast<const char*>(r->data()+5),34);break;
        }
        if(identity.size()!=34||identity.left(4)!=QByteArray::fromHex("010c0301"))throw QString("Direct programming is verified only for Titan firmware 1.12.3.1.");
        const auto device=digest(identity);
        result["device"]=QJsonObject{{"firmware","1.12.3.1"},{"fingerprint",device}};
        dev.command(0xf0);dev.subscribed=true;dev.command(3);
        auto before=readDirectory(dev,2000);if(!before)throw QString("Titan did not return a complete slot directory.");
        result["slots"]=rows(*before,device);result["slotVerification"]="reported";
        if(programming) {
            bool valid=false;const auto slot=parser.value("slot").toInt(&valid);
            if(!valid||slot<1||slot>3)throw QString("Only internal slots 1 to 3 are supported.");
            if(fingerprint(*before,slot,device)!=parser.value("expected-slot"))throw QString("The Titan or target slot changed since review. Nothing was programmed.");
            if(before->raw[slot-1].size()<3 || before->raw[slot-1][2]!=0)throw QString("A translator slot cannot be replaced by this installer.");
            const auto bytes=std::span(reinterpret_cast<const std::uint8_t*>(data.constData()),data.size());
            const auto image=inspectProgramImage(bytes);const auto reports=buildProgramReports(slot,bytes);
            if(!image||!reports)throw QString("Unsupported GPC2 image envelope.");
            QByteArray expected;expected.append(char(slot));expected.append(char(1));expected.append(char(0));
            expected.append(reinterpret_cast<const char*>(image->metadataBytes.data()),qsizetype(image->metadataBytes.size()));
            if(before->raw[slot-1]==expected)throw QString("Same metadata is already installed; use a new METAINFO version to verify replacement.");
            result["beforeSlots"]=rows(*before,device);result["bytecodeHash"]=digest(data);result["programmedSlot"]=slot;
            emitJson(QJsonObject{{"event","programming_started"},{"slot",slot}});
            started=true;QElapsedTimer batch;batch.start();
            for(const auto& report:*reports) {
                if(batch.elapsed()>3000)throw QString("Slot write deadline exceeded.");
                dev.write(report);
            }
            auto after=readDirectory(dev,3000);
            if(!after||after->raw[slot-1]!=expected)throw QString("Titan did not confirm the new slot metadata. Inspect before retrying.");
            for(int n=0;n<9;++n)if(n!=slot-1&&after->raw[n]!=before->raw[n])throw QString("Another slot changed during programming. Inspect the Titan.");
            // A second read independently confirms the new directory persists.
            dev.command(3);auto checked=readDirectory(dev,2000);
            if(!checked||checked->raw!=after->raw)throw QString("Post-install directory verification failed.");
            result["slots"]=rows(*checked,device);result["slotVerification"]="reported-title-after-install";
            result["verification"]="reported-metadata-after-install";result["bytecodeReadbackVerified"]=false;
            result["message"]="Installed directly through Apollo and verified slot metadata; other slots are unchanged.";
        } else result["message"]="Memory slots read directly from Titan Two.";
        result["success"]=true;code=0;
#else
        throw QString("Titan maintenance currently requires Windows.");
#endif
        }
    } catch(const QString& error){result["message"]=error;result["programmingUncertain"]=started;}
      catch(...){result["message"]="Unexpected native Titan maintenance failure.";result["programmingUncertain"]=started;}
    if(!parser.value("result").isEmpty()&&!QFile::exists(parser.value("result"))) {
        QFile out(parser.value("result"));if(!out.open(QIODevice::WriteOnly|QIODevice::NewOnly)||out.write(QJsonDocument(result).toJson())<0)code=1;
    }
    emitJson(result);return code;
}
