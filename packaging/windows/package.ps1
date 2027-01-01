<#
.SYNOPSIS
Packs a Release build into an installer and a zip.

.DESCRIPTION
Writes LG-Flow-<version>-setup.exe (the desktop app and the command-line
programs) and lgflow-<version>-windows-x64.zip (the same plus the older
lgflow_ui, when it was built). Needs windeployqt and Inno Setup 6.

.EXAMPLE
powershell -ExecutionPolicy Bypass -File packaging\windows\package.ps1
#>
param(
    [string]$Version,
    [string]$BuildDir = 'build',
    [string]$OutDir = 'build/package',
    [switch]$RequireUi
)
$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..\..')

$cmake = [regex]::Match((Get-Content CMakeLists.txt -Raw), 'project\(LG-Flow VERSION ([\d.]+)')
$number = $cmake.Groups[1].Value
if (-not $Version) {
    # Not a release: the commit tells which build it is.
    $Version = "$number-" + (git rev-parse --short HEAD)
}

function Find-Tool($name, $places) {
    $command = Get-Command $name -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    foreach ($place in $places) { if ($place -and (Test-Path $place)) { return $place } }
    throw "$name was not found"
}

$qt = Select-String "$BuildDir/CMakeCache.txt" -Pattern '^Qt6_DIR:[^=]*=(.*)/lib/cmake/Qt6$' |
    ForEach-Object { $_.Matches[0].Groups[1].Value }
$windeployqt = Find-Tool 'windeployqt' @("$qt/bin/windeployqt.exe")
$iscc = Find-Tool 'iscc' @(
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
    "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
    "$env:ProgramFiles\Inno Setup 6\ISCC.exe")

New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$name = "lgflow-$Version-windows-x64"
$stage = Join-Path $OutDir $name
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory $stage | Out-Null

foreach ($exe in 'lgflow', 'lgflow_app', 'lgflow_validate_lid') {
    $source = "$BuildDir/Release/$exe.exe"
    if (-not (Test-Path $source)) { throw "missing $source (is Qt found?)" }
    Copy-Item $source $stage
}
# The mesh generator, with its licence.
$gmsh = "$BuildDir/Release/gmsh.dll"
if (-not (Test-Path $gmsh)) { throw 'missing gmsh.dll (is Gmsh found?)' }
Copy-Item $gmsh $stage
# The 3D view: the build put the DLLs of VTK that it needs beside the app.
$vtk = Get-ChildItem "$BuildDir/Release" -Filter vtk*.dll
if (-not $vtk) { throw 'missing the DLLs of VTK (is VTK found?)' }
$vtk | Copy-Item -Destination $stage

# Qt's DLLs and the plugins, which are loaded by name and live in subfolders.
& $windeployqt --no-translations --no-compiler-runtime --no-system-d3d-compiler --no-system-dxc-compiler `
    --no-opengl-sw --verbose 0 "$stage/lgflow_app.exe" | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'windeployqt failed' }

# App-local MSVC runtime, so no Visual C++ Redistributable install is needed.
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$crt = Get-ChildItem "$vs\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT" -Directory |
    Sort-Object FullName | Select-Object -Last 1
if (-not $crt) { throw 'MSVC runtime redist folder not found' }
Copy-Item "$($crt.FullName)\*.dll" $stage

Copy-Item -Recurse cases $stage
Copy-Item LICENSE, README.md, CHANGELOG.md, THIRD-PARTY.md $stage
New-Item -ItemType Directory "$stage/licenses" | Out-Null
Copy-Item src/app/fonts/OFL-*.txt "$stage/licenses"
Copy-Item packaging/windows/gmsh-licence.txt "$stage/licenses/gmsh.txt"
Copy-Item packaging/licenses/Qt-*.txt "$stage/licenses"
# VTK keeps its own licence and those of the libraries inside it in one folder.
$vtkDir = (Select-String -Path "$BuildDir/CMakeCache.txt" -Pattern '^VTK_DIR:PATH=(.+)$').Matches[0].Groups[1].Value
Copy-Item -Recurse (Join-Path $vtkDir '../licenses/VTK') "$stage/licenses/VTK"

& $iscc /Qp "/DAppVersion=$Version" "/DAppNumber=$number" "/DStage=$stage" "/O$OutDir" `
    packaging/windows/lgflow.iss
if ($LASTEXITCODE -ne 0) { throw 'Inno Setup failed' }

# The older SFML window is only in the zip, with the DLLs the build put beside it.
if (Test-Path "$BuildDir/Release/lgflow_ui.exe") {
    Copy-Item "$BuildDir/Release/lgflow_ui.exe" $stage
    # By name, so that no library slips in without its licence.
    $ports = [ordered]@{ sfml = 'sfml-*.dll'; freetype = 'freetype.dll'; harfbuzz = 'harfbuzz.dll'
                         sheenbidi = 'SheenBidi.dll'; brotli = 'brotli*.dll'; bzip2 = 'bz2.dll'
                         libpng = 'libpng16.dll'; zlib = 'z*.dll', 'libz.dll' }  # zlib 1.4 has the second name
    $share = (Resolve-Path (Join-Path $vtkDir '..')).Path
    foreach ($port in $ports.Keys) {
        $dlls = $ports[$port] | ForEach-Object { Get-ChildItem "$BuildDir/Release" -Filter $_ }
        if (-not $dlls) { continue }
        $dlls | Copy-Item -Destination $stage
        Copy-Item "$share/$port/copyright" "$stage/licenses/$port.txt" -ErrorAction Stop
    }
    $unknown = Get-ChildItem "$BuildDir/Release" -Filter *.dll | Where-Object {
        $_.Name -notmatch '^(gtest|gmock|dxcompiler|dxil|d3dcompiler)' -and
        -not (Test-Path (Join-Path $stage $_.Name)) }
    if ($unknown) { throw "DLLs without a licence in this script: $($unknown.Name -join ', ')" }
} elseif ($RequireUi) {
    throw 'lgflow_ui.exe was not built (is SFML found?)'
}
$zip = "$stage.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path $stage -DestinationPath $zip
Get-ChildItem $OutDir -File | Where-Object { $_.Name -like "*$Version*" } |
    ForEach-Object { '{0}  {1:n1} MB' -f $_.FullName, ($_.Length / 1MB) }
