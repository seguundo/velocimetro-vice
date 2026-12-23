// Velocimetro Vice: addon do Kerosene (GTA VI 1.0.2.1). So le dados do carro; nunca escreve na memoria do jogo.
// Caminho ate giro/marcha: baseado no Kerosene (MIT, ver LICENCA-Kerosene.txt), vehmods.cpp e drivetrain_car.cpp.
#include "kerosene_addon.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
const KeroseneApiV1* api;
void* ctx;
KeroHud hud;

// ---- opcoes ----
bool optOn = true, optRpm = true;
int optUnit = 0;  // 0 km/h, 1 mph
int optLook = 0;  // 0 painel, 1 digital, 2 minimalista

// ---- estado do carro ----
struct Guid { uint64_t a, b; };
bool inCar = false, haveRpm = false;
int gear = 0;
float speed = 0, topSeen = 0, rpm = 0, redline = 7000;
Guid car{};

// ---- ViceHook ----
void (*vhInit)(uint64_t);
void (*vhPush)(uint64_t);
uint64_t* (*vhCall)();
void* (*vhBase)();
uint32_t (*vhVersion)();
template <class T> bool get(HMODULE m, const char* n, T& f) {
    f = reinterpret_cast<T>(reinterpret_cast<void*>(GetProcAddress(m, n)));
    return f != nullptr;
}
bool bindViceHook() {
    HMODULE m = GetModuleHandleW(L"ViceHook.dll");
    return m && get(m, "nativeInit", vhInit) && get(m, "nativePush64", vhPush) && get(m, "nativeCall", vhCall) &&
           get(m, "getGameBase", vhBase) && get(m, "getGameVersion", vhVersion);
}
void push(uint64_t v) { vhPush(v); }
void push(Guid g) { vhPush(g.a), vhPush(g.b); }
template <class R, class... A> R native(uint64_t id, A... a) {
    vhInit(id);
    (push(a), ...);
    R r{};
    memcpy(&r, vhCall(), sizeof r);
    return r;
}

// ---- leitura protegida ----
bool peek(uint64_t p, void* out, size_t n) {
    if (p < 0x10000 || (p >> 47)) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(p), out, n, &got) && got == n;
}
template <class T> bool rd(uint64_t p, T& v) { return peek(p, &v, sizeof v); }
bool ptr(uint64_t p) { return p >= 0x10000 && !(p >> 47) && !(p & 7); }

// ---- giro e marcha (so no build 1.0.2.1; em outro, o relogio pequeno some) ----
constexpr uint32_t kBuild = 1794606036u;
uint64_t image = 0;
bool layoutOk = false;
int faults = 0;
uint64_t restUntil = 0;  // depois de 3 falhas seguidas a leitura descansa e tenta de novo

bool sig(uint32_t rva, const void* bytes, size_t n) {
    unsigned char b[16];
    return n <= sizeof b && peek(image + rva, b, n) && !memcmp(b, bytes, n);
}
void checkLayout() {
    if (vhVersion() != kBuild) return;
    image = reinterpret_cast<uint64_t>(vhBase());
    const unsigned char acc[] = {0x89, 0xc8, 0x25, 0, 0, 0x3e, 0, 0x3d, 0, 0, 4, 0, 0x75};
    uint32_t pe = 0, size = 0;
    layoutOk = image && rd(image + 0x3C, pe) && pe < 0x1000 && rd(image + pe + 0x50, size) && size == 0x0B06D000u &&
               sig(0x575280, acc, sizeof acc) && sig(0x5056860, acc, sizeof acc) && sig(0x50572a0, acc, sizeof acc);
}
uint64_t resolveVehicle(Guid g) {
    alignas(16) Guid id = g;
    __try { return reinterpret_cast<uint64_t (*)(const void*)>(image + 0x00D35050)(&id); }
    __except (EXCEPTION_EXECUTE_HANDLER) { ++faults; return 0; }
}
uint64_t component(uint32_t rva, uint32_t ecs) {
    __try { return reinterpret_cast<uint64_t (*)(uint32_t)>(image + rva)(ecs); }
    __except (EXCEPTION_EXECUTE_HANDLER) { ++faults; return 0; }
}
bool readDrive(Guid g) {
    if (!layoutOk || GetTickCount64() < restUntil) return false;
    if (faults >= 3) {
        faults = 0, restUntil = GetTickCount64() + 10000;
        api->log(ctx, KEROSENE_LOG_WARNING, "falha ao ler giro e marcha: nova tentativa em 10 s");
        return false;
    }
    const uint64_t v = resolveVehicle(g);
    uint32_t ecs = 0;
    if (!v || !rd(v + 0x9C, ecs) || !ecs || component(0x575280, ecs)) return false;
    const uint64_t t = component(0x5056860, ecs), e = component(0x50572a0, ecs);
    uint64_t engine = 0;
    if (!ptr(t) || !ptr(e) || !rd(e + 0xF0, engine) || !ptr(engine)) return false;
    const uint64_t box = t + 0x10;
    int count = 0, first = 0, reverse = 0, now = 0;
    unsigned char cvt = 0;
    float r = 0, red = 0;
    if (!rd(box + 0xD4, count) || !rd(box + 0xE8, first) || !rd(box + 0xE4, reverse) || !rd(box + 0xC4, now) ||
        !rd(box + 0xF5, cvt) || !rd(engine + 0x34, r) || !rd(engine + 0x70, red)) return false;
    if (count < 1 || count > 16 || first < 0 || first >= count || now < 0 || now >= count) return false;
    r *= 9.549296586f, red *= 9.549296586f;
    if (!(r >= 0 && r <= 40000) || !(red >= 1000 && red <= 25000)) return false;
    gear = now == reverse ? -1 : (cvt || count - first == 1) ? 100 : now - first + 1;  // 100: marcha unica, "D"
    rpm = r, redline = red, faults = 0;
    return true;
}

