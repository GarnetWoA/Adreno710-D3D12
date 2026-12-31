# d12b.ps1 of the compute run plus an ETW trace of the D3D12 runtime; asks the kernel which D3D12 driver it knows: after the registry change, then after an adapter restart.
param([string]$Dir, [switch]$Desktop)
$ErrorActionPreference='Stop'; $t=Get-Date; $i='ACPI\GRNT0710\0'; $s='HKLM:\SYSTEM\CurrentControlSet\Services\garnetwddm'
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
  Set-ItemProperty $k UserModeDriverName ([string[]]($old[0..2] + "$Dir\garnet_d3d12umd.dll")) -Type MultiString
  '== before restart'; [K]::Names()
  restart
  '== after restart'; $names=[K]::Names(); $names
  if (-not $names.Contains("$Dir\garnet_d3d12umd.dll")) {throw 'UMD name not active'}
  $etl="$Dir\d12.etl"
  logman create trace gd12 -p Microsoft-Windows-Direct3D12 0xFFFFFFFFFFFFFFFF 0xff -o $etl -ets | Out-Null
  "logman create $LASTEXITCODE"
  logman update gd12 -p Microsoft-Windows-DXGI 0xFFFFFFFFFFFFFFFF 0xff -ets | Out-Null
  if ($Desktop) {
    $app = New-Item -ItemType Directory -Path "$Dir\app"
    Move-Item -LiteralPath "$Dir\d12copy.exe" -Destination $app.FullName
    if (@(Get-ChildItem -Force $app.FullName).Count -ne 1) {throw 'app folder is not isolated'}
    'desktop: only d12copy.exe beside the application'
    Move-Item "$Dir\*.cso" $app.FullName # shaders of the program, if any
    $task = "garnet-d12-$PID"
    $who = New-ScheduledTaskPrincipal -UserId (Get-CimInstance Win32_ComputerSystem).UserName -LogonType Interactive
    $set = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit (New-TimeSpan -Seconds 80)
    $act = New-ScheduledTaskAction -Execute "$env:SystemRoot\System32\cmd.exe" -WorkingDirectory $app.FullName `
      -Argument '/d /c .\d12copy.exe > ..\desktop.txt 2>&1 & call echo exit %^errorlevel% >> ..\desktop.txt'
    Register-ScheduledTask $task -Action $act -Principal $who -Settings $set | Out-Null
    try {
      Start-ScheduledTask $task
      $rc = 1
      # Let the visible probe report its own 60 s timeout first.
      for ($j=0; $j -lt 350; $j++) {
        Start-Sleep -Milliseconds 200
        if ((Test-Path desktop.txt) -and (Select-String -Path desktop.txt -Pattern '^exit -?\d+\s*$' -Quiet)) {
          $rc = [int]((Get-Content desktop.txt -Tail 1) -replace '^exit ', '')
          break
        }
      }
      if (Test-Path desktop.txt) {Get-Content desktop.txt}
      if ($j -eq 350) {Stop-ScheduledTask $task; 'FAIL desktop timeout'}
    } finally { Unregister-ScheduledTask $task -Confirm:$false }
  } else {
    & "$Dir\d12copy.exe" | Where-Object { $_ -notmatch '^module C:\\Windows' }; $rc=$LASTEXITCODE; "exit $rc"
  }
} finally {
  Set-ItemProperty $k UserModeDriverName $old -Type MultiString
  logman stop gd12 -ets 2>$null | Out-Null
}
'== etw'
if (Test-Path $etl) {
  tracerpt $etl -o "$Dir\d12.xml" -of XML -y | Out-Null
  "xml $((Get-Item "$Dir\d12.xml" -EA 0).Length)"
  Select-String -Path "$Dir\d12.xml" -Pattern '<Data Name="Message">([^<]+)<' -AllMatches | % { $_.Matches } | % { $_.Groups[1].Value } | Sort-Object -Unique
}
$whea=@(Get-WinEvent -FilterHashtable @{LogName='System';ProviderName='Microsoft-Windows-WHEA-Logger';StartTime=$t} -EA 0).Count
$crash=@(Get-WinEvent -FilterHashtable @{LogName='Application';Id=1000;StartTime=$t} -EA 0).Count
"whea $whea crashes $crash"
if ($rc -or $whea -or $crash) {exit 1}
