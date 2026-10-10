#include "dataset_studio.h"
#include "training_panel.h"
#include "model_library.h"
#include "pitch_studio.h"
#include "value_controls.h"
#include <QComboBox>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressBar>
#include <QRegularExpression>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QSlider>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace apollo::app {
namespace {
QJsonObject readObject(const QString& path) {
    QFile file(path); if(!file.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}
bool writeObject(const QString& path, const QJsonObject& value) {
    QSaveFile file(path); const auto bytes=QJsonDocument(value).toJson();
    return file.open(QIODevice::WriteOnly) && file.write(bytes)==bytes.size() && file.commit();
}
QString dependency(const QString& suffix) {
    QDir root(QCoreApplication::applicationDirPath());
    for(int i=0;i<5;++i) { const auto path=root.filePath(".deps/"+suffix); if(QFileInfo::exists(path)) return path; root.cdUp(); }
    return {};
}
QPushButton* button(const QString& title, const QString& id, QBoxLayout* layout) {
    auto* result=new QPushButton(title); result->setObjectName(id); layout->addWidget(result); return result;
}
bool videoFile(const QUrl& url) {
    static const QStringList extensions{"mp4","mkv","mov","avi","webm","m4v"};
    return url.isLocalFile() && extensions.contains(QFileInfo(url.toLocalFile()).suffix().toLower());
}
QString annotationState(const QJsonObject& value) {
    const auto review=value["review"].toString("pending");
    if(review=="approved")return "Approved";
    if(review=="skipped")return value["auto_skip"].toObject()["reason"]=="pitch_downtime"&&!value["edited"].toBool()?"Auto-skipped: downtime":"Excluded";
    if(value["edited"].toBool())return "Edited - needs approval";
    if(!value.contains("generated_at"))return "SAM not run";
    return QString("SAM: %1 boxes").arg(value["boxes"].toArray().size());
}
QLabel* description(const QString& text,QBoxLayout* layout) {
    auto* label=new QLabel(text);label->setWordWrap(true);label->setProperty("studioHint",true);
    label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);layout->addWidget(label);return label;
}
void primary(QPushButton* button) { button->setProperty("studioPrimary",true); }
QString durationText(double seconds) {
    const auto total=static_cast<qint64>(std::ceil(std::clamp(seconds,0.,315360000.)));
    if(total>=3600)return QString("%1h %2m").arg(total/3600).arg((total%3600)/60);
    if(total>=60)return QString("%1m %2s").arg(total/60).arg(total%60);
    return QString("%1s").arg(total);
}
QList<QPointF> rectangleHandles(const QRectF& rect) {
    return {rect.topLeft(),{rect.center().x(),rect.top()},rect.topRight(),{rect.right(),rect.center().y()},
            rect.bottomRight(),{rect.center().x(),rect.bottom()},rect.bottomLeft(),{rect.left(),rect.center().y()}};
}
// A folder is the dataset, so ask for its name and location explicitly instead
// of presenting a file-save dialog with a made-up filename.
QString newDatasetFolder(QWidget* parent,const QString& title,const QString& action,
                         const QString& initialParent,const QString& initialName) {
    QDialog dialog(parent);dialog.setObjectName("annotationFolderDialog");dialog.setWindowTitle(title);dialog.resize(460,290);
    auto* layout=new QVBoxLayout(&dialog);layout->setSpacing(10);
    description("Choose a name and location. Apollo will create a new folder for this dataset.",layout);
    auto* form=new QFormLayout;form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    auto* name=new QLineEdit(initialName);name->setObjectName("annotationFolderName");name->setMaxLength(100);form->addRow("Dataset name",name);
    auto* location=new QWidget;auto* row=new QHBoxLayout(location);row->setContentsMargins(0,0,0,0);
    auto* folder=new QLineEdit(QDir::toNativeSeparators(initialParent));folder->setObjectName("annotationFolderParent");folder->setReadOnly(true);row->addWidget(folder,1);
    auto* browse=button("Browse...","annotationFolderBrowse",row);form->addRow("Save in",location);layout->addLayout(form);
    auto* hint=description({},layout);hint->setObjectName("annotationFolderHint");layout->addStretch();
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Cancel);auto* accept=buttons->addButton(action,QDialogButtonBox::AcceptRole);accept->setObjectName("annotationFolderAccept");primary(accept);layout->addWidget(buttons);
    QString destination;
    const auto validate=[&]{
        const auto value=name->text().trimmed();
        static const QRegularExpression invalid(R"([<>:"/\\|?*\x00-\x1f])");
        static const QRegularExpression reserved(R"(^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(\.|$))",QRegularExpression::CaseInsensitiveOption);
        destination=QDir(folder->text()).filePath(value);
        QString error;
        if(value.isEmpty())error="Enter a dataset name.";
        else if(value=="."||value==".."||value.endsWith('.')||invalid.match(value).hasMatch()||reserved.match(value).hasMatch())error="Use a folder name without slashes or special characters.";
        else if(!QFileInfo(folder->text()).isDir())error="Choose an existing folder to save in.";
        else if(QFileInfo::exists(destination))error="That name already exists here. Choose another name or location.";
        accept->setEnabled(error.isEmpty());hint->setText(error.isEmpty()?"New folder: "+QDir::toNativeSeparators(destination):error);
    };
    QObject::connect(name,&QLineEdit::textChanged,&dialog,validate);
    QObject::connect(browse,&QPushButton::clicked,&dialog,[&]{const auto path=QFileDialog::getExistingDirectory(&dialog,"Save dataset in",folder->text());if(!path.isEmpty()){folder->setText(QDir::toNativeSeparators(path));validate();}});
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{validate();if(accept->isEnabled())dialog.accept();});
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    validate();name->selectAll();name->setFocus();
    return dialog.exec()==QDialog::Accepted?QDir::cleanPath(destination):QString{};
}
}

