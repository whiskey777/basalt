# Build the rebase branch in the SOURCE dir only. Does NOT stop the service.
# Usage: powershell -NoProfile -ExecutionPolicy Bypass -File build-rebase.ps1
$ErrorActionPreference = 'Stop'
Set-Location 'C:\GitRepos\Basalt'
$vcvars = '"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat" x64 -vcvars_ver=14.44'
& cmd.exe /c "$vcvars >nul 2>&1 && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release > cmake-configure.log 2>&1"
if ($LASTEXITCODE -ne 0) { Write-Error "cmake configure failed, see cmake-configure.log"; exit 1 }
if (-not (Select-String -Path 'build\CMakeCache.txt' -Pattern '^BASALT_MODELS:STRING=all$' -Quiet)) {
    Write-Error 'BASALT_MODELS is not all in build/CMakeCache.txt'; exit 1
}
& cmd.exe /c "$vcvars >nul 2>&1 && cmake --build build -j 8 > cmake-build.log 2>&1"
if ($LASTEXITCODE -ne 0) { Write-Error "cmake build failed, see cmake-build.log"; exit 1 }
Get-Item 'bin\basalt.exe' | Select-Object FullName, Length, LastWriteTime
