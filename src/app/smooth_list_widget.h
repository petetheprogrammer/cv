#pragma once
#include <QApplication>
#include <QHideEvent>
#include <QKeyEvent>
#include <QListWidget>
#include <QMouseEvent>
#include <QScrollBar>
#include <QStyleHints>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <algorithm>

namespace apollo::app {
// Animate mouse-wheel notches; preserve native touchpad pixel motion. Selection,
// keyboard navigation and scrollbar dragging remain ordinary list operations.
class SmoothListWidget final : public QListWidget {
public:
    explicit SmoothListWidget(QWidget* parent=nullptr):QListWidget(parent),scroll_(this) {
        setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        verticalScrollBar()->setSingleStep(18);
        scroll_.setDuration(140);
        scroll_.setEasingCurve(QEasingCurve::OutCubic);
        connect(&scroll_,&QVariantAnimation::valueChanged,this,[this](const QVariant& value){
            verticalScrollBar()->setValue(qRound(value.toDouble()));
        });
        connect(verticalScrollBar(),&QScrollBar::sliderPressed,&scroll_,&QVariantAnimation::stop);
        connect(verticalScrollBar(),&QScrollBar::actionTriggered,&scroll_,&QVariantAnimation::stop);
        connect(this,&QListWidget::currentItemChanged,&scroll_,&QVariantAnimation::stop);
    }
    void stopScrolling(){scroll_.stop();}
protected:
    void wheelEvent(QWheelEvent* event) override {
        auto* bar=verticalScrollBar();
        if(bar->maximum()<=bar->minimum() || (!event->pixelDelta().y()&&!event->angleDelta().y())) {
            QListWidget::wheelEvent(event);return;
        }
        if(event->pixelDelta().y()) {
            scroll_.stop();
            const auto value=std::clamp(bar->value()-event->pixelDelta().y(),bar->minimum(),bar->maximum());
            if(value==bar->value()){event->ignore();return;}
            bar->setValue(value);event->accept();return;
        }
        const double distance=-event->angleDelta().y()/120.*QApplication::styleHints()->wheelScrollLines()*bar->singleStep();
        double target=scroll_.state()==QAbstractAnimation::Running?scroll_.endValue().toDouble():bar->value();
        if((target-bar->value())*distance<0)target=bar->value(); // Reverse immediately.
        target=std::clamp(target+distance,double(bar->minimum()),double(bar->maximum()));
        if(target==bar->value()){scroll_.stop();event->ignore();return;}
        scroll_.stop();scroll_.setStartValue(double(bar->value()));scroll_.setEndValue(target);scroll_.start();
        event->accept();
    }
    void keyPressEvent(QKeyEvent* event) override {scroll_.stop();QListWidget::keyPressEvent(event);}
    void mousePressEvent(QMouseEvent* event) override {scroll_.stop();QListWidget::mousePressEvent(event);}
    void hideEvent(QHideEvent* event) override {scroll_.stop();QListWidget::hideEvent(event);}
private:
    QVariantAnimation scroll_;
};
}