AnnotationCanvas::AnnotationCanvas(QWidget* parent):QWidget(parent) {
    setObjectName("annotationCanvas"); setMinimumSize(300,200); setFocusPolicy(Qt::StrongFocus);setMouseTracking(true);
    setAccessibleName("Annotation editor. Drag empty space to add an enemy box; drag a box to move it or its corner to resize. Delete removes selected box. Control Z undoes.");
}
void AnnotationCanvas::setFrame(QImage image,const QJsonArray& boxes) {
    if(draggingRegion_)editingRegion()=regionBefore_;draggingRegion_=drawingRegion_=false;
    image_=std::move(image); boxes_.clear(); history_.clear(); selected_=-1; drawing_=moving_=panning_=false;pan_={};
    if(image_.isNull())finishAreaEditing();
    for(const auto& value:boxes) { const auto b=value.toArray(); if(b.size()==4) boxes_.append(QRectF(QPointF(b[0].toDouble(),b[1].toDouble()),QPointF(b[2].toDouble(),b[3].toDouble()))); }
    update();if(onViewChanged)onViewChanged();if(onSelectionChanged)onSelectionChanged();
}
void AnnotationCanvas::setIgnoreTopRight(bool enabled) {
    ignoreTopRight_=enabled;if(!enabled)setEditingIgnoreArea(false);update();
}
bool AnnotationCanvas::setIgnoreRegion(const QRectF& normalized) {return setRegion(ignoreRegion_,normalized);}
bool AnnotationCanvas::setDetectionRegion(const QRectF& normalized) {return setRegion(detectionRegion_,normalized);}
bool AnnotationCanvas::setRegion(QRectF& destination,const QRectF& normalized) {
    const QList<double> edges{normalized.left(),normalized.top(),normalized.right(),normalized.bottom()};
    if(std::any_of(edges.begin(),edges.end(),[](double value){return !std::isfinite(value)||value<-1e-12||value>1+1e-12;})||normalized.width()<=0||normalized.height()<=0)return false;
    const auto round=[](double value){return std::round(std::clamp(value,0.,1.)*1e12)/1e12;};
    QRectF region(QPointF(round(edges[0]),round(edges[1])),QPointF(round(edges[2]),round(edges[3])));
    if(region.width()<=0||region.height()<=0)return false;
    if(std::abs(edges[0]-2./3)<1e-12&&std::abs(edges[1])<1e-12&&std::abs(edges[2]-1)<1e-12&&std::abs(edges[3]-1./3)<1e-12)region={2./3,0,1./3,1./3};
    destination=region;update();return true;
}
void AnnotationCanvas::refreshImage(QImage image) {
    if(image.size()!=image_.size()){setFrame(std::move(image),{});return;}
    image_=std::move(image);update();
}
QRectF AnnotationCanvas::ignoredImageRect() const {return sourceRect(ignoreRegion_);}
QRectF AnnotationCanvas::detectionImageRect() const {return sourceRect(detectionRegion_);}
QRectF AnnotationCanvas::sourceRect(const QRectF& region) const {
    if(image_.isNull())return {};
    const double left=std::max(0.,std::floor(region.left()*image_.width()+1e-7));
    const double top=std::max(0.,std::floor(region.top()*image_.height()+1e-7));
    const double right=std::min(double(image_.width()),std::ceil(region.right()*image_.width()-1e-7));
    const double bottom=std::min(double(image_.height()),std::ceil(region.bottom()*image_.height()-1e-7));
    return QRectF(QPointF(left,top),QPointF(right,bottom));
}
void AnnotationCanvas::setEditingIgnoreArea(bool enabled) {
    if(enabled&&ignoreTopRight_&&!image_.isNull())setAreaEditing(1);
    else if(editingIgnoreArea())finishAreaEditing();
}
void AnnotationCanvas::setDetectionWindow(bool enabled) {
    detectionWindow_=enabled;if(!enabled)setEditingDetectionArea(false);update();
}
void AnnotationCanvas::setEditingDetectionArea(bool enabled) {
    if(enabled&&detectionWindow_&&!image_.isNull())setAreaEditing(2);
    else if(editingDetectionArea())finishAreaEditing();
}
void AnnotationCanvas::finishAreaEditing(){setAreaEditing(0);}
QRectF& AnnotationCanvas::editingRegion(){return editingDetectionArea()?detectionRegion_:ignoreRegion_;}
QRectF AnnotationCanvas::editingImageRect() const {return editingDetectionArea()?detectionImageRect():ignoredImageRect();}
void AnnotationCanvas::regionChanged(){
    const auto callback=editingDetectionArea()?onDetectionRegionChanged:onIgnoreRegionChanged;
    if(callback)callback();
}
void AnnotationCanvas::setAreaEditing(int mode) {
    if(mode==editingArea_&&!draggingRegion_)return;
    if(draggingRegion_)editingRegion()=regionBefore_;
    draggingRegion_=drawingRegion_=false;editingArea_=mode;selected_=-1;unsetCursor();
    if(mode)setCursor(Qt::CrossCursor);
    update();if(onIgnoreEditingChanged)onIgnoreEditingChanged();
}
QJsonArray AnnotationCanvas::boxes() const {
    QJsonArray result; for(const auto& b:boxes_) result.append(QJsonArray{b.left(),b.top(),b.right(),b.bottom()}); return result;
}
QRectF AnnotationCanvas::imageRect() const {
    if(image_.isNull()) return {};
    const QSizeF scaled=zoom_>0?QSizeF(image_.size())*(zoom_/100/devicePixelRatioF()):QSizeF(image_.size()).scaled(size(),Qt::KeepAspectRatio);
    QPointF top((width()-scaled.width())/2,(height()-scaled.height())/2);top+=pan_;
    if(zoom_==100)top={std::round(top.x()*devicePixelRatioF())/devicePixelRatioF(),std::round(top.y()*devicePixelRatioF())/devicePixelRatioF()};
    return QRectF(top,scaled);
}
double AnnotationCanvas::zoomPercent() const {return image_.isNull()?100:imageRect().width()/image_.width()*100*devicePixelRatioF();}
QString AnnotationCanvas::viewDescription() const {return image_.isNull()?"":QString("%1 x %2  |  %3% zoom").arg(image_.width()).arg(image_.height()).arg(zoomPercent(),0,'f',0);}
void AnnotationCanvas::fitToView(){zoom_=0;pan_={};update();if(onViewChanged)onViewChanged();}
void AnnotationCanvas::setZoomPercent(double percent){zoom_=std::clamp(percent,10.,400.);pan_={};update();if(onViewChanged)onViewChanged();}
void AnnotationCanvas::limitPan(){const auto area=imageRect();pan_.setX(std::clamp(pan_.x(),-std::max(0.,(area.width()-width())/2),std::max(0.,(area.width()-width())/2)));pan_.setY(std::clamp(pan_.y(),-std::max(0.,(area.height()-height())/2),std::max(0.,(area.height()-height())/2)));}
void AnnotationCanvas::wheelEvent(QWheelEvent* event){
    if(image_.isNull()||drawing_||moving_||draggingRegion_)return;
    const auto anchor=imagePoint(event->position());
    zoom_=std::clamp(zoomPercent()*std::pow(1.2,event->angleDelta().y()/120.),10.,400.);
    const auto area=imageRect();const auto mapped=area.topLeft()+anchor*(area.width()/image_.width());pan_+=event->position()-mapped;limitPan();update();if(onViewChanged)onViewChanged();event->accept();
}
void AnnotationCanvas::resizeEvent(QResizeEvent* event){QWidget::resizeEvent(event);limitPan();if(onViewChanged)onViewChanged();}
QPointF AnnotationCanvas::imagePoint(QPointF point) const {
    const auto area=imageRect();
    return {std::clamp((point.x()-area.x())/area.width()*image_.width(),0.,double(image_.width())),
            std::clamp((point.y()-area.y())/area.height()*image_.height(),0.,double(image_.height()))};
}
void AnnotationCanvas::paintEvent(QPaintEvent*) {
    QPainter p(this); p.fillRect(rect(),QColor("#1c1e22"));
    if(image_.isNull()) { p.setPen(QColor("#a0a7b2")); p.drawText(rect(),Qt::AlignCenter,"Start capture or choose a frame to review annotations"); return; }
    const auto area=imageRect();p.setRenderHint(QPainter::SmoothPixmapTransform,std::abs(zoomPercent()-100)>.01); p.drawImage(area,image_);
    const double scale=area.width()/image_.width();
    if(detectionWindow_) {
        const auto source=detectionImageRect();
        const QRectF window(area.topLeft()+source.topLeft()*scale,source.size()*scale);
        const QColor shade(12,18,28,155);
        p.fillRect(QRectF(area.left(),area.top(),area.width(),window.top()-area.top()),shade);
        p.fillRect(QRectF(area.left(),window.bottom(),area.width(),area.bottom()-window.bottom()),shade);
        p.fillRect(QRectF(area.left(),window.top(),window.left()-area.left(),window.height()),shade);
        p.fillRect(QRectF(window.right(),window.top(),area.right()-window.right(),window.height()),shade);
        p.setPen(QPen(QColor("#59e1cf"),2,Qt::DashLine));p.drawRect(window);
        p.drawText(window.adjusted(6,5,-6,-5),Qt::AlignLeft|Qt::AlignTop|Qt::TextWordWrap,detectionLabel_);
        if(editingDetectionArea())for(const auto& point:rectangleHandles(window))p.fillRect(QRectF(point-QPointF(4,4),QSizeF(8,8)),QColor("#59e1cf"));
    }
    if(ignoreTopRight_) {
        const auto source=ignoredImageRect();
        const QRectF ignored(area.topLeft()+source.topLeft()*scale,source.size()*scale);
        p.fillRect(ignored,QColor(12,18,28,175));p.setPen(QPen(QColor("#a9c7ff"),1,Qt::DashLine));p.drawRect(ignored);
        p.setPen(QColor("#dbe8ff"));p.drawText(ignored.adjusted(6,5,-6,-5),Qt::AlignLeft|Qt::AlignTop|Qt::TextWordWrap,"SAM ignore area");
        if(editingIgnoreArea())for(const auto& point:rectangleHandles(ignored))p.fillRect(QRectF(point-QPointF(4,4),QSizeF(8,8)),QColor("#b1ccff"));
    }
    p.translate(area.topLeft()); p.scale(scale,scale);
    for(int i=0;i<boxes_.size();++i) {
        p.setPen(QPen(QColor(i==selected_?"#ffde7a":"#ff6767"),2/scale)); p.setBrush(Qt::NoBrush); p.drawRect(boxes_[i]);
        if(i==selected_) for(const auto& point:{boxes_[i].topLeft(),boxes_[i].topRight(),boxes_[i].bottomLeft(),boxes_[i].bottomRight()}) {
            p.fillRect(QRectF(point-QPointF(3/scale,3/scale),QSizeF(6/scale,6/scale)),QColor("#ffde7a"));
        }
    }
}
void AnnotationCanvas::mousePressEvent(QMouseEvent* event) {
    if(event->button()==Qt::MiddleButton&&!image_.isNull()){panning_=true;panStart_=event->position();setCursor(Qt::ClosedHandCursor);return;}
    if(event->button()!=Qt::LeftButton || image_.isNull() || !imageRect().contains(event->position())) return;
    if(editingArea()) {
        setFocus();start_=imagePoint(event->position());regionBefore_=editingRegion();regionHandle_=-1;draggingRegion_=true;
        const auto handles=rectangleHandles(editingImageRect());const double tolerance=10*image_.width()/imageRect().width();
        for(int i=0;i<handles.size();++i)if(QLineF(start_,handles[i]).length()<=tolerance){regionHandle_=i;break;}
        drawingRegion_=(event->modifiers()&Qt::ShiftModifier)||(regionHandle_<0&&!editingImageRect().contains(start_));update();return;
    }
    setFocus(); start_=imagePoint(event->position()); before_=boxes_; corner_=-1; selected_=-1;
    const double tolerance=8*image_.width()/imageRect().width();
    if(!(event->modifiers()&Qt::ShiftModifier)) for(int i=boxes_.size()-1;i>=0;--i) {
        const auto b=boxes_[i]; const QList<QPointF> corners{b.topLeft(),b.topRight(),b.bottomLeft(),b.bottomRight()};
        for(int c=0;c<4;++c) if(QLineF(start_,corners[c]).length()<tolerance) {selected_=i;corner_=c;break;}
        if(selected_>=0 || b.contains(start_)) {selected_=i;original_=b;moving_=true;break;}
    }
    if(selected_<0) { selected_=boxes_.size(); boxes_.append(QRectF(start_,start_)); drawing_=true; }
    update();
}
void AnnotationCanvas::mouseMoveEvent(QMouseEvent* event) {
    if(panning_){pan_+=event->position()-panStart_;panStart_=event->position();limitPan();update();return;}
    if(editingArea()) {
        const auto point=imagePoint(event->position());
        if(!draggingRegion_) {
            const auto handles=rectangleHandles(editingImageRect());const double tolerance=10*image_.width()/imageRect().width();
            const Qt::CursorShape cursors[]{Qt::SizeFDiagCursor,Qt::SizeVerCursor,Qt::SizeBDiagCursor,Qt::SizeHorCursor,Qt::SizeFDiagCursor,Qt::SizeVerCursor,Qt::SizeBDiagCursor,Qt::SizeHorCursor};
            for(int i=0;i<handles.size();++i)if(QLineF(point,handles[i]).length()<=tolerance){setCursor(cursors[i]);return;}
            setCursor(editingImageRect().contains(point)?Qt::SizeAllCursor:Qt::CrossCursor);return;
        }
        const double width=image_.width(),height=image_.height();
        QRectF rect(regionBefore_.x()*width,regionBefore_.y()*height,regionBefore_.width()*width,regionBefore_.height()*height);
        if(drawingRegion_)rect=QRectF(start_,point).normalized();
        else if(regionHandle_>=0) {
            const double minWidth=std::min(2.,rect.width()),minHeight=std::min(2.,rect.height());
            if(regionHandle_==0||regionHandle_==6||regionHandle_==7)rect.setLeft(std::min(point.x(),rect.right()-minWidth));
            if(regionHandle_==2||regionHandle_==3||regionHandle_==4)rect.setRight(std::max(point.x(),rect.left()+minWidth));
            if(regionHandle_==0||regionHandle_==1||regionHandle_==2)rect.setTop(std::min(point.y(),rect.bottom()-minHeight));
            if(regionHandle_==4||regionHandle_==5||regionHandle_==6)rect.setBottom(std::max(point.y(),rect.top()+minHeight));
        } else {
            const auto delta=point-start_;rect.translate(std::clamp(delta.x(),-rect.left(),width-rect.right()),std::clamp(delta.y(),-rect.top(),height-rect.bottom()));
        }
        setRegion(editingRegion(),QRectF(rect.x()/width,rect.y()/height,rect.width()/width,rect.height()/height));return;
    }
    if(selected_<0 || (!drawing_&&!moving_)) return;
    const auto point=imagePoint(event->position());
    if(drawing_) boxes_[selected_]=QRectF(start_,point).normalized();
    else if(corner_>=0) {
        const QList<QPointF> opposite{original_.bottomRight(),original_.bottomLeft(),original_.topRight(),original_.topLeft()};
        boxes_[selected_]=QRectF(opposite[corner_],point).normalized();
    } else {
        auto b=original_; const auto delta=point-start_;
        b.translate(std::clamp(delta.x(),-b.left(),image_.width()-b.right()),std::clamp(delta.y(),-b.top(),image_.height()-b.bottom())); boxes_[selected_]=b;
    }
    update();
}
void AnnotationCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if(event->button()==Qt::MiddleButton){panning_=false;unsetCursor();return;}
    if(event->button()==Qt::LeftButton&&draggingRegion_) {
        mouseMoveEvent(event);
        if(drawingRegion_&&(editingRegion().width()*image_.width()<2||editingRegion().height()*image_.height()<2))editingRegion()=regionBefore_;
        draggingRegion_=drawingRegion_=false;update();if(editingRegion()!=regionBefore_)regionChanged();return;
    }
    if(event->button()!=Qt::LeftButton || (!drawing_&&!moving_)) return;
    mouseMoveEvent(event); drawing_=moving_=false;
    if(boxes_[selected_].width()<2 || boxes_[selected_].height()<2) { boxes_=before_; selected_=-1; }
    if(boxes_!=before_) {history_.append(before_);changed();} else update();
    if(onSelectionChanged)onSelectionChanged();
}
void AnnotationCanvas::changed() { if(history_.size()>50) history_.removeFirst(); update(); if(onChanged) onChanged(); }
void AnnotationCanvas::removeSelected() { if(editingArea()||!hasSelection()) return; history_.append(boxes_); boxes_.removeAt(selected_); selected_=-1; changed(); }
void AnnotationCanvas::undo() { if(editingArea()||history_.isEmpty()) return; boxes_=history_.takeLast(); selected_=-1; changed(); }
void AnnotationCanvas::keyPressEvent(QKeyEvent* event) {
    if(editingArea()) {
        if(event->key()==Qt::Key_Escape){finishAreaEditing();event->accept();return;}
        // Annotation Delete/Undo shortcuts must never affect labels in region mode.
        const double step=event->modifiers()&Qt::ShiftModifier?10:1;QPointF delta;
        if(event->key()==Qt::Key_Left)delta.setX(-step/image_.width());
        else if(event->key()==Qt::Key_Right)delta.setX(step/image_.width());
        else if(event->key()==Qt::Key_Up)delta.setY(-step/image_.height());
        else if(event->key()==Qt::Key_Down)delta.setY(step/image_.height());
        else {event->accept();return;}
        auto region=editingRegion();region.translate(std::clamp(delta.x(),-region.left(),1-region.right()),std::clamp(delta.y(),-region.top(),1-region.bottom()));
        if(setRegion(editingRegion(),region))regionChanged();event->accept();return;
    }
    if(event->key()==Qt::Key_Delete || event->key()==Qt::Key_Backspace) removeSelected();
    else if(event->matches(QKeySequence::Undo)) undo(); else QWidget::keyPressEvent(event);
}

