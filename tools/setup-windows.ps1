#Requires -Version 5.1
<#
.SYNOPSIS
    Installe les outils Windows nécessaires pour compiler et utiliser Pad2Link.

.DESCRIPTION
    - Visual Studio Build Tools 2026 : compilateur C++ (MSVC), Windows SDK, CMake, Ninja, vcpkg
    - Git (requis par vcpkg)
    - usbip-win2 (pilote USB virtuel signé Microsoft, utilisé par le mode Bluetooth), sur confirmation

    À lancer dans une console PowerShell normale : winget demande l'élévation (UAC) quand il le faut.
    Environ 6 à 8 Go d'espace disque pour les Build Tools.
#>
$ErrorActionPreference = 'Stop'

function Install-Package([string]$Id, [string]$Override = $null) {
    Write-Host "`n==> $Id" -ForegroundColor Cyan
    $arguments = @('install', '--id', $Id, '--exact', '--source', 'winget',
                   '--accept-package-agreements', '--accept-source-agreements')
    if ($Override) { $arguments += @('--override', $Override) }
    & winget @arguments
    # -1978335189 = already installed / no applicable upgrade
    if ($LASTEXITCODE -ne 0 -and $LASTEXITCODE -ne -1978335189) {
        throw "winget a échoué pour $Id (code $LASTEXITCODE)"
    }
}

$vsComponents = @(
    '--wait', '--passive', '--norestart',
    '--add', 'Microsoft.VisualStudio.Workload.VCTools',
    '--add', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64',
    '--add', 'Microsoft.VisualStudio.Component.VC.CMake.Project',
    '--add', 'Microsoft.VisualStudio.Component.Vcpkg',
    '--includeRecommended'
) -join ' '

Install-Package 'Microsoft.VisualStudio.BuildTools' $vsComponents
Install-Package 'Git.Git'

Write-Host "`n==> usbip-win2 (dernière version sur GitHub)" -ForegroundColor Cyan
$release = Invoke-RestMethod 'https://api.github.com/repos/vadimgrn/usbip-win2/releases/latest'
$asset = $release.assets | Where-Object { $_.name -match '\.exe$' -and $_.name -notmatch 'arm64' } |
    Sort-Object { $_.name -notmatch 'x64' } | Select-Object -First 1
if (-not $asset) {
    Write-Warning "Aucun installeur x64 trouvé : télécharge-le depuis $($release.html_url)"
} else {
    Write-Host "Version $($release.tag_name) : $($asset.name)"
    Write-Host "Notes : $($release.html_url)"
    $answer = Read-Host 'Installer usbip-win2 maintenant ? (o/N)'
    if ($answer -eq 'o') {
        $installer = Join-Path $env:TEMP $asset.name
        Invoke-WebRequest $asset.browser_download_url -OutFile $installer
        Start-Process -FilePath $installer -Wait
    } else {
        Write-Host 'Ignoré (nécessaire seulement pour le mode Bluetooth, étape 5 du plan).'
    }
}

Write-Host "`nTerminé. Depuis WSL : tools/win-build.sh" -ForegroundColor Green
