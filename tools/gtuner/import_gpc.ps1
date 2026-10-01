param(
 [Parameter(Mandatory=$true)][ValidateSet('Prepare','Compile','InspectSlots','ProgramSlot')][string]$Action,
 [Parameter(Mandatory=$true)][string]$GtunerPath,
 [string]$SourcePath,
 [ValidateRange(1,9)][int]$Slot=1,
 [Parameter(Mandatory=$true)][string]$ResultPath,
 [string]$ExpectedSourceHash,
 [string]$ExpectedPackageHash,
 [string]$ExpectedBytecodeHash,
 [string]$ExpectedCompilerHash,
 [string]$ExpectedSlotFingerprint,
 [switch]$AllowReplace,
 [string]$ExpectedExistingTitle
)

# This is a public-Gtuner-UI adapter, not a USB programmer or GPC compiler.
$ErrorActionPreference='Stop'
$script:hostProcess=$null
$script:mainWindow=$null
$script:mainHandle=[IntPtr]::Zero
$script:programmingUncertain=$false
$script:lock=$null
$script:result=[ordered]@{success=$false;action=$Action;message='';diagnostics='';compileConfirmed=$false;slots=@();slotVerification='unavailable';programmerReleased=$true}
$utf8=[Text.UTF8Encoding]::new($false)
function Emit($value) { [Console]::Out.WriteLine(($value|ConvertTo-Json -Depth 12 -Compress)); [Console]::Out.Flush() }
function Hash-Bytes([byte[]]$bytes) {
 $hash=[Security.Cryptography.SHA256]::Create()
 try { return ([BitConverter]::ToString($hash.ComputeHash($bytes))).Replace('-','').ToLowerInvariant() } finally { $hash.Dispose() }
}
function Hash-Text([string]$value) { return Hash-Bytes $utf8.GetBytes($value) }
function Full-Path([string]$value) {
 if ([string]::IsNullOrWhiteSpace($value)) { throw 'A required local file path is missing.' }
 return [IO.Path]::GetFullPath($value)
}
function Assert-Regular([string]$path) {
 $item=Get-Item -LiteralPath $path -Force
 if ($item.PSIsContainer) { throw 'Expected a regular file.' }
 $ancestor=$item
 while ($ancestor) {
  if (($ancestor.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) { throw 'Import paths cannot contain symbolic links or junctions.' }
  $ancestor=if($ancestor -is [IO.FileInfo]){$ancestor.Directory}else{$ancestor.Parent}
 }
 return $item
}
function Lock-Importer {
 # Apollo supports one Titan: serialize all imports in this Windows session.
 # A fixed name also covers vendor-path case, 8.3 aliases and sibling installs.
 $script:lock=[Threading.Mutex]::new($false,'Local\ApolloGtunerImport')
 if(!$script:lock.WaitOne(0)){throw 'Another GPC import operation is running.'}
}
function Source-Tree([string]$main,[string]$vendorInclude) {
 $root=[IO.Path]::GetDirectoryName($main)
 $rootPrefix=$root.TrimEnd('\')+'\'
 $pending=[Collections.Generic.Queue[string]]::new()
 $pending.Enqueue($main)
 $seen=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
 $files=[Collections.Generic.List[object]]::new()
 $total=0L
 while($pending.Count) {
  $path=$pending.Dequeue()
  if(!$seen.Add($path)){continue}
  if($seen.Count -gt 128){throw 'A GPC import is limited to 128 dependency files.'}
  $item=Assert-Regular $path
  if($item.Length -gt 1048576){throw 'An individual GPC dependency exceeds 1 MiB.'}
  $total+=$item.Length
  if($total -gt 16777216){throw 'A GPC import exceeds 16 MiB.'}
  $bytes=[IO.File]::ReadAllBytes($path)
  $isVendor=$path.StartsWith($vendorInclude.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)
  if(!$isVendor -and !$path.StartsWith($rootPrefix,[StringComparison]::OrdinalIgnoreCase)){throw 'An include escapes the source directory.'}
  $relative=if($isVendor){$path.Substring($vendorInclude.TrimEnd('\').Length+1)}else{$path.Substring($rootPrefix.Length)}
  $files.Add([ordered]@{relativePath=$relative.Replace('\','/');vendor=$isVendor;sha256=(Hash-Bytes $bytes);bytes=$item.Length;originalPath=$path})
  if($item.Extension -notin '.gpc','.gph'){continue}
  $source=$utf8.GetString($bytes)
  # Strip comments before identifying literal include/import directives. The compiler remains authoritative.
  $source=[regex]::Replace($source,'(?s)/\*.*?\*/|(?m)//[^\r\n]*','')
  foreach($match in [regex]::Matches($source,'(?m)^\s*#\s*(?:include|import)\s*([<"])([^>"\r\n]+)[>"]')) {
   $name=$match.Groups[2].Value
   if([IO.Path]::IsPathRooted($name) -or $name.Contains(':')){throw 'Absolute dependency paths are not supported.'}
   $base=if($match.Groups[1].Value -eq '<'){$vendorInclude}else{[IO.Path]::GetDirectoryName($path)}
   $dependency=[IO.Path]::GetFullPath((Join-Path $base $name))
   $allowedRoot=if($match.Groups[1].Value -eq '<' -or $isVendor){$vendorInclude.TrimEnd('\')+'\'}else{$rootPrefix}
   if(!$dependency.StartsWith($allowedRoot,[StringComparison]::OrdinalIgnoreCase)){throw 'A dependency path escapes its import root.'}
   if([IO.Path]::GetExtension($dependency) -notin '.gph','.gpc','.git'){throw 'Only GPC headers and input translators are supported as import dependencies.'}
   $pending.Enqueue($dependency)
  }
 }
 return $files.ToArray()
}
function Package-Hash($files) {
 $lines=@($files|Sort-Object { [string]$_.vendor },{ $_.relativePath }|ForEach-Object{([string]$_.vendor)+'|'+$_.relativePath+'|'+$_.sha256})
 return Hash-Text ($lines -join "`n")
}
function Prepare-Source([string]$main,[string]$vendorInclude) {
 if([IO.Path]::GetExtension($main) -ine '.gpc'){throw 'Drop a Titan Two .gpc source file. Bytecode/translator deployment is not supported by this importer.'}
 $files=@(Source-Tree $main $vendorInclude)
 $stage=Join-Path ([IO.Path]::GetDirectoryName($ResultPath)) ('prepared/'+[Guid]::NewGuid().ToString('N'))
 [void][IO.Directory]::CreateDirectory($stage)
 foreach($file in $files){
  if($file.vendor){continue}
  $target=Join-Path $stage $file.relativePath
  [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target))
  [IO.File]::WriteAllBytes($target,[IO.File]::ReadAllBytes($file.originalPath))
  if((Hash-Bytes ([IO.File]::ReadAllBytes($target))) -ne $file.sha256){throw 'A dependency changed while it was being staged. Import it again.'}
  [IO.File]::SetAttributes($target,[IO.FileAttributes]::ReadOnly)
 }
 $prepared=Join-Path $stage ([IO.Path]::GetFileName($main))
 $manifest=[ordered]@{version=1;sourceFile=[IO.Path]::GetFileName($main);sourceHash=(Hash-Bytes ([IO.File]::ReadAllBytes($prepared)));packageHash=(Package-Hash $files);files=@($files|ForEach-Object{[ordered]@{relativePath=$_.relativePath;vendor=$_.vendor;sha256=$_.sha256;bytes=$_.bytes}})}
 [IO.File]::WriteAllText((Join-Path $stage 'apollo-import.json'),($manifest|ConvertTo-Json -Depth 8),$utf8)
 $script:result.preparedSourcePath=$prepared
 $script:result.sourceHash=$manifest.sourceHash
 $script:result.packageHash=$manifest.packageHash
 $script:result.dependencyCount=$files.Count-1
 return $manifest
}
function Verify-Package([string]$main,[string]$vendorInclude) {
 $manifestPath=Join-Path ([IO.Path]::GetDirectoryName($main)) 'apollo-import.json'
 $manifest=[IO.File]::ReadAllText($manifestPath)|ConvertFrom-Json
 if($manifest.version -ne 1 -or $manifest.sourceFile -cne [IO.Path]::GetFileName($main)){throw 'The prepared source manifest does not match this file.'}
 $files=@(Source-Tree $main $vendorInclude)
 $sourceHash=Hash-Bytes ([IO.File]::ReadAllBytes($main))
 $packageHash=Package-Hash $files
 if($sourceHash -ne $manifest.sourceHash -or $packageHash -ne $manifest.packageHash){throw 'The staged source, includes, or vendor headers changed. Prepare the import again.'}
 if($ExpectedSourceHash -and $sourceHash -ne $ExpectedSourceHash){throw 'The source hash no longer matches the reviewed import.'}
 if($ExpectedPackageHash -and $packageHash -ne $ExpectedPackageHash){throw 'The package hash no longer matches the reviewed import.'}
 $script:result.preparedSourcePath=$main
 $script:result.sourceHash=$sourceHash
 $script:result.packageHash=$packageHash
 return $manifest
}
function Verify-CompileApproval {
 $stage=[IO.Path]::GetDirectoryName($SourcePath)
 $approval=[IO.File]::ReadAllText((Join-Path $stage 'compile-approval.json'))|ConvertFrom-Json
 $artifact=Full-Path $approval.bytecodePath
 if(!$artifact.StartsWith((Join-Path $stage 'compiled')+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'The reviewed compiler artifact is outside its prepared package.'}
 [void](Assert-Regular $artifact)
 if($approval.sourceHash -ne $ExpectedSourceHash -or $approval.packageHash -ne $ExpectedPackageHash -or $approval.compilerHash -ne $ExpectedCompilerHash -or $approval.bytecodeHash -ne $ExpectedBytecodeHash){throw 'The reviewed compilation no longer matches this import.'}
 if((Hash-Bytes ([IO.File]::ReadAllBytes($artifact))) -ne $ExpectedBytecodeHash){throw 'The reviewed compiler artifact changed.'}
 if((Get-FileHash -LiteralPath $GtunerPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $ExpectedCompilerHash){throw 'The selected compiler changed since review.'}
 if($approval.compilerGarbageCollection -ne $false){throw 'The reviewed compiler settings are unsupported.'}
 $script:result.reviewedBytecodeHash=$ExpectedBytecodeHash
}
function Assert-ReplacementArguments {
 if(($AllowReplace -or $ExpectedExistingTitle) -and $Action -ne 'ProgramSlot'){throw 'Replacement arguments are only valid for ProgramSlot.'}
 if($AllowReplace -and [string]::IsNullOrWhiteSpace($ExpectedExistingTitle)){throw 'AllowReplace requires ExpectedExistingTitle from the reviewed occupied slot.'}
 if($ExpectedExistingTitle -and !$AllowReplace){throw 'ExpectedExistingTitle requires explicit AllowReplace.'}
}
function Assert-TargetSlot($snapshot) {
 if(!$snapshot -or !$snapshot.device.fingerprint){throw 'The device or target slot could not be verified.'}
 $targets=@($snapshot.slots|Where-Object { $_.number -eq $Slot })
 if($targets.Count -ne 1){throw 'The target slot is missing or ambiguous.'}
 $target=$targets[0]
 if(!$ExpectedSlotFingerprint -or $target.fingerprint -ne $ExpectedSlotFingerprint){throw 'The target slot changed since inspection. Refresh slots before importing.'}
 if($target.status -eq 'occupied'){
  if(!$AllowReplace){throw 'The target slot is occupied. Explicit AllowReplace and ExpectedExistingTitle are required to replace it.'}
  if([string]::IsNullOrWhiteSpace($ExpectedExistingTitle) -or $target.title -cne $ExpectedExistingTitle){throw 'The occupied slot title does not match the reviewed replacement target.'}
 }elseif($target.status -ne 'empty'){
  throw 'The target slot is unavailable or has unknown metadata.'
 }elseif($AllowReplace){
  throw 'The reviewed replacement target is no longer occupied. Inspect the slot again.'
 }
 if($target.hasTranslator -isnot [bool] -or $target.hasTranslator -ne $false){throw 'The target slot contains unrecognized metadata; translator preservation cannot be verified.'}
 return $target
}
function Assert-SnapshotUnchanged($before,$after) {
 if(!$after -or $after.device.fingerprint -ne $before.device.fingerprint){throw 'The device changed before installation.'}
 foreach($previous in $before.slots){
  $current=@($after.slots|Where-Object { $_.number -eq $previous.number })
  if($current.Count -ne 1 -or $current[0].fingerprint -ne $previous.fingerprint){throw 'The device or slot metadata changed before installation. Inspect the slots again.'}
 }
}
function Archive-Replacement($snapshot,[string]$newTitle) {
 if(!$AllowReplace){return}
 $target=Assert-TargetSlot $snapshot
 if($newTitle -ceq $target.title){throw 'Replacement requires a distinct new METAINFO title so an unchanged old slot cannot be mistaken for a completed install.'}
 $directory=Join-Path ([IO.Path]::GetDirectoryName($ResultPath)) ('replacements/'+[Guid]::NewGuid().ToString('N'))
 [void][IO.Directory]::CreateDirectory($directory)
 $receiptPath=Join-Path $directory 'before-install.json'
 $receipt=[ordered]@{
  schemaVersion=1;kind='occupied-slot-replacement-intent';createdUtc=[DateTime]::UtcNow.ToString('o');slot=$Slot
  expectedExistingTitle=$ExpectedExistingTitle;expectedExistingFingerprint=$ExpectedSlotFingerprint
  replacementTitle=$newTitle;sourceHash=$ExpectedSourceHash;packageHash=$ExpectedPackageHash
  reviewedBytecodeHash=$ExpectedBytecodeHash;compilerHash=$ExpectedCompilerHash;beforeSnapshot=$snapshot
  backup=[ordered]@{reportedMetadata=$true;deviceBytecode=$false;persistentConfiguration=$false;inputTranslator=$false}
 }
 [IO.File]::WriteAllText($receiptPath,($receipt|ConvertTo-Json -Depth 12),$utf8)
 [IO.File]::SetAttributes($receiptPath,[IO.FileAttributes]::ReadOnly)
 $script:result.replacement=[ordered]@{
  slot=$Slot;previousTitle=$target.title;newTitle=$newTitle;beforeSnapshot=$snapshot
  beforeReceiptPath=$receiptPath;beforeReceiptHash=(Hash-Bytes ([IO.File]::ReadAllBytes($receiptPath)))
  verification='not-yet-installed';backup=$receipt.backup
 }
 Emit @{event='replacement_reviewed';slot=$Slot;previousTitle=$target.title;newTitle=$newTitle;beforeReceiptPath=$receiptPath}
}
function Initialize-Ui {
 Add-Type -AssemblyName UIAutomationClient
 Add-Type -AssemblyName UIAutomationTypes
 $references=@([System.Windows.Automation.AutomationElement].Assembly.Location,[System.Windows.Automation.AutomationPattern].Assembly.Location,'System.dll','System.Core.dll')|Select-Object -Unique
 Add-Type -ReferencedAssemblies $references -TypeDefinition @'
using System;
using System.Text;
using System.Threading.Tasks;
using System.Runtime.InteropServices;
using System.Windows.Automation;
public static class ApolloImportUi {
 [StructLayout(LayoutKind.Sequential)] struct BasicLimits {public long PerProcessUserTime,PerJobUserTime;public uint Flags;public UIntPtr MinimumWorkingSet,MaximumWorkingSet;public uint ActiveProcessLimit;public UIntPtr Affinity;public uint PriorityClass,SchedulingClass;}
 [StructLayout(LayoutKind.Sequential)] struct IoCounters {public ulong ReadOperations,WriteOperations,OtherOperations,ReadBytes,WriteBytes,OtherBytes;}
 [StructLayout(LayoutKind.Sequential)] struct ExtendedLimits {public BasicLimits Basic;public IoCounters Io;public UIntPtr ProcessMemory,JobMemory,PeakProcessMemory,PeakJobMemory;}
 static IntPtr lifetimeJob;
 [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern IntPtr CreateJobObject(IntPtr attributes,string name);
 [DllImport("kernel32.dll",SetLastError=true)] static extern bool SetInformationJobObject(IntPtr job,int info,ref ExtendedLimits limits,uint size);
 [DllImport("kernel32.dll",SetLastError=true)] static extern bool AssignProcessToJobObject(IntPtr job,IntPtr process);
 public static void ProtectProcess(IntPtr process) {
  if(lifetimeJob==IntPtr.Zero) lifetimeJob=CreateJobObject(IntPtr.Zero,null);
  if(lifetimeJob==IntPtr.Zero) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
  SetKillOnClose(true);
  if(!AssignProcessToJobObject(lifetimeJob,process)) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
 }
 public static void SetKillOnClose(bool enabled) {
  ExtendedLimits limits=new ExtendedLimits(); limits.Basic.Flags=enabled ? 0x2000u : 0u;
  if(!SetInformationJobObject(lifetimeJob,9,ref limits,(uint)Marshal.SizeOf(typeof(ExtendedLimits)))) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
 }
 public delegate bool WindowProc(IntPtr hwnd, IntPtr data);
 [DllImport("user32.dll")] static extern bool EnumWindows(WindowProc callback, IntPtr parameter);
 [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr hwnd, StringBuilder text, int count);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr hwnd, StringBuilder text, int count);
 [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent,WindowProc callback,IntPtr parameter);
 [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr hwnd);
 [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr hwnd);
 [DllImport("user32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern IntPtr SendMessageTimeout(IntPtr hwnd,uint msg,IntPtr wparam,string text,uint flags,uint timeout,out UIntPtr result);
 [DllImport("user32.dll")] public static extern bool ShowWindowAsync(IntPtr hwnd, int mode);
 [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd, uint message, IntPtr wparam, IntPtr lparam);
 public static IntPtr FindMain(int expectedPid) {
  IntPtr result=IntPtr.Zero;
  EnumWindows(delegate(IntPtr hwnd, IntPtr unused) {
   uint pid; GetWindowThreadProcessId(hwnd,out pid);
   if(pid!=(uint)expectedPid) return true;
   var title=new StringBuilder(256); GetWindowText(hwnd,title,256);
   if(title.ToString().StartsWith("Gtuner IV 1.")) { result=hwnd; return false; }
   return true;
  },IntPtr.Zero);
  return result;
 }
 static IntPtr FindSaveDialog(int expectedPid) {
  IntPtr result=IntPtr.Zero;
  EnumWindows(delegate(IntPtr hwnd, IntPtr unused) {
   uint pid; GetWindowThreadProcessId(hwnd,out pid);
   if(pid!=(uint)expectedPid) return true;
   var title=new StringBuilder(256); GetWindowText(hwnd,title,256);
   var className=new StringBuilder(128);GetClassName(hwnd,className,128);
   if(title.ToString()=="Save Bytecode" && className.ToString()=="#32770" && IsWindowVisible(hwnd)) {result=hwnd;return false;}
   return true;
  },IntPtr.Zero);
  return result;
 }
 static void SaveBytecode(IntPtr dialogHandle, string outputPath) {
  // Qt's pending Invoke can block its process-wide UIA provider during the native
  // modal dialog. Use bounded, HWND-scoped common-control messages; no global keys.
  IntPtr input=IntPtr.Zero,save=IntPtr.Zero;
  EnumChildWindows(dialogHandle,delegate(IntPtr child,IntPtr unused) {
   var className=new StringBuilder(128);GetClassName(child,className,128);
   if(className.ToString()=="Edit" && GetDlgCtrlID(child)==1001) input=child;
   if(className.ToString()=="Button" && GetDlgCtrlID(child)==1) {
    var title=new StringBuilder(128);GetWindowText(child,title,128);
    if(title.ToString()=="Save") save=child;
   }
   return true;
  },IntPtr.Zero);
  if(input==IntPtr.Zero || save==IntPtr.Zero) throw new InvalidOperationException("The native Save Bytecode controls are unavailable.");
  UIntPtr result;
  if(SendMessageTimeout(input,0x000C,IntPtr.Zero,outputPath,3,2000,out result)==IntPtr.Zero || result==UIntPtr.Zero)
   throw new InvalidOperationException("Gtuner's output filename could not be set.");
  if(!PostMessage(save,0x00F5,IntPtr.Zero,IntPtr.Zero)) throw new InvalidOperationException("Gtuner's Save Bytecode control did not accept the action.");
 }
 public static T ResolveEnabled<T>(Func<T> lookup,Func<T,bool> enabled,Action expose,int timeoutMs,string description) where T:class {
  DateTime deadline=DateTime.UtcNow.AddMilliseconds(timeoutMs);
  do {
   try {
    T candidate=lookup();
    if(candidate!=null && enabled(candidate)) return candidate;
    expose();
    candidate=lookup();
    if(candidate!=null && enabled(candidate)) return candidate;
   } catch(ElementNotAvailableException) {
    // Qt rebuilt or dismissed its menu. Reacquire on this same MTA thread.
   }
   System.Threading.Thread.Sleep(50);
  } while(DateTime.UtcNow<deadline);
  throw new TimeoutException("Gtuner command '"+description+"' did not become available within "+timeoutMs+" ms. The editor may still be loading or its menu was dismissed.");
 }
 public static void Act(IntPtr window, int expectedPid, string name, string automationId, bool expand, string outputPath, string parentMenu) {
  var task=Task.Run(delegate {
   // Acquire every UIA object on this MTA thread; do not marshal a PowerShell STA proxy.
   var root=AutomationElement.FromHandle(window);
   if(root.Current.ProcessId!=expectedPid) throw new InvalidOperationException("Programmer window identity changed.");
   Condition filter=String.IsNullOrEmpty(automationId)
    ? (Condition)new AndCondition(new PropertyCondition(AutomationElement.NameProperty,name),new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.MenuItem))
    : new PropertyCondition(AutomationElement.AutomationIdProperty,automationId);
   AutomationElement element;
   if(!String.IsNullOrEmpty(parentMenu)) {
    // Resolve/expand/invoke together. A fixed sleep between opening Compiler
    // and finding Build races both editor startup and clicks back in Apollo.
    var parentFilter=new AndCondition(new PropertyCondition(AutomationElement.NameProperty,parentMenu),new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.MenuItem));
    element=ResolveEnabled<AutomationElement>(
     delegate { if(root.Current.ProcessId!=expectedPid) throw new InvalidOperationException("Programmer window identity changed.");return root.FindFirst(TreeScope.Descendants,filter); },
     delegate(AutomationElement candidate) { return candidate.Current.IsEnabled; },
     delegate {var parent=root.FindFirst(TreeScope.Descendants,parentFilter);if(parent!=null && parent.Current.IsEnabled)((ExpandCollapsePattern)parent.GetCurrentPattern(ExpandCollapsePattern.Pattern)).Expand();},
     8000,parentMenu+" > "+automationId);
   } else element=root.FindFirst(TreeScope.Descendants,filter);
   if(element==null || (!String.IsNullOrEmpty(name) && element.Current.Name!=name) || !element.Current.IsEnabled) throw new InvalidOperationException("The expected Gtuner action changed: '"+name+"' ("+automationId+").");
   if(expand) ((ExpandCollapsePattern)element.GetCurrentPattern(ExpandCollapsePattern.Pattern)).Expand();
   else ((InvokePattern)element.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
  });
  DateTime deadline=DateTime.UtcNow.AddSeconds(30);
  bool saved=false;
  while(!task.IsCompleted && DateTime.UtcNow<deadline) {
   if(!saved && !String.IsNullOrEmpty(outputPath)) {
    IntPtr dialog=FindSaveDialog(expectedPid);
    if(dialog!=IntPtr.Zero) {SaveBytecode(dialog,outputPath);saved=true;}
   }
   System.Threading.Thread.Sleep(100);
  }
  if(!task.IsCompleted) throw new TimeoutException("Gtuner did not finish the requested UI action within 30 seconds.");
  task.GetAwaiter().GetResult();
 }
}
'@
}
function Find-Id($root,[string]$id) {
 return $root.FindFirst([System.Windows.Automation.TreeScope]::Descendants,[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::AutomationIdProperty,$id))
}
function Menu([string]$name) {
 $byName=[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::NameProperty,$name)
 $byType=[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::ControlTypeProperty,[System.Windows.Automation.ControlType]::MenuItem)
 return $script:mainWindow.FindFirst([System.Windows.Automation.TreeScope]::Descendants,[System.Windows.Automation.AndCondition]::new($byName,$byType))
}
function Ui-Action($element,[bool]$expand=$false,[string]$outputPath='') {
 if(!$element){throw 'The required Gtuner UI command was not found in the dedicated programmer window.'}
 if(!$element.Current.IsEnabled){throw "The Gtuner command '$($element.Current.Name)' ($($element.Current.AutomationId)) is disabled."}
 Emit @{event='ui_action';utc=[DateTime]::UtcNow.ToString('o');processId=$script:hostProcess.Id;name=$element.Current.Name;automationId=$element.Current.AutomationId;operation=($(if($expand){'expand'}else{'invoke'}))}
 [ApolloImportUi]::Act($script:mainHandle,$script:hostProcess.Id,$element.Current.Name,$element.Current.AutomationId,$expand,$outputPath,'')
 Start-Sleep -Milliseconds 650
}
function Compile-UiCommand([string]$outputPath) {
 # Resolve the exact Build action inside its menu on the actor's own thread.
 # No stale PowerShell UIA proxy or focus-sensitive delay crosses these steps.
 Emit @{event='ui_action';utc=[DateTime]::UtcNow.ToString('o');processId=$script:hostProcess.Id;name='Build';automationId='MainWindow.actionBuild';parentMenu='Compiler';operation='invoke'}
 [ApolloImportUi]::Act($script:mainHandle,$script:hostProcess.Id,'','MainWindow.actionBuild',$false,$outputPath,'Compiler')
}
function Open-Importer([bool]$connect) {
 $vendorDir=[IO.Path]::GetDirectoryName($GtunerPath)
 $importDir=Join-Path ([IO.Path]::GetDirectoryName($vendorDir)) 'GtunerImport'
 if($importDir -ieq $vendorDir){throw 'GtunerPath must identify the original vendor installation, not the importer copy.'}
 $importExe=Join-Path $importDir 'Gtuner.exe'
 $running=Get-Process -Name Gtuner -ErrorAction SilentlyContinue|Where-Object{$_.Path -ieq $importExe}
 if($running){throw 'Another Apollo GPC import is already using the dedicated Gtuner copy.'}
 [void][IO.Directory]::CreateDirectory($importDir)
 if(((Get-Item -LiteralPath $importDir -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0){throw 'The dedicated importer directory cannot be a junction or symlink.'}
 # Refresh the whole distribution even when only vendor headers/support files changed.
 Get-ChildItem -LiteralPath $vendorDir|Where-Object Name -ne 'Gtuner.cfg'|Copy-Item -Destination $importDir -Recurse -Force
 if((Get-FileHash -LiteralPath $GtunerPath).Hash -ne (Get-FileHash -LiteralPath $importExe).Hash){throw 'The compiler copy does not match the selected vendor executable.'}
 if($ExpectedCompilerHash -and (Get-FileHash -LiteralPath $importExe -Algorithm SHA256).Hash.ToLowerInvariant() -ne $ExpectedCompilerHash){throw 'The actual compiler changed since the reviewed compilation.'}
 if($SourcePath){
  $actualPackageHash=Package-Hash @(Source-Tree $SourcePath (Join-Path $importDir 'include'))
  if($actualPackageHash -ne $script:result.packageHash){throw 'The actual compiler headers do not match the reviewed import package.'}
 }
 $working=if($SourcePath){[IO.Path]::GetDirectoryName($SourcePath)}else{[IO.Path]::GetDirectoryName($ResultPath)}
 $connectedText=([string]$connect).ToLowerInvariant()
 $config="[Devices]`r`nauto_connect=$connectedText`r`n[Environment]`r`nlanguage=English`r`nlast_session=false`r`n[Compiler]`r`ngarbage_collect=false`r`n[FileExplorer]`r`nworking_dir=$($working.Replace('\','/'))`r`n[TestDebug]`r`nauto_devicemonitor=false`r`nauto_computervision=false`r`n[KMGCapture]`r`nauto_capture=false`r`n"
 [IO.File]::WriteAllText((Join-Path $importDir 'Gtuner.cfg'),$config,$utf8)
 $start=[Diagnostics.ProcessStartInfo]::new()
 $start.FileName=$importExe
 $start.WorkingDirectory=$importDir
 $start.UseShellExecute=$false
 $start.CreateNoWindow=$true
 $start.WindowStyle=[Diagnostics.ProcessWindowStyle]::Hidden
 if($SourcePath){$start.Arguments='"'+$SourcePath+'"'}
 $script:hostProcess=[Diagnostics.Process]::Start($start)
 $script:result.programmerReleased=$false
 $script:result.programmerPid=$script:hostProcess.Id
 $script:result.programmerPath=$importExe
 $script:result.programmerCreationFileTime=$script:hostProcess.StartTime.ToFileTimeUtc().ToString()
 Emit @{event='host_started';processId=$script:hostProcess.Id;processPath=$importExe;creationFileTime=$script:result.programmerCreationFileTime;action=$Action}
 [ApolloImportUi]::ProtectProcess($script:hostProcess.Handle)
 $deadline=[DateTime]::UtcNow.AddSeconds(20)
 while([DateTime]::UtcNow -lt $deadline){
  if($script:hostProcess.HasExited){throw 'The Gtuner import process exited during startup.'}
  $handle=[ApolloImportUi]::FindMain($script:hostProcess.Id)
  if($handle -ne [IntPtr]::Zero){
   [void][ApolloImportUi]::ShowWindowAsync($handle,4)
   $script:mainHandle=$handle
   $script:mainWindow=[System.Windows.Automation.AutomationElement]::FromHandle($handle)
   if($script:mainWindow.Current.AutomationId -eq 'MainWindow'){break}
  }
  Start-Sleep -Milliseconds 200
 }
 if(!$script:mainWindow){throw 'Gtuner did not expose its public importer window.'}
 Start-Sleep -Milliseconds 800
 $script:result.compilerVersion=[Diagnostics.FileVersionInfo]::GetVersionInfo($importExe).FileVersion
 $script:result.compilerHash=(Get-FileHash -LiteralPath $importExe -Algorithm SHA256).Hash.ToLowerInvariant()
 $script:result.compilerGarbageCollection=$false
}
function Compile-Source {
 # Preserve every reviewed artifact. Gtuner's raw GBC bytes can vary across builds
 # of identical source, headers and compiler; their SHA is an artifact identity.
 $buildDir=Join-Path ([IO.Path]::GetDirectoryName($SourcePath)) ('compiled/'+[Guid]::NewGuid().ToString('N'))
 [void][IO.Directory]::CreateDirectory($buildDir)
 $archive=Join-Path $buildDir ([IO.Path]::GetFileNameWithoutExtension($SourcePath)+'.gbc')
 # Use Gtuner's default adjacent output filename, then archive the result. Its
 # native dialog caches filename selection; changing to a different directory
 # through WM_SETTEXT alone is not a reliable file-dialog navigation API.
 $bytecode=[IO.Path]::ChangeExtension($SourcePath,'.gbc')
 if(Test-Path -LiteralPath $bytecode){
  [void](Assert-Regular $bytecode)
  Remove-Item -LiteralPath $bytecode -Force
 }
 Compile-UiCommand $bytecode
 $deadline=[DateTime]::UtcNow.AddSeconds(20)
 $size=-1L
 while([DateTime]::UtcNow -lt $deadline){
  if(Test-Path -LiteralPath $bytecode){
   $file=Assert-Regular $bytecode
   if($file.Length -gt 0 -and $file.Length -eq $size){break}
   $size=$file.Length
  }
  Start-Sleep -Milliseconds 250
 }
 if(!(Test-Path -LiteralPath $bytecode) -or (Get-Item -LiteralPath $bytecode).Length -le 0){throw 'Gtuner did not produce bytecode. Compilation failed or timed out; inspect the source in Gtuner for its compiler diagnostics.'}
 $bytes=[IO.File]::ReadAllBytes($bytecode)
 if($bytes.Length -gt 1048576){throw 'Gtuner produced an unexpectedly large artifact.'}
 $script:result.compileConfirmed=$true
 [IO.File]::WriteAllBytes($archive,$bytes)
 $script:result.bytecodePath=$archive
 $script:result.bytecodeHash=Hash-Bytes $bytes
 $script:result.bytecodeBytes=$bytes.Length
 [IO.File]::SetAttributes($archive,[IO.FileAttributes]::ReadOnly)
 if($Action -eq 'Compile'){
  $approval=[ordered]@{sourceHash=$script:result.sourceHash;packageHash=$script:result.packageHash;compilerHash=$script:result.compilerHash;compilerGarbageCollection=$false;bytecodeHash=$script:result.bytecodeHash;bytecodePath=$archive}
  [IO.File]::WriteAllText((Join-Path ([IO.Path]::GetDirectoryName($SourcePath)) 'compile-approval.json'),($approval|ConvertTo-Json),$utf8)
 }
 $script:result.diagnostics="Gtuner generated $($bytes.Length) bytes of bytecode from the prepared source. Compiler warning/error text is not exposed by this Gtuner accessibility control."
 Emit @{event='compiled';bytecodeBytes=$bytes.Length;bytecodeHash=$script:result.bytecodeHash}
}
function Read-Slots {
 $status=Find-Id $script:mainWindow 'MainWindow.statusBar'
 $statusText=(@($status.FindAll([System.Windows.Automation.TreeScope]::Children,[System.Windows.Automation.Condition]::TrueCondition)|ForEach-Object{$_.Current.Name}) -join ' ')
 $firmware=[regex]::Match($statusText,'Titan Two\s*\((\d+\.\d+\.\d+\.\d+)\)')
 if(!$firmware.Success){return $null}
 $bar=Find-Id $script:mainWindow 'MainWindow.toolBarDeviceSelector'
 $selector=$bar.FindFirst([System.Windows.Automation.TreeScope]::Children,[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::ControlTypeProperty,[System.Windows.Automation.ControlType]::ComboBox))
 $selectorValue=$selector.GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern).Current.Value
 if($selectorValue -notmatch 'Titan Two'){return $null}
 $deviceFingerprint=Hash-Text ($selectorValue+'|'+$firmware.Groups[1].Value)
 $dock=Find-Id $script:mainWindow 'MainWindow.dockDeviceMemorySlots'
 $frames=@($dock.FindAll([System.Windows.Automation.TreeScope]::Descendants,[System.Windows.Automation.Condition]::TrueCondition)|Where-Object{$_.Current.AutomationId.EndsWith('.MST2SlotFrame')})
 $slots=[Collections.Generic.List[object]]::new()
 $seen=[Collections.Generic.HashSet[int]]::new()
 foreach($frame in $frames){
  $children=@($frame.FindAll([System.Windows.Automation.TreeScope]::Children,[System.Windows.Automation.Condition]::TrueCondition))
  $numberControl=$children|Where-Object{$_.Current.AutomationId.EndsWith('.MST2SlotNumber')}|Select-Object -First 1
  $number=0
  if(!$numberControl -or ![int]::TryParse($numberControl.Current.Name,[ref]$number) -or $number -lt 1 -or $number -gt 9){continue}
  if(!$seen.Add($number)){throw 'Gtuner reported duplicate slot numbers.'}
  $titleControl=$children|Where-Object{$_.Current.AutomationId.EndsWith('.MST2BytecodeInfoA')}|Select-Object -First 1
  $infoControl=$children|Where-Object{$_.Current.AutomationId.EndsWith('.MST2BytecodeInfoB')}|Select-Object -First 1
  $title=if($titleControl){$titleControl.Current.Name}else{''}
  $info=if($infoControl){$infoControl.Current.Name}else{''}
  $other=@($children|Where-Object{$_.Current.AutomationId -notmatch '\.(MST2SlotNumber|MST2BytecodeIcon|MST2BytecodeInfoA|MST2BytecodeInfoB)$'})
  $translator=if($other.Count){$null}else{$false}
  $state=if(!$title){'unknown'}elseif($title -ceq 'Empty'){'empty'}else{'occupied'}
  $fingerprint=Hash-Text ($deviceFingerprint+'|'+$number+'|'+$state+'|'+$title+'|'+$info+'|'+[string]$translator)
  $slots.Add([ordered]@{number=$number;status=$state;title=$title;info=$info;fingerprint=$fingerprint;hasTranslator=$translator})
 }
 for($number=1;$number -le 9;$number++){
  if(!$seen.Contains($number)){$slots.Add([ordered]@{number=$number;status=($(if($number -ge 4 -and $seen.Count -eq 3){'unavailable'}else{'unknown'}));title='';info='';fingerprint='';hasTranslator=$null})}
 }
 return [ordered]@{device=[ordered]@{vid='2508';pid='0032';firmware=$firmware.Groups[1].Value;fingerprint=$deviceFingerprint};slots=@($slots|Sort-Object { $_.number })}
}
function Wait-Slots {
 $deadline=[DateTime]::UtcNow.AddSeconds(15)
 while([DateTime]::UtcNow -lt $deadline){
  $snapshot=Read-Slots
  if($snapshot -and @($snapshot.slots|Where-Object{$_.number -le 3 -and $_.status -in 'empty','occupied'}).Count -eq 3){return $snapshot}
  Start-Sleep -Milliseconds 250
 }
 throw 'Gtuner did not report fresh Titan memory slots. Disconnect other Titan applications and try again.'
}
function Store-Slots($snapshot){$script:result.device=$snapshot.device;$script:result.slots=$snapshot.slots;$script:result.slotVerification='reported'}
function Close-Importer {
 if($script:hostProcess -and !$script:hostProcess.HasExited){
  if($script:mainHandle -ne [IntPtr]::Zero){[void][ApolloImportUi]::PostMessage($script:mainHandle,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)}
  if(!$script:hostProcess.WaitForExit(1800)){$script:hostProcess.Kill();if(!$script:hostProcess.WaitForExit(1000)){throw 'The owned Gtuner programmer has not exited.'}}
 }
 $script:result.programmerReleased=$true
 $script:hostProcess=$null
 $script:mainWindow=$null
 $script:mainHandle=[IntPtr]::Zero
}
function Program-Source {
 if(!$ExpectedSourceHash -or !$ExpectedPackageHash -or !$ExpectedBytecodeHash -or !$ExpectedCompilerHash -or !$ExpectedSlotFingerprint){throw 'Programming requires the reviewed source, package, bytecode, compiler hashes and target-slot fingerprint.'}
 $snapshot=Wait-Slots
 Store-Slots $snapshot
 $target=Assert-TargetSlot $snapshot
 $source=[IO.File]::ReadAllText($SourcePath)
 $metadata=[regex]::Match($source,'(?m)^\s*#pragma\s+METAINFO\s*\(\s*"([^"\r\n]+)"\s*,\s*(\d+)\s*,\s*(\d+)\s*,')
 if(!$metadata.Success){throw 'Add a literal #pragma METAINFO(name, major, minor, author) so the deployed program can be verified by its reported title.'}
 $expectedTitle=$metadata.Groups[1].Value+' v'+$metadata.Groups[2].Value+'.'+([int]$metadata.Groups[3].Value).ToString('00')
 if($AllowReplace -and $expectedTitle -ceq $target.title){throw 'Replacement requires a distinct new METAINFO title so an unchanged old slot cannot be mistaken for a completed install.'}
 Ui-Action (Menu 'File') $true
 Ui-Action (Find-Id $script:mainWindow 'MainWindow.actionInstall') $true
 # Slot metadata can arrive before the editor's Install To actions finish
 # enabling. Wait only for the requested command; never invoke a disabled one.
 $install=$null
 $installReadyDeadline=[DateTime]::UtcNow.AddSeconds(5)
 do {
  $install=Menu ('Memory Slot '+$Slot)
  if($install -and $install.Current.IsEnabled){break}
  Start-Sleep -Milliseconds 100
 } while([DateTime]::UtcNow -lt $installReadyDeadline)
 if(!$install -or !$install.Current.IsEnabled){throw 'Gtuner disabled installation to the chosen slot.'}
 # Recheck the entire import and target immediately before the one mutating UI action.
 [void](Verify-Package $SourcePath (Join-Path ([IO.Path]::GetDirectoryName($GtunerPath)) 'include'))
 $actualInclude=Join-Path ([IO.Path]::GetDirectoryName($script:result.programmerPath)) 'include'
 if((Package-Hash @(Source-Tree $SourcePath $actualInclude)) -ne $ExpectedPackageHash){throw 'The actual compiler headers changed before installation.'}
 $latest=Read-Slots
 Assert-SnapshotUnchanged $snapshot $latest
 [void](Assert-TargetSlot $latest)
 Archive-Replacement $latest $expectedTitle
 $script:programmingUncertain=$true
 # If the supervising app exits during a write, allow the vendor programmer to finish.
 [ApolloImportUi]::SetKillOnClose($false)
 Emit @{event='programming_started';slot=$Slot;processId=$script:hostProcess.Id}
 Ui-Action $install
 $deadline=[DateTime]::UtcNow.AddSeconds(25)
 while([DateTime]::UtcNow -lt $deadline){
  $after=Read-Slots
  if($after -and $after.device.fingerprint -eq $snapshot.device.fingerprint){
   $installed=$after.slots|Where-Object { $_.number -eq $Slot }
   if($installed.status -eq 'occupied' -and $installed.title -ceq $expectedTitle){
    foreach($before in $snapshot.slots|Where-Object{$_.number -ne $Slot}){
     if(($after.slots|Where-Object { $_.number -eq $before.number }).fingerprint -ne $before.fingerprint){throw 'Another slot changed during installation; inspect the device before proceeding.'}
    }
    $script:programmingUncertain=$false
    [ApolloImportUi]::SetKillOnClose($true)
    Store-Slots $after
    $script:result.programmedSlot=$Slot
    $script:result.slotVerification='reported-title-after-install'
    if($AllowReplace){$script:result.replacement.afterSnapshot=$after;$script:result.replacement.verification='reported-title-after-install'}
    return
   }
  }
  Start-Sleep -Milliseconds 250
 }
 throw 'Installation completion could not be verified. Gtuner was left open so a possible write is not interrupted. Inspect the target slot before retrying.'
}
try {
 $GtunerPath=Full-Path $GtunerPath
 $ResultPath=Full-Path $ResultPath
 [void](Assert-Regular $GtunerPath)
 [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($ResultPath))
 if($SourcePath){$SourcePath=Full-Path $SourcePath}
 Assert-ReplacementArguments
 $vendorInclude=Join-Path ([IO.Path]::GetDirectoryName($GtunerPath)) 'include'
 if($Action -eq 'Prepare'){
  [void](Prepare-Source $SourcePath $vendorInclude)
  $script:result.message='Source and includes prepared for the Titan Two compiler.'
 }else{
  if($Action -eq 'ProgramSlot' -and (!$ExpectedSourceHash -or !$ExpectedPackageHash -or !$ExpectedBytecodeHash -or !$ExpectedCompilerHash -or !$ExpectedSlotFingerprint)){throw 'Programming requires the reviewed source, package, bytecode, compiler hashes and target-slot fingerprint.'}
  if($Action -ne 'InspectSlots'){[void](Verify-Package $SourcePath $vendorInclude)}
  if($Action -eq 'ProgramSlot'){Verify-CompileApproval}
  Lock-Importer
  Initialize-Ui
  Open-Importer ($Action -eq 'InspectSlots')
  if($Action -ne 'InspectSlots'){Compile-Source}
  if($Action -eq 'ProgramSlot'){
   # Compilation always happens offline. A second, clean process gets device access.
   Close-Importer
   Open-Importer $true
  }
  if($Action -eq 'InspectSlots'){Store-Slots (Wait-Slots);$script:result.message='Read the Titan memory slots through the dedicated programmer.'}
  elseif($Action -eq 'ProgramSlot'){Program-Source;$script:result.message='Installed and verified the program title in slot '+$Slot+'.'}
  else{$script:result.message='GPC compilation succeeded; bytecode is ready for installation.'}
 }
 $script:result.success=$true
}catch{
 $script:result.message=$_.Exception.Message
 if(!$script:result.diagnostics){$script:result.diagnostics=$_.Exception.Message}
 Emit @{event='error';message=$_.Exception.Message}
}finally{
 if($script:hostProcess -and !$script:hostProcess.HasExited){
  if($script:programmingUncertain){
   $script:result.programmingUncertain=$true
   $script:result.retainedProgrammerPid=$script:hostProcess.Id
   $script:result.retainedProgrammerCreationFileTime=$script:hostProcess.StartTime.ToFileTimeUtc().ToString()
  }else{
   try{
    Close-Importer
   }catch{}
  }
 }elseif($script:hostProcess){$script:result.programmerReleased=$true}
 if($script:lock){try{$script:lock.ReleaseMutex()}catch{};$script:lock.Dispose()}
 if($ResultPath){
  try{[IO.File]::WriteAllText($ResultPath,($script:result|ConvertTo-Json -Depth 12),$utf8)}catch{Emit @{event='result_write_failed';message=$_.Exception.Message}}
 }
 Emit $script:result
}
if(!$script:result.success){exit 1}
