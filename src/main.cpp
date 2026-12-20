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
#include <winver.h>
#include <shlobj.h>
#include <string>
#include <vector>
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

// ---- 版本记录与变化提示 ------------------------------------------------
// The tool drives an undocumented interface inside nvcpl.dll. After an NVIDIA App or
// driver update that interface may have changed, so the last versions seen are kept
// in a small file next to the exe and the user is asked before continuing.
// The file is only written on the first run and when the user accepts a change.

struct LocalizedText {
    const wchar_t* notice;     // warning and question shown in the Yes/No box
    const wchar_t* driver;     // label for the driver version line
    const wchar_t* cancelled;  // toast when the user chooses No
};

const LocalizedText kEn{
    L"NVIDIA App or the graphics driver has changed since the last run. The internal nvcpl.dll interface this tool relies on may have changed. Continue anyway?",
    L"Graphics driver", L"Cancelled, nothing was changed"};
const LocalizedText kZhCn{
    L"NVIDIA App 或显卡驱动自上次运行后发生了变化，本工具依赖的 nvcpl.dll 内部接口可能已改变。是否仍要继续？",
    L"显卡驱动", L"已取消，未做任何更改"};
const LocalizedText kZhTw{
    L"NVIDIA App 或顯示卡驅動程式自上次執行後已變更，本工具依賴的 nvcpl.dll 內部介面可能已改變。是否仍要繼續？",
    L"顯示卡驅動程式", L"已取消，未做任何變更"};
const LocalizedText kJa{
    L"前回の実行以降、NVIDIA App またはグラフィックス ドライバーが変更されました。このツールが使用する nvcpl.dll の内部インターフェイスが変わっている可能性があります。続行しますか？",
    L"グラフィックス ドライバー", L"キャンセルしました。変更は行われていません"};
const LocalizedText kKo{
    L"마지막 실행 이후 NVIDIA App 또는 그래픽 드라이버가 변경되었습니다. 이 도구가 사용하는 nvcpl.dll 내부 인터페이스가 변경되었을 수 있습니다. 계속하시겠습니까?",
    L"그래픽 드라이버", L"취소했습니다. 변경된 내용이 없습니다"};
const LocalizedText kFr{
    L"NVIDIA App ou le pilote graphique a changé depuis la dernière exécution. L'interface interne de nvcpl.dll utilisée par cet outil a peut-être changé. Continuer quand même ?",
    L"Pilote graphique", L"Annulé, aucune modification effectuée"};
const LocalizedText kDe{
    L"NVIDIA App oder der Grafiktreiber wurde seit dem letzten Start geändert. Die interne nvcpl.dll-Schnittstelle, die dieses Tool verwendet, hat sich möglicherweise geändert. Trotzdem fortfahren?",
    L"Grafiktreiber", L"Abgebrochen, es wurde nichts geändert"};
const LocalizedText kEs{
    L"NVIDIA App o el controlador de gráficos ha cambiado desde la última ejecución. La interfaz interna de nvcpl.dll que usa esta herramienta podría haber cambiado. ¿Continuar de todos modos?",
    L"Controlador de gráficos", L"Cancelado, no se ha cambiado nada"};
const LocalizedText kPt{
    L"O NVIDIA App ou o driver de vídeo mudou desde a última execução. A interface interna da nvcpl.dll usada por esta ferramenta pode ter mudado. Continuar mesmo assim?",
    L"Driver de vídeo", L"Cancelado, nada foi alterado"};
const LocalizedText kRu{
    L"Приложение NVIDIA App или графический драйвер изменились с момента последнего запуска. Внутренний интерфейс nvcpl.dll, который использует эта утилита, мог измениться. Всё равно продолжить?",
    L"Графический драйвер", L"Отменено, ничего не изменено"};
const LocalizedText kIt{
    L"NVIDIA App o il driver grafico è cambiato dall'ultima esecuzione. L'interfaccia interna di nvcpl.dll usata da questo strumento potrebbe essere cambiata. Continuare comunque?",
    L"Driver grafico", L"Annullato, nulla è stato modificato"};
