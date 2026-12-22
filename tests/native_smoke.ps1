# Exercise only this newly launched process. Do not attach to existing windows.
param([Parameter(Mandatory=$true)][string]$Package)
$ErrorActionPreference = 'Stop'
$Package = (Resolve-Path -LiteralPath $Package).Path
$exe = Join-Path $Package 'PDFStudio.exe'
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public class StudioSmokeWindow {
  private delegate bool Visitor(IntPtr handle, IntPtr data);
  [DllImport("user32.dll")] static extern bool EnumWindows(Visitor cb,IntPtr data);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd,out uint pid);
  [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h,StringBuilder s,int n);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd,uint msg,IntPtr w,IntPtr l);
  public static IntPtr Find(uint pid){
    IntPtr result = IntPtr.Zero;
    EnumWindows(delegate(IntPtr h, IntPtr data) {
      uint owner;
      GetWindowThreadProcessId(h,out owner);
      if(owner!=pid)return true;
      var text=new StringBuilder(260);GetWindowText(h,text,260);
      if(text.ToString()=="PDF Studio"){result=h;return false;}
      return true;
    },IntPtr.Zero);
    return result;
  }
}
'@
$env:PATH="$env:WINDIR\System32;$env:WINDIR"
$env:QT_QPA_PLATFORM='windows'
$env:QT_PLUGIN_PATH=$null
$env:QT_QPA_PLATFORM_PLUGIN_PATH=$null
$timer=[Diagnostics.Stopwatch]::StartNew()
$app = Start-Process -FilePath $exe -WorkingDirectory $Package -WindowStyle Hidden -PassThru
do {
    Start-Sleep -Milliseconds 40
    $frame = [StudioSmokeWindow]::Find($app.Id)
} while ($frame -eq [IntPtr]::Zero -and $timer.ElapsedMilliseconds -lt 15000 -and !$app.HasExited)
if ($frame -eq [IntPtr]::Zero){throw 'No native window detected'}
"Native window found (ms) $($timer.ElapsedMilliseconds)"
try {
    Start-Sleep -Milliseconds 1000
    $app.Refresh()
    "Idle working set (MiB) $([Math]::Round($app.WorkingSet64/1MB,1))"
    $moduleList = $app.Modules
    foreach ($name in 'Qt6Core.dll','Qt6Gui.dll','Qt6Widgets.dll','Qt6PrintSupport.dll','pdfium.dll','qwindows.dll','libwinpthread-1.dll','libstdc++-6.dll','libgcc_s_seh-1.dll') {
        $file = ($moduleList | Where-Object ModuleName -eq $name).FileName
        if (!$file -or !$file.StartsWith($Package+'\',[StringComparison]::OrdinalIgnoreCase)){throw "Missing package module $name"}
        "PASS bundled $name"
    }
} finally {
    [void][StudioSmokeWindow]::PostMessage($frame,0x10,[IntPtr]::Zero,[IntPtr]::Zero)
    if (!$app.WaitForExit(12000)){throw 'Close timed out'}
}
if ($app.ExitCode -ne 0){throw 'Abnormal exit'}
'PASS native window and normal shutdown'
