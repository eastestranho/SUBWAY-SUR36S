# SUBWAY SUR36S builder (Windows). Takes your APK from apk\ and makes result\ (the port folder and
# PortMaster's launcher), for dArkOS (and its variants) or Arch R (beta).
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$root = Split-Path -Parent $PSScriptRoot
$WANT = '3e5a7b7059fa148333d92bf55437145a96c11f61158d85c769e5e55c2936c417'

Write-Host ''
Write-Host '  SUBWAY SUR36S - Subway Surfers 1.78 for R36S handhelds (PortMaster)'
Write-Host '  ===================================================================='
Write-Host ''
$apks = @(Get-ChildItem -Path (Join-Path $root 'apk') -Filter '*.apk' -File -ErrorAction SilentlyContinue)
if ($apks.Count -eq 0) { Write-Host '  ERROR: no .apk in the apk folder. Put your Subway Surfers APK there (1.78.0 recommended).'; exit 1 }
$apk = $apks[0]
Write-Host "  APK: $($apk.Name)  ($([math]::Round($apk.Length / 1MB, 1)) MB)"
Write-Host ''
Write-Host '  Build for:'
Write-Host '    1) dArkOS (and its variants: dArkOSRE, ...)'
Write-Host '    2) Arch R (and Arch-based systems)  [BETA: not tested on a console yet]'
Write-Host ''
$choice = if ($env:SS_BUILD_FOR) { $env:SS_BUILD_FOR } else { '' }
while ($choice -ne '1' -and $choice -ne '2') { $choice = (Read-Host '  Choose 1 or 2').Trim() }
$platform = if ($choice -eq '1') { 'darkos' } else { 'archr' }

$result = Join-Path $root 'result'
$game = Join-Path $result 'subwaysurf'
if (Test-Path $result) { Remove-Item -Recurse -Force $result }
New-Item -ItemType Directory -Force $result | Out-Null
Copy-Item -Recurse (Join-Path $root 'port\subwaysurf') $game
Copy-Item (Join-Path $root 'port\Subway Surfers.sh') $result

Write-Host ''
Write-Host '  Extracting the game libraries from your APK...'
$zip = [System.IO.Compression.ZipFile]::OpenRead($apk.FullName)
try {
    $libs = @($zip.Entries | Where-Object { $_.FullName -like 'lib/armeabi-v7a/*.so' })
    $names = $libs | ForEach-Object { $_.Name }
    if (-not ($names -contains 'libunity.so') -or -not ($names -contains 'libmono.so')) {
        Write-Host '  ERROR: this APK has no lib/armeabi-v7a/libunity.so + libmono.so (it must be the armeabi-v7a, Unity Mono APK).'
        Remove-Item -Recurse -Force $result; exit 1
    }
    $lib = Join-Path $game 'lib'
    New-Item -ItemType Directory -Force $lib | Out-Null
    foreach ($e in $libs) { [System.IO.Compression.ZipFileExtensions]::ExtractToFile($e, (Join-Path $lib $e.Name), $true) }
} finally { $zip.Dispose() }
$got = (Get-FileHash -Algorithm SHA256 (Join-Path $game 'lib\libunity.so')).Hash.ToLower()
if ($got -eq $WANT) { Write-Host '  libunity.so: Unity 5.5.1f1 from Subway Surfers 1.78 (ok)' }
else { Write-Host '  NOTE: this is not the 1.78 APK this port was tested on. Other 32-bit (armeabi-v7a) Unity Mono versions may build and run, WITH NO GUARANTEED COMPATIBILITY: some controls or menu fixes may not work.' }

Write-Host '  Copying the APK...'
Copy-Item $apk.FullName (Join-Path $game 'base.apk')
$utf8 = New-Object System.Text.UTF8Encoding($false)
$json = "{`n  `"package`": `"com.kiloo.subwaysurf`",`n  `"version_code`": 132,`n  `"version_name`": `"1.78.0`",`n  `"min_sdk`": 14,`n  `"target_sdk`": 22,`n  `"meta_data`": {`"unityplayer.ForwardNativeEventsToDalvik`": `"true`"},`n  `"apk`": `"base.apk`",`n  `"source`": `"apk`",`n  `"abi`": `"armeabi-v7a`",`n  `"backend`": `"mono`",`n  `"unity_version`": `"5.5.1f1`"`n}`n"
[System.IO.File]::WriteAllText((Join-Path $game 'android_package.json'), $json, $utf8)
[System.IO.File]::WriteAllText((Join-Path $game 'platform.txt'), "$platform`n", $utf8)
[System.IO.File]::WriteAllText((Join-Path $game '.ready'), '', $utf8)

Write-Host ''
Write-Host "  Done: result\ is ready for $(if ($platform -eq 'darkos') { 'dArkOS' } else { 'Arch R (BETA)' })."
Write-Host '  Copy everything inside result\ ("Subway Surfers.sh" and the subwaysurf folder) to the ports'
Write-Host '  folder of your SD card (for example EASYROMS\ports or roms/ports), then start it from Ports.'