const LocalizedText kPl{
    L"Od ostatniego uruchomienia zmieniła się aplikacja NVIDIA App lub sterownik karty graficznej. Wewnętrzny interfejs nvcpl.dll używany przez to narzędzie mógł się zmienić. Kontynuować mimo to?",
    L"Sterownik karty graficznej", L"Anulowano, nic nie zostało zmienione"};
const LocalizedText kNl{
    L"NVIDIA App of het grafische stuurprogramma is gewijzigd sinds de vorige uitvoering. De interne nvcpl.dll-interface die dit hulpprogramma gebruikt, is mogelijk gewijzigd. Toch doorgaan?",
    L"Grafisch stuurprogramma", L"Geannuleerd, er is niets gewijzigd"};
const LocalizedText kTr{
    L"Son çalıştırmadan bu yana NVIDIA App veya grafik sürücüsü değişti. Bu aracın kullandığı nvcpl.dll iç arayüzü değişmiş olabilir. Yine de devam edilsin mi?",
    L"Grafik sürücüsü", L"İptal edildi, hiçbir şey değiştirilmedi"};
const LocalizedText kUk{
    L"Застосунок NVIDIA App або графічний драйвер змінилися з часу останнього запуску. Внутрішній інтерфейс nvcpl.dll, який використовує ця утиліта, міг змінитися. Усе одно продовжити?",
    L"Графічний драйвер", L"Скасовано, нічого не змінено"};
const LocalizedText kCs{
    L"Od posledního spuštění se změnila aplikace NVIDIA App nebo ovladač grafiky. Interní rozhraní nvcpl.dll, které tento nástroj používá, se mohlo změnit. Přesto pokračovat?",
    L"Ovladač grafiky", L"Zrušeno, nic nebylo změněno"};
const LocalizedText kSv{
    L"NVIDIA App eller grafikdrivrutinen har ändrats sedan förra körningen. Det interna nvcpl.dll-gränssnitt som verktyget använder kan ha ändrats. Fortsätta ändå?",
    L"Grafikdrivrutin", L"Avbrutet, inget ändrades"};
const LocalizedText kDa{
    L"NVIDIA App eller grafikdriveren er ændret siden sidste kørsel. Den interne nvcpl.dll-grænseflade, som værktøjet bruger, kan være ændret. Fortsæt alligevel?",
    L"Grafikdriver", L"Annulleret, intet blev ændret"};
const LocalizedText kFi{
    L"NVIDIA App tai näytönohjaimen ajuri on muuttunut edellisen käynnistyksen jälkeen. Tämän työkalun käyttämä nvcpl.dll:n sisäinen käyttöliittymä on saattanut muuttua. Jatketaanko silti?",
    L"Näytönohjaimen ajuri", L"Peruutettu, mitään ei muutettu"};
const LocalizedText kNb{
    L"NVIDIA App eller skjermdriveren er endret siden forrige kjøring. Det interne nvcpl.dll-grensesnittet som dette verktøyet bruker, kan ha endret seg. Fortsette likevel?",
    L"Skjermdriver", L"Avbrutt, ingenting ble endret"};
const LocalizedText kHu{
    L"Az NVIDIA App vagy a grafikus illesztőprogram megváltozott az utolsó futtatás óta. Előfordulhat, hogy az eszköz által használt nvcpl.dll belső felülete is megváltozott. Folytatja mindenképpen?",
    L"Grafikus illesztőprogram", L"Megszakítva, semmi sem változott"};
const LocalizedText kRo{
    L"NVIDIA App sau driverul grafic s-a schimbat de la ultima rulare. Interfața internă nvcpl.dll folosită de acest instrument s-ar putea să se fi schimbat. Continuați oricum?",
    L"Driver grafic", L"Anulat, nu s-a schimbat nimic"};
