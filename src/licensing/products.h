#pragma once
#include <QString>
namespace apollo::licensing {
inline bool paidProduct(const QString& key){return key=="auto-swing" || key=="aim-engine" || key=="auto-green";}
inline QString productName(const QString& key){return key=="auto-swing"?"Auto Swing":key=="aim-engine"?"Aim Engine":key=="auto-green"?"Auto Green":"Unknown product";}
}
