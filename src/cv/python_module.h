#pragma once
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QStringList>

namespace apollo::cv {
struct EmbeddedPythonModule { QString path, executable, entry; };
inline EmbeddedPythonModule embeddedPythonModule(const QString& path) {
    if(path.isEmpty())return {};
    const QFileInfo source(path);
    const auto suffix=source.suffix().toLower();
    if(suffix!="py" && suffix!="pyd")return {};
    const auto logical=source.dir().absoluteFilePath(source.completeBaseName().replace('-','_')+".py");
    QDir root=source.absoluteDir();
    for(int depth=0;depth<4;++depth) {
        QFile index(root.filePath("compiled-python.json"));
        if(index.exists()) {
            if(!index.open(QIODevice::ReadOnly)||index.size()>65536)return {};
            const auto manifest=QJsonDocument::fromJson(index.readAll()).object();
            if(manifest.value("schema").toInt()!=2 || manifest.value("executable").toObject().value("file").toString()!="python-runtime/apollo_python.exe")return {};
            const auto executable=root.filePath("python-runtime/apollo_python.exe");
            if(!QFileInfo(executable).isFile())return {};
            const auto relative=root.relativeFilePath(logical);
            if(relative.startsWith("../"))return {};
            for(const auto& record:manifest.value("modules").toArray())
                if(record.toObject().value("file").toString()==relative)return {logical,executable,relative};
            return {};
        }
        const auto parent=QDir::cleanPath(root.absoluteFilePath(".."));
        if(parent==root.absolutePath())break;
        root=QDir(parent);
    }
    return {};
}
inline QString pythonModulePath(const QString& path) {
    if(path.isEmpty())return {};
    if(const auto embedded=embeddedPythonModule(path);!embedded.path.isEmpty())return embedded.path;
    const QFileInfo source(path);
    if(source.isFile())return source.absoluteFilePath();
    if(source.suffix().compare("py",Qt::CaseInsensitive)!=0)return {};
    const auto binary=source.dir().filePath(source.completeBaseName().replace('-','_')+".pyd");
    return QFileInfo(binary).isFile()?QFileInfo(binary).absoluteFilePath():QString{};
}
inline QString pythonSourceName(const QString& path) {
    const QFileInfo file(path);
    return file.suffix().compare("pyd",Qt::CaseInsensitive)==0?file.completeBaseName()+".py":file.fileName();
}
inline bool pythonModuleFile(const QString& path) {
    if(!embeddedPythonModule(path).path.isEmpty())return true;
    const QFileInfo file(path);const auto suffix=file.suffix().toLower();
    return file.isFile()&&(suffix=="py"||suffix=="pyd");
}
inline QStringList pythonEntry(const QString& path) {
    if(const auto embedded=embeddedPythonModule(path);!embedded.path.isEmpty())return {"--apollo-module",embedded.entry};
    if(QFileInfo(path).suffix().compare("pyd",Qt::CaseInsensitive)!=0)return {path};
    // The path is an argv value, never interpolated as Python source. Imports
    // resolve only from the explicitly selected module directory and runtime.
    return {"-c","import sys, pathlib, importlib.util; p=pathlib.Path(sys.argv.pop(1)); sys.path.insert(0,str(p.parent)); s=importlib.util.spec_from_file_location(p.stem,p); m=importlib.util.module_from_spec(s); sys.modules[s.name]=m; s.loader.exec_module(m); sys.exit(m.main())",path};
}
inline QString pythonExecutableForModule(const QString& path,const QString& fallback) {
    const auto embedded=embeddedPythonModule(path);
    return embedded.executable.isEmpty()?fallback:embedded.executable;
}
}
