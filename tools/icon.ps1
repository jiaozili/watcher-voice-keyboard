Add-Type -AssemblyName System.Drawing
$b=New-Object Drawing.Bitmap 64,64
$g=[Drawing.Graphics]::FromImage($b)
$g.SmoothingMode='AntiAlias'
$g.FillEllipse([Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(12,29,48)),0,0,63,63)
$pen=[Drawing.Pen]::new([Drawing.Color]::FromArgb(67,243,203),5)
$pen.StartCap=$pen.EndCap='Round'
$i=0
foreach($v in 5,11,19,9,4){
    $x=12+10*$i
    $g.DrawLine($pen,$x,(32-$v),$x,(32+$v));$i++
}
$stream=[IO.File]::Create("$PSScriptRoot\..\windows\voice.ico")
try{[Drawing.Icon]::FromHandle($b.GetHicon()).Save($stream)}finally{$stream.Dispose();$pen.Dispose();$b.Dispose();$g.Dispose()}