// ---- pausa ----
// O jogo avisa na propria memoria quando esta pausado (enderecos: GTA-VI-Minimap-Speedometer). So leitura, so no build
// conhecido. Sem esse aviso, uma parada longa vale como pausa; um engasgo curto nao pode derrubar o painel.
bool gamePaused() {
    if (!layoutOk) return false;
    uint64_t p = 0;
    unsigned char flag = 0;
    uint32_t state = 0;
    return (rd(image + 0x078AEF10, p) && rd(p + 1, flag) && (flag & 1)) || (rd(image + 0x074F8AC8, p) && rd(p + 0x10, state) && state == 4);
}
uint64_t longStop() { return layoutOk ? 1500 : 600; }
// Na pausa o jogo para de chamar os mods e o ultimo desenho fica preso na tela. Uma linha paralela percebe a parada
// e recorta so o retangulo do painel da janela de desenho; quando o jogo volta, desfaz. Metodo do Kerosene (MIT),
// drivetrain_visibility.cpp.
struct Frame { uint64_t at; float x, y, w, h; };
Frame latest{};
SRWLOCK frameLock = SRWLOCK_INIT;
volatile LONG quit = 0;
void publish(Frame f) {
    AcquireSRWLockExclusive(&frameLock);
    latest = f;
    ReleaseSRWLockExclusive(&frameLock);
}
Frame lastFrame() {
    AcquireSRWLockShared(&frameLock);
    const Frame f = latest;
    ReleaseSRWLockShared(&frameLock);
    return f;
}
bool isOverlay(HWND w) {
    DWORD pid = 0;
    wchar_t cls[40]{};
    return w && GetWindowThreadProcessId(w, &pid) && pid == GetCurrentProcessId() && GetClassNameW(w, cls, 40) &&
           !wcscmp(cls, L"ViceHookOverlay");
}
HWND findOverlay() {
    HWND w = nullptr;
    while ((w = FindWindowExW(nullptr, w, L"ViceHookOverlay", nullptr)))
        if (isOverlay(w) && IsWindowVisible(w)) return w;
    return nullptr;
}
HWND cutWindow = nullptr;
HRGN cutRegion = nullptr;
bool cut(HWND w, const Frame& f) {
    RECT r{};
    if (!GetClientRect(w, &r) || r.right < 64 || r.bottom < 64) return false;
    HRGN whole = CreateRectRgn(0, 0, r.right, r.bottom), copy = CreateRectRgn(0, 0, 0, 0);
    HRGN hole = CreateRectRgn(int(f.x * r.right) - 12, int(f.y * r.bottom) - 12, int((f.x + f.w) * r.right) + 12,
                              int((f.y + f.h) * r.bottom) + 12);
    // Se a janela ja tem recorte de outro mod, nao mexe. SetWindowRgn fica dono de `whole` quando da certo.
    if (GetWindowRgn(w, copy) == ERROR && CombineRgn(whole, whole, hole, RGN_DIFF) == COMPLEXREGION &&
        CombineRgn(copy, whole, nullptr, RGN_COPY) != ERROR && SetWindowRgn(w, whole, TRUE)) {
        cutWindow = w, cutRegion = copy;
    } else {
        DeleteObject(whole), DeleteObject(copy);
        copy = nullptr;
    }
    DeleteObject(hole);
    return copy != nullptr;
}
void uncut() {
    if (!cutRegion) return;
    HRGN now = CreateRectRgn(0, 0, 0, 0);
    if (isOverlay(cutWindow) && GetWindowRgn(cutWindow, now) != ERROR && EqualRgn(now, cutRegion)) SetWindowRgn(cutWindow, nullptr, TRUE);
    DeleteObject(now), DeleteObject(cutRegion);
    cutRegion = nullptr;
}
// Um temporizador do Windows, e nao uma linha propria: assim nada segura este arquivo na memoria, e o Insert
// (recarregar mods) troca a versao antiga pela nova de verdade.
PTP_TIMER timer = nullptr;
volatile LONG busy = 0;
void CALLBACK watch(PTP_CALLBACK_INSTANCE, void*, PTP_TIMER) {
    if (InterlockedCompareExchange(&busy, 1, 0)) return;
    if (!quit) {
        static uint64_t done = 0;  // a parada que ja foi recortada
        const auto dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        const Frame f = lastFrame();
        if (f.at != done) uncut();
        const uint64_t age = f.at ? GetTickCount64() - f.at : 0;
        if (f.at && f.at != done && (age > longStop() || (age > 90 && gamePaused()))) {
            HWND w = findOverlay();  // escondida (Alt+Tab)? tenta de novo na proxima volta
            if (w && cut(w, f)) done = f.at;
        }
        if (dpi) SetThreadDpiAwarenessContext(dpi);
    }
    InterlockedExchange(&busy, 0);
}
void startWatch() {
    quit = 0;
    if (timer || !(timer = CreateThreadpoolTimer(watch, nullptr, nullptr))) return;
    ULARGE_INTEGER due;
    due.QuadPart = uint64_t(-400000ll);  // comeca em 40 ms
    FILETIME ft = {due.LowPart, due.HighPart};
    SetThreadpoolTimer(timer, &ft, 25, 0);
}
// Chamado tambem pelo DllMain: cancela as chamadas que ainda nao comecaram e so espera a que ja esta rodando.
void stopWatch() {
    if (!timer) return;
    InterlockedExchange(&quit, 1);
    SetThreadpoolTimer(timer, nullptr, 0, 0);
    // O recorte manda mensagens para a janela de desenho; se ela for desta mesma linha, ficar so esperando travaria tudo.
    for (MSG m; InterlockedCompareExchange(&busy, 0, 0); Sleep(1)) PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    WaitForThreadpoolTimerCallbacks(timer, TRUE);
    CloseThreadpoolTimer(timer);
    timer = nullptr;
    uncut();
}

