param(
 [Parameter(Mandatory=$true)][string]$GtunerPath,
 [Parameter(Mandatory=$true)][string]$AdapterPath,
 [Parameter(Mandatory=$true)][string]$PythonHome,
 [Parameter(Mandatory=$true)][string]$HostStatusPath
)
begin {
$ErrorActionPreference='Stop'
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
Add-Type -TypeDefinition @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class ApolloHostNative {
 [StructLayout(LayoutKind.Sequential)] private struct BasicLimits {
  public long PerProcessUserTime, PerJobUserTime;
  public uint Flags;
  public UIntPtr MinimumWorkingSet, MaximumWorkingSet;
  public uint ActiveProcessLimit;
  public UIntPtr Affinity;
  public uint PriorityClass, SchedulingClass;
 }
 [StructLayout(LayoutKind.Sequential)] private struct IoCounters {
  public ulong ReadOperations, WriteOperations, OtherOperations, ReadBytes, WriteBytes, OtherBytes;
 }
 [StructLayout(LayoutKind.Sequential)] private struct ExtendedLimits {
  public BasicLimits Basic;
  public IoCounters Io;
  public UIntPtr ProcessMemory, JobMemory, PeakProcessMemory, PeakJobMemory;
 }
 private static IntPtr lifetimeJob;
 [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)] private static extern IntPtr CreateJobObject(IntPtr attributes, string name);
 [DllImport("kernel32.dll", SetLastError=true)] private static extern bool SetInformationJobObject(IntPtr job, int informationClass, ref ExtendedLimits limits, uint size);
 [DllImport("kernel32.dll", SetLastError=true)] private static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
 [DllImport("kernel32.dll")] private static extern IntPtr GetCurrentProcess();
 [DllImport("kernel32.dll")] private static extern bool CloseHandle(IntPtr handle);
 public static void OwnChildLifetime() {
  if (lifetimeJob != IntPtr.Zero) return;
  IntPtr job = CreateJobObject(IntPtr.Zero, null);
  if (job == IntPtr.Zero) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
  ExtendedLimits limits = new ExtendedLimits();
  limits.Basic.Flags = 0x2000; // JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
  if (!SetInformationJobObject(job, 9, ref limits, (uint)Marshal.SizeOf(typeof(ExtendedLimits))) ||
      !AssignProcessToJobObject(job, GetCurrentProcess())) {
   int error = Marshal.GetLastWin32Error();
   CloseHandle(job);
   throw new System.ComponentModel.Win32Exception(error, "Cannot protect the Apollo helper process lifetime.");
  }
  // Non-inherited handle stays in this supervisor. Its exit kills only this job's descendants.
  lifetimeJob = job;
 }
 public delegate bool EnumWindowProc(IntPtr hWnd, IntPtr lParam);
 [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowProc callback, IntPtr parameter);
 [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint processId);
 [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hwnd, int command);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr hwnd, StringBuilder text, int maxLength);
 [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd, uint message, IntPtr wParam, IntPtr lParam);
 [DllImport("kernel32.dll")] public static extern ulong GetTickCount64();
 public static System.Threading.Tasks.Task<string> ReadStopLine() { return System.Threading.Tasks.Task.Run(() => Console.ReadLine()); }
}
"@
function Emit($value) { [Console]::Out.WriteLine(($value | ConvertTo-Json -Compress)); [Console]::Out.Flush() }
function Find-Id($root,[string]$id) {
 $condition=New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::AutomationIdProperty,$id)
 return $root.FindFirst([System.Windows.Automation.TreeScope]::Descendants,$condition)
}
function Invoke-Control($control) {
 if (!$control) { throw 'Gtuner control was not available.' }
 $control.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
}
function Select-Combo($control,[string]$name) {
 if (!$control) { throw 'Gtuner selector was not available.' }
 $condition=New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::NameProperty,$name)
 $item=$control.FindFirst([System.Windows.Automation.TreeScope]::Descendants,$condition)
 if (!$item) { throw ('Gtuner selector does not contain '+$name+'.') }
 # Qt5 SelectionItem alone may leave its action uncommitted; Invoke selects it.
 Invoke-Control $item
 $value=$control.GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern)
 if ($value.Current.Value -ne $name) { throw ('Gtuner did not select '+$name+'.') }
}
function Activate-ComputerVision($window) {
 $byName=New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::NameProperty,'Computer Vision')
 $byType=New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ControlTypeProperty,[System.Windows.Automation.ControlType]::TabItem)
 $condition=New-Object System.Windows.Automation.AndCondition($byName,$byType)
 $tab=$window.FindFirst([System.Windows.Automation.TreeScope]::Descendants,$condition)
 if ($tab) {
  # Qt exposes its public tab-switch action through Invoke, not SelectionItem.
  Invoke-Control $tab
  $parent=[System.Windows.Automation.TreeWalker]::ControlViewWalker.GetParent($tab)
  for ($attempt=0;$attempt -lt 5;$attempt++) {
   if ($parent.Current.Name -eq 'Computer Vision') { return }
   Start-Sleep -Milliseconds 100
  }
  throw 'Gtuner did not activate the Computer Vision panel.'
 }
 $dock=Find-Id $window 'MainWindow.dockComputerVision'
 if (!$dock -or $dock.Current.IsOffscreen) {
  throw 'Restore the Computer Vision panel in the dedicated Gtuner helper, then reconnect.'
 }
}
function Set-IniValue([string]$contents,[string]$section,[string]$key,[string]$value) {
 $sectionPattern='(?ms)^\['+[regex]::Escape($section)+'\]\r?\n(?<body>.*?)(?=^\[|\z)'
 $match=[regex]::Match($contents,$sectionPattern)
 if (!$match.Success) { return $contents+"`r`n[$section]`r`n$key=$value`r`n" }
 $body=$match.Groups['body'].Value
 $keyPattern='(?m)^'+[regex]::Escape($key)+'=.*$'
 if ([regex]::IsMatch($body,$keyPattern)) { $body=[regex]::Replace($body,$keyPattern,($key+'='+$value)) }
 else { $body=$body.TrimEnd()+"`r`n$key=$value`r`n" }
 return $contents.Substring(0,$match.Index)+"[$section]`r`n"+$body+$contents.Substring($match.Index+$match.Length)
}
function Find-MainWindow([int]$hostId) {
 $script:mainCandidate=$null
 $callback=[ApolloHostNative+EnumWindowProc] {
  param([IntPtr]$handle,[IntPtr]$unused)
  [uint32]$candidateId=0
  [void][ApolloHostNative]::GetWindowThreadProcessId($handle,[ref]$candidateId)
  if ($candidateId -eq $hostId) {
   $title=New-Object Text.StringBuilder(256)
   [void][ApolloHostNative]::GetWindowText($handle,$title,$title.Capacity)
   if ($title.ToString() -notmatch '^Gtuner IV\s+\d') { return $true }
   [void][ApolloHostNative]::ShowWindow($handle,4)
   $element=[System.Windows.Automation.AutomationElement]::FromHandle($handle)
   if ($element -and $element.Current.AutomationId -eq 'MainWindow') {
    $script:mainCandidate=$element
    return $false
   }
  }
  return $true
 }
 [void][ApolloHostNative]::EnumWindows($callback,[IntPtr]::Zero)
 return $script:mainCandidate
}
function Get-Worker([int]$hostId,[string]$expectedPath) {
 $children=Get-CimInstance Win32_Process -Filter "ParentProcessId=$hostId AND Name='Gpython.exe'"
 return $children | Where-Object { $_.ExecutablePath -ieq $expectedPath } | Select-Object -First 1
}
function Write-HostStatus([bool]$connected) {
 $payload=@{version=1;connected=$connected;timestampMs=[ApolloHostNative]::GetTickCount64()}
 $temporary=$HostStatusPath+'.tmp'
 [IO.File]::WriteAllText($temporary,($payload | ConvertTo-Json -Compress),(New-Object Text.UTF8Encoding($false)))
 try {
  if ([IO.File]::Exists($HostStatusPath)) { [IO.File]::Replace($temporary,$HostStatusPath,[NullString]::Value) }
  else { [IO.File]::Move($temporary,$HostStatusPath) }
 } catch [IO.IOException] {
  # A reader can briefly deny replacement; expiry keeps the previous record safe.
 }
}
try {
 $GtunerPath=[IO.Path]::GetFullPath($GtunerPath)
 $AdapterPath=[IO.Path]::GetFullPath($AdapterPath)
 $PythonHome=[IO.Path]::GetFullPath($PythonHome)
 $HostStatusPath=[IO.Path]::GetFullPath($HostStatusPath)
 $hostDirectory=[IO.Path]::GetDirectoryName($GtunerPath)
 $adapterDirectory=[IO.Path]::GetDirectoryName($AdapterPath)
 $pythonDll=Join-Path $PythonHome 'python38.dll'
 if (!(Test-Path -LiteralPath $GtunerPath) -or !(Test-Path -LiteralPath $AdapterPath) -or !(Test-Path -LiteralPath $pythonDll)) {
  throw 'Gtuner, Python runtime, or the Apollo adapter is missing.'
 }
 [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($HostStatusPath))
 Write-HostStatus $false
 $env:PYTHONHOME=$PythonHome
 $env:PYTHONPATH="$PythonHome;$PythonHome\Lib\site-packages"
 $env:PATH="$PythonHome;$env:PATH"
 $env:APOLLO_ADAPTER_DIR=$adapterDirectory
 $hostProcess=Get-Process -Name Gtuner -ErrorAction SilentlyContinue | Where-Object { $_.Path -ieq $GtunerPath } | Select-Object -First 1
 if ($hostProcess) {
  throw 'The Apollo Gtuner helper is already running. Disconnect the other Apollo window or close the dedicated helper, then reconnect.'
 }
 if (!$hostProcess) {
  [ApolloHostNative]::OwnChildLifetime()
  $createdHost=$true
  # This dedicated helper's public settings only; no device configuration writes.
  $configPath=Join-Path $hostDirectory 'Gtuner.cfg'
  $config=if (Test-Path -LiteralPath $configPath) { [IO.File]::ReadAllText($configPath) } else { '' }
  $config=Set-IniValue $config 'FileExplorer' 'working_dir' ($adapterDirectory.Replace('\','/'))
  $config=Set-IniValue $config 'ComputerVision' 'python_path' ($pythonDll.Replace('\','/'))
  $config=Set-IniValue $config 'ComputerVision' 'video_input' '0'
  [IO.File]::WriteAllText($configPath,$config,(New-Object Text.UTF8Encoding($false)))
  $startInfo=New-Object Diagnostics.ProcessStartInfo
  $startInfo.FileName=$GtunerPath
  $startInfo.Arguments='"'+$AdapterPath+'"'
  $startInfo.WorkingDirectory=$hostDirectory
  $startInfo.UseShellExecute=$false
  $startInfo.CreateNoWindow=$true
  $startInfo.WindowStyle=[Diagnostics.ProcessWindowStyle]::Hidden
  $hostProcess=[Diagnostics.Process]::Start($startInfo)
 }
 Emit @{event='host_started';processId=$hostProcess.Id}
 $window=$null
 for ($attempt=0;$attempt -lt 60;$attempt++) {
  $hostProcess.Refresh()
  if ($hostProcess.HasExited) { throw 'Gtuner exited before connecting.' }
  $window=Find-MainWindow $hostProcess.Id
  if ($window) { break }
  Start-Sleep -Milliseconds 200
 }
 if (!$window) { throw 'Gtuner did not expose its main window.' }
 Activate-ComputerVision $window
 $prefix='MainWindow.dockComputerVision.dockComputerVisionContents.frameComputerVision.qt_scrollarea_viewport.frameComputerVisionContents.gcvToolBar.'
 $selector=Find-Id $window ($prefix+'gcvToolScript')
 $videoInputControl=Find-Id $window ($prefix+'gcvToolInput')
 $workerPath=Join-Path $hostDirectory 'lib\Gpython.exe'
 $worker=Get-Worker $hostProcess.Id $workerPath
 if ($worker) {
  $selected=$selector.GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern).Current.Value
  if ($selected -ne 'apollo_titan') { throw 'The dedicated Gtuner helper is running another script. Stop it before connecting Apollo.' }
 } else {
  Select-Combo $videoInputControl 'Null Video Input (1920x1080)'
  Select-Combo $selector 'apollo_titan'
  Invoke-Control (Find-Id $window ($prefix+'gcvToolRun'))
  for ($attempt=0;$attempt -lt 40;$attempt++) {
   Start-Sleep -Milliseconds 100
   $worker=Get-Worker $hostProcess.Id $workerPath
   if ($worker) { break }
  }
  if (!$worker) { throw 'Gtuner could not start the Apollo adapter. Check the helper Output Panel.' }
 }
 Emit @{event='worker_started';processId=[int]$worker.ProcessId}
 Emit @{event='adapter_started'}
 [void][ApolloHostNative]::ShowWindow([IntPtr]$window.Current.NativeWindowHandle,0)
 $status=Find-Id $window 'MainWindow.statusBar'
 $stopRequest=[ApolloHostNative]::ReadStopLine()
 while (!$hostProcess.HasExited) {
  if ($stopRequest.IsCompleted) { break }
  $statusText=''
  if ($status) {
   foreach ($child in $status.FindAll([System.Windows.Automation.TreeScope]::Children,[System.Windows.Automation.Condition]::TrueCondition)) {
    $statusText+=' '+$child.Current.Name
   }
  }
  Write-HostStatus ([bool]($statusText -match 'Titan Two\s*\(\d+\.\d+'))
  Start-Sleep -Milliseconds 250
  $hostProcess.Refresh()
 }
} catch {
 Emit @{event='host_error';message=$_.Exception.Message}
 exit 1
} finally {
 try { Write-HostStatus $false } catch { }
 try {
  if ($window -and $worker) {
   $currentWorker=Get-Worker $hostProcess.Id $workerPath
   if ($currentWorker -and [int]$currentWorker.ProcessId -eq [int]$worker.ProcessId) {
    Invoke-Control (Find-Id $window ($prefix+'gcvToolRun'))
   }
  }
  if ($createdHost -and $hostProcess -and !$hostProcess.HasExited) {
   if ($window) { [void][ApolloHostNative]::PostMessage([IntPtr]$window.Current.NativeWindowHandle,0x0010,[IntPtr]::Zero,[IntPtr]::Zero) }
   # The vendor can retain hidden windows after Close. Only our own host may be terminated.
   if (!$hostProcess.WaitForExit(1000)) { $hostProcess.Kill(); [void]$hostProcess.WaitForExit(200) }
  }
 } catch { }
}
}
