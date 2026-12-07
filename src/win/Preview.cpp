#include "core/DemonRiftLash.h"
#include "core/DemonBlackwind.h"
#include "core/DemonRiftbolt.h"
#include "core/DemonBloodseal.h"
#include "core/DemonSkyRift.h"
#include "core/DemonTwinShear.h"
#include "PartyStress.h"
#include "LegionDefenseWindow.h"
#include "Platform.h"
#include "Renderer.h"
#include "core/DemonRecall.h"
#include "core/TowerData.h"
#include "core/CarpetBombardment.h"
#include "core/FurnaceGate.h"
#include "core/SteelShatterburst.h"
#include "core/SteelWingGust.h"
#include "core/Config.h"
#include "core/DragonData.h"
#include "core/EnemyData.h"

#include <shellapi.h>
#include <shobjidl.h>

#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>

namespace dt::win {
namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using namespace Gdiplus;

enum Control {
    Open = 100, Reload, Motion, Play, Restart, Previous, Next, Loop, Speed,
    Layer, Flip, Zoom, Background, Ground, Info
};

constexpr float kWorldWidth = 1000.f;
constexpr float kWorldHeight = 500.f;
constexpr float kFloorY = 330.f;
constexpr float kStep = 1.f / 120.f;
constexpr int kToolbarHeight = 80;
constexpr int kInfoHeight = 112;

class PreviewWindow {
public:
    explicit PreviewWindow(HINSTANCE instance) : instance_(instance) {}

    int run(const fs::path& initial, int show, const fs::path& jobs = {});

private:
    static LRESULT CALLBACK dispatch(HWND hwnd, UINT message, WPARAM wp, LPARAM lp);
    LRESULT handle(UINT message, WPARAM wp, LPARAM lp);
    void createControls();
    void chooseFolder();
    bool load(const fs::path& path);
    void reset();
    void seek(float time);
    void tick();
    void command(int id, int notification);
    void paint();
    int capture(const fs::path& initial, const fs::path& jobs);
    bool saveCapture(const fs::path& file, const Enemy* enemy, AnimState state, float time, float scale, int layer,
                     bool light);
    void updateInfo();
    void setPlaying(bool playing);
    void select(int id, int index) const { SendMessageW(item(id), CB_SETCURSEL, index, 0); }
    int selected(int id) const { return static_cast<int>(SendMessageW(item(id), CB_GETCURSEL, 0, 0)); }
    bool checked(int id) const { return IsDlgButtonChecked(hwnd_, id) == BST_CHECKED; }
    HWND item(int id) const { return GetDlgItem(hwnd_, id); }

    const SkillDef* skill() const {
        const int index = selected(Motion) - kAnimStateCount;
        const auto& skills = speciesDef(species_).skills;
        return index >= 0 && static_cast<size_t>(index) < skills.size() ? &skills[index] : nullptr;
    }

    HINSTANCE instance_;
    HWND hwnd_ = nullptr;
    fs::path folder_;
    Species species_{};
    Sprites sprites_;
    Renderer renderer_;
    World world_;
    std::vector<std::string> warnings_;
    std::wstring error_;
    std::wstring details_;
    std::unique_ptr<Bitmap> buffer_;
    Vec2 target_;
    EnemyKind cleaveTargetKind_{};
    bool playing_ = false;
    float time_ = 0.f;
    float duration_ = 1.f;
    float stepFps_ = 8.f;
    float captureScale_ = 1.f;
    bool steelBasicPreview_ = false;
    bool demonBasicPreview_ = false;
    std::ofstream captureTimings_;
    int captureGateCluster_ = 0;  // 용광 개문: 1은 10기둥 중첩. 노심 과열파: 1은 용철 퇴적 검수.
    float captureAim_ = 0.f;  // Degrees above the horizontal.
    Clock::time_point lastTick_{};
};

LRESULT CALLBACK PreviewWindow::dispatch(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* preview = reinterpret_cast<PreviewWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        preview = static_cast<PreviewWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        preview->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(preview));
    }
    return preview ? preview->handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

int PreviewWindow::run(const fs::path& initial, int show, const fs::path& jobs) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = dispatch;
    wc.hInstance = instance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.lpszClassName = L"DragonTowerAnimationPreview";
    if (!RegisterClassW(&wc)) return 1;
    if (!CreateWindowW(wc.lpszClassName, L"드래곤 타워 모션 미리보기", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                       CW_USEDEFAULT, CW_USEDEFAULT, 940, 685, nullptr, nullptr, instance_, this)) return 1;

    if (!jobs.empty()) return capture(initial, jobs);

    std::error_code ec;
    const fs::path bundled = exeDirectory() / "assets" / "dragons" / "revenant";
    if (!initial.empty()) load(initial);
    else if (fs::is_regular_file(bundled / "dragon.txt", ec)) load(bundled);
    else updateInfo();

    ShowWindow(hwnd_, show);
    ACCEL key{FVIRTKEY, VK_F5, Reload};
    HACCEL shortcuts = CreateAcceleratorTableW(&key, 1);
    MSG message{};
    BOOL result;
    while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0) {
        if (shortcuts && TranslateAcceleratorW(hwnd_, shortcuts, &message)) continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (shortcuts) DestroyAcceleratorTable(shortcuts);
    return result < 0 ? 1 : static_cast<int>(message.wParam);
}

void PreviewWindow::createControls() {
    auto create = [this](const wchar_t* cls, const wchar_t* label, DWORD style, int id,
                         int x, int y, int w, int h, DWORD ex = 0) {
        HWND control = CreateWindowExW(ex, cls, label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style,
                                       x, y, w, h, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                       instance_, nullptr);
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
        return control;
    };
    auto button = [&](int id, const wchar_t* label, int x, int y, int w, DWORD style = BS_PUSHBUTTON) {
        create(L"BUTTON", label, style, id, x, y, w, 28);
    };
    auto combo = [&](int id, int x, int y, int w, std::initializer_list<const wchar_t*> labels, int initial = 0) {
        HWND control = create(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, id, x, y, w, 310);
        for (const wchar_t* label : labels) SendMessageW(control, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        select(id, initial);
    };

    button(Open, L"캐릭터 폴더 열기", 10, 10, 122);
    button(Reload, L"새로고침 (F5)", 140, 10, 115);
    combo(Motion, 265, 11, 296, {});
    button(Play, L"재생", 571, 10, 92);
    button(Restart, L"처음부터", 673, 10, 86);
    button(Loop, L"반복", 770, 10, 67, BS_AUTOCHECKBOX);
    button(Previous, L"◀ 1프레임", 10, 45, 86);
    button(Next, L"1프레임 ▶", 102, 45, 86);
    combo(Speed, 198, 46, 79, {L"0.25×", L"0.5×", L"1×", L"2×"}, 2);
    combo(Layer, 287, 46, 133, {L"본체 + 이펙트", L"본체만", L"이펙트만"});
    button(Flip, L"왼쪽 방향", 431, 45, 89, BS_AUTOCHECKBOX);
    combo(Zoom, 526, 46, 88, {L"50%", L"100%", L"150%", L"200%", L"300%"}, 1);
    combo(Background, 624, 46, 103, {L"어두운 배경", L"밝은 배경", L"체크 배경"});
    button(Ground, L"발 기준선", 738, 45, 95, BS_AUTOCHECKBOX);
    create(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, Info,
           10, 0, 450, kInfoHeight - 12, WS_EX_CLIENTEDGE);
    CheckDlgButton(hwnd_, Loop, BST_CHECKED);
    CheckDlgButton(hwnd_, Ground, BST_CHECKED);
    setPlaying(false);
    DragAcceptFiles(hwnd_, TRUE);
}

void PreviewWindow::chooseFolder() {
    IFileDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        MessageBoxW(hwnd_, L"폴더 선택 창을 열 수 없습니다. 탐색기에서 폴더를 끌어 놓을 수 있습니다.",
                    L"캐릭터 폴더 열기", MB_OK | MB_ICONWARNING);
        return;
    }
    dialog->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dialog->SetTitle(L"dragon.txt가 들어 있는 캐릭터 폴더 선택");
    if (SUCCEEDED(dialog->Show(hwnd_))) {
        IShellItem* result = nullptr;
        if (SUCCEEDED(dialog->GetResult(&result))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                load(path);
                CoTaskMemFree(path);
            }
            result->Release();
        }
    }
    dialog->Release();
}

