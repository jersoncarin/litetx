# LiteTX test runner for Windows: runs tests/run.sh inside WSL (needs gcc there).
#   .\tests\run.ps1            run everything
#   .\tests\run.ps1 core msp   run only the named tests
#   .\tests\run.ps1 -v core    with full logs
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    wsl bash tests/run.sh @args
    exit $LASTEXITCODE
} finally {
    Pop-Location
}