const LocalizedText kEl{
    L"Το NVIDIA App ή το πρόγραμμα οδήγησης γραφικών άλλαξε από την τελευταία εκτέλεση. Η εσωτερική διεπαφή του nvcpl.dll που χρησιμοποιεί αυτό το εργαλείο μπορεί να έχει αλλάξει. Συνέχεια παρ' όλα αυτά;",
    L"Πρόγραμμα οδήγησης γραφικών", L"Ακυρώθηκε, δεν άλλαξε τίποτα"};
const LocalizedText kId{
    L"NVIDIA App atau driver grafis telah berubah sejak eksekusi terakhir. Antarmuka internal nvcpl.dll yang digunakan alat ini mungkin telah berubah. Tetap lanjutkan?",
    L"Driver grafis", L"Dibatalkan, tidak ada yang diubah"};
const LocalizedText kVi{
    L"NVIDIA App hoặc trình điều khiển đồ họa đã thay đổi kể từ lần chạy trước. Giao diện nội bộ của nvcpl.dll mà công cụ này sử dụng có thể đã thay đổi. Vẫn tiếp tục?",
    L"Trình điều khiển đồ họa", L"Đã hủy, không có gì thay đổi"};
const LocalizedText kTh{
    L"NVIDIA App หรือไดรเวอร์การ์ดจอมีการเปลี่ยนแปลงตั้งแต่การรันครั้งก่อน อินเทอร์เฟซภายในของ nvcpl.dll ที่เครื่องมือนี้ใช้อยู่อาจเปลี่ยนแปลงไปแล้ว ยังคงดำเนินการต่อหรือไม่?",
    L"ไดรเวอร์การ์ดจอ", L"ยกเลิกแล้ว ไม่มีการเปลี่ยนแปลง"};
const LocalizedText kHe{
    L"NVIDIA App או מנהל ההתקן של הכרטיס הגרפי השתנו מאז ההפעלה הקודמת. הממשק הפנימי של nvcpl.dll שהכלי הזה משתמש בו עשוי להשתנות. להמשיך בכל זאת?",
    L"מנהל התקן גרפי", L"בוטל, דבר לא שונה"};
const LocalizedText kAr{
    L"تغيّر تطبيق NVIDIA App أو برنامج تشغيل الرسومات منذ آخر تشغيل. قد تكون الواجهة الداخلية لـ nvcpl.dll التي تعتمد عليها هذه الأداة قد تغيّرت. هل تريد المتابعة على أي حال؟",
    L"برنامج تشغيل الرسومات", L"تم الإلغاء، لم يتغيّر شيء"};
const LocalizedText kHi{
    L"पिछले रन के बाद से NVIDIA App या ग्राफ़िक्स ड्राइवर बदल गया है। यह टूल जिस nvcpl.dll आंतरिक इंटरफ़ेस का उपयोग करता है वह बदल सकता है। क्या फिर भी जारी रखें?",
    L"ग्राफ़िक्स ड्राइवर", L"रद्द किया गया, कुछ नहीं बदला"};
const LocalizedText kBg{
    L"NVIDIA App или графичният драйвер се промениха от последното стартиране. Вътрешният интерфейс на nvcpl.dll, който този инструмент използва, може да се е променил. Да продължи ли въпреки това?",
    L"Графичен драйвер", L"Отменено, нищо не е променено"};
const LocalizedText kHr{
    L"NVIDIA App ili grafički upravljački program promijenio se od posljednjeg pokretanja. Interno sučelje nvcpl.dll koje ovaj alat koristi možda se promijenilo. Nastaviti svejedno?",
    L"Grafički upravljački program", L"Otkazano, ništa nije promijenjeno"};
const LocalizedText kSk{
    L"Od posledného spustenia sa zmenila aplikácia NVIDIA App alebo ovládač grafiky. Interné rozhranie nvcpl.dll, ktoré tento nástroj používa, sa mohlo zmeniť. Napriek tomu pokračovať?",
    L"Ovládač grafiky", L"Zrušené, nič sa nezmenilo"};
const LocalizedText kSl{
    L"Aplikacija NVIDIA App ali grafični gonilnik se je spremenil od zadnjega zagona. Notranji vmesnik nvcpl.dll, ki ga uporablja to orodje, se je morda spremenil. Vseeno nadaljujem?",
    L"Grafični gonilnik", L"Preklicano, nič ni bilo spremenjeno"};
