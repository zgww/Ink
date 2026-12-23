param([string]$Server, [string]$Test)
$ErrorActionPreference = 'Stop'
$info = [Diagnostics.ProcessStartInfo]::new($Server, '0')
$info.UseShellExecute = $false
$info.RedirectStandardOutput = $true
$relay = [Diagnostics.Process]::Start($info)
try {
    $line = $relay.StandardOutput.ReadLine()
    if ($line -notmatch 'listening on :(\d+)$') { throw "Server startup failed: $line" }
    & $Test $Matches[1]
    exit $LASTEXITCODE
} finally {
    if (!$relay.HasExited) { $relay.Kill() }
    $relay.WaitForExit()
    $relay.Dispose()
}
