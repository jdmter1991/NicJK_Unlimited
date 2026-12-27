$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$img=[Drawing.Bitmap]::new(128,128)
$gfx=[Drawing.Graphics]::FromImage($img)
$gfx.SmoothingMode=[Drawing.Drawing2D.SmoothingMode]::AntiAlias
$gfx.Clear([Drawing.Color]::FromArgb(18,25,35))
$mint=[Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(98,219,206))
$gold=[Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(255,201,107))
$gfx.FillPolygon($mint,[Drawing.Point[]]@([Drawing.Point]::new(46,23),[Drawing.Point]::new(110,23),[Drawing.Point]::new(104,40),[Drawing.Point]::new(59,40),[Drawing.Point]::new(54,56),[Drawing.Point]::new(88,56),[Drawing.Point]::new(82,73),[Drawing.Point]::new(49,73),[Drawing.Point]::new(39,105),[Drawing.Point]::new(19,105)))
$gfx.FillPolygon($gold,[Drawing.Point[]]@([Drawing.Point]::new(71,83),[Drawing.Point]::new(71,106),[Drawing.Point]::new(95,94)))
$file=[IO.File]::Create((Join-Path $PSScriptRoot 'AnimForge.ico'))
$icon=[Drawing.Icon]::FromHandle($img.GetHicon())
$icon.Save($file)
$file.Dispose()
$icon.Dispose()
$gfx.Dispose()
$img.Dispose()
$mint.Dispose()
$gold.Dispose()
