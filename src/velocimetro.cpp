// Velocimetro Vice: addon do Kerosene (GTA VI 1.0.2.1). So le dados do carro; nunca escreve na memoria do jogo.
// Caminho ate giro/marcha: baseado no Kerosene (MIT, ver LICENCA-Kerosene.txt), vehmods.cpp e drivetrain_car.cpp.
#include "kerosene_addon.h"
#include <windows.h>
#include <algorithm>
#include <cerrno>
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
int optTheme = 0;
bool optDamage = true, optShift = true, optRec = true, optKinds = true, optIntro = true;
bool portuguese = false;
const char* tr(const char* pt, const char* en) { return portuguese ? pt : en; }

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
BOOL (*vhExists)(uint64_t);  // so nas ViceHook mais novas
template <class T> bool get(HMODULE m, const char* n, T& f) {
    f = reinterpret_cast<T>(reinterpret_cast<void*>(GetProcAddress(m, n)));
    return f != nullptr;
}
bool bindViceHook() {
    HMODULE m = GetModuleHandleW(L"ViceHook.dll");
    if (m) get(m, "nativeExists", vhExists);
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

// ---- dados extras: tipo de veiculo, dano, direcao, altitude ----
// Cada pergunta e independente: se o jogo nao tiver o comando ou ele falhar 3 vezes, so aquela funcao se apaga.
struct Ask { uint64_t id; int state; };  // state: 0 nao testado, 1 existe, 2 e 3 falhou, -1 desligado
Ask qModel{0x6DEF2C9A2589560Cull, 0}, qBoat{0xA48BC4EA86630383ull, 0}, qJet{0xB9874E62FB539C94ull, 0}, qHeli{0x6241EB3F464A92E9ull, 0},
    qPlane{0x535078529427C5E3ull, 0}, qBike{0x94C74948338D2A83ull, 0}, qEngine{0xBC4DDF7E6F240053ull, 0}, qBody{0x81CC3E91BDEEC47Aull, 0},
    qTank{0x92AF6741E1A564CAull, 0}, qHeading{0x91D0AAF83DCF226Aull, 0}, qCoords{0x6C660BB25792A0F9ull, 0};
template <class R, class... A> __attribute__((noinline)) void nativeInto(R* out, uint64_t id, A... a) { *out = native<R>(id, a...); }
template <class R, class... A> bool ask(Ask& q, R& out, A... a) {
    if (q.state < 0) return false;
    if (!q.state) {
        if (vhExists && !vhExists(q.id)) return q.state = -1, false;
        q.state = 1;
    }
    __try { nativeInto(&out, q.id, a...); q.state = 1; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { q.state = q.state >= 3 ? -1 : q.state + 1; return false; }
}
bool yes(Ask& q, uint64_t arg) {
    uint64_t r = 0;
    return ask(q, r, arg) && (r & 0xFF);
}
enum { CAR, BIKE, BOAT, AIR };
int vehicleKind = CAR, damage = 0;
bool haveAlt = false, haveWay = false;
float altitude = 0, heading = 0;  // metros acima do mar; graus, no sentido do relogio
uint64_t model = 0, enteredAt = 0;
float lowEngine = 1, lowBody = 1, lowTank = 1, topRev = 0;  // para o ViceHook.log: ate onde dano e giro chegaram neste veiculo
void report() {
    static int lines = 0;
    if (topSeen > 3 && lines < 40) {
        ++lines;
        char s[128];
        snprintf(s, sizeof s, "veiculo: menor saude motor %.2f lataria %.2f tanque %.2f; giro ate %d%% do limite", lowEngine, lowBody, lowTank, int(topRev * 100 + .5f));
        api->log(ctx, KEROSENE_LOG_INFO, s);
    }
    lowEngine = lowBody = lowTank = 1, topRev = 0;
}

void readKind() {
    vehicleKind = CAR;
    if (yes(qPlane, model) || yes(qHeli, model)) vehicleKind = AIR;
    else if (yes(qBoat, model) || yes(qJet, model)) vehicleKind = BOAT;
}
void readExtras(Guid v) {
    float e = 1, b = 1, t = 1;
    bool any = ask(qEngine, e, v);
    any = ask(qBody, b, v) || any;
    any = ask(qTank, t, v) || any;
    // Neste jogo a saude vai de 0 a 1 (visto no Kerosene, vehicles.cpp). Se outra versao usar 0 a 1000, converte.
    for (float* h : {&e, &b, &t})
        if (*h > 2) *h /= 1000;
    const float worst = std::min({e, b, t});
    if (any && std::isfinite(e + b + t)) lowEngine = std::min(lowEngine, e), lowBody = std::min(lowBody, b), lowTank = std::min(lowTank, t);
    if (!any || !std::isfinite(e + b + t)) damage = 0;
    else if (e == 0 && b == 0 && t == 0) damage = damage ? 2 : 0;  // tudo zero: destruido, ou o jogo nao acompanha este veiculo
    else if (worst < (damage == 2 ? .65f : .60f)) damage = 2;  // com folga na volta, para a luz nao ficar trocando
    else damage = worst < (damage ? .95f : .93f) ? 1 : 0;
    haveWay = haveAlt = false;
    if (vehicleKind == BOAT) {
        float h = 0;
        haveWay = ask(qHeading, h, v) && std::isfinite(h) && std::fabs(h) < 7;  // radianos, contra o relogio
        if (haveWay) heading = std::fmod(720.f - h * 57.29578f, 360.f);
    } else if (vehicleKind == AIR) {
        struct { float x, y, z, w; } p{};
        haveAlt = ask(qCoords, p, v, uint64_t(0)) && std::isfinite(p.z) && std::fabs(p.z) < 30000;
        if (haveAlt) altitude = p.z;
    }
}

// ---- recordes por modelo: velocidade maxima e arrancada (valem ate fechar o jogo) ----
struct Record { uint64_t model; float top, t[2]; };  // t: 0 a 100 km/h, 0 a 60 mph
constexpr int kRecords = 512;
Record records[kRecords];
int recordCount = 0;
Record* recordNow = nullptr;
float lastRun[2] = {0, 0};
uint64_t lastRunUntil = 0;

// So na memoria, de proposito: gravar arquivo de dentro do jogo coincidiu com o Kaspersky encerrar o Vodka (23/12/2026).
void clearRecords() { recordCount = 0, recordNow = nullptr, lastRunUntil = 0; }
void findRecord() {
    recordNow = nullptr, lastRunUntil = 0;
    if (!model) return;
    for (int i = 0; i < recordCount; ++i)
        if (records[i].model == model) recordNow = &records[i];
    if (recordNow) return;
    if (recordCount == kRecords) memmove(records, records + 1, sizeof(Record) * --recordCount);  // cheio: sai o mais antigo
    records[recordCount] = {model, 0, {0, 0}}, recordNow = &records[recordCount++];
}
// `raw` em m/s, `ms` no relogio do jogo (nao conta pausa).
void trackRecords(float raw, uint32_t ms, bool fresh) {
    static float before = 0, peak = 0, run = -1;  // run: segundos desde a largada; -1 esperando o carro parar
    static uint32_t at = 0;
    static bool ready = false, done[2];
    const float dt = float(ms - at) / 1000;
    at = ms;
    if (fresh || !recordNow || !(dt < 1)) return void((before = peak = raw, run = -1, ready = false));
    if (dt <= 0) return;
    // Pulo impossivel (teletransporte, carro trocado por mod): nao vale recorde.
    if (raw - before > 60 * dt + 3) return void((before = peak = raw, run = -1, ready = false));
    const uint64_t wall = GetTickCount64();
    const float held = std::min(speed, raw);  // `speed` e suavizada: um pico de um quadro nao conta
    if (held > recordNow->top + .05f) {
        recordNow->top = held;
    }
    if (raw < .3f) ready = true, run = -1;
    else if (ready) ready = false, run = vehicleKind == AIR ? -1 : 0, peak = raw, done[0] = done[1] = false;
    if (run >= 0) {
        static const float goal[2] = {100 / 3.6f, 60 / 2.2369363f};
        for (int i = 0; i < 2; ++i) {
            if (done[i] || raw < goal[i]) continue;
            done[i] = true;
            const float t = run + dt * std::clamp((goal[i] - before) / std::max(.01f, raw - before), 0.f, 1.f);
            lastRun[i] = t, lastRun[1 - i] = done[1 - i] ? lastRun[1 - i] : 0, lastRunUntil = wall + 8000;
            if (!(recordNow->t[i] > 0) || t < recordNow->t[i]) {
                recordNow->t[i] = t;
            }
        }
        run += dt, peak = std::max(peak, raw);
        if ((done[0] && done[1]) || run > 60 || raw < peak - 3) run = -1;  // terminou, desistiu ou freou
    }
    before = raw;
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
    const uint32_t now = native<uint32_t>(0x582C0998B0981713ull);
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
                if (fresh) {
                    if (v.a != car.a || v.b != car.b) report(), topSeen = 0;
                    if (!inCar) enteredAt = wall;
                    model = 0, damage = 0, recordNow = nullptr, vehicleKind = CAR;
                }
                if (!model && ask(qModel, model, v) && model) readKind(), findRecord();
                // Subindo na moto, o jogo demora a dizer que e uma moto: continua perguntando.
                uint64_t onBike = 0;
                if (model && vehicleKind == CAR && ask(qBike, onBike, me) && (onBike & 0xFF)) vehicleKind = BIKE;
                car = v, show = true, lastCar = wall;
                float s = native<float>(0x5ACC207E04945AEFull, v);
                if (!(s >= 0 && s < 500)) s = 0;
                const float k = fresh ? 1.f : 1.f - std::exp(-float(dt) / .10f), kr = fresh ? 1.f : 1.f - std::exp(-float(dt) / .05f);
                shown += (s - shown) * k;
                speed = shown < .05f ? 0 : shown;
                topSeen = std::max(topSeen, speed);
                haveRpm = optRpm && readDrive(v);
                if (haveRpm) shownRpm += (rpm - shownRpm) * kr, rpm = shownRpm, topRev = std::max(topRev, rpm / redline);
                readExtras(v);
                trackRecords(s, now, fresh);
            }
        }
        // O jogo as vezes responde "fora do carro" por um quadro: segura o painel um instante.
        if (!show && inCar && wall - lastCar < 250) show = true;
        if (inCar && !show) report();
        inCar = show;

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

// ---- desenho (medidas em pixels de 1080p) ----
constexpr uint32_t BRANCO = 0xFFFFFF00, VERM = 0xFF3A4800, AMBAR = 0xFFB62E00;
struct Theme { uint32_t bg, main, second, rev; };
constexpr Theme kThemes[] = {{0x14112200, 0xFF4F9200, 0xFFA84C00, 0x26D6BE00},   // Vice
                             {0x08112000, 0x2E9BFF00, 0x3FF0FF00, 0xB48CFF00},   // Neon Azul
                             {0x17181B00, 0xF2EEE400, 0xFFC86100, 0xF2EEE400},   // Classico Branco
                             {0x180B0E00, 0xFF2E3800, 0xFF8A3C00, 0xFFE9DC00}};  // Vermelho Esportivo
constexpr float SWEEP = 130;
uint32_t BG, MAIN, SECOND, REV;  // cores do tema em uso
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
    api->draw_text_ex(ctx, x, y, s, &st);
}
void quad(float x, float y, float w, float h, uint32_t c) {
    const float p[] = {x, y, x + w, y, x + w, y + h, x, y + h};
    api->draw_poly(ctx, p, 4, c);
}
float angle(float v, float max) { return -SWEEP + 2 * SWEEP * std::clamp(v / max, 0.f, 1.f); }

