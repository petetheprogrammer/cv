"""Exercise the real Qt runtime packaging/launch boundary in an isolated folder."""
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('contract_local_plan', ROOT/'tools/local_verification.py')
local = importlib.util.module_from_spec(spec)
spec.loader.exec_module(local)


@unittest.skipUnless(os.name == 'nt', 'Windows Qt contract runtime packaging')
class ContractRunnerPackagingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory(prefix='ap-contract-')
        cls.addClassCleanup(cls.temp.cleanup)
        cls.root = Path(cls.temp.name)
        cls.qt = ROOT/'.deps/Qt'
        cls.qtbin = cls.qt/'6.11.3/mingw_64/bin'
        cls.compiler = cls.qt/'Tools/mingw1310_64/bin/g++.exe'
        cls.shell = Path(r'C:\ApolloCI\pwsh\pwsh.exe')
        if not cls.shell.is_file():
            cls.shell = Path(os.environ['SystemRoot'])/'System32/WindowsPowerShell/v1.0/powershell.exe'
        cls.fixture = cls.root/'fixture.exe'
        source = cls.root/'fixture.cpp'
        source.write_text('''#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <cstdio>
int main(int argc,char** argv){
 QCoreApplication app(argc,argv);
 if(app.arguments().size()!=3 || app.arguments()[1]!="--contract")return 2;
 QFile file(app.arguments()[2]);if(!file.open(QIODevice::ReadOnly))return 3;
 if(!QJsonDocument::fromJson(file.readAll()).isObject())return 4;
 std::printf("fixture launched: %s\\n",qPrintable(QFileInfo(app.applicationFilePath()).baseName()));return 0;
}
''', encoding='utf-8')
        env = dict(os.environ, PATH=str(cls.compiler.parent)+';'+str(cls.qtbin)+';'+os.environ.get('PATH', ''))
        built = subprocess.run([str(cls.compiler),'-std=c++20','-O0',str(source),'-I'+str(cls.qt/'6.11.3/mingw_64/include'),
                                '-I'+str(cls.qt/'6.11.3/mingw_64/include/QtCore'),'-L'+str(cls.qt/'6.11.3/mingw_64/lib'),
                                '-lQt6Core','-o',str(cls.fixture)],env=env,capture_output=True,text=True,timeout=60,
                               creationflags=subprocess.CREATE_NO_WINDOW)
        if built.returncode:
            raise AssertionError(built.stdout+built.stderr)

    def setUp(self):
        self.case = Path(tempfile.mkdtemp(prefix='case-', dir=self.root))
        self.build = self.case/'build';self.build.mkdir()
        for name in ('licensing_tests.exe','model_delivery_tests.exe'):
            (self.build/name).write_bytes(self.fixture.read_bytes())
        self.output = self.case/'artifacts/contract-runner'
        self.contracts = self.case/'artifacts/verification/native-signin'
        self.contracts.mkdir(parents=True)
        for name in ('lease-contract.json','menu-contract.json','model-contract.json'):
            (self.contracts/name).write_text('{}', encoding='utf-8')
        # A packaged runner must carry its own Qt DLLs; no developer Qt/compiler
        # folder is available through PATH during packaging or contract launch.
        system = Path(os.environ['SystemRoot'])
        self.env = dict(os.environ, PATH=str(system/'System32')+';'+str(system))

    def package(self):
        return subprocess.run([str(self.shell),'-NoProfile','-ExecutionPolicy','Bypass','-File',str(ROOT/'tools/package-contract-runner.ps1'),
                               '-BuildRoot',str(self.build),'-OutputDirectory',str(self.output),'-QtRoot',str(self.qt)],
                              cwd=self.case,env=self.env,capture_output=True,text=True,timeout=60,creationflags=subprocess.CREATE_NO_WINDOW)

    def contracts_stage(self):
        stage = next(s for s in local.plan(ROOT) if s['name']=='Verify real backend leases and menu permissions in the C++ client')
        script = self.case/'contracts.ps1'
        script.write_text("$ErrorActionPreference='Stop'\n"+stage['command'],encoding='utf-8')
        return subprocess.run([str(self.shell),'-NoProfile','-ExecutionPolicy','Bypass','-File',str(script)],cwd=self.case,env=self.env,
                              capture_output=True,text=True,timeout=30,creationflags=subprocess.CREATE_NO_WINDOW)

    def test_both_packaged_testers_launch_without_developer_dll_paths(self):
        packaged = self.package();self.assertEqual(packaged.returncode,0,packaged.stdout+packaged.stderr)
        for name in ('licensing_tests.exe','model_delivery_tests.exe','Qt6Core.dll'):
            self.assertTrue((self.output/name).is_file(),name)
        result = self.contracts_stage();self.assertEqual(result.returncode,0,result.stdout+result.stderr)
        self.assertIn('fixture launched: licensing_tests',result.stdout)
        self.assertIn('fixture launched: model_delivery_tests',result.stdout)

    def test_missing_model_tester_stops_before_creating_package(self):
        (self.build/'model_delivery_tests.exe').unlink()
        result = self.package();self.assertNotEqual(result.returncode,0)
        self.assertIn('model_delivery_tests.exe',result.stderr)
        self.assertFalse(self.output.exists())

    def test_missing_model_contract_is_reported_before_any_tester_launch(self):
        packaged = self.package();self.assertEqual(packaged.returncode,0,packaged.stdout+packaged.stderr)
        (self.contracts/'model-contract.json').unlink()
        result = self.contracts_stage();self.assertNotEqual(result.returncode,0)
        self.assertIn('Missing backend contract: model-contract.json',result.stderr)
        self.assertNotIn('fixture launched:',result.stdout)
