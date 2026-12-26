# Run the actual installer only on a clean, disposable GitHub Windows VM.
# Never starts OrbitHub or touches a user's existing installation.
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted' -or !$IsWindows) {
    throw 'This test requires a disposable GitHub-hosted Windows runner'
}

$startupKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$appKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{7B6F3E2A-4D9C-4A8E-9C1B-2E5F8A7D3C01}_is1'
function Read-OrbitStartupEntry {
    if (Test-Path -LiteralPath $startupKey) {
        (Get-Item -LiteralPath $startupKey).GetValue('MonitorInputSwitcher',$null)
    }
}
if ((Test-Path -LiteralPath $appKey) -or (Read-OrbitStartupEntry) -or
    (Get-Process -Name MonitorInput -ErrorAction SilentlyContinue)) {
    throw 'Existing OrbitHub installation or process detected'
}
$dir = Join-Path $env:RUNNER_TEMP ('OrbitHub upgrade 测试 ' + [guid]::NewGuid().ToString('N'))
$exe = Join-Path $dir 'MonitorInput.exe'
$ini = Join-Path $dir 'inputs.ini'
$installer = (Resolve-Path -LiteralPath "windows/OrbitHub-Setup-$env:VER.exe").Path
$expected = (Get-FileHash -LiteralPath 'windows/MonitorInput.exe' -Algorithm SHA256).Hash
function Invoke-OrbitInstallerTest([string] $taskOption) {
    $argsList = @('/VERYSILENT','/SP-','/NORESTART','/SUPPRESSMSGBOXES','/NoLaunch=1',('/DIR="' + $dir + '"'),$taskOption)
    $proc = Start-Process -FilePath $installer -ArgumentList $argsList -PassThru -WindowStyle Hidden
    if (!$proc.WaitForExit(90000) -or $proc.ExitCode -ne 0) {
        throw "Unexpected installer result $($proc.ExitCode)"
    }
    if ((Get-Process -Name MonitorInput -ErrorAction SilentlyContinue)) { throw 'App launched in unattended mode' }
    if ((Get-FileHash -LiteralPath $exe).Hash -ne $expected) { throw 'Installed bytes differ from the build' }
    $ver = (Get-Item -LiteralPath $exe).VersionInfo
    if ($ver.ProductName -ne 'OrbitHub' -or $ver.ProductVersion -ne $env:VER) { throw 'Mismatched app version' }
    $registration = Get-ItemProperty -LiteralPath $appKey
    if ($registration.DisplayName -ne 'OrbitHub' -or $registration.DisplayVersion -ne $env:VER) {
        throw 'Upgrade registration changed unexpectedly'
    }
}
Invoke-OrbitInstallerTest '/TASKS="autostart"'
if ((Read-OrbitStartupEntry) -ne ('"' + $exe + '"')) { throw 'Startup not registered in the intended directory' }

# Simulate an existing installation with a custom port list and an older binary.
[IO.File]::WriteAllText($ini,"[ORB1234] test user config, self=0F, UTF-8 端口")
$before = (Get-FileHash -LiteralPath $ini).Hash
[IO.File]::WriteAllText($exe,'old test executable')
Invoke-OrbitInstallerTest '/TASKS=""'
if ((Read-OrbitStartupEntry) -ne ('"' + $exe + '"')) { throw 'Upgrade lost opt-in' }
if ((Get-FileHash -LiteralPath $ini).Hash -ne $before) { throw 'Upgrade changed inputs.ini' }

# A subsequent opt-out in the app takes precedence over the old setup task.
Remove-ItemProperty -LiteralPath $startupKey -Name 'MonitorInputSwitcher'
Invoke-OrbitInstallerTest '/TASKS="autostart"'
if (Read-OrbitStartupEntry) { throw 'Upgrade reversed opt-out' }
if ((Get-FileHash -LiteralPath $ini).Hash -ne $before) { throw 'Second upgrade changed inputs.ini' }
[IO.File]::WriteAllText((Join-Path $PWD 'installed-sha256.txt'),$expected.ToLowerInvariant())
Write-Output "Verified install and two upgrades in the same custom directory. Config and both startup choices survived. SHA-256 $expected"