// ---- a cada quadro ----
// Anota no ViceHook.log por que o painel sumiu ou voltou (no maximo 60 linhas por carregamento).
void note(const char* why) {
    static const char* last = nullptr;
    static int lines = 0;
    if (why == last || lines >= 60) return;
    last = why, ++lines;
    char s[96];
    snprintf(s, sizeof s, "painel: %s", why);
    api->log(ctx, KEROSENE_LOG_INFO, s);
}
__attribute__((noinline)) void update(double dt) {
    static float shown = 0, shownRpm = 0;
    static uint32_t clock = 0;
    static uint64_t lastAdvance = 0, lastCar = 0, holdUntil = 0;
    static int hiddenTicks = 0;
    const uint64_t wall = GetTickCount64();
    const char* why = "desligado no menu";
    bool show = false;
    if (optOn) {
        why = "fora do carro";
        const Guid me = native<Guid>(0x6471F11FF69D8A77ull);
        const bool alive = me.a || me.b;
        if (alive && (native<uint64_t>(0xE2DA35F466854298ull, me, uint64_t(0), uint64_t(0), uint64_t(0)) & 0xFF)) {
            const Guid v = native<Guid>(0xE5D157829F6B52FEull, me, uint64_t(0));
            if ((v.a || v.b) && (native<uint64_t>(0xD1F0E9882BD42914ull, v) & 0xFF)) {
                const bool fresh = v.a != car.a || v.b != car.b || !inCar;
                if (v.a != car.a || v.b != car.b) topSeen = 0;
                car = v, show = true, lastCar = wall;
                float s = native<float>(0x5ACC207E04945AEFull, v);
                if (!(s >= 0 && s < 500)) s = 0;
                const float k = fresh ? 1.f : 1.f - std::exp(-float(dt) / .10f), kr = fresh ? 1.f : 1.f - std::exp(-float(dt) / .05f);
                shown += (s - shown) * k;
                speed = shown < .05f ? 0 : shown;
                topSeen = std::max(topSeen, speed);
                haveRpm = optRpm && readDrive(v);
                if (haveRpm) shownRpm += (rpm - shownRpm) * kr, rpm = shownRpm;
            }
        }
        // O jogo as vezes responde "fora do carro" por um quadro: segura o painel um instante.
        if (!show && inCar && wall - lastCar < 250) show = true;
        inCar = show;

        const uint32_t now = native<uint32_t>(0x582C0998B0981713ull);
        if (now != clock || !lastAdvance) lastAdvance = wall;
        clock = now;
        const char* hide = nullptr;
        uint64_t wait = 0;
        if (gamePaused()) hide = "jogo pausado", wait = 65;
        else if (wall - lastAdvance > longStop()) hide = "relogio do jogo parado", wait = 300;
        else if (alive && (native<uint64_t>(0x7D0DA88AD501AD08ull, me, uint64_t(0)) & 0xFF)) hide = "celular aberto", wait = 300;
        static const char* held = "";
        if (hide) holdUntil = wall + wait, held = hide;
        if (show && wall < holdUntil) show = false, why = held;
    } else {
        inCar = false;
    }
    note(show ? "visivel" : why);
    api->hud_set_visible(ctx, hud, show);
    KeroHudInfoV1 i = {sizeof i};
    const bool seen = show && api->hud_get_info(ctx, hud, &i) == KEROSENE_OK && i.on_screen;
    hiddenTicks = seen ? 0 : hiddenTicks + 1;
    if (seen)
        publish({GetTickCount64(), i.x, i.y, i.width, i.height});
    else if (hiddenTicks > 2)  // antes disso o ultimo desenho ainda pode estar na tela: mantem o recorte
        publish({});
}
// Um erro nao passa daqui: sem isto o Kerosene desligaria o mod e o recorte da pausa ficaria preso na tela.
uint64_t brokenUntil = 0;
void broken(const char* where) {
    brokenUntil = GetTickCount64() + 5000;
    inCar = false;
    publish({});
    api->hud_set_visible(ctx, hud, 0);
    api->log(ctx, KEROSENE_LOG_WARNING, where);
}
void KEROSENE_CALL tick(void*, double dt) {
    if (GetTickCount64() < brokenUntil) return;
    __try { update(dt); }
    __except (EXCEPTION_EXECUTE_HANDLER) { broken("erro ao ler o carro: nova tentativa em 5 s"); }
}

