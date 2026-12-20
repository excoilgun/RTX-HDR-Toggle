@echo off
rem ============================================================
rem  RTX Video HDR one-click switch (no need to open NVIDIA App)
rem  Double-click : toggle ON / OFF, a notice pops up at bottom-right
rem  Optional args: on  /  off   (for two fixed icons)
rem  Safety: only loads nvcpl.dll from the NVIDIA App folder, after
rem          checking its NVIDIA Authenticode signature, with a
rem          strict DLL search order (no fallback, no PATH lookup).
rem  Keep this file anywhere you like; it is self-contained.
rem ============================================================
setlocal
set "SELF=%~f0"
set "RTXHDR_ACTION=%~1"
set "PSEXE=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if defined PROCESSOR_ARCHITEW6432 set "PSEXE=%SystemRoot%\Sysnative\WindowsPowerShell\v1.0\powershell.exe"
"%PSEXE%" -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -Command "$c=[IO.File]::ReadAllText($env:SELF,[Text.Encoding]::UTF8); $m=('#'+'@@PS@@'); iex $c.Substring($c.IndexOf($m))"
exit /b
#@@PS@@
$ErrorActionPreference = 'Stop'

# 0 = 切换, 1 = 强制开, 2 = 强制关（由启动参数 on / off 决定，双击时为 0）
$action = 0
if ($env:RTXHDR_ACTION -eq 'on')  { $action = 1 }
elseif ($env:RTXHDR_ACTION -eq 'off') { $action = 2 }

# 先把弹窗要用的程序集加载好，再定义函数（PowerShell 会在第一次调用函数时编译函数体）
$HaveForm = $false
try {
    Add-Type -AssemblyName System.Windows.Forms
    Add-Type -AssemblyName System.Drawing
    $HaveForm = $true
}
catch { }

if ($HaveForm) {
    function Show-Form {
        param([string]$Line1, [string]$Line2, [string]$Kind)

        $bg = [System.Drawing.Color]::FromArgb(34, 36, 41)
        if ($Kind -eq 'on')  { $bg = [System.Drawing.Color]::FromArgb(16, 88, 50) }
        if ($Kind -eq 'err') { $bg = [System.Drawing.Color]::FromArgb(124, 32, 32) }

        $f = New-Object System.Windows.Forms.Form
        $f.Text = 'RTX Video HDR'
        $f.FormBorderStyle = [System.Windows.Forms.FormBorderStyle]::None
        $f.StartPosition = [System.Windows.Forms.FormStartPosition]::Manual
        $f.TopMost = $true
        $f.ShowInTaskbar = $false
        $f.BackColor = $bg
        $f.Size = New-Object System.Drawing.Size(420, 132)
        $wa = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
        $f.Location = New-Object System.Drawing.Point(($wa.Right - 444), ($wa.Bottom - 164))

        $t1 = New-Object System.Windows.Forms.Label
        $t1.AutoSize = $false
        $t1.Location = New-Object System.Drawing.Point(28, 20)
        $t1.Size = New-Object System.Drawing.Size(370, 46)
        $t1.Font = New-Object System.Drawing.Font('Microsoft YaHei UI', [float]19, [System.Drawing.FontStyle]::Bold)
        $t1.ForeColor = [System.Drawing.Color]::White
        $t1.BackColor = [System.Drawing.Color]::Transparent
        $t1.Text = $Line1
        $f.Controls.Add($t1)

        $t2 = New-Object System.Windows.Forms.Label
        $t2.AutoSize = $false
        $t2.Location = New-Object System.Drawing.Point(30, 80)
        $t2.Size = New-Object System.Drawing.Size(370, 30)
        $t2.Font = New-Object System.Drawing.Font('Microsoft YaHei UI', [float]10)
        $t2.ForeColor = [System.Drawing.Color]::FromArgb(214, 218, 224)
        $t2.BackColor = [System.Drawing.Color]::Transparent
        $t2.Text = $Line2
        $f.Controls.Add($t2)

        $f.Show()
        $ms = 2400
        if ($Kind -eq 'err') { $ms = 6000 }
        $sw = [System.Diagnostics.Stopwatch]::StartNew()
        while ($sw.ElapsedMilliseconds -lt $ms) {
            [System.Windows.Forms.Application]::DoEvents()
            Start-Sleep -Milliseconds 25
        }
        $f.Close()
        $f.Dispose()
    }
}