// Escala de um mostrador: fim, passo grande, de quanto em quanto tem numero.
struct Scale { int max, big, nums; };
Scale speedScale(float seen, bool mph) {
    if (mph) return seen > 238 ? Scale{480, 20, 80} : seen > 158 ? Scale{240, 10, 40} : Scale{160, 10, 20};
    return seen > 397 ? Scale{800, 40, 160} : seen > 257 ? Scale{400, 20, 80} : Scale{260, 20, 40};
}
Scale revScale(float red) {
    const int max = std::max(6, int(std::ceil(red)) + 1);
    return {max, 1, max > 10 ? 4 : 2};
}

enum { AUX_NONE, AUX_REV, AUX_ALT, AUX_WAY };
struct View {
    int aux = AUX_NONE;              // o que vai no lugar do giro
    bool bike = false, hot = false;
    float v = 0, needle = 0;         // velocidade: numero e ponteiro (o ponteiro varre a escala na partida)
    float rev = 0, revNeedle = 0, red = 7;
    float alt = 0, way = 0;
    Scale sp{260, 20, 40}, rs{8, 1, 2};
    int lamp = 0;                    // luz de dano: 0 apagada, 1 amarela, 2 vermelha
    int shift = -1, blink = 0;       // luzes de troca acesas (0 a 7); -1 = sem luzes
    const char *unit = "", *altUnit = "";
    char num[16]{}, g[8]{}, altNum[16]{}, foot[64]{};
};

