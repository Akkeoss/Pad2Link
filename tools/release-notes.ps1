# The notes of one version, from its "## X.Y.Z" section of CHANGELOG.md: the release's text on
# GitHub, shown as is by Pad2Link's update dialog. Used by .github/workflows/release.yml.
#
#   powershell -ExecutionPolicy Bypass -File tools\release-notes.ps1 -Version 1.0.1 -Out notes.md
#
# Fails when the section is missing or empty. The file is UTF-8 without BOM, with LF line ends.
param(
    [Parameter(Mandatory = $true)][string]$Version,
    [Parameter(Mandatory = $true)][string]$Out,
    [string]$Changelog = ""
)

$ErrorActionPreference = "Stop"
if ($Changelog -eq "") {  # $PSScriptRoot is empty in Windows PowerShell 5.1's parameter defaults
    $Changelog = Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Path) "..\CHANGELOG.md"
}
$lines = [System.IO.File]::ReadAllLines((Resolve-Path $Changelog).ProviderPath, [System.Text.Encoding]::UTF8)

$start = -1
for ($i = 0; $i -lt $lines.Count; $i++) {
    if ($lines[$i] -match ("^## " + [regex]::Escape($Version) + "(\s|$)")) {
        $start = $i + 1
        break
    }
}
if ($start -lt 0) {
    throw "CHANGELOG.md has no '## $Version' section"
}
$end = $lines.Count
for ($i = $start; $i -lt $lines.Count; $i++) {
    if ($lines[$i] -match "^## ") {
        $end = $i
        break
    }
}

# The section without its blank lines around.
$section = New-Object System.Collections.Generic.List[string]
for ($i = $start; $i -lt $end; $i++) {
    $section.Add($lines[$i].TrimEnd())
}
while ($section.Count -gt 0 -and $section[0] -eq "") { $section.RemoveAt(0) }
while ($section.Count -gt 0 -and $section[$section.Count - 1] -eq "") { $section.RemoveAt($section.Count - 1) }
if ($section.Count -eq 0) {
    throw "the '## $Version' section of CHANGELOG.md is empty"
}

$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
[System.IO.File]::WriteAllText($path, ($section -join "`n") + "`n", (New-Object System.Text.UTF8Encoding $false))
Write-Host "Notes for $Version ($($section.Count) lines) -> $path"
