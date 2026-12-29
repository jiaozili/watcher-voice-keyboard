# Called by windows/package.ps1 -Test, with isolated registry, path and IPC names.
param([string]$Compiler,[string[]]$Flags,[string]$Work)
$ErrorActionPreference = 'Stop'
if ((Split-Path $Work -Leaf) -notmatch '^WatcherVoice-[a-f0-9]{32}$' -or
    (Split-Path $Work) -ne ([IO.Path]::GetTempPath()).TrimEnd('\')) { throw 'Unexpected test directory' }
$id = 'WatcherVoiceTest-' + [Guid]::NewGuid().ToString('N')
$base = "HKCU:\Software\$id"
$run = "$base\Startup"
$arp = "$base\Uninstall"
$stage = Join-Path $Work 'Sample user'
$dest = Join-Path $stage 'Watcher Voice Keyboard'
$app = Join-Path $dest 'WatcherVoice.exe'
$link = Join-Path $stage 'Watcher Voice Keyboard.lnk'
$uninstall = Join-Path $dest 'Uninstall.exe'
$package = Join-Path $Work 'InstallTest.exe'
$expected = '"' + $app + '" --startup'
$null = New-Item -ItemType Directory -Path $stage
function Test-SetupInvariant($value,[string]$description) {
    if (!$value) { throw "Failed check: $description" }
    Write-Output "PASS $description"
}
function Invoke-SetupCheck([string]$path,[int]$code=0) {
    $process = Start-Process -FilePath $path -WindowStyle Hidden -ArgumentList '/S' -PassThru -Wait
    if ($process.ExitCode -ne $code) { throw "$path returned $($process.ExitCode), expected $code" }
}
function Get-LoginValue {
    (Get-ItemProperty -LiteralPath $run -ErrorAction SilentlyContinue).WatcherVoiceKeyboard
}
function Test-RemoveSetup {
    Invoke-SetupCheck $uninstall
    for ($i=0; $i -lt 50 -and (Test-Path -LiteralPath $uninstall); $i++) { Start-Sleep -Milliseconds 100 }
    Test-SetupInvariant (!(Test-Path $app) -and !(Test-Path $link) -and !(Test-Path $arp) -and !(Test-Path $uninstall)) 'removed only installed components'
}
& $Compiler @Flags "/DTESTROOT=$stage" "/DTESTID=$id" "/DOUTPUT=$package" "$PSScriptRoot\..\windows\installer.nsi"
if ($LASTEXITCODE) { throw 'Test build failed' }
Invoke-SetupCheck $package
Test-SetupInvariant ((Get-FileHash $app).Hash -eq (Get-FileHash "$Work\WatcherVoice.exe").Hash) 'installed helper matches packaged binary'
Test-SetupInvariant ((Get-LoginValue) -ceq $expected) 'login enabled with quoted executable and quiet argument'
Test-SetupInvariant ((Get-ItemProperty $arp).InstallLocation -eq $dest -and (Get-ItemProperty $arp).DisplayVersion -eq '2.1.1') 'per-user uninstall metadata'
$shell = New-Object -ComObject WScript.Shell
Test-SetupInvariant ($shell.CreateShortcut($link).TargetPath -eq $app) 'Start menu shortcut'
$null = [Runtime.InteropServices.Marshal]::FinalReleaseComObject($shell)
$marker = Join-Path $dest 'unrelated.txt'
[IO.File]::WriteAllText($marker,'keep')
Remove-ItemProperty -LiteralPath $run -Name WatcherVoiceKeyboard
Invoke-SetupCheck $package
Test-SetupInvariant ($null -eq (Get-LoginValue)) 'upgrade respects disabled startup'
Set-ItemProperty -LiteralPath $run -Name WatcherVoiceKeyboard -Value $expected
Invoke-SetupCheck $package
Test-SetupInvariant ((Get-LoginValue) -ceq $expected) 'upgrade keeps one startup entry'
$lock = [Threading.Mutex]::new($false,"Local\$id.V1")
try {
    Invoke-SetupCheck $package 1
    Test-SetupInvariant ((Test-Path $app) -and (Get-LoginValue) -ceq $expected) 'busy helper blocks installation'
} finally { $lock.Dispose() }
Test-RemoveSetup
Test-SetupInvariant ($null -eq (Get-LoginValue) -and (Get-Content $marker) -eq 'keep') 'uninstall clears startup and keeps unrelated files'
Set-ItemProperty -LiteralPath $run -Name WatcherVoiceKeyboard -Value 'unrelated'
Invoke-SetupCheck $package 1
Test-SetupInvariant ((Get-LoginValue) -eq 'unrelated' -and !(Test-Path $app)) 'conflicting startup entry is preserved'
Remove-ItemProperty -LiteralPath $run -Name WatcherVoiceKeyboard
Invoke-SetupCheck $package
Set-ItemProperty -LiteralPath $run -Name WatcherVoiceKeyboard -Value 'unrelated'
Test-RemoveSetup
Test-SetupInvariant ((Get-LoginValue) -eq 'unrelated') 'uninstall skips a changed startup entry'
Remove-ItemProperty -LiteralPath $run -Name WatcherVoiceKeyboard
[Microsoft.Win32.Registry]::CurrentUser.DeleteSubKey("Software\$id\Startup")
[Microsoft.Win32.Registry]::CurrentUser.DeleteSubKey("Software\$id")
Remove-Item -LiteralPath $marker,$package
foreach ($path in $dest,$stage) {
    if (!(Get-ChildItem -LiteralPath $path -Force)) { Remove-Item -LiteralPath $path }
}