// ---- desenho (mesmas medidas da previa.py) ----
constexpr uint32_t INDIGO = 0x14112200, ROSA = 0xFF4F9200, LARANJA = 0xFFA84C00, AGUA = 0x26D6BE00, BRANCO = 0xFFFFFF00, VERM = 0xFF3A4800;
constexpr float SWEEP = 130;
uint32_t mix(uint32_t a, uint32_t b, float t) {
    uint32_t out = 0;
    for (int s = 8; s < 32; s += 8) {
        const float x = float((a >> s) & 255), y = float((b >> s) & 255);
        out |= uint32_t(x + (y - x) * t) << s;
    }
    return out;
}
void polar(float x, float y, float r, float deg, float* o) {
    const float t = deg * 3.14159265f / 180.f;
    o[0] = x + std::sin(t) * r, o[1] = y - std::cos(t) * r;
}
void ray(float x, float y, float r0, float r1, float deg, float w0, float w1, uint32_t c) {
    const float t = deg * 3.14159265f / 180.f, px = std::cos(t) / 2, py = std::sin(t) / 2;
    float a[2], b[2];
    polar(x, y, r0, deg, a), polar(x, y, r1, deg, b);
    const float p[] = {a[0] + px * w0, a[1] + py * w0, b[0] + px * w1, b[1] + py * w1,
                       b[0] - px * w1, b[1] - py * w1, a[0] - px * w0, a[1] - py * w0};
    api->draw_poly(ctx, p, 4, c);
}
void text(float x, float y, const char* s, float size, uint32_t c, bool outline, uint32_t align = KEROSENE_TEXT_CENTER) {
    KeroTextStyleV1 st = KEROSENE_TEXT_STYLE(size, c);
    st.font = KEROSENE_FONT_CONDENSED;
    st.flags = align | KEROSENE_TEXT_MIDDLE | (outline ? KEROSENE_TEXT_OUTLINE : 0);
    st.effect_color = 0x0C0A16FF, st.effect_size = std::max(1.f, size / 22);
    api->draw_text_ex(ctx, x, y - .061f * size, s, &st);
}
float angle(float v, float max) { return -SWEEP + 2 * SWEEP * std::clamp(v / max, 0.f, 1.f); }

