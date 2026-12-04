# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

# Sets up the x64 developer environment of the latest Visual Studio for the next steps of a GitHub Actions job: the
# variables that vcvars64.bat changes go to GITHUB_ENV, and CC and CXX name the compiler, so that CMake with Ninja
# takes MSVC and not another compiler of PATH (the runners have MinGW there).
#
#   msvc-dev-env.ps1 -Compiler cl|clang-cl
#
# clang-cl is the one of Visual Studio, as with the ClangCL toolset. The CMake of Visual Studio is left out of PATH,
# so the job keeps the CMake of the runner; Ninja comes from Visual Studio when it has one.

param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('cl', 'clang-cl')]
    [string] $Compiler
)

$ErrorActionPreference = 'Stop'

if (-not $env:GITHUB_ENV) {
    throw 'GITHUB_ENV is not set'
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath

if (-not $vs) {
    throw 'No Visual Studio with the x64 C++ tools'
}

$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$lines = & cmd.exe /d /c "`"$vcvars`" >nul && set"

if ($LASTEXITCODE -ne 0) {
    throw "$vcvars failed"
}

$before = @{}
Get-ChildItem env: | ForEach-Object { $before[$_.Name] = $_.Value }

$cmakeOfVs = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
$values = [ordered]@{}

foreach ($line in $lines) {
    if ($line -notmatch '^([^=]+)=(.*)$') {
        continue
    }

    $name = $Matches[1]
    $value = $Matches[2]

    if ($name -eq 'Path') {
        $value = (($value -split ';') | Where-Object { $_.TrimEnd('\') -ne $cmakeOfVs }) -join ';'
    }

    if ($before[$name] -ne $value) {
        $values[$name] = $value
    }
}

# Not every edition's vcvars64.bat puts the Ninja of Visual Studio on PATH.
$ninjaOfVs = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja'
$path = if ($values.Contains('Path')) { $values['Path'] } else { $env:Path }

if (Test-Path -LiteralPath (Join-Path $ninjaOfVs 'ninja.exe')) {
    $values['Path'] = "$ninjaOfVs;$path"
} elseif (-not (Get-Command ninja.exe -ErrorAction SilentlyContinue)) {
    throw "No Ninja in $vs or on PATH"
}

$values['CC'] = if ($Compiler -eq 'clang-cl') { Join-Path $vs 'VC\Tools\Llvm\x64\bin\clang-cl.exe' } else { 'cl' }
$values['CXX'] = $values['CC']

if ($Compiler -eq 'clang-cl' -and -not (Test-Path -LiteralPath $values['CC'])) {
    throw "No clang-cl in $vs (the C++ Clang tools of Visual Studio)"
}

foreach ($entry in $values.GetEnumerator()) {
    "$($entry.Key)=$($entry.Value)" | Out-File -FilePath $env:GITHUB_ENV -Append -Encoding utf8
}

Write-Host "Visual Studio: $vs"
Write-Host "Compiler: $($values['CC'])"
Write-Host "Variables: $($values.Keys -join ', ')"