DatasetStudio::DatasetStudio(const QString& directory,QWidget* parent):QWidget(parent),settings_(std::make_unique<QSettings>(directory+"/annotation.ini",QSettings::IniFormat)) {
    setObjectName("datasetStudio");setAcceptDrops(true);
    setStyleSheet(R"(
        QWidget#datasetStudio { background: #1d2430; color: #edf0f5; }
        QWidget#annotationAddPage, QWidget#annotationLabelPage, QWidget#annotationReviewPage, QWidget#annotationExportPage { background: #1d2430; }
        QWidget#datasetStudio QLabel[studioHint="true"] { color: #adb5c2; }
        QWidget#datasetStudio QPushButton { min-height: 24px; padding: 5px 10px; }
        QWidget#datasetStudio QToolButton { background: #3a3d45; color: #e0e9f6; border: 1px solid #4b4f58; border-radius: 5px; padding: 7px; }
        QWidget#datasetStudio QToolButton:hover { background: #33445d; }
        QWidget#datasetStudio QPushButton[studioPrimary="true"]:enabled { background: #b1ccff; color: #172235; border: 1px solid #b1ccff; }
        QWidget#datasetStudio QTabWidget::pane { border: 1px solid #354355; border-radius: 6px; }
        QWidget#datasetStudio QTabBar::tab { padding: 9px 10px; }
        QWidget#datasetStudio QComboBox, QWidget#datasetStudio QDoubleSpinBox { background: #222a36; color: #edf0f5; border: 1px solid #384555; border-radius: 5px; padding: 5px; min-height: 20px; }
        QWidget#datasetStudio QListWidget { background: #222a36; border: 1px solid #384555; selection-background-color: #344d70; }
        QWidget#datasetStudio QLabel#annotationProject { font-size: 15px; font-weight: 600; }
    )");
    auto* outer=new QVBoxLayout(this);outer->setContentsMargins(10,10,10,10);outer->setSpacing(8);
    projectControls_=new QWidget;auto* top=new QHBoxLayout(projectControls_);top->setContentsMargins(0,0,0,0);
    projectLabel_=new QLabel("Your recordings, ready for training");projectLabel_->setObjectName("annotationProject");projectLabel_->setWordWrap(true);projectLabel_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);top->addWidget(projectLabel_,1);
    auto* create=button("New dataset...","annotationNew",top);auto* open=button("Open dataset...","annotationOpen",top);outer->addWidget(projectControls_);
    create->setToolTip("Create an empty dataset folder for your recordings and annotations.");
    open->setToolTip("Continue an existing Apollo dataset. Select the folder containing project.json.");
    resumeProject_=new QPushButton("Continue last dataset");resumeProject_->setObjectName("annotationResumeProject");resumeProject_->setVisible(false);outer->addWidget(resumeProject_);
    summary_=description("Create a dataset or open one to continue. All processing stays on this PC.",outer);summary_->setObjectName("annotationSummary");
    // Keep job progress above the tab contents, where long forms cannot bury it.
    jobPanel_=new QWidget;jobPanel_->setObjectName("annotationJobPanel");auto* job=new QVBoxLayout(jobPanel_);job->setContentsMargins(0,4,0,4);job->setSpacing(6);outer->addWidget(jobPanel_);
    auto* jobRow=new QHBoxLayout;status_=description("Create a dataset or add videos to get started.",jobRow);status_->setObjectName("annotationStatus");status_->setAccessibleName("Dataset processing status");jobRow->setStretch(0,1);
    cancel_=button("Stop processing","annotationCancel",jobRow);job->addLayout(jobRow);cancel_->setToolTip("Stop the current job. Frames already completed are kept.");
    progress_=new QProgressBar;progress_->setObjectName("annotationProgress");progress_->setAccessibleName("Dataset job progress");progress_->setRange(0,1);progress_->setValue(0);progress_->setFixedHeight(22);progress_->setTextVisible(true);job->addWidget(progress_);
    progressDetails_=description({},job);progressDetails_->setObjectName("annotationProgressDetails");
    workflow_=new QTabWidget;workflow_->setObjectName("annotationWorkflow");workflow_->setDocumentMode(true);workflow_->tabBar()->setExpanding(true);outer->addWidget(workflow_,1);
    // Forms scroll independently. Review instead keeps the image in the dock's
    // available height and scrolls only the tools beside it.
    const auto page=[this](const QString& title,const QString& id,QWidget*& content){
        auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        content=new QWidget;content->setObjectName(id);scroll->setWidget(content);workflow_->addTab(scroll,title);
        auto* layout=new QVBoxLayout(content);layout->setContentsMargins(12,12,12,12);layout->setSpacing(10);return layout;
    };
    auto* add=page("Add videos","annotationAddPage",importControls_);
    auto* intro=description("Add gameplay recordings",add);intro->setProperty("studioHint",false);
    description("Choose clips from one match at a time, or drop videos anywhere in Dataset Studio.",add);
    auto* import=button("Add videos...","annotationImport",add);primary(import);
    description("MP4, MKV, MOV, AVI, WEBM and M4V",add);
    auto* sampling=new QFormLayout;sampling->setRowWrapPolicy(QFormLayout::WrapAllRows);
    interval_=new ValueDoubleSpinBox;interval_->setObjectName("annotationInterval");interval_->setDecimals(2);interval_->setRange(.01,60);interval_->setSingleStep(.01);interval_->setValue(settings_->value("interval",2).toDouble());interval_->setSuffix(" seconds");interval_->setMaximumWidth(180);
    interval_->setToolTip("How far apart to sample frames from each video. Applies to the next import; existing frames stay as they are.");sampling->addRow("Save one frame every",interval_);add->addLayout(sampling);
    everyFrame_=new QCheckBox("Every frame (use video FPS)");everyFrame_->setObjectName("annotationEveryFrame");everyFrame_->setChecked(settings_->value("everyFrame",false).toBool());add->addWidget(everyFrame_);
    everyFrame_->setToolTip("Keep every frame in the original video, including all 120 frames per second in a 120 FPS recording. The live capture FPS setting does not change an imported video's FPS.");
    interval_->setEnabled(!everyFrame_->isChecked());connect(everyFrame_,&QCheckBox::toggled,interval_,[this](bool checked){interval_->setEnabled(!checked);});
    description("0.01 seconds samples up to 100 frames/sec. Every frame keeps the video's original FPS. More frames take longer to label; limit 200,000 per video. Applies to new imports.",add);
    importSummary_=description("No videos added yet.",add);importSummary_->setObjectName("annotationImportSummary");add->addStretch();
    toLabel_=button("Continue to auto-label","annotationToLabel",add);

    auto* label=page("Auto-label","annotationLabelPage",labelControls_);
    description("SAM 3 proposes enemy boxes. You review and correct them before export.",label);
    auto* promptForm=new QFormLayout;promptForm->setRowWrapPolicy(QFormLayout::WrapAllRows);
    prompt_=new QLineEdit(settings_->value("prompt","red player").toString());prompt_->setObjectName("annotationPrompt");prompt_->setMaxLength(200);prompt_->setPlaceholderText("e.g. player with red health bar");promptForm->addRow("Describe the enemies",prompt_);
    prompt_->setToolTip("Use a short visual description of the players you want to label. Review the results for missed enemies and false detections.");
    threshold_=new ValueDoubleSpinBox;threshold_->setObjectName("annotationConfidence");threshold_->setDecimals(0);threshold_->setRange(5,95);threshold_->setSingleStep(5);threshold_->setSuffix("%");threshold_->setValue(settings_->value("confidence",.35).toDouble()*100);threshold_->setMaximumWidth(180);promptForm->addRow("Minimum confidence",threshold_);label->addLayout(promptForm);
    description("Lower confidence finds more candidates; higher confidence keeps fewer, more certain matches.",label);
    highestConfidenceOnly_=new QCheckBox("Keep only the highest-confidence box per frame");highestConfidenceOnly_->setObjectName("annotationHighestConfidenceOnly");highestConfidenceOnly_->setChecked(settings_->value("highestConfidenceOnly",false).toBool());label->addWidget(highestConfidenceOnly_);
    highestConfidenceOnly_->setToolTip("Keep at most one SAM suggestion after the confidence and ignore-area filters. Frames with no accepted detection stay empty. Applies when generating labels; reviewed annotations are preserved.");
    detectionWindow_=new QCheckBox("Use a detection window");detectionWindow_->setObjectName("annotationDetectionWindow");label->addWidget(detectionWindow_);
    adjustDetection_=button("Adjust detection window...","annotationAdjustDetection",label);
    description("Focus SAM on a movable rectangle. For baseball, include the whole flight path with room for breaking pitches. Saved separately for each dataset; off uses the full frame.",label);
    detectionWindow_->setToolTip("Crop before SAM runs, then place suggested boxes back on the original frame. A crop can help small targets, but SAM's fixed input size means a large speedup is not guaranteed. Review the full image for missed targets outside the window before approving.");
    auto* ignoreRow=new QHBoxLayout;
    ignoreTopRight_=new QCheckBox("Ignore an area");ignoreTopRight_->setObjectName("annotationIgnoreTopRight");ignoreTopRight_->setChecked(settings_->value("ignoreTopRight",true).toBool());ignoreRow->addWidget(ignoreTopRight_);ignoreRow->addStretch();
    adjustIgnore_=button("Adjust ignore area...","annotationAdjustIgnore",ignoreRow);label->addLayout(ignoreRow);
    ignoreTopRight_->setToolTip("Hide the chosen rectangle before SAM reads each frame, and discard boxes overlapping it. The initial area covers the top-right ninth. Original images and reviewed annotations are preserved.");
    description("Move or resize the shaded box in Review. Changes apply on the next SAM run; existing labels stay editable.",label);
    includeSkipped_=new QCheckBox("Include previously excluded frames");includeSkipped_->setObjectName("annotationIncludeSkipped");includeSkipped_->setToolTip("Try SAM 3 again on frames you excluded. Previous annotations are backed up; approved frames are preserved.");label->addWidget(includeSkipped_);
    skipDowntime_=new QCheckBox("Skip downtime between pitches");skipDowntime_->setObjectName("annotationSkipDowntime");skipDowntime_->setChecked(settings_->value("skipDowntime",false).toBool());label->addWidget(skipDowntime_);
    skipDowntime_->setToolTip("After a detection streak followed by empty frames, skip ahead within this video. Best for regularly spaced pitches: shorter gaps can skip action. Images are kept and skipped frames are excluded from training.");
    downtimeControls_=new QWidget;auto* downtimeLayout=new QVBoxLayout(downtimeControls_);downtimeLayout->setContentsMargins(0,0,0,0);
    auto* downtimeForm=new QFormLayout;downtimeForm->setRowWrapPolicy(QFormLayout::WrapLongRows);downtimeLayout->addLayout(downtimeForm);
    const auto countOption=[this,downtimeForm](const QString& title,const QString& id,const QString& setting,int fallback){
        auto* value=new ValueSpinBox;value->setObjectName(id);value->setRange(1,10000);value->setValue(settings_->value(setting,fallback).toInt());value->setSuffix(" frames");value->setMaximumWidth(180);downtimeForm->addRow(title,value);return value;
    };
    downtimeDetected_=countOption("Detection streak","annotationDowntimeDetected","downtimeDetected",30);
    downtimeEmpty_=countOption("Then consecutive empty frames","annotationDowntimeEmpty","downtimeEmpty",10);
    downtimeSkip_=countOption("Skip next","annotationDowntimeSkip","downtimeSkip",300);
    description("Counts frames with one or more boxes. After each skip, scan normally again. Skipped frames stay available in Review. Turn this off and Generate labels to process them. Include previously excluded frames also bypasses skipping. Changes apply to the next run.",downtimeLayout);
    label->addWidget(downtimeControls_);downtimeControls_->setVisible(skipDowntime_->isChecked());
    auto* speedTitle=description("Processing speed",label);speedTitle->setProperty("studioHint",false);
    speed_=new ValueSlider(Qt::Horizontal);speed_->setObjectName("annotationSpeed");speed_->setAccessibleName("SAM 3 processing speed");speed_->setRange(0,100);speed_->setSingleStep(5);speed_->setPageStep(10);speed_->setMinimumHeight(26);speed_->setValue(settings_->value("speed",100).toInt());label->addWidget(speed_);
    speed_->setToolTip("Move right to reduce pauses between frames. Fastest adds no pause. You can change this during SAM processing. This is not a GPU utilization percentage.");
    auto* speedEnds=new QHBoxLayout;auto* quiet=new QLabel("Background");auto* fast=new QLabel("Fastest");speedEnds->addWidget(quiet);speedEnds->addStretch();speedEnds->addWidget(fast);label->addLayout(speedEnds);
    speedInfo_=description({},label);speedInfo_->setObjectName("annotationSpeedInfo");
    annotate_=button("Generate labels with SAM 3","annotationRun",label);primary(annotate_);
    description("Approved frames are kept. Stop live vision before generating labels; capture can stay open.",label);
    auto* settingsToggle=new QToolButton;settingsToggle->setText("Model && runtime");settingsToggle->setObjectName("annotationSettings");settingsToggle->setCheckable(true);settingsToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);settingsToggle->setArrowType(Qt::RightArrow);label->addWidget(settingsToggle);
    settingsControls_=new QWidget;auto* form=new QFormLayout(settingsControls_);form->setContentsMargins(0,0,0,0);form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    model_=new QLineEdit(settings_->value("model",dependency("models/sam3")).toString());model_->setObjectName("annotationModel");form->addRow("SAM 3 model folder",model_);
    auto* modelButtons=new QWidget;auto* modelRow=new QHBoxLayout(modelButtons);modelRow->setContentsMargins(0,0,0,0);
    auto* browseModel=button("Choose folder...","annotationBrowseModel",modelRow);auto* download=button("Download SAM 3","annotationDownload",modelRow);form->addRow(modelButtons);
    python_=new QLineEdit(settings_->value("python",dependency("ApolloAnnotation/Scripts/python.exe")).toString());python_->setObjectName("annotationPython");form->addRow("Python executable",python_);
    auto* check=new QPushButton("Check model && GPU");check->setObjectName("annotationCheck");form->addRow(check);label->addWidget(settingsControls_);settingsControls_->hide();
    label->addStretch();toReview_=button("Review frames","annotationToReview",label);

    auto* reviewPage=new QWidget;reviewPage->setObjectName("annotationReviewPage");workflow_->addTab(reviewPage,"Review");
    auto* review=new QVBoxLayout(reviewPage);review->setContentsMargins(8,8,8,8);review->setSpacing(6);
    auto* viewRow=new QHBoxLayout;auto* fit=button("Fit frame","annotationFit",viewRow);auto* native=button("100%","annotationNative",viewRow);
    auto* showFrames=button("Frame list","annotationShowFrames",viewRow);showFrames->setCheckable(true);showFrames->setToolTip("Show timestamps and review status to jump to a frame.");
    zoomLabel_=description({},viewRow);zoomLabel_->setObjectName("annotationResolution");viewRow->setStretch(3,1);zoomLabel_->setToolTip("Wheel over the image to zoom. Hold the middle mouse button to pan.");
    auto* showTools=button("Review tools","annotationShowReviewTools",viewRow);showTools->setCheckable(true);showTools->setChecked(settings_->value("reviewToolsVisible",true).toBool());showTools->setToolTip("Show or hide filters, box tools and batch exclusion. Hide them for a wider frame editor.");review->addLayout(viewRow);
    showReviewTools_=showTools;
    auto* workspace=new QSplitter(Qt::Horizontal);workspace->setObjectName("annotationReviewWorkspace");workspace->setChildrenCollapsible(false);review->addWidget(workspace,1);
    auto* viewer=new QSplitter(Qt::Horizontal);viewer->setChildrenCollapsible(false);frames_=new QListWidget;frames_->setObjectName("annotationFrames");frames_->setMinimumWidth(100);frames_->setMaximumWidth(160);viewer->addWidget(frames_);
    canvas_=new AnnotationCanvas;canvas_->setMinimumWidth(180);canvas_->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);viewer->addWidget(canvas_);viewer->setStretchFactor(1,1);frames_->hide();workspace->addWidget(viewer);
    auto* toolScroll=new QScrollArea;toolScroll->setObjectName("annotationReviewToolsScroll");toolScroll->setWidgetResizable(true);toolScroll->setFrameShape(QFrame::NoFrame);toolScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);toolScroll->setMinimumWidth(280);toolScroll->setMaximumWidth(360);
    reviewToolsPanel_=toolScroll;
    auto* toolPanel=new QWidget;auto* reviewTools=new QVBoxLayout(toolPanel);reviewTools->setContentsMargins(10,0,6,0);reviewTools->setSpacing(8);toolScroll->setWidget(toolPanel);workspace->addWidget(toolScroll);workspace->setStretchFactor(0,1);workspace->setStretchFactor(1,0);workspace->setSizes({1000,300});toolScroll->setVisible(showTools->isChecked());
    connect(showTools,&QPushButton::toggled,this,[this,toolScroll](bool visible){toolScroll->setVisible(visible);settings_->setValue("reviewToolsVisible",visible);settings_->sync();});
    reviewFilters_=new QWidget;auto* filters=new QFormLayout(reviewFilters_);filters->setContentsMargins(0,0,0,0);filters->setRowWrapPolicy(QFormLayout::WrapAllRows);
    boxFilter_=new ValueComboBox;boxFilter_->setObjectName("annotationBoxFilter");boxFilter_->addItems({"Any number of boxes","0 boxes","1 box","2 boxes","3+ boxes","1+ boxes"});
    statusFilter_=new ValueComboBox;statusFilter_->setObjectName("annotationStatusFilter");statusFilter_->addItems({"All statuses","Needs review","Approved","Excluded","Auto-skipped downtime","Not analyzed"});
    boxFilterIndex_=std::clamp(settings_->value("reviewBoxFilter",0).toInt(),0,5);statusFilterIndex_=std::clamp(settings_->value("reviewStatusFilter",0).toInt(),0,5);
    boxFilter_->setCurrentIndex(boxFilterIndex_);statusFilter_->setCurrentIndex(statusFilterIndex_);
    filters->addRow("Boxes per frame",boxFilter_);filters->addRow("Review status",statusFilter_);reviewTools->addWidget(reviewFilters_);
    boxFilter_->setToolTip("Filter saved or edited labels by box count. Untouched frames not analyzed by SAM are not counted as zero detections.");
    statusFilter_->setToolTip("Combine with Boxes per frame. Needs review hides approved and excluded frames. Filtering does not change labels or export decisions.");
    auto* filterInfo=new QHBoxLayout;filterSummary_=description({},filterInfo);filterSummary_->setObjectName("annotationFilterSummary");filterInfo->setStretch(0,1);
    auto* resetFilters=button("Show all","annotationResetFilters",filterInfo);resetReviewFilters_=resetFilters;reviewTools->addLayout(filterInfo);
    resetFilters->setToolTip("Clear both review filters without changing annotations.");
    auto* boxTools=new QHBoxLayout;undo_=button("Undo edit","annotationUndo",boxTools);remove_=button("Remove box","annotationDelete",boxTools);reviewTools->addLayout(boxTools);
    auto* ignoreTools=new QVBoxLayout;editIgnore_=button("Adjust ignore area","annotationEditIgnore",ignoreTools);editIgnore_->setCheckable(true);resetIgnore_=button("Reset to top-right","annotationResetIgnore",ignoreTools);reviewTools->addLayout(ignoreTools);
    editIgnore_->setToolTip("Move the shaded rectangle, resize its edges or corners, or draw a new one. Enemy labels are locked while adjusting.");resetIgnore_->setToolTip("Restore the original top-right ninth of the image.");resetIgnore_->hide();
    editDetection_=button("Adjust detection window","annotationEditDetection",ignoreTools);editDetection_->setCheckable(true);
    resetDetection_=button("Use full frame","annotationResetDetection",ignoreTools);resetDetection_->hide();
    editDetection_->setToolTip("Move or resize the cyan window, or Shift-drag to draw a new one. Only this area is sent to SAM. Include every position the ball can reach.");
    native->setToolTip("Show the original image at native pixel size. Wheel to zoom; middle-drag to pan.");
    frameLabel_=description("Add videos to start reviewing frames.",review);frameLabel_->setObjectName("annotationFrame");
    reviewControls_=new QWidget;auto* reviewActions=new QHBoxLayout(reviewControls_);reviewActions->setContentsMargins(0,0,0,0);reviewActions->setSpacing(6);
    previous_=button("Previous","annotationPrevious",reviewActions);next_=button("Next","annotationNext",reviewActions);
    auto* approve=button("Approve && next","annotationApprove",reviewActions);primary(approve);auto* skip=button("Exclude && next","annotationSkip",reviewActions);reviewActions->setStretch(2,1);reviewActions->setStretch(3,1);review->addWidget(reviewControls_);
    approveFrame_=approve;excludeFrame_=skip;
    batchControls_=new QWidget;auto* batchTools=new QVBoxLayout(batchControls_);batchTools->setContentsMargins(0,4,0,0);batchTools->setSpacing(8);reviewTools->addWidget(batchControls_);batchTools->addWidget(new QLabel("Batch exclude"));
    auto* batchSize=new QHBoxLayout;
    batchExcludeCount_=new ValueSlider(Qt::Horizontal);batchExcludeCount_->setObjectName("annotationBatchCount");batchExcludeCount_->setRange(1,300);
    batchExcludeCount_->setValue(std::clamp(settings_->value("batchExcludeCount",20).toInt(),1,300));batchSize->addWidget(batchExcludeCount_,1);
    batchExcludeNumber_=new ValueSpinBox;batchExcludeNumber_->setObjectName("annotationBatchNumber");batchExcludeNumber_->setRange(1,300);batchExcludeNumber_->setSuffix(" frames");batchExcludeNumber_->setValue(batchExcludeCount_->value());batchSize->addWidget(batchExcludeNumber_);batchTools->addLayout(batchSize);
    batchExcludeCount_->setAccessibleName("Frames to exclude together");batchExcludeNumber_->setAccessibleName("Frames to exclude together");
    batchExcludeInfo_=description({},batchTools);batchExcludeInfo_->setObjectName("annotationBatchInfo");
    auto* batchActions=new QVBoxLayout;batchExclude_=button("Exclude batch && next","annotationBatchSkip",batchActions);undoBatchExclude_=button("Undo batch","annotationUndoBatch",batchActions);batchTools->addLayout(batchActions);
    batchExclude_->setToolTip("Exclude the selected number of consecutive frames, starting with this frame. Stops at the end of this video. Images and boxes are kept; use Undo batch to restore the last batch.");
    undoBatchExclude_->setToolTip("Restore the previous review states for the last batch excluded in this session.");
    editHelp_=description("Drag to draw a box. Click a box to move or resize it. Shift-drag adds an overlapping box. Wheel to zoom; middle-drag to pan.",reviewTools);reviewTools->addStretch();
    previous_->setToolTip("Go back without changing this frame's review status.");next_->setToolTip("Move on without approving or excluding this frame.");
    approve->setToolTip("Include this frame in export. Check that every enemy is boxed. A frame with no boxes becomes a negative training example.");skip->setToolTip("Exclude this frame from export and move on. You can return and approve it later.");remove_->setToolTip("Select a box in the image first. Delete or Backspace also removes it.");undo_->setToolTip("Undo the last box edit in this frame (Ctrl+Z).");

    QWidget* exportPage{};auto* exportLayout=page("Export","annotationExportPage",exportPage);
    exportSummary_=description("Approve frames in Review to prepare your training dataset.",exportLayout);exportSummary_->setObjectName("annotationExportSummary");
    export_=button("Export approved frames...","annotationExport",exportLayout);primary(export_);
    trainExport_=button("Train exported dataset","annotationTrainExport",exportLayout);
    trainExport_->setToolTip("Start a separate training recipe with only the most recent export. Previous models are kept. Export again first if you have changed annotations.");
    description("Exports images and enemy labels in YOLO format to a new folder. Pending and excluded frames are left out.",exportLayout);
    auto* splitTitle=description("Organize training and evaluation",exportLayout);splitTitle->setProperty("studioHint",false);
    description("Keep clips from the same match together. Use a separate match for validation to measure how well the model handles new gameplay.",exportLayout);
    splitControls_=new QWidget;auto* splitForm=new QFormLayout(splitControls_);splitForm->setContentsMargins(0,0,0,0);splitForm->setRowWrapPolicy(QFormLayout::WrapAllRows);
    matches_=new ValueComboBox;matches_->setObjectName("annotationMatches");matches_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);matches_->setMinimumContentsLength(10);matches_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);splitForm->addRow("Match",matches_);
    split_=new ValueComboBox;split_->setObjectName("annotationSplit");split_->addItems({"Training","Validation","Test"});splitForm->addRow("Use this match for",split_);
    auto* assign=new QPushButton("Save match split");assign->setObjectName("annotationAssignSplit");splitForm->addRow(assign);exportLayout->addWidget(splitControls_);
    description("Training teaches the model. Validation checks progress during training. Test is an optional final evaluation.",exportLayout);exportLayout->addStretch();

    training_=new TrainingPanel(directory);workflow_->addTab(training_,"Train");
    models_=new ModelLibrary(directory);workflow_->addTab(models_,"Models and history");
    pitches_=new PitchStudio(directory);workflow_->addTab(pitches_,"Pitch batches");
    pitches_->canProcess=[this]{return process_.state()==QProcess::NotRunning&&!training_->busy()&&(!canRunInference||canRunInference());};
    pitches_->onCaptureCommand=[this](const QJsonObject& value){return onPitchCapture&&onPitchCapture(value);};
    pitches_->onBusyChanged=[this]{updateControls();};
    pitches_->onTrainBatch=[this](const QString& parent,const QString& data,int epochs){workflow_->setCurrentWidget(training_);return training_->trainPitchBatch(parent,data,epochs);};
    models_->onUseModel=[this](const QString& path){return !busy()&&onLoadModel&&onLoadModel(path);};
    models_->onUseSwingModel=[this](const QString& path){return !busy()&&onLoadSwingModel&&onLoadSwingModel(path);};
    models_->onImproveModel=[this](const QString& path){
        if(busy())return;
        workflow_->setCurrentWidget(training_);training_->selectParentModel(path);
    };
    models_->removalBlockReason=[this]{
        if(busy())return QString("Wait for the current Studio job to finish before deleting models.");
        if(canRunInference&&!canRunInference())return QString("Stop live vision before deleting models. Capture can stay open.");
        return QString{};
    };
    training_->startBlockReason=[this]{if(canRunInference&&!canRunInference())return QString("Stop live vision before training to free GPU memory. Capture can remain open.");return releaseIdleModels()?QString{}:QString("Wait for the frame suggestion to finish before training.");};
    training_->onLoadModel=[this](const QString& path){return onLoadModel&&onLoadModel(path);};
    training_->onBusyChanged=[this]{updateControls();};
    connect(trainExport_,&QPushButton::clicked,this,[this]{workflow_->setCurrentWidget(training_);training_->importExportedDataset(settings_->value("lastExport").toString()+"/data.yaml");});
    connect(create,&QPushButton::clicked,this,&DatasetStudio::newProject);
    connect(open,&QPushButton::clicked,this,[this]{const auto path=QFileDialog::getExistingDirectory(this,"Open Apollo dataset folder",projectPath_);if(!path.isEmpty())openProject(path);});
    connect(resumeProject_,&QPushButton::clicked,this,[this]{openProject(settings_->value("project").toString());});
    connect(import,&QPushButton::clicked,this,[this]{importVideos();});
    connect(toLabel_,&QPushButton::clicked,this,[this]{workflow_->setCurrentIndex(1);});
    connect(toReview_,&QPushButton::clicked,this,[this]{workflow_->setCurrentIndex(2);});
    connect(settingsToggle,&QToolButton::toggled,this,[this,settingsToggle](bool value){settingsControls_->setVisible(value);settingsToggle->setArrowType(value?Qt::DownArrow:Qt::RightArrow);});
    connect(browseModel,&QPushButton::clicked,this,[this]{const auto path=QFileDialog::getExistingDirectory(this,"SAM 3 model folder",model_->text());if(!path.isEmpty())model_->setText(path);});
    connect(check,&QPushButton::clicked,this,[this]{run("check",{{"model",model_->text()}});});
    connect(download,&QPushButton::clicked,this,[this]{
        if(model_->text().isEmpty()) {const auto parent=QFileDialog::getExistingDirectory(this,"Where should Apollo store SAM 3?");if(parent.isEmpty())return;model_->setText(QDir(parent).filePath("sam3"));}
        run("download",{{"model",model_->text()}});
    });
    connect(annotate_,&QPushButton::clicked,this,[this]{
        if(canRunInference&&!canRunInference()) {status_->setText("Stop live vision before generating labels to free GPU memory. Capture can remain open.");return;}
        canvas_->finishAreaEditing();
        run("annotate",{{"model",model_->text()},{"prompt",prompt_->text()},{"threshold",threshold_->value()/100.},{"include_skipped",includeSkipped_->isChecked()},{"ignore_top_right",ignoreTopRight_->isChecked()},{"ignore_region",ignoreRegionRequest()},{"detection_region",detectionWindow_->isChecked()?QJsonValue(detectionRegionRequest()):QJsonValue(QJsonValue::Null)},{"speed",speed_->value()},{"downtime",downtimeRequest()},{"highest_confidence_only",highestConfidenceOnly_->isChecked()}});
    });
    connect(export_,&QPushButton::clicked,this,[this]{const auto path=newDatasetFolder(this,"Export approved frames","Export dataset",QFileInfo(projectPath_).absolutePath(),"reviewed-enemies");if(!path.isEmpty())run("export",{{"destination",path}});});
    connect(cancel_,&QPushButton::clicked,this,&DatasetStudio::cancel);
    connect(assign,&QPushButton::clicked,this,[this]{if(matches_->currentIndex()>=0)run("split",{{"match",matches_->currentText()},{"split",QStringList{"train","valid","test"}[split_->currentIndex()]}});});
    connect(matches_,&QComboBox::currentIndexChanged,this,[this](int){matches_->setToolTip(matches_->currentText());for(const auto& value:project_["videos"].toArray()){const auto v=value.toObject();if(v["match"].toString()==matches_->currentText()){split_->setCurrentIndex(std::max<int>(0,QStringList{"train","valid","test"}.indexOf(v["split"].toString())));break;}}});
    connect(showFrames,&QPushButton::toggled,frames_,&QWidget::setVisible);
    connect(fit,&QPushButton::clicked,canvas_,&AnnotationCanvas::fitToView);connect(native,&QPushButton::clicked,this,[this]{canvas_->setZoomPercent(100);});
    canvas_->onViewChanged=[this]{zoomLabel_->setText(canvas_->viewDescription());};canvas_->onSelectionChanged=[this]{updateControls();};
    canvas_->setIgnoreTopRight(ignoreTopRight_->isChecked());
    const auto savedRegion=QJsonDocument::fromJson(settings_->value("ignoreRegion").toString().toUtf8()).array();
    if(savedRegion.size()==4&&std::all_of(savedRegion.begin(),savedRegion.end(),[](const QJsonValue& v){return v.isDouble();}))canvas_->setIgnoreRegion(QRectF(QPointF(savedRegion[0].toDouble(),savedRegion[1].toDouble()),QPointF(savedRegion[2].toDouble(),savedRegion[3].toDouble())));
    canvas_->onIgnoreRegionChanged=[this]{saveSettings();status_->setText("Ignore area saved. Generate labels again to apply it to untouched frames.");};
    canvas_->onIgnoreEditingChanged=[this]{updateIgnoreEditing();};
    canvas_->onDetectionRegionChanged=[this]{saveDetectionWindow();};
    connect(detectionWindow_,&QCheckBox::toggled,this,[this](bool enabled){canvas_->setDetectionWindow(enabled);saveDetectionWindow();updateControls();});
    connect(editDetection_,&QPushButton::toggled,this,[this](bool enabled){if(enabled){detectionWindow_->setChecked(true);canvas_->fitToView();}canvas_->setEditingDetectionArea(enabled);});
    connect(adjustDetection_,&QPushButton::clicked,this,[this,showTools]{workflow_->setCurrentIndex(2);showTools->setChecked(true);editDetection_->setChecked(true);});
    connect(resetDetection_,&QPushButton::clicked,this,[this]{canvas_->setDetectionRegion({0,0,1,1});canvas_->onDetectionRegionChanged();});
    connect(editIgnore_,&QPushButton::toggled,this,[this](bool enabled){if(enabled){ignoreTopRight_->setChecked(true);canvas_->fitToView();}canvas_->setEditingIgnoreArea(enabled);});
    connect(adjustIgnore_,&QPushButton::clicked,this,[this,showTools]{workflow_->setCurrentIndex(2);showTools->setChecked(true);editIgnore_->setChecked(true);});
    connect(resetIgnore_,&QPushButton::clicked,this,[this]{canvas_->setIgnoreRegion({2./3,0,1./3,1./3});canvas_->onIgnoreRegionChanged();});
    connect(workflow_,&QTabWidget::currentChanged,this,[this](int index){
        if(index!=2)canvas_->finishAreaEditing();
        const bool modelWork=index>=4;
        projectControls_->setVisible(!modelWork);projectLabel_->setVisible(!modelWork);summary_->setVisible(!modelWork);
        resumeProject_->setVisible(!modelWork&&projectPath_.isEmpty()&&!settings_->value("project").toString().isEmpty());
        jobPanel_->setVisible(!modelWork||process_.state()!=QProcess::NotRunning);
        if(index==5&&models_)models_->refreshModels();
        settings_->setValue("studioTab",index);
    });
    connect(ignoreTopRight_,&QCheckBox::toggled,this,[this](bool enabled){canvas_->setIgnoreTopRight(enabled);settings_->setValue("ignoreTopRight",enabled);settings_->sync();updateControls();});
    connect(highestConfidenceOnly_,&QCheckBox::toggled,this,[this](bool enabled){settings_->setValue("highestConfidenceOnly",enabled);settings_->sync();});
    connect(speed_,&QSlider::valueChanged,this,[this]{updateSpeed();});updateSpeed();
    connect(boxFilter_,&QComboBox::currentIndexChanged,this,[this]{applyReviewFilters();});
    connect(statusFilter_,&QComboBox::currentIndexChanged,this,[this]{applyReviewFilters();});
    connect(resetFilters,&QPushButton::clicked,this,[this]{
        {const QSignalBlocker a(boxFilter_),b(statusFilter_);boxFilter_->setCurrentIndex(0);statusFilter_->setCurrentIndex(0);}
        applyReviewFilters();
    });
    connect(skipDowntime_,&QCheckBox::toggled,this,[this](bool enabled){downtimeControls_->setVisible(enabled);saveSettings();});
    for(auto* value:{downtimeDetected_,downtimeEmpty_,downtimeSkip_})connect(value,qOverload<int>(&QSpinBox::valueChanged),this,[this]{saveSettings();});
    connect(frames_,&QListWidget::currentRowChanged,this,&DatasetStudio::loadFrame);
    connect(previous_,&QPushButton::clicked,this,[this]{const int row=adjacentReviewRow(frames_->currentRow(),-1);if(row>=0)selectReviewRow(row);});
    connect(next_,&QPushButton::clicked,this,[this]{const int row=adjacentReviewRow(frames_->currentRow(),1);if(row>=0)selectReviewRow(row);});
    connect(remove_,&QPushButton::clicked,canvas_,&AnnotationCanvas::removeSelected);connect(undo_,&QPushButton::clicked,canvas_,&AnnotationCanvas::undo);
    connect(approve,&QPushButton::clicked,this,[this]{reviewFrame("approved");});connect(skip,&QPushButton::clicked,this,[this]{reviewFrame("skipped");});
    connect(batchExcludeCount_,&QSlider::valueChanged,this,[this](int count){batchExcludeNumber_->setValue(count);settings_->setValue("batchExcludeCount",count);updateBatchExclude();});
    connect(batchExcludeNumber_,qOverload<int>(&QSpinBox::valueChanged),batchExcludeCount_,&QSlider::setValue);
    connect(batchExclude_,&QPushButton::clicked,this,&DatasetStudio::excludeBatch);
    connect(undoBatchExclude_,&QPushButton::clicked,this,&DatasetStudio::undoExcludeBatch);
    canvas_->onChanged=[this]{dirty_=true;annotation_["review"]="pending";annotation_["edited"]=true;frameLabel_->setText("Edited - approve this frame again to include it in export.");updateCurrentRow();updateSummary();updateControls();};
    connect(&process_,&QProcess::readyReadStandardOutput,this,&DatasetStudio::handleOutput);
    connect(&process_,&QProcess::readyReadStandardError,this,[this]{errors_+=process_.readAllStandardError();if(errors_.size()>4096)errors_=errors_.right(4096);});
    connect(&process_,&QProcess::finished,this,[this](int code,QProcess::ExitStatus){
        handleOutput();if(!receivedTerminal_){status_->setText(code==0?"Complete":"Job stopped: "+QString::fromUtf8(errors_).right(600));if(currentAction_=="import")updateImportProgress({{"state",code==0?"complete":"error"}});}
        QFile::remove(requestPath_);QFile::remove(cancelPath_);refreshProject();
        if(code==0&&currentAction_=="import")workflow_->setCurrentIndex(1);
        if(receivedTerminal_&&currentAction_=="annotate")workflow_->setCurrentIndex(2);
        currentAction_.clear();updateControls();if(!importProgressShown_){progress_->setRange(0,1);progress_->setValue(code==0?1:0);}
    });
    connect(&process_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){if(e==QProcess::FailedToStart){status_->setText("Could not start annotation Python: "+process_.errorString());if(currentAction_=="import")updateImportProgress({{"state","error"}});QFile::remove(requestPath_);QFile::remove(cancelPath_);updateControls();}});
