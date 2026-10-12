"""Isolated UI acceptance. Requires playwright==1.63.0 and its Chromium shell.

No GitHub connection, host service, or user credential is used.
"""
import argparse
from copy import deepcopy
import importlib.util
import json
from pathlib import Path
import tempfile
import threading

from playwright.sync_api import sync_playwright, expect

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('control_room',ROOT/'tools/control-room/server.py')
room = importlib.util.module_from_spec(spec);spec.loader.exec_module(room)


def run(run_id, title, branch, state, conclusion=None, deploy=False):
    return dict(id=run_id,name='Backend deployment controls' if deploy else 'Apollo verification',display_title=title,
                message=title,head_sha='a'*40,head_branch=branch,event='workflow_dispatch' if deploy else 'push' if branch=='main' else 'pull_request',
                status=state,conclusion=conclusion,created_at=room.utc_now(),updated_at=room.utc_now(),run_started_at=room.utc_now(),
                run_number=52,run_attempt=1,path='.github/workflows/backend-deployment.yml' if deploy else '.github/workflows/verify.yml',
                url=room.GITHUB+f'/actions/runs/{run_id}')


class Fixture(room.Dashboard):
    offline=False
    failed=False
    missing_log=False
    top_id=53
    title='Require Update or Exit before Apollo startup'
    live_host=None
    desktop_host=None

    def wrap(self, value):
        return dict(data=value,observedAt=room.utc_now(),error='GitHub is temporarily unavailable.' if self.offline else None,stale=self.offline)

    def runs(self):
        return [run(self.top_id,self.title,'feat/startup-update-gate','completed' if self.failed else 'in_progress','failure' if self.failed else None),run(52,'Backend deploy · off-hours window','main','completed','success',True),
                run(51,'Preserve Windows deployment paths','main','completed','success')]

    def overview(self):
        runs=self.runs()
        return dict(repository=room.REPOSITORY,activity=self.wrap(runs),main=self.wrap('a'*40),mainRuns=self.wrap([runs[2]]),
                    deployments=self.wrap([runs[1]]),health=self.wrap(dict(online=True,milliseconds=83)),host=self.host_status(),
                    hostReport=self.wrap(self.live_host),desktopReport=self.wrap(self.desktop_host),serverTime=room.utc_now())

    def details(self, run_id):
        selected=next(r for r in self.runs() if r['id']==run_id)
        steps=[dict(number=i+1,name=name,status='completed' if i<3 else 'in_progress' if i==3 else 'queued',
                    conclusion='success' if i<3 else None,started_at=room.utc_now() if i<4 else None,completed_at=room.utc_now() if i<3 else None)
               for i,name in enumerate(['Set up job','Install pinned build tools and Qt','Python regression suite','C++ build and complete CTest suite','Real isolated Windows update and restart','Package desktop'])]
        jobs=[dict(id=100,name='Backend and PostgreSQL migrations',status='completed',conclusion='success',steps=[],started_at=None,completed_at=None,url=selected['url']+'/job/100'),
              dict(id=101,name='Windows desktop and Python',status='in_progress',conclusion=None,steps=steps,started_at=room.utc_now(),completed_at=None,url=selected['url']+'/job/101'),
              dict(id=102,name='Release gate',status='queued',conclusion=None,steps=[],started_at=None,completed_at=None,url=selected['url']+'/job/102')]
        if self.failed and run_id==self.top_id:
            failed_steps=[dict(number=5,name='Test sign-in, licensing, account security and database behavior',status='completed',conclusion='failure')]
            log='''  Failed Apollo.Server.Tests.NativeBrowserTests.Chromium_form_submission_reaches_native_callback_and_exchanges_real_code(flow: "policy") [30 s]
  Error Message:
   System.TimeoutException : Timeout 30000ms exceeded.
   at NativeBrowserTests.cs:line 275
   <img src=x onerror="window.injected=true">
Failed! - Failed: 1, Passed: 181, Skipped: 1, Total: 183, Duration: 41 s'''
            failure=dict(data=None,error='The failed job log is not available. Open the job on GitHub.',stale=True) if self.missing_log else self.wrap(room.explain_failure(log,failed_steps))
            jobs[0].update(conclusion='failure',steps=failed_steps,failure=failure)
            for job in jobs[1:]:job.update(status='completed',conclusion='skipped',steps=[])
        request=dict(schema=1,action='deploy',approvalRun='52',commit='a'*40,verificationRun='51',timing='window',notBefore='',windowStart='02:00',windowEnd='03:00',timeZone='Eastern Standard Time',days=['Monday','Tuesday'])
        return self.wrap(dict(run=selected,jobs=jobs,request=self.wrap(request) if run_id==52 else None))


