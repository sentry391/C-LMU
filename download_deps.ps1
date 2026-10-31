param(
    [string]$OutputDir = "vendor"
)

$ErrorActionPreference = "Stop"
$BaseUrl = "https://raw.githubusercontent.com"

Write-Host "Downloading dependencies to $OutputDir ..." -ForegroundColor Cyan

# Create vendor directories
New-Item -ItemType Directory -Path "$OutputDir\imgui"        -Force | Out-Null
New-Item -ItemType Directory -Path "$OutputDir\imgui\backends" -Force | Out-Null
New-Item -ItemType Directory -Path "$OutputDir\nlohmann"     -Force | Out-Null

# nlohmann/json single header
Write-Host "[1/8] nlohmann/json.hpp" -ForegroundColor Yellow
Invoke-WebRequest -Uri "$BaseUrl/nlohmann/json/v3.11.3/single_include/nlohmann/json.hpp" `
    -OutFile "$OutputDir\nlohmann\json.hpp"

# Dear ImGui core
$imguiTag = "v1.91.8-docking"

$imguiFiles = @(
    "imgui.cpp", "imgui.h", "imgui_draw.cpp", "imgui_internal.h",
    "imgui_tables.cpp", "imgui_widgets.cpp", "imconfig.h",
    "imstb_rectpack.h", "imstb_textedit.h", "imstb_truetype.h"
)
$i = 1
foreach ($f in $imguiFiles) {
    $i++
    Write-Host "[$i/8] imgui/$f ($imguiTag)" -ForegroundColor Yellow
    Invoke-WebRequest -Uri "$BaseUrl/ocornut/imgui/$imguiTag/$f" `
        -OutFile "$OutputDir\imgui\$f"
}

# Dear ImGui backends
$backendFiles = @(
    "imgui_impl_win32.cpp", "imgui_impl_win32.h",
    "imgui_impl_dx11.cpp", "imgui_impl_dx11.h"
)
foreach ($f in $backendFiles) {
    $i++
    Write-Host "[$i/8] imgui/backends/$f ($imguiTag)" -ForegroundColor Yellow
    Invoke-WebRequest -Uri "$BaseUrl/ocornut/imgui/$imguiTag/backends/$f" `
        -OutFile "$OutputDir\imgui\backends\$f"
}

Write-Host "Done! All dependencies downloaded to $OutputDir" -ForegroundColor Green