const LocalizedText kLt{
    L"Nuo paskutinio paleidimo pasikeitė NVIDIA App arba grafikos tvarkyklė. Šio įrankio naudojama vidinė nvcpl.dll sąsaja galėjo pasikeisti. Vis tiek tęsti?",
    L"Grafikos tvarkyklė", L"Atšaukta, niekas nebuvo pakeista"};
const LocalizedText kLv{
    L"Kopš pēdējās palaišanas ir mainījusies NVIDIA App vai grafikas draiveris. Šī rīka izmantotā nvcpl.dll iekšējā saskarne varētu būt mainījusies. Tomēr turpināt?",
    L"Grafikas draiveris", L"Atcelts, nekas netika mainīts"};
const LocalizedText kEt{
    L"Pärast viimast käivitamist on muutunud NVIDIA App või graafikadraiver. Selle tööriista kasutatav nvcpl.dll sisemine liides võib olla muutunud. Kas jätkata siiski?",
    L"Graafikadraiver", L"Tühistatud, midagi ei muudetud"};

const LocalizedText& TextForLanguage(LANGID id) {
    switch (PRIMARYLANGID(id)) {
        case LANG_CHINESE:
            switch (SUBLANGID(id)) {
                case SUBLANG_CHINESE_TRADITIONAL:
                case SUBLANG_CHINESE_HONGKONG:
                case SUBLANG_CHINESE_MACAU: return kZhTw;
                default: return kZhCn;
            }
        case LANG_JAPANESE: return kJa;
        case LANG_KOREAN: return kKo;
        case LANG_FRENCH: return kFr;
        case LANG_GERMAN: return kDe;
        case LANG_SPANISH: return kEs;
        case LANG_PORTUGUESE: return kPt;
        case LANG_RUSSIAN: return kRu;
        case LANG_ITALIAN: return kIt;
        case LANG_POLISH: return kPl;
        case LANG_DUTCH: return kNl;
        case LANG_TURKISH: return kTr;
        case LANG_UKRAINIAN: return kUk;
        case LANG_CZECH: return kCs;
        case LANG_SWEDISH: return kSv;
        case LANG_DANISH: return kDa;
        case LANG_FINNISH: return kFi;
        case LANG_NORWEGIAN: return kNb;
        case LANG_HUNGARIAN: return kHu;
        case LANG_ROMANIAN: return kRo;
        case LANG_GREEK: return kEl;
        case LANG_INDONESIAN: return kId;
        case LANG_VIETNAMESE: return kVi;
        case LANG_THAI: return kTh;
        case LANG_HEBREW: return kHe;
        case LANG_ARABIC: return kAr;
        case LANG_HINDI: return kHi;
        case LANG_BULGARIAN: return kBg;
        case LANG_CROATIAN: return kHr;
        case LANG_SLOVAK: return kSk;
        case LANG_SLOVENIAN: return kSl;
        case LANG_LITHUANIAN: return kLt;
        case LANG_LATVIAN: return kLv;
        case LANG_ESTONIAN: return kEt;
    }
    return kEn;
}

const LocalizedText& TextForLanguage() {
    return TextForLanguage(GetUserDefaultUILanguage());
}

std::wstring Trim(std::wstring s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n')) ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n')) --b;
    return s.substr(a, b - a);
}

std::wstring GetFileVersionString(const std::wstring& path) {
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &handle);
    if (!size) return L"";
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return L"";
    VS_FIXEDFILEINFO* fi = nullptr;
    UINT len = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&fi), &len) || !fi) return L"";
    if (fi->dwSignature != 0xFEEF04BD) return L"";
    wchar_t buf[64];
    swprintf_s(buf, L"%u.%u.%u.%u",
               HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS),
               HIWORD(fi->dwFileVersionLS), LOWORD(fi->dwFileVersionLS));
    return buf;
}

