"""Verify Windows PowerShell's actual HTTP error shape against an inert loopback server."""
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
import unittest

ROOT = Path(__file__).resolve().parents[2]


@unittest.skipUnless(os.name == 'nt', 'Installed agents use Windows PowerShell')
class ReportingHttp(unittest.TestCase):
    def test_real_422_capacity_is_distinguished_from_permission_and_validation_errors(self):
        requests = []

        class Handler(BaseHTTPRequestHandler):
            def do_POST(self):
                self.rfile.read(int(self.headers['Content-Length']))
                requests.append(self.path)
                status = 403 if self.path == '/denied' else 422
                message = ('This deployment has reached the maximum number of statuses.'
                           if self.path != '/invalid' else 'description is too long')
                body = json.dumps({'message': 'Validation Failed', 'errors': [
                    {'resource': 'DeploymentStatus', 'code': 'custom', 'message': message}]}).encode()
                self.send_response(status)
                self.send_header('Content-Type', 'application/json')
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, *_):
                pass

        server = HTTPServer(('127.0.0.1', 0), Handler)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        common = str(ROOT / 'server/scripts/deployment/HostOperations.Common.ps1').replace("'", "''")
        script = r'''
. '__COMMON__'
# Override only the destination; the real Windows cmdlet handles each HTTP error.
function Invoke-RestMethod {
    [CmdletBinding()]param($Method,$Uri,$Headers,$Body,$ContentType,$MaximumRedirection,$TimeoutSec,$UserAgent)
    $PSBoundParameters['Uri']='http://127.0.0.1:__PORT__/'+$script:case
    Microsoft.PowerShell.Utility\Invoke-RestMethod @PSBoundParameters
}
foreach ($case in @('capacity','denied','invalid')) {
    $script:case=$case; $caught=$false; $capacity=$false
    try { $null=Invoke-HostWriteApi 'fixture/inert' 'deployments/10/statuses' 'inert-test-value' @{} }
    catch { $caught=$true; $capacity=$_.Exception.Message -ceq 'AUTO_REPORT_CAPACITY' }
    if (!$caught -or $capacity -ne ($case -eq 'capacity')) { throw 'Unexpected HTTP error classification.' }
}
Write-Output 'loopback capacity classification passed'
'''.replace('__COMMON__', common).replace('__PORT__', str(server.server_port))
        try:
            with tempfile.TemporaryDirectory(prefix='apollo-report-http-') as folder:
                path = Path(folder) / 'check.ps1'
                path.write_text(script, encoding='utf-8')
                result = subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy',
                                         'Bypass', '-File', str(path)], capture_output=True, text=True, timeout=30,
                                        creationflags=subprocess.CREATE_NO_WINDOW)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn('loopback capacity classification passed', result.stdout)
            self.assertEqual(requests, ['/capacity', '/denied', '/invalid'])
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=3)


if __name__ == '__main__':
    unittest.main()
