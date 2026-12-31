# Runs vkd3d-proton tests (d12copy.exe), one process each, Jobs at a time, names from tests.txt. Results: results.txt, logs of the failed ones in fail/.
param([string]$Dir, [switch]$Control, [switch]$Etw, [switch]$Warn, [int]$Jobs=1, [int]$Limit=25, [string]$Config) # Control: the DLLs beside the program, our driver not registered
$ErrorActionPreference='Stop'; if ($Config) {$env:VKD3D_CONFIG=$Config}; $wer='HKLM:\SOFTWARE\Microsoft\Windows\Windows Error Reporting\ExcludedApplications'; $t=Get-Date; $i='ACPI\GRNT0710\0'; $s='HKLM:\SYSTEM\CurrentControlSet\Services\garnetwddm'
Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices; using System.Text;
public static class K {
  [DllImport("gdi32")] static extern int D3DKMTEnumAdapters(byte[] a);
  [StructLayout(LayoutKind.Sequential)] struct Q { public uint h; public uint type; public IntPtr p; public uint size; }
  [DllImport("gdi32")] static extern int D3DKMTQueryAdapterInfo(ref Q q);
  [StructLayout(LayoutKind.Sequential)] struct C { public uint h; }
  [DllImport("gdi32")] static extern int D3DKMTCloseAdapter(ref C c);
  public static string Names() {
    var b = new byte[4 + 16 * 20]; var o = new StringBuilder(); int r = D3DKMTEnumAdapters(b);
    o.AppendFormat("enum {0:x8} n {1}\n", r, BitConverter.ToUInt32(b, 0));
    for (int n = 0; n < BitConverter.ToUInt32(b, 0); n++) {
      uint h = BitConverter.ToUInt32(b, 4 + n * 20);
      for (int v = 2; v < 4; v++) {
        IntPtr p = Marshal.AllocHGlobal(524); for (int z = 0; z < 524; z++) Marshal.WriteByte(p, z, 0); Marshal.WriteInt32(p, v);
        var q = new Q { h = h, type = 1, p = p, size = 524 }; r = D3DKMTQueryAdapterInfo(ref q);
        o.AppendFormat("  adapter {0} dx{1}: {2:x8} {3}\n", n, v == 2 ? 11 : 12, r, Marshal.PtrToStringUni(p + 4)); Marshal.FreeHGlobal(p);
      }
      var c = new C { h = h }; D3DKMTCloseAdapter(ref c);
    }
    return o.ToString();
  }
}
'@
$Dir=(Resolve-Path $Dir).Path
if ((Get-ItemProperty 'HKLM:\SOFTWARE\Garnet\D3D12' -EA 0).AllowOtherPrograms -eq 1) {throw 'override enabled'}
foreach ($line in Get-Content "$Dir\SHA256SUMS") {
  $hash,$file=$line -split '\s+',2
  if ((Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $Dir (Split-Path -Leaf $file))).Hash -ne $hash) {throw "hash mismatch: $file"}
}
$start=(Get-ItemProperty $s).Start
if ($start -notin 3,4) {throw 'unexpected service start value'}
$drv=(Get-PnpDeviceProperty -InstanceId $i -KeyName DEVPKEY_Device_Driver).Data
$k="HKLM:\SYSTEM\CurrentControlSet\Control\Class\$drv"
$old=[string[]](Get-ItemProperty $k).UserModeDriverName
if ($old.Count -notin 3,4) { throw 'expected three or four entries' } # four: the installed driver, back at the end
function restart {
  try {
    Set-ItemProperty $s Start 3
    pnputil /disable-device $i | Out-Host
    $disable=$LASTEXITCODE
    Start-Sleep 3
    pnputil /enable-device $i | Out-Host
    if ($LASTEXITCODE -or $disable) {throw 'adapter restart failed'}
  } finally { Set-ItemProperty $s Start $start }
  Start-Sleep 8
}
try {
  Set-Location $Dir
  if ((Test-Path d12copy.log) -or (Test-Path engine.log)) {throw 'already tried'}
  $env:VKD3D_DEBUG='info'; $env:VKD3D_LOG_FILE="$Dir\engine.log"
  if (-not $Control) {
  Set-ItemProperty $k UserModeDriverName ([string[]]($old[0..2] + "$Dir\garnet_d3d12umd.dll")) -Type MultiString
  '== before restart'; [K]::Names()
  restart
  '== after restart'; $names=[K]::Names(); $names
  if (-not $names.Contains("$Dir\garnet_d3d12umd.dll")) {throw 'UMD name not active'}
  }
  Add-Type -Namespace W -Name P -MemberDefinition '[DllImport("kernel32")] public static extern uint SetThreadExecutionState(uint f);'
  [void][W.P]::SetThreadExecutionState([uint32]2147483651)
  $env:VKD3D_DEBUG=$(if ($Warn) {'warn'} else {'err'}); New-Item -ItemType Directory fail | Out-Null
  # Windows' error report took 5 s for each crash; off for this program while the tests run.
  if (-not (Test-Path $wer)) {New-Item $wer | Out-Null}
  Set-ItemProperty $wer d12copy.exe 1 -Type DWord
  $rc=0; $hung=0; $stop=$false; $todo=[Collections.Generic.Queue[string]]::new([string[]](Get-Content tests.txt))
  $slots=@(1..$Jobs | % { New-Item -ItemType Directory "w$_" | Out-Null; Copy-Item d12copy.exe "w$_"
    if ($Control) {Copy-Item *.dll "w$_"}; [pscustomobject]@{dir="$Dir\w$_"; p=$null; n=''; w=$null} })
  while (($todo.Count -and -not $stop) -or ($slots | ? {$_.p})) {
    foreach ($s1 in $slots) {
      if (-not $s1.p) {
        if ($stop -or -not $todo.Count) {continue}
        $s1.n=$todo.Dequeue(); $env:VKD3D_TEST_MATCH=$s1.n; $env:VKD3D_LOG_FILE="$($s1.dir)\engine.log"
        if ($Etw) {logman create trace gd12 -p Microsoft-Windows-Direct3D12 0xFFFFFFFFFFFFFFFF 0xff -o "$Dir\t.etl" -ets | Out-Null}
        $s1.w=[Diagnostics.Stopwatch]::StartNew()
        $s1.p=Start-Process "$($s1.dir)\d12copy.exe" -WorkingDirectory $s1.dir -NoNewWindow -PassThru -RedirectStandardOutput "$($s1.dir)\o.txt" -RedirectStandardError "$($s1.dir)\e.txt"
        $null=$s1.p.Handle; continue
      }
      $late=$s1.w.Elapsed.TotalSeconds -gt $Limit
      if (-not $s1.p.HasExited -and -not $late) {continue}
      if ($s1.p.HasExited) {$s1.p.WaitForExit(); $code='{0:x}' -f $s1.p.ExitCode} else {$s1.p.Kill(); $s1.p.WaitForExit(); $code='hang'}
      $n=$s1.n; $o="$($s1.dir)\o.txt"; $l="$($s1.dir)\d12copy.log"; $e="$($s1.dir)\engine.log"; $s1.p=$null
      if ($Etw) {logman stop gd12 -ets | Out-Null; tracerpt "$Dir\t.etl" -o "$Dir\fail\$n.xml" -of XML -y | Out-Null; Remove-Item "$Dir\t.etl"}
      $sum=[string](Select-String -Path $o -Pattern 'tests executed \((.*)\)' | % {$_.Matches[0].Groups[1].Value} | Select-Object -Last 1)
      "$n|$code|$([int]$s1.w.Elapsed.TotalMilliseconds)|$sum" | Tee-Object -Append results.txt
      $lost=(Test-Path $l) -and (Select-String -Quiet -Path $l,$o -Pattern '887a000[567]')
      if ($code -ne '0') {
        Get-Content $o,"$($s1.dir)\e.txt" -EA 0 | Select-Object -First 400 | Set-Content "fail\$n.txt"
        if (Test-Path $l) {Get-Content $l -Tail 400 | Set-Content "fail\$n.log"}
        if (Test-Path $e) {Get-Content $e -Tail 300 | Set-Content "fail\$n.eng"}
      }
      Remove-Item $l,$e -EA 0
      if ($code -eq 'hang') {$hung++} else {$hung=0}
      if ($hung -ge 8) {'STOP: eight hangs in a row'; $stop=$true}
      if ($lost -or $code -eq 'hang') { # Windows restarts after five GPU resets in a minute
        $now=Get-Date
        if (@(Get-WinEvent -FilterHashtable @{LogName='System';ProviderName='Microsoft-Windows-WHEA-Logger';StartTime=$t} -EA 0).Count) {'STOP: WHEA'; $stop=$true}
        $r=@(Get-WinEvent -FilterHashtable @{LogName='System';ProviderName='Display';Id=4101;StartTime=$now.AddMinutes(-1)} -EA 0).Count
        if ($r -ge 2) {"$r GPU resets in a minute: wait"; Start-Sleep 40}
      }
    }
    Start-Sleep -Milliseconds 20
  }
} finally {
  Remove-ItemProperty $wer d12copy.exe -EA 0
  if (-not $Control) {Set-ItemProperty $k UserModeDriverName $old -Type MultiString}
}
if (Test-Path fail) {Compress-Archive fail fail.zip -Force}
$whea=@(Get-WinEvent -FilterHashtable @{LogName='System';ProviderName='Microsoft-Windows-WHEA-Logger';StartTime=$t} -EA 0).Count
$crash=@(Get-WinEvent -FilterHashtable @{LogName='Application';Id=1000;StartTime=$t} -EA 0).Count
"whea $whea crashes $crash"
if ($whea) {exit 1}