// NVIDIA App version: prefer its own executable, fall back to the nvcpl.dll we call.
std::wstring AppVersion(const std::wstring& dll) {
    wchar_t pf[4096];
    DWORD n = GetEnvironmentVariableW(L"ProgramW6432", pf, 4096);
    if (n == 0 || n >= 4096) n = GetEnvironmentVariableW(L"ProgramFiles", pf, 4096);
    if (n > 0 && n < 4096) {
        const std::wstring base = std::wstring(pf, n) + L"\\NVIDIA Corporation\\NVIDIA App\\";
        for (const wchar_t* rel : {L"NVIDIA App.exe", L"CEF\\NVIDIA App.exe"}) {
            const std::wstring v = GetFileVersionString(base + rel);
            if (!v.empty() && v != L"0.0.0.0") return v;
        }
    }
    return GetFileVersionString(dll);
}

// Driver version as stored by Windows (e.g. 31.0.15.6109), registry first, nvapi64.dll as fallback.
std::wstring DriverVersionRaw() {
    const wchar_t* base = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}";
    for (int i = 0; i < 10; ++i) {
        wchar_t sub[160];
        swprintf_s(sub, L"%s\\%04d", base, i);
        HKEY k = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, sub, 0, KEY_READ, &k) != ERROR_SUCCESS) continue;
        wchar_t val[128] = {};
        DWORD cb = sizeof(val), type = 0;
        const LONG r = RegQueryValueExW(k, L"DriverVersion", nullptr, &type, reinterpret_cast<LPBYTE>(val), &cb);
        RegCloseKey(k);
        if (r == ERROR_SUCCESS && type == REG_SZ && cb > sizeof(wchar_t)) return val;
    }
    wchar_t win[1024];
    if (GetSystemWindowsDirectoryW(win, 1024))
        return GetFileVersionString(std::wstring(win) + L"\\System32\\nvapi64.dll");
    return L"";
}

// 31.0.15.6109 -> 561.09 (the version NVIDIA prints on its site); raw string if unexpected.
std::wstring DriverVersionDisplay(const std::wstring& raw) {
    std::wstring digits;
    for (wchar_t c : raw)
        if (c >= L'0' && c <= L'9') digits += c;
    if (digits.size() >= 5) {
        const std::wstring tail = digits.substr(digits.size() - 5);
        return tail.substr(0, 3) + L"." + tail.substr(3);
    }
    return raw;
}

std::wstring ExeDirectory() {
    wchar_t buf[32768];
    const DWORD n = GetModuleFileNameW(nullptr, buf, _countof(buf));
    if (n == 0 || n >= _countof(buf)) return L"";
    std::wstring p(buf, n);
    const size_t slash = p.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"" : p.substr(0, slash);
}

std::wstring ExeConfigPath() {
    const std::wstring dir = ExeDirectory();
    return dir.empty() ? L"" : dir + L"\\RTX-HDR-Toggle.ini";
}

std::wstring LocalConfigPath() {
    PWSTR local = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
        dir = std::wstring(local) + L"\\RTX-HDR-Toggle";
        CoTaskMemFree(local);
    }
    return dir.empty() ? L"" : dir + L"\\config.ini";
}

struct SavedVersions {
    std::wstring app;
    std::wstring driver;
    bool valid = false;
};

bool ReadConfigFrom(const std::wstring& path, SavedVersions& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    char raw[4096];
    DWORD n = 0;
    const BOOL ok = ReadFile(h, raw, sizeof(raw), &n, nullptr);
    CloseHandle(h);
    if (!ok || n == 0) return false;
    size_t off = (n >= 3 && static_cast<unsigned char>(raw[0]) == 0xEF &&
                  static_cast<unsigned char>(raw[1]) == 0xBB && static_cast<unsigned char>(raw[2]) == 0xBF) ? 3 : 0;
    const int wlen = MultiByteToWideChar(CP_UTF8, 0, raw + off, static_cast<int>(n - off), nullptr, 0);
    if (wlen <= 0) return false;
    std::wstring text(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, raw + off, static_cast<int>(n - off), text.data(), wlen);
    bool found = false;
    size_t pos = 0;
    while (pos <= text.size()) {
        const size_t eol = text.find(L'\n', pos);
        const std::wstring line = Trim(text.substr(pos, eol == std::wstring::npos ? std::wstring::npos : eol - pos));
        pos = (eol == std::wstring::npos) ? text.size() + 1 : eol + 1;
        const size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        const std::wstring key = Trim(line.substr(0, eq));
        const std::wstring val = Trim(line.substr(eq + 1));
        if (_wcsicmp(key.c_str(), L"AppVersion") == 0) { out.app = val; found = true; }
        else if (_wcsicmp(key.c_str(), L"DriverVersion") == 0) { out.driver = val; found = true; }
    }
    out.valid = found;
    return found;
}