// Luz de dano: a silhueta de motor dos paineis de verdade.
void engine(float x, float y, float s, int lamp) {
    if (!lamp) return;
    const uint32_t c = (lamp == 2 ? VERM : AMBAR) | 0xFF, dark = 0x0C0A16D0;
    const auto block = [&](float a, float b, float w, float h, float grow, uint32_t k) {
        quad(x + (a - grow) * s, y + (b - grow) * s, (w + 2 * grow) * s, (h + 2 * grow) * s, k);
    };
    static const float parts[][4] = {{-.36f, -.26f, .62f, .56f}, {-.12f, -.40f, .12f, .16f}, {-.26f, -.48f, .40f, .11f},
                                     {-.50f, -.14f, .12f, .34f}, {.24f, -.12f, .16f, .32f}, {.40f, -.20f, .12f, .48f}};
    for (const auto& p : parts) block(p[0], p[1], p[2], p[3], .07f, dark);
    for (const auto& p : parts) block(p[0], p[1], p[2], p[3], 0, c);
}
// Luzes de troca de marcha: verde, amarelo, vermelho; piscam juntas no limite.
void shiftLight(float x, float y, float r, int i, const View& w) {
    const uint32_t c = i < 3 ? 0x3DDC6A00 : i < 5 ? AMBAR : VERM;
    const bool on = w.shift >= 7 ? w.blink != 0 : i < w.shift;
    api->draw_circle(ctx, x, y, r + 1.5f, 0, 0x0C0A16D0);
    api->draw_circle(ctx, x, y, r, 0, on ? (w.shift >= 7 ? VERM : c) | 0xFF : BRANCO | 0x5A);
}
void shiftLights(float x, float y, float step, float r, const View& w) {
    for (int i = 0; w.shift >= 0 && i < 7; ++i) shiftLight(x + i * step, y, r, i, w);
}
// Em arco por fora do relogio de centro (x, y), centradas no alto dele; `step` em graus.
void shiftArc(float x, float y, float radius, float step, float r, const View& w) {
    for (int i = 0; w.shift >= 0 && i < 7; ++i) {
        float p[2];
        polar(x, y, radius, (i - 3) * step, p);
        shiftLight(p[0], p[1], r, i, w);
    }
}