void dial(float x, float y, float r, int max, int div, int big, int nums, float size, float red) {
    KeroBoxStyleV1 b = {sizeof b};
    b.fill = INDIGO | 0xDE, b.radius = r, b.border = BRANCO | 0x2E, b.border_width = 1.5f;
    b.shadow = 0x00000030, b.shadow_size = 6, b.shadow_y = 2;
    api->draw_box(ctx, x - r, y - r, 2 * r, 2 * r, &b);
    api->draw_arc(ctx, x, y, r - 6, 5, -SWEEP, SWEEP, BRANCO | 0x22);
    if (red > 0 && red < max) api->draw_arc(ctx, x, y, r - 6, 5, angle(red, float(max)), SWEEP, VERM | 0xFF);
    for (int i = 0; i <= max * div / big; ++i) {  // div tracos por passo grande
        const bool major = i % div == 0;
        const float v = float(i) * big / div, g = angle(v, float(max));
        const bool hot = red > 0 && v >= red;
        ray(x, y, r - (major ? 24 : 18), r - 13, g, major ? 2.6f : 1.4f, major ? 2.6f : 1.4f,
            (hot ? VERM : BRANCO) | (major ? 0xFF : 0x96));
        if (major && int(v) % nums == 0) {
            float p[2];
            char s[8];
            polar(x, y, r - 24 - size * .72f, g, p);
            snprintf(s, sizeof s, "%d", int(v));
            text(p[0], p[1], s, size, (hot ? VERM : BRANCO) | 0xEB, false);
        }
    }
}
struct View { float v, rev, red; int gear, max, rmax; bool rpm, hot; const char* unit; char num[16], g[8]; };

void quad(float x, float y, float w, float h, uint32_t c) {
    const float p[] = {x, y, x + w, y, x + w, y + h, x, y + h};
    api->draw_poly(ctx, p, 4, c);
}
// Digito de sete segmentos, levemente inclinado; os apagados ficam como fantasma.
void digit(float x, float y, float w, float h, int n, uint32_t on, uint32_t off) {
    static const unsigned char map[] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
    const float t = w * .25f, k = t / 2, m = h / 2, gap = 1.2f;
    const float seg[7][4] = {{k, k, w - k, k}, {w - k, k, w - k, m}, {w - k, m, w - k, h - k}, {k, h - k, w - k, h - k},
                             {k, m, k, h - k}, {k, k, k, m}, {k, m, w - k, m}};
    for (int i = 0; i < 7; ++i) {
        const float *q = seg[i], x0 = q[0], y0 = q[1], x1 = q[2], y1 = q[3];
        float p[12];
        if (y0 == y1) {
            const float a[] = {x0 + gap, y0, x0 + k + gap, y0 - k, x1 - k - gap, y0 - k, x1 - gap, y0, x1 - k - gap, y0 + k, x0 + k + gap, y0 + k};
            memcpy(p, a, sizeof p);
        } else {
            const float a[] = {x0, y0 + gap, x0 + k, y0 + k + gap, x0 + k, y1 - k - gap, x0, y1 - gap, x0 - k, y1 - k - gap, x0 - k, y0 + k + gap};
            memcpy(p, a, sizeof p);
        }
        for (int j = 0; j < 12; j += 2) p[j] += x + (h - p[j + 1]) * .1f, p[j + 1] += y;
        api->draw_poly(ctx, p, 6, n >= 0 && (map[n] >> i & 1) ? on : off);
    }
}

