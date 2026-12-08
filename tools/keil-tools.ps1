function Find-KeilTools {
    param([string]$KeilRoot)

    $roots = @()
    if ($KeilRoot) { $roots += $KeilRoot }
    foreach ($key in @('HKLM:\SOFTWARE\WOW6432Node\Keil\Products\MDK',
                       'HKLM:\SOFTWARE\Keil\Products\MDK')) {
        $entry = Get-ItemProperty -LiteralPath $key -ErrorAction SilentlyContinue
        if ($entry -and $entry.Path) {
            $registered = $entry.Path.TrimEnd('\', '/')
            if ((Split-Path -Leaf $registered) -eq 'ARM') {
                $roots += Split-Path -Parent $registered
            } else {
                $roots += $registered
            }
        }
    }
    foreach ($root in ($roots | Select-Object -Unique)) {
        $uv4 = Join-Path $root 'UV4/UV4.exe'
        $fromelf = Join-Path $root 'ARM/ARMCC/bin/fromelf.exe'
        if ((Test-Path -LiteralPath $uv4 -PathType Leaf) -and
            (Test-Path -LiteralPath $fromelf -PathType Leaf)) {
            return [pscustomobject]@{ Root=$root; UV4=$uv4; FromElf=$fromelf }
        }
    }
    throw 'Keil ARM Compiler 5 not found. Pass -KeilRoot with the MDK installation directory.'
}
