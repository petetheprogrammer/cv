#pragma once
#include <QAbstractScrollArea>
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QWheelEvent>

namespace apollo::app {
// Scrolling over a value always navigates its surrounding panel. This also
// applies to focused fields; editing uses typing, arrow keys, clicks or drag.
inline void scrollValueParent(QWidget* control, QWheelEvent* event) {
    const int delta=event->pixelDelta().y() ? event->pixelDelta().y() : event->angleDelta().y();
    for (auto* parent=control->parentWidget(); parent; parent=parent->parentWidget()) {
        auto* area=qobject_cast<QAbstractScrollArea*>(parent);
        if (!area) continue;
        auto* bar=area->verticalScrollBar();
        if (!delta || (delta>0 && bar->value()<=bar->minimum()) ||
            (delta<0 && bar->value()>=bar->maximum())) continue;
        QWheelEvent forwarded(area->viewport()->mapFromGlobal(event->globalPosition().toPoint()),
            event->globalPosition(),event->pixelDelta(),event->angleDelta(),event->buttons(),
            event->modifiers(),event->phase(),event->inverted(),event->source(),event->pointingDevice());
        QApplication::sendEvent(area->viewport(),&forwarded);
        event->accept(); return;
    }
    event->ignore();
}
class ValueSpinBox final : public QSpinBox {
public:
    explicit ValueSpinBox(QWidget* parent=nullptr) : QSpinBox(parent) { lineEdit()->installEventFilter(this); }
protected:
    void wheelEvent(QWheelEvent* event) override { scrollValueParent(this,event); }
    bool eventFilter(QObject* watched,QEvent* event) override {
        if (watched==lineEdit() && event->type()==QEvent::Wheel) {
            scrollValueParent(this,static_cast<QWheelEvent*>(event)); return true;
        }
        return QSpinBox::eventFilter(watched,event);
    }
};
class ValueComboBox final : public QComboBox {
public:
    using QComboBox::QComboBox;
protected:
    void wheelEvent(QWheelEvent* event) override { scrollValueParent(this,event); }
};
class ValueDoubleSpinBox final : public QDoubleSpinBox {
public:
    explicit ValueDoubleSpinBox(QWidget* parent=nullptr) : QDoubleSpinBox(parent) { lineEdit()->installEventFilter(this); }
protected:
    void wheelEvent(QWheelEvent* event) override { scrollValueParent(this,event); }
    bool eventFilter(QObject* watched,QEvent* event) override {
        if (watched==lineEdit() && event->type()==QEvent::Wheel) {
            scrollValueParent(this,static_cast<QWheelEvent*>(event)); return true;
        }
        return QDoubleSpinBox::eventFilter(watched,event);
    }
};
class ValueSlider final : public QSlider {
public:
    using QSlider::QSlider;
protected:
    void wheelEvent(QWheelEvent* event) override { scrollValueParent(this,event); }
};
}
