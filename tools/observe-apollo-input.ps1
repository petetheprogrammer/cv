# Opt-in read-only UI observation of one Apollo process. No generated input.
param(
    [Parameter(Mandatory=$true)][int]$ApolloProcessId,
    [Parameter(Mandatory=$true)][string]$OutputPath,
    [ValidateRange(1,300)][int]$Seconds=120
)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
$process=Get-Process -Id $ApolloProcessId
if($process.ProcessName -ne 'Apollo'){throw 'The selected process is not Apollo.'}
$window=[System.Windows.Automation.AutomationElement]::FromHandle($process.MainWindowHandle)
if($window.Current.ProcessId -ne $ApolloProcessId){throw 'Apollo window ownership mismatch.'}
$controls=[ordered]@{}
$prefix='QApplication.apolloWindow.workspace.'
foreach($name in @('connectionCard.connectionStatus','controllerCard.inputStatus','controllerCard.controllerButtons','controllerCard.axis0','controllerCard.axis1','controllerCard.axis2','controllerCard.axis3','controllerCard.axis4','controllerCard.axis5')) {
    $condition=[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::AutomationIdProperty,$prefix+$name)
    $element=$window.FindFirst([System.Windows.Automation.TreeScope]::Descendants,$condition)
    if(!$element){throw "Apollo control unavailable: $name"}
    $controls[$name.Split('.')[-1]]=$element
}
$OutputPath=[IO.Path]::GetFullPath($OutputPath)
if(Test-Path -LiteralPath $OutputPath){throw 'Observation output already exists.'}
$writer=[IO.StreamWriter]::new($OutputPath,$false,[Text.UTF8Encoding]::new($false))
$started=[DateTime]::UtcNow
$deadline=$started.AddSeconds($Seconds)
$previous=''
try {
    while([DateTime]::UtcNow -lt $deadline -and !$process.HasExited -and !(Test-Path -LiteralPath ($OutputPath+'.stop'))) {
        $values=[ordered]@{}
        foreach($entry in $controls.GetEnumerator()){$values[$entry.Key]=$entry.Value.Current.Name}
        $encoded=$values|ConvertTo-Json -Compress
        if($encoded -ne $previous) {
            $record=[ordered]@{utc=[DateTime]::UtcNow.ToString('o');elapsedMs=[int]([DateTime]::UtcNow-$started).TotalMilliseconds;values=$values}
            $writer.WriteLine(($record|ConvertTo-Json -Compress));$writer.Flush();$previous=$encoded
        }
        Start-Sleep -Milliseconds 40
    }
} finally {$writer.Dispose()}
