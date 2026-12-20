// RTX-HDR-Toggle.exe — RTX Video HDR 一键开关（原生实现）
//
// 单击：切换 开 <-> 关；参数 on / off 可固定状态。
// 做的事和 RTX-HDR-Switch.cmd 完全一样（只认 NVIDIA App 目录里的 nvcpl.dll、
// 校验 NVIDIA 数字签名、严格 DLL 搜索顺序、只读状态判断），但全部在本进程内
// 完成：不再启动 cmd / PowerShell、不再每次现场编译 C#，点击后约 0.1 秒生效。
#include <windows.h>
#include <wintrust.h>
#include <softpub.h>
#include <wincrypt.h>
#include <objidl.h>
#include <propidl.h>
#include <gdiplus.h>
#include <string>
#include <cwchar>
#include <cstdarg>
#include <cstdio>

namespace {

const wchar_t* kToastClass = L"RTXHDRToggleToast";
HINSTANCE g_inst = nullptr;

struct Outcome {
    int kind;              // 0 = 关, 1 = 开, 2 = 错误
    std::wstring line1;
    std::wstring line2;
};

Outcome Err(const wchar_t* l1, const std::wstring& l2) {
    return Outcome{2, l1, l2};
}

std::wstring Wfmt(const wchar_t* fmt, ...) {
    wchar_t buf[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(buf, _TRUNCATE, fmt, ap);
    va_end(ap);
    return buf;
}

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

bool ContainsNoCase(const std::wstring& hay, const wchar_t* needle) {
    return Lower(hay).find(Lower(needle)) != std::wstring::npos;
}

std::wstring FullPath(const std::wstring& p) {
    wchar_t buf[4096];
    DWORD n = GetFullPathNameW(p.c_str(), 4096, buf, nullptr);
    if (n == 0 || n >= 4096) return p;
    return std::wstring(buf, n);
}

// ---- 只认 NVIDIA App 自带的 nvcpl.dll --------------------------------
// 驱动在 System32 的副本常由 .cat 目录签名，取不到嵌入签名，无法逐文件校验，
// 所以不作为候选。
std::wstring FindNvCpl() {
    wchar_t buf[4096];
    DWORD n = GetEnvironmentVariableW(L"ProgramW6432", buf, 4096);
    if (n == 0 || n >= 4096)
        n = GetEnvironmentVariableW(L"ProgramFiles", buf, 4096);
    if (n == 0 || n >= 4096) return L"";
    return std::wstring(buf, n) + L"\\NVIDIA Corporation\\NVIDIA App\\NvCpl\\nvcpl.dll";
}

// ---- 签名校验：WinVerifyTrust + 签名者必须是 NVIDIA -------------------
bool VerifyNvidiaSignature(HANDLE hFile, std::wstring& err) {
    WINTRUST_FILE_INFO fi{};
    fi.cbStruct = sizeof(fi);
    fi.hFile = hFile;

    WINTRUST_DATA wd{};
    wd.cbStruct = sizeof(wd);
    wd.dwUIChoice = WTD_UI_NONE;
    wd.fdwRevocationChecks = WTD_REVOKE_NONE;      // 不联网吊销检查，避免卡顿
    wd.dwUnionChoice = WTD_CHOICE_FILE;
    wd.pFile = &fi;
    wd.dwStateAction = WTD_STATEACTION_VERIFY;
    wd.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
    wd.dwUIContext = WTD_UICONTEXT_EXECUTE;

    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    LONG st = WinVerifyTrust(nullptr, &action, &wd);

    bool ok = false;
    if (st != ERROR_SUCCESS) {
        err = Wfmt(L"nvcpl.dll 数字签名无效（0x%08X），可能已被替换或篡改", static_cast<unsigned>(st));
    } else {
        std::wstring subject;
        CRYPT_PROVIDER_DATA* prov = WTHelperProvDataFromStateData(wd.hWVTStateData);
        CRYPT_PROVIDER_SGNR* sgnr = prov ? WTHelperGetProvSignerFromChain(prov, 0, FALSE, 0) : nullptr;
        CRYPT_PROVIDER_CERT* pcert = sgnr ? WTHelperGetProvCertFromChain(sgnr, 0) : nullptr;
        PCCERT_CONTEXT cert = pcert ? pcert->pCert : nullptr;
        if (cert) {
            wchar_t name[512];
            DWORD n = CertGetNameStringW(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, name, 512);
            if (n > 1) subject = name;
            n = CertGetNameStringW(cert, CERT_NAME_RDN_TYPE, 0, nullptr, name, 512);
            if (n > 1) { subject += L" | "; subject += name; }
        }
        if (subject.empty() || !ContainsNoCase(subject, L"NVIDIA Corporation"))
            err = L"nvcpl.dll 的签名者不是 NVIDIA，已拒绝加载";
        else
            ok = true;
    }

    wd.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &action, &wd);
    return ok;
}

// ---- 核心：读/写 RTX 视频 HDR 设置 -----------------------------------
// mode: 0 = 切换, 1 = 强制开, 2 = 强制关
Outcome Run(int mode) {
    const std::wstring dll = FindNvCpl();
    if (dll.empty())
        return Err(L"找不到 NVIDIA 组件", L"请先安装 NVIDIA App，或更新显卡驱动");

    const DWORD attr = GetFileAttributesW(dll.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY))
        return Err(L"找不到 NVIDIA 组件", L"请先安装 NVIDIA App，或更新显卡驱动");
    if (attr & FILE_ATTRIBUTE_REPARSE_POINT)
        return Err(L"安全校验未通过", L"文件是符号链接或联接点，已拒绝加载");