def main():
    parser=argparse.ArgumentParser();parser.add_argument('--output',type=Path,required=True);args=parser.parse_args();args.output.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory() as home:
        fixture=Fixture(home,object());server=room.make_server(home,dashboard=fixture)
        worker=threading.Thread(target=server.serve_forever,daemon=True);worker.start()
        try:
            with sync_playwright() as playwright:
                browser=playwright.chromium.launch(headless=True,args=['--disable-gpu'])
                context=browser.new_context(viewport={'width':1440,'height':1150},device_scale_factor=1)
                # Check copying without modifying the user's real clipboard.
                context.add_init_script("Object.defineProperty(navigator, 'clipboard', {value: {writeText: async text => {window.copiedReport=text;}}});")
                page=context.new_page();errors=[];page.on('pageerror',lambda error:errors.append(str(error)))
                page.goto(f'http://127.0.0.1:{server.server_port}/#session={server.secret}')
                expect(page.locator('#main-title')).to_have_text('aaaaaaa')
                expect(page.locator('#connection')).to_have_text('● Live')
                expect(page.locator('#run-detail')).to_contain_text('C++ build and complete CTest suite')
                expect(page.locator('#run-detail')).to_contain_text('3 / 6 reported steps finished')
                expect(page.locator('#host-status')).to_contain_text('Installed version unconfirmed')
                assert 'session=' not in page.url
                page.screenshot(path=str(args.output/'overview.png'),full_page=True)
                fixture.top_id=54
                page.get_by_role('button',name='↻ Refresh').click()
                expect(page.get_by_role('link',name='Open run & live logs ↗')).to_have_attribute('href',room.GITHUB+'/actions/runs/54')
                page.get_by_role('button',name='Pull requests',exact=True).click()
                expect(page.locator('.run-item')).to_have_count(1)
                page.get_by_role('button',name='Deployments',exact=True).click()
                expect(page.locator('#run-detail')).to_contain_text('Installation is confirmed separately by the host receipt')
                expect(page.locator('#run-detail')).to_contain_text('02:00–03:00')
                page.get_by_role('button',name='How to get it').click();expect(page.locator('#help')).to_be_visible()
                page.get_by_role('button',name='Close',exact=True).click()
                snapshot=dict(schema=1,paused=False,lastRun=52,lastPoll=room.utc_now(),lastStatus='Deployed; health verified.',lastFailure=None,pending=None,
                              installed=dict(status='deployed',commit='a'*40,approvalRun='52',deployedAt=room.utc_now(),backup='private-host-path'),secret='never-saved')
                page.locator('#receipt-file').set_input_files({'name':'receipt.json','mimeType':'application/json','buffer':json.dumps(snapshot).encode()})
                expect(page.locator('#host-status')).to_contain_text('Imported snapshot')
                expect(page.locator('#host-status')).to_contain_text('Installed aaaaaaa')
                assert 'private-host-path' not in (Path(home)/'host-status.json').read_text()
                fixture.offline=True
                page.get_by_role('button',name='↻ Refresh').click()
                expect(page.locator('#connection')).to_have_text('Reconnecting')
                expect(page.locator('#run-detail')).to_contain_text('Connection interrupted')
                expect(page.locator('#health-title')).to_have_text('Unconfirmed')
                fixture.offline=False;fixture.title='<img src=x onerror="window.injected=true">'
                page.get_by_role('button',name='All',exact=True).click()
                page.get_by_role('button',name='↻ Refresh').click()
                expect(page.locator('#run-detail')).to_contain_text(fixture.title)
                assert page.locator('#run-detail img').count()==0
                assert page.evaluate('window.injected') is None
                fixture.title='Require Update or Exit before Apollo startup'
                page.get_by_role('button',name='↻ Refresh').click()
                expect(page.locator('#run-detail')).to_contain_text(fixture.title)
                page.set_viewport_size({'width':390,'height':844})
                assert page.evaluate('document.documentElement.scrollWidth <= innerWidth+1')
                page.screenshot(path=str(args.output/'mobile.png'),full_page=True)
                fixture.failed=True
                page.get_by_role('button',name='↻ Refresh').click()
                panel=page.locator('.failure-summary')
                expect(panel).to_contain_text('A browser sign-in check timed out')
                expect(panel).to_contain_text('consent-policy scenario')
                expect(panel).to_contain_text('1 failed · 181 passed · 1 skipped (183 tests)')
                expect(panel).to_contain_text('Keep this commit out of deployment')
                expect(page.get_by_role('link',name='Open failed step ↗')).to_have_attribute('href',room.GITHUB+'/actions/runs/54/job/100#step:5:1')
                page.get_by_role('button',name='Copy failure report').click()
                expect(page.get_by_role('button',name='Report copied')).to_be_visible()
                report=page.evaluate('window.copiedReport')
                for expected in ('actions/runs/54','Commit: '+'a'*40,'Attempt: 1','flow: "policy"','Timeout 30000ms','NativeBrowserTests.cs:line 275'):
                    assert expected in report,expected
                page.get_by_text('Technical error and source location',exact=True).click()
                expect(panel.locator('pre')).to_contain_text('NativeBrowserTests.cs:line 275')
                assert panel.locator('img').count()==0
                assert page.evaluate('window.injected') is None
                assert page.evaluate('document.documentElement.scrollWidth <= innerWidth+1')
                page.screenshot(path=str(args.output/'failure-mobile.png'),full_page=True)
                page.set_viewport_size({'width':1440,'height':1150})
                page.screenshot(path=str(args.output/'failure.png'),full_page=True)
                page.locator('.job').nth(1).locator('summary').click()
                expect(page.locator('.job').nth(1)).to_contain_text('Skipped: this job did not run')
                page.evaluate("() => { navigator.clipboard.writeText=async()=>{throw new Error('unavailable')}; }")
                page.get_by_role('button',name='Report copied').click()
                expect(page.get_by_role('textbox',name='Failure report to copy')).to_have_value(report)
                fixture.missing_log=True
                page.get_by_role('button',name='↻ Refresh').click()
                expect(panel).to_contain_text('The failed job log is not available')
                expect(panel.get_by_role('link',name='Open failed step ↗')).to_be_visible()
                # Exercise the real preview/ticket/dispatch UI against a fake GitHub.
                fake_spec=importlib.util.spec_from_file_location('host_fixture',ROOT/'tests/unit/host_operations_tests.py')
                fake=importlib.util.module_from_spec(fake_spec);fake_spec.loader.exec_module(fake)
                github=fake.GitHub()
                fixture.operations=room._operations.HostOperations(github,room.REPOSITORY,room.DashboardError)
                fixture.live_host=fixture.operations.report()
                fixture.offline=False
                page.locator('#refresh').click()
                assert page.evaluate("easternInstant('2030-07-01T02:00')")=='2030-07-01T06:00:00Z'
                assert page.evaluate("easternInstant('2030-12-01T02:00')")=='2030-12-01T07:00:00Z'
                assert page.evaluate("(()=>{try{easternInstant('2027-03-14T02:30');return false}catch{return true}})()")
                assert page.evaluate("(()=>{try{easternInstant('2026-11-01T01:30');return false}catch{return true}})()")
                expect(page.locator('#host-status')).to_contain_text('Host report connected')
                page.locator('#operation-timing').select_option('now')
                page.locator('#preview-operation').click()
                expect(page.locator('#operation-preview')).to_contain_text('Review deploy on primary')
                expect(page.locator('#operation-preview')).to_contain_text('a'*40)
                assert not github.sent
                page.locator('#deployment').screenshot(path=str(args.output/'host-controls.png'))
                page.locator('#approve-operation').click()
                expect(page.locator('#operation-message')).to_contain_text('Approval workflow submitted')
                expect(page.locator('#approve-operation')).to_be_disabled()
                assert len(github.sent)==1 and github.sent[0]['timing']=='now'
                page.locator('#preview-operation').click()
                expect(page.locator('#approve-operation')).to_be_enabled()
                page.locator('#operation-action').select_option('pause')
                expect(page.locator('#approve-operation')).to_be_disabled()
                page.locator('#preview-operation').click()
                expect(page.locator('#operation-preview')).to_contain_text('Review pause')
                page.locator('#approve-operation').click()
                expect(page.locator('#operation-message')).to_contain_text('Approval workflow submitted')
                assert len(github.sent)==2 and github.sent[1]['action']=='pause'
                desktop_spec=importlib.util.spec_from_file_location('desktop_fixtures',ROOT/'tests/unit/desktop_release_tests.py')
                desktop_fixtures=importlib.util.module_from_spec(desktop_spec);desktop_spec.loader.exec_module(desktop_fixtures)
                desktop_github=desktop_fixtures.GitHub()
                fixture.desktop=room._desktop.DesktopOperations(desktop_github,room.REPOSITORY,room.DashboardError)
                fixture.desktop_host=fixture.desktop.report();page.locator('#refresh').click()
                expect(page.locator('#desktop-host-status')).to_contain_text('0.4.1')
                page.locator('#desktop-timing').select_option('at')
                page.locator('#desktop-at').fill('2030-07-01T02:00')
                page.locator('#desktop-candidate').set_input_files({'name':'desktop-release.json','mimeType':'application/json','buffer':json.dumps(desktop_fixtures.candidate()).encode()})
                page.locator('#preview-desktop').click()
                expect(page.locator('#desktop-preview')).to_contain_text('Review publish')
                assert not desktop_github.sent
                page.locator('#approve-desktop').click()
                expect(page.locator('#desktop-message')).to_contain_text('Desktop approval submitted')
                assert len(desktop_github.sent)==1 and desktop_github.sent[0]['notBefore']=='2030-07-01T06:00:00Z'
                page.set_viewport_size({'width':1440,'height':1150})
                page.locator('#desktop-controls').screenshot(path=str(args.output/'desktop-releases.png'))
                # First-host preparation hides scheduling and never requests a deployment.
                desktop_github.configured=False;fixture.desktop_host=None
                page.locator('#desktop-action').select_option('prepare')
                expect(page.locator('#desktop-timing')).to_be_hidden()
                page.locator('#preview-desktop').click()
                expect(page.locator('#desktop-message')).to_contain_text('does not install or publish')
                assert len(desktop_github.sent)==1
                page.set_viewport_size({'width':390,'height':844})
                page.locator('#deployment').screenshot(path=str(args.output/'host-controls-mobile.png'))
                assert page.evaluate('document.documentElement.scrollWidth <= innerWidth+1')
                assert not errors,errors
                context.close();browser.close()
        finally:
            server.shutdown();server.server_close();worker.join()
    (args.output/'result.json').write_text(json.dumps({'passed':True,'liveSteps':True,'filters':True,'deploymentSeparation':True,'hostImport':True,'offlineState':True,'htmlEscaping':True,'responsive':True,'actionableFailures':True,'copyReport':True,'unavailableLogFallback':True,'browserErrors':errors},indent=2))
    print('Control Room browser acceptance passed.')


if __name__=='__main__':main()
