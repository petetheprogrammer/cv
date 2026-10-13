#include "package_reuse.h"
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <QtEndian>
#include <algorithm>

namespace apollo::updates {
namespace {
constexpr qint64 maxPackage = 2147483648LL, maxDirectory = 16*1024*1024, tailSize = 65557;
constexpr qint64 blockSize = 1024*1024, minimumEntry = 65536;
quint16 u16(const QByteArray& b, qsizetype p) { return qFromLittleEndian<quint16>(b.constData()+p); }
quint32 u32(const QByteArray& b, qsizetype p) { return qFromLittleEndian<quint32>(b.constData()+p); }
struct Directory { qint64 offset{}, size{}; int count{}; };
struct Entry { QByteArray name, identity; qint64 offset{}, span{}, compressed{}; };
struct Segment { qint64 source{}, target{}, size{}; };

bool directory(const QByteArray& tail, qint64 size, Directory& out) {
    if(size<22 || size>maxPackage || tail.size()!=std::min(size,tailSize))return false;
    for(qsizetype p=tail.size()-22;p>=0;--p) {
        if(u32(tail,p)!=0x06054b50 || p+22+u16(tail,p+20)!=tail.size())continue;
        const auto count=u16(tail,p+10);
        if(u16(tail,p+4)||u16(tail,p+6)||!count||count==65535||u16(tail,p+8)!=count)return false;
        out={u32(tail,p+16),u32(tail,p+12),count};
        // ZIP64, multipart archives and nonstandard trailers use full download.
        return out.size>=46LL*count && out.size<=maxDirectory &&
            out.offset>=0 && out.offset+out.size==size-tail.size()+p;
    }
    return false;
}
bool entries(const QByteArray& bytes, const Directory& dir, QList<Entry>& out) {
    if(bytes.size()!=dir.size)return false;
    QSet<QByteArray> names;qsizetype p=0;
    for(int i=0;i<dir.count;++i) {
        if(p+46>bytes.size()||u32(bytes,p)!=0x02014b50)return false;
        const auto length=46+u16(bytes,p+28)+u16(bytes,p+30)+u16(bytes,p+32);
        if(p+length>bytes.size()||u16(bytes,p+34)||u16(bytes,p+6)>20 ||
           (u16(bytes,p+8)&~quint16(0x080e)) || (u16(bytes,p+10)!=0&&u16(bytes,p+10)!=8) ||
           u32(bytes,p+20)==0xffffffff||u32(bytes,p+24)==0xffffffff)return false;
        auto name=bytes.mid(p+46,u16(bytes,p+28));
        const auto parts=name.split('/');
        if(name.isEmpty()||name.startsWith('/')||name.contains('\\')||name.contains(':')||
           parts.contains("..")||parts.contains(".")||names.contains(name.toLower()))return false;
        for(const auto c:name)if(static_cast<unsigned char>(c)<32)return false;
        const auto mode=(u32(bytes,p+38)>>16)&0170000;
        if(mode && mode!=0100000 && mode!=0040000)return false; // no links/devices
        names.insert(name.toLower());
        auto identity=bytes.mid(p,length);identity.replace(42,4,QByteArray(4,'\0'));
        out.append({name,identity,u32(bytes,p+42),0,u32(bytes,p+20)});p+=length;
    }
    if(p!=bytes.size())return false;
    std::sort(out.begin(),out.end(),[](const Entry& a,const Entry& b){return a.offset<b.offset;});
    for(qsizetype i=0;i<out.size();++i) {
        auto& entry=out[i];entry.span=(i+1<out.size()?out[i+1].offset:dir.offset)-entry.offset;
        const auto minimum=30+entry.name.size()+entry.compressed;
        if(entry.offset<0||entry.span<minimum||entry.span>minimum+65535+24)return false;
    }
    return !out.isEmpty()&&out.front().offset==0;
}
bool plainFile(const QString& path) {
    QFileInfo item(path);
    if(!item.isFile()||item.size()<22||item.size()>maxPackage)return false;
    for(;;) {
        if(item.isSymLink()||item.isJunction())return false;
        const auto parent=item.absolutePath();if(parent==item.absoluteFilePath())break;
        item.setFile(parent);
    }
    return true;
}
bool readDirectory(QFile& base,QList<Entry>& result) {
    Directory dir;
    if(!base.seek(std::max(0LL,base.size()-tailSize))||
       !directory(base.read(tailSize),base.size(),dir)||!base.seek(dir.offset))return false;
    return entries(base.read(dir.size),dir,result);
}
QList<Segment> plan(const QList<Entry>& oldEntries,const QList<Entry>& newEntries) {
    QHash<QByteArray,const Entry*> old;
    for(const auto& entry:oldEntries)old.insert(entry.name,&entry);
    QList<Segment> result;
    for(const auto& entry:newEntries) {
        if(!entry.name.startsWith("lib/app/python-runtime/")||entry.name.endsWith('/')||entry.compressed<minimumEntry)continue;
        const auto found=old.value(entry.name);
        if(found&&found->identity==entry.identity&&found->span==entry.span)
            result.append({found->offset,entry.offset,entry.span});
    }
    return result;
}

// Requests are sequential, same-URL, bounded and never follow redirects. The
// range response is only a transport; it cannot replace signed package trust.
class Fetcher {
public:
    Fetcher(QNetworkRequest request_,qint64 size_,const std::atomic_bool& cancelled_,ReuseResult& result_)
        :request(std::move(request_)),size(size_),cancelled(cancelled_),result(result_){}
    QNetworkAccessManager network;
    QNetworkRequest request;
    qint64 size;
    const std::atomic_bool& cancelled;
    ReuseResult& result;
    bool get(qint64 start,qint64 length,const std::function<bool(const QByteArray&)>& sink) {
        if(cancelled||start<0||length<1||start>size-length)return false;
        auto req=request;
        req.setRawHeader("Range","bytes="+QByteArray::number(start)+"-"+QByteArray::number(start+length-1));
        req.setRawHeader("Accept-Encoding","identity");
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        req.setTransferTimeout(30000);
        auto* reply=network.get(req);reply->setReadBufferSize(blockSize);
        QEventLoop loop;QTimer cancellation; cancellation.setInterval(50);
        bool valid=true,headers=false;qint64 received=0;
        const auto validate=[&]{
            if(headers||!valid)return;
            headers=true;
            const auto encoding=reply->rawHeader("Content-Encoding").trimmed().toLower();
            const auto range="bytes "+QByteArray::number(start)+"-"+QByteArray::number(start+length-1)+"/"+QByteArray::number(size);
            bool numeric=false;const auto contentLength=reply->rawHeader("Content-Length").toLongLong(&numeric);
            valid=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==206 &&
                !reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid() &&
                reply->rawHeader("Content-Range")==range && (encoding.isEmpty()||encoding=="identity") &&
                (!reply->hasRawHeader("Content-Length")||(numeric&&contentLength==length));
            if(!valid)reply->abort();
        };
        const auto consume=[&]{
            validate();
            while(valid&&reply->bytesAvailable()>0) {
                if(cancelled){valid=false;reply->abort();break;}
                const auto bytes=reply->read(blockSize);result.downloaded+=bytes.size();received+=bytes.size();
                if(received>length||bytes.isEmpty()||!sink(bytes)){valid=false;reply->abort();break;}
            }
        };
        QObject::connect(reply,&QNetworkReply::metaDataChanged,&loop,validate);
        QObject::connect(reply,&QNetworkReply::readyRead,&loop,consume);
        QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
        QObject::connect(&cancellation,&QTimer::timeout,&loop,[&]{if(cancelled)reply->abort();});
        cancellation.start();if(!reply->isFinished())loop.exec();consume();
        const bool ok=valid&&!cancelled&&reply->error()==QNetworkReply::NoError&&received==length;
        delete reply;return ok;
    }
};
}

QStringList installedPackageBases(const QString& binaryDirectory,const QString& version,const QString& channel,const QString& dataDirectory) {
    static const QRegularExpression versionPattern("^[0-9]+\\.[0-9]+\\.[0-9]+$");
    static const QRegularExpression channelPattern("^[a-z][a-z0-9-]{0,31}$");
    if(!versionPattern.match(version).hasMatch()||!channelPattern.match(channel).hasMatch())return {};
    const auto prefix="ApolloProject.Apollo-"+version;
    const auto packages=QDir(binaryDirectory).absoluteFilePath("../packages/");
    QStringList result{packages+prefix+"-full.nupkg",packages+prefix+"-"+channel+"-full.nupkg"};
    // Velopack installs retain a package cache. Also accept the previous verified
    // download stage when the updater retained it for restart/apply.
    QDir stages(dataDirectory+"/updates");
    const auto folders=stages.entryList({"download-*"},QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks,QDir::Time);
    for(const auto& folder:folders.mid(0,16))result.append(stages.filePath(folder+"/"+prefix+"-"+channel+"-full.nupkg"));
    QStringList usable;
    for(const auto& path:result)if(plainFile(path)){usable.append(QDir::cleanPath(path));if(usable.size()==3)break;}
    return usable;
}

ReuseResult reusePackage(const Release& release,QNetworkRequest request,const QStringList& bases,
                        const QString& destination,const std::atomic_bool& cancelled,
                        const std::function<void(qint64)>& progress,bool loopbackTest) {
    ReuseResult result;
    const auto attempt=[&]() -> bool {
        const auto url=request.url();
        if(bases.isEmpty()||release.size<22||release.size>maxPackage||release.sha256.size()!=64||
           url!=release.url||!url.isValid()||!url.userInfo().isEmpty()||url.hasFragment()||
           (url.scheme()!="https"&&!(loopbackTest&&url.scheme()=="http"&&QHostAddress(url.host()).isLoopback())))return false;
        Fetcher fetch(request,release.size,cancelled,result);
        QByteArray tail,central;Directory dir;
        const auto length=std::min(release.size,tailSize);
        if(!fetch.get(release.size-length,length,[&](const QByteArray& b){tail+=b;return true;})||
           !directory(tail,release.size,dir))return false;
        if(!fetch.get(dir.offset,dir.size,[&](const QByteArray& b){central+=b;return true;}))return false;
        QList<Entry> target;if(!entries(central,dir,target))return false;
        QFile base;QList<Segment> segments;
        for(const auto& path:bases.mid(0,3)) {
            if(cancelled||!plainFile(path))continue;
            base.setFileName(path);if(!base.open(QIODevice::ReadOnly))continue;
            QList<Entry> source;
            if(readDirectory(base,source))segments=plan(source,target);
            qint64 saved=0;for(const auto& segment:segments)saved+=segment.size;
            if(!segments.isEmpty()&&segments.size()<=256&&saved>=std::max(minimumEntry,release.size/4))break;
            segments.clear();base.close();
        }
        if(segments.isEmpty()||cancelled)return false;
        QSaveFile output(destination);if(!output.open(QIODevice::WriteOnly))return false;
        QCryptographicHash hash(QCryptographicHash::Sha256);qint64 position=0;
        const auto append=[&](const QByteArray& bytes){
            if(cancelled||position>release.size-bytes.size()||output.write(bytes)!=bytes.size())return false;
            hash.addData(bytes);position+=bytes.size();if(progress)progress(position);return true;
        };
        for(const auto& segment:segments) {
            if(segment.target>position&&!fetch.get(position,segment.target-position,append))return false;
            if(!base.seek(segment.source))return false;
            qint64 remaining=segment.size;
            while(remaining>0) {
                const auto bytes=base.read(std::min(remaining,blockSize));
                if(bytes.isEmpty()||!append(bytes))return false;
                remaining-=bytes.size();result.reused+=bytes.size();
            }
        }
        if(position<release.size&&!fetch.get(position,release.size-position,append))return false;
        if(cancelled||position!=release.size||hash.result().toHex()!=release.sha256)return false;
        return output.commit();
    };
    const bool ready=attempt();
    result.status=ready?ReuseResult::Ready:(cancelled?ReuseResult::Cancelled:ReuseResult::Fallback);
    return result;
}
}
