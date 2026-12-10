param(
    [Parameter(Mandatory = $true)]
    [ValidateSet("configure", "build", "test", "run", "all")]
    [string]$Action,

    [ValidateSet("debug", "release")]
    [string]$Mode = "release"
)

$ErrorActionPreference = "Stop"
$Preset = if ($Mode -eq "release") { "windows-x64-release" } else { "windows-x64-debug" }

function Import-MsvcEnv {
    if (Get-Command cl.exe -ErrorAction SilentlyContinue) {
        return
    }
    $vcvars = $null
    $knownPaths = @(
        "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
        "${env:ProgramFiles}\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
        "${env:ProgramFiles}\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat",
        "${env:ProgramFiles}\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
    )
    foreach ($p in $knownPaths) {
        if (Test-Path $p) {
            $vcvars = $p
            break
        }
    }
    if (-not $vcvars) {
        $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
        if (Test-Path $vswhere) {
            $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
            if ($vsPath) {
                $candidate = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
                if (Test-Path $candidate) { $vcvars = $candidate }
            }
        }
    }
    if (-not $vcvars) {
        throw "MSVC C++ Tools (vcvars64.bat) not found. Install Visual Studio 2022 Build Tools with 'Desktop development with C++'."
    }
    $envLines = cmd /c "`"$vcvars`" >nul 2>&1 && set"
    foreach ($line in $envLines) {
        if ($line -match "^([^=]+)=(.*)$") {
            [System.Environment]::SetEnvironmentVariable($matches[1], $matches[2], "Process")
        }
    }
}

Import-MsvcEnv

if ($Action -in @("configure", "build", "test", "all")) {
    cmake --preset $Preset
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
if ($Action -in @("build", "test", "all")) {
    cmake --build --preset $Preset
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
if ($Action -in @("test", "all")) {
    ctest --build-config $(if ($Mode -eq "release") { "Release" } else { "Debug" }) --test-dir "build/$Preset" --output-on-failure
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
if ($Action -in @("run", "all")) {
    & ".\build\$Preset\PhantasyStarAlgolClassic.exe"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