// Digital: painel dos anos 80, barras de giro subindo e numeros de sete segmentos.
void drawDigital(const View& w) {
    KeroBoxStyleV1 b = {sizeof b};
    b.fill = INDIGO | 0xE6, b.radius = 14, b.border = BRANCO | 0x2E, b.border_width = 1.5f;
    b.shadow = 0x00000030, b.shadow_size = 6, b.shadow_y = 2;
    api->draw_box(ctx, 8, 8, 364, 186, &b);
    const int bars = 32;
    const float x0 = 26, step = 10.3f, base = 76, top = float(w.rpm ? w.rmax : w.max), val = w.rpm ? w.rev : w.v;
    for (int i = 0; i < bars; ++i) {
        const float u = float(i) / (bars - 1), at = top * (i + .5f) / bars, h = 16 + 36 * std::min(1.f, u * 1.6f);
        const bool danger = w.rpm && at >= w.red;
        const uint32_t c = danger || w.hot ? VERM : w.rpm ? AGUA : mix(ROSA, LARANJA, u);
        quad(x0 + i * step, base - h, step - 3, h, val >= at ? c | 0xFF : danger ? VERM | 0x50 : BRANCO | 0x26);
    }
    const int parts = w.rpm ? w.rmax : 4, every = w.rpm && w.rmax > 10 ? 2 : 1;
    for (int i = 0; i <= parts; i += every) {
        char s[8];
        snprintf(s, sizeof s, "%d", w.rpm ? i : w.max * i / parts);
        text(x0 + (bars * step - 3) * i / parts, 89 + .061f * 15, s, 15, (w.rpm && i >= w.red ? VERM : BRANCO) | 0xEB, false);
    }
    const int n = std::min(999, int(w.v + .5f));
    const uint32_t ghost = BRANCO | 0x12;
    digit(26, 110, 40, 68, n >= 100 ? n / 100 : -1, ROSA | 0xFF, ghost);
    digit(78, 110, 40, 68, n >= 10 ? n / 10 % 10 : -1, ROSA | 0xFF, ghost);
    digit(130, 110, 40, 68, n % 10, ROSA | 0xFF, ghost);
    text(190, 168 + .061f * 24, w.unit, 24, LARANJA | 0xFF, false, KEROSENE_TEXT_LEFT);
    if (!w.rpm) return;
    KeroBoxStyleV1 k = {sizeof k};
    k.fill = (w.hot ? VERM : AGUA) | 0x26, k.radius = 8, k.border = (w.hot ? VERM : AGUA) | 0xFF, k.border_width = 2;
    api->draw_box(ctx, 290, 110, 64, 68, &k);
    text(322, 144 + .061f * 52, w.g, 52, BRANCO | 0xFF, false);
}

// Minimalista: sem fundo, so texto com contorno (como o HUD do jogo) e uma barra fina de giro.
void drawMinimal(const View& w) {
    text(214, 58 + .061f * 100, w.num, 100, BRANCO | 0xFF, true, KEROSENE_TEXT_RIGHT);
    if (w.rpm) text(226, 38 + .061f * 46, w.g, 46, (w.hot ? VERM : AGUA) | 0xFF, true, KEROSENE_TEXT_LEFT);
    text(226, 81 + .061f * 24, w.unit, 24, LARANJA | 0xFF, true, KEROSENE_TEXT_LEFT);
    const float x = 24, y = 112, len = 250, h = 8;
    const float f = std::clamp(w.rpm ? w.rev / w.rmax : w.v / w.max, 0.f, 1.f);
    quad(x - 2.5f, y - 2.5f, len + 5, h + 5, 0x0C0A16D8);
    quad(x, y, len, h, BRANCO | 0x38);
    if (w.rpm) quad(x + len * w.red / w.rmax, y, len * (1 - w.red / w.rmax), h, VERM | 0x90);
    for (float u = 0; u < f; u += .02f)
        quad(x + len * u, y, len * (std::min(u + .02f, f) - u) + (u + .02f < f ? .3f : 0), h, (w.hot ? VERM : mix(ROSA, LARANJA, u)) | 0xFF);
    if (w.rpm)
        for (int i = 1; i < w.rmax; ++i) quad(x + len * i / w.rmax - .6f, y, 1.2f, h, 0x0C0A16B0);
}

