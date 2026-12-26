# Generate the ten HUD entries from a local JA installation and NicJK sources.
# Run in Windows PowerShell or PowerShell on Windows with System.Drawing support.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Assets1,
    [Parameter(Mandatory)][string]$OutputFile,
    [string]$ModAssets = (Join-Path $PSScriptRoot '../../assets/japro')
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.IO.Compression.FileSystem
Add-Type -AssemblyName System.IO.Compression
$root = (Resolve-Path -LiteralPath $ModAssets).Path
$srcPak = (Resolve-Path -LiteralPath $Assets1).Path
$destination = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputFile)
if (Test-Path -LiteralPath $destination) { throw "Choose a new output file. $destination already exists." }
$latin = [Text.Encoding]::GetEncoding(28591)
$files = @{}

function Read-StockStyle([IO.Compression.ZipArchive]$Archive, [string]$Name) {
    $entry = $Archive.GetEntry($Name)
    if (-not $entry -or $entry.Length -gt 1MB) { throw "Missing or unexpected $Name in assets1.pk3" }
    $stream = $entry.Open()
    $copy = [IO.MemoryStream]::new()
    try {
        $stream.CopyTo($copy)
        return ,$copy.ToArray()
    } finally {
        $stream.Dispose()
        $copy.Dispose()
    }
}

function Convert-StyleJpeg([string]$Path, [int]$Red, [int]$Green) {
    $image = [Drawing.Bitmap]::new($Path)
    $result = [Drawing.Bitmap]::new($image.Width, $image.Height)
    $bytes = [IO.MemoryStream]::new()
    $settings = [Drawing.Imaging.EncoderParameters]::new(1)
    try {
        for ($y=0; $y -lt $image.Height; ++$y) {
            for ($x=0; $x -lt $image.Width; ++$x) {
                $c = $image.GetPixel($x, $y)
                $v = [Math]::Max($c.R, [Math]::Max($c.G, $c.B))
                $result.SetPixel($x, $y, [Drawing.Color]::FromArgb([int]($Red*$v/255), [int]($Green*$v/255), $v))
            }
        }
        $encoder = [Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object MimeType -eq 'image/jpeg'
        $settings.Param[0] = [Drawing.Imaging.EncoderParameter]::new([Drawing.Imaging.Encoder]::Quality, [long]100)
        $result.Save($bytes, $encoder, $settings)
        return ,$bytes.ToArray()
    } finally {
        $settings.Dispose()
        $bytes.Dispose()
        $image.Dispose()
        $result.Dispose()
    }
}

$stock = [IO.Compression.ZipFile]::OpenRead($srcPak)
try {
    foreach ($src in 'med','fast') {
        if ($src -eq 'med') { $style = 'desann'; $r = 180; $g = 64 }
        else { $style = 'tavion'; $r = 0; $g = 220 }
        foreach ($dir in 'hud','elegance_hud','tayst_hud') {
            $name = "gfx/$dir/saber_$src.tga"
            if ($dir -eq 'hud') { $data = Read-StockStyle $stock $name }
            else { $data = [IO.File]::ReadAllBytes((Join-Path $root $name)) }
            if ($data.Length -lt 18 -or $data[1] -ne 0 -or $data[2] -ne 2 -or $data[16] -ne 32) {
                throw "Expected an uncompressed 32-bit TGA for $name"
            }
            $start = 18 + $data[0]
            $end = $start + 4*[BitConverter]::ToUInt16($data,12)*[BitConverter]::ToUInt16($data,14)
            if ($end -gt $data.Length) { throw "Truncated file $name" }
            for ($i=$start; $i -lt $end; $i+=4) {
                $v = [Math]::Max($data[$i], [Math]::Max($data[$i+1], $data[$i+2]))
                $data[$i] = $v
                $data[$i+1] = [byte]($g*$v/255)
                $data[$i+2] = [byte]($r*$v/255)
            }
            $files["gfx/$dir/saber_$style.tga"] = $data
        }
        $files["gfx/hud/saber_styles$style.jpg"] = Convert-StyleJpeg "$root/gfx/hud/saber_styles$src.jpg" $r $g
    }
} finally {
    $stock.Dispose()
}

foreach ($base in 'gfx','japro') {
    $name = "shaders/$base.shader"
    $text = [IO.File]::ReadAllText((Join-Path $root $name), $latin)
    $newline = [Environment]::NewLine
    foreach ($src in 'med','fast') {
        $style = if ($src -eq 'med') { 'desann' } else { 'tavion' }
        if ($text -match "(?im)^gfx/hud/saber_styles$style\s") { continue }
        $block = [regex]::Match($text,"(?ims)^gfx/hud/saber_styles$src\s*\{.*?^\}").Value
        if (-not $block) { throw "Missing saber_styles$src in $name" }
        $text += $newline + $newline + ($block -replace "saber_styles$src","saber_styles$style") + $newline
    }
    $files[$name] = $latin.GetBytes($text)
}
if ($files.Count -ne 10) { throw 'Incomplete HUD file set' }

$pak = [IO.Compression.ZipFile]::Open($destination, [IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($name in ($files.Keys | Sort-Object)) {
        $entry = $pak.CreateEntry($name)
        $stream = $entry.Open()
        try { $stream.Write($files[$name], 0, $files[$name].Length) }
        finally { $stream.Dispose() }
    }
} finally {
    $pak.Dispose()
}
Write-Output "Wrote $destination"