    // 只共享读：校验和加载期间别人无法替换它，消除竞态
    HANDLE hFile = CreateFileW(dll.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE)
        return Err(L"安全校验未通过", Wfmt(L"无法打开 nvcpl.dll 做签名校验（错误 %lu）", GetLastError()));

    std::wstring verifyErr;
    if (!VerifyNvidiaSignature(hFile, verifyErr)) {
        CloseHandle(hFile);
        return Err(L"安全校验未通过", verifyErr);
    }

    // 严格模式：依赖只从 DLL 自己所在目录和 System32 找，不走 PATH / 当前目录
    HMODULE h = LoadLibraryExW(dll.c_str(), nullptr,
                               LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!h) {
        const DWORD e = GetLastError();
        CloseHandle(hFile);
        return Err(L"切换失败", Wfmt(L"严格模式加载 nvcpl.dll 失败（Win32 错误 %lu）："
                                     L"依赖只允许来自它自己的目录和 System32，已中止", e));
    }

    // 确认实际映射进进程的就是刚校验过签名的那个文件
    {
        wchar_t loaded[4096];
        DWORD n = GetModuleFileNameW(h, loaded, 4096);
        std::wstring a = (n > 0 && n < 4096) ? FullPath(std::wstring(loaded, n)) : L"";
        std::wstring b = FullPath(dll);
        if (a.empty() || _wcsicmp(a.c_str(), b.c_str()) != 0) {
            CloseHandle(hFile);
            return Err(L"切换失败", L"加载的 nvcpl.dll 与校验的文件不一致，已中止");
        }
    }
    CloseHandle(hFile);

    using InitFn = int(__cdecl*)(void*, void*);
    using CloseFn = int(__cdecl*)();
    using SettingFn = int(__cdecl*)(int, unsigned long long*, unsigned int, unsigned char*, unsigned long long);

    auto pInit = reinterpret_cast<InitFn>(reinterpret_cast<void*>(GetProcAddress(h, "NvCplApiInit")));
    auto pClose = reinterpret_cast<CloseFn>(reinterpret_cast<void*>(GetProcAddress(h, "NvCplApiClose")));
    auto pGet = reinterpret_cast<SettingFn>(reinterpret_cast<void*>(GetProcAddress(h, "NvCplApiGetSetting")));
    auto pSet = reinterpret_cast<SettingFn>(reinterpret_cast<void*>(GetProcAddress(h, "NvCplApiSetSetting")));
    if (!pInit || !pClose || !pGet || !pSet)
        return Err(L"切换失败", L"nvcpl.dll 里没有 NvCplApi 接口，NVIDIA App 版本可能已变更");

    int rc = pInit(nullptr, nullptr);
    if (rc != 0)
        return Err(L"切换失败", Wfmt(L"初始化 NVIDIA 设置接口失败，返回 %d", rc));

    constexpr unsigned int kHdrInfo = 0x318;
    constexpr int kHdrSize = 48;
    unsigned char buf[kHdrSize] = {};
    unsigned long long ctx = 0;

    rc = pGet(1, &ctx, kHdrInfo, buf, kHdrSize);
    if (rc != 0) {
        pClose();
        return Err(L"切换失败", Wfmt(L"读取 RTX 视频 HDR 设置失败，返回 %d", rc));
    }

    const int supported = *reinterpret_cast<int*>(buf + 0);
    const int enabled = *reinterpret_cast<int*>(buf + 4);
    const int errCode = *reinterpret_cast<int*>(buf + 8);
    if (!supported) {
        pClose();
        return Err(L"切换失败", L"当前显卡或驱动不支持 RTX 视频 HDR");
    }

    bool want;
    if (mode == 1) want = true;
    else if (mode == 2) want = false;
    else want = !enabled;

    bool changed = false;
    if (want != enabled) {
        *reinterpret_cast<int*>(buf + 8) = 0;
        *reinterpret_cast<int*>(buf + 12) = 0;
        *reinterpret_cast<int*>(buf + 4) = want ? 1 : 0;
        ctx = 0;
        rc = pSet(1, &ctx, kHdrInfo, buf, kHdrSize);
        if (rc != 0) {
            pClose();
            return Err(L"切换失败", Wfmt(L"写入 RTX 视频 HDR 设置失败，返回 %d", rc));
        }
        changed = true;
    }
    pClose();