__attribute__((noinline)) void paint(const KeroHudFrameV1* f) {
    const bool demo = !inCar;
    if (demo && !(f->flags & KEROSENE_FRAME_EDITING)) return;
    const float unit = optUnit ? 2.2369363f : 3.6f;
    const float kmh = demo ? 87 : speed * unit;
    const bool showRpm = demo ? optRpm : haveRpm;
    const float rev = (demo ? 3400 : rpm) / 1000, red = (demo ? 7000 : redline) / 1000;
    const int g = demo ? 3 : gear;
    char s[16];

    if (optLook) {
        View w{};
        w.v = kmh, w.rev = rev, w.red = red, w.gear = g, w.rpm = showRpm;
        const float seen = demo ? 0 : topSeen * unit;
        w.max = optUnit ? (seen > 158 ? 240 : 160) : (seen > 257 ? 400 : 260);
        w.rmax = std::max(6, int(std::ceil(red)) + 1);
        w.hot = showRpm && rev >= red * .97f;
        w.unit = optUnit ? "MPH" : "KM/H";
        snprintf(w.num, sizeof w.num, "%d", int(kmh + .5f));
        if (g > 0 && g < 100) snprintf(w.g, sizeof w.g, "%d", g);
        else snprintf(w.g, sizeof w.g, "%s", g == 100 ? "D" : g < 0 ? "R" : "N");
        return optLook == 1 ? drawDigital(w) : drawMinimal(w);
    }

    // Relogio grande. Carro muito rapido ganha escala maior (e fica com ela ate trocar de carro).
    float x = 274, y = 144, r = 126;
    const float top = demo ? 0 : topSeen * unit;
    const int max = optUnit ? (top > 158 ? 240 : 160) : (top > 257 ? 400 : 260);
    dial(x, y, r, max, 2, optUnit ? 10 : 20, optUnit ? (max > 160 ? 40 : 20) : (max > 260 ? 80 : 40), 17, 0);
    const float end = angle(kmh, float(max));
    for (float a = -SWEEP; a < end; a += 4)
        api->draw_arc(ctx, x, y, r - 6, 5, a, std::min(a + 4.4f, end), mix(ROSA, LARANJA, (a + SWEEP) / (2 * SWEEP)) | 0xFF);
    ray(x, y, 62, r - 9, end, 6, 2.4f, ROSA | 0xFF);
    snprintf(s, sizeof s, "%d", int(kmh + .5f));
    text(x, y - 4 + .061f * 62, s, 62, BRANCO | 0xFF, true);
    text(x, y + 37 + .061f * 18, optUnit ? "MPH" : "KM/H", 18, LARANJA | 0xFF, true);
    if (!showRpm) return;

    // Relogio pequeno: giro e marcha. O fim da escala acompanha o corte de cada carro.
    x = 92, y = 204, r = 72;
    const int rmax = std::max(6, int(std::ceil(red)) + 1);
    const bool hot = rev >= red * .97f;
    const uint32_t c = hot ? VERM : AGUA;
    dial(x, y, r, rmax, 2, 1, rmax > 10 ? 4 : 2, 14, red);
    const float re = angle(rev, float(rmax));
    api->draw_arc(ctx, x, y, r - 6, 5, -SWEEP, re, c | 0xFF);
    ray(x, y, 27, r - 9, re, 4.6f, 2, c | 0xFF);
    if (g == 100) snprintf(s, sizeof s, "D");
    else if (g < 0) snprintf(s, sizeof s, "R");
    else if (g == 0) snprintf(s, sizeof s, "N");
    else snprintf(s, sizeof s, "%d", g);
    text(x, y - 1 + .061f * 40, s, 40, (hot ? VERM : BRANCO) | 0xFF, true);
    text(x, y + 46 + .061f * 12, "RPM", 12, BRANCO | 0xD7, true);
}

void KEROSENE_CALL draw(void*, const KeroHudFrameV1* f) {
    __try { paint(f); }
    __except (EXCEPTION_EXECUTE_HANDLER) { broken("erro ao desenhar: nova tentativa em 5 s"); }
}

// ---- idioma: o mesmo do Kerosene (settings.ini, language=). Portugues em pt-*, ingles em todos os outros. ----
bool portuguese = false;
const char* tr(const char* pt, const char* en) { return portuguese ? pt : en; }
void readLanguage() {
    portuguese = false;
    char dir[1024];
    wchar_t path[1100];
    if (api->get_data_dir(ctx, dir, sizeof dir) != KEROSENE_OK || !MultiByteToWideChar(CP_UTF8, 0, dir, -1, path, 1024)) return;
    wcscat(path, L"..\\..\\settings.ini");  // de Kerosene\addons\<id>\ para Kerosene
    FILE* f = _wfopen(path, L"rb");
    if (!f) return;
    char line[512], value[16];
    while (fgets(line, sizeof line, f))
        if (sscanf(line, " language = %15s", value) == 1) portuguese = !_strnicmp(value, "pt", 2);
    fclose(f);
}

