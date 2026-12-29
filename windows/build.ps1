param([switch]$Test,[string]$Output)
$ErrorActionPreference="Stop"
$fx="$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319"
$src=@("$PSScriptRoot\Link.cs","$PSScriptRoot\Dictation.cs","$PSScriptRoot\Target.cs","$PSScriptRoot\Assistant.cs","$PSScriptRoot\WifiSetup.cs","$PSScriptRoot\LoginStart.cs")
$options=@('/nologo','/optimize+','/codepage:65001','/platform:x64',
 '/r:System.Drawing.dll','/r:System.Windows.Forms.dll','/r:System.Management.dll','/r:System.Security.dll','/r:System.Web.Extensions.dll',
 "/r:$fx\WPF\UIAutomationClient.dll","/r:$fx\WPF\UIAutomationTypes.dll","/r:$fx\WPF\WindowsBase.dll")
if($Test){
    if(!$Output){throw 'Choose a test output path.'}
    $src+="$PSScriptRoot\..\tests\Test.cs"
    $options+='/target:exe','/main:Watcher.Tests'
}else{
    if(!$Output){$Output="$PSScriptRoot\..\WatcherVoiceV211.exe"}
    $options+='/target:winexe',"/win32icon:$PSScriptRoot\voice.ico"
}
& "$fx\csc.exe" @options "/out:$Output" @src
if($LASTEXITCODE){throw 'C# build failed'}
