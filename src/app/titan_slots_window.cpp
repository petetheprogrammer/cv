#include "titan_slots_window.h"
#include "titan_startup_slot.h"
#include "titan/builtin_controller.h"
#include "cv/python_module.h"
#include <QCloseEvent>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QUuid>
#include <QVBoxLayout>
#include <cmath>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace apollo::app {
namespace {
QString locate(const QString& suffix) {
    QDir directory(QCoreApplication::applicationDirPath());
    for(int i=0;i<5;++i) {
        const auto path=directory.filePath(suffix);
        if(QFileInfo::exists(path)) return QFileInfo(path).absoluteFilePath();
        if(const auto module=cv::pythonModulePath(path);!module.isEmpty())return module;
        directory.cdUp();
    }
    return {};
}
bool sourceFile(const QString& path) {
    const QFileInfo file(path);
    return file.isFile()&&!file.isSymLink()&&file.suffix().compare("gpc",Qt::CaseInsensitive)==0
        &&file.size()>0&&file.size()<=1024*1024;
}
bool digest(const QString& value) {
    if(value.size()!=64)return false;
    for(const auto c:value)if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;
    return true;
}
QString normalizedPath(const QString& path) { return QDir::cleanPath(QFileInfo(path).absoluteFilePath()).toCaseFolded(); }
bool validSlots(const QJsonArray& values) {
    if(values.size()!=9)return false;
    bool seen[9]{};
    for(const auto& value:values) {
        if(!value.isObject())return false;
        const auto slot=value.toObject();const auto number=slot.value("number");
        if(!number.isDouble()||number.toDouble()!=std::floor(number.toDouble()))return false;
        const int index=number.toInt(-1)-1;if(index<0||index>=9||seen[index])return false;seen[index]=true;
        const auto state=slot.value("status").toString();
        if(state!="empty"&&state!="occupied"&&state!="unknown"&&state!="unavailable")return false;
        if(!slot.value("title").isString()||slot.value("title").toString().size()>1024)return false;
        if(state=="empty"||state=="occupied") {
            if(!digest(slot.value("fingerprint").toString()))return false;
            if(state=="empty"&&(slot.value("title").toString()!="Empty"||!slot.value("hasTranslator").isBool()||slot.value("hasTranslator").toBool()))return false;
            if(state=="occupied"&&slot.value("title").toString().isEmpty())return false;
        }
    }
    return true;
}
#ifdef _WIN32
QString processPath(HANDLE process) {
    wchar_t buffer[32768];DWORD length=32768;
    if(!QueryFullProcessImageNameW(process,0,buffer,&length))return {};
    return normalizedPath(QString::fromWCharArray(buffer,static_cast<int>(length)));
}
quint64 creationTime(HANDLE process) {
    FILETIME creation{},exit{},kernel{},user{};
    if(!GetProcessTimes(process,&creation,&exit,&kernel,&user))return 0;
    return (static_cast<quint64>(creation.dwHighDateTime)<<32)|creation.dwLowDateTime;
}
#endif
}
struct TitanSlotsWindow::ProgrammerProcess {
    qint64 pid{};QString path;quint64 created{};
#ifdef _WIN32
    HANDLE handle{};
    ~ProgrammerProcess(){if(handle)CloseHandle(handle);}
    bool alive()const{return handle&&WaitForSingleObject(handle,0)!=WAIT_OBJECT_0;}
#else
    bool alive()const{return true;}
#endif
};
TitanSlotsWindow::TitanSlotsWindow(QString dataDirectory,QWidget* parent)
    :QWidget(parent),dataDirectory_(std::move(dataDirectory)) {
    setWindowTitle("Titan memory slots"); setObjectName("titanSlotsWindow"); setMinimumSize(250,330); setAcceptDrops(true);
    auto* layout=new QVBoxLayout(this); layout->setContentsMargins(8,8,8,8); layout->setSpacing(6);
    auto* explanation=new QLabel("Drop a .gpc script onto a slot. Replacing an installed script requires your review.");
    explanation->setToolTip("Empty slots install after verification. Occupied slots require explicit replacement confirmation. Slots 4–9 require a microSD card.");
    explanation->setWordWrap(true); layout->addWidget(explanation);
    table_=new QTableWidget(9,3); table_->setObjectName("titanSlotsTable");
    table_->setHorizontalHeaderLabels({"Slot","State","Script"}); table_->verticalHeader()->hide();
    table_->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Fixed); table_->setColumnWidth(0,42);
    table_->horizontalHeader()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2,QHeaderView::Stretch);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows); table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers); table_->setAcceptDrops(true);
    table_->setShowGrid(false);table_->verticalHeader()->setDefaultSectionSize(30);
    table_->setMinimumHeight(120);
    table_->setTextElideMode(Qt::ElideRight);
    table_->viewport()->setAcceptDrops(true); table_->viewport()->installEventFilter(this);
    for(int i=0;i<9;++i) {
        table_->setItem(i,0,new QTableWidgetItem(QString::number(i+1)));
        table_->setItem(i,1,new QTableWidgetItem("Not read"));
        table_->setItem(i,2,new QTableWidgetItem("—"));
    }
    table_->selectRow(0); layout->addWidget(table_,1);
    table_->setToolTip("Double-click an installed script to activate it. Double-click the active slot to reload its installed script.");
    connect(table_,&QTableWidget::cellDoubleClicked,this,[this](int row,int) {
        if(busy() || row<0 || row>=9 || nativeReadPending_ || nativeStatus_.activationPending) return;
        if(!nativeStatus_.connected || !nativeStatus_.directory) {
            slotReadStatus_->setText("Connect Titan and refresh slots before activating a script."); return;
        }
        if(!(*nativeStatus_.directory)[row].hasScript) {
            slotReadStatus_->setText("This slot has no installed script to activate."); return;
        }
        reloadSlot_=0; // An explicit selection supersedes an installation handoff.
        if(onActivateSlot && onActivateSlot(row+1)) slotReadStatus_->setText(QString("Switching Titan to slot %1...").arg(row+1));
        else slotReadStatus_->setText("Could not switch slots. Check the Titan connection and refresh slots.");
    });
    slotReadStatus_=new QLabel("Connect Titan or refresh to read memory slots.");
    slotReadStatus_->setObjectName("nativeSlotStatus"); slotReadStatus_->setWordWrap(true);
    slotReadStatus_->setTextFormat(Qt::PlainText); layout->addWidget(slotReadStatus_);
    connect(table_,&QTableWidget::itemSelectionChanged,this,[this]{
        if(!autoInstallDrop_&&!dragPreview_&&table_->currentRow()>=0) targetSlot_=table_->currentRow()+1;
        updateActions();
    });
    sourceLabel_=new QLabel("No source selected"); sourceLabel_->setObjectName("titanImportSource");
    sourceLabel_->setWordWrap(true); sourceLabel_->setTextFormat(Qt::PlainText); sourceLabel_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred); layout->addWidget(sourceLabel_);
    status_=new QLabel("Refresh slots to see what's installed, or drop a script to begin.");
    status_->setObjectName("titanImportStatus");status_->setWordWrap(true);status_->setTextFormat(Qt::PlainText);layout->addWidget(status_);
    auto* actions=new QGridLayout;
    refresh_=new QPushButton("Refresh slots");refresh_->setObjectName("refreshTitanSlots");
    choose_=new QPushButton("Browse GPC");choose_->setObjectName("chooseGpcSource");
    program_=new QPushButton("Program selected slot");program_->setObjectName("programTitanSlot");
    actions->addWidget(refresh_,0,0); actions->addWidget(choose_,0,1);actions->addWidget(program_,1,0,1,2);layout->addLayout(actions);
    actions->setColumnStretch(0,1); actions->setColumnStretch(1,1);
    showProgrammer_=new QPushButton("Show diagnostics");showProgrammer_->setObjectName("showRetainedProgrammer");showProgrammer_->hide();layout->addWidget(showProgrammer_);
    details_=new QPushButton("Show compiler details");details_->setObjectName("showGpcCompilerDetails");details_->setProperty("role","quiet");
    details_->setCheckable(true);layout->addWidget(details_,0,Qt::AlignLeft);
    diagnostics_=new QPlainTextEdit;diagnostics_->setReadOnly(true);diagnostics_->setMaximumBlockCount(300);
    diagnostics_->setObjectName("gpcCompilerDiagnostics");diagnostics_->setPlaceholderText("Compiler diagnostics");
    diagnostics_->setMaximumHeight(160);diagnostics_->hide();layout->addWidget(diagnostics_);
    connect(details_,&QPushButton::toggled,this,[this](bool visible){
        diagnostics_->setVisible(visible);details_->setText(visible?"Hide compiler details":"Show compiler details");
    });
    connect(refresh_,&QPushButton::clicked,this,&TitanSlotsWindow::refreshSlots);
    connect(choose_,&QPushButton::clicked,this,[this]{
        const auto path=QFileDialog::getOpenFileName(this,"Choose Titan Two GPC2 source",{},"GPC2 source (*.gpc)");
        if(!path.isEmpty()) importSource(path,targetSlot_);
    });
    connect(program_,&QPushButton::clicked,this,&TitanSlotsWindow::program);
    connect(showProgrammer_,&QPushButton::clicked,this,&TitanSlotsWindow::showProgrammer);
    deadline_.setSingleShot(true);
    connect(&deadline_,&QTimer::timeout,this,[this]{
        if(action_=="ProgramSlot") {
            status_->setText("Programming is taking longer than expected. Apollo is waiting for its native programmer to finish; do not unplug the Titan.");
            showProgrammer_->show();updateActions();
            return; // Never terminate a possible device writer on a desktop deadline.
        }
        timedOut_=true;status_->setText("The Titan task timed out. Waiting for its programmer to close.");
        requestProgrammerClose();process_.terminate();
        const auto operation=generation_;
        QTimer::singleShot(2000,this,[this,operation]{
            if(generation_==operation&&process_.state()!=QProcess::NotRunning&&action_!="ProgramSlot")process_.kill();
        });
    });
    connect(&process_,&QProcess::readyReadStandardOutput,this,&TitanSlotsWindow::readEvents);
    connect(&process_,&QProcess::readyReadStandardError,this,[this]{
        const auto chunk=process_.readAllStandardError().left(16384);
        if(!chunk.isEmpty()) diagnostics_->appendPlainText(QString::fromUtf8(chunk));
    });
    connect(&process_,QOverload<int,QProcess::ExitStatus>::of(&QProcess::finished),this,[this](int code,QProcess::ExitStatus){complete(code);});
    connect(&process_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){if(error==QProcess::FailedToStart)complete(-1);});
    releasePoll_.setInterval(250);
    connect(&releasePoll_,&QTimer::timeout,this,[this]{pollProgrammerRelease();updateActions();});releasePoll_.start();
    updateActions();
}
TitanSlotsWindow::~TitanSlotsWindow() {
    process_.disconnect(this);
    // Normal app close is blocked by busy(). A forced teardown may stop the
    // Python adapter; its native child has bounded I/O and must finish by itself.
    // Never terminate a retained programmer process directly.
    if(process_.state()!=QProcess::NotRunning)process_.kill();
}
QString TitanSlotsWindow::droppedSource(const QMimeData* data) const {
    if(data->hasFormat(titan::builtinControllerMime)) {
        if(data->hasUrls())return {};
        const auto bytes=data->data(titan::builtinControllerMime);
        if(bytes.size()>64)return {};
        const auto controller=titan::builtinController(QString::fromUtf8(bytes));
        return controller && controller->id.toUtf8()==bytes ? controller->reference() : QString{};
    }
    if(!data->hasUrls()||data->urls().size()!=1||!data->urls().first().isLocalFile())return {};
    const auto path=data->urls().first().toLocalFile();return sourceFile(path)?path:QString{};
}
int TitanSlotsWindow::dropRow(const QPointF& position,bool viewport) const {
    const auto point=viewport?position.toPoint():table_->viewport()->mapFrom(this,position.toPoint());
    return table_->viewport()->rect().contains(point)?table_->rowAt(point.y()):-1;
}
QString TitanSlotsWindow::dropRejection(const QMimeData* data,int row,Qt::DropActions actions) const {
    if(busy()||nativeStatus_.activationPending)return "Wait for the current Titan task to finish before dropping a script.";
    if(!(actions&Qt::CopyAction)||droppedSource(data).isEmpty())return "Drop one custom .gpc file or an embedded controller from Resources.";
    if(row<0||row>=9)return "Drop the script directly onto a memory-slot row.";
    if(!nativeStatus_.connected)return "Connect Titan and refresh slots before dropping a script.";
    if(nativeReadPending_||nativeStatus_.pending)return "Wait for the memory-slot refresh to finish, then drop the script.";
    if(!nativeStatus_.directory||(*nativeStatus_.directory)[row].number!=row+1)
        return "Refresh slots first so Apollo can identify the destination.";
    // The native directory identifies candidates only. The import chain reads
    // fresh storage/translator metadata and a fingerprint before programming.
    return {};
}
void TitanSlotsWindow::finishDropPreview(bool restoreSelection) {
    if(!dragPreview_)return;
    if(restoreSelection&&!busy()) {
        if(dragOriginalRow_>=0)table_->selectRow(dragOriginalRow_);
        else table_->clearSelection();
        slotReadStatus_->setText(dragOriginalStatus_);
    }
    dragPreview_=false;dragOriginalRow_=-1;dragOriginalStatus_.clear();
}
void TitanSlotsWindow::previewDrop(QDropEvent* event,bool viewport) {
    event->ignore();
    const int row=dropRow(event->position(),viewport);
    const auto reason=dropRejection(event->mimeData(),row,event->possibleActions());
    if(!reason.isEmpty()) {
        if(dragPreview_&&!busy()) {
            if(dragOriginalRow_>=0)table_->selectRow(dragOriginalRow_);else table_->clearSelection();
        }
        slotReadStatus_->setText(reason);return;
    }
    if(!dragPreview_) {
        dragOriginalRow_=table_->currentRow();dragOriginalStatus_=slotReadStatus_->text();dragPreview_=true;
    }
    table_->selectRow(row);
    const auto& slot=(*nativeStatus_.directory)[row];
    slotReadStatus_->setText(slot.hasScript?QString("Replace %1 in slot %2 with %3. Release to compile and review; nothing is replaced without confirmation.")
        .arg(QString::fromStdString(slot.title)).arg(row+1).arg(QFileInfo(droppedSource(event->mimeData())).fileName()):
        QString("Release to install %1 in slot %2. Apollo will compile it and recheck that the slot is empty%3.")
        .arg(QFileInfo(droppedSource(event->mimeData())).fileName()).arg(row+1).arg(row>=3?" and microSD storage is available":""));
    event->setDropAction(Qt::CopyAction);event->accept();
}
void TitanSlotsWindow::acceptDrop(QDropEvent* event,bool viewport) {
    const int row=dropRow(event->position(),viewport);
    const auto reason=dropRejection(event->mimeData(),row,event->possibleActions());
    if(!reason.isEmpty()){finishDropPreview(true);slotReadStatus_->setText(reason);event->ignore();return;}
    const auto path=droppedSource(event->mimeData());
    finishDropPreview(false);
    importSource(path,row+1,true);
    event->setDropAction(Qt::CopyAction);event->accept();
}
void TitanSlotsWindow::dragEnterEvent(QDragEnterEvent* event){previewDrop(event,false);}
void TitanSlotsWindow::dragMoveEvent(QDragMoveEvent* event){previewDrop(event,false);}
void TitanSlotsWindow::dragLeaveEvent(QDragLeaveEvent* event){finishDropPreview(true);event->accept();}
void TitanSlotsWindow::dropEvent(QDropEvent* event){acceptDrop(event,false);}
bool TitanSlotsWindow::eventFilter(QObject* object,QEvent* event) {
    if(object==table_->viewport()) {
        if(event->type()==QEvent::DragEnter){previewDrop(static_cast<QDragEnterEvent*>(event),true);return true;}
        if(event->type()==QEvent::DragMove){previewDrop(static_cast<QDragMoveEvent*>(event),true);return true;}
        if(event->type()==QEvent::DragLeave){finishDropPreview(true);event->accept();return true;}
        if(event->type()==QEvent::Drop){
            acceptDrop(static_cast<QDropEvent*>(event),true);
            return true;
        }
    }
    return QWidget::eventFilter(object,event);
}
bool TitanSlotsWindow::requestClose() {
    if(!busy())return true;
    status_->setText("Wait for the current Titan task to finish before closing this panel.");return false;
}
void TitanSlotsWindow::closeEvent(QCloseEvent* event) {
    if(!requestClose()) {event->ignore();return;}
    QWidget::closeEvent(event);
}
QJsonObject TitanSlotsWindow::selectedSlot() const {
    if(!slotsAge_.isValid()||slotsAge_.elapsed()>=60000)return {};
    for(const auto& value:slots_)if(value.toObject().value("number").toInt()==targetSlot_)return value.toObject();
    return {};
}
void TitanSlotsWindow::updateActions() {
    const bool active=busy() || nativeStatus_.activationPending;refresh_->setEnabled(!active&&!nativeReadPending_);choose_->setEnabled(!active);table_->setEnabled(!active);
    sourceLabel_->setVisible(!sourcePath_.isEmpty()); status_->setVisible(!sourcePath_.isEmpty()||active);
    if(!active&&slotsAge_.isValid()&&slotsAge_.elapsed()>=60000) {
        slots_={}; slotsAge_.invalidate();
        if(!nativeStatus_.directory) renderSlots({});
        status_->setText("The programming inspection has expired. Import the source again before programming.");
    }
    showProgrammer_->setEnabled(true);
    program_->setEnabled(!active&&canProgramSelectedSlot());
    program_->setText(QString("Program slot %1…").arg(targetSlot_));
}
void TitanSlotsWindow::renderSlots(const QJsonArray& values) {
    slots_=validSlots(values)?values:QJsonArray{};
    if(!slots_.isEmpty())slotsAge_.start();else slotsAge_.invalidate();
    for(int row=0;row<9;++row){table_->item(row,1)->setText("Unknown");table_->item(row,2)->setText("—");}
    for(const auto& value:slots_) {
        const auto slot=value.toObject();const int row=slot.value("number").toInt()-1;if(row<0||row>=9)continue;
        const auto state=slot.value("status").toString("unknown");
        table_->item(row,1)->setText(state=="empty"?"Empty":state=="occupied"?"Occupied":state=="unavailable"?"Unavailable":"Unknown");
        table_->item(row,2)->setText(slot.value("title").toString("—"));
    }
}
bool TitanSlotsWindow::canProgramSelectedSlot() const {
    if(targetSlot_<1||targetSlot_>9) return false;
    if(nativeStatus_.connected && nativeStatus_.directory && (*nativeStatus_.directory)[targetSlot_-1].hasScript) return false;
    const auto selected=selectedSlot();
    return compiled_&&digest(sourceHash_)&&digest(packageHash_)&&digest(bytecodeHash_)&&digest(compilerHash_)&&selected.value("status").toString()=="empty"
        &&selected.value("hasTranslator").isBool()&&!selected.value("hasTranslator").toBool()&&digest(selected.value("fingerprint").toString());
}
bool TitanSlotsWindow::canReplaceSelectedSlot() const {
    const auto selected=selectedSlot();
    return targetSlot_>=1&&targetSlot_<=9&&compiled_&&digest(sourceHash_)&&digest(packageHash_)&&digest(bytecodeHash_)&&digest(compilerHash_)&&
        selected.value("status").toString()=="occupied"&&!selected.value("title").toString().trimmed().isEmpty()&&
        selected.value("hasTranslator").isBool()&&!selected.value("hasTranslator").toBool()&&digest(selected.value("fingerprint").toString());
}
QString TitanSlotsWindow::preparedTitle() const {
    if(const auto embedded=titan::controllerFromReference(sourcePath_)) {
        return preparedSource_==embedded->reference() && sourceHash_==embedded->sha256() &&
            packageHash_==embedded->sha256() ? embedded->displayTitle() : QString{};
    }
    QFile file(preparedSource_);if(!sourceFile(preparedSource_)||!file.open(QIODevice::ReadOnly))return {};
    static const QRegularExpression metadata(QStringLiteral("^\\s*#pragma\\s+METAINFO\\s*\\(\\s*\"([^\"\\r\\n]+)\"\\s*,\\s*(\\d+)\\s*,\\s*(\\d+)\\s*,"),QRegularExpression::MultilineOption);
    const auto match=metadata.match(QString::fromUtf8(file.readAll()));if(!match.hasMatch())return {};
    bool valid{};const auto minor=match.captured(3).toUInt(&valid);if(!valid)return {};
    return QString("%1 v%2.%3").arg(match.captured(1),match.captured(2)).arg(minor,2,10,QChar('0'));
}
QJsonObject TitanSlotsWindow::replacementToken() const {
    const auto selected=selectedSlot();
    return {{"slot",targetSlot_},{"existingTitle",selected.value("title")},{"fingerprint",selected.value("fingerprint")},
        {"newTitle",preparedTitle()},{"sourcePath",sourcePath_},{"preparedSource",preparedSource_},{"sourceHash",sourceHash_},
        {"packageHash",packageHash_},{"bytecodeHash",bytecodeHash_},{"compilerHash",compilerHash_}};
}
bool TitanSlotsWindow::replacementApproved() const {
    return !replacementApproval_.isEmpty()&&canReplaceSelectedSlot()&&replacementApproval_==replacementToken();
}
bool TitanSlotsWindow::reviewReplacement() {
    replacementApproval_={};
    if(!canReplaceSelectedSlot())return false;
    const auto token=replacementToken();const auto newTitle=token.value("newTitle").toString();
    if(newTitle.isEmpty()){status_->setText("Replacement requires a literal METAINFO name and version in the compiled GPC source. Nothing was programmed.");return false;}
    if(newTitle==token.value("existingTitle").toString()){
        status_->setText(QString("Slot %2 already reports %1. A replacement with the same title and version cannot be verified. Use a new METAINFO version for an edited script. Nothing was replaced.").arg(newTitle).arg(targetSlot_));return false;
    }
    bool accepted=false;
    if(replacementReviewOverride_)accepted=replacementReviewOverride_(token);
    else {
        const auto body=QString("Replace \"%1\" in Titan slot %2 with \"%3\"?\n\nSource: %4\n\nThis removes the current program from this slot. Keep its original script if you want to reinstall it. Apollo records the old metadata; it cannot back up the device's program or saved configuration.")
            .arg(token.value("existingTitle").toString()).arg(targetSlot_).arg(newTitle,QFileInfo(sourcePath_).fileName());
        QMessageBox review(QMessageBox::Question,"Replace Titan script",body,QMessageBox::Cancel,this);review.setObjectName("reviewTitanReplacement");review.setTextFormat(Qt::PlainText);
        auto* replace=review.addButton("Replace script",QMessageBox::DestructiveRole);review.setDefaultButton(QMessageBox::Cancel);review.setEscapeButton(QMessageBox::Cancel);review.exec();accepted=review.clickedButton()==replace;
    }
    if(!accepted){status_->setText("Replacement cancelled. The installed script is unchanged.");return false;}
    if(!canReplaceSelectedSlot()||token!=replacementToken()){
        status_->setText("The target slot or compiled package changed during review. Nothing was programmed; drop the source again for a fresh inspection.");return false;
    }
    replacementApproval_=token;return true;
}
QStringList TitanSlotsWindow::programmingArguments() const {
    QStringList arguments{"-ExpectedSourceHash",sourceHash_,"-ExpectedPackageHash",packageHash_,"-ExpectedBytecodeHash",bytecodeHash_,"-ExpectedCompilerHash",compilerHash_,"-ExpectedSlotFingerprint",selectedSlot().value("fingerprint").toString()};
    if(replacementApproved())arguments<<"-AllowReplace"<<"-ExpectedExistingTitle"<<replacementApproval_.value("existingTitle").toString();
    return arguments;
}
void TitanSlotsWindow::importSource(const QString& path,int slot,bool autoInstallDrop) {
    beginImport(path,slot,autoInstallDrop,false,{});
}
void TitanSlotsWindow::programActiveSource(const QString& path,int slot,const QString& expectedTitle) {
    if(busy())return;
    if(slot<1||slot>9||activeSlot_!=slot||!nativeStatus_.connected||nativeReadPending_||nativeStatus_.activationPending||!nativeStatus_.directory){
        status_->setText("The active Titan slot is not available. Wait for its connection and slot information, then try again.");return;
    }
    const auto& entry=(*nativeStatus_.directory)[slot-1];
    const auto title=entry.hasScript?QString("%1 v%2.%3").arg(QString::fromStdString(entry.title)).arg(entry.majorVersion).arg(entry.minorVersion,2,10,QChar('0')):QString{};
    if(entry.number!=slot||title!=expectedTitle){status_->setText("The active slot changed. Check the updated program button and try again.");return;}
    beginImport(path,slot,true,true,expectedTitle);
}
bool TitanSlotsWindow::programStartupSource(const QString& path,const QString& expectedTitle) {
    if(busy() || (!titan::controllerFromReference(path) && !sourceFile(path)) || !nativeStatus_.connected || nativeReadPending_ ||
       nativeStatus_.activationPending || !nativeStatus_.directory)return false;
    const auto& entry=(*nativeStatus_.directory)[titanStartupSlot-1];
    const auto title=entry.hasScript?QString("%1 v%2.%3").arg(QString::fromStdString(entry.title)).arg(entry.majorVersion).arg(entry.minorVersion,2,10,QChar('0')):QString{};
    if(entry.number!=titanStartupSlot || title!=expectedTitle)return false;
    startupProgramResult_.reset(); startupCancelled_=false;
    beginImport(path,titanStartupSlot,true,true,expectedTitle,true);
    return true;
}
void TitanSlotsWindow::cancelStartupProgram() {
    if(fixedProgramRequest_)startupCancelled_=true;
    // Never terminate an in-flight flash write. Cancellation prevents subsequent
    // stages and automatic activation; its current writer retains the USB lease.
}
QString TitanSlotsWindow::programmingDetail() const { return status_->text(); }
void TitanSlotsWindow::beginImport(const QString& path,int slot,bool automatic,bool activeRequest,const QString& expectedTitle,bool fixedSlot) {
    reloadSlot_=0;
    if(busy()||slot<1||slot>9)return;
    const auto embedded=titan::controllerFromReference(path);
    if(!embedded&&!sourceFile(path)){status_->setText("Choose a custom .gpc source or a bundled controller from Resources.");return;}
    sourcePath_=embedded?embedded->reference():QFileInfo(path).absoluteFilePath();preparedSource_.clear();sourceHash_.clear();packageHash_.clear();bytecodeHash_.clear();compilerHash_.clear();compiled_=false;
    autoInstallDrop_=automatic;replacementApproval_={};
    activeProgramSlot_=activeRequest?slot:0;activeProgramTitle_=expectedTitle;activeProgramInvalidated_=false;
    fixedProgramRequest_=fixedSlot;
    targetSlot_=slot;table_->selectRow(slot-1);sourceLabel_->setText(sourcePath_);diagnostics_->clear();run("Prepare");
    updateActions();
}
void TitanSlotsWindow::refreshSlots(){
    if(busy()||nativeReadPending_) return;
    if(!onReadSlots) { slotReadStatus_->setText("Direct slot reading is unavailable in this window."); return; }
    nativeReadPending_=true; slotReadStatus_->setText("Reading memory slots directly from Titan Two...");
    updateActions(); onReadSlots();
}
void TitanSlotsWindow::setNativeSlotStatus(const titan::NativeSlotStatus& state) {
    // The programmer retains its independent, verified metadata/fingerprints.
    // A native directory is display data and never grants write eligibility.
    if(busy()) return;
    resumeInstalledScript(state);
    if(nativeStatusInitialized_ && state.revision==nativeStatus_.revision &&
       state.connected==nativeStatus_.connected && state.pending==nativeStatus_.pending &&
       state.detail==nativeStatus_.detail) return;
    nativeStatus_=state; nativeStatusInitialized_=true; nativeReadPending_=state.pending;
    slotReadStatus_->setText(!state.activationDetail.isEmpty()?state.activationDetail:state.detail.isEmpty()?"Connect Titan or refresh to read memory slots.":state.detail);
    for(int row=0;row<9;++row) {
        auto* stateItem=table_->item(row,1); auto* titleItem=table_->item(row,2);
        stateItem->setText("Not read"); stateItem->setToolTip({}); titleItem->setText("—"); titleItem->setToolTip({});
        if(!state.connected||!state.directory) continue;
        const auto& entry=(*state.directory)[row];
        stateItem->setText(entry.hasScript?(entry.number==activeSlot_?"Active":"Installed"):"No script");
        if(entry.hasScript) {
            const auto title=QString("%1 v%2.%3").arg(QString::fromStdString(entry.title)).arg(entry.majorVersion)
                .arg(entry.minorVersion,2,10,QChar('0'));
            titleItem->setText(title);
            titleItem->setToolTip(title+"\n"+QString::fromStdString(entry.author));
        } else if(row>=3) {
            stateItem->setToolTip("No script was reported. Slots 4–9 use a microSD card.");
        }
    }
    updateActions();
}
void TitanSlotsWindow::resumeInstalledScript(const titan::NativeSlotStatus& state) {
    if(!reloadSlot_) return;
    if(reloadDeadline_.hasExpired()) {
        reloadSlot_=0;
        status_->setText("Script installed, but automatic activation could not finish. Connect Titan, refresh slots, then double-click the installed script to start it.");
        return;
    }
    // The pre-install directory can remain visible during reconnect. Only a
    // newly received directory may start the verified replacement.
    if(!state.connected || state.pending || !state.directory || !state.receivedNs ||
       state.receivedNs<=reloadAfterReceivedNs_ || !activeSlot_) return;
    if(state.activationPending) {reloadSlot_=0;return;}
    const auto& entry=(*state.directory)[reloadSlot_-1];
    const auto title=QString("%1 v%2.%3").arg(QString::fromStdString(entry.title)).arg(entry.majorVersion)
        .arg(entry.minorVersion,2,10,QChar('0'));
    const int slot=reloadSlot_;
    reloadSlot_=0; // One attempt; reconnecting later must not replay it.
    if(activeSlot_!=slot || !entry.hasScript || title!=reloadTitle_) {
        status_->setText("Script installed. The active slot or its contents changed, so automatic activation was cancelled.");
        return;
    }
    const bool accepted=onActivateSlot && onActivateSlot(slot);
    status_->setText(accepted?QString("Installed %1 in slot %2. Activation requested; see the slot status above.").arg(title).arg(slot):
        QString("Installed %1 in slot %2. Double-click the slot to start it.").arg(title).arg(slot));
}
void TitanSlotsWindow::setActiveSlot(int number) {
    if(number<0||number>9) number=0;
    if(activeSlot_==number) return;
    if(reloadSlot_ && number && number!=reloadSlot_) {
        reloadSlot_=0;
        status_->setText("Script installed. Automatic activation cancelled because you selected another slot.");
    }
    if(activeProgramSlot_&&!fixedProgramRequest_&&!deviceSuspended_&&number!=activeProgramSlot_)activeProgramInvalidated_=true;
    activeSlot_=number;
    for(int row=0;row<9;++row) {
        for(int column=0;column<3;++column) {
            auto font=table_->item(row,column)->font();font.setBold(row+1==number);table_->item(row,column)->setFont(font);
        }
        if(!busy() && nativeStatus_.connected && nativeStatus_.directory && (*nativeStatus_.directory)[row].hasScript)
            table_->item(row,1)->setText(row+1==number?"Active":"Installed");
    }
}
void TitanSlotsWindow::program() {
    if(!program_->isEnabled())return;
    const auto selected=selectedSlot();const auto fingerprint=selected.value("fingerprint").toString();
    const int slot=targetSlot_;
    const auto body=QString("Install %1 into empty Titan slot %2?\n\nApollo will verify the compiled source and target before installation. Monitoring resumes when the importer finishes.")
        .arg(QFileInfo(sourcePath_).fileName()).arg(targetSlot_);
    QMessageBox review(QMessageBox::Question,"Program Titan slot",body,QMessageBox::Cancel,this);
    review.setTextFormat(Qt::PlainText);
    auto* accept=review.addButton("Program slot",QMessageBox::AcceptRole);review.exec();
    updateActions();
    if(review.clickedButton()==accept&&program_->isEnabled()&&slot==targetSlot_&&selectedSlot().value("fingerprint").toString()==fingerprint)run("ProgramSlot");
}
void TitanSlotsWindow::run(const QString& action) {
    if(process_.state()!=QProcess::NotRunning||completionPending_)return;
    if(fixedProgramRequest_ && startupCancelled_) {
        autoInstallDrop_=false;releaseTitan();status_->setText("Script startup cancelled before programming slot 1.");updateActions();return;
    }
    if(activeProgramSlot_ && (activeProgramInvalidated_ || (!fixedProgramRequest_ && !deviceSuspended_ && activeSlot_!=activeProgramSlot_) || targetSlot_!=activeProgramSlot_)) {
        autoInstallDrop_=false;releaseTitan();status_->setText("The active Titan slot changed during preparation. Nothing was programmed; click the updated program button to try again.");updateActions();return;
    }
    if(action=="ProgramSlot"&&!canProgramSelectedSlot()&&!replacementApproved()){
        autoInstallDrop_=false;releaseTitan();status_->setText("The verified target or replacement approval is no longer valid. Nothing was programmed.");updateActions();return;
    }
    const auto embedded=titan::controllerFromReference(sourcePath_);
    const auto programmer=locate("apollo_titan_program.exe");
    if(embedded) {
        const auto toolHash=titan::unredirectedFileHash(programmer);
        if(toolHash.isEmpty() || (!compilerHash_.isEmpty() && compilerHash_!=toolHash)) {
            compiled_=false;autoInstallDrop_=false;releaseTitan();
            status_->setText("The native installer is missing, redirected or changed since review. Nothing was programmed.");updateActions();return;
        }
        compilerHash_=toolHash;
    }
    if(operationOverride_) {
        action_=action;completionReceived_=false;completionPending_=false;suspendTitanFor(action);operationOverride_(action);return;
    }
    const auto helper=locate("titan/import_gpc.py").isEmpty()?locate("tools/titan/import_gpc.py"):locate("titan/import_gpc.py");
    QString python;
    for(const auto& candidate:{"python-runtime/python.exe","python-runtime/Scripts/python.exe",".deps/ApolloPython/Scripts/python.exe"}) {
        python=locate(candidate);if(!python.isEmpty())break;
    }
    if(programmer.isEmpty()||(!embedded&&(helper.isEmpty()||python.isEmpty()))){autoInstallDrop_=false;releaseTitan();status_->setText("Apollo's bundled Titan compiler or Python runtime is missing. Repair the Apollo installation.");updateActions();return;}
    action_=action;standardOutput_.clear();++generation_;completionReceived_=false;completionPending_=false;uncertain_=false;timedOut_=false;programmingStarted_=false;
    completionResult_={};programmers_.clear();showProgrammer_->hide();
    programmerPath_=normalizedPath(programmer);
    const auto directory=dataDirectory_+"/titan-imports/"+QUuid::createUuid().toString(QUuid::WithoutBraces);
    QDir().mkpath(directory);resultPath_=directory+"/result.json";
    QStringList args;
    if(embedded) {
        args={"--result",resultPath_};
        if(action=="Prepare"||action=="Compile")
            args<<"--describe-builtin"<<embedded->id<<"--prepare-action"<<action;
        else if(action=="InspectSlots")args<<"--inspect";
        else args<<"--builtin"<<embedded->id<<"--slot"<<QString::number(targetSlot_)
                 <<"--expected-slot"<<selectedSlot().value("fingerprint").toString()<<"--expected-image"<<bytecodeHash_;
    } else {
        args=QStringList{"-E","-s"}+cv::pythonEntry(helper)+QStringList{"-Action",action,"-ProgrammerPath",programmer,"-ResultPath",resultPath_};
        if(action!="InspectSlots")args<<"-SourcePath"<<(preparedSource_.isEmpty()?sourcePath_:preparedSource_)<<"-Slot"<<QString::number(targetSlot_);
        if(action=="ProgramSlot")args<<programmingArguments();
    }
    suspendTitanFor(action);
    status_->setText(action=="Compile"?"Compiling source with Apollo…":action=="InspectSlots"?"Reading Titan memory slots…":action=="ProgramSlot"?"Verifying and programming the selected slot…":"Preparing source and includes…");
    if(embedded&&(action=="Prepare"||action=="Compile"))status_->setText("Verifying embedded controller bytecode (no source extraction)...");
    process_.setProgram(embedded?programmer:cv::pythonExecutableForModule(helper,python));process_.setArguments(args);process_.start();deadline_.start(120000);updateActions();
}
void TitanSlotsWindow::complete(int code) {
    if(completionReceived_)return;
    completionReceived_=true;completionPending_=true;completionCode_=code;deadline_.stop();readEvents();
    QFile file(resultPath_);QJsonObject result;
    if(file.open(QIODevice::ReadOnly)&&file.size()<=1024*1024)result=QJsonDocument::fromJson(file.readAll()).object();
    if(result.value("action").toString()!=action_||!result.value("success").isBool())result={};
    completionResult_=result;
    const auto pid=result.value("programmerPid").toInteger();
    if(pid>0)trackProgrammer(pid,result.value("programmerPath").toString(),result.value("programmerCreationFileTime").toString());
    uncertain_=result.value("programmingUncertain").toBool() ||
        (action_=="ProgramSlot"&&(result.isEmpty()||(programmingStarted_&&!result.value("programmerReleased").toBool())));
    if(!programmersReleased()) {
        renderSlots({});
        status_->setText(uncertain_?"Programming completion is uncertain. The native programmer still owns the device; monitoring resumes only after it exits.":
            "Waiting for the native Titan programmer to exit before releasing the Titan.");
        showProgrammer_->setVisible(true);updateActions();return;
    }
    finishCompletion();
}
void TitanSlotsWindow::finishCompletion() {
    if(!completionPending_||process_.state()!=QProcess::NotRunning||!programmersReleased())return;
    const auto result=completionResult_;const int code=completionCode_;
    completionPending_=false;showProgrammer_->hide();
    const bool success=!timedOut_&&code==0&&result.value("success").toBool();
    const auto diagnostics=result.value("diagnostics").toString();if(!diagnostics.isEmpty())diagnostics_->setPlainText(diagnostics.left(40000));
    if(uncertain_){autoInstallDrop_=false;releaseTitan();renderSlots({});status_->setText("The programmer has closed. Programming was not verified; refresh the actual slots before another import.");updateActions();return;}
    const auto verification=result.value("slotVerification").toString();
    if(action_=="InspectSlots"||action_=="ProgramSlot")renderSlots({});
    if(success&&(verification=="reported"||verification=="reported-title-after-install"))renderSlots(result.value("slots").toArray());
    if(!success){
        autoInstallDrop_=false;releaseTitan();
        if(!diagnostics.isEmpty())details_->setChecked(true);
        if(action_=="Compile"||action_=="Prepare")compiled_=false;
        if(action_=="InspectSlots"||action_=="ProgramSlot")renderSlots({});
        status_->setText(timedOut_?"The Titan task timed out and its programmer has closed. Refresh before trying again.":
            result.value("message").toString("The Titan task did not complete. Check the diagnostics."));updateActions();return;
    }
    const auto embedded=titan::controllerFromReference(sourcePath_);
    const auto embeddedReceiptValid=[&] {
        if(!embedded || result.value("compilerHash").toString()!=compilerHash_)return false;
        const auto fields=embedded->receipt(action_);
        for(auto it=fields.begin();it!=fields.end();++it)if(result.value(it.key())!=it.value())return false;
        return !result.contains("bytecodePath");
    };
    if(action_=="Prepare") {
        preparedSource_=result.value("preparedSourcePath").toString();sourceHash_=result.value("sourceHash").toString();packageHash_=result.value("packageHash").toString();
        const auto preparedRoot=normalizedPath(QDir(QFileInfo(resultPath_).absolutePath()).filePath("prepared"))+"/";
        if(embedded ? !embeddedReceiptValid() : (!sourceFile(preparedSource_)||!normalizedPath(preparedSource_).startsWith(preparedRoot)||!digest(sourceHash_)||!digest(packageHash_))){
            preparedSource_.clear();sourceHash_.clear();packageHash_.clear();autoInstallDrop_=false;releaseTitan();
            status_->setText("Source preparation did not return a verified package.");updateActions();return;
        }
        run("Compile");return;
    }
    if(action_=="Compile") {
        const auto hash=result.value("bytecodeHash").toString();
        const auto compilerHash=result.value("compilerHash").toString();
        const auto bytecodePath=result.value("bytecodePath").toString();QFile bytecode(bytecodePath);
        const QFileInfo source(preparedSource_),artifact(bytecodePath);
        const auto compiledRoot=normalizedPath(source.absolutePath()+"/compiled")+"/";
        compiled_=embedded ? embeddedReceiptValid() : result.value("compileConfirmed").toBool()&&digest(hash)&&digest(compilerHash)&&result.value("sourceHash").toString()==sourceHash_&&
            result.value("packageHash").toString()==packageHash_&&artifact.isFile()&&!artifact.isSymLink()&&
            normalizedPath(artifact.canonicalFilePath()).startsWith(compiledRoot)&&artifact.fileName().compare(source.completeBaseName()+".gbc",Qt::CaseInsensitive)==0&&
            bytecode.open(QIODevice::ReadOnly)&&bytecode.size()>0&&bytecode.size()<=1024*1024&&
            QString::fromLatin1(QCryptographicHash::hash(bytecode.readAll(),QCryptographicHash::Sha256).toHex())==hash;
        bytecodeHash_=compiled_?hash:QString{};
        compilerHash_=compiled_?compilerHash:QString{};
        if(!compiled_) {
            autoInstallDrop_=false;releaseTitan();status_->setText("Compilation could not be verified against the reviewed source and package.");updateActions();return;
        }
        if(autoInstallDrop_||selectedSlot().isEmpty()) {
            status_->setText("Compilation passed. Reading the actual target slot...");run("InspectSlots");return;
        }
        releaseTitan();status_->setText("Compilation passed. Select an empty slot and review it before programming.");
    } else if(action_=="InspectSlots"&&autoInstallDrop_) {
        if(activeProgramSlot_) {
            const auto selected=selectedSlot();
            const auto expectedState=activeProgramTitle_.isEmpty()?QStringLiteral("empty"):QStringLiteral("occupied");
            if(activeProgramInvalidated_||targetSlot_!=activeProgramSlot_||selected.value("status").toString()!=expectedState||
               (expectedState=="occupied"&&selected.value("title").toString()!=activeProgramTitle_)) {
                autoInstallDrop_=false;releaseTitan();status_->setText("The active slot or its installed script changed since the click. Nothing was programmed; check the slot and try again.");updateActions();return;
            }
            if(expectedState=="occupied"&&canReplaceSelectedSlot()) {
                const auto title=preparedTitle();
                if(title.isEmpty()||title==activeProgramTitle_) {
                    autoInstallDrop_=false;releaseTitan();status_->setText(title.isEmpty()?"A literal METAINFO name and version is required to verify this script.":"This slot already reports the same script and version. Nothing was changed; edited scripts need a new METAINFO version to verify replacement.");updateActions();return;
                }
                // The active-slot action or Start vision's fixed slot-3 request
                // authorizes this replacement after its old contents are checked.
                replacementApproval_=replacementToken();
                status_->setText(QString("Programming the requested slot %1...").arg(targetSlot_));run("ProgramSlot");return;
            }
        }
        if(canProgramSelectedSlot()) {
            // A targeted table drop is installation intent. Keep native PROG
            // suspended across the fresh inspection and programming stages.
            status_->setText(QString("Verified empty slot %1. Installing the dropped script...").arg(targetSlot_));run("ProgramSlot");return;
        }
        if(canReplaceSelectedSlot()) {
            if(reviewReplacement()) {status_->setText(QString("Replacing the reviewed script in slot %1...").arg(targetSlot_));run("ProgramSlot");return;}
            autoInstallDrop_=false;releaseTitan();updateActions();return;
        }
        const auto state=selectedSlot().value("status").toString();autoInstallDrop_=false;releaseTitan();
        status_->setText(state=="occupied"?"The occupied slot contains a translator or unverified metadata. This content is not supported by the native installer. Nothing was replaced.":
            state=="unavailable"?"The selected slot is unavailable. Direct programming currently supports internal slots 1–3. Nothing was programmed.":
            "The target slot could not be verified as empty. Refresh the slots before trying the drop again. Nothing was programmed.");
    } else {
        const auto installed=selectedSlot();
        const auto title=preparedTitle();
        const bool verified=action_=="ProgramSlot" && verification=="reported-title-after-install" &&
            !title.isEmpty() && installed.value("status").toString()=="occupied" && installed.value("title").toString()==title;
        if(fixedProgramRequest_)startupProgramResult_=verified && !startupCancelled_;
        const bool reload=!fixedProgramRequest_ && action_=="ProgramSlot" && verification=="reported-title-after-install" &&
            targetSlot_==activeSlot_ && !activeProgramInvalidated_ && !title.isEmpty() &&
            installed.value("status").toString()=="occupied" && installed.value("title").toString()==title;
        if(reload) {
            reloadSlot_=targetSlot_;reloadTitle_=title;
            reloadAfterReceivedNs_=nativeStatus_.receivedNs;reloadDeadline_.setRemainingTime(8000);
        }
        autoInstallDrop_=false;releaseTitan();
        status_->setText(result.value("message").toString(action_=="InspectSlots"?"Titan slots refreshed.":"Programming completed; inspect the device result before activation."));
        if(reload)status_->setText(QString("Installed %1. Reconnecting Titan to start it in slot %2...").arg(title).arg(reloadSlot_));
    }
    updateActions();
}
void TitanSlotsWindow::releaseTitan() {
    if(fixedProgramRequest_ && !startupProgramResult_.has_value())startupProgramResult_=false;
    fixedProgramRequest_=false;
    replacementApproval_={};
    activeProgramSlot_=0;activeProgramTitle_.clear();activeProgramInvalidated_=false;
    // Called only after all programmer processes for the finished stage exited.
    // A drop chain intentionally retains this lease between Inspect and Program.
    if(deviceSuspended_){deviceSuspended_=false;if(onResumeTitan)onResumeTitan();}
}
void TitanSlotsWindow::suspendTitanFor(const QString& action) {
    if((action=="InspectSlots"||action=="ProgramSlot")&&!deviceSuspended_) {
        deviceSuspended_=true;if(onSuspendTitan)onSuspendTitan();
    }
}
void TitanSlotsWindow::readEvents() {
    while(process_.bytesAvailable()) {
        standardOutput_+=process_.read(65536);
        if(standardOutput_.size()>65536)standardOutput_=standardOutput_.right(65536);
        int end;
        while((end=standardOutput_.indexOf('\n'))>=0) {
            const auto record=QJsonDocument::fromJson(standardOutput_.left(end)).object();standardOutput_.remove(0,end+1);
            if(record.value("event").toString()=="host_started")
                trackProgrammer(record.value("processId").toInteger(),record.value("processPath").toString(),record.value("creationFileTime").toString());
            if(record.value("event").toString()=="programming_started")programmingStarted_=true;
            const auto message=record.value("message").toString();
            if(!message.isEmpty()&&!completionPending_)status_->setText(message.left(1200));
        }
    }
}
bool TitanSlotsWindow::trackProgrammer(qint64 pid,const QString& path,const QString& creation) {
    bool valid{};const auto expectedCreation=creation.toULongLong(&valid);
    if(pid<=0||pid>0xffffffffLL||!valid||!expectedCreation||path.isEmpty()||normalizedPath(path)!=programmerPath_)return false;
    for(const auto& programmer:programmers_)if(programmer->pid==pid&&programmer->created==expectedCreation)return true;
#ifdef _WIN32
    HANDLE handle=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,static_cast<DWORD>(pid));
    if(!handle)return false;
    if(processPath(handle)!=programmerPath_||creationTime(handle)!=expectedCreation){CloseHandle(handle);return false;}
    auto programmer=std::make_unique<ProgrammerProcess>();programmer->pid=pid;programmer->path=programmerPath_;
    programmer->created=expectedCreation;programmer->handle=handle;programmers_.push_back(std::move(programmer));return true;