// ---- menu ----
void KEROSENE_CALL onShow(void*, int32_t v) { optOn = v != 0; }
void KEROSENE_CALL onRpm(void*, int32_t v) { optRpm = v != 0; }
void KEROSENE_CALL onUnit(void*, int32_t v) { optUnit = v == 1; }
constexpr float kSize[3][2] = {{420, 300}, {380, 202}, {300, 134}};
void KEROSENE_CALL onLook(void*, int32_t v) {
    optLook = std::clamp(int(v), 0, 2);
    if (hud) api->hud_set_size(ctx, hud, kSize[optLook][0], kSize[optLook][1]), api->hud_redraw(ctx, hud);
}
}  // namespace

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 3;
    snprintf(out->id, sizeof out->id, "velocimetro.vice");
    snprintf(out->name, sizeof out->name, "Velocímetro Vice / Vice Speedometer");
    snprintf(out->version, sizeof out->version, "1.3.1");
    return KEROSENE_OK;
}
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* a) {
    if (a->abi_major != KEROSENE_ADDON_ABI_MAJOR || !KEROSENE_API_HAS(a, draw_text_ex)) return KEROSENE_UNSUPPORTED_ABI;
    api = a, ctx = a->context;
    if (!bindViceHook()) {
        api->log(ctx, KEROSENE_LOG_ERROR, "ViceHook.dll nao encontrada");
        return KEROSENE_ERROR;
    }
    // Religado sem sair da memoria: volta ao que o menu novo mostra; os valores salvos chegam depois.
    optOn = optRpm = true, optUnit = optLook = 0, inCar = false, faults = 0, restUntil = brokenUntil = 0;
    checkLayout();
    api->log(ctx, KEROSENE_LOG_INFO, layoutOk ? "pronto, com giro e marcha" : "pronto, sem giro e marcha (outra versao do jogo)");

    readLanguage();
    const char* const title = tr("Velocímetro Vice", "Vice Speedometer");
    const KeroMenu m = api->menu_create(ctx, title);
    const auto toggle = [&](const char* label, const char* about, KeroToggleFn fn) {
        api->item_set_saved(ctx, api->add_toggle(ctx, m, label, about, 1, fn, nullptr), 1);
    };
    toggle(tr("Mostrar Velocímetro", "Show Speedometer"),
           tr("Aparece sozinho quando você entra num veículo.", "Shows by itself when you get in a vehicle."), onShow);
    const char* const looks[] = {tr("Painel Clássico", "Classic Gauges"), tr("Digital Anos 80", "80s Digital"), tr("Minimalista", "Minimalist")};
    api->item_set_saved(ctx, api->add_list(ctx, m, tr("Visual", "Style"), tr("Escolha a cara do velocímetro.", "Pick how the speedometer looks."),
                                           looks, 3, 0, onLook, nullptr), 1);
    toggle(tr("Conta-giros e Marcha", "RPM and Gear"),
           tr("Giro do motor e marcha, em qualquer visual.", "Engine RPM and current gear, in any style."), onRpm);
    static const char* const units[] = {"km/h", "mph"};
    api->item_set_saved(ctx, api->add_list(ctx, m, tr("Unidade", "Units"), tr("Quilômetros ou milhas por hora.", "Kilometres or miles per hour."),
                                           units, 2, 0, onUnit, nullptr), 1);

    KeroHudDescV1 d = {sizeof d};
    d.id = "painel", d.name = title, d.description = tr("Velocidade, giro e marcha do veículo.", "Your vehicle's speed, RPM and gear.");
    d.width = 420, d.height = 300;
    d.anchor = KEROSENE_ANCHOR_BOTTOM_RIGHT, d.x = -24, d.y = -260;  // acima das mensagens do celular
    d.redraw_hz = 30, d.draw = draw;
    hud = api->hud_create(ctx, &d);
    if (!hud) return KEROSENE_ERROR;
    api->hud_set_visible(ctx, hud, 0);
    startWatch();
    return api->register_tick(ctx, tick, nullptr);
}
KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    stopWatch();
    publish({});
    inCar = false, hud = 0;
}
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, void* ending) {
    if (reason == DLL_PROCESS_DETACH && !ending) stopWatch();  // tirado da memoria sem o shutdown do Kerosene
    return TRUE;
}
}