bool WriteConfigTo(const std::wstring& path, const std::wstring& app, const std::wstring& driver) {
    const std::wstring text = L"[State]\r\nAppVersion=" + app + L"\r\nDriverVersion=" + driver + L"\r\n";
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (bytes <= 1) return false;
    std::string utf8(static_cast<size_t>(bytes - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, utf8.data(), bytes, nullptr, nullptr);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
    CloseHandle(h);
    return ok && written == utf8.size();
}

// Next to the exe first; %LOCALAPPDATA%\RTX-HDR-Toggle only when that folder is not writable.
bool SaveVersions(const std::wstring& app, const std::wstring& driver) {
    const std::wstring exeCfg = ExeConfigPath();
    if (!exeCfg.empty() && WriteConfigTo(exeCfg, app, driver)) return true;
    const std::wstring local = LocalConfigPath();
    if (local.empty()) return false;
    const size_t slash = local.find_last_of(L'\\');
    if (slash != std::wstring::npos) CreateDirectoryW(local.substr(0, slash).c_str(), nullptr);
    return WriteConfigTo(local, app, driver);
}

// Returns false when the user chose not to continue.
bool VersionGate(const std::wstring& dll) {
    const std::wstring app = AppVersion(dll);
    const std::wstring drv = DriverVersionRaw();
    if (app.empty() && drv.empty()) return true;  // nothing we could compare

    const std::wstring exeCfg = ExeConfigPath();
    const std::wstring localCfg = LocalConfigPath();
    SavedVersions saved;
    if (!exeCfg.empty()) ReadConfigFrom(exeCfg, saved);
    if (!saved.valid && !localCfg.empty()) ReadConfigFrom(localCfg, saved);

    if (!saved.valid) {           // first run: remember silently, no prompt, one write
        SaveVersions(app, drv);
        return true;
    }

    const bool appChanged = !saved.app.empty() && !app.empty() && _wcsicmp(saved.app.c_str(), app.c_str()) != 0;
    const bool drvChanged = !saved.driver.empty() && !drv.empty() && _wcsicmp(saved.driver.c_str(), drv.c_str()) != 0;
    if (!appChanged && !drvChanged) return true;   // unchanged: no disk write at all

    const LocalizedText& t = TextForLanguage();
    std::wstring msg = t.notice;
    msg += L"\n\n";
    if (appChanged) {
        msg += L"NVIDIA App: " + saved.app + L"  \u2192  " + app + L"\n";
    }
    if (drvChanged) {
        msg += std::wstring(t.driver) + L": " + DriverVersionDisplay(saved.driver) + L"  \u2192  " +
               DriverVersionDisplay(drv) + L"\n";
    }
    while (!msg.empty() && msg.back() == L'\n') msg.pop_back();

    const int r = MessageBoxW(nullptr, msg.c_str(), L"RTX Video HDR", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
    if (r != IDYES) return false;
    SaveVersions(app, drv);
    return true;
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

    // NVIDIA App / driver update check: ask before touching an interface that may have changed.
    if (!VersionGate(dll))
        return Outcome{3, TextForLanguage().cancelled, L""};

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
    if (o.kind == 2) return 1;   // error
    if (o.kind == 3) return 3;   // cancelled by the user at the update prompt
    return 0;
}
