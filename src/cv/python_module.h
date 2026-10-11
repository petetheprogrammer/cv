#pragma once
#include <QDir>
#include <QFileInfo>
#include <QStringList>

namespace apollo::cv {
inline QString pythonModulePath(const QString& path) {
    if(path.isEmpty())return {};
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
    const QFileInfo file(path);const auto suffix=file.suffix().toLower();
    return file.isFile()&&(suffix=="py"||suffix=="pyd");
}
inline QStringList pythonEntry(const QString& path) {
    if(QFileInfo(path).suffix().compare("pyd",Qt::CaseInsensitive)!=0)return {path};
    // The path is an argv value, never interpolated as Python source. Imports
    // resolve only from the explicitly selected module directory and runtime.
    return {"-c","import sys, pathlib, importlib.util; p=pathlib.Path(sys.argv.pop(1)); sys.path.insert(0,str(p.parent)); s=importlib.util.spec_from_file_location(p.stem,p); m=importlib.util.module_from_spec(s); sys.modules[s.name]=m; s.loader.exec_module(m); sys.exit(m.main())",path};
}
}
