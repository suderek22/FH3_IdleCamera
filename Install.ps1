param(
    [Parameter(Mandatory = $true)]
    [string]$GameFolder,

    [string]$GameMount
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $GameFolder).Path
if (-not (Test-Path -LiteralPath (Join-Path $root 'azimuth.exe') -PathType Leaf)) {
    throw 'GameFolder must be the folder containing azimuth.exe.'
}
if (Get-Process -Name azimuth -ErrorAction SilentlyContinue) {
    throw 'Close Azimuth before installing FH3 Idle Camera.'
}
if (-not $GameMount) {
    $mounts = @(Get-ChildItem -LiteralPath $root -Directory -Filter 'Opus*' |
        ForEach-Object { Join-Path $_.FullName 'Mount' } |
        Where-Object { Test-Path -LiteralPath (Join-Path $_ 'media\Cinematics.zip') -PathType Leaf })
    if ($mounts.Count -ne 1) {
        throw 'Pass -GameMount with the full path to the FH3 Mount directory.'
    }
    $GameMount = $mounts[0]
}

$python = Get-Command python -CommandType Application | Select-Object -First 1
$dll = Join-Path $PSScriptRoot 'fh3-mods\FH3_IdleCamera.dll'
if (-not (Test-Path -LiteralPath $dll -PathType Leaf)) {
    throw 'Extract the full release ZIP before running this installer.'
}
$staging = Join-Path ([IO.Path]::GetTempPath()) ('FH3-IdleCamera-' + [guid]::NewGuid().ToString('N'))
$mods = Join-Path $root 'fh3-mods'
$garage = Join-Path $mods 'FH3_IdleCamera\garage'
$null = New-Item -ItemType Directory -Path $staging
try {
    & (Join-Path $PSScriptRoot 'prepare-garage.ps1') -GameMount $GameMount -OutputDirectory $staging
    & $python.Source (Join-Path $PSScriptRoot 'prepare-garage-entities.py') $GameMount $staging
    if ($LASTEXITCODE -ne 0) { throw 'Could not prepare the freeroam entity files.' }

    $null = New-Item -ItemType Directory -Path $garage -Force
    Get-ChildItem -LiteralPath $staging | Copy-Item -Destination $garage -Recurse -Force
    Copy-Item -LiteralPath $dll -Destination $mods -Force
    Write-Host "Installed FH3 Idle Camera 1.0.0 in $mods."
} finally {
    # This directory was created above with a unique, task-specific name.
    $resolvedStaging = (Resolve-Path -LiteralPath $staging).Path
    $resolvedTemp = (Resolve-Path -LiteralPath ([IO.Path]::GetTempPath())).Path.TrimEnd('\') + '\'
    if ($resolvedStaging.StartsWith($resolvedTemp, [StringComparison]::OrdinalIgnoreCase) -and
        (Split-Path -Leaf $resolvedStaging) -like 'FH3-IdleCamera-*') {
        Remove-Item -LiteralPath $resolvedStaging -Recurse -Force
    }
}