#ifdef Q_OS_WIN
    process_.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args){args->flags|=CREATE_NO_WINDOW;});
#endif
    const int initialTab=std::clamp(settings_->value("studioTab",5).toInt(),0,6);
    // Dataset indexing can read hundreds of thousands of annotation files.
    // Never do that in the constructor: main() cannot show Apollo until every
    // panel has been constructed. Keep the saved project available on demand.
    const auto previousProject=settings_->value("project").toString();
    if(!previousProject.isEmpty()) {
        resumeProject_->setText("Continue last dataset: "+QFileInfo(previousProject).fileName());
        resumeProject_->setToolTip(QDir::toNativeSeparators(previousProject));
        resumeProject_->setVisible(initialTab<4);
        summary_->setText("Continue your last dataset, open another, or create a new one. Your saved annotations are kept.");
    }
    workflow_->setCurrentIndex(initialTab);updateControls();
}
DatasetStudio::~DatasetStudio(){stopForClose();}
void DatasetStudio::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const bool wide=width()>=800;
    if(wide==reviewToolsWide_||!showReviewTools_||!reviewToolsPanel_)return;
    reviewToolsWide_=wide;
    // Collapse automatically in a narrow dock without replacing the user's
    // saved preference. The tools button can still reopen it at any width.
    const bool visible=wide&&settings_->value("reviewToolsVisible",true).toBool();
    const QSignalBlocker blocked(showReviewTools_);
    showReviewTools_->setChecked(visible);reviewToolsPanel_->setVisible(visible);
}
bool DatasetStudio::busy() const {return process_.state()!=QProcess::NotRunning||(training_&&training_->busy())||(pitches_&&pitches_->busy());}
bool DatasetStudio::updateBlocked() const {return busy()||(pitches_&&pitches_->collecting());}
bool DatasetStudio::saveForUpdate(){
    if(updateBlocked())return false;
    canvas_->finishAreaEditing();
    if(!saveFrame()||(pitches_&&!pitches_->saveForUpdate()))return false;
    saveSettings();return true;
}
bool DatasetStudio::releaseIdleModels(){return !pitches_||pitches_->releaseSuggestionModel();}
void DatasetStudio::offerPitchFrame(const cv::FrameResult& frame){if(pitches_)pitches_->offerFrame(frame);}
QString DatasetStudio::localPath(const QString& relative) const {
    const auto root=QFileInfo(projectPath_).canonicalFilePath();const auto path=QFileInfo(QDir(projectPath_).filePath(relative)).canonicalFilePath();
    if(root.isEmpty() || path.isEmpty() || !path.startsWith(root+"/",Qt::CaseInsensitive)) return {};return path;
}
bool DatasetStudio::openProject(const QString& directory) {
    if(busy()||!saveFrame())return false;
    const auto project=readObject(QDir(directory).filePath("project.json"));
    if(project["schema"]!="apollo.annotation-project/1" || project["classes"].toArray()!=QJsonArray{"enemy"}) {status_->setText("This folder is not an Apollo dataset. Choose the dataset folder containing project.json.");return false;}
    importProgressShown_=false;progressDetails_->clear();batchUndo_.clear();projectPath_=QFileInfo(directory).absoluteFilePath();currentFrame_={};currentFrameId_.clear();annotation_={};dirty_=false;project_=project;settings_->setValue("project",projectPath_);resumeProject_->hide();
    if(settings_->value("reviewProject").toString()==projectPath_)currentFrameId_=settings_->value("reviewFrame").toString();
    loadDetectionWindow();refreshProject();
    const auto last=readObject(projectPath_+"/last-sam-run.json");
    if(frames_->count()==0)status_->setText("Dataset created. Add gameplay videos to extract frames for labeling.");
    else if(last.isEmpty())status_->setText("Open Auto-label to generate enemy boxes, or draw boxes yourself in Review.");
    else if(last["state"]=="loading"||last["state"]=="annotating")status_->setText(QString("Previous SAM 3 run stopped at %1/%2 frames. Open Auto-label to run it again.").arg(last["done"].toInt()).arg(last["total"].toInt()));
    else status_->setText(last["message"].toString());
    const bool reviewed=processedCount_>0||approvedCount_>0;
    workflow_->setCurrentIndex(frames_->count()==0?0:reviewed?2:1);
    return true;
}
void DatasetStudio::newProject() {
    if(busy()||!saveFrame())return;
    const auto path=newDatasetFolder(this,"New dataset","Create dataset",QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),"Apollo recordings");
    if(path.isEmpty())return;
    if(QFileInfo::exists(path)){status_->setText("Choose a new folder name; existing projects are preserved.");return;}
    const QJsonObject project{{"schema","apollo.annotation-project/1"},{"classes",QJsonArray{"enemy"}},{"videos",QJsonArray{}},{"frames",QJsonArray{}}};
    if(!QDir().mkpath(path+"/frames")||!QDir().mkpath(path+"/annotations")||!writeObject(path+"/project.json",project)){status_->setText("Could not create the project folder.");return;}
    openProject(path);
}
void DatasetStudio::importVideos(QStringList paths) {
    if(busy())return;if(projectPath_.isEmpty())newProject();if(projectPath_.isEmpty())return;
    if(paths.isEmpty())paths=QFileDialog::getOpenFileNames(this,"Add gameplay videos from one match",{},"Videos (*.mp4 *.mkv *.mov *.avi *.webm *.m4v)");if(paths.isEmpty())return;
    QStringList matchNames{QFileInfo(paths.first()).completeBaseName()};for(int i=0;i<matches_->count();++i)if(!matchNames.contains(matches_->itemText(i)))matchNames.append(matches_->itemText(i));
    const auto sampling=everyFrame_->isChecked()?QString("keeping every frame at each video's original FPS"):QString("with one frame every %1 seconds").arg(interval_->value());
    bool ok=false;const auto match=QInputDialog::getItem(this,"Name this match",QString("Adding %1 video(s), %2.\n\nGive this match a name, or choose an existing one.\nClips from the same game should use the same name.").arg(paths.size()).arg(sampling),matchNames,0,true,&ok).trimmed();if(!ok||match.isEmpty())return;
    QJsonArray videos;for(const auto& path:paths)videos.append(path);
    QString split="train";for(const auto& value:project_["videos"].toArray()){const auto v=value.toObject();if(v["match"].toString().compare(match,Qt::CaseInsensitive)==0)split=v["split"].toString();}
    run("import",{{"videos",videos},{"match",match},{"split",split},{"interval",interval_->value()},{"every_frame",everyFrame_->isChecked()}});
}
void DatasetStudio::refreshProject() {
    if(projectPath_.isEmpty())return;
    project_=readObject(projectPath_+"/project.json");refreshing_=true;
    const QSignalBlocker blocked(frames_); const auto match=matches_->currentText();matches_->clear();frames_->clear();frameRows_.clear();int selected=-1,firstSuggested=-1;
    approvedCount_=processedCount_=excludedCount_=0;reviewMatches_.clear();
    for(const auto& value:project_["videos"].toArray()){const auto v=value.toObject();if(matches_->findText(v["match"].toString())<0)matches_->addItem(v["match"].toString());}
    if(matches_->findText(match)>=0)matches_->setCurrentText(match);
    for(const auto& value:project_["frames"].toArray()) {
        const auto f=value.toObject();const auto item=readObject(localPath(f["annotation"].toString()));
        auto* row=new QListWidgetItem(frames_);row->setData(Qt::UserRole,f["id"]);
        frameRows_.insert(f["id"].toString(),frames_->count()-1);
        updateRowState(frames_->count()-1,item);
        for(const auto& v:project_["videos"].toArray())if(v.toObject()["id"]==f["video_id"])row->setToolTip(v.toObject()["match"].toString()+" • "+QFileInfo(v.toObject()["path"].toString()).fileName());
        if(f["id"].toString()==currentFrameId_)selected=frames_->count()-1;
        if(firstSuggested<0&&item.contains("generated_at")&&!item["boxes"].toArray().isEmpty()&&item["review"]=="pending")firstSuggested=frames_->count()-1;
    }
    if(currentAction_=="annotate"&&receivedTerminal_&&firstSuggested>=0)selected=firstSuggested;
    rebuildReviewMatches();
    if(!reviewMatches_.contains(selected))selected=reviewMatches_.empty()?-1:*reviewMatches_.begin();
    frames_->setCurrentRow(selected);refreshing_=false;dirty_=false;currentFrame_={};loadFrame(selected);
    projectLabel_->setText(QFileInfo(projectPath_).fileName());projectLabel_->setToolTip(QDir::toNativeSeparators(projectPath_));updateSummary();updateControls();
}
void DatasetStudio::loadFrame(int row) {
    if(refreshing_)return;const int previous=frameRows_.value(currentFrameId_,-1);
    if(!saveFrame()){const QSignalBlocker blocked(frames_);frames_->setCurrentRow(previous);return;}
    {const QSignalBlocker blocked(frames_);if(previous>=0&&previous!=row)frames_->item(previous)->setHidden(!reviewMatches_.contains(previous));if(auto* item=frames_->item(row))item->setHidden(false);}
    const auto list=project_["frames"].toArray();if(row<0||row>=list.size()){canvas_->setFrame({},{});currentFrame_={};currentFrameId_.clear();annotation_={};frameLabel_->setText(list.isEmpty()?"Add videos to start reviewing frames.":"No frames match these filters. Change the filters or choose Show all.");updateControls();updateReviewFilterSummary();return;}
    currentFrame_=list[row].toObject();currentFrameId_=currentFrame_["id"].toString();annotation_=readObject(localPath(currentFrame_["annotation"].toString()));
    QImage image(localPath(currentFrame_["image"].toString()));
    if(image.isNull() || image.width()!=currentFrame_["width"].toInt() || image.height()!=currentFrame_["height"].toInt() || !annotation_.contains("boxes")) {
        canvas_->setFrame({},{});currentFrame_={};status_->setText("This frame or its annotation is missing or invalid. Reimport the source recording.");updateControls();return;
    }
    canvas_->setFrame(image,annotation_["boxes"].toArray());dirty_=false;
    const auto detail=annotation_.contains("auto_skip")?QString("Excluded by downtime rule; not analyzed by SAM. Turn off Skip downtime to process it."):
        annotation_.contains("generated_at")?QString("SAM took %1 s").arg(annotation_["seconds"].toDouble(),0,'f',2):QString("No SAM result saved for this frame");
    frameLabel_->setText(QString("Frame %1/%2 • %3 • %4").arg(row+1).arg(list.size()).arg(annotationState(annotation_)).arg(detail));updateCurrentRow();updateSummary();updateControls();
}
bool DatasetStudio::saveFrame(const QString& state) {
    if(currentFrame_.isEmpty() || (!dirty_&&state.isEmpty()))return true;
    const auto path=localPath(currentFrame_["annotation"].toString());if(path.isEmpty()){status_->setText("Cannot save annotation outside the project.");return false;}
    const auto boxes=canvas_->boxes(); const double width=currentFrame_["width"].toDouble(),height=currentFrame_["height"].toDouble();
    for(const auto& value:boxes){const auto b=value.toArray();if(b.size()!=4 || !(b[0].toDouble()>=0&&b[1].toDouble()>=0&&b[2].toDouble()>b[0].toDouble()&&b[3].toDouble()>b[1].toDouble()&&b[2].toDouble()<=width&&b[3].toDouble()<=height)){status_->setText("A box is outside the frame; correct it before saving.");return false;}}
    auto saved=annotation_;saved["boxes"]=boxes;saved["review"]=state.isEmpty()?"pending":state;saved["edited"]=true;saved["reviewed_at"]=QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    saved.remove("auto_skip");
    if(!writeObject(path,saved)){status_->setText("Could not save this frame. Check disk space and folder access.");return false;}
    annotation_=saved;
    dirty_=false;updateCurrentRow();updateSummary();updateControls();return true;
}
void DatasetStudio::reviewFrame(const QString& state) {
    // Save this annotation before advancing. Refreshing all annotation files here
    // blocked the UI for tens of seconds on large, densely sampled projects.
    if(busy()||canvas_->editingArea()||currentFrame_.isEmpty()||!saveFrame(state))return;
    selectReviewRow(reviewSuccessor(frames_->currentRow()));
}
void DatasetStudio::selectReviewRow(int row) {
    if(frames_->currentRow()==row)loadFrame(row);
    else frames_->setCurrentRow(row);
}
void DatasetStudio::refreshReviewRows(const QList<int>& rows) {
    const auto list=project_["frames"].toArray();
    for(int row:rows)
        updateRowState(row,readObject(localPath(list[row].toObject()["annotation"].toString())));
    updateSummary();
}
QList<int> DatasetStudio::batchExcludeRows() const {
    const auto list=project_["frames"].toArray();const int start=frames_->currentRow();
    QList<int> result;
    if(currentFrame_.isEmpty()||!reviewMatches_.contains(start)||list[start].toObject()["id"].toString()!=currentFrameId_)return result;
    const auto video=list[start].toObject()["video_id"].toString();
    for(auto it=reviewMatches_.lower_bound(start);it!=reviewMatches_.end()&&result.size()<batchExcludeCount_->value();++it){
        if(list[*it].toObject()["video_id"].toString()!=video)break;
        result.append(*it);
    }
    return result;
}
void DatasetStudio::updateBatchExclude() {
    const auto rows=batchExcludeRows();const int count=rows.size();
    const bool enabled=!busy()&&!canvas_->editingArea()&&count>0;
    batchExclude_->setEnabled(enabled);undoBatchExclude_->setEnabled(!busy()&&!canvas_->editingArea()&&!batchUndo_.isEmpty());
    const bool filtered=boxFilterIndex_||statusFilterIndex_;
    batchExclude_->setText(count?QString(filtered?"Exclude %1 matches && next":"Exclude %1 && next").arg(count):QString("Exclude batch && next"));
    batchExclude_->setToolTip("Exclude only the next matching frames in this video, starting with the current frame. Hidden frames are preserved. Undo batch restores these decisions.");
    if(!count){batchExcludeInfo_->setText("Choose a matching frame to exclude several at once.");return;}
    const int start=rows.first(),end=rows.last()+1;
    const auto list=project_["frames"].toArray();const auto first=list[start].toObject(),last=list[end-1].toObject();
    double seconds=-1;
    if(end<list.size()&&list[end].toObject()["video_id"]==first["video_id"]&&list[end].toObject()["time_seconds"].isDouble()&&first["time_seconds"].isDouble())
        seconds=list[end].toObject()["time_seconds"].toDouble()-first["time_seconds"].toDouble();
    else for(const auto& v:project_["videos"].toArray()) {
        const auto video=v.toObject();if(video["id"]!=first["video_id"]||!video["interval"].isDouble())continue;
        if(first["time_seconds"].isDouble()&&last["time_seconds"].isDouble())seconds=last["time_seconds"].toDouble()-first["time_seconds"].toDouble()+video["interval"].toDouble();
    }
    const auto duration=std::isfinite(seconds)&&seconds>=0?QString(" | about %1 s").arg(seconds,0,'f',1):QString{};
    batchExcludeInfo_->setText(filtered?QString("Next %1 matching frames%2 (time span). Hidden frames stay unchanged; stops at clip end.").arg(count).arg(duration):
        QString("Frames %1-%2%3. Starts here; stops at clip end.").arg(start+1).arg(end).arg(duration));
}
void DatasetStudio::excludeBatch() {
    if(busy()||canvas_->editingArea()||currentFrame_.isEmpty()||!saveFrame())return;
    const auto rows=batchExcludeRows();if(rows.isEmpty())return;const int start=rows.first();
    const auto list=project_["frames"].toArray();QList<BatchReviewChange> changes;
    const auto reviewedAt=QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    // Read the whole range first, so missing annotations cannot silently become
    // empty labels. Preserve every box and SAM field; only review state changes.
    for(int row:rows) {
        const auto path=localPath(list[row].toObject()["annotation"].toString());const auto before=readObject(path);
        if(path.isEmpty()||!before["boxes"].isArray()||!QStringList{"pending","approved","skipped"}.contains(before["review"].toString())) {
            status_->setText(QString("Batch not excluded: frame %1 has a missing or invalid annotation.").arg(row+1));return;
        }
        auto after=before;after["review"]="skipped";after["edited"]=true;after["reviewed_at"]=reviewedAt;after.remove("auto_skip");changes.append({path,before,after,row});
    }
    batchUndo_.clear();batchUndoRow_=start;int written=0;
    for(const auto& change:changes) {
        if(!writeObject(change.path,change.after))break;
        batchUndo_.append(change);++written;
    }
    refreshReviewRows(rows.mid(0,written));selectReviewRow(written?reviewSuccessor(rows[written-1]):start);
    status_->setText(written==changes.size()?QString("Excluded %1 frames. Undo batch restores their previous review states.").arg(written):
        QString("Excluded %1 of %2 frames; stopped at a save error. Check disk space and folder access. Undo batch restores the saved changes.").arg(written).arg(changes.size()));
    updateControls();
}
void DatasetStudio::undoExcludeBatch() {
    if(busy()||canvas_->editingArea()||batchUndo_.isEmpty()||!saveFrame())return;
    // Do not overwrite later manual edits, or results changed outside this UI.
    for(const auto& change:batchUndo_)if(readObject(change.path)!=change.after) {
        status_->setText("Cannot undo this batch because one of its frames changed afterward. Your newer edits are kept.");return;
    }
    int restored=0;for(const auto& change:batchUndo_){if(!writeObject(change.path,change.before))break;++restored;}
    const int restoredStart=batchUndoRow_;QList<int> restoredRows;for(int i=0;i<restored;++i)restoredRows.append(batchUndo_[i].row);
    batchUndo_.remove(0,restored);if(!batchUndo_.isEmpty())batchUndoRow_=batchUndo_.first().row;
    refreshReviewRows(restoredRows);selectReviewRow(restoredStart);
    status_->setText(batchUndo_.isEmpty()?QString("Restored the previous review states for %1 frames.").arg(restored):
        QString("Restored %1 frames; a save failed. Check disk space and folder access, then retry Undo batch.").arg(restored));
    updateControls();
}
QString DatasetStudio::workerPath() const { return QCoreApplication::applicationDirPath()+"/annotation/worker.py"; }
void DatasetStudio::run(const QString& action,const QJsonObject& request) {
    if(busy()||!saveFrame())return;
    if(!releaseIdleModels()){status_->setText("Wait for the frame suggestion to finish first.");return;}
    if(!QFileInfo::exists(python_->text())||!QFileInfo::exists(workerPath())){status_->setText("Annotation runtime is missing. Run tools/setup-annotation.ps1, then choose its Python executable.");return;}
    saveSettings();
    const auto temp=QStandardPaths::writableLocation(QStandardPaths::TempLocation)+"/apollo-annotation-"+QUuid::createUuid().toString(QUuid::Id128);requestPath_=temp+".json";cancelPath_=temp+".cancel";
    if(!writeObject(requestPath_,request)){status_->setText("Could not write the local annotation job.");return;}
    batchUndo_.clear();currentAction_=action;receivedTerminal_=false;output_.clear();errors_.clear();++generation_;
    annotationPreviewClock_.invalidate();
    importProgressShown_=action=="import";progressDetails_->setText(importProgressShown_?"Preparing video import. Frame count and time estimate appear as loading starts.":QString{});
    progress_->setFormat("%p%");jobPanel_->show();
    if(importProgressShown_)for(auto* parent=parentWidget();parent;parent=parent->parentWidget())if(auto* area=qobject_cast<QScrollArea*>(parent))area->verticalScrollBar()->setValue(0);
    process_.setProgram(python_->text());process_.setArguments({"-u",workerPath(),action,"--project",projectPath_,"--request",requestPath_,"--cancel",cancelPath_});
    process_.start();status_->setText("Starting "+action+"...");progress_->setRange(0,0);updateControls();
}
void DatasetStudio::handleOutput() {
    output_+=process_.readAllStandardOutput();if(output_.size()>16*1024*1024){output_.clear();status_->setText("Annotation worker exceeded its message limit.");process_.kill();return;}
    int newline;while((newline=output_.indexOf('\n'))>=0){const auto line=output_.left(newline);output_.remove(0,newline+1);const auto event=QJsonDocument::fromJson(line).object();if(event.isEmpty())continue;
        const auto state=event["state"].toString();status_->setText(event["message"].toString());
        if(event.contains("total")){progress_->setRange(0,event["total"].toInt());progress_->setValue(event["done"].toInt());}
        if(currentAction_=="import")updateImportProgress(event);
        // Progress does not require decoding a hidden 1080p image or scanning
        // tens of thousands of review rows for every GPU result.
        if(state=="annotating"&&event.contains("frame_id")&&workflow_->currentIndex()==2&&
           (!annotationPreviewClock_.isValid()||annotationPreviewClock_.elapsed()>=500||event["done"]==event["total"])) {
            const auto row=frameRows_.value(event["frame_id"].toString(),-1);
            if(row>=0){const QSignalBlocker blocker(frames_);frames_->setCurrentRow(row);loadFrame(row);annotationPreviewClock_.start();}
        }
        if(state=="complete"||state=="error"||state=="cancelled")receivedTerminal_=true;
        if(state=="complete"&&currentAction_=="export") {const auto result=event["result"].toObject();settings_->setValue("lastExport",readObject(requestPath_)["destination"].toString());settings_->sync();status_->setText(result["standalone_training_ready"].toBool()?"Exported reviewed enemy labels. Choose Train exported dataset to continue.":"Exported reviewed enemy labels for training data. Add a separate validation match before standalone training.");}
        if(state=="complete"&&currentAction_=="check"){const auto result=event["result"].toObject();status_->setText(result["cuda"].toBool()?"SAM 3 files ready • "+result["gpu"].toString():"CUDA is unavailable in this Python runtime.");}
        if(state=="complete"&&currentAction_=="import")status_->setText("Videos added. Use Generate labels with SAM 3, then check the boxes in Review.");
        if((state=="complete"||state=="cancelled")&&currentAction_=="annotate")includeSkipped_->setChecked(false);
    }
}
void DatasetStudio::updateImportProgress(const QJsonObject& event) {
    const auto state=event["state"].toString(),phase=event["phase"].toString();
    if(state=="complete") {
        progress_->setRange(0,1);progress_->setValue(1);
        progressDetails_->setText("Import complete. Your frames are ready for labeling.");
    } else if(state=="cancelled"||state=="error") {
        progress_->setRange(0,1);progress_->setValue(0);
        progressDetails_->setText(state=="cancelled"?"Import stopped. Saved frames are kept; add the same video with the same settings to resume.":"Import did not finish. See the message above; any saved frames are kept.");
    } else if(phase=="checking") {
        progressDetails_->setText(QString("Checking video file: %1 / %2 MB. Frames load next.").arg(event["bytes_read"].toDouble()/1048576.,0,'f',1).arg(event["bytes_total"].toDouble()/1048576.,0,'f',1));
    } else if(phase=="opening") {
        progress_->setRange(0,0);progressDetails_->setText("Reading the video's FPS and counting frames to load...");
    } else if(phase=="skipped") {
        progressDetails_->setText(QString("%1 frames already imported. Existing labels are kept.").arg(event["total"].toInt()));
    } else if(phase=="frames") {
        const int done=event["done"].toInt(),total=event["total"].toInt();
        QString detail=QString("%1 / %2 frames saved").arg(done).arg(total);
        const double rate=event["frames_per_second"].toDouble();
        if(rate>0&&std::isfinite(rate))detail+=QString("  |  %1 frames/sec").arg(rate,0,'f',1);
        const double remaining=event["remaining_seconds"].toDouble(-1);
        if(done>=total&&total>0)detail+="  |  Finishing video...";
        else if(remaining>=0&&std::isfinite(remaining))detail+="  |  About "+durationText(remaining)+" left in this video";
        else detail+="  |  Estimating time remaining...";
        progressDetails_->setText(detail);
    }
    progressDetails_->setVisible(!progressDetails_->text().isEmpty());
}
void DatasetStudio::updateControls() {
    if(training_)training_->setBlocked(process_.state()!=QProcess::NotRunning || (pitches_ && pitches_->busy()));
    if(models_)models_->setBusy(busy());
    trainExport_->setEnabled(!busy()&&QFileInfo(settings_->value("lastExport").toString()+"/data.yaml").isFile());
    const bool active=busy();projectControls_->setEnabled(!active);resumeProject_->setEnabled(!active);importControls_->setEnabled(!active);frames_->setEnabled(!active);canvas_->setEnabled(!active);
    prompt_->setEnabled(!active);threshold_->setEnabled(!active);includeSkipped_->setEnabled(!active);highestConfidenceOnly_->setEnabled(!active);ignoreTopRight_->setEnabled(!active);settingsControls_->setEnabled(!active);
    detectionWindow_->setEnabled(!active&&!projectPath_.isEmpty());
    skipDowntime_->setEnabled(!active);downtimeControls_->setEnabled(!active);
    // Speed is the only job option that can change while inference is running.
    speed_->setEnabled(!active||currentAction_=="annotate");
    // Undo batch must remain available even after the last matching frame was
    // excluded. Only the per-frame decisions require a current image.
    const bool canEdit=!active&&!canvas_->editingArea();
    reviewControls_->setEnabled(canEdit);batchControls_->setEnabled(canEdit);splitControls_->setEnabled(!active&&!project_["videos"].toArray().isEmpty());
    approveFrame_->setEnabled(!currentFrame_.isEmpty());excludeFrame_->setEnabled(!currentFrame_.isEmpty());
    editIgnore_->setEnabled(!active&&!currentFrame_.isEmpty());resetIgnore_->setEnabled(!active&&!currentFrame_.isEmpty());adjustIgnore_->setEnabled(!active&&!currentFrame_.isEmpty());
    editDetection_->setEnabled(!active&&!currentFrame_.isEmpty());resetDetection_->setEnabled(!active&&!currentFrame_.isEmpty());adjustDetection_->setEnabled(!active&&!currentFrame_.isEmpty());
    const bool hasFrames=!project_["frames"].toArray().isEmpty();const bool approved=approvedCount_>0;
    annotate_->setEnabled(!active&&hasFrames);export_->setEnabled(!active&&approved);toLabel_->setEnabled(hasFrames);toReview_->setEnabled(hasFrames);
    reviewFilters_->setEnabled(!active&&!canvas_->editingArea());
    resetReviewFilters_->setEnabled(!active&&!canvas_->editingArea());
    previous_->setEnabled(adjacentReviewRow(frames_->currentRow(),-1)>=0);next_->setEnabled(adjacentReviewRow(frames_->currentRow(),1)>=0);undo_->setEnabled(canEdit&&canvas_->canUndo());remove_->setEnabled(canEdit&&canvas_->hasSelection());
    const bool annotationActive=process_.state()!=QProcess::NotRunning;
    cancel_->setEnabled(annotationActive);cancel_->setVisible(annotationActive);progress_->setVisible(annotationActive||importProgressShown_);
    progressDetails_->setVisible(!progressDetails_->text().isEmpty());jobPanel_->setVisible(workflow_->currentIndex()<4||annotationActive);
    cancel_->setText(currentAction_=="import"?"Stop import":"Stop processing");
    updateBatchExclude();
    updateReviewFilterSummary();
}
void DatasetStudio::updateSpeed() {
    const int minimumMs=15*(100-speed_->value());
    speedInfo_->setText(minimumMs==0?"Fastest: no added pauses. Adjustable while SAM is running.":QString("At least %1 ms per frame to leave more room for other apps. Adjustable while running.").arg(minimumMs));
    settings_->setValue("speed",speed_->value());settings_->sync();
    if(busy()&&currentAction_=="annotate") {
        auto request=readObject(requestPath_);
        if(request.isEmpty()){status_->setText("Could not read this job's settings; the running speed was kept.");return;}
        request["speed"]=speed_->value();
        if(!writeObject(requestPath_,request))status_->setText("Could not update processing speed; the job is continuing with its previous setting.");
    }
}
void DatasetStudio::saveSettings() {
    settings_->setValue("reviewBoxFilter",boxFilterIndex_);settings_->setValue("reviewStatusFilter",statusFilterIndex_);
    if(!projectPath_.isEmpty()&&!currentFrameId_.isEmpty()){settings_->setValue("reviewProject",projectPath_);settings_->setValue("reviewFrame",currentFrameId_);}
    settings_->setValue("everyFrame",everyFrame_->isChecked());
    settings_->setValue("highestConfidenceOnly",highestConfidenceOnly_->isChecked());
    settings_->setValue("skipDowntime",skipDowntime_->isChecked());settings_->setValue("downtimeDetected",downtimeDetected_->value());settings_->setValue("downtimeEmpty",downtimeEmpty_->value());settings_->setValue("downtimeSkip",downtimeSkip_->value());
    settings_->setValue("python",python_->text());settings_->setValue("model",model_->text());settings_->setValue("prompt",prompt_->text());settings_->setValue("interval",interval_->value());settings_->setValue("confidence",threshold_->value()/100.);
    settings_->setValue("ignoreTopRight",ignoreTopRight_->isChecked());settings_->setValue("ignoreRegion",QString::fromUtf8(QJsonDocument(ignoreRegionRequest()).toJson(QJsonDocument::Compact)));settings_->setValue("speed",speed_->value());settings_->sync();
}
QJsonArray DatasetStudio::ignoreRegionRequest() const {
    const auto region=canvas_->ignoreRegion();return {region.left(),region.top(),region.right(),region.bottom()};
}
QJsonArray DatasetStudio::detectionRegionRequest() const {
    const auto region=canvas_->detectionRegion();return {region.left(),region.top(),region.right(),region.bottom()};
}
void DatasetStudio::saveDetectionWindow() {
    if(projectPath_.isEmpty()||busy())return;
    const QJsonObject value{{"schema","apollo.detection-window/1"},{"enabled",detectionWindow_->isChecked()},{"region",detectionRegionRequest()}};
    if(!writeObject(projectPath_+"/detection-window.json",value)){status_->setText("Could not save the detection window. Check that the dataset folder is writable.");return;}
    status_->setText("Detection window saved for this dataset. Generate labels again to apply it to untouched frames; approved and edited labels are kept.");
}
void DatasetStudio::loadDetectionWindow() {
    canvas_->finishAreaEditing();
    const auto value=readObject(projectPath_+"/detection-window.json");const auto region=value["region"].toArray();
    canvas_->setDetectionRegion({.25,.15,.5,.75});
    const bool valid=value["schema"]=="apollo.detection-window/1"&&region.size()==4&&std::all_of(region.begin(),region.end(),[](const QJsonValue& v){return v.isDouble();})&&canvas_->setDetectionRegion(QRectF(QPointF(region[0].toDouble(),region[1].toDouble()),QPointF(region[2].toDouble(),region[3].toDouble())));
    const QSignalBlocker block(detectionWindow_);detectionWindow_->setChecked(valid&&value["enabled"].toBool());canvas_->setDetectionWindow(detectionWindow_->isChecked());
}
QJsonObject DatasetStudio::downtimeRequest() const {
    return {{"enabled",skipDowntime_->isChecked()},{"detected_frames",downtimeDetected_->value()},{"empty_frames",downtimeEmpty_->value()},{"skip_frames",downtimeSkip_->value()}};
}
void DatasetStudio::updateIgnoreEditing() {
    const bool editing=canvas_->editingArea(),ignore=canvas_->editingIgnoreArea(),detection=canvas_->editingDetectionArea();
    const QSignalBlocker blocked(editIgnore_),blockedDetection(editDetection_);
    editIgnore_->setChecked(ignore);editIgnore_->setText(ignore?"Done adjusting":"Adjust ignore area");resetIgnore_->setVisible(ignore);
    editDetection_->setChecked(detection);editDetection_->setText(detection?"Done adjusting":"Adjust detection window");resetDetection_->setVisible(detection);
    editHelp_->setText(editing?"Drag the rectangle to move it, or its edges/corners to resize. Shift-drag or drag outside it to draw a replacement. Arrows nudge; Shift moves faster. Done or Esc returns to label review.":"Drag to draw a box. Click a box to move or resize it. Shift-drag adds an overlapping box. Wheel to zoom; middle-drag to pan.");
    updateControls();
}
void DatasetStudio::updateCurrentRow() {
    if(dirty_)annotation_["boxes"]=canvas_->boxes();
    updateRowState(frameRows_.value(currentFrameId_,-1),annotation_);
}
void DatasetStudio::updateRowState(int index,const QJsonObject& annotation) {
    auto* row=frames_->item(index);if(!row)return;
    const auto before=row->data(Qt::UserRole+1).toString(),after=annotation["review"].toString();
    approvedCount_+=(after=="approved")-(before=="approved");
    excludedCount_+=(after=="skipped")-(before=="skipped");
    processedCount_+=int(annotation.contains("generated_at"))-int(row->data(Qt::UserRole+2).toBool());
    const int seconds=int(project_["frames"].toArray().at(index).toObject()["time_seconds"].toDouble());
    row->setText(QString("%1:%2  %3").arg(seconds/60).arg(seconds%60,2,10,QChar('0')).arg(annotationState(annotation)));
    row->setData(Qt::UserRole+1,after);row->setData(Qt::UserRole+2,annotation.contains("generated_at"));
    const int boxes=annotation["boxes"].toArray().size();
    const bool known=annotation.contains("generated_at")||annotation["edited"].toBool()||boxes>0||after=="approved";
    row->setData(Qt::UserRole+3,known?boxes:-1);
    row->setData(Qt::UserRole+4,after=="skipped"&&!annotation["edited"].toBool()&&annotation["auto_skip"].toObject()["reason"]=="pitch_downtime");
    if(!refreshing_){
        const bool matches=matchesReviewFilter(index);
        if(matches)reviewMatches_.insert(index);else reviewMatches_.erase(index);
        // Never make a box disappear while the user is editing it. Keep the
        // current image until they explicitly navigate or finish its review.
        const QSignalBlocker blocked(frames_);row->setHidden(!matches&&index!=frames_->currentRow());
    }
}
bool DatasetStudio::matchesReviewFilter(int index) const {
    const auto* row=frames_->item(index);if(!row)return false;
    const int boxes=row->data(Qt::UserRole+3).toInt();
    const auto state=row->data(Qt::UserRole+1).toString();
    const bool boxMatch=boxFilterIndex_==0||(boxFilterIndex_>=1&&boxFilterIndex_<=3&&boxes==boxFilterIndex_-1)||
        (boxFilterIndex_==4&&boxes>=3)||(boxFilterIndex_==5&&boxes>=1);
    const bool statusMatch=statusFilterIndex_==0||(statusFilterIndex_==1&&state=="pending")||
        (statusFilterIndex_==2&&state=="approved")||(statusFilterIndex_==3&&state=="skipped")||
        (statusFilterIndex_==4&&row->data(Qt::UserRole+4).toBool())||(statusFilterIndex_==5&&boxes<0);
    return boxMatch&&statusMatch;
}
void DatasetStudio::rebuildReviewMatches() {
    const QSignalBlocker blocked(frames_);frames_->setUpdatesEnabled(false);reviewMatches_.clear();
    for(int row=0;row<frames_->count();++row){
        const bool matches=matchesReviewFilter(row);
        if(matches)reviewMatches_.insert(row);
        frames_->item(row)->setHidden(!matches);
    }
    frames_->setUpdatesEnabled(true);
}
void DatasetStudio::applyReviewFilters() {
    if(busy()||canvas_->editingArea()||!saveFrame()){
        const QSignalBlocker a(boxFilter_),b(statusFilter_);boxFilter_->setCurrentIndex(boxFilterIndex_);statusFilter_->setCurrentIndex(statusFilterIndex_);return;
    }
    const int previous=frames_->currentRow();
    boxFilterIndex_=boxFilter_->currentIndex();statusFilterIndex_=statusFilter_->currentIndex();
    rebuildReviewMatches();
    int selected=previous;
    if(!reviewMatches_.contains(selected)){
        const auto next=reviewMatches_.lower_bound(previous);
        selected=next!=reviewMatches_.end()?*next:reviewMatches_.empty()?-1:*reviewMatches_.begin();
    }
    selectReviewRow(selected);saveSettings();
}
int DatasetStudio::adjacentReviewRow(int row,int direction) const {
    if(direction>0){const auto next=reviewMatches_.upper_bound(row);return next==reviewMatches_.end()?-1:*next;}
    const auto next=reviewMatches_.lower_bound(row);
    return next==reviewMatches_.begin()?-1:*std::prev(next);
}
int DatasetStudio::reviewSuccessor(int row) const {
    const int next=adjacentReviewRow(row,1);if(next>=0)return next;
    if(reviewMatches_.contains(row))return row;
    return reviewMatches_.empty()?-1:*reviewMatches_.begin();
}
void DatasetStudio::updateReviewFilterSummary() {
    if(!filterSummary_)return;
    QString text=QString("%1 matching of %2 frames").arg(reviewMatches_.size()).arg(frames_->count());
    if(!currentFrame_.isEmpty()&&!reviewMatches_.contains(frames_->currentRow()))text+=". Current frame kept until you finish reviewing or move on.";
    else if(reviewMatches_.empty()&&frames_->count())text+=". Change filters or choose Show all.";
    filterSummary_->setText(text);
}
void DatasetStudio::updateSummary() {
    const int total=frames_->count();
    summary_->setText(QString("%1 frames  |  %2 labeled by SAM  |  %3 approved").arg(total).arg(processedCount_).arg(approvedCount_));
    importSummary_->setText(QString("%1 video(s) added across %2 match(es).\n%3 frames available for labeling and review.").arg(project_["videos"].toArray().size()).arg(matches_->count()).arg(total));
    exportSummary_->setText(approvedCount_?QString("%1 approved frame(s) ready to export.\n%2 awaiting approval; %3 excluded.").arg(approvedCount_).arg(total-approvedCount_-excludedCount_).arg(excludedCount_):"No approved frames yet. Open Review, check the boxes, then choose Approve & next.");
}
void DatasetStudio::cancel() {
    if(!busy())return;QFile file(cancelPath_);if(file.open(QIODevice::WriteOnly))file.close();status_->setText("Cancelling; completed frames are retained...");
    const auto generation=generation_;QTimer::singleShot(15000,this,[this,generation]{if(busy()&&generation==generation_)process_.kill();});
}
void DatasetStudio::stopForClose() {
    if(pitches_)pitches_->stopForClose();
    if(training_)training_->stopForClose();
    canvas_->finishAreaEditing();
    saveFrame();if(busy()){cancel();process_.kill();process_.waitForFinished(2000);}
    saveSettings();
}
void DatasetStudio::dragEnterEvent(QDragEnterEvent* event) {const auto urls=event->mimeData()->urls();if(!busy()&&!urls.isEmpty()&&std::all_of(urls.cbegin(),urls.cend(),videoFile))event->acceptProposedAction();}
void DatasetStudio::dropEvent(QDropEvent* event) {QStringList paths;for(const auto& url:event->mimeData()->urls())if(videoFile(url))paths.append(url.toLocalFile());if(!paths.isEmpty()){event->acceptProposedAction();importVideos(paths);}}
}
