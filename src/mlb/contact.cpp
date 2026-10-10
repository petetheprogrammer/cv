#include "contact.h"
#include <QJsonArray>
#include <QSet>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <vector>

namespace apollo::mlb {
namespace {
bool number(const QJsonValue& value, double low, double high) {
    return value.isDouble() && std::isfinite(value.toDouble()) && value.toDouble() >= low && value.toDouble() <= high;
}
bool integer(const QJsonValue& value, int low, int high) {
    return number(value, low, high) && value.toDouble() == value.toInt();
}
double median(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    return (values[(values.size()-1)/2] + values[values.size()/2])/2;
}
using Row = std::array<double, 3>;
// Small Householder QR, avoiding the squared condition number of normal
// equations. Times are normalized to [-1, 0]; reject rank-deficient tracks.
std::optional<Row> leastSquares(std::vector<Row> matrix, std::vector<double> values, int columns) {
    const auto rows = matrix.size();
    if(rows < static_cast<size_t>(columns)) return {};
    for(int col=0; col<columns; ++col) {
        double norm=0;
        for(size_t i=col;i<rows;++i) norm=std::hypot(norm,matrix[i][col]);
        if(!std::isfinite(norm) || norm<1e-12) return {};
        const double alpha=-std::copysign(norm,matrix[col][col]);
        std::vector<double> v(rows-col);
        for(size_t i=col;i<rows;++i)v[i-col]=matrix[i][col];
        v[0]-=alpha;
        double vv=0;for(double n:v)vv+=n*n;
        if(!std::isfinite(vv) || vv<=1e-24)return {};
        for(int j=col;j<columns;++j) {
            double dot=0;for(size_t i=col;i<rows;++i)dot+=v[i-col]*matrix[i][j];
            for(size_t i=col;i<rows;++i)matrix[i][j]-=2*v[i-col]*dot/vv;
        }
        double dot=0;for(size_t i=col;i<rows;++i)dot+=v[i-col]*values[i];
        for(size_t i=col;i<rows;++i)values[i]-=2*v[i-col]*dot/vv;
    }
    Row result{};
    for(int i=columns-1;i>=0;--i) {
        double value=values[i];for(int j=i+1;j<columns;++j)value-=matrix[i][j]*result[j];
        if(std::abs(matrix[i][i])<1e-12)return {};
        result[i]=value/matrix[i][i];if(!std::isfinite(result[i]))return {};
    }
    return result;
}
double polynomial(const Row& row,double t){return row[0]+row[1]*t+row[2]*t*t;}
}

std::optional<Calibration> Calibration::read(const QJsonObject& value,const QString& modelHash,QString& error) {
    const auto reject=[&](const char* why)->std::optional<Calibration>{error=QString::fromLatin1(why);return {};};
    if(value["schema"]!="apollo.swing-contact/1")return reject("Choose an Apollo contact-size calibration.");
    const auto dimensions=value["resolution"].toArray();
    if(dimensions.size()!=2 || !integer(dimensions[0],240,7680) || !integer(dimensions[1],240,7680))
        return reject("Contact calibration resolution is invalid.");
    if(!QRegularExpression("^[a-f0-9]{64}$").match(modelHash).hasMatch() || value["model_sha256"]!=modelHash)
        return reject("Contact calibration belongs to a different ball model.");
    if(!integer(value["button"],1,3) || !value["focus_detection"].isBool() || value["camera"].toString().trimmed().isEmpty())
        return reject("Contact calibration needs its camera, detection mode and swing button.");
    const auto samples=value["samples"].toArray();
    if(samples.size()<3 || samples.size()>100)return reject("Contact calibration needs at least three reviewed pitches.");
    QSet<QString> ids;std::vector<double> radii,errors,delays;
    const auto height=dimensions[1].toInt();
    for(const auto& item:samples) {
        const auto s=item.toObject();const auto id=s["pitch_id"].toString();
        if(!item.isObject() || id.isEmpty() || ids.contains(id) || s["reviewed"]!=true)
            return reject("Use distinct, visually reviewed contact pitches.");
        if(!number(s["radius_px"],2,height*.1) || !number(s["radius_uncertainty_px"],0,s["radius_px"].toDouble()*.1) ||
           !number(s["command_to_contact_ms"],40,1000))return reject("Contact reference measurements are invalid or too uncertain.");
        ids.insert(id);radii.push_back(s["radius_px"].toDouble());errors.push_back(s["radius_uncertainty_px"].toDouble());
        delays.push_back(s["command_to_contact_ms"].toDouble());
    }
    Calibration result;result.radius=median(radii);result.commandMs=median(delays);
    double mean=0;for(double r:radii)mean+=r/radii.size();double variance=0;
    for(size_t i=0;i<radii.size();++i) {
        if(std::abs(radii[i]-result.radius)>result.radius*.1 || std::abs(delays[i]-result.commandMs)>50)
            return reject("Contact pitches disagree in size or button-to-contact timing.");
        variance+=(radii[i]-mean)*(radii[i]-mean)/radii.size();
    }
    result.spread=std::max({.15,std::sqrt(variance),*std::max_element(errors.begin(),errors.end())});
    result.width=dimensions[0].toInt();result.height=height;result.button=value["button"].toInt();result.focus=value["focus_detection"].toBool();
    if(value.contains("pci_plane") && !value["pci_plane"].isNull()) {
        const auto p=value["pci_plane"].toObject();
        if(p["reviewed"]!=true || !integer(p["sample_count"],6,1000000) || !integer(p["validation_count"],3,1000000) ||
           !number(p["radius_px"],result.radius*.75,result.radius*1.5))return reject("PCI placement reference is invalid or unreviewed.");
        result.pciRadius=p["radius_px"].toDouble();
    }
    error.clear();return result;
}
bool Calibration::matches(int w,int h,bool cropped,int selectedButton,bool baseline) const {
    return w==width && h==height && cropped==focus && (selectedButton==button || (baseline && selectedButton>=1 && selectedButton<=3));
}
std::optional<Projection> ContactFit::project(qint64 ns) const {
    const double horizon=(ns-endNs)/1e6;
    if(horizon<0 || horizon>std::min(500.,spanMs*4))return {};
    const double t=horizon/spanMs,den=1+depthSlope*t;
    if(den<.2)return {};
    Projection result{{anchor[0]+polynomial(x,t)/den,anchor[1]+polynomial(y,t)/den},
        std::max(3.*height/1080,2*residual*std::max((1+t)*(1+t),1/den))};
    const double vx=(x[1]-x[0]*depthSlope+2*x[2]*t+depthSlope*x[2]*t*t)/(spanMs*den*den);
    const double vy=(y[1]-y[0]*depthSlope+2*y[2]*t+depthSlope*y[2]*t*t)/(spanMs*den*den);
    if(!std::isfinite(result.point[0]) || !std::isfinite(result.point[1]) || !std::isfinite(result.uncertainty) ||
       !std::isfinite(vx) || !std::isfinite(vy) || std::hypot(vx,vy)>height*.008 || result.uncertainty>height*.035)return {};
    return result;
}
std::optional<double> ContactFit::radiusAt(double reference,qint64 ns) const {
    const double horizon=(ns-endNs)/1e6;
    if(!std::isfinite(reference) || reference<=0 || horizon<0 || horizon>std::min(500.,spanMs*4))return {};
    const double target=(contactNs-endNs)/1e6/spanMs,depth=1+depthSlope*horizon/spanMs,referenceDepth=1+depthSlope*target;
    if(depth<.2 || referenceDepth<=0)return {};
    const double radius=reference*referenceDepth/depth;
    return std::isfinite(radius) && radius>0?std::optional<double>(radius):std::nullopt;
}
std::optional<qint64> ContactFit::timeAtRadius(double reference,double target) const {
    if(!std::isfinite(reference) || !std::isfinite(target) || reference<=0 || target<reference*.75 || target>reference*1.5 || depthSlope>=0)return {};
    const double referenceTime=(contactNs-endNs)/1e6/spanMs;
    const double horizon=((1+depthSlope*referenceTime)*reference/target-1)/depthSlope*spanMs;
    if(!std::isfinite(horizon) || horizon<0 || horizon>std::min(500.,spanMs*4))return {};
    return endNs+std::llround(horizon*1e6);
}
std::optional<ContactFit> fitContact(const std::deque<Observation>& samples,const Calibration& calibration,int height) {
    if(samples.size()<6 || samples.size()>40 || height<240 || height>7680)return {};
    const auto end=samples.back().ns;
    std::vector<Observation> recent;
    for(const auto& s:samples)if(s.ns<=end && end-s.ns<=240'000'000)recent.push_back(s);
    if(recent.size()<6)return {};
    for(size_t i=1;i<recent.size();++i)if(recent[i].ns<=recent[i-1].ns || recent[i].ns-recent[i-1].ns>75'000'000)return {};
    const double span=(end-recent.front().ns)/1e6;if(span<70)return {};
    std::vector<Row> matrix;std::vector<double> inverse,times;
    for(const auto& s:recent) {
        if(!std::isfinite(s.size[0]) || !std::isfinite(s.size[1]) || !std::isfinite(s.center[0]) || !std::isfinite(s.center[1]) ||
           std::min(s.size[0],s.size[1])<2 || std::max(s.size[0],s.size[1])/std::min(s.size[0],s.size[1])>1.6)return {};
        const double t=(s.ns-end)/1e6/span;times.push_back(t);matrix.push_back({1,t,t*t});inverse.push_back(4/(s.size[0]+s.size[1]));
    }
    const auto q=leastSquares(matrix,inverse,2);
    if(!q || (*q)[0]<=0 || (*q)[1]>=0)return {};
    double sumResidual=0,maxResidual=0,sumT=0,sumTT=0;
    for(size_t i=0;i<recent.size();++i) {
        const double r=inverse[i]-(*q)[0]-(*q)[1]*times[i];sumResidual+=r*r;maxResidual=std::max(maxResidual,std::abs(r));
        sumT+=times[i];sumTT+=times[i]*times[i];
    }
    const double relative=std::sqrt(sumResidual/recent.size())/(*q)[0],c=(*q)[1]/(*q)[0];
    if(c>=-.06 || relative>.025 || std::abs(c)<relative*6 || maxResidual/(*q)[0]>.06)return {};
    const double future=(1/calibration.radius-(*q)[0])/(*q)[1];
    if(future*span<0 || future*span>std::min(500.,span*4) || 1+c*future<.2)return {};
    const double determinant=recent.size()*sumTT-sumT*sumT;if(determinant<=1e-12)return {};
    const double inverseVariance=(sumTT-2*future*sumT+future*future*recent.size())/determinant;
    const double variance=sumResidual/std::max<size_t>(1,recent.size()-2);
    const double inverseError=std::sqrt(std::max(0.,variance*inverseVariance));
    const double timeError=std::hypot(inverseError,calibration.spread/(calibration.radius*calibration.radius))/std::abs((*q)[1])*span;
    if(!std::isfinite(timeError) || timeError>30)return {};
    std::vector<double> x,y;const auto anchor=recent.back().center;
    for(size_t i=0;i<recent.size();++i) {
        const double depth=1+c*times[i];x.push_back((recent[i].center[0]-anchor[0])*depth);y.push_back((recent[i].center[1]-anchor[1])*depth);
    }
    const auto cx=leastSquares(matrix,x,3),cy=leastSquares(matrix,y,3);if(!cx || !cy)return {};
    double rms=0;
    for(size_t i=0;i<recent.size();++i) {
        const double depth=1+c*times[i],dx=recent[i].center[0]-anchor[0]-polynomial(*cx,times[i])/depth;
        const double dy=recent[i].center[1]-anchor[1]-polynomial(*cy,times[i])/depth;rms+=dx*dx+dy*dy;
    }
    rms=std::sqrt(rms/recent.size());if(rms>std::max(2.,height*.004))return {};
    ContactFit result;result.endNs=end;result.contactNs=end+std::llround(future*span*1e6);result.spanMs=span;result.depthSlope=c;
    result.residual=rms;result.timeErrorMs=timeError;result.height=height;result.anchor=anchor;result.x=*cx;result.y=*cy;
    result.radiusRate=-(*q)[1]/((*q)[0]*(*q)[0]*span)*1000;
    result.velocity={((*cx)[1]-(*cx)[0]*c)/span,((*cy)[1]-(*cy)[0]*c)/span};
    return result.project(result.contactNs)?std::optional<ContactFit>(result):std::nullopt;
}
}
