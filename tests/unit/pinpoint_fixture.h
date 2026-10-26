#pragma once
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
inline QImage pinpointCue(){QImage image(32,32,QImage::Format_RGB888);for(int y=0;y<32;++y)for(int x=0;x<32;++x)image.setPixelColor(x,y,((x/4+y/4)%2)?QColor(30,220,90):QColor(200,30,210));return image;}
inline QJsonObject pinpointSettings(){const auto cue=pinpointCue();QByteArray bytes;for(int y=0;y<32;++y)bytes.append(reinterpret_cast<const char*>(cue.constScanLine(y)),96);
    return {{"pinpoint_profile",QJsonObject{{"schema",1},{"game","mlb26"},{"pitch","four-seam"},{"transport","titan"},{"gestureMs",350},{"minimumHoldMs",100},{"releaseMs",100},{"timeoutMs",1500},{"captureWidth",160},{"captureHeight",160},{"cueRect",QJsonArray{.2,.2,.2,.2}},{"cueRgb",QString::fromLatin1(bytes.toBase64())}}}};
}
inline QImage pinpointFrame(bool matched=false){QImage image(160,160,QImage::Format_RGB888);image.fill(Qt::black);if(matched){const auto cue=pinpointCue();for(int y=0;y<32;++y)for(int x=0;x<32;++x)image.setPixelColor(x+32,y+32,cue.pixelColor(x,y));}return image;}
