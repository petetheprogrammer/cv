param([Parameter(Mandatory=$true)][string]$BundleRoot)
$ErrorActionPreference='Stop'
$repo=Split-Path -Parent $PSScriptRoot
$bundle=(Resolve-Path -LiteralPath $BundleRoot).Path
$manifest=Get-Content -Raw -LiteralPath (Join-Path $bundle 'compiled-python.json') | ConvertFrom-Json
if($manifest.schema -ne 2 -or $manifest.python -ne '3.12' -or $manifest.platform -ne 'win_amd64'){throw 'Unsupported embedded Python distribution.'}
$exe='python-runtime/apollo_python.exe'
if($manifest.executable.file -cne $exe -or (Get-FileHash -LiteralPath (Join-Path $bundle $exe)).Hash.ToLowerInvariant() -cne $manifest.executable.sha256){throw 'Embedded Python executable integrity mismatch.'}
$buildInputs=@('tools/build-protected-python.py','tools/embedded-python/launcher.c','tools/embedded-python/bootstrap.py')
if(@($manifest.buildInputs.PSObject.Properties).Count -ne $buildInputs.Count){throw 'Embedded launcher build input list mismatch.'}
foreach($path in $buildInputs){
    if((Get-FileHash -LiteralPath (Join-Path $repo $path)).Hash.ToLowerInvariant() -cne $manifest.buildInputs.$path){throw 'Embedded launcher source revision mismatch.'}
}
foreach($path in @($bundle,(Join-Path $bundle 'python-runtime'),(Join-Path $bundle $exe),(Join-Path $bundle 'compiled-python.json'))){
    if((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Embedded runtime must not use filesystem links.'}
}
$expected=@{}
foreach($pair in @(@('python/apollo_cv','python/apollo_cv'),@('tools/titan','titan'),@('tools/cv','cv'),@('tools/support','support'))){
    foreach($source in Get-ChildItem -LiteralPath (Join-Path $repo $pair[0]) -Filter '*.py' -File){
        if($pair[1] -eq 'cv' -and $source.Name -ne 'worker.py'){continue}
        $expected[$pair[1]+'/'+$source.BaseName.Replace('-','_')+'.py']=$pair[0]+'/'+$source.Name
    }
}
foreach($name in @('minecraft_fishing','frame_diagnostic','rectangle_detection','detection_recording','mlb_auto_swing','aim_engine','green_meter')){
    $folder=if($name -in @('mlb_auto_swing','aim_engine','green_meter')){'distribution/customer-scripts'}else{'scripts/cv'}
    $expected['scripts/cv/'+$name+'.py']=$folder+'/'+$name+'.py'
}
if(@($manifest.modules).Count -ne $expected.Count){throw 'Incomplete compiled module manifest.'}
$seen=@{}
foreach($record in $manifest.modules){
    if(!$expected.ContainsKey($record.file) -or $seen.ContainsKey($record.file) -or $record.source -cne $expected[$record.file]){throw 'Unexpected compiled module/source.'}
    $seen[$record.file]=$true
    $name=[IO.Path]::GetFileNameWithoutExtension($record.file)
    $module=if($record.file.StartsWith('python/apollo_cv/')){if($name -eq '__init__'){'apollo_cv'}else{'apollo_cv.'+$name}}else{$name}
    if($record.module -cne $module -or (Get-FileHash -LiteralPath (Join-Path $repo $record.source) -Algorithm SHA256).Hash.ToLowerInvariant() -cne $record.sourceSha256){throw 'Embedded module identity/source revision mismatch.'}
}
foreach($folder in @('python/apollo_cv','scripts/cv','titan','cv','support')){
    $path=Join-Path $bundle $folder
    if(!(Test-Path -LiteralPath $path)){continue} # Empty logical module folders need not survive installation.
    if((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Linked Apollo module folder.'}
    $entries=@(Get-ChildItem -LiteralPath $path -Recurse -Force)
    if($entries | Where-Object {($_.Attributes -band [IO.FileAttributes]::ReparsePoint) -or (!$_.PSIsContainer -and $_.Extension -in @('.py','.pyc','.pyd','.c','.cpp','.h','.pdb','.o','.obj','.a','.lib'))}){throw 'Loose Apollo modules, generated code or filesystem links remain in customer modules.'}
}
Write-Output ('Embedded Python distribution: '+$expected.Count+' source-checked modules in one worker EXE; no loose Apollo Python modules.')