function Show-Notice {
    param([string]$Line1, [string]$Line2, [string]$Kind)

    if ($HaveForm) {
        try { Show-Form $Line1 $Line2 $Kind; return } catch { }
    }
    # 备用提示：系统自带弹窗，3 秒后自动消失
    try {
        $ws = New-Object -ComObject WScript.Shell
        $ws.Popup(($Line1 + "`r`n" + $Line2), 3, 'RTX 视频 HDR', 64) | Out-Null
    }
    catch { }
}

# 找 nvcpl.dll：只认 NVIDIA App 自带的副本（驱动在 System32 的副本常由 .cat 目录签名，
# 取不到嵌入签名，无法逐文件校验，故不作为候选）
$dll = $null
if ($env:ProgramW6432) {
    $p = Join-Path $env:ProgramW6432 'NVIDIA Corporation\NVIDIA App\NvCpl\nvcpl.dll'
    if (Test-Path -LiteralPath $p) { $dll = $p }
}

# 加载前先校验：必须是普通文件（不是符号链接/联接点），且带有效的 NVIDIA 数字签名。
# 校验时用 FileShare.Read 打开文件（不共享写和删除），别人无法在校验与加载之间替换它，消除竞态。
$verifyError = $null
$fs = $null
if ($dll) {
    try {
        $full = [IO.Path]::GetFullPath($dll)
        $attr = [IO.File]::GetAttributes($full)
        if (($attr -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
            $verifyError = '文件是符号链接或联接点，已拒绝加载'
        }
        else {
            $fs = [IO.File]::Open($full, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
            $sig = Get-AuthenticodeSignature -LiteralPath $full
            if ($sig.Status -ne 'Valid') {
                $verifyError = 'nvcpl.dll 数字签名无效（' + $sig.Status + '），可能已被替换或篡改'
            }
            elseif (-not $sig.SignerCertificate -or $sig.SignerCertificate.Subject -notmatch 'NVIDIA Corporation') {
                $verifyError = 'nvcpl.dll 的签名者不是 NVIDIA，已拒绝加载'
            }
        }
    }
    catch {
        $verifyError = '无法校验 nvcpl.dll 的数字签名：' + $_.Exception.Message
    }
    if ($verifyError -and $fs) { $fs.Dispose(); $fs = $null }
}

if (-not $dll) {
    Show-Notice '找不到 NVIDIA 组件' '请先安装 NVIDIA App，或更新显卡驱动' 'err'
}
elseif ($verifyError) {
    Show-Notice '安全校验未通过' $verifyError 'err'
}
else {
    $src = @'
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

public static class RtxVideoHdrApi
{
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int InitFn(IntPtr a, IntPtr b);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int CloseFn();

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int SettingFn(int scope, ref ulong ctx, uint id, [In, Out] byte[] buf, ulong size);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr LoadLibraryExW(string path, IntPtr file, uint flags);

    [DllImport("kernel32.dll", CharSet = CharSet.Ansi, ExactSpelling = true, SetLastError = true)]
    private static extern IntPtr GetProcAddress(IntPtr module, string name);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern uint GetModuleFileNameW(IntPtr module, StringBuilder buffer, uint size);

    private const uint HDR_INFO = 0x318;
    private const int HDR_SIZE = 48;
    private const uint LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR = 0x00000100;
    private const uint LOAD_LIBRARY_SEARCH_SYSTEM32 = 0x00000800;

    private static void PutInt(byte[] buf, int offset, int value)
    {
        Buffer.BlockCopy(BitConverter.GetBytes(value), 0, buf, offset, 4);
    }

    // 只从 DLL 自己所在目录和 System32 找依赖，不走 PATH / 当前目录。
    // 严格模式失败就报错退出，不退回宽松的 LOAD_WITH_ALTERED_SEARCH_PATH。
    private static IntPtr LoadStrict(string path)
    {
        return LoadLibraryExW(path, IntPtr.Zero, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    }

    // mode: 0 = 切换, 1 = 强制开, 2 = 强制关
    // 返回: 目标状态|原状态|是否写入|errorCode
    public static string Run(string dllPath, int mode)
    {
        IntPtr h = LoadStrict(dllPath);
        if (h == IntPtr.Zero)
            throw new Exception("严格模式加载 nvcpl.dll 失败（Win32 错误 " + Marshal.GetLastWin32Error() + "）：依赖只允许来自它自己的目录和 System32，已中止");

        // 确认实际映射进进程的就是刚校验过签名的那个文件
        StringBuilder loaded = new StringBuilder(1024);
        uint n = GetModuleFileNameW(h, loaded, (uint)loaded.Capacity);
        if (n == 0 || !string.Equals(Path.GetFullPath(loaded.ToString()), Path.GetFullPath(dllPath), StringComparison.OrdinalIgnoreCase))
            throw new Exception("加载的 nvcpl.dll 与校验的文件不一致，已中止");

        IntPtr pInit = GetProcAddress(h, "NvCplApiInit");
        IntPtr pClose = GetProcAddress(h, "NvCplApiClose");
        IntPtr pGet = GetProcAddress(h, "NvCplApiGetSetting");
        IntPtr pSet = GetProcAddress(h, "NvCplApiSetSetting");
        if (pInit == IntPtr.Zero || pClose == IntPtr.Zero || pGet == IntPtr.Zero || pSet == IntPtr.Zero)
            throw new Exception("nvcpl.dll 里没有 NvCplApi 接口，NVIDIA App 版本可能已变更");

        InitFn init = (InitFn)Marshal.GetDelegateForFunctionPointer(pInit, typeof(InitFn));
        CloseFn close = (CloseFn)Marshal.GetDelegateForFunctionPointer(pClose, typeof(CloseFn));
        SettingFn getSetting = (SettingFn)Marshal.GetDelegateForFunctionPointer(pGet, typeof(SettingFn));
        SettingFn setSetting = (SettingFn)Marshal.GetDelegateForFunctionPointer(pSet, typeof(SettingFn));

        int rc = init(IntPtr.Zero, IntPtr.Zero);
        if (rc != 0) throw new Exception("初始化 NVIDIA 设置接口失败，返回 " + rc);

        try
        {
            byte[] buf = new byte[HDR_SIZE];
            ulong ctx = 0;
            rc = getSetting(1, ref ctx, HDR_INFO, buf, (ulong)HDR_SIZE);
            if (rc != 0) throw new Exception("读取 RTX 视频 HDR 设置失败，返回 " + rc);

            bool supported = BitConverter.ToInt32(buf, 0) != 0;
            bool enabled = BitConverter.ToInt32(buf, 4) != 0;
            int err = BitConverter.ToInt32(buf, 8);

            if (!supported) throw new Exception("当前显卡或驱动不支持 RTX 视频 HDR");

            bool want;
            if (mode == 1) want = true;
            else if (mode == 2) want = false;
            else want = !enabled;

            bool changed = false;
            if (want != enabled)
            {
                PutInt(buf, 8, 0);
                PutInt(buf, 12, 0);
                PutInt(buf, 4, want ? 1 : 0);
                ctx = 0;
                rc = setSetting(1, ref ctx, HDR_INFO, buf, (ulong)HDR_SIZE);
                if (rc != 0) throw new Exception("写入 RTX 视频 HDR 设置失败，返回 " + rc);
                changed = true;
            }

            return (want ? "ON" : "OFF") + "|" + (enabled ? "ON" : "OFF") + "|" + (changed ? "1" : "0") + "|" + err;
        }
        finally
        {
            try { close(); } catch { }
        }
    }
}
'@

    if (-not ('RtxVideoHdrApi' -as [type])) {
        Add-Type -TypeDefinition $src -Language CSharp
    }

    $r = $null
    $errText = $null
    try { $r = [RtxVideoHdrApi]::Run($dll, $action) }
    catch { $errText = $_.Exception.Message }
    if ($fs) { $fs.Dispose(); $fs = $null }

    if ($errText) {
        Show-Notice '切换失败' $errText 'err'
    }
    else {
        $parts = $r.Split('|')
        $want = $parts[0]
        $changed = $parts[2]
        $err = [int]$parts[3]

        if ($want -eq 'ON') {
            $line1 = 'RTX 视频 HDR：已开启'
            $kind = 'on'
        }
        else {
            $line1 = 'RTX 视频 HDR：已关闭'
            $kind = 'off'
        }

        if ($changed -eq '1') { $line2 = '已切换，立即生效；再点一次就能换回去' }
        elseif ($want -eq 'ON') { $line2 = '本来就是开着的，没有改动' }
        else { $line2 = '本来就是关着的，没有改动' }

        if ($err -ne 0) {
            if ($err -eq 1) { $line2 = '但没检测到 HDR 显示器，暂时不会生效' }
            elseif ($err -eq 2) { $line2 = '但 Windows 里没开 HDR，暂时不会生效' }
            elseif ($err -eq 3) { $line2 = '但开启了 Surround，暂时不会生效' }
            else { $line2 = '但当前不会生效（错误码 ' + $err + '）' }
            $kind = 'err'
        }

        Show-Notice $line1 $line2 $kind
    }
}
