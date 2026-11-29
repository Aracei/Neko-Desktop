param([string]$Toolchain=(Join-Path $env:USERPROFILE '.codex/tools/w64devkit/w64devkit/bin'))
$ErrorActionPreference='Stop'
if(!(Test-Path "$Toolchain/g++.exe")){throw 'Pass the w64devkit bin path using -Toolchain.'}
$env:PATH="$Toolchain;$env:PATH"
Push-Location "$PSScriptRoot/native"
try{
 & "$Toolchain/windres.exe" skin.rc -o skin.o
 if($LASTEXITCODE){throw 'Resource build failed'}
 & "$Toolchain/g++.exe" -std=c++17 -O2 -Wall -Wextra -s -static -municode -mwindows -o "../Neko Desktop.exe" cat.cpp skin.o -lgdiplus -lole32 -luuid -lshell32 -lgdi32 -luser32 -ladvapi32
 if($LASTEXITCODE){throw 'Windows build failed'}
}finally{Pop-Location}
