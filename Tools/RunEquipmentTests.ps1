# Run against the latest Development Editor build. Use -Verbose for the full UE log.
[CmdletBinding(DefaultParameterSetName = 'Suite')]
param(
    [Parameter(ParameterSetName = 'Suite')]
    [ValidateSet('Quick', 'Plugins', 'Game', 'Equipment', 'Projectiles', 'Multiplayer', 'Range', 'Full')]
    [string] $Suite = 'Quick',
    [Parameter(ParameterSetName = 'Prefix', Mandatory)]
    [ValidatePattern('^[A-Za-z][A-Za-z0-9_.]*$')]
    [string] $TestPrefix,
    [ValidateSet('Generic', 'Iris', 'Both')]
    [string] $Replication = 'Generic',
    [string] $EngineRoot
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$project = Join-Path $root 'GameplaySample.uproject'
if (-not $EngineRoot) {
    $local = Join-Path $root 'AGENTS.local.md'
    $version = (Get-Content -LiteralPath $project -Raw | ConvertFrom-Json).EngineAssociation
    $candidates = @(
        if ((Test-Path -LiteralPath $local) -and
            (Get-Content -LiteralPath $local -Raw) -match '(?m)^.*?UE_ROOT[^\r\n]*?[:=][*\s`]*([A-Za-z]:[/\\][^`\r\n]+)') {
            $Matches[1].Trim()
        }
        $env:UE_ROOT
        "$env:USERPROFILE/Epic Games/UE_$version"
        "C:/Program Files/Epic Games/UE_$version"
    )
    $EngineRoot = $candidates | Where-Object {
        $_ -and (Test-Path -LiteralPath "$_/Engine/Binaries/Win64/UnrealEditor-Cmd.exe")
    } | Select-Object -First 1
}
$editor = "$EngineRoot/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
if (-not $EngineRoot -or -not (Test-Path -LiteralPath $editor)) {
    throw 'UnrealEditor-Cmd.exe not found. Supply -EngineRoot or set UE_ROOT.'
}

# Quick runs the plugin suites and the game's in-memory integrations in one editor process.
$plugins = @('Equipment.', 'GameplayMassProjectile.')
$game = @('GameplaySampleNet.', 'GameplaySample.')
$label = if ($TestPrefix) { $TestPrefix } else { $Suite }
$prefixes = if ($TestPrefix) {
    $TestPrefix
} else {
    switch ($Suite) {
        Quick       { $plugins + 'GameplaySampleNet.Equipment.' }
        Plugins     { $plugins }
        Game        { $game }
        Equipment   { 'Equipment.', 'GameplaySampleNet.Equipment.' }
        Projectiles { 'GameplayMassProjectile.' }
        Multiplayer { 'GameplaySampleNet.Multiplayer.' }
        Range       { 'GameplaySample.Range.' }
        Full        { $plugins + $game }
    }
}
$filter = '^' + ($prefixes -join '+^')
$required = @($prefixes)
if (-not $TestPrefix -and $Suite -in 'Game', 'Full') {
    # The in-memory and multiplayer suites share a root. Detect either disappearing.
    $required += 'GameplaySampleNet.Equipment.', 'GameplaySampleNet.Multiplayer.'
}
$baseArguments = @(
    $project, "-ExecCmds=Automation RunTests $filter", '-TestExit=Automation Test Queue Empty',
    '-unattended', '-nopause', '-nop4', '-nosplash', '-NullRHI', '-stdout', '-FullStdOutLogOutput',
    '-ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False',
    '-NoSaveConfig'
)
$models = if ($Replication -eq 'Both') { 'Generic', 'Iris' } else { $Replication }
foreach ($model in $models) {
    $arguments = $baseArguments
    if ($model -eq 'Iris') {
        $arguments += @(
            '-EnablePlugins=Iris', '-UseIrisReplication=1',
            '-ini:Engine:[SystemSettings]:net.SubObjects.DefaultUseSubObjectReplicationList=1,[SystemSettings]:net.IsPushModelEnabled=1'
        )
    } else {
        $arguments += '-UseIrisReplication=0'
    }

    $timer = [Diagnostics.Stopwatch]::StartNew()
    $selected = 0
    $passed = [Collections.Generic.HashSet[string]]::new()
    Write-Output "Running $label ($model) $filter"
    & $editor @arguments | ForEach-Object {
        if ($_ -match 'Found (\d+) automation tests?') { $selected = [int] $Matches[1] }
        if ($_ -match 'Test Completed\. Result=\{Success\}.*Path=\{(.+)\}') {
            $null = $passed.Add($Matches[1])
        }
        if ($_ -match ': Error:|Fatal error|Result=\{(?!Success)|No automation tests matched|tests performed') {
            Write-Output $_
        } else {
            Write-Verbose $_
        }
    }
    $code = $LASTEXITCODE
    Write-Output ("$label ($model) passed $($passed.Count) of $selected tests in {0:N1}s" -f $timer.Elapsed.TotalSeconds)
    if ($code -ne 0) { throw "UnrealEditor-Cmd exited with code $code" }
    if (!$selected) { throw "No tests matched $filter" }
    if ($passed.Count -ne $selected) { throw 'Some tests failed, were skipped or did not complete. See Saved/Logs/GameplaySample.log.' }
    foreach ($prefix in $required) {
        if (!($passed -like "$prefix*")) { throw "No tests matched ^$prefix in $label ($model)" }
    }
}
