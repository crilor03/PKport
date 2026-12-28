# The icon of both programs. With -From, the picture given (build.ps1 passes the PK medallion of the player's own disc and
# keeps the result in build, out of Git); without, this project's own drawing, src\pk.ico, for a build without the disc.
param([string]$From, [string]$To = "$PSScriptRoot\..\..\src\pk.ico")
Add-Type -AssemblyName System.Drawing
$picture = if ($From) { [Drawing.Bitmap]::FromFile((Resolve-Path $From).Path) }
$images = foreach ($s in 256, 128, 64, 48, 32, 24, 16) {
    $b = New-Object Drawing.Bitmap $s, $s
    $g = [Drawing.Graphics]::FromImage($b)
    $g.SmoothingMode = 'AntiAlias'; $g.InterpolationMode = 'HighQualityBicubic'; $g.PixelOffsetMode = 'HighQuality'
    $k = $s / 256.0
    if ($picture) {
        $e = New-Object Drawing.Imaging.ImageAttributes
        $e.SetWrapMode('TileFlipXY')
        $g.DrawImage($picture, (New-Object Drawing.Rectangle 0, 0, $s, $s), 0, 0, $picture.Width, $picture.Height, 'Pixel', $e)
    } else {
        $back = New-Object Drawing.Drawing2D.LinearGradientBrush (New-Object Drawing.PointF 0, 0), (New-Object Drawing.PointF 0, $s), ([Drawing.Color]::FromArgb(14, 6, 70)), ([Drawing.Color]::FromArgb(3, 40, 40))
        $g.FillEllipse($back, 6 * $k, 6 * $k, 244 * $k, 244 * $k)
        $g.DrawArc((New-Object Drawing.Pen ([Drawing.Color]::FromArgb(41, 255, 128)), (22 * $k)), 24 * $k, 24 * $k, 208 * $k, 208 * $k, 35, 290)
        $g.FillPolygon((New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(255, 160, 30))), [Drawing.PointF[]]@((New-Object Drawing.PointF (98 * $k), (72 * $k)), (New-Object Drawing.PointF (190 * $k), (128 * $k)), (New-Object Drawing.PointF (98 * $k), (184 * $k))))
    }
    $m = New-Object IO.MemoryStream
    $b.Save($m, [Drawing.Imaging.ImageFormat]::Png)
    @{ size = $s; data = $m.ToArray() }
    $g.Dispose(); $b.Dispose()
}
if ($picture) { $picture.Dispose() }
$o = New-Object IO.MemoryStream
$w = New-Object IO.BinaryWriter $o
$w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$images.Count)
$at = 6 + 16 * $images.Count
foreach ($i in $images) {
    $e = [byte]($i.size % 256)
    $w.Write($e); $w.Write($e); $w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]32); $w.Write([uint32]$i.data.Length); $w.Write([uint32]$at)
    $at += $i.data.Length
}
foreach ($i in $images) { $w.Write([byte[]]$i.data) }
[IO.File]::WriteAllBytes([IO.Path]::GetFullPath($To), $o.ToArray())