#else
    return false;
#endif
}
bool TitanSlotsWindow::programmersReleased() const {
    for(const auto& programmer:programmers_)if(programmer->alive())return false;
    if(programmerPath_.isEmpty()||action_=="Prepare")return true;
#ifdef _WIN32
    // Covers helper failure before host_started/final JSON was delivered. A
    // retained handle is used for all window actions; this scan only blocks.
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE)return false;
    PROCESSENTRY32W entry{};entry.dwSize=sizeof(entry);bool released=true;
    if(!Process32FirstW(snapshot,&entry)){CloseHandle(snapshot);return false;}
    do {
        if(QString::fromWCharArray(entry.szExeFile).compare("apollo_titan_program.exe",Qt::CaseInsensitive)!=0)continue;
        HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,entry.th32ProcessID);
        if(!process){if(GetLastError()!=ERROR_INVALID_PARAMETER)released=false;continue;}
        const auto path=processPath(process);CloseHandle(process);
        if(path.isEmpty()||path==programmerPath_){released=false;break;}
    }while(Process32NextW(snapshot,&entry));
    CloseHandle(snapshot);return released;
#else
    return programmers_.empty();
#endif
}
void TitanSlotsWindow::pollProgrammerRelease() {
    if(completionPending_&&process_.state()==QProcess::NotRunning&&programmersReleased())finishCompletion();
}
void TitanSlotsWindow::showProgrammer() {
    details_->setChecked(true);
}
void TitanSlotsWindow::requestProgrammerClose() {
    // Native operations own bounded deadlines. Never terminate a USB writer.
}
}
