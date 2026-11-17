#include "network_latency_chart.h"
#include <QPainter>
#include <QPainterPath>
#include <QLinearGradient>

namespace apollo::app {
NetworkLatencyChart::NetworkLatencyChart(QWidget* parent):QWidget(parent) {
    setObjectName("netxLatencyChart");setMinimumSize(240,190);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    setAccessibleName("PC round-trip latency over the last 60 seconds");
    setToolTip("Actual ICMP replies from this PC. Missing replies and sampling gaps are not connected. This is not one-way or game-server delay.");
}
void NetworkLatencyChart::setSamples(const std::vector<network::Sample>& samples,std::uint64_t now,bool active) {
    lines_=latencyTrace(samples,now);active_=active;update();
}
void NetworkLatencyChart::paintEvent(QPaintEvent*) {
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);p.setBrush(QColor("#dfe1dd"));p.drawRoundedRect(rect().adjusted(0,0,-1,-1),10,10);
    const QRectF plot(45,30,std::max(1,width()-61),std::max(1,height()-64));
    double peak{};std::size_t count{};
    for(const auto& line:lines_)for(const auto& point:line){peak=std::max(peak,point.rttMs);++count;}
    const double maximum=std::max(10.,std::ceil(peak*1.15/5)*5);
    auto font=p.font();font.setPixelSize(11);p.setFont(font);
    p.setPen(QColor("#495663"));p.drawText(QRectF(12,7,100,18),Qt::AlignLeft,"PC RTT · ms");
    p.drawText(QRectF(width()-135,7,120,18),Qt::AlignRight,active_?"LIVE · 60 seconds":count?"Last recording":"Waiting for replies");
    for(int i=0;i<3;++i) {
        const auto y=plot.top()+i*plot.height()/2;
        p.setPen(QColor("#bbc3c2"));p.drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y));
        p.setPen(QColor("#495663"));p.drawText(QRectF(3,y-9,34,18),Qt::AlignRight|Qt::AlignVCenter,QString::number(maximum*(2-i)/2,'f',0));
    }
    for(int i=0;i<5;++i) {
        const auto x=plot.left()+i*plot.width()/4;
        p.setPen(QColor("#bbc3c2"));p.drawLine(QPointF(x,plot.top()),QPointF(x,plot.bottom()));
        p.setPen(QColor("#495663"));p.drawText(QRectF(x-23,plot.bottom()+8,46,18),Qt::AlignCenter,i==4?"Now":QString("−%1s").arg(60-i*15));
    }
    if(!count) {
        p.setPen(QColor("#495663"));p.drawText(plot,Qt::AlignCenter|Qt::TextWordWrap,"Start monitoring to see your connection.\nNo measurements yet.");return;
    }
    auto position=[&](const LatencyTracePoint& v){return QPointF(plot.right()-v.secondsAgo/60*plot.width(),plot.bottom()-v.rttMs/maximum*plot.height());};
    p.save();p.setClipRect(plot.adjusted(-3,-3,3,3));
    for(const auto& line:lines_) {
        QPainterPath path;path.moveTo(position(line.front()));
        for(std::size_t i=1;i<line.size();++i)path.lineTo(position(line[i]));
        if(line.size()>1) {
            auto area=path;area.lineTo(position(line.back()).x(),plot.bottom());area.lineTo(position(line.front()).x(),plot.bottom());area.closeSubpath();
            QLinearGradient fade(plot.topLeft(),plot.bottomLeft());fade.setColorAt(0,QColor(50,163,216,65));fade.setColorAt(1,QColor(50,163,216,3));
            p.fillPath(area,fade);p.setPen(QPen(QColor("#18638c"),2.2));p.drawPath(path);
        } else {p.setPen(Qt::NoPen);p.setBrush(QColor("#18638c"));p.drawEllipse(position(line.front()),2.5,2.5);}
    }
    const auto& last=lines_.back().back();
    if(active_&&last.secondsAgo<=2.5){p.setPen(QPen(QColor("#80c8f2"),1.5));p.setBrush(QColor("#18638c"));p.drawEllipse(position(last),3.5,3.5);}
    p.restore();
}
}
