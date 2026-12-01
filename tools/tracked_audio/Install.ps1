param([string]$Destination = 'D:\Modding\VNV\mods\New Vegas Drivables')
$ErrorActionPreference = 'Stop'
if (Get-Process FalloutNV -ErrorAction SilentlyContinue) { throw 'Close New Vegas before installing.' }
$update = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'update.json') -Raw | ConvertFrom-Json
function Set-IniKeys([string]$text, [string]$section, $keys) {
    $pattern = '(?ms)^\[' + [regex]::Escape($section) + '\][^\r\n]*\r?\n.*?(?=^\[|\z)'
    $match = [regex]::Match($text, $pattern)
    $body = if ($match.Success) { $match.Value } else { "[$section]`r`n" }
    foreach ($key in $keys.PSObject.Properties) {
        $line = $key.Name + '=' + [string]$key.Value
        $kp = '(?m)^' + [regex]::Escape($key.Name) + '=[^\r\n]*'
        if ([regex]::IsMatch($body, $kp)) {
            $literal = $line
            $body = [regex]::Replace($body, $kp, [System.Text.RegularExpressions.MatchEvaluator]{param($m) $literal})
        } else { $body = $body.TrimEnd() + "`r`n" + $line + "`r`n" }
    }
    $body = $body.TrimEnd() + "`r`n`r`n"
    if ($match.Success) { return $text.Substring(0,$match.Index) + $body + $text.Substring($match.Index+$match.Length) }
    return $text.TrimEnd() + "`r`n`r`n" + $body
}
$vehiclePath = Join-Path $Destination 'config\NewVegasDrivables.ini'
$audioPath = Join-Path $Destination 'config\NewVegasDrivablesAudio.ini'
$vehicles = [IO.File]::ReadAllText($vehiclePath)
$audio = [IO.File]::ReadAllText($audioPath)
foreach ($s in $update.choices.PSObject.Properties) {
    if ($vehicles -notmatch ('(?m)^\['+[regex]::Escape($s.Name)+'\]')) { throw "Missing vehicle section: $($s.Name)" }
    $vehicles = Set-IniKeys $vehicles $s.Name $s.Value
}
foreach ($s in $update.audio_sections.PSObject.Properties) { $audio = Set-IniKeys $audio $s.Name $s.Value }
foreach ($file in $update.files.PSObject.Properties) {
    $source = Join-Path $PSScriptRoot $file.Name
    if ((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash.ToLowerInvariant() -ne $file.Value) { throw "Source hash mismatch: $source" }
}
$backup = Join-Path $Destination ('audio-backups\tracked-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $backup -Force | Out-Null
Copy-Item -LiteralPath $vehiclePath,$audioPath -Destination $backup
foreach ($file in $update.files.PSObject.Properties) {
    $target = Join-Path $Destination $file.Name
    New-Item -ItemType Directory -Path (Split-Path $target) -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file.Name) -Destination $target -Force
    if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant() -ne $file.Value) { throw "Installed hash mismatch: $target" }
}
$encoding = New-Object System.Text.UTF8Encoding($false)
[IO.File]::WriteAllText($vehiclePath, $vehicles.TrimEnd()+"`r`n", $encoding)
[IO.File]::WriteAllText($audioPath, $audio.TrimEnd()+"`r`n", $encoding)
if ([IO.File]::ReadAllText($vehiclePath) -ne $vehicles.TrimEnd()+"`r`n") { throw 'Vehicle config verification failed.' }
if ([IO.File]::ReadAllText($audioPath) -ne $audio.TrimEnd()+"`r`n") { throw 'Audio config verification failed.' }
Write-Host "Installed Hetzer and Peterbilt audio. Config backups: $backup"
