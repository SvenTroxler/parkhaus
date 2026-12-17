# Baut den Kassen-Simulator (benoetigt g++, z.B. MinGW-w64 / WinLibs)
$wurzel = Resolve-Path "$PSScriptRoot\..\.."
$src = "$wurzel\lib\parksystem\src"
g++ -std=gnu++17 -Wall -O1 -I"$src" `
  "$PSScriptRoot\kassen_simulator.cpp" "$src\kasse.cpp" "$src\kassen_api.cpp" "$src\json.cpp" `
  -o "$PSScriptRoot\kassen_simulator.exe" -lws2_32 -static
if ($LASTEXITCODE -eq 0) { Write-Output "OK: $PSScriptRoot\kassen_simulator.exe" }
