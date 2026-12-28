# Run on a disposable Windows CI worker only. Exercises the real all-users registration.
$ErrorActionPreference = 'Stop'
$project = Get-Content -Raw _build/generated/project-build.json | ConvertFrom-Json
$exe = "$($project.executable).exe"
$setup = (Get-Item '_build/installer/*.exe').FullName
$key = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\io.github.birdie-github.NotQuiteRSS_is1'
if (Test-Path $key) { throw 'Existing installation on test machine' }
$root = Join-Path $env:RUNNER_TEMP "Test RSS Пример $([guid]::NewGuid())"
$normal = "$root\Normal"
$portable = "$root\Portable"
$stage = "$root\stage"
New-Item -ItemType Directory "$stage\old", "$stage\resources\styles" | Out-Null
'old' | Set-Content "$stage\$exe"
'old' | Set-Content "$stage\old\obsolete.dll"
'old' | Set-Content "$stage\resources\styles\retired.qss"
python scripts/build-windows-installer.py --stage $stage --output "$root\previous"
if ($LASTEXITCODE) { throw 'Could not compile fixture' }
$previous = (Get-Item "$root\previous\*.exe").FullName

function Invoke-Installer($Program, $Options, [switch]$ShouldFail) {
    $log = "$root\$([guid]::NewGuid()).log"
    $process = Start-Process -FilePath $Program -Wait -PassThru -ArgumentList (
        "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG=""$log"" $Options")
    if (($process.ExitCode -ne 0) -ne $ShouldFail.IsPresent) {
        Get-Content $log -Tail 60
        throw "Unexpected exit code $($process.ExitCode) running $Program $Options"
    }
}

function Assert-Content($Path, $Expected) {
    if ((Get-Content -Raw -LiteralPath $Path).Trim() -ne $Expected) { throw "Changed $Path" }
}

$all = "/ALLUSERS /DIR=""$normal"""
$user = "/CURRENTUSER /DIR=""$portable"""
Invoke-Installer $previous $user
if ((Test-Path $key) -or (Test-Path "$portable\unins*") -or
    !(Test-Path "$portable\$($project.portableMarker)")) { throw 'Wrong portable mode' }
foreach ($file in $project.database, "$($project.name).ini", 'custom.txt', 'resources\styles\retired.qss') {
    'mine' | Set-Content "$portable\$file"
}
Invoke-Installer $setup "/ALLUSERS /DIR=""$portable""" -ShouldFail
Invoke-Installer $setup $user
if (Test-Path "$portable\old") { throw 'Stale portable plugin' }
foreach ($file in $project.database, "$($project.name).ini", 'custom.txt', 'resources\styles\retired.qss') {
    Assert-Content "$portable\$file" 'mine'
}
'corrupt' | Set-Content "$portable\install.manifest"
Invoke-Installer $setup $user
Assert-Content "$portable\$($project.database)" 'mine'
if (Test-Path $key) { throw 'Portable upgrade registered itself' }

Invoke-Installer $previous $all
if (!(Test-Path $key) -or (Test-Path "$normal\$($project.portableMarker)")) { throw 'Wrong normal mode' }
Invoke-Installer $setup "/CURRENTUSER /DIR=""$normal""" -ShouldFail
'mine' | Set-Content "$normal\custom.txt"
$lock = [IO.File]::OpenRead("$normal\$exe")
try { Invoke-Installer $setup $all -ShouldFail } finally { $lock.Dispose() }
Assert-Content "$normal\$exe" 'old'
Invoke-Installer $setup $all
if ((Test-Path "$normal\old") -or (Test-Path "$normal\resources\styles\retired.qss")) {
    throw 'Stale normal files'
}
Invoke-Installer $setup $all
$target = (Resolve-Path _build/release/target).Path
foreach ($file in Get-ChildItem $target -File -Recurse) {
    $relative = [IO.Path]::GetRelativePath($target, $file.FullName)
    if ((Get-FileHash -LiteralPath "$normal\$relative").Hash -ne (Get-FileHash -LiteralPath $file.FullName).Hash) {
        throw "Bad installed file $relative"
    }
}
Remove-Item -LiteralPath $key -Recurse
Remove-Item -LiteralPath "$normal\$exe"
Invoke-Installer (Get-Item "$normal\unins*.exe").FullName ''
Assert-Content "$normal\custom.txt" 'mine'
if (@(Get-ChildItem $normal -Recurse -File -Force).Count -ne 1) { throw 'Incomplete uninstall' }