void face(float x, float y, float r) {
    KeroBoxStyleV1 b = {sizeof b};
    b.fill = BG | 0xDE, b.radius = r, b.border = BRANCO | 0x2E, b.border_width = 1.5f;
    b.shadow = 0x00000030, b.shadow_size = 6, b.shadow_y = 2;
    api->draw_box(ctx, x - r, y - r, 2 * r, 2 * r, &b);
}
void dial(float x, float y, float r, const Scale& s, float size, float red) {
    face(x, y, r);
    const float max = float(s.max);
    api->draw_arc(ctx, x, y, r - 6, 5, -SWEEP, SWEEP, BRANCO | 0x22);
    if (red > 0 && red < max) api->draw_arc(ctx, x, y, r - 6, 5, angle(red, max), SWEEP, VERM | 0xFF);
    for (int i = 0; i <= s.max * 2 / s.big; ++i) {
        const bool major = i % 2 == 0;
        const float v = float(i) * s.big / 2, g = angle(v, max);
        const bool hot = red > 0 && v >= red;
        ray(x, y, r - (major ? 24 : 18), r - 13, g, major ? 2.6f : 1.4f, major ? 2.6f : 1.4f,
            (hot ? VERM : BRANCO) | (major ? 0xFF : 0x96));
        if (major && int(v) % s.nums == 0) {
            float p[2];
            char t[8];
            polar(x, y, r - 24 - size * .72f, g, p);
            snprintf(t, sizeof t, "%d", int(v));
            text(p[0], p[1] - .061f * size, t, size, (hot ? VERM : BRANCO) | 0xEB, false);
        }
    }
}
// Arco em degrade ate o valor, e o ponteiro.
void sweepTo(float x, float y, float r, float end) {
    for (float a = -SWEEP; a < end; a += 4)
        api->draw_arc(ctx, x, y, r - 6, 5, a, std::min(a + 4.4f, end), mix(MAIN, SECOND, (a + SWEEP) / (2 * SWEEP)) | 0xFF);
    ray(x, y, r * .49f, r - 9, end, 6, 2.4f, MAIN | 0xFF);
}

