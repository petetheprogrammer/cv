param(
 [Parameter(Mandatory=$true)][string]$GtunerPath,
 [Parameter(Mandatory=$true)][string]$PythonHome,
 [Parameter(Mandatory=$true)][string]$ProbeDirectory,
 [string]$ProbePath,
 [ValidateRange(15,180)][int]$DurationSeconds=180,
 [switch]$Start
)

# Opt-in, one-time diagnostic host. No slot selection, install, GPC Run/F5,
# output configuration, GO creation, camera capture or global keyboard input.
# Without -Start this validates prerequisites and compiles the public UI adapter only.
$ErrorActionPreference='Stop'
$utf8=[Text.UTF8Encoding]::new($false)
$hostProcess=$null
$mainHandle=[IntPtr]::Zero
$lock=$null
$stopReason='startup failed'
$success=$false
function Emit($record) { [Console]::Out.WriteLine(($record|ConvertTo-Json -Depth 6 -Compress)); [Console]::Out.Flush() }
function Assert-PlainPath([string]$value,[bool]$file=$true) {
 $path=[IO.Path]::GetFullPath($value)
 $item=Get-Item -LiteralPath $path -Force
 if($file -eq [bool]$item.PSIsContainer){throw 'The diagnostic prerequisite has the wrong file type.'}
 while($item){
  if(($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0){throw 'Diagnostic paths cannot contain junctions or symlinks.'}
  $item=if($item -is [IO.FileInfo]){$item.Directory}else{$item.Parent}
 }
 return $path
}
function Assert-NoSignal {
 if((Test-Path -LiteralPath (Join-Path $ProbeDirectory 'GO')) -or (Test-Path -LiteralPath (Join-Path $ProbeDirectory 'STOP'))){
  throw 'Use a fresh probe directory without GO or STOP. This launcher never creates GO.'
 }
}
function Initialize-Ui {
 Add-Type -AssemblyName UIAutomationClient
 Add-Type -AssemblyName UIAutomationTypes
 $references=@([System.Windows.Automation.AutomationElement].Assembly.Location,[System.Windows.Automation.AutomationPattern].Assembly.Location,'System.dll','System.Core.dll')|Select-Object -Unique
 Add-Type -ReferencedAssemblies $references -TypeDefinition @'
using System;
using System.Text;
using System.Diagnostics;
using System.Threading;
using System.Threading.Tasks;
using System.Runtime.InteropServices;
using System.Windows.Automation;
public static class ApolloGcvProbeHost {
 [StructLayout(LayoutKind.Sequential)] struct BasicLimits {public long PerProcessUserTime,PerJobUserTime;public uint Flags;public UIntPtr MinimumWorkingSet,MaximumWorkingSet;public uint ActiveProcessLimit;public UIntPtr Affinity;public uint PriorityClass,SchedulingClass;}
 [StructLayout(LayoutKind.Sequential)] struct IoCounters {public ulong ReadOperations,WriteOperations,OtherOperations,ReadBytes,WriteBytes,OtherBytes;}
 [StructLayout(LayoutKind.Sequential)] struct ExtendedLimits {public BasicLimits Basic;public IoCounters Io;public UIntPtr ProcessMemory,JobMemory,PeakProcessMemory,PeakJobMemory;}
 static IntPtr job;
 static Timer watchdog;
 public static volatile bool Expired;
 public delegate bool WindowProc(IntPtr hwnd,IntPtr parameter);
 [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern IntPtr CreateJobObject(IntPtr attributes,string name);
 [DllImport("kernel32.dll",SetLastError=true)] static extern bool SetInformationJobObject(IntPtr job,int info,ref ExtendedLimits limits,uint size);
 [DllImport("kernel32.dll",SetLastError=true)] static extern bool AssignProcessToJobObject(IntPtr job,IntPtr process);
 [DllImport("kernel32.dll")] static extern bool TerminateJobObject(IntPtr job,uint code);
 [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
 [DllImport("user32.dll")] static extern bool EnumWindows(WindowProc callback,IntPtr parameter);
 [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd,out uint pid);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr hwnd,StringBuilder text,int count);
 [DllImport("user32.dll")] public static extern bool ShowWindowAsync(IntPtr hwnd,int mode);
 [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd,uint message,IntPtr wparam,IntPtr lparam);
 public static void OwnProcess(IntPtr process,int seconds) {
  job=CreateJobObject(IntPtr.Zero,null);
  if(job==IntPtr.Zero) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
  var limits=new ExtendedLimits(); limits.Basic.Flags=0x2000;
  if(!SetInformationJobObject(job,9,ref limits,(uint)Marshal.SizeOf(typeof(ExtendedLimits))) || !AssignProcessToJobObject(job,process))
   throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error(),"Cannot protect diagnostic process lifetime.");
  watchdog=new Timer(delegate {Expired=true; TerminateJobObject(job,1);},null,seconds*1000,Timeout.Infinite);
 }
 public static void Release() {
  if(watchdog!=null) watchdog.Dispose();
  if(job!=IntPtr.Zero) {TerminateJobObject(job,0);CloseHandle(job);job=IntPtr.Zero;}
 }
 public static Task<string> ReadStopLine() {return Task.Run(()=>Console.ReadLine());}
 public static IntPtr FindMain(int expectedPid) {
  IntPtr result=IntPtr.Zero;
  EnumWindows(delegate(IntPtr hwnd,IntPtr unused) {
   uint pid;GetWindowThreadProcessId(hwnd,out pid);
   if(pid!=(uint)expectedPid) return true;
   var title=new StringBuilder(256);GetWindowText(hwnd,title,256);
   if(title.ToString().StartsWith("Gtuner IV 1.")) {result=hwnd;return false;}
   return true;
  },IntPtr.Zero);
  return result;
 }
 public static string Control(IntPtr hwnd,int expectedPid,string operation,string id,string value) {
  var task=Task.Run(delegate {
   var root=AutomationElement.FromHandle(hwnd);
   if(root.Current.ProcessId!=expectedPid || root.Current.AutomationId!="MainWindow") throw new InvalidOperationException("Diagnostic window identity changed.");
   AutomationElement control;
   if(operation=="activate_cv") {
    control=root.FindFirst(TreeScope.Descendants,new AndCondition(new PropertyCondition(AutomationElement.NameProperty,"Computer Vision"),new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.TabItem)));
    if(control!=null) ((InvokePattern)control.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
    else {
     control=root.FindFirst(TreeScope.Descendants,new PropertyCondition(AutomationElement.AutomationIdProperty,"MainWindow.dockComputerVision"));
     if(control==null || control.Current.IsOffscreen) throw new InvalidOperationException("Computer Vision panel is unavailable.");
    }
    return "Computer Vision";
   }
   const string prefix="MainWindow.dockComputerVision.dockComputerVisionContents.frameComputerVision.qt_scrollarea_viewport.frameComputerVisionContents.gcvToolBar.";
   if(id!="gcvToolInput" && id!="gcvToolScript" && id!="gcvToolRun") throw new InvalidOperationException("Unapproved diagnostic control.");
   control=root.FindFirst(TreeScope.Descendants,new PropertyCondition(AutomationElement.AutomationIdProperty,prefix+id));
   if(control==null || !control.Current.IsEnabled) throw new InvalidOperationException("The diagnostic GCV control is unavailable.");
   if(operation=="select") {
    if(id=="gcvToolRun") throw new InvalidOperationException("Invalid selector.");
    string current=((ValuePattern)control.GetCurrentPattern(ValuePattern.Pattern)).Current.Value;
    if(current==value) return current;
    object expansion;
    if(control.TryGetCurrentPattern(ExpandCollapsePattern.Pattern,out expansion)) {
     ((ExpandCollapsePattern)expansion).Expand();
     Thread.Sleep(100);
    }
    var item=control.FindFirst(TreeScope.Descendants,new PropertyCondition(AutomationElement.NameProperty,value));
    if(item==null) {
     var available=new StringBuilder();
     foreach(AutomationElement child in control.FindAll(TreeScope.Descendants,Condition.TrueCondition)) {
      if(available.Length<2000) available.Append(child.Current.Name).Append(" | ");
     }
     throw new InvalidOperationException("The GCV selector does not contain "+value+". Current="+current+"; available="+available);
    }
    // Qt's public Invoke commits selection; SelectionItem alone did not.
    object selection;
    if(item.TryGetCurrentPattern(SelectionItemPattern.Pattern,out selection)) ((SelectionItemPattern)selection).Select();
    ((InvokePattern)item.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
    string selected="";
    for(int attempt=0;attempt<20;attempt++) {
     selected=((ValuePattern)control.GetCurrentPattern(ValuePattern.Pattern)).Current.Value;
     if(selected==value) break;
     Thread.Sleep(50);
    }
    if(selected!=value) throw new InvalidOperationException("The GCV selection was not committed. Selected="+selected+"; expected="+value);
    return selected;
   }
   if(operation=="toggle_run" && id=="gcvToolRun") {((InvokePattern)control.GetCurrentPattern(InvokePattern.Pattern)).Invoke();return "invoked";}
   throw new InvalidOperationException("Unapproved diagnostic action.");
  });
  if(!task.Wait(8000)) throw new TimeoutException("Gtuner's public GCV control timed out after 8 seconds.");
  return task.GetAwaiter().GetResult();
 }
}
'@
}
function Ui([string]$operation,[string]$id='',[string]$value='') {
 if([ApolloGcvProbeHost]::Expired){throw 'The diagnostic host reached its maximum lifetime.'}
 Emit @{event='ui_action';utc=[DateTime]::UtcNow.ToString('o');processId=$hostProcess.Id;operation=$operation;control=$id;value=$value}
 [void][ApolloGcvProbeHost]::Control($mainHandle,$hostProcess.Id,$operation,$id,$value)
}
function Get-OwnedWorker {
 $expected=Join-Path $probeHostDir 'lib/Gpython.exe'
 $candidate=Get-CimInstance Win32_Process -Filter "ParentProcessId=$($hostProcess.Id) AND Name='Gpython.exe'" |
  Where-Object{$_.ExecutablePath -ieq $expected}|Select-Object -First 1
 if(!$candidate){return $null}
 $process=Get-Process -Id ([int]$candidate.ProcessId) -ErrorAction SilentlyContinue
 if(!$process -or $process.StartTime -lt $hostProcess.StartTime){return $null}
 return $process
}
try {
 if([string]::IsNullOrWhiteSpace($ProbePath)){$ProbePath=Join-Path $PSScriptRoot 'gcv_transport_probe.py'}
 $GtunerPath=Assert-PlainPath $GtunerPath
 $PythonHome=Assert-PlainPath $PythonHome $false
 $pythonDll=Assert-PlainPath (Join-Path $PythonHome 'python38.dll')
 $ProbePath=Assert-PlainPath $ProbePath
 if([IO.Path]::GetFileName($ProbePath) -cne 'gcv_transport_probe.py'){throw 'This launcher only accepts the original gcv_transport_probe.py diagnostic.'}
 if(![IO.Path]::IsPathRooted($ProbeDirectory)){throw 'ProbeDirectory must be an explicit absolute path.'}
 $ProbeDirectory=Assert-PlainPath $ProbeDirectory $false
 Assert-NoSignal
 $vendorDir=[IO.Path]::GetDirectoryName($GtunerPath)
 $probeHostDir=Join-Path ([IO.Path]::GetDirectoryName($vendorDir)) 'GtunerGcvProbe'
 if($probeHostDir -ieq $vendorDir){throw 'GtunerPath must name the original vendor installation.'}
 $probeHostExe=Join-Path $probeHostDir 'Gtuner.exe'
 if(Get-Process -Name Gtuner -ErrorAction SilentlyContinue|Where-Object{$_.Path -ieq $probeHostExe}){throw 'The isolated GCV diagnostic host is already running.'}
 Initialize-Ui
 $sourceHash=(Get-FileHash -LiteralPath $ProbePath -Algorithm SHA256).Hash.ToLowerInvariant()
 Emit @{event='preflight';success=$true;sourceHash=$sourceHash;probeDirectory=$ProbeDirectory;hostPath=$probeHostExe;maximumSeconds=$DurationSeconds;willStart=[bool]$Start}
 if(!$Start){$success=$true;$stopReason='preflight only';return}
 $lock=[Threading.Mutex]::new($false,'Local\ApolloGtunerImport')
 if(!$lock.WaitOne(0)){throw 'Another Titan maintenance or diagnostic operation is running.'}
 if(Get-Process -Name Gtuner -ErrorAction SilentlyContinue|Where-Object{$_.Path -ieq $probeHostExe}){throw 'The isolated GCV diagnostic host is already running.'}
 [void][IO.Directory]::CreateDirectory($probeHostDir)
 [void](Assert-PlainPath $probeHostDir $false)
 Get-ChildItem -LiteralPath $vendorDir|Where-Object Name -ne 'Gtuner.cfg'|Copy-Item -Destination $probeHostDir -Recurse -Force
 if((Get-FileHash -LiteralPath $GtunerPath).Hash -ne (Get-FileHash -LiteralPath $probeHostExe).Hash){throw 'The isolated Gtuner executable does not match the original.'}
 $scriptDir=Join-Path $probeHostDir 'apollo-probe'
 [void][IO.Directory]::CreateDirectory($scriptDir)
 [void](Assert-PlainPath $scriptDir $false)
 $isolatedScript=Join-Path $scriptDir 'gcv_transport_probe.py'
 Copy-Item -LiteralPath $ProbePath -Destination $isolatedScript -Force
 if((Get-FileHash -LiteralPath $isolatedScript -Algorithm SHA256).Hash.ToLowerInvariant() -ne $sourceHash){throw 'The diagnostic source changed during preparation.'}
 $config="[Devices]`r`nauto_connect=true`r`n[Environment]`r`nlanguage=English`r`nlast_session=false`r`n[FileExplorer]`r`nworking_dir=$($scriptDir.Replace('\','/'))`r`n[ComputerVision]`r`npython_path=$($pythonDll.Replace('\','/'))`r`nvideo_input=0`r`ngcv_script=1`r`n[TestDebug]`r`nauto_devicemonitor=false`r`nauto_computervision=false`r`n[KMGCapture]`r`nauto_capture=false`r`n"
 [IO.File]::WriteAllText((Join-Path $probeHostDir 'Gtuner.cfg'),$config,$utf8)
 Assert-NoSignal
 $startInfo=[Diagnostics.ProcessStartInfo]::new()
 $startInfo.FileName=$probeHostExe
 $startInfo.Arguments='"'+$isolatedScript+'"'
 $startInfo.WorkingDirectory=$probeHostDir
 $startInfo.UseShellExecute=$false
 $startInfo.CreateNoWindow=$true
 $startInfo.WindowStyle=[Diagnostics.ProcessWindowStyle]::Hidden
 # These variables are inherited only by this owned Gtuner and its children.
 $startInfo.EnvironmentVariables['PYTHONHOME']=$PythonHome
 $startInfo.EnvironmentVariables['PYTHONPATH']="$PythonHome;$PythonHome\Lib\site-packages"
 $startInfo.EnvironmentVariables['PATH']="$PythonHome;$env:PATH"
 $startInfo.EnvironmentVariables['APOLLO_GCV_PROBE_DIR']=$ProbeDirectory
 $hostProcess=[Diagnostics.Process]::Start($startInfo)
 [ApolloGcvProbeHost]::OwnProcess($hostProcess.Handle,$DurationSeconds)
 Emit @{event='host_started';processId=$hostProcess.Id;processPath=$probeHostExe;creationFileTime=$hostProcess.StartTime.ToFileTimeUtc().ToString()}
 $stopRequest=[ApolloGcvProbeHost]::ReadStopLine()
 $deadline=[DateTime]::UtcNow.AddSeconds($DurationSeconds-5)
 $startupDeadline=[DateTime]::UtcNow.AddSeconds(20)
 while([DateTime]::UtcNow -lt $startupDeadline){
  if($hostProcess.HasExited){throw 'Gtuner exited during diagnostic startup.'}
  $mainHandle=[ApolloGcvProbeHost]::FindMain($hostProcess.Id)
  if($mainHandle -ne [IntPtr]::Zero){break}
  Start-Sleep -Milliseconds 200
 }
 if($mainHandle -eq [IntPtr]::Zero){throw 'Gtuner did not expose its diagnostic window.'}
 [void][ApolloGcvProbeHost]::ShowWindowAsync($mainHandle,4)
 Start-Sleep -Milliseconds 500
 Ui 'activate_cv'
 Ui 'select' 'gcvToolInput' 'Null Video Input (1920x1080)'
 Ui 'select' 'gcvToolScript' 'gcv_transport_probe'
 Assert-NoSignal
 Ui 'toggle_run' 'gcvToolRun'
 $worker=$null
 $startupDeadline=[DateTime]::UtcNow.AddSeconds(10)
 while([DateTime]::UtcNow -lt $startupDeadline){
  $worker=Get-OwnedWorker
  if($worker){break}
  Start-Sleep -Milliseconds 200
 }
 if(!$worker){throw 'Gtuner did not start the diagnostic Python worker.'}
 Emit @{event='worker_started';processId=$worker.Id;processPath=$worker.Path;creationFileTime=$worker.StartTime.ToFileTimeUtc().ToString()}
 # Initialization proof comes from our source, not merely a Gpython process.
 $log=$null
 $initial=$null
 $startupDeadline=[DateTime]::UtcNow.AddSeconds(10)
 while([DateTime]::UtcNow -lt $startupDeadline){
  $log=Get-ChildItem -LiteralPath $ProbeDirectory -Filter "expected-$($worker.Id)-*.jsonl"|Sort-Object LastWriteTimeUtc -Descending|Select-Object -First 1
  # Windows directory metadata can retain length zero while Python keeps its
  # flushed log open. Read the record instead of using FileInfo.Length as proof.
  if($log){try{$initial=(Get-Content -LiteralPath $log.FullName -TotalCount 1)|ConvertFrom-Json}catch{$initial=$null}}
  if($initial -and $initial.event -eq 'waiting_for_go' -and $initial.pid -eq $worker.Id){break}
  Start-Sleep -Milliseconds 200
 }
 if(!$initial){throw 'The diagnostic worker did not report initialization; inspect its Output Panel.'}
 if($initial.event -ne 'waiting_for_go' -or $initial.pid -ne $worker.Id){throw 'The diagnostic initialization record did not match its worker.'}
 Emit @{event='waiting_for_go';expectedLog=$log.FullName;processId=$worker.Id;message='The receiver must already be active. Only the operator may create GO.'}
 $success=$true
 while($true){
  if([ApolloGcvProbeHost]::Expired -or [DateTime]::UtcNow -ge $deadline){$stopReason='maximum lifetime';break}
  if(Test-Path -LiteralPath (Join-Path $ProbeDirectory 'STOP')){$stopReason='external STOP';break}
  if($stopRequest -and $stopRequest.IsCompleted){
   $line=$stopRequest.GetAwaiter().GetResult()
   if($null -eq $line){$stopRequest=$null}
   elseif($line.Trim() -ieq 'STOP'){$stopReason='stdin STOP';break}
   else{$stopRequest=[ApolloGcvProbeHost]::ReadStopLine()}
  }
  $hostProcess.Refresh();$worker.Refresh()
  if($hostProcess.HasExited -or $worker.HasExited){$stopReason='owned host or worker exited';break}
  Start-Sleep -Milliseconds 200
 }
} catch {
 $success=$false
 $stopReason=$_.Exception.GetBaseException().Message
 Emit @{event='error';message=$stopReason}
} finally {
 if($hostProcess){
  # STOP makes the worker return None while Gtuner closes. Never create GO.
  try{[IO.File]::WriteAllText((Join-Path $ProbeDirectory 'STOP'),$stopReason,$utf8)}catch{}
  try{
   if(!$hostProcess.HasExited){
    if($mainHandle -ne [IntPtr]::Zero){[void][ApolloGcvProbeHost]::PostMessage($mainHandle,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)}
    if(!$hostProcess.WaitForExit(4000)){$hostProcess.Kill();[void]$hostProcess.WaitForExit(500)}
   }
  }catch{}
 }
 if('ApolloGcvProbeHost' -as [type]){[ApolloGcvProbeHost]::Release()}
 if($lock){try{$lock.ReleaseMutex()}catch{};$lock.Dispose()}
 $released=(!$hostProcess -or $hostProcess.HasExited)
 Emit @{event='stopped';success=$success;reason=$stopReason;programmerReleased=$released}
}
if(!$success){exit 1}
