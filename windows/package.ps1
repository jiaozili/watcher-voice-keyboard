param(
    [string]$Compiler = 'makensis.exe',
    [string]$Output = "$PSScriptRoot\..\WatcherVoice-2.1.1-Windows-x64.exe",
    [switch]$Test
)
$ErrorActionPreference = 'Stop'
$compilerPath = (Get-Command $Compiler -CommandType Application).Source
$root = Split-Path $compilerPath
if ((Split-Path $root -Leaf) -eq 'Bin') { $root = Split-Path $root }
$outputPath = [IO.Path]::GetFullPath($Output)
$work = Join-Path ([IO.Path]::GetTempPath()) ("WatcherVoice-" + [Guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $work
$helper = Join-Path $work 'WatcherVoice.exe'
$oldNsis = $env:NSISDIR
try {
    $env:NSISDIR = $root
    & "$PSScriptRoot\build.ps1" -Output $helper
    if ((Get-Item $helper).VersionInfo.FileVersion -ne '2.1.1.0') { throw 'Unexpected helper version.' }
    # Some portable NSIS distributions ship Chinese resources as BOM-less UTF-8.
    # Add a marker to our private copies only. Leave legacy code pages intact.
    foreach ($ext in 'nlf','nsh') {
        $name = "SimpChinese.$ext"
        $bytes = [IO.File]::ReadAllBytes((Join-Path $root "Contrib\Language files\$name"))
        $dest = Join-Path $work $name
        try {
            $text = [Text.UTF8Encoding]::new($false,$true).GetString($bytes).TrimStart([char]0xfeff)
            [IO.File]::WriteAllText($dest,$text,[Text.UTF8Encoding]::new($true))
        } catch [Text.DecoderFallbackException] {
            [IO.File]::WriteAllBytes($dest,$bytes)
        }
    }
    $flags = @('/V2','/INPUTCHARSET','UTF8',"/DLANGDIR=$work","/DHELPER=$helper")
    if ($Test) {
        & "$PSScriptRoot\..\tests\Installer.ps1" -Compiler $compilerPath -Flags $flags -Work $work
    } else {
        & $compilerPath @flags "/DOUTPUT=$outputPath" "$PSScriptRoot\installer.nsi"
        if ($LASTEXITCODE -ne 0) { throw 'NSIS compilation failed.' }
        Get-FileHash -LiteralPath $helper,$outputPath | Format-Table Hash,Path -AutoSize
    }
} finally {
    $env:NSISDIR = $oldNsis
    foreach ($file in 'WatcherVoice.exe','SimpChinese.nlf','SimpChinese.nsh') {
        $path = Join-Path $work $file
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
    if (!(Get-ChildItem -LiteralPath $work -Force)) { Remove-Item -LiteralPath $work }
}
