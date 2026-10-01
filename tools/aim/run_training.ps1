param(
 [Parameter(Mandatory=$true)][string]$PythonPath,
 [Parameter(Mandatory=$true)][string]$DataPath,
 [Parameter(Mandatory=$true)][string]$OutputPath,
 [string]$TargetClass='enemy',
 [string]$Weights='',
 [ValidateRange(1,1000)][int]$Epochs=60,
 [ValidateRange(0,1000)][int]$Patience=15,
 [ValidateSet('auto','AdamW','SGD')][string]$Optimizer='auto',
 [ValidateRange(0.0000001,0.1)][double]$LearningRate=0.01,
 [ValidateSet(320,416,512,640,800,960)][int]$Size=640,
 [ValidateRange(1,64)][int]$Batch=8,
 [ValidateRange(0,1)][double]$Mosaic=0,
 [ValidateSet('letterbox','stretch')][string]$Preprocessing='letterbox'
)
$ErrorActionPreference='Stop'
$repository=Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$PythonPath=(Resolve-Path -LiteralPath $PythonPath).Path
$DataPath=(Resolve-Path -LiteralPath $DataPath).Path
$OutputPath=[IO.Path]::GetFullPath($OutputPath)
if(Test-Path -LiteralPath $OutputPath){throw 'Use a new training output directory.'}
$recordPath=$OutputPath+'-process.json'
if(!$Weights){$Weights=Join-Path $repository '.deps/ApolloTraining/models/yolov8n.pt'}
$started=[DateTime]::UtcNow.ToString('o')
$env:YOLO_CONFIG_DIR=$OutputPath+'-settings'
$null=New-Item -ItemType Directory -Force -Path $env:YOLO_CONFIG_DIR
$null=New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Weights)
$env:YOLO_AUTOINSTALL='false'
Set-Location -LiteralPath $repository
try {
 & $PythonPath -u (Join-Path $PSScriptRoot 'train.py') --data $DataPath --output $OutputPath --target-class $TargetClass --weights $Weights --epochs $Epochs --patience $Patience --optimizer $Optimizer --learning-rate $LearningRate.ToString([Globalization.CultureInfo]::InvariantCulture) --size $Size --batch $Batch --mosaic $Mosaic --preprocessing $Preprocessing
 $code=$LASTEXITCODE
} catch {
 $code=1
 [Console]::Error.WriteLine($_.Exception.Message)
}
$record=[ordered]@{startedUtc=$started;finishedUtc=[DateTime]::UtcNow.ToString('o');exitCode=$code;output=$OutputPath}
[IO.File]::WriteAllText($recordPath,($record|ConvertTo-Json),[Text.UTF8Encoding]::new($false))
exit $code