// Bussola: a rosa gira, a seta de cima fica parada.
constexpr const char* kWaysPt[] = {"N", "NE", "L", "SE", "S", "SO", "O", "NO"};
constexpr const char* kWaysEn[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
const char* wayName(int i) { return portuguese ? kWaysPt[i & 7] : kWaysEn[i & 7]; }
int wayIndex(float deg) { return int(std::floor(deg / 45 + .5f)) & 7; }
void compass(float x, float y, float r, const View& w) {
    face(x, y, r);
    for (int i = 0; i < 24; ++i) {
        const float g = i * 15.f - w.way;
        if (i % 6) {
            ray(x, y, r - 14, r - 6, g, 1.4f, 1.4f, BRANCO | 0x78);
            continue;
        }
        float p[2];
        polar(x, y, r - 16, g, p);
        text(p[0], p[1], wayName(i / 3), 17, (i ? BRANCO : MAIN) | 0xFF, false);
    }
    const float tip[] = {x - 7, y - r - 1, x + 7, y - r - 1, x, y - r + 10};
    api->draw_poly(ctx, tip, 3, SECOND | 0xFF);
    char s[8];
    snprintf(s, sizeof s, "%d°", int(w.way + .5f) % 360);
    text(x, y - 3, wayName(wayIndex(w.way)), 34, BRANCO | 0xFF, true);
    text(x, y + 23, s, 14, BRANCO | 0xD7, true);
}
// Altimetro: o ponteiro da uma volta a cada 1000; o numero mostra o total.
void altimeter(float x, float y, float r, const View& w) {
    face(x, y, r);
    for (int i = 0; i < 20; ++i) {
        ray(x, y, r - (i % 2 ? 13 : 17), r - 6, i * 18.f, i % 2 ? 1.4f : 2.4f, i % 2 ? 1.4f : 2.4f, BRANCO | (i % 2 ? 0x96 : 0xFF));
        if (i % 4 == 0) {
            float p[2];
            char s[4];
            polar(x, y, r - 26, i * 18.f, p);
            snprintf(s, sizeof s, "%d", i / 2);
            text(p[0], p[1], s, 13, BRANCO | 0xEB, false);
        }
    }
    ray(x, y, 30, r - 8, std::fmod(w.alt, 1000.f) * .36f, 4.6f, 2, REV | 0xFF);
    text(x, y - 2, w.altNum, 27, BRANCO | 0xFF, true);
    text(x, y + 18, w.altUnit, 12, BRANCO | 0xD7, true);
}

void drawClassic(const View& w) {
    const float x = 274, y = 144, r = 126, sx = 92, sy = 204, sr = 72;
    const bool revBig = w.bike && w.aux == AUX_REV;  // moto: o giro no relogio grande, a velocidade no meio
    dial(x, y, r, revBig ? w.rs : w.sp, revBig ? 21 : 17, revBig ? w.red : 0);
    sweepTo(x, y, r, revBig ? angle(w.revNeedle, float(w.rs.max)) : angle(w.needle, float(w.sp.max)));
    text(x, y - 4, w.num, 62, BRANCO | 0xFF, true);
    text(x, y + 37, w.unit, 18, SECOND | 0xFF, true);
    engine(x, y + 78, 30, w.lamp);
    if (w.foot[0]) text(x, 286, w.foot, 15, BRANCO | 0xF0, true);
    if (w.aux == AUX_ALT) return altimeter(sx, sy, sr, w);
    if (w.aux == AUX_WAY) return compass(sx, sy, sr, w);
    if (w.aux != AUX_REV) return;
    const uint32_t c = w.hot ? VERM : REV;
    if (revBig) {
        face(100, 220, 52);
        api->draw_arc(ctx, 100, 220, 46, 4, 0, 360, c | 0xFF);
        text(100, 215, w.g, 54, (w.hot ? VERM : BRANCO) | 0xFF, true);
        text(100, 247, tr("MARCHA", "GEAR"), 11, BRANCO | 0xD7, true);
        return shiftArc(100, 220, 63, 13.6f, 5.8f, w);
    }
    dial(sx, sy, sr, w.rs, 14, w.red);
    const float re = angle(w.revNeedle, float(w.rs.max));
    api->draw_arc(ctx, sx, sy, sr - 6, 5, -SWEEP, re, c | 0xFF);
    ray(sx, sy, 27, sr - 9, re, 4.6f, 2, c | 0xFF);
    text(sx, sy - 1, w.g, 40, (w.hot ? VERM : BRANCO) | 0xFF, true);
    text(sx, sy + 46, "RPM", 12, BRANCO | 0xD7, true);
    shiftArc(sx, sy, sr + 11, 11.3f, 6.3f, w);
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
    const bool rev = w.aux == AUX_REV;
    KeroBoxStyleV1 b = {sizeof b};
    b.fill = BG | 0xE6, b.radius = 14, b.border = BRANCO | 0x2E, b.border_width = 1.5f;
    b.shadow = 0x00000030, b.shadow_size = 6, b.shadow_y = 2;
    api->draw_box(ctx, 8, 8, 364, optRec ? 210 : 186, &b);
    const int bars = 32;
    const Scale& s = rev ? w.rs : w.sp;
    const float x0 = 26, step = 10.3f, base = 76, top = float(s.max), val = rev ? w.revNeedle : w.needle;
    for (int i = 0; i < bars; ++i) {
        const float u = float(i) / (bars - 1), at = top * (i + .5f) / bars, h = 16 + 36 * std::min(1.f, u * 1.6f);
        const bool danger = rev && at >= w.red;
        const uint32_t c = danger || w.hot ? VERM : rev ? REV : mix(MAIN, SECOND, u);
        quad(x0 + i * step, base - h, step - 3, h, val >= at ? c | 0xFF : danger ? VERM | 0x50 : BRANCO | 0x26);
    }
    const int every = rev ? (s.max > 10 ? 2 : 1) : s.nums;
    for (int i = 0; i <= s.max; i += every) {
        char t[8];
        snprintf(t, sizeof t, "%d", i);
        text(x0 + (bars * step - 3) * i / s.max, 89, t, 15, (rev && i >= w.red ? VERM : BRANCO) | 0xEB, false);
    }
    const int n = std::min(999, int(w.v + .5f));
    const uint32_t ghost = BRANCO | 0x12;
    digit(26, 110, 40, 68, n >= 100 ? n / 100 : -1, MAIN | 0xFF, ghost);
    digit(78, 110, 40, 68, n >= 10 ? n / 10 % 10 : -1, MAIN | 0xFF, ghost);
    digit(130, 110, 40, 68, n % 10, MAIN | 0xFF, ghost);
    text(190, 168, w.unit, 24, SECOND | 0xFF, false, KEROSENE_TEXT_LEFT);
    engine(210, 130, 32, w.lamp);
    shiftLights(33, 27, 16, 6, w);
    if (w.foot[0]) text(190, 200, w.foot, 16, BRANCO | 0xEB, false);
    if (w.aux == AUX_NONE) return;
    KeroBoxStyleV1 k = {sizeof k};
    const uint32_t c = w.hot ? VERM : REV;
    k.fill = c | 0x26, k.radius = 8, k.border = c | 0xFF, k.border_width = 2;
    if (rev) {
        api->draw_box(ctx, 290, 110, 64, 68, &k);
        return text(322, 144, w.g, 52, BRANCO | 0xFF, false);
    }
    api->draw_box(ctx, 266, 110, 88, 68, &k);
    if (w.aux == AUX_ALT) {
        text(310, 137, w.altNum, 34, BRANCO | 0xFF, false);
        text(310, 163, w.altUnit, 13, BRANCO | 0xD7, false);
    } else {
        char s2[8];
        snprintf(s2, sizeof s2, "%d°", int(w.way + .5f) % 360);
        text(310, 137, wayName(wayIndex(w.way)), 38, BRANCO | 0xFF, false);
        text(310, 163, s2, 14, BRANCO | 0xD7, false);
    }
}

// Minimalista: sem fundo, so texto com contorno (como o HUD do jogo) e uma barra fina.
void drawMinimal(const View& w) {
    const bool rev = w.aux == AUX_REV;
    text(214, 58, w.num, 100, BRANCO | 0xFF, true, KEROSENE_TEXT_RIGHT);
    if (rev) text(226, 38, w.g, 46, (w.hot ? VERM : REV) | 0xFF, true, KEROSENE_TEXT_LEFT);
    if (w.aux == AUX_WAY) text(226, 40, wayName(wayIndex(w.way)), 40, REV | 0xFF, true, KEROSENE_TEXT_LEFT);
    if (w.aux == AUX_ALT) {
        text(226, 34, w.altNum, 32, REV | 0xFF, true, KEROSENE_TEXT_LEFT);
        text(226, 56, w.altUnit, 13, BRANCO | 0xF0, true, KEROSENE_TEXT_LEFT);
    }
    text(226, 81, w.unit, 24, SECOND | 0xFF, true, KEROSENE_TEXT_LEFT);
    engine(281, w.aux == AUX_ALT ? 58.f : 38.f, 28, w.lamp);
    shiftLights(228, 101, 10.7f, 4, w);
    const float x = 24, y = 112, len = 250, h = 8, top = float(rev ? w.rs.max : w.sp.max);
    const float f = std::clamp((rev ? w.revNeedle : w.needle) / top, 0.f, 1.f);
    quad(x - 2.5f, y - 2.5f, len + 5, h + 5, 0x0C0A16D8);
    quad(x, y, len, h, BRANCO | 0x38);
    if (rev) quad(x + len * w.red / top, y, len * (1 - w.red / top), h, VERM | 0x90);
    for (float u = 0; u < f; u += .02f)
        quad(x + len * u, y, len * (std::min(u + .02f, f) - u) + (u + .02f < f ? .3f : 0), h, (w.hot ? VERM : mix(MAIN, SECOND, u)) | 0xFF);
    if (rev)
        for (int i = 1; i < w.rs.max; ++i) quad(x + len * i / top - .6f, y, 1.2f, h, 0x0C0A16B0);
    if (w.foot[0]) text(x + len / 2, 138, w.foot, 16, BRANCO | 0xFF, true);
}

void seconds(char* out, size_t n, float t) {
    snprintf(out, n, "%.1f s", t);
    if (portuguese)
        for (; *out; ++out)
            if (*out == '.') *out = ',';
}
__attribute__((noinline)) void paint(const KeroHudFrameV1* f) {
    const bool demo = !inCar;
    if (demo && !(f->flags & KEROSENE_FRAME_EDITING)) return;
    const Theme& th = kThemes[optTheme];
    BG = th.bg, MAIN = th.main, SECOND = th.second, REV = th.rev;
    const uint64_t wall = GetTickCount64();
    const bool mph = optUnit == 1;
    const float unit = mph ? 2.2369363f : 3.6f;
    const int kind = demo || !optKinds ? CAR : vehicleKind;

    View w;
    w.bike = kind == BIKE;
    w.unit = mph ? "MPH" : "KM/H", w.altUnit = mph ? "ALT FT" : "ALT M";
    w.v = w.needle = demo ? 87 : speed * unit;
    w.sp = speedScale(demo ? 0 : topSeen * unit, mph);
    snprintf(w.num, sizeof w.num, "%d", int(w.v + .5f));

    if (kind == AIR && haveAlt) {
        w.aux = AUX_ALT, w.alt = std::max(0.f, altitude * (mph ? 3.28084f : 1.f));
        snprintf(w.altNum, sizeof w.altNum, "%d", int(w.alt + .5f));
    } else if (kind == BOAT && haveWay) {
        w.aux = AUX_WAY, w.way = heading;
    } else if (demo ? optRpm : haveRpm) {
        const int g = demo ? 3 : gear;
        w.aux = AUX_REV, w.rev = w.revNeedle = (demo ? 3400 : rpm) / 1000, w.red = (demo ? 7000 : redline) / 1000;
        w.rs = revScale(w.red), w.hot = w.rev >= w.red * .97f;
        if (g > 0 && g < 100) snprintf(w.g, sizeof w.g, "%d", g);
        else snprintf(w.g, sizeof w.g, "%s", g == 100 ? "D" : g < 0 ? "R" : "N");
        if (optShift && g > 0 && g < 100)
            w.shift = std::clamp(int((w.rev / w.red - .50f) / .42f * 7), 0, 7), w.blink = wall / 90 % 2 == 0;
    }
    if (optDamage && !demo) w.lamp = damage;

    // Partida: os ponteiros vao ate o fim e voltam ao valor, com as luzes acesas.
    const uint64_t age = wall - enteredAt;
    if (optIntro && !demo && enteredAt && age < 1300) {
        const float up = std::min(1.f, age / 550.f), down = std::clamp((age - 600.f) / 700.f, 0.f, 1.f);
        const float k = up * up * (3 - 2 * up) * (1 - down * down * (3 - 2 * down));  // 0, 1, 0
        w.needle += (float(w.sp.max) - w.needle) * k, w.revNeedle += (float(w.rs.max) - w.revNeedle) * k;
        if (age < 900) {
            if (optDamage && !w.lamp) w.lamp = 1;
            if (w.shift >= 0) w.shift = 7, w.blink = 1;
        }
    }

    if (optRec && !demo && recordNow && recordNow->top * unit >= 1) {
        char a[24] = "", b[16];
        const float t = lastRunUntil > wall && lastRun[mph] > 0 ? lastRun[mph] : recordNow->t[mph];
        const char* const what = mph ? "0-60" : "0-100";
        if (t > 0) seconds(b, sizeof b, t), snprintf(a, sizeof a, "   %s  %s", what, b);
        snprintf(w.foot, sizeof w.foot, "%s %d%s", tr("MÁX", "TOP"), int(recordNow->top * unit + .5f), a);
    } else if (optRec && demo) {
        snprintf(w.foot, sizeof w.foot, "%s", mph ? tr("MÁX 133   0-60  5,4 s", "TOP 133   0-60  5.4 s") : tr("MÁX 214   0-100  5,4 s", "TOP 214   0-100  5.4 s"));
    }
    optLook == 1 ? drawDigital(w) : optLook == 2 ? drawMinimal(w) : drawClassic(w);
}
void KEROSENE_CALL draw(void*, const KeroHudFrameV1* f) {
    __try { paint(f); }
    __except (EXCEPTION_EXECUTE_HANDLER) { broken("erro ao desenhar: nova tentativa em 5 s"); }
}

// ---- idioma: o mesmo do Kerosene (settings.ini, language=). Portugues em pt-*, ingles em todos os outros. ----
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
void resize() {
    static const float size[3][2][2] = {{{420, 300}, {420, 300}}, {{380, 202}, {380, 226}}, {{300, 134}, {300, 152}}};
    if (hud) api->hud_set_size(ctx, hud, size[optLook][optRec][0], size[optLook][optRec][1]), api->hud_redraw(ctx, hud);
}
template <bool& Opt> void KEROSENE_CALL onFlag(void*, int32_t v) { Opt = v != 0; }
void KEROSENE_CALL onRec(void*, int32_t v) { optRec = v != 0, resize(); }
void KEROSENE_CALL onTheme(void*, int32_t v) { optTheme = std::clamp(int(v), 0, 3); }
void KEROSENE_CALL onForget(void*) {
    if (!inCar || !recordNow) return api->notify(ctx, tr("Entre num veículo para zerar o recorde dele.", "Get in a vehicle to reset its record."));
    recordNow->top = recordNow->t[0] = recordNow->t[1] = 0, lastRunUntil = 0;
    api->notify(ctx, tr("Recorde deste veículo zerado.", "This vehicle's record was reset."));
}
void KEROSENE_CALL onLook(void*, int32_t v) {
    optLook = std::clamp(int(v), 0, 2), resize();
}
}  // namespace

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 3;
    snprintf(out->id, sizeof out->id, "velocimetro.vice");
    snprintf(out->name, sizeof out->name, "Velocímetro Vice / Vice Speedometer");
    snprintf(out->version, sizeof out->version, "1.4.2");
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
    optOn = optRpm = true, optDamage = optShift = optRec = optKinds = optIntro = true, optUnit = optLook = optTheme = 0, inCar = false, faults = 0, restUntil = brokenUntil = 0;
    checkLayout();
    api->log(ctx, KEROSENE_LOG_INFO, layoutOk ? "pronto, com giro e marcha" : "pronto, sem giro e marcha (outra versao do jogo)");

    readLanguage();
    clearRecords();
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
    const char* const themes[] = {"Vice", tr("Neon Azul", "Neon Blue"), tr("Clássico Branco", "Classic White"), tr("Vermelho Esportivo", "Sport Red")};
    api->item_set_saved(ctx, api->add_list(ctx, m, tr("Cores", "Colors"), tr("Cores do painel, em qualquer visual.", "Panel colors, in any style."),
                                           themes, 4, 0, onTheme, nullptr), 1);
    toggle(tr("Conta-giros e Marcha", "RPM and Gear"),
           tr("Giro do motor e marcha, em qualquer visual.", "Engine RPM and current gear, in any style."), onRpm);
    static const char* const units[] = {"km/h", "mph"};
    api->item_set_saved(ctx, api->add_list(ctx, m, tr("Unidade", "Units"), tr("Quilômetros ou milhas por hora.", "Kilometres or miles per hour."),
                                           units, 2, 0, onUnit, nullptr), 1);

    toggle(tr("Luz de Dano", "Damage Light"),
           tr("O motor acende amarelo e depois vermelho conforme o veículo apanha.", "The engine light turns yellow, then red, as the vehicle takes damage."), onFlag<optDamage>);
    toggle(tr("Luzes de Troca de Marcha", "Shift Lights"),
           tr("Acendem perto do limite do giro e piscam na hora de trocar.", "They light up near the rev limit and blink when it's time to shift."), onFlag<optShift>);
    toggle(tr("Painéis por Tipo de Veículo", "Vehicle Type Panels"),
           tr("Giro grande na moto, bússola no barco e altímetro no avião.", "Big tachometer on bikes, compass on boats, altimeter on aircraft."), onFlag<optKinds>);
    toggle(tr("Animação ao Entrar", "Startup Sweep"),
           tr("Os ponteiros sobem até o fim e voltam quando você entra.", "The needles sweep up and back when you get in."), onFlag<optIntro>);
    toggle(tr("Recordes do Veículo", "Vehicle Records"),
           tr("Velocidade máxima e melhor arrancada de cada modelo.", "Top speed and best launch for each model."), onRec);
    api->add_action(ctx, m, tr("Zerar Recorde deste Veículo", "Reset This Vehicle's Record"),
                    tr("Apaga a máxima e a arrancada do modelo em que você está.", "Clears top speed and launch time for the model you're in."), onForget, nullptr);

    KeroHudDescV1 d = {sizeof d};
    d.id = "painel", d.name = title, d.description = tr("Velocidade, giro e marcha do veículo.", "Your vehicle's speed, RPM and gear.");
    d.width = 420, d.height = 300;
    d.anchor = KEROSENE_ANCHOR_BOTTOM_RIGHT, d.x = -24, d.y = -128, d.scale = .9f;  // acima das mensagens do celular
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