bool PreviewWindow::load(const fs::path& path) {
    std::error_code ec;
    fs::path dir = fs::absolute(path, ec).lexically_normal();
    if (ec) dir = path;
    if (dir.filename() == L"dragon.txt") dir = dir.parent_path();
    if (dir.filename().empty() && dir.has_relative_path()) dir = dir.parent_path();
    std::ifstream file(dir / "dragon.txt", std::ios::binary);
    if (!file) {
        error_ = L"dragon.txt를 열 수 없습니다. " + dir.wstring();
        updateInfo();
        return false;
    }
    const std::string contents{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (file.bad()) {
        error_ = L"dragon.txt 읽기 실패. " + dir.wstring();
        updateInfo();
        return false;
    }

    const bool sameFolder = dir == folder_;
    const int selection = sameFolder ? selected(Motion) : 0;
    const bool resume = !sameFolder || playing_;
    const auto name = dir.filename().u8string();
    auto parsed = parseDragonText(contents, name.empty() ? "preview" : name, nullptr);
    const EnemyDef* targetArt = nullptr;
    if (parsed.def.key == "demon" || parsed.def.key == "shadow" || std::any_of(parsed.def.skills.begin(), parsed.def.skills.end(),
                    [](const SkillDef& sk) { return sk.spectralCleave || sk.furnaceBurst || sk.coreOverheat || sk.heatBladeStorm || sk.carpetBombardment || sk.furnaceGate; })) {
        loadEnemyFolders(dir.parent_path().parent_path() / "enemies");
        if (!enemyFromKey("goblin", cleaveTargetKind_)) cleaveTargetKind_ = defaultMelee();
        targetArt = &enemyDef(cleaveTargetKind_);
    }
    sprites_.loadPreviewDragon(dir, parsed.def, targetArt);
    species_ = registerOrUpdateSpecies(parsed.def);
    warnings_ = std::move(parsed.warnings);
    warnings_.insert(warnings_.end(), sprites_.warnings().begin(), sprites_.warnings().end());
    folder_ = dir;
    error_.clear();
    SendMessageW(item(Motion), CB_RESETCONTENT, 0, 0);

    constexpr const wchar_t* names[] = {L"대기", L"걷기", L"공격", L"피격", L"사망", L"비행", L"휴식"};
    for (int i = 0; i < kAnimStateCount; ++i) {
        const std::wstring label = L"모션 · " + std::wstring(names[i]) + L" (" +
                                   widen(animStateName(static_cast<AnimState>(i))) + L")";
        SendMessageW(item(Motion), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    const SpeciesDef& def = speciesDef(species_);
    for (const SkillDef& sk : def.skills) {
        const std::wstring label = L"스킬 · " + widen(sk.name);
        SendMessageW(item(Motion), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    const int count = kAnimStateCount + static_cast<int>(def.skills.size());
    select(Motion, selection >= 0 && selection < count ? selection : 0);
    reset();
    setPlaying(resume);
    updateInfo();
    return true;
}

void PreviewWindow::reset() {
    if (folder_.empty()) return;
    time_ = 0.f;
    world_ = World{};
    world_.seed(1);
    world_.setSizeScale(captureScale_);
    world_.setBounds({0.f, 0.f, kWorldWidth, kWorldHeight});
    const bool left = checked(Flip);
    const float direction = left ? -1.f : 1.f;
    const bool raised = skill() && (skill()->coreOverheat || skill()->heatBladeStorm || skill()->usesFurnaceBreath()) && captureAim_ < 0.f;
    const Vec2 origin{left ? 650.f : 350.f, kFloorY - cfg::kDragonRadius - (raised ? 92.f : 0.f)};
    const SpeciesDef& def = speciesDef(species_);
    const SkillDef* sk = skill();
    const int previewLevel = sk && sk->furnaceGate
        ? sk->unlockLevel + (captureGateCluster_ ? furnaceGate::maxPillars - furnaceGate::basePillars : 0)
        : cfg::kMaxLevel;
    world_.setupDragon(species_, previewLevel, 0.f, origin);
    DragonActor& dragon = world_.dragon();
    dragon.facing = {direction, 0.f};
    dragon.basicCd = 10000.f;
    const auto state = sk ? (skillIsPassive(sk->kind) ? AnimState::Idle : AnimState::Attack)
                          : static_cast<AnimState>(std::max(0, selected(Motion)));
    dragon.anim = state;
    dragon.flying = state == AnimState::Fly;
    dragon.moving = state == AnimState::Move;

    const Sheet custom = sk && !skillIsPassive(sk->kind) ? sprites_.skillSheet(def.key, sk->motion) : Sheet{};
    const Sheet body = custom.bmp ? custom : sprites_.sheet(def.key, state);
    const AnimDef& anim = sk && custom.bmp ? sk->motionAnim : def.anims[static_cast<int>(state)];
    stepFps_ = std::max(1.f, anim.fps);
    duration_ = std::max(1.f, body.frames / stepFps_);
    steelBasicPreview_ = !sk && def.key == "steel_dragon" && state == AnimState::Attack;
    demonBasicPreview_ = !sk && def.key == "demon" && state == AnimState::Attack;
    if (steelBasicPreview_ || demonBasicPreview_) {
        target_ = origin + Vec2{direction * (demonBasicPreview_ ? 150.f : 175.f), 0.f};
        Enemy& target = world_.spawnEnemy(demonBasicPreview_ ? cleaveTargetKind_ : defaultMelee(), 1, target_, false);
        target.facing = -direction;
        target.hp = target.maxHp = demonBasicPreview_ ? dragon.attack() * 20.f : 1e20f;
        target.stun = 10000.f;
        dragon.basicCd = 0.f;
        world_.updateCombat(0.f, CombatMode::Direct, {});
        dragon.basicCd = 10000.f;
        stepFps_ = demonBasicPreview_ ? static_cast<float>(demonRift::fps) : stepFps_;
        duration_ = demonBasicPreview_ ? demonRift::duration + .2f :
            kSteelBasicLaunch + cfg::kBasicAttackRange / cfg::kProjectileSpeed + kSteelBasicHitDuration;
        return;
    }

    if (sk && sk->demonAbyssLedger) {
        target_ = origin + Vec2{direction * 145.f, 0.f};
        Enemy& target = world_.spawnEnemy(cleaveTargetKind_, 1, target_, false);
        target.facing = -direction;
        target.stun = 10000.f;
        target.hp = target.maxHp = dragon.attack() * 20.f;
        dragon.basicCd = 0.f;
        duration_ = 3.4f;
        stepFps_ = 30.f;
        return;
    }
    if (!sk) {
        if (def.demonAura && state != AnimState::Death)
            duration_ = 8.4f;
        if (def.key == "steel_dragon" && state == AnimState::Idle && body.frames == steel::idleFrames &&
            sprites_.fxSheet(def.key, "idle_vent_body").frames == steel::ventBodyFrames &&
            sprites_.fxSheet(def.key, "idle_vent").frames == steel::ventFrames)
            duration_ = steel::idleCycleFrames / stepFps_;
        return;
    }

    // Replay one real passive dodge. Choose a deterministic replay seed, never force invulnerability or change stats.
    if(def.key=="shadow" && sk->kind==SkillKind::PassiveStat) {
        const auto attacker=[&](World& w) {
            // Hold the pose for a controlled contact; do not modify dodge probability.
            w.dragon().moveScale=0.f;
            auto& enemy=w.spawnEnemy(cleaveTargetKind_,1,origin+Vec2{direction*46.f,0.f},false);
            enemy.speed=0.f;enemy.attackCd=.10f;enemy.facing=-direction;
        };
        for(unsigned seed=1;seed<=128;++seed) {
            World probe;
            probe.seed(seed);
            probe.setBounds({0.f,0.f,kWorldWidth,kWorldHeight});
            probe.setSizeScale(captureScale_);
            probe.setupDragon(species_,previewLevel,0.f,origin);
            probe.dragon().basicCd=10000.f;
            attacker(probe);
            for(int i=0;i<170 && probe.statDodges==0;++i) probe.updateCombat(kStep,CombatMode::SkillManual,{});
            if(probe.statDodges>0) {world_.seed(seed);break;}
        }
        attacker(world_);
        stepFps_=24.f;duration_=1.6f;
        return;
    }

    const float distance = std::clamp((sk->coreOverheat ? sk->radius : sk->range) * 0.7f, 0.f, 280.f);
    const float aim = captureAim_ * kPi / 180.f;
    target_ = origin + Vec2{direction * std::cos(aim), -std::sin(aim)} * distance;
    // 고정 표적에 생존과 무행동만 설정하고 스킬 발동은 게임의 수동 입력 경로를 쓴다.
    if (sk->demonBlackwind || sk->demonBloodseal) {
        const float rx = world_.skillRadius(*sk);
        const float ry = rx * (sk->demonBloodseal ? demonBloodseal::depthRatio :
                              demonBlackwind::radiusY / demonBlackwind::radiusX);
        const float center = origin.x + direction * std::clamp(165.f * captureScale_, 125.f, 230.f);
        for (int i = 0; i < 3; ++i) {
            constexpr float dx[] = {0.f, .53f, 1.24f}, dy[] = {0.f, .33f, .08f};
            const auto kind = cleaveTargetKind_;
            const Vec2 foot{center + direction * dx[i] * rx, kFloorY + dy[i] * ry};
            auto& enemy = world_.spawnEnemy(kind, 1, {foot.x, foot.y - enemyDef(kind).radius}, false);
            enemy.hp = enemy.maxHp = dragon.attack() * 15.f;
            enemy.stun = 10000.f;
            enemy.facing = -direction;
            if (i == 0) target_ = enemy.pos;
        }
    } else if (def.key=="shadow" && (sk->motion=="eclipse_wings" || sk->motion=="backlash" || sk->motion=="moon_spike")) {
        const float lunges=sk->motion=="moon_spike"?190.f:sk->motion=="backlash"?68.f:88.f;
        const float step=sk->motion=="eclipse_wings"?72.f:sk->motion=="backlash"?35.f:43.f;
        for(int i=0;i<3;++i) {
            Vec2 pt=origin+Vec2{direction*(lunges+i*step),i==1?28.f:-12.f};
            auto& enemy=world_.spawnEnemy(cleaveTargetKind_,1,pt,false);
            enemy.stun=10000.f;enemy.hp=enemy.maxHp=dragon.attack()*15.f;enemy.facing=-direction;
        }
    } else if (sk->usesShadowEcho()) {
        for(int i=0;i<3;++i) {
            Vec2 pt=origin+Vec2{direction*(90.f+float(i)*55.f),i==2?75.f:0.f};
            auto& enemy=world_.spawnEnemy(cleaveTargetKind_,1,pt,false);
            enemy.stun=10000.f; enemy.hp=enemy.maxHp=dragon.attack()*12.f;
            enemy.facing=-direction;
        }
    } else if (sk->demonSpire) {
        // Three acquired targets plus a fourth, outside from the start. The third exits during seek().
        const float reach = sk->range * (sk->scaleWithSize ? captureScale_ : 1.f);
        constexpr float offsets[] = {.33f, .53f, .76f, 1.17f};
        constexpr float heights[] = {.09f, -.08f, -.28f, .12f};
        for (int i = 0; i < 4; ++i) {
            const auto kind = cleaveTargetKind_;
            const float dx = demonSpire::placement * captureScale_ + reach*offsets[i];
            auto& e = world_.spawnEnemy(kind, 1, {origin.x + direction*dx, kFloorY + heights[i]*reach}, false);
            e.hp = e.maxHp = dragon.attack() * 8.f;
            e.stun = 1000.f;
            e.facing = -direction;
        }
    } else if (sk->demonRiftbolt) {
        const float step = world_.skillRadius(*sk) * .47f;
        const float center = origin.x + direction * (112.f * captureScale_);
        for (int i = 0; i <= demonRiftbolt::maxHits; ++i) {
            EnemyKind kind = cleaveTargetKind_;
            constexpr const char* kinds[] = {"goblin","ogre","lich","slime","goblin","ogre","lich"};
            enemyFromKey(kinds[i],kind);
            constexpr float dy[] = {0.f, -.31f, .11f, -.29f, .19f, -.08f, .02f};
            constexpr float closeX[] = {0.f,.20f,.32f,.81f,.96f,1.33f,2.1f};
            const float dx = captureGateCluster_ ? closeX[i] : static_cast<float>(i);
            const Vec2 foot{center + direction * dx * step, kFloorY + dy[i] * step};
            auto& enemy = world_.spawnEnemy(kind, 1, {foot.x, foot.y - enemyDef(kind).radius}, false);
            enemy.hp = enemy.maxHp = dragon.attack() * 15.f;
            enemy.stun = 10000.f;
            enemy.breathSlowLeft = 2.f;  // Keep the proof targets overlapped; no combat change.
            enemy.breathMoveFactor = 0.f;
            enemy.facing = -direction;
            if (i == 0) target_ = enemy.pos;
        }
    } else if (sk->demonTwinShear) {
        const auto kind = cleaveTargetKind_;
        const Vec2 foot{origin.x + direction * 192.f * captureScale_, kFloorY};
        auto& enemy = world_.spawnEnemy(kind, 1, {foot.x, foot.y - enemyDef(kind).radius}, false);
        enemy.hp = enemy.maxHp = dragon.attack() * 20.f;
        enemy.stun = 10000.f;
        enemy.facing = -direction;
    } else if (sk->demonRedLaw) {
        const float rx = world_.skillRadius(*sk);
        const float ry = rx * abyss::depth;
        const auto kind = cleaveTargetKind_;
        const float radius = enemyDef(kind).radius;
        const Vec2 center{origin.x, kFloorY + cfg::kDragonRadius};
        const Vec2 offsets[] = {{-.66f*rx,0.f},{.65f*rx,.14f*ry},
                                {.16f*rx,-.56f*ry},{1.14f*rx,0.f}};
        for (const auto offset : offsets) {
            auto& enemy = world_.spawnEnemy(kind, 1, center + offset - Vec2{0.f,radius}, false);
            enemy.hp = enemy.maxHp = dragon.attack() * 14.f;
            enemy.stun = 10000.f;
            enemy.facing = offset.x < 0.f ? 1.f : -1.f;
        }
    } else if (sk->demonSkyRift) {
        const auto kind = cleaveTargetKind_;
        for (int i = 0; i < 3; ++i) {
            const Vec2 foot{origin.x + direction * (170.f + 50.f * static_cast<float>(i)) * captureScale_,
                            kFloorY + (i == 2 ? 48.f * captureScale_ : 0.f)};
            auto& enemy = world_.spawnEnemy(kind, 1, {foot.x, foot.y - enemyDef(kind).radius}, false);
            enemy.hp = enemy.maxHp = dragon.attack() * 20.f;
            enemy.stun = 10000.f;
            enemy.facing = -direction;
        }
    } else if (sk->demonBackdraft) {
        const float height = cfg::kDragonRadius * 3.f * captureScale_ *
            def.anims[static_cast<int>(AnimState::Attack)].renderScale;
        const Vec2 mouth = backdraft::mouth(origin, left, height, cfg::kDragonRadius);
        const Vec2 ray = backdraft::direction(left);
        constexpr float distances[] = {.43f, .79f, .73f};
        constexpr float lateral[] = {0.f, .10f, 1.81f};
        const float elevation = std::tan(captureAim_ * 0.0174532925f);
        for (int i = 0; i < 3; ++i) {
            const auto kind = cleaveTargetKind_;
            const float x = sk->range * distances[i];
            const float level = origin.y + cfg::kDragonRadius - enemyDef(kind).radius * captureScale_;
            const Vec2 pos{mouth.x + ray.x*x, level - elevation*x + lateral[i]*world_.skillRadius(*sk)};
            auto& enemy = world_.spawnEnemy(kind, 1, pos, false);
            enemy.hp = enemy.maxHp = dragon.attack() * 30.f;
            enemy.stun = 10000.f;
            enemy.facing = -direction;
        }
    } else if (sk->demonRecall) {
        const float travel = demonRecall::travelRange(sk->range, dragon.level, sk->unlockLevel,
                                                      sk->scaleWithSize ? captureScale_ : 1.f);
        auto& marker = world_.spawnEnemy(cleaveTargetKind_, 1,
            origin + Vec2{direction * (travel + 53.f), 57.f}, false);
        marker.stun = 10000.f;
        marker.hp = marker.maxHp = dragon.attack() * 20.f;
        marker.facing = -direction;
    } else if (sk->steelReforge) {
        dragon.hp = dragon.stats.maxHp*.5f;
        dragon.basicCd = 1.10f;
        auto& target = world_.spawnEnemy(cleaveTargetKind_,1,origin+Vec2{direction*159.f,0.f},false);
        target.stun=10000.f; target.hp=target.maxHp=dragon.attack()*100.f;
        target.facing=-direction;
    } else if (sk->steelWingGust) {
        world_.setBounds({-450.f, 0.f, kWorldWidth+900.f, kWorldHeight});
        constexpr float distances[]{143.f,266.f,381.f,530.f};
        for(float dist:distances) {
            auto& e=world_.spawnEnemy(cleaveTargetKind_,1,{origin.x+direction*dist*captureScale_,origin.y},false);
            e.hp=e.maxHp=dragon.attack()*5.f;e.stun=10000.f;e.def=0.f;e.facing=-direction;
        }
    } else if (sk->steelShatterburst) {
        world_.setBounds({-450.f, 0.f, kWorldWidth+900.f, kWorldHeight});
        const auto kind = cleaveTargetKind_;
        constexpr float distances[]{205.f, 348.f, 504.f, 674.f};
        const float h = cfg::kDragonRadius * 3.f * captureScale_ *
            def.anims[static_cast<int>(AnimState::Attack)].renderScale;
        const auto mouth = steelShatter::mouth(origin, direction, h, cfg::kDragonRadius);
        for (float dist : distances) {
            auto& e = world_.spawnEnemy(kind, 1, {origin.x + direction * dist * captureScale_, mouth.y}, false);
            e.hp = e.maxHp = dragon.attack() * 14.f;
            e.stun = 10000.f;
            e.facing = -direction;
        }
    } else if (sk->emberSweep) {
        constexpr float xs[]{124.f,250.f,390.f,493.f};
        const auto kind=cleaveTargetKind_;
        for (int i=0;i<4;++i) {
            const Vec2 foot{origin.x+direction*xs[i]*captureScale_,kFloorY};
            auto& enemy=world_.spawnEnemy(kind,1,{foot.x,foot.y-enemyDef(kind).radius},false);
            enemy.hp=enemy.maxHp=dragon.attack()*16.f;
            enemy.stun=10000.f;
            enemy.facing=-direction;
        }
    } else if (sk->furnaceGate) {
        // 실제 게임처럼 적의 발밑에 세 기둥을 세운다. 화면에는 세 위치가 모두 들어온다.
        const bool stress = captureGateCluster_ && captureTimings_.is_open();
        const int count = stress ? furnaceGate::maxPillars : furnaceGate::variants;
        for (int i = 0; i < count; ++i) {
            const EnemyKind kind = cleaveTargetKind_;
            const float offset = stress ? 90.f + 60.f*i :
                captureGateCluster_ ? (i == 2 ? 375.f : 175.f) : 100.f + 145.f * i;
            const Vec2 foot{origin.x + direction * offset, kFloorY - (stress ? 48.f*(i%4) : 0.f)};
            Enemy& enemy = world_.spawnEnemy(kind, 1, {foot.x, foot.y - enemyDef(kind).radius}, false);
            enemy.hp = enemy.maxHp = 1e20f;
            enemy.stun = 10000.f;
            enemy.facing = -direction;
            if (i == 0) target_ = enemy.pos;
            if (i == 1 && !captureGateCluster_) {
                // 예고 중 뛰는 적을 따라가는 모습도 미리보기에서 확인한다.
                enemy.stun = 0.f;
                enemy.speed = 0.f;
                enemy.attackCd = 10000.f;
                enemy.castTotal = enemy.castTimer = enemy.lungeDash = .54f;
                enemy.lungeFrom = enemy.pos;
                enemy.lungeTo = enemy.pos + Vec2{direction * 40.f, -85.f};
            }
        }
    } else if (!sk->soulfire) {
        if (sk->spectralCleave) {
            target_.x = origin.x + direction * std::clamp(sk->range * 0.55f * captureScale_, 58.f, 290.f);
            target_.y = kFloorY - enemyDef(cleaveTargetKind_).radius;
        }
        if (sk->boneShot) {
            const float height = cfg::kDragonRadius * 3.f * captureScale_ * kAwakenedBodyScale;
            const Vec2 launch = origin + Vec2{direction * kBoneShotLaunchX * height,
                cfg::kDragonRadius - kBoneShotLaunchY * height};
            const Vec2 ray{direction * std::cos(aim), -std::sin(aim)};
            target_ = launch + ray * 100.f;
            Enemy& second = world_.spawnEnemy(defaultMelee(), 1, launch + ray * 220.f, true);
            second.hp = second.maxHp = 1e20f;
            second.stun = 10000.f;
            second.facing = -direction;
        }
        if (sk->furnaceBurst || sk->carpetBombardment) target_.y = kFloorY - enemyDef(cleaveTargetKind_).radius - distance * std::sin(aim);
        const EnemyKind kind = (sk->spectralCleave || sk->furnaceBurst || sk->coreOverheat || sk->heatBladeStorm || sk->carpetBombardment) ? cleaveTargetKind_ : defaultMelee();
        Enemy& target = world_.spawnEnemy(def.key=="shadow"?cleaveTargetKind_:kind, 1, target_, def.key!="shadow" && !sk->spectralCleave && !sk->coreOverheat && !sk->carpetBombardment);
        if (sk->spectralCleave || sk->boneShot || sk->furnaceBurst || sk->coreOverheat || sk->heatBladeStorm || sk->carpetBombardment) target.facing = -direction;
        else if(def.key!="shadow") target.radius = 8.f;
        target.hp = target.maxHp = 1e20f;
        target.stun = 10000.f;
        if (sk->coreOverheat && def.moltenDeposit && captureGateCluster_) {
            target.pos = {origin.x + direction * 65.f, kFloorY - target.radius};
            target.maxHp = target.hp = dragon.attack() * 15.f;
            for (int i = 0; i < 2; ++i) {
                const float dx = 166.f + 98.f * i;
                const float dy = i == 0 ? -52.f : 31.f;
                Enemy& extra = world_.spawnEnemy(kind, 1, {origin.x + direction * dx,
                    kFloorY + dy - enemyDef(kind).radius}, false);
                extra.hp = extra.maxHp = dragon.attack() * 15.f;
                extra.stun = 10000.f;
                extra.facing = -direction;
                // Capture-only coexistence check; this does not apply curse in gameplay.
                if (i == 0) {
                    extra.curseStacks = 3;
                    extra.curseRemaining = kCurseDuration;
                }
            }
        }
    }
    if (sk->kind == SkillKind::PassiveOnKill) {
        world_.addSkillFx(*sk, FxType::Heal, target_, origin, 44.f, 0.5f, def.color);
    } else if (!skillIsPassive(sk->kind)) {
        dragon.anim = AnimState::Idle;
        if (sk->demonRedLaw) {
            dragon.abyssLedger.marks = abyss::cap;
            dragon.abyssLedger.runeAge.fill(2.f);
        }
        if (sk->ultimateUsesSouls) dragon.souls = kUltimateSoulCost;
        PlayerInput input{};
        // 궁극기는 장착 칸에 들어가지 않는다 — 게임과 같이 키 5 입력으로 쏜다.
        if (sk->ultimate) {
            world_.setSlots({-1, -1, -1, -1});
            input.ultimate = true;
        } else {
            int extra=-1;
            if (sk->steelReforge) {
                const auto it=std::find_if(def.skills.begin(),def.skills.end(),[](const SkillDef& x){return x.steelWingGust;});
                if (it!=def.skills.end()) extra=static_cast<int>(it-def.skills.begin());
            }
            world_.setSlots({selected(Motion) - kAnimStateCount,extra,-1,-1});
            input.skill[0] = true;
        }
        world_.updateCombat(0.f, CombatMode::Direct, input);
        // Capture-only palette check: optional cluster flag, with the job's angle supplying the rank.
        if (captureGateCluster_ && sk->steelReforge && dragon.reforge) {
            dragon.reforge->heat=std::clamp(static_cast<int>(std::lround(captureAim_)),0,steelReforge::maxHeat);
            dragon.basicCd=10000.f;
        }
        // A/B capture can isolate the approved FX from the pre-existing molten passive.
        if (sk->emberSweep && captureGateCluster_) world_.dragon().emberMolten.reset();
        if (sk->demonTwinShear && !world_.twinShears().empty()) {
            const auto center = world_.twinShears().front().center;
            const float span = world_.skillRadius(*sk);
            const auto kind = cleaveTargetKind_;
            for (int i = 0; i < 3; ++i) {
                const float n = static_cast<float>(i);
                const Vec2 foot{center.x + span * (i == 2 ? .20f : -.74f + n * 1.48f),
                                center.y + (i == 2 ? .58f : .10f * n) * span};
                auto& dummy = world_.spawnEnemy(kind, 1, {foot.x, foot.y - enemyDef(kind).radius}, false);
                dummy.hp = dummy.maxHp = dragon.attack() * 20.f;
                dummy.stun = 10000.f;
                dummy.facing = -direction;
            }
        }
        dragon.invuln = 0.f;
    }

    duration_ = std::max(1.f, dragon.animHold);
    if (dragon.skillCast && dragon.skillCast->soulfireCastId)
        duration_ = std::max(duration_, dragon.skillCast->fxTime + kSoulfireBreathDuration + sk->duration);
    if (dragon.skillCast && sk->boneShot) {
        // 각성 발사 뒤 기본 공격도 한 번 비교할 수 있게 한다.
        constexpr float basicStart = 1.15f;
        dragon.basicCd = basicStart;
        duration_ = std::max(duration_, basicStart + dragon.skillCast->hitTime +
                             kWorldWidth / kAwakenedBasicBoneShotSpeed + kBoneShotImpactDuration);
    }
    if (dragon.skillCast && sk->spectralCleave)
        duration_ = std::max(duration_, dragon.skillCast->hitTime + kCleaveFlight + std::max(kCleaveTail, kCleaveImpactDuration));
    if (const auto& procession = dragon.procession; procession)
        duration_ = ProcessionCast::maxDuration(*sk, procession->flightLimit);
    const auto& breath = dragon.breath;
    const bool layered = breath && sprites_.breathBody(def, *sk).bmp;
    if (breath && sk->usesFurnaceBreath()) duration_ = breath->length();
    if (breath && layered) {
        duration_ = breath->length();
        if (!sk->usesUmbralBreath()) duration_ += 4.f / std::max(1.f, anim.fps);
    }
    for (const Fx& effect : world_.fx()) duration_ = std::max(duration_, effect.duration - effect.t);
    for (const DotZone& zone : world_.dots()) duration_ = std::max(duration_, zone.duration);
    if (sk->demonSkyRift) duration_ = std::max(duration_, sk->duration);
    if(sk->usesShadowEcho()) duration_=shadowEcho::duration+.18f;
    if (def.key=="shadow" && sk->motion=="eclipse_wings") duration_=1.40f;
    if (sk->demonRiftbolt) duration_ = demonRiftbolt::duration + .18f;
    if (sk->demonRecall) duration_ = captureGateCluster_ ? demonRecall::finish+sk->duration+.3f :
                                                        3.15f+demonRecall::finish+.7f;
    if (sk->demonTwinShear) duration_ = demonTwinShear::duration;
    if (sk->demonSpire) duration_ = demonSpire::maxLifetime;
    if (sk->demonRedLaw) duration_ = abyss::duration;
    for (const Projectile& projectile : world_.projectiles()) {
        const float impact = sk->fxImpact.empty() ? 0.2f : sk->fxDelay +
            (sk->fxWindup > 0.f ? sk->fxWindup : cfg::kFxWindup) +
            (sk->fxHold > 0.f ? sk->fxHold : cfg::kFxHold) +
            (sk->fxTail > 0.f ? sk->fxTail : cfg::kFxTail);
        duration_ = std::max(duration_, distance / projectile.speed + impact);
    }
    if (sk->furnaceBurst)
        duration_ = std::max(duration_, kSteelBasicLaunch + sk->range / (cfg::kProjectileSpeed * 1.1f) + sk->duration);
    if (sk->coreOverheat) duration_ = std::max(duration_, kCoreOverheatWindup + sk->duration);
    if (sk->coreOverheat && def.moltenDeposit && captureGateCluster_)
        duration_ = std::max(duration_, kCoreOverheatWindup + kMoltenLifetime + kMoltenLinger);
    if (sk->heatBladeStorm) duration_ = 4.15f;
    if (sk->carpetBombardment) duration_ = carpet::flightEnd;
    if (sk->emberSweep) duration_=emberSweep::life;
    if (sk->steelWingGust) duration_=4.55f;
    if (sk->steelReforge) duration_=sk->duration+steelReforge::cooling;
    if (sk->steelShatterburst) duration_ = steelShatter::launch + sk->range / steelShatter::speed + steelShatter::fxLife;
    if (sk->furnaceGate) duration_ = furnaceGate::seconds(furnaceGate::frameCount);
    duration_ += 0.15f;
    if (selected(Layer) == 2 || !body.bmp || skillIsPassive(sk->kind)) stepFps_ = std::max(1.f, sk->fxAnim.fps);
    if (layered) stepFps_ = 1.f / BreathCast::frameSeconds;
    if (sk->usesFurnaceBreath()) stepFps_ = 25.f;
    if (sk->demonBackdraft) stepFps_ = backdraft::fps;
    if (sk->furnaceGate) stepFps_ = furnaceGate::fps;
    if(sk->usesShadowEcho())stepFps_=25.f;
    if (sk->demonBlackwind || sk->demonRiftbolt) stepFps_ = demonBlackwind::fps;
    if (sk->demonSpire) stepFps_ = 30.f;
    if (sk->steelReforge) stepFps_ = steelReforge::fps;
}

void PreviewWindow::seek(float time) {
    if (folder_.empty()) return;
    if (time < time_) reset();
    time = std::clamp(time, 0.f, duration_);
    if (!skill() && !steelBasicPreview_ && !demonBasicPreview_) {
        world_.dragon().animTime = time;
    } else {
        for (float remaining = time - time_; remaining > 0.f; remaining -= kStep) {
            const float dt = std::min(kStep, remaining);
            if (skill() && skill()->demonRecall) {
                const float stepTime = time - remaining;
                PlayerInput input;
                // Native manual input enters the outward gate on reset, then returns once at 3.15s.
                if (!captureGateCluster_ && stepTime < 3.15f && stepTime + dt >= 3.15f) input.skill[0] = true;
                world_.updateFx(dt);
                world_.updateCombat(dt, CombatMode::Direct, input);
                continue;
            }
            if (skill() && skill()->demonSpire && world_.enemies().size() == 4) {
                const float end = time - remaining + dt, start = end - dt;
                const float move = std::max(0.f, std::min(end, 1.35f) - std::max(start, .82f));
                const float reach = skill()->range * (skill()->scaleWithSize ? captureScale_ : 1.f);
                world_.enemiesMutable()[2].pos.x += (checked(Flip) ? -1.f : 1.f) * move * reach * .87f;
            }
            if (skill() && skill()->demonSkyRift && !world_.enemies().empty()) {
                if (!world_.skyRifts().empty()) {
                    const float t = world_.skyRifts().front().elapsed;
                    const auto travel = [&](float begin, float end) {
                        return std::max(0.f,std::min(t+dt,end)-std::max(t,begin));
                    };
                    // QA starts a chase, stops, then abruptly reverses the dummy.
                    // Only the dummy is scripted: the camera follows real world steering.
                    auto& target=world_.enemiesMutable().front();
                    const float dir=checked(Flip) ? -1.f : 1.f;
                    const float dx=205.f*travel(.46f,1.46f)-195.f*travel(1.60f,2.60f);
                    target.pos.x+=dir*dx*captureScale_;
                    if (std::fabs(dx)>.001f) target.facing=dx>0.f ? dir : -dir;
                }
            }
            if (steelBasicPreview_ || demonBasicPreview_ || (skill() && (skill()->furnaceBurst || skill()->coreOverheat ||
                                                    skill()->heatBladeStorm || skill()->carpetBombardment ||
                                                    skill()->furnaceGate || skill()->emberSweep || skill()->steelShatterburst || skill()->steelWingGust || skill()->steelReforge))) {
                PlayerInput input;
                const float stepTime = time - remaining;
                if (!captureGateCluster_ && skill() && skill()->steelReforge && stepTime>=2.27f && stepTime<2.29f)
                    input.skill[1]=true;
                if (captureGateCluster_ && skill() && skill()->coreOverheat &&
                    speciesDef(species_).moltenDeposit && stepTime > .52f && stepTime < 1.28f)
                    input.moveX = checked(Flip) ? 1.f : -1.f;
                if (captureGateCluster_ && skill() && skill()->coreOverheat &&
                    speciesDef(species_).moltenDeposit && stepTime >= 1.35f && stepTime < 1.70f &&
                    !world_.enemies().empty()) {
                    // One capture dummy deliberately exits; the other two keep contact.
                    world_.enemiesMutable().front().pos.x += (checked(Flip) ? -1.f : 1.f) * 320.f * dt;
                }
                if (const auto& cast = world_.dragon().carpetCast;
                    cast && cast->time > carpet::lastDrop + .3f && cast->time < carpet::lastDrop + 1.f)
                    input.moveX = -cast->direction;
                world_.updateCombat(dt, CombatMode::Direct, input);
                if (captureGateCluster_ && skill() && skill()->steelWingGust)
                    world_.dragon().moltenPools.clear(); // capture-only isolation of the burn silhouette
                world_.updateFx(dt);
            } else {
                world_.updateFx(dt);
                const bool shadowPassive=skill() && skill()->kind==SkillKind::PassiveStat &&
                    speciesDef(species_).key=="shadow";
                world_.updateCombat(dt,shadowPassive?CombatMode::SkillManual:CombatMode::Direct,{});
            }
        }
    }
    time_ = time;
    updateInfo();
}

void PreviewWindow::setPlaying(bool playing) {
    playing_ = playing && !folder_.empty();
    SetWindowTextW(item(Play), playing_ ? L"일시정지" : L"재생");
    lastTick_ = Clock::now();
}

void PreviewWindow::tick() {
    if (!playing_) return;
    const auto now = Clock::now();
    constexpr float speed[] = {0.25f, 0.5f, 1.f, 2.f};
    const float dt = std::min(0.1f, std::chrono::duration<float>(now - lastTick_).count());
    lastTick_ = now;
    float next = time_ + dt * speed[std::clamp(selected(Speed), 0, 3)];
    if (next >= duration_) {
        if (checked(Loop)) {
            next = std::fmod(next, duration_);
            reset();
        } else {
            next = duration_;
            setPlaying(false);
        }
    }
    seek(next);
}

void PreviewWindow::command(int id, int notification) {
    if (id == Open && notification == BN_CLICKED) {
        chooseFolder();
        return;
    }
    if (folder_.empty()) return;
    if (id == Reload && (notification == BN_CLICKED || notification == 1)) load(folder_);
    if (id == Motion && notification == CBN_SELCHANGE) reset();
    if (id == Layer && notification == CBN_SELCHANGE) {
        const float time = time_;
        reset();
        seek(time);
        return;
    }
    if (id == Flip && notification == BN_CLICKED) {
        const float time = time_;
        reset();
        seek(time);
        return;
    }
    if (id == Restart && notification == BN_CLICKED) {
        reset();
        setPlaying(true);
    }
    if (id == Play && notification == BN_CLICKED) {
        if (time_ >= duration_) reset();
        setPlaying(!playing_);
    }
    if ((id == Previous || id == Next) && notification == BN_CLICKED) {
        setPlaying(false);
        const float current = time_ * stepFps_;
        const float frame = id == Next ? std::floor(current + 0.001f) + 1.f
                                       : std::ceil(current - 0.001f) - 1.f;
        seek(frame <= 0.f ? 0.f : (frame + 0.0001f) / stepFps_);
        return;
    }
    updateInfo();
}

void PreviewWindow::updateInfo() {
    InvalidateRect(hwnd_, nullptr, FALSE);
    std::wostringstream out;
    if (!error_.empty()) out << error_ << L"\r\n";
    if (folder_.empty()) {
        out << L"dragon.txt가 있는 폴더를 선택하거나 이 창에 끌어 놓으세요.";
    } else {
        const SpeciesDef& def = speciesDef(species_);
        const SkillDef* sk = skill();
        const auto state = sk ? (skillIsPassive(sk->kind) ? AnimState::Idle : AnimState::Attack)
                              : static_cast<AnimState>(std::max(0, selected(Motion)));
        AnimState resolved = state;
        const Sheet custom = sk && !skillIsPassive(sk->kind) ? sprites_.skillSheet(def.key, sk->motion) : Sheet{};
        const Sheet body = custom.bmp ? custom : sprites_.sheet(def.key, state, &resolved);
        const AnimDef& anim = sk && custom.bmp ? sk->motionAnim : def.anims[static_cast<int>(state)];
        const auto& dragon = world_.dragon();
        const bool layered = sk && sprites_.breathBody(def, *sk).bmp;
        out << widen(def.name) << L"   |   " << std::fixed << std::setprecision(2) << time_ << L" / "
            << duration_ << L"초   |   " << folder_.wstring() << L"\r\n본체  ";
        if (body.bmp) {
            out << (sk && custom.bmp ? L"skill_" + widen(sk->motion) : widen(animStateName(resolved))) << L".png"
                << L"  ·  " << body.frames << L"프레임  ·  " << anim.fps << L" FPS";
            if (!sk && state == AnimState::Idle && def.key == "steel_dragon" &&
                duration_ == steel::idleCycleFrames / stepFps_) {
                const int frame = animFrame(dragon.animTime, anim.fps, steel::idleCycleFrames, true);
                out << L"  ·  V5 대기·배기 순서 " << frame + 1 << L"/" << steel::idleCycleFrames;
            } else if (dragon.anim == state || (layered && dragon.breath)) {
                const int frame = layered && dragon.breath ? dragon.breath->bodyFrame(*sk)
                                                           : animFrame(dragon.animTime, anim.fps, body.frames, anim.loop);
                out << L"  ·  현재 " << frame + 1
                    << L"/" << body.frames;
            } else {
                out << L"  ·  시전 모션 종료";
            }
        } else {
            out << (sprites_.get("dragon_" + def.key) ? L"dragon.png (정지 이미지)" : L"기본 도형");
        }
        if (resolved != state || (sk && !skillIsPassive(sk->kind) && !sk->motion.empty() && !custom.bmp))
            out << L"  ·  대체 표시";
        if (sk && !layered && !skillIsPassive(sk->kind) && body.bmp) {
            const float hold = sk->kind == SkillKind::Procession ? ProcessionCast::maxDuration(*sk, sk->processionLifetime) :
                sk->motion.empty() ? cfg::kAnimAttackHold
                                                  : std::max(cfg::kSkillMotionHold, cfg::kAnimAttackHold);
            if (anim.fps > 0.f && (body.frames - 1) / anim.fps >= hold)
                out << L"\r\n주의  모션 유지 시간 " << hold << L"초 안에 마지막 프레임까지 재생되지 않습니다.";
        }
        if (sk) {
            if (layered) {
                out << L"\r\n이펙트  " << widen(sk->layeredBreath) << L"  ·  START 4 / LOOP 8 / END 4";
            } else {
                for (const std::string* key : {&sk->fx, &sk->fxImpact}) {
                    if (key->empty()) continue;
                    const Sheet effect = sprites_.fxSheet(def.key, *key);
                    out << L"\r\n이펙트  fx_" << widen(*key) << L".png";
                    if (effect.bmp)
                        out << L"  ·  " << effect.frames << L"프레임  ·  " << sk->fxPlaybackFps(*key) << L" FPS";
                    else out << L"  ·  시트를 읽을 수 없어 기본 효과 사용";
                }
                if (sk->kind == SkillKind::Procession)
                    out << L"\r\n전용 이펙트 7층 · 유도 군세 " << sk->processionShots << L"회";
                else if (sk->kind == SkillKind::Zone && sk->soulfire)
                    out << L"\r\n분사·충돌 20 FPS · 독립 불꽃 " << kSoulfireFlameCount << L"개 · 3개 렌더링 패스";
                else if (sk->fx.empty() && !skillIsPassive(sk->kind))
                    out << L"\r\n이펙트  기본 도형";
            }
            if (sk->kind == SkillKind::PassiveOnKill) out << L"\r\n처치가 일어난 위치에 회복 효과를 바로 표시합니다.";
            if (sk->kind == SkillKind::PassiveStat) out << L"\r\n상시 적용 스킬에는 발동 연출이 없습니다.";
            if (!skillIsPassive(sk->kind) && time_ == 0.f && dragon.anim != AnimState::Attack)
                out << L"\r\n스킬이 발동하지 않았습니다. 사거리와 해제 레벨을 확인하세요.";
        }
        for (const auto& warning : warnings_) out << L"\r\n주의  " << widen(warning);
    }
    const std::wstring next = out.str();
    if (next == details_) return;
    const LRESULT line = SendMessageW(item(Info), EM_GETFIRSTVISIBLELINE, 0, 0);
    SetWindowTextW(item(Info), next.c_str());
    SendMessageW(item(Info), EM_LINESCROLL, 0, line);
    details_ = next;
}

bool PreviewWindow::saveCapture(const fs::path& file, const Enemy* enemy, AnimState state, float time, float scale,
                                int layer, bool light) {
    const bool benchmark = captureTimings_.is_open();
    const int width = benchmark ? 1920 : 900;
    const int height = benchmark ? 1080 : 500;
    double renderUs = 0.0;
    const bool shearCapture=!enemy && skill() && (skill()->demonTwinShear || skill()->demonRedLaw || skill()->demonSkyRift);
    std::vector<uint32_t> pixels(shearCapture?static_cast<size_t>(width)*height:0);
    std::unique_ptr<Bitmap> buffer;
    if(shearCapture) buffer=std::make_unique<Bitmap>(width,height,width*4,PixelFormat32bppPARGB,
        reinterpret_cast<BYTE*>(pixels.data()));
    else buffer=std::make_unique<Bitmap>(width,height,PixelFormat32bppPARGB);
    auto& bitmap=*buffer;
    {
        Graphics canvas(&bitmap);
        canvas.Clear(light ? Color(229, 232, 237) : Color(26, 30, 39));
        canvas.SetSmoothingMode(SmoothingModeAntiAlias);
        canvas.SetInterpolationMode(InterpolationModeHighQualityBilinear);
        // At large character sizes, effects can extend well beyond the body and below the floor.
        // Keep the framing fixed across directions, layers and frames at each size.
        const float extraRoom = std::clamp((scale - 1.f) / 2.f, 0.f, 1.f);
        const SkillDef* sk = enemy ? nullptr : skill();
        const bool longBreath = sk && (sk->layeredBreath == "bonestorm" || sk->furnaceGate || sk->demonBlackwind || sk->demonRiftbolt || sk->demonBloodseal || sk->usesFurnaceBreath());
        const bool breathParity = sk && (sk->demonBackdraft || sk->usesFurnaceBreath());
        const float camera = breathParity ? .48f / std::max(1.f, scale) :
            sk && (sk->steelShatterburst || sk->steelWingGust) ? .82f / std::max(1.f, scale) :
            sk && (sk->demonRedLaw || sk->motion=="eclipse_wings") ? .63f / std::max(1.f, scale) :
            sk && (sk->demonSkyRift || sk->demonTwinShear) ? .90f / std::max(1.f, scale) :
            sk && (sk->furnaceGate || sk->demonBlackwind || sk->demonRiftbolt || sk->demonBloodseal || sk->demonSpire) ? .94f / std::max(1.f, scale)
            : longBreath ? .48f / std::max(1.f, scale)
            : (.85f - .20f * extraRoom) / std::max(1.f, scale * .50f);
        canvas.TranslateTransform(width * 0.5f, height * (sk && sk->demonSkyRift ? .72f :
                                  (longBreath || breathParity) ? .5f : .65f - .10f * extraRoom));
        if (!benchmark) canvas.ScaleTransform(camera, camera);
        const float breathRoom = sk && (sk->steelShatterburst || sk->steelWingGust) ? (checked(Flip) ? -160.f : 160.f) * scale :
            sk && (sk->demonBackdraft || sk->demonRiftbolt)
            ? (checked(Flip) ? -155.f : 155.f) * (sk->demonRiftbolt ? .72f : 1.f) : 0.f;
        canvas.TranslateTransform(-kWorldWidth * 0.5f - breathRoom, -kFloorY);
        const auto started = Clock::now();
        if (enemy) renderer_.drawEnemyPreview(canvas, *enemy, sprites_, state, time, scale);
        else renderer_.drawAnimationPreview(canvas, world_, sprites_, time, layer != 2, layer != 1, scale,
            steelBasicPreview_ || demonBasicPreview_ || (sk && (sk->usesShadowEcho() || sk->motion=="eclipse_wings" || sk->motion=="moon_spike" || sk->motion=="backlash" || sk->motion=="smoke_trap" || sk->motion=="three_umbrae" || speciesDef(species_).key=="shadow" || sk->demonSpire || sk->spectralCleave || sk->boneShot || sk->furnaceBurst ||
                sk->coreOverheat || sk->heatBladeStorm || sk->carpetBombardment || sk->furnaceGate || sk->emberSweep || sk->steelShatterburst || sk->steelWingGust || sk->steelReforge || sk->demonBlackwind || sk->demonRiftbolt || sk->demonBloodseal || sk->demonSkyRift || sk->demonTwinShear || sk->demonBackdraft || sk->demonRecall || sk->demonRedLaw || sk->demonAbyssLedger || sk->usesFurnaceBreath())),
            captureGateCluster_ && sk && sk->coreOverheat && speciesDef(species_).moltenDeposit,
            sk && sk->demonAbyssLedger,{shearCapture?pixels.data():nullptr,width,height});
        if (benchmark) {
            canvas.Flush(FlushIntentionSync);
            renderUs = std::chrono::duration<double, std::micro>(Clock::now()-started).count();
        }
    }
    if (benchmark) {
        captureTimings_ << file.filename().string() << ',' << time << ',' << scale << ',' << renderUs << '\n';
        return captureTimings_.good();
    }
    CLSID png{};
    if (FAILED(CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png))) return false;
    return bitmap.Save(file.c_str(), &png, nullptr) == Ok;
}

int PreviewWindow::capture(const fs::path& initial, const fs::path& jobs) {
    if (!renderer_.init()) return 3;
    std::ifstream requests(jobs);
    if (!requests) return 2;
    wchar_t benchFlag[4]{};
    if (GetEnvironmentVariableW(L"DRAGON_PREVIEW_BENCH", benchFlag, 4) == 1 && benchFlag[0] == L'1') {
        fs::path log = jobs;
        log += ".csv";
        captureTimings_.open(log, std::ios::trunc);
        if (!captureTimings_) return 2;
        captureTimings_ << "file,time,scale,render_us\n";
    }
    Enemy previewEnemy;
    std::error_code ec;
    const bool isEnemy = fs::is_regular_file(initial / "enemy.txt", ec);
    if (isEnemy) {
        std::ifstream source(initial / "enemy.txt", std::ios::binary);
        if (!source) return 2;
        const std::string contents{std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>()};
        const std::string key = initial.filename().u8string();
        EnemyKind original{};
        const EnemyDef* base = enemyFromKey(key, original) ? &enemyDef(original) : nullptr;
        auto parsed = parseEnemyText(contents, key, base);
        const auto& def = parsed.def;
        previewEnemy.kind = registerOrUpdateEnemy(def);
        previewEnemy.radius = def.radius;
        previewEnemy.pos = {500.f, kFloorY - def.radius};
        const fs::path art = def.artFrom.empty() ? initial : initial.parent_path() / def.artFrom;
        sprites_.loadPreviewEnemy(art, def);
    } else if (!load(initial)) {
        return 2;
    }

    std::string line;
    while (std::getline(requests, line)) {
        std::istringstream job(line);
        if ((job >> std::ws).eof()) continue;
        std::string name;
        int selectedItem, layer;
        float time, scale;
        char direction;
        if (!(job >> name >> selectedItem >> time >> direction >> scale >> layer)) return 2;
        // Optional angle and backdrop keep the original six-field job format valid.
        float aim = 0.f;
        char backdrop = 'D';
        int gateCluster = 0;
        if (!(job >> std::ws).eof()) {
            if (!(job >> aim >> backdrop)) return 2;
            if (!(job >> std::ws).eof() &&
                (!(job >> gateCluster) || (gateCluster != 0 && gateCluster != 1) || !(job >> std::ws).eof())) return 2;
        }
        if (name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") !=
                std::string::npos || fs::path(name).extension() != ".png" ||
            (direction != 'L' && direction != 'R') || !std::isfinite(time) || time < 0.f || time > 60.f ||
            !std::isfinite(scale) || scale < cfg::kCharScaleMin || scale > cfg::kCharScaleMax ||
            selectedItem < 0 || layer < 0 || layer > 2 || !std::isfinite(aim) || std::fabs(aim) > 89.f ||
            (backdrop != 'D' && backdrop != 'L')) return 2;
        const bool light = backdrop == 'L';
        const auto output = jobs.parent_path() / name;
        if (isEnemy) {
            if (selectedItem >= kAnimStateCount) return 2;
            previewEnemy.facing = direction == 'L' ? -1.f : 1.f;
            const auto state = static_cast<AnimState>(selectedItem);
            previewEnemy.hitFlash = state == AnimState::Hit ? 1.f : 0.f;
            previewEnemy.castTimer = state == AnimState::Attack ? 1.f : 0.f;
            previewEnemy.stun = state == AnimState::Idle ? 1.f : 0.f;
            if (!saveCapture(output, &previewEnemy, state, time, scale, layer, light)) return 3;
        } else {
            if (selectedItem >= SendMessageW(item(Motion), CB_GETCOUNT, 0, 0)) return 2;
            captureScale_ = scale;
            captureAim_ = aim;
            captureGateCluster_ = gateCluster;
            select(Motion, selectedItem);
            CheckDlgButton(hwnd_, Flip, direction == 'L' ? BST_CHECKED : BST_UNCHECKED);
            reset();
            seek(time);
            if(skill() && skill()->kind==SkillKind::PassiveStat && speciesDef(species_).key=="shadow" &&
                time_>=1.53f && world_.statDodges<1) return 4;
            // Seed chosen mark counts only for the opt-in visual review capture.
            if (skill() && skill()->demonAbyssLedger && captureGateCluster_) {
                auto& ledger = world_.dragon().abyssLedger;
                ledger.marks = std::clamp(static_cast<int>(time / .48f) + 1, 1, abyss::cap);
                for (int k = 0; k < ledger.marks; ++k)
                    ledger.runeAge[static_cast<std::size_t>(k)] = std::clamp(time - .48f*k, 0.f, 2.f);
            }
            // Heat alignment review: for this skill the optional capture angle selects a moving pose.
            if (skill() && (skill()->coreOverheat || skill()->heatBladeStorm || skill()->usesFurnaceBreath()) && aim != 0.f) {
                auto& actor = world_.dragon();
                actor.anim = aim < 0.f ? AnimState::Fly : AnimState::Move;
                actor.flying = aim < 0.f;
                actor.animTime = time_;
            }
            if (!saveCapture(output, nullptr, AnimState::Idle, time_, scale, layer, light)) return 3;
        }
    }
    return requests.eof() ? 0 : 2;
}

void PreviewWindow::paint() {
    RECT window{};
    GetClientRect(hwnd_, &window);
    const int width = window.right;
    const int height = window.bottom - kToolbarHeight - kInfoHeight;
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd_, &ps);
    RECT toolbar{0, 0, width, kToolbarHeight};
    RECT footer{0, window.bottom - kInfoHeight, width, window.bottom};
    FillRect(dc, &toolbar, GetSysColorBrush(COLOR_BTNFACE));
    FillRect(dc, &footer, GetSysColorBrush(COLOR_BTNFACE));

    if (width > 0 && height > 0) {
        if (!buffer_ || buffer_->GetWidth() != static_cast<UINT>(width) ||
            buffer_->GetHeight() != static_cast<UINT>(height))
            buffer_ = std::make_unique<Bitmap>(width, height, PixelFormat32bppPARGB);
        {
            Graphics canvas(buffer_.get());
            canvas.SetSmoothingMode(SmoothingModeAntiAlias);
            canvas.SetInterpolationMode(InterpolationModeHighQualityBilinear);
            const int background = selected(Background);
            const bool dark = background == 0;
            canvas.Clear(dark ? Color(26, 30, 39) : Color(229, 232, 237));
            if (background == 2) {
                SolidBrush check(Color(199, 204, 213));
                for (int y = 0; y < height; y += 24)
                    for (int x = (y / 24 % 2) * 24; x < width; x += 48)
                        canvas.FillRectangle(&check, x, y, 24, 24);
            }
            if (!folder_.empty()) {
                constexpr float zoom[] = {0.5f, 1.f, 1.5f, 2.f, 3.f};
                const SkillDef* sk = skill();
                const float framing = sk && (sk->layeredBreath == "bonestorm" || sk->furnaceGate || sk->demonBlackwind || sk->demonRiftbolt || sk->demonBloodseal || sk->usesFurnaceBreath()) ? 0.60f : 1.f;
                const float scale = std::min(width / kWorldWidth, height / kWorldHeight) *
                                    zoom[std::clamp(selected(Zoom), 0, 4)] * framing;
                canvas.TranslateTransform(width * 0.5f, height * 0.5f);
                canvas.ScaleTransform(scale, scale);
                canvas.TranslateTransform(-kWorldWidth * 0.5f, -kWorldHeight * 0.5f);
                if (checked(Ground)) {
                    Pen ground(dark ? Color(100, 149, 183) : Color(85, 122, 152), 1.f / scale);
                    ground.SetDashStyle(DashStyleDash);
                    canvas.DrawLine(&ground, -kWorldWidth, kFloorY, 2.f * kWorldWidth, kFloorY);
                }
                if (sk && !sk->spectralCleave && !sk->boneShot && !sk->furnaceBurst && !sk->coreOverheat && !sk->carpetBombardment && !sk->furnaceGate && !sk->steelShatterburst && !sk->steelWingGust && !sk->steelReforge && !sk->demonBlackwind && !sk->demonRiftbolt && !sk->demonBloodseal && !sk->demonSkyRift && !sk->demonTwinShear && !sk->demonBackdraft && !sk->demonRecall && !sk->demonSpire && !sk->demonRedLaw) {
                    Pen target(dark ? Color(216, 225, 239) : Color(70, 80, 99), 1.4f / scale);
                    canvas.DrawEllipse(&target, target_.x - 8.f, target_.y - 8.f, 16.f, 16.f);
                    canvas.DrawLine(&target, target_.x - 13.f, target_.y, target_.x + 13.f, target_.y);
                    canvas.DrawLine(&target, target_.x, target_.y - 13.f, target_.x, target_.y + 13.f);
                }
                renderer_.drawAnimationPreview(canvas, world_, sprites_, time_, selected(Layer) != 2,
                                               selected(Layer) != 1, 1.f, steelBasicPreview_ || demonBasicPreview_ || (sk && (sk->usesShadowEcho() || sk->motion=="eclipse_wings" || sk->motion=="moon_spike" || sk->motion=="backlash" || sk->motion=="smoke_trap" || sk->motion=="three_umbrae" || speciesDef(species_).key=="shadow" || sk->demonSpire || sk->spectralCleave || sk->boneShot || sk->furnaceBurst || sk->coreOverheat || sk->heatBladeStorm || sk->carpetBombardment || sk->furnaceGate || sk->emberSweep || sk->steelShatterburst || sk->steelWingGust || sk->steelReforge || sk->demonBlackwind || sk->demonRiftbolt || sk->demonBloodseal || sk->demonSkyRift || sk->demonTwinShear || sk->demonBackdraft || sk->demonRecall || sk->demonRedLaw || sk->demonAbyssLedger || sk->usesFurnaceBreath())),
                                               false, sk && sk->demonAbyssLedger);
            }
        }
        Graphics screen(dc);
        screen.DrawImage(buffer_.get(), 0, kToolbarHeight, width, height);
    }
    EndPaint(hwnd_, &ps);
}

LRESULT PreviewWindow::handle(UINT message, WPARAM wp, LPARAM lp) {
    switch (message) {
        case WM_CREATE:
            createControls();
            SetTimer(hwnd_, 1, 16, nullptr);
            return 0;
        case WM_GETMINMAXINFO: {
            auto* size = reinterpret_cast<MINMAXINFO*>(lp);
            size->ptMinTrackSize = {860, 440};
            return 0;
        }
        case WM_SIZE:
            MoveWindow(item(Info), 10, HIWORD(lp) - kInfoHeight + 4, std::max(0, LOWORD(lp) - 20),
                       kInfoHeight - 12, TRUE);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_COMMAND:
            if (LOWORD(wp) != Info) command(LOWORD(wp), HIWORD(wp));
            return 0;
        case WM_TIMER:
            tick();
            return 0;
        case WM_DROPFILES: {
            auto drop = reinterpret_cast<HDROP>(wp);
            const UINT length = DragQueryFileW(drop, 0, nullptr, 0);
            std::wstring path(length + 1, L'\0');
            if (DragQueryFileW(drop, 0, path.data(), length + 1)) {
                path.resize(length);
                load(fs::path(path));
            }
            DragFinish(drop);
            return 0;
        }
        case WM_PAINT:
            paint();
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd_, 1);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd_, message, wp, lp);
}
int captureSkillHover(const fs::path& assets, const fs::path& output) {
    using namespace Gdiplus;
    loadDragonFolders(assets / "dragons");
    loadEnemyFolders(assets / "enemies");
    SaveData save;
    if (!speciesFromKey("demon", save.dragon.species)) return 2;
    save.hasDragon = true;
    save.dragon.id = 1;
    save.dragon.level = 20;
    const auto& skillDefs = speciesDef(save.dragon.species).skills;
    const auto ordinary = std::find_if(skillDefs.begin(), skillDefs.end(), [&](const auto& skill) {
        return !skillIsPassive(skill.kind) && !skill.ultimate && skill.unlockLevel <= save.dragon.level;
    });
    if (ordinary == skillDefs.end()) return 2;
    save.dragon.slots[0] = static_cast<int>(ordinary - skillDefs.begin());
    constexpr int w = 1280, h = 720;
    Game game;
    game.init(save, {0.f, 0.f, static_cast<float>(w), static_cast<float>(h)});
    game.setMenuOpen(false);
    game.setPanelPos({static_cast<float>(w)-270.f, 0.f});
    Sprites sprites;
    sprites.load(assets);
    Renderer renderer;
    if (!renderer.init()) return 3;
    std::error_code error;
    fs::create_directories(output, error);
    if (error) return 3;
    CLSID png{};
    if (FAILED(CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png))) return 3;
    std::vector<UiButton> controls;
    const auto render = [&](Bitmap& bitmap, PointF pointer) {
        Graphics canvas(&bitmap);
        canvas.Clear(Color(20, 18, 27));
        canvas.SetSmoothingMode(SmoothingModeAntiAlias);
        canvas.SetTextRenderingHint(TextRenderingHintAntiAlias);
        RenderContext ctx;
        ctx.mouseX=pointer.X;ctx.mouseY=pointer.Y;
        renderer.drawOverlay(canvas, game, sprites, ctx, controls);
        canvas.Flush(FlushIntentionSync);
    };
    const auto changed = [&](Bitmap& a, Bitmap& b) {
        int pixels = 0;
        for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4) {
            Color ac, bc;
            a.GetPixel(x, y, &ac);b.GetPixel(x, y, &bc);
            pixels += ac.GetValue() != bc.GetValue();
        }
        return pixels;
    };
    const PointF away(-100.f,-100.f);
    Bitmap plain(w,h,PixelFormat32bppPARGB), hovered(w,h,PixelFormat32bppPARGB), reset(w,h,PixelFormat32bppPARGB);
    render(reset, away); // warm lazy renderer/cache paths before comparing pixels
    render(plain, away);
    const auto open = std::find_if(controls.begin(), controls.end(), [](const auto& b) {
        return b.action == UiAction::OpenSkills;
    });
    if (open == controls.end()) return 3;
    const PointF statusPointer(renderer.lastCardRect().X + 34.f, open->rect.Y + 20.f);
    render(hovered, statusPointer);
    render(reset, away);
    const int statusVisible = changed(reset, hovered);
    const int statusReset = changed(plain, reset);
    std::ofstream report(output / "hover-qa.txt");
    if (!report) return 3;
    report << "status diff=" << statusVisible << " reset=" << statusReset
           << " pointer=" << statusPointer.X << ',' << statusPointer.Y
           << " slot=" << game.skillSlots()[0] << '\n';
    if (hovered.Save((output/L"status-skill-hover.png").c_str(), &png, nullptr) != Ok ||
        statusVisible < 200 || statusReset > statusVisible / 3) return 4;

    game.openSkills();
    if (game.screen() != Screen::Skills) return 5;
    render(reset, away); // warm lazy renderer/cache paths before comparing pixels
    render(plain, away);
    const auto slot = std::find_if(controls.begin(), controls.end(), [](const auto& b) {
        return b.action == UiAction::SelectSlot && b.arg == 0;
    });
    if (slot == controls.end()) return 5;
    const auto rect = slot->rect;
    render(hovered, {rect.X + rect.Width*.5f, rect.Y + rect.Height*.5f});
    render(reset, away);
    const int slotVisible = changed(reset, hovered), slotReset = changed(plain, reset);
    report << "management slot diff=" << slotVisible << " reset=" << slotReset << '\n';
    if (hovered.Save((output/L"management-slot-hover.png").c_str(), &png, nullptr) != Ok ||
        slotVisible < 200 || slotReset > slotVisible / 3) return 6;
    const float factor = std::min({1.f, w / 870.f, h / 1010.f});
    render(hovered, {rect.X + 23.f*factor, rect.Y + 149.f*factor});
    render(reset, away);
    const int listVisible = changed(reset, hovered), listReset = changed(plain, reset);
    report << "management list diff=" << listVisible << " reset=" << listReset << '\n';
    if (hovered.Save((output/L"management-list-hover.png").c_str(), &png, nullptr) != Ok ||
        listVisible < 200 || listReset > listVisible / 3) return 7;
    return 0;
}
int captureSoulShackles(const fs::path& assets,const fs::path& output) {
    loadDragonFolders(assets/"dragons");
    loadEnemyFolders(assets/"enemies");
    Species species{};
    if(!speciesFromKey("revenant",species)) return 2;
    Sprites sprites;
    sprites.load(assets);
    for(const auto* key:{"shackles_chain","shackles_pulse","shackles_veil"})
        if(!sprites.fxSheet("revenant",key).bmp) return 3;
    Renderer renderer;
    if(!renderer.init()) return 3;
    constexpr int width=920, height=300;
    constexpr float step=1.f/24.f;
    World world;
    world.setBounds({0.f,0.f,static_cast<float>(width),static_cast<float>(height)});
    world.setupDragon(species,12,-1.f,{360.f,227.f});
    world.setSlots({11,2,-1,-1});
    world.dragon().basicCd=100.f;
    const char* keys[]{"goblin","ogre","slime"};
    for(int i=0;i<3;++i) {
        EnemyKind kind=defaultMelee();
        enemyFromKey(keys[i],kind);
        const float xpos[]={438.f,590.f,760.f};
        auto& target=world.spawnEnemy(kind,8,{xpos[i],248.f-enemyDef(kind).radius});
        target.hp=target.maxHp=i==0?1.f:100000.f;target.stun=100.f;target.facing=-1.f;
        target.curseStacks=3;target.curseRemaining=8.;
    }
    std::error_code ec;
    fs::create_directories(output,ec);
    if(ec) return 4;
    CLSID png{};
    if(FAILED(CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}",&png))) return 4;
    int seen=0;
    for(int f=0;f<60;++f) {
        PlayerInput in{};
        in.skill[0]=f==3;
        if (f==22) world.dragon().basicCd=0.f;
        world.updateCombat(step,CombatMode::Direct,in);
        world.updateFx(step);
        for(const auto& fx:world.fx()) if(fx.soulTear)
            for(int i=0;i<3;++i) if(enemyDef(fx.soulTear->kind).key==keys[i]) seen|=1<<i;
        Bitmap bitmap(width,height,PixelFormat32bppPARGB);
        {
            Graphics g(&bitmap);
            LinearGradientBrush sky(Point(0,0),Point(0,height),Color(18,25,37),Color(43,55,67));
            g.FillRectangle(&sky,0,0,width,height);
            SolidBrush floor(Color(22,33,43));g.FillRectangle(&floor,0,248,width,52);
            g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            renderer.drawAnimationPreview(g,world,sprites,f*step,true,true,1.f,true,false,false,{},true);
        }
        const auto name=std::to_wstring(100+f).substr(1)+L".png";
        if(bitmap.Save((output/name).c_str(),&png,nullptr)!=Ok) return 5;
    }
    return seen==7?0:6;
}

int captureManifestation(const fs::path& assets,const fs::path& output) {
    loadDragonFolders(assets/"dragons");
    loadEnemyFolders(assets/"enemies");
    Species species{};
    if(!speciesFromKey("revenant",species)) return 2;
    Sprites sprites;
    sprites.load(assets);
    for(const auto* key:{"manifestation_body","manifestation_aura","manifestation_vanish"})
        if(!sprites.fxSheet("revenant",key).bmp) return 3;
    Renderer renderer;
    if(!renderer.init()) return 3;
    constexpr int width=920, height=300;
    constexpr float step=1.f/50.f;
    World world;
    world.setBounds({0.f,0.f,static_cast<float>(width),static_cast<float>(height)});
    world.setupDragon(species,20,-1.f,{330.f,227.f});
    world.setSlots({1,12,-1,-1});
    world.dragon().basicCd=100.f;
    const char* keys[]{"goblin","ogre","slime"};
    for(int i=0;i<3;++i) {
        EnemyKind kind=defaultMelee();
        enemyFromKey(keys[i],kind);
        const float xpos[]={546.f,620.f,736.f};
        auto& target=world.spawnEnemy(kind,8,{xpos[i],248.f-enemyDef(kind).radius});
        target.hp=target.maxHp=100000.f;target.stun=100.f;target.facing=-1.f;
        target.curseStacks=3;target.curseRemaining=8.;
    }
    std::error_code ec;
    fs::create_directories(output,ec);
    if(ec) return 4;
    CLSID png{};
    if(FAILED(CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}",&png))) return 4;
    bool seen=false;
    // Prime the recorded skill far behind the summon, then move to the capture lane.
    auto& decoy=world.spawnEnemy(defaultMelee(),8,{78.f,227.f},false);
    decoy.stun=100.f;decoy.hp=100000.f;
    world.dragon().pos.x=100.f;
    PlayerInput prime{};
    prime.skill[0]=true;
    world.updateCombat(0.f,CombatMode::Direct,prime);
    if(world.dragon().lastManifestationSkill!=1) return 7;
    decoy.alive=false;
    world.updateCombat(6.f,CombatMode::Direct,{});
    world.updateFx(6.f);
    world.dragon().pos.x=330.f;
    for(int f=0;f<192;++f) {
        PlayerInput in{};
        in.skill[1]=f==0;
        if (f>30 && f<76) in.moveX=-1.f;
        world.updateCombat(step,CombatMode::Direct,in);
        world.updateFx(step);
        seen=seen||std::any_of(world.dots().begin(),world.dots().end(),[](const auto& z){return z.manifested;});
        Bitmap bitmap(width,height,PixelFormat32bppPARGB);
        {
            Graphics g(&bitmap);
            LinearGradientBrush sky(Point(0,0),Point(0,height),Color(18,25,37),Color(43,55,67));
            g.FillRectangle(&sky,0,0,width,height);
            SolidBrush floor(Color(22,33,43));g.FillRectangle(&floor,0,248,width,52);
            g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            renderer.drawAnimationPreview(g,world,sprites,f*step,true,true,1.f,true,false,false,{},true);
        }
        const auto name=std::to_wstring(1000+f).substr(1)+L".png";
        if(bitmap.Save((output/name).c_str(),&png,nullptr)!=Ok) return 5;
    }
    return seen?0:6;
}

int captureSelection(const fs::path& assets, const fs::path& output, int floor) {
    loadDragonFolders(assets / "dragons");
    loadEnemyFolders(assets / "enemies");
    auto tower = loadTowerFloors(assets / "tower");
    SaveData save;
    if (floor > 0) {
        if (!tower.found || tower.floors.size() < 25 || !speciesFromKey("revenant", save.dragon.species)) return 2;
        save.hasDragon = true;
        save.dragon.id = 1;
        save.dragon.level = 128;
        save.dragon.cleared = 24;
        for (int i = 1; i <= 24; ++i) save.dragon.clearedFloors.insert(i);
        save.firstClearFloors = save.dragon.clearedFloors;
    }
    constexpr int w = 1440, h = 820;
    Game game;
    game.setTowerFloors(std::move(tower.floors));
    game.init(save, {0.f, 0.f, static_cast<float>(w), static_cast<float>(h)});
    if (floor > 0) {
        game.openTowerSelection();
        game.selectTowerFloor(floor);
    }

    Sprites sprites;
    sprites.load(assets);
    Renderer renderer;
    if (!renderer.init()) return 3;
    Bitmap bitmap(w, h, PixelFormat32bppPARGB);
    {
        Graphics canvas(&bitmap);
        canvas.Clear(Color(20, 18, 27));
        canvas.SetSmoothingMode(SmoothingModeAntiAlias);
        std::vector<UiButton> controls;
        renderer.drawOverlay(canvas, game, sprites, RenderContext{}, controls);
    }
    CLSID png{};
    if (FAILED(CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png))) return 3;
    return bitmap.Save(output.c_str(), &png, nullptr) == Ok ? 0 : 3;
}
}  // namespace
}  // namespace dt::win

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int show) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ULONG_PTR gdiplus = 0;
    Gdiplus::GdiplusStartupInput startup;
    int status = 1;
    if (Gdiplus::GdiplusStartup(&gdiplus, &startup, nullptr) == Gdiplus::Ok) {
        int count = 0;
        LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
        const bool capture = args && count == 4 && std::wstring(args[1]) == L"--capture";
        const bool towerCapture = args && (count == 4 || count == 5) && std::wstring(args[1]) == L"--tower-capture";
        const bool speciesCapture = args && count == 4 && std::wstring(args[1]) == L"--select-capture";
        const bool partyStress = args && count == 4 && std::wstring(args[1]) == L"--party-stress";
        const bool partyStages = args && count == 4 && std::wstring(args[1]) == L"--party-stress-stages";
        const bool legion = args && count == 4 && std::wstring(args[1]) == L"--legion-capture";
        const bool skillHover = args && count == 4 && std::wstring(args[1]) == L"--skill-hover-capture";
        const bool shackles = args && count == 4 && std::wstring(args[1]) == L"--shackles-capture";
        const bool manifestation = args && count == 4 && std::wstring(args[1]) == L"--manifestation-capture";
        const bool batch = manifestation || capture || towerCapture || speciesCapture || partyStress || partyStages || legion || skillHover || shackles;
        const std::filesystem::path initial = batch ? args[2] : (args && count > 1 ? args[1] : L"");
        const std::filesystem::path jobs = batch ? args[3] : L"";
        int numberValue = 25;
        if (towerCapture && count == 5) {
            const std::wstring number = args[4];
            if (number.empty() || number.size() > 3 || number.find_first_not_of(L"0123456789") != std::wstring::npos)
                numberValue = -1;
            else numberValue = std::stoi(number);
        }
        if (args) LocalFree(args);
        if (legion) {
            using namespace dt;
            loadDragonFolders(initial / "dragons");
            loadEnemyFolders(initial / "enemies");
            std::vector<DragonRecord> roster;
            for (const auto* key:{"steel_dragon","demon","revenant","shadow","steel_dragon"}) {
                Species s{};
                if (!speciesFromKey(key,s)) continue;
                DragonRecord d;d.id=static_cast<int>(roster.size())+1;d.species=s;d.level=20;
                roster.push_back(d);
            }
            dt::win::Sprites sprites;
            sprites.load(initial);
            status = dt::win::LegionDefenseWindow::capture(jobs,sprites,roster);
        } else if (manifestation) {
            status = dt::win::captureManifestation(initial, jobs);
        } else if (shackles) {
            status = dt::win::captureSoulShackles(initial, jobs);
        } else if (skillHover) {
            status = dt::win::captureSkillHover(initial, jobs);
        } else if (partyStress || partyStages) {
            status = dt::win::capturePartyStress(initial, jobs, partyStages);
        } else if (towerCapture) {
            status = numberValue >= 1 && numberValue <= 100 ? dt::win::captureSelection(initial, jobs, numberValue) : 2;
        } else if (speciesCapture) {
            status = dt::win::captureSelection(initial, jobs, 0);
        } else {
            dt::win::PreviewWindow window(instance);
            status = window.run(initial, show, jobs);
        }
        Gdiplus::GdiplusShutdown(gdiplus);
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return status;
}
