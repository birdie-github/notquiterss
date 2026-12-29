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
Copy-Item "$env:SystemRoot\System32\ping.exe" "$stage\$exe"
Copy-Item "$env:SystemRoot\System32\version.dll" "$stage\old\obsolete.dll"
'old' | Set-Content "$stage\resources\styles\retired.qss"
python scripts/build-windows-installer.py --stage $stage --output "$root\previous"
if ($LASTEXITCODE) { throw 'Could not compile fixture' }
$previous = (Get-Item "$root\previous\*.exe").FullName

function Invoke-Installer($Program, $Options, [int]$ExpectedExit = 0) {
    $log = "$root\$([guid]::NewGuid()).log"
    $process = Start-Process -FilePath $Program -Wait -PassThru -ArgumentList (
        "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG=""$log"" $Options")
    if ($process.ExitCode -ne $ExpectedExit) {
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
Invoke-Installer $setup "/ALLUSERS /DIR=""$portable""" -ExpectedExit 7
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
Invoke-Installer $setup "/CURRENTUSER /DIR=""$normal""" -ExpectedExit 7
'mine' | Set-Content "$normal\custom.txt"
$oldHash = (Get-FileHash "$normal\$exe").Hash
$manifestHash = (Get-FileHash "$normal\install.manifest").Hash
function Assert-PreviousVersion {
    if ((Get-FileHash "$normal\$exe").Hash -ne $oldHash -or
        (Get-FileHash "$normal\install.manifest").Hash -ne $manifestHash -or
        !(Test-Path "$normal\old\obsolete.dll") -or (Test-Path "$normal\Qt6Core.dll")) {
        throw 'Upgrade changed the previous installation'
    }
    Assert-Content "$normal\resources\styles\retired.qss" 'old'
}

# Exit 7 means PrepareToInstall refused the upgrade before copying anything.
$lock = [IO.File]::OpenRead("$normal\$exe")
try { Invoke-Installer $setup $all -ExpectedExit 7 } finally { $lock.Dispose() }
$running = Start-Process "$normal\$exe" -ArgumentList '-t 127.0.0.1' -WindowStyle Hidden -PassThru
try {
    Invoke-Installer $setup $all -ExpectedExit 7
    Invoke-Installer (Get-Item "$normal\unins*.exe").FullName '' -ExpectedExit 1
    if (!(Test-Path $key)) { throw 'Blocked uninstall removed registration' }
    Assert-PreviousVersion
    if ($running.HasExited) { throw 'Executable fixture exited early' }
} finally {
    if (!$running.HasExited) { $running.Kill(); $running.WaitForExit() }
    $running.Dispose()
}
Assert-PreviousVersion
$plugin = [Runtime.InteropServices.NativeLibrary]::Load("$normal\old\obsolete.dll")
try { Invoke-Installer $setup $all -ExpectedExit 7 } finally {
    [Runtime.InteropServices.NativeLibrary]::Free($plugin)
}
Assert-PreviousVersion

# Package one wrong file after hashing to exercise post-install verification
# without clicking Ignore. Include an added DLL that rollback must remove.
'new' | Set-Content "$stage\$exe"
'new' | Set-Content "$stage\added.dll"
'new' | Set-Content "$stage\resources\styles\retired.qss"
@'
import importlib
builder = importlib.import_module("scripts.build-windows-installer")
manifest = builder.manifest
def mismatched(stage, project):
    result = manifest(stage, project)
    (stage / project["root"] / "styles" / "retired.qss").write_bytes(b"wrong")
    return result
builder.manifest = mismatched
builder.main()
'@ | python - --stage $stage --output "$root\broken"
if ($LASTEXITCODE) { throw 'Could not compile verification fixture' }
Invoke-Installer (Get-Item "$root\broken\*.exe").FullName $all -ExpectedExit 10
Assert-PreviousVersion
if (Test-Path "$normal\added.dll") { throw 'Rollback left a new DLL behind' }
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
