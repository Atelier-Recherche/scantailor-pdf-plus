#Requires -Version 5.1
<#
.SYNOPSIS
  Helpers partages pour build.ps1 / deploy.ps1 / release.ps1 (Windows x64 + Qt6).
#>
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$script:ProductName = 'Scantailor-Experimentalpdf'
$script:ExeName = 'scantailor-experimental.exe'
$script:CliName = 'scantailor-experimental-cli.exe'
$script:DefaultInstallDir = Join-Path ${env:ProgramFiles} $script:ProductName
$script:ReleasePrefix = 'scantailor-pdf-plus'

function Get-RepoRoot {
  if ($PSScriptRoot) {
    return (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
  }
  throw 'PSScriptRoot indisponible'
}

function Require-Cmd([string]$Name) {
  if (-not (Get-Command $Name -ErrorAction SilentlyContinue)) {
    throw "Commande introuvable: $Name"
  }
}

function Test-IsAdministrator {
  $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
  $principal = New-Object Security.Principal.WindowsPrincipal($identity)
  return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Request-AdminElevation {
  param(
    [Parameter(Mandatory)][string]$ScriptPath,
    [string[]]$ArgumentList = @()
  )
  if (Test-IsAdministrator) { return }

  Write-Host '==> Elevation admin demandee (UAC)...' -ForegroundColor Yellow
  $shell = (Get-Process -Id $PID).Path  # pwsh.exe ou powershell.exe
  $args = @(
    '-NoProfile'
    '-ExecutionPolicy', 'Bypass'
    '-File', $ScriptPath
  ) + $ArgumentList

  try {
    $p = Start-Process -FilePath $shell `
      -Verb RunAs `
      -ArgumentList $args `
      -WorkingDirectory (Split-Path $ScriptPath -Parent) `
      -Wait `
      -PassThru
  }
  catch {
    throw "Elevation UAC refusee ou impossible: $($_.Exception.Message)"
  }
  if ($null -eq $p) {
    throw 'Elevation UAC refusee.'
  }
  exit $p.ExitCode
}

function Test-CMakeCacheUsable {
  param(
    [Parameter(Mandatory)][string]$Root,
    [Parameter(Mandatory)][string]$BuildDir
  )
  $cache = Join-Path $BuildDir 'CMakeCache.txt'
  if (-not (Test-Path $cache)) { return $false }

  # Generateur Ninja attendu
  if (-not (Test-Path (Join-Path $BuildDir 'build.ninja'))) {
    Write-Host '==> Cache CMake obsolete (pas de build.ninja / mauvais generateur)' -ForegroundColor Yellow
    return $false
  }

  $homeLine = Select-String -Path $cache -Pattern '^CMAKE_HOME_DIRECTORY:INTERNAL=(.*)$' | Select-Object -First 1
  if (-not $homeLine) { return $false }
  $cachedHome = $homeLine.Matches[0].Groups[1].Value.Trim() -replace '/', '\'
  $rootNorm = ((Resolve-Path $Root).Path) -replace '/', '\'
  if ($cachedHome.TrimEnd('\') -ne $rootNorm.TrimEnd('\')) {
    Write-Host "==> Cache CMake obsolete (ancien chemin: $cachedHome)" -ForegroundColor Yellow
    return $false
  }
  return $true
}

function Find-VsDevCmd {
  $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
  if (-not (Test-Path $vswhere)) {
    throw 'vswhere.exe introuvable (Visual Studio Installer requis).'
  }
  $installPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
  if (-not $installPath) {
    throw 'Visual Studio avec outils C++ introuvable.'
  }
  $devCmd = Join-Path $installPath 'Common7\Tools\VsDevCmd.bat'
  if (-not (Test-Path $devCmd)) {
    throw "VsDevCmd.bat introuvable: $devCmd"
  }
  return $devCmd
}

function Find-CMake {
  $candidates = @(
    "${env:ProgramFiles}\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe",
    "${env:ProgramFiles}\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe",
    'C:\Qt\Tools\CMake_64\bin\cmake.exe',
    "${env:ProgramFiles}\CMake\bin\cmake.exe"
  )
  foreach ($c in $candidates) {
    if (Test-Path $c) { return $c }
  }
  $fromPath = Get-Command cmake -ErrorAction SilentlyContinue
  if ($fromPath) { return $fromPath.Source }
  throw 'cmake.exe introuvable.'
}

function Find-QtPrefix {
  $envPrefix = $env:CMAKE_PREFIX_PATH
  if ($envPrefix) {
    foreach ($p in ($envPrefix -split ';')) {
      if ($p -and (Test-Path (Join-Path $p 'bin\windeployqt6.exe'))) {
        return (Resolve-Path $p).Path
      }
    }
  }
  $candidates = @(
    'C:\Qt\6.9.3\msvc2022_64',
    'C:\Qt\6.8.3\msvc2022_64',
    'C:\Qt\6.7.3\msvc2022_64'
  )
  foreach ($c in $candidates) {
    if (Test-Path (Join-Path $c 'lib\cmake\Qt6')) { return $c }
  }
  $found = Get-ChildItem 'C:\Qt' -Directory -ErrorAction SilentlyContinue |
    Sort-Object Name -Descending |
    ForEach-Object {
      Get-ChildItem $_.FullName -Directory -Filter 'msvc*_64' -ErrorAction SilentlyContinue
    } |
    Where-Object { Test-Path (Join-Path $_.FullName 'lib\cmake\Qt6') } |
    Select-Object -First 1
  if ($found) { return $found.FullName }
  throw 'Qt6 (msvc*_64) introuvable. Installe Qt 6 ou definis CMAKE_PREFIX_PATH.'
}

function Find-VcpkgToolchain {
  if ($env:VCPKG_ROOT -and (Test-Path (Join-Path $env:VCPKG_ROOT 'scripts\buildsystems\vcpkg.cmake'))) {
    return (Join-Path $env:VCPKG_ROOT 'scripts\buildsystems\vcpkg.cmake')
  }
  foreach ($c in @('C:\vcpkg\scripts\buildsystems\vcpkg.cmake', 'D:\vcpkg\scripts\buildsystems\vcpkg.cmake')) {
    if (Test-Path $c) { return $c }
  }
  throw 'vcpkg.cmake introuvable (installe vcpkg ou definis VCPKG_ROOT).'
}

function Find-EigenInclude([string]$Root) {
  $local = Join-Path $Root 'deps\eigen-3.4.0'
  if (Test-Path (Join-Path $local 'Eigen\Core')) { return $local }
  throw "Eigen introuvable: $local"
}

function Find-MakeNsis {
  foreach ($c in @(
      "${env:ProgramFiles(x86)}\NSIS\makensis.exe",
      "${env:ProgramFiles}\NSIS\makensis.exe"
    )) {
    if (Test-Path $c) { return $c }
  }
  $fromPath = Get-Command makensis -ErrorAction SilentlyContinue
  if ($fromPath) { return $fromPath.Source }
  return $null
}

function Invoke-VsDevCommand {
  param(
    [Parameter(Mandatory)][string]$CommandLine,
    [string]$WorkingDirectory
  )
  $devCmd = Find-VsDevCmd
  $wd = if ($WorkingDirectory) { $WorkingDirectory } else { (Get-Location).Path }
  $bat = Join-Path $env:TEMP ("st-build-" + [guid]::NewGuid().ToString('n') + '.cmd')
  @"
@echo off
call "$devCmd" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
cd /d "$wd"
$CommandLine
exit /b %ERRORLEVEL%
"@ | Set-Content -Path $bat -Encoding ASCII
  try {
    & cmd.exe /c $bat
    if ($LASTEXITCODE -ne 0) {
      throw "Commande echouee (code $LASTEXITCODE): $CommandLine"
    }
  }
  finally {
    Remove-Item $bat -Force -ErrorAction SilentlyContinue
  }
}

function Get-AppVersion([string]$Root) {
  $versionH = Join-Path $Root 'src\version.h'
  $text = Get-Content $versionH -Raw
  if ($text -notmatch '#define\s+VERSION\s+"([^"]+)"') {
    throw "VERSION introuvable dans $versionH"
  }
  return $Matches[1]
}

function Set-AppVersion([string]$Root, [string]$Version) {
  $versionH = Join-Path $Root 'src\version.h'
  $text = Get-Content $versionH -Raw
  $updated = [regex]::Replace(
    $text,
    '(#define\s+VERSION\s+")([^"]+)(")',
    '${1}' + $Version + '${3}',
    1
  )
  if ($updated -eq $text) {
    throw "Impossible de mettre a jour VERSION dans $versionH"
  }
  $utf8 = New-Object System.Text.UTF8Encoding $false
  [IO.File]::WriteAllText($versionH, $updated, $utf8)
}

function Get-BuildDir([string]$Root, [string]$Name = 'build') {
  return Join-Path $Root $Name
}

function Get-DistDir([string]$Root) {
  return Join-Path $Root ("dist\" + $script:ProductName)
}

function Ensure-Configured {
  param(
    [Parameter(Mandatory)][string]$Root,
    [Parameter(Mandatory)][string]$BuildDir,
    [switch]$Force
  )

  if (-not $Force -and (Test-CMakeCacheUsable -Root $Root -BuildDir $BuildDir)) {
    Write-Host "==> CMake deja configure: $BuildDir"
    return
  }

  if (Test-Path $BuildDir) {
    Write-Host "==> Nettoyage build dir: $BuildDir"
    Remove-Item $BuildDir -Recurse -Force
  }
  New-Item -ItemType Directory -Path $BuildDir | Out-Null

  $cmake = Find-CMake
  $qt = Find-QtPrefix
  $vcpkg = Find-VcpkgToolchain
  $eigen = Find-EigenInclude $Root
  $qtDir = ($qt -replace '\\', '/')
  $eigenDir = ($eigen -replace '\\', '/')
  $vcpkgDir = ($vcpkg -replace '\\', '/')

  Write-Host "==> Configure ($BuildDir)"
  Write-Host "    Qt:    $qt"
  Write-Host "    Eigen: $eigen"
  Write-Host "    vcpkg: $vcpkg"

  $cfg = @(
    "`"$cmake`"",
    '-S', "`"$Root`"",
    '-B', "`"$BuildDir`"",
    '-G', 'Ninja',
    '-DCMAKE_BUILD_TYPE=Release',
    '-DST_USE_QT6=ON',
    '-DENABLE_PDF_EXPORT=ON',
    '-DENABLE_PDF_INPUT=ON',
    '-DBUILD_INSTALLER_BY_DEFAULT=OFF',
    "-DCMAKE_TOOLCHAIN_FILE=`"$vcpkgDir`"",
    "-DQt6_DIR=`"$qtDir/lib/cmake/Qt6`"",
    "-DCMAKE_PREFIX_PATH=`"$qtDir`"",
    "-DEIGEN3_INCLUDE_DIR=`"$eigenDir`""
  ) -join ' '

  Invoke-VsDevCommand -WorkingDirectory $Root -CommandLine $cfg
}

function Invoke-ProjectBuild {
  param(
    [Parameter(Mandatory)][string]$Root,
    [Parameter(Mandatory)][string]$BuildDir,
    [string[]]$Targets = @(
      'scantailor-experimental',
      'scantailor-experimental-cli',
      'compile_translations',
      'copy_to_build_dir'
    )
  )

  $cmake = Find-CMake
  foreach ($t in $Targets) {
    Write-Host "==> Build target: $t"
    $jobs = if ($env:NUMBER_OF_PROCESSORS) { $env:NUMBER_OF_PROCESSORS } else { 8 }
    $cmd = "`"$cmake`" --build `"$BuildDir`" --target $t -j $jobs"
    Invoke-VsDevCommand -WorkingDirectory $Root -CommandLine $cmd
  }
}

function New-RuntimePackage {
  param(
    [Parameter(Mandatory)][string]$Root,
    [Parameter(Mandatory)][string]$BuildDir,
    [Parameter(Mandatory)][string]$OutDir
  )

  $gui = Join-Path $BuildDir $script:ExeName
  $cli = Join-Path $BuildDir $script:CliName
  if (-not (Test-Path $gui)) { throw "EXE introuvable: $gui" }
  if (-not (Test-Path $cli)) { throw "CLI introuvable: $cli" }

  if (Test-Path $OutDir) { Remove-Item $OutDir -Recurse -Force }
  New-Item -ItemType Directory -Path $OutDir | Out-Null

  Copy-Item $gui $OutDir -Force
  Copy-Item $cli $OutDir -Force

  # DLLs natives (tiff/jpeg/zlib/lzma) deja copiees a cote de l'exe par copy_to_build_dir
  Get-ChildItem -Path $BuildDir -Filter '*.dll' -File | ForEach-Object {
    Copy-Item $_.FullName $OutDir -Force
  }

  $qt = Find-QtPrefix
  $windeploy = Join-Path $qt 'bin\windeployqt6.exe'
  if (-not (Test-Path $windeploy)) {
    $windeploy = Join-Path $qt 'bin\windeployqt.exe'
  }
  if (-not (Test-Path $windeploy)) {
    throw "windeployqt introuvable dans $qt"
  }

  Write-Host "==> windeployqt ($OutDir)"
  $guiOut = Join-Path $OutDir $script:ExeName
  # Passe par VsDevCmd pour que --compiler-runtime trouve VCINSTALLDIR.
  Invoke-VsDevCommand -WorkingDirectory $OutDir -CommandLine (
    "`"$windeploy`" --release --no-translations --compiler-runtime `"$guiOut`""
  )

  # Plugins Qt eventuellement deja presents dans le build dir
  foreach ($sub in @('platforms', 'imageformats', 'styles', 'tls', 'generic', 'iconengines', 'networkinformation')) {
    $src = Join-Path $BuildDir $sub
    $dst = Join-Path $OutDir $sub
    if (Test-Path $src) {
      New-Item -ItemType Directory -Path $dst -Force | Out-Null
      Copy-Item (Join-Path $src '*') $dst -Force -ErrorAction SilentlyContinue
    }
  }

  # Stylesheets ScanTailor
  $stylesSrc = Join-Path $Root 'src\stylesheets'
  $stylesDst = Join-Path $OutDir 'stylesheets'
  if (Test-Path $stylesSrc) {
    Copy-Item $stylesSrc $stylesDst -Recurse -Force
  }

  # Traductions app (+ qtbase deja placees par copy_to_build_dir / windeploy)
  $trDst = Join-Path $OutDir 'translations'
  New-Item -ItemType Directory -Path $trDst -Force | Out-Null
  Get-ChildItem $BuildDir -Filter 'scantailor-experimental_*.qm' -File | ForEach-Object {
    Copy-Item $_.FullName $trDst -Force
  }
  $buildTr = Join-Path $BuildDir 'translations'
  if (Test-Path $buildTr) {
    Copy-Item (Join-Path $buildTr '*') $trDst -Force
  }

  $readme = @"
$script:ProductName
====================

Executer: $script:ExeName
CLI:      $script:CliName

Ce dossier est autonome (DLL Qt + plugins + stylesheets inclus).

Si l'application refuse de demarrer, installe le runtime Visual C++ :
  vc_redist.x64.exe (inclus dans ce dossier)
"@
  Set-Content -Path (Join-Path $OutDir 'README.txt') -Value $readme -Encoding UTF8

  Write-Host "==> Runtime pret: $OutDir" -ForegroundColor Green
}

function New-PortableZip {
  param(
    [Parameter(Mandatory)][string]$RuntimeDir,
    [Parameter(Mandatory)][string]$ZipPath
  )
  if (Test-Path $ZipPath) { Remove-Item $ZipPath -Force }
  $parent = Split-Path $ZipPath -Parent
  if ($parent -and -not (Test-Path $parent)) {
    New-Item -ItemType Directory -Path $parent | Out-Null
  }
  Compress-Archive -Path (Join-Path $RuntimeDir '*') -DestinationPath $ZipPath -Force
  Write-Host "==> Portable: $ZipPath" -ForegroundColor Green
}

function New-SetupExe {
  param(
    [Parameter(Mandatory)][string]$RuntimeDir,
    [Parameter(Mandatory)][string]$SetupPath,
    [Parameter(Mandatory)][string]$Version
  )

  $makensis = Find-MakeNsis
  if (-not $makensis) {
    throw 'makensis.exe introuvable (installe NSIS pour generer le setup).'
  }

  if (Test-Path $SetupPath) { Remove-Item $SetupPath -Force }
  $setupParent = Split-Path $SetupPath -Parent
  if ($setupParent -and -not (Test-Path $setupParent)) {
    New-Item -ItemType Directory -Path $setupParent | Out-Null
  }

  $nsi = Join-Path $env:TEMP ("st-setup-" + [guid]::NewGuid().ToString('n') + '.nsi')
  $product = $script:ProductName
  $exe = $script:ExeName
  # NSIS attend des chemins Windows avec antislash.
  $installDirNsis = $script:DefaultInstallDir
  $outNsis = $SetupPath
  $stageNsis = $RuntimeDir.TrimEnd('\')

  @"
Unicode true
Name "$product $Version"
OutFile "$outNsis"
InstallDir "$installDirNsis"
RequestExecutionLevel admin
SetCompressor /SOLID lzma

Page directory
Page instfiles

Section "Install"
  SetOutPath "`$INSTDIR"
  File /r "$stageNsis\*.*"
  WriteUninstaller "`$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\$product" "DisplayName" "$product"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\$product" "DisplayVersion" "$Version"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\$product" "InstallLocation" "`$INSTDIR\"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\$product" "DisplayIcon" "`$INSTDIR\$exe"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\$product" "UninstallString" "`$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\$product" "Publisher" "ScanTailor PDF+"
  SetShellVarContext all
  CreateDirectory "`$SMPROGRAMS\$product"
  CreateShortCut "`$SMPROGRAMS\$product\$product.lnk" "`$INSTDIR\$exe"
  CreateShortCut "`$SMPROGRAMS\$product\Uninstall.lnk" "`$INSTDIR\Uninstall.exe"
SectionEnd

Section "Uninstall"
  SetShellVarContext all
  Delete "`$SMPROGRAMS\$product\$product.lnk"
  Delete "`$SMPROGRAMS\$product\Uninstall.lnk"
  RMDir "`$SMPROGRAMS\$product"
  DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\$product"
  RMDir /r "`$INSTDIR"
SectionEnd
"@ | Set-Content -Path $nsi -Encoding UTF8

  try {
    Write-Host "==> NSIS setup: $SetupPath"
    & $makensis /V2 $nsi
    if ($LASTEXITCODE -ne 0) { throw "makensis a echoue (code $LASTEXITCODE)" }
    if (-not (Test-Path $SetupPath)) { throw "Setup non produit: $SetupPath" }
    Write-Host "==> Setup: $SetupPath" -ForegroundColor Green
  }
  finally {
    Remove-Item $nsi -Force -ErrorAction SilentlyContinue
  }
}

function Install-RuntimeTo {
  param(
    [Parameter(Mandatory)][string]$RuntimeDir,
    [Parameter(Mandatory)][string]$InstallDir,
    [string]$Version = ''
  )

  Write-Host "==> Install vers $InstallDir"
  if (-not (Test-Path $RuntimeDir)) {
    throw "Runtime introuvable: $RuntimeDir"
  }

  Get-Process -Name 'scantailor-experimental' -ErrorAction SilentlyContinue |
    Stop-Process -Force -ErrorAction SilentlyContinue

  if (Test-Path $InstallDir) {
    Remove-Item $InstallDir -Recurse -Force
  }
  New-Item -ItemType Directory -Path $InstallDir -Force | Out-Null
  Copy-Item (Join-Path $RuntimeDir '*') $InstallDir -Recurse -Force

  $exe = Join-Path $InstallDir $script:ExeName
  $product = $script:ProductName
  $startDir = Join-Path ([Environment]::GetFolderPath('CommonPrograms')) $product
  New-Item -ItemType Directory -Path $startDir -Force | Out-Null

  $ws = New-Object -ComObject WScript.Shell
  $lnk = $ws.CreateShortcut((Join-Path $startDir "$product.lnk"))
  $lnk.TargetPath = $exe
  $lnk.WorkingDirectory = $InstallDir
  $lnk.Save()

  $vcRedist = Join-Path $InstallDir 'vc_redist.x64.exe'
  if (Test-Path $vcRedist) {
    Write-Host '==> Installation VC++ Redistributable (silencieuse)'
    $p = Start-Process -FilePath $vcRedist -ArgumentList '/install','/quiet','/norestart' -Wait -PassThru
    if ($p.ExitCode -notin 0, 1638, 3010) {
      Write-Host "    Avertissement: vc_redist code $($p.ExitCode)" -ForegroundColor Yellow
    }
  }

  WriteRegInstallInfo -InstallDir $InstallDir -Version $Version
  Write-Host "==> Installe: $exe" -ForegroundColor Green
}

function WriteRegInstallInfo {
  param(
    [Parameter(Mandatory)][string]$InstallDir,
    [string]$Version = ''
  )
  $product = $script:ProductName
  $key = "HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall\$product"
  New-Item -Path $key -Force | Out-Null
  Set-ItemProperty -Path $key -Name 'DisplayName' -Value $product
  Set-ItemProperty -Path $key -Name 'InstallLocation' -Value ($InstallDir.TrimEnd('\') + '\')
  Set-ItemProperty -Path $key -Name 'DisplayIcon' -Value (Join-Path $InstallDir $script:ExeName)
  Set-ItemProperty -Path $key -Name 'Publisher' -Value 'ScanTailor PDF+'
  if ($Version) {
    Set-ItemProperty -Path $key -Name 'DisplayVersion' -Value $Version
  }
  $uninstallCmd = "powershell.exe -NoProfile -ExecutionPolicy Bypass -Command `"Remove-Item -LiteralPath '$InstallDir' -Recurse -Force; Remove-Item -LiteralPath '$key' -Recurse -Force -ErrorAction SilentlyContinue; `$sm = Join-Path ([Environment]::GetFolderPath('CommonPrograms')) '$product'; if (Test-Path `$sm) { Remove-Item `$sm -Recurse -Force }`""
  Set-ItemProperty -Path $key -Name 'UninstallString' -Value $uninstallCmd
}