    Outcome o{};
    if (want) {
        o.line1 = L"RTX 视频 HDR：已开启";
        o.kind = 1;
    } else {
        o.line1 = L"RTX 视频 HDR：已关闭";
        o.kind = 0;
    }
    if (changed) o.line2 = L"已切换，立即生效；再点一次就能换回去";
    else if (want) o.line2 = L"本来就是开着的，没有改动";
    else o.line2 = L"本来就是关着的，没有改动";

    if (errCode != 0) {
        o.kind = 2;
        if (errCode == 1) o.line2 = L"但没检测到 HDR 显示器，暂时不会生效";
        else if (errCode == 2) o.line2 = L"但 Windows 里没开 HDR，暂时不会生效";
        else if (errCode == 3) o.line2 = L"但开启了 Surround，暂时不会生效";
        else o.line2 = Wfmt(L"但当前不会生效（错误码 %d）", errCode);
    }
    return o;
}

// ---- 右下角提示窗（分层窗口 + GDI+ 文字，和旧版外观一致） ---------------
LRESULT CALLBACK ToastProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TIMER:
        KillTimer(h, 1);
        DestroyWindow(h);
        return 0;
    case WM_LBUTTONDOWN:
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

void ShowToast(const Outcome& o) {
    const int W = 420, H = 132;
    RECT wa{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) {
        wa.left = 0; wa.top = 0;
        wa.right = GetSystemMetrics(SM_CXSCREEN);
        wa.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    const int x = wa.right - 444;
    const int y = wa.bottom - 164;

    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR tok = 0;
    if (Gdiplus::GdiplusStartup(&tok, &gsi, nullptr) != Gdiplus::Ok) {
        std::wstring m = o.line1 + L"\n" + o.line2;
        MessageBoxW(nullptr, m.c_str(), L"RTX 视频 HDR", MB_OK | MB_ICONINFORMATION);
        return;
    }

    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP hbm = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ oldbm = SelectObject(mem, hbm);

    COLORREF bg = RGB(34, 36, 41);
    if (o.kind == 1) bg = RGB(16, 88, 50);
    else if (o.kind == 2) bg = RGB(124, 32, 32);

    {
        Gdiplus::Graphics g(mem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        Gdiplus::SolidBrush back(Gdiplus::Color(255, GetRValue(bg), GetGValue(bg), GetBValue(bg)));
        g.FillRectangle(&back, 0, 0, W, H);

        const wchar_t* famNames[] = {L"Microsoft YaHei UI", L"Microsoft YaHei", L"Segoe UI"};
        Gdiplus::FontFamily* pfam = nullptr;
        for (const wchar_t* nm : famNames) {
            auto* p = new Gdiplus::FontFamily(nm);
            if (p->GetLastStatus() == Gdiplus::Ok) { pfam = p; break; }
            delete p;
        }
        if (!pfam) pfam = Gdiplus::FontFamily::GenericSansSerif()->Clone();

        Gdiplus::Font f1(pfam, 19.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
        Gdiplus::Font f2(pfam, 10.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
        Gdiplus::SolidBrush b1(Gdiplus::Color(255, 255, 255, 255));
        Gdiplus::SolidBrush b2(Gdiplus::Color(255, 214, 218, 224));
        Gdiplus::StringFormat sf;
        sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        Gdiplus::RectF r1(28.0f, 22.0f, 366.0f, 46.0f);
        Gdiplus::RectF r2(30.0f, 80.0f, 366.0f, 34.0f);
        g.DrawString(o.line1.c_str(), -1, &f1, r1, &sf, &b1);
        g.DrawString(o.line2.c_str(), -1, &f2, r2, &sf, &b2);
        delete pfam;
    }

    HWND hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                kToastClass, L"RTX 视频 HDR", WS_POPUP, x, y, W, H,
                                nullptr, nullptr, g_inst, nullptr);
    if (hwnd) {
        POINT src{0, 0};
        SIZE sz{W, H};
        POINT dst{x, y};
        BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(hwnd, screen, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        SetTimer(hwnd, 1, o.kind == 2 ? 6000 : 2400, nullptr);

        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    SelectObject(mem, oldbm);
    DeleteObject(hbm);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    Gdiplus::GdiplusShutdown(tok);
}

int ActionFromArgs(PWSTR cmdLine) {
    std::wstring a = cmdLine ? cmdLine : L"";
    while (!a.empty() && (a.front() == L' ' || a.front() == L'\t' || a.front() == L'"')) a.erase(a.begin());
    while (!a.empty() && (a.back() == L' ' || a.back() == L'\t' || a.back() == L'"')) a.pop_back();
    if (_wcsicmp(a.c_str(), L"on") == 0) return 1;   // same case-insensitive match as the old .cmd
    if (_wcsicmp(a.c_str(), L"off") == 0) return 2;
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    g_inst = inst;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ToastProc;
    wc.hInstance = inst;
    wc.lpszClassName = kToastClass;
    RegisterClassExW(&wc);

    const Outcome o = Run(ActionFromArgs(cmdLine));
    ShowToast(o);
    return o.kind == 2 ? 1 : 0;
}
