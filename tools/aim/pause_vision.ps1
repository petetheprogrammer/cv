$ErrorActionPreference='Stop'
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
$processes=@(Get-Process -Name Apollo -ErrorAction SilentlyContinue)
if($processes.Count -eq 0){Write-Output 'Apollo is not running.';exit 0}
if($processes.Count -ne 1){throw 'Multiple Apollo instances; cannot identify which vision worker to pause.'}
$owner=New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ProcessIdProperty,$processes[0].Id)
$id=New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::AutomationIdProperty,'QApplication.apolloWindow')
$both=New-Object System.Windows.Automation.AndCondition($owner,$id)
$main=[System.Windows.Automation.AutomationElement]::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children,$both)
if(-not $main){throw 'Apollo main window is unavailable.'}
$prefix='QApplication.apolloWindow.computerVisionDock.cvPanelScroll.qt_scrollarea_viewport.cvWindow.'
function Find-CvControl($name){
 $condition=New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::AutomationIdProperty,($prefix+$name))
 return $main.FindFirst([System.Windows.Automation.TreeScope]::Descendants,$condition)
}
$stop=Find-CvControl 'cvStop'
if(-not $stop){throw 'Cannot locate Stop vision.'}
if($stop.Current.IsEnabled){
 ([System.Windows.Automation.InvokePattern]$stop.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern)).Invoke()
}
for($attempt=0;$attempt -lt 40;$attempt++){
 $status=Find-CvControl 'cvStatus'
 if($status -and $status.Current.Name -match 'Vision is off|Capture stopped|Stopped|Choose a (capture|source)|Capture is off'){
  Write-Output $status.Current.Name;exit 0
 }
 $captureCondition=New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::AutomationIdProperty,'QApplication.apolloWindow.captureDock.cvCapturePanel.cvStartCapture')
 $startCapture=$main.FindFirst([System.Windows.Automation.TreeScope]::Descendants,$captureCondition)
 if($startCapture -and $startCapture.Current.IsEnabled -and -not (Find-CvControl 'cvStop').Current.IsEnabled){
  Write-Output 'Apollo capture/vision is stopped.';exit 0
 }
 Start-Sleep -Milliseconds 200
}
throw 'Apollo did not confirm vision stopped within eight seconds.'
