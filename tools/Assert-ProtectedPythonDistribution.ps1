param([Parameter(Mandatory=$true)][string]$BundleRoot)
$ErrorActionPreference='Stop'
$repo=Split-Path -Parent $PSScriptRoot
$bundle=(Resolve-Path -LiteralPath $BundleRoot).Path
$manifest=Get-Content -Raw -LiteralPath (Join-Path $bundle 'compiled-python.json') | ConvertFrom-Json
if($manifest.schema -ne 1 -or $manifest.python -ne '3.12' -or $manifest.platform -ne 'win_amd64'){throw 'Unsupported compiled Python distribution.'}
$expected=@{}
foreach($pair in @(@('python/apollo_cv','python/apollo_cv'),@('tools/titan','titan'),@('tools/cv','cv'),@('tools/support','support'))){
    foreach($source in Get-ChildItem -LiteralPath (Join-Path $repo $pair[0]) -Filter '*.py' -File){
        if($pair[1] -eq 'cv' -and $source.Name -ne 'worker.py'){continue}
        $expected[$pair[1]+'/'+$source.BaseName.Replace('-','_')+'.pyd']=$pair[0]+'/'+$source.Name
    }
}
foreach($name in @('minecraft_fishing','frame_diagnostic','rectangle_detection','detection_recording','mlb_auto_swing','aim_engine','green_meter')){
    $folder=if($name -in @('mlb_auto_swing','aim_engine','green_meter')){'distribution/customer-scripts'}else{'scripts/cv'}
    $expected['scripts/cv/'+$name+'.pyd']=$folder+'/'+$name+'.py'
}
if(@($manifest.modules).Count -ne $expected.Count){throw 'Incomplete compiled module manifest.'}
$seen=@{}
foreach($record in $manifest.modules){
    if(!$expected.ContainsKey($record.file) -or $seen.ContainsKey($record.file) -or $record.source -cne $expected[$record.file]){throw 'Unexpected compiled module/source.'}
    $seen[$record.file]=$true
    $target=Join-Path $bundle $record.file
    if((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant() -cne $record.sha256 -or
       (Get-FileHash -LiteralPath (Join-Path $repo $record.source) -Algorithm SHA256).Hash.ToLowerInvariant() -cne $record.sourceSha256){throw 'Compiled module integrity/source revision mismatch.'}
}
foreach($folder in @('python/apollo_cv','scripts/cv','titan','cv','support')){
    $path=Join-Path $bundle $folder
    $entries=@(Get-ChildItem -LiteralPath $path -Recurse -Force)
    if($entries | Where-Object {($_.Attributes -band [IO.FileAttributes]::ReparsePoint) -or (!$_.PSIsContainer -and $_.Extension -in @('.py','.pyc','.c','.cpp','.h','.pdb'))}){throw 'Readable/generated Apollo code or filesystem links remain in customer modules.'}
    foreach($file in $entries | Where-Object {!$_.PSIsContainer -and $_.Extension -eq '.pyd'}){
        $relative=$file.FullName.Substring($bundle.Length+1).Replace('\','/')
        if(!$expected.ContainsKey($relative)){throw 'Unexpected compiled module in customer bundle.'}
    }
}
Write-Output ('Compiled Python distribution: '+$expected.Count+' source-checked Windows CPython 3.12 modules; no Apollo Python sources.')
