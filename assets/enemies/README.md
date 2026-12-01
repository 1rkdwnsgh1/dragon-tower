# 적 폴더 사용법 (v0.4)

적 하나 = 폴더 하나입니다. 게임은 켤 때 이 폴더 안의 하위 폴더를 모두 읽어 적 목록을 만듭니다.
드래곤([assets/dragons](../dragons/README.md))과 같은 방식이고, 파일 이름만 `enemy.txt`로 다릅니다.

## 폴더 안에 넣는 것

| 파일 | 내용 | 없으면 |
|---|---|---|
| `enemy.txt` | 이름·역할·능력치·행동 | 내장 4종은 기본값 사용. 새 적은 등록되지 않음 |
| `idle.png` | 대기 시트 | 임시 도형 |
| `move.png` | 이동 시트 | `idle.png` |
| `attack.png` | 공격 예고 중에 쓰는 시트 | `idle.png` |
| `hit.png` | 피격 시트 | `idle.png` + 깜빡임 |
| `death.png` | 사망 시트 | `idle.png` + 사라지는 효과 |
| `projectile.png` | `[attack] kind=shot` 의 투사체. 가로 한 줄, 정사각 칸, **오른쪽으로 날아가는 그림**(날아가는 방향으로 돌려 그린다). 변종(`art_from`)도 자기 폴더의 것을 먼저 쓴다 | 빛나는 구슬 |
| `CREDITS.md` | 제작자·출처·라이선스 | (직접 적어 주세요) |

시트 규격은 드래곤과 같습니다: 가로 한 줄, 칸 256×256, 발이 (128, 240), 오른쪽 지향.
자세한 내용은 [캐릭터 적용 기획](../../docs/character-pipeline.md)을 보세요.

## enemy.txt 에 적는 것

```
[enemy]
name=고블린
role=melee          ; melee(일반) 또는 boss
desc=빠르게 파고들어 찌른다.
color=FF9FBF5A

hp=40               ; 1레벨 기준값
atk=7
def=1
speed=95
radius=24           ; 충돌·그리기 크기
exp=3               ; 처치 보상

hp_growth=15        ; 레벨당 증가량
atk_growth=2.5
def_growth=0.5
speed_growth=3.5
exp_growth=2

attack_range=72     ; 이 거리 안이면 공격한다
keep_ratio=0.8      ; attack_range * 이 값보다 멀면 다가간다
windup=0.8          ; (T8 전 값. [attack] 을 쓰면 아래 값을 쓴다)
attack_cooldown=2.2

; 보스만 쓰는 값
phase2=yes          ; 체력 절반에서 2페이즈
summon=goblin       ; 그때 부를 적의 키
summon_count=2
summon_level=5

; 분열(2026-11-25, 10층 슬라임 왕). 최대 체력의 split_every 만큼 깎일 때마다 split 적을 split_count 마리 낳는다.
; 분열체가 살아 있는 동안 본체가 받는 피해는 (1 - split_guard) 배(회색 숫자로 보인다). 분열은 공격이 아니라 예고가 없다.
split=slime
split_count=2         ; 0~6
split_every=0.10      ; 0~1. 0 이면 분열하지 않는다
split_level_drop=10   ; 분열체 레벨 = 본체 레벨 - 이 값(최소 1)
split_guard=0.60      ; 0~0.95
```

### 공격 모양 `[attack]` (T8, 2026-11-25)

일반 몬스터(`role=melee`)의 공격 모양. **적지 않으면 예전처럼** 앞쪽 작은 원 + 공통 예고값(0.85초, 쿨 2.2초)을 쓴다.
모든 공격은 예고가 끝나는 순간 판정한다. 몬스터별 표는 [몬스터·보스 스킬 구성](../../docs/monster-boss-skills.md).

```
[attack]
kind=swing        ; swing 부채꼴 / slam 원 / thrust 줄 / lunge 달려들기 / shot 투사체
windup=0.8        ; 예고 시간(초, 0.2~5)
cooldown=2.25     ; 판정 뒤 다음 공격까지(초)
length=92         ; swing 부채꼴 길이 / thrust·shot 줄 길이 / lunge 달려드는 거리
arc=100           ; swing 부채꼴 전체 각도(도)
radius=56         ; slam·lunge 원 반경 / thrust·shot 줄 반폭
offset=36         ; slam 원 중심이 몸 앞으로 떨어진 거리
shot_speed=340    ; shot 투사체 속도(px/초)
```

| kind | 예고 | 판정 |
|---|---|---|
| `swing` | 앞쪽 부채꼴 | 부채꼴 안 |
| `slam` | 몸 앞 `offset` 자리의 원 | 원 안 |
| `thrust` | 앞쪽 가는 줄 | 줄 안 |
| `lunge` | 달려들 자리의 원(드래곤을 넘어가지 않는다) | 예고 끝 0.18초 동안 그 자리로 달려들어 원 안 |
| `shot` | 날아갈 줄 | 예고가 끝나면 탄이 줄을 따라 날아가 처음 닿은 드래곤 하나. 줄에서 벗어나면 피한다 |

길이·반경은 화면 배율(`sizeScale`)을 따라 커진다. 예고+쿨 합이 한 번 공격의 주기다 — 예전 값(약 3초)에서 크게 벗어나면 탑 난이도가 바뀐다(`balance_sim floors` 로 잰다).

`[anim.attack]` 에 `hit_frame=6` 을 적으면 **예고가 끝나는 순간 6번째 칸이 보이도록** 공격 시트를 늦춰 재생한다. 예고가 짧아 앞 칸을 다 보여 줄 수 없으면 앞 칸을 건너뛴다.

### 보스 스킬 `[skill.N]` (T8-2, 2026-12-01)

`role=boss` 의 스킬. 보스는 `attack_range` 안에 드래곤이 들어오고 쿨이 돌면 **쓸 수 있는 스킬을 차례로** 쓴다(`min_range`·`max_range` 에 안 맞으면 다음 것). 체력 절반 아래에서는 쿨이 25% 빨라진다. **`[skill.N]` 이 없으면 예전 수호자 패턴**(광선·낙석·내려찍기)을 쓴다. 보스별 표는 [몬스터·보스 스킬 구성](../../docs/monster-boss-skills.md).

```
[skill.1]
name=돌진!          ; 쓸 때 머리 위에 띄울 글자(없으면 안 띄움)
kind=charge         ; 아래 표
windup=1.2          ; 예고 시간(판정은 끝나는 순간)
cooldown=2.0        ; 다음 스킬까지
power=1.3           ; 피해 = 보스 공격력 × power
length=380          ; 줄·부채꼴 길이, 돌진 거리
radius=46           ; 원 반경 / 줄 반폭 / 고리 바깥 반경
min_range=140       ; 드래곤이 이보다 가까우면 안 쓴다(0 = 제한 없음)
max_range=0         ; 드래곤이 이보다 멀면 안 쓴다
motion=charge       ; 몸 동작 skill_charge.png (있을 때만, 예고 동안 재생)
hit_frame=7         ; motion 의 판정 칸(1부터) — 예고 끝에 이 칸이 보인다
motion_fps=12
fx=cleaver_swing    ; 판정 순간 효과 fx_cleaver_swing.png (있을 때만)
fx_scale=0.9
```

| kind | 예고 → 판정 | 쓰는 키 |
|---|---|---|
| `swing`·`cone` | 앞쪽 부채꼴 | `length` `arc` |
| `slam` | 원(몸 앞 `offset`) | `radius` `offset` |
| `thrust` | 앞쪽 줄 | `length` `radius` |
| `shot` | 줄 `count` 개(`spread` 도 간격) → 투사체 | `count` `spread` `length` `radius` `shot_speed` `projectile`(투사체 그림 `fx_<이름>.png`) |
| `charge` | 긴 줄 → 예고 끝 0.35초에 줄 끝까지 달려간다 | `length` `radius` |
| `drop` | 드래곤 자리 원 1개 + 둘레 무작위(`spread` px) `count-1` 개, `interval` 초 간격. `jump=yes` 면 보스가 첫 원으로 뛰어든다 | `count` `radius` `spread` `interval` `jump` |
| `rune` | 드래곤 자리 가운데 1개 + 둘레(`spread` px) 고르게 `count-1` 개, `interval` 간격 | 〃 |
| `pool` | 원 → 판정 대신 웅덩이로 `duration` 초 남아 0.5초마다 `dps`(공격력 배수) 피해 | `count` `radius` `spread` `duration` `dps` `pool_fx` |
| `wave` | 자기 자리에서 줄 `count` 개를 `spread` 도 간격으로 | `count` `spread` `length` `radius` |
| `ring` | 도넛(`inner` 안쪽은 안전) | `radius` `inner` |
| `summon` | 나타날 자리 원 → `summon` 적 `summon_count` 마리(레벨 = 보스 − `summon_level_drop`). 부하가 이미 `summon_count` 마리 이상이면 건너뛴다 | `summon` `summon_count` `summon_level_drop` |

웅덩이는 아직 느리게 하지 않는다(드래곤 감속 기능이 없다). 회전(`spin`)·순간이동(`blink`)은 45·75층 차례에 더한다.

애니메이션은 드래곤과 같습니다(`[anim.idle]` 의 `fps` `loop` `frame_w` `render_scale`).

## 그림을 빌려 변종 만들기 (v1.6)

행동과 수치만 다른 변종은 **그림을 복사하지 말고 `art_from=` 으로 원본 폴더를 가리킵니다.**

```
[enemy]
name=정예 슬라임
art_from=slime      ; assets/enemies/slime 의 시트 다섯 장을 그대로 읽는다
speed=132           ; 그림만 빌리고 수치·행동은 여기서 따로 정한다
```

- **시트 파일만 빌립니다.** `[anim.*]` 의 `frame_w`·`render_scale`·`fps` 는 **빌리지 않으므로
  변종의 `enemy.txt` 에 다시 적어야 합니다.** 원본을 고칠 때 변종이 따라 흔들리지 않게 한 것입니다.
- 폴더 전체를 가리킵니다. 다섯 장 중 일부만 빌릴 수는 없습니다.
- **한 다리만 건넙니다.** 가리킨 쪽이 또 `art_from` 을 쓰면 따라가지 않고 경고합니다.
- 가리킨 폴더가 없으면 경고하고 도형으로 그립니다(조용히 넘어가지 않습니다).
- 변종만의 그림이 생기면 `art_from` 줄을 지우고 다섯 장을 그 폴더에 넣습니다.

보기: [`elite-slime`](elite-slime/) · [`elite-goblin`](elite-goblin/) · [`elite-lich`](elite-lich/).

## 그림이 어느 쪽을 보는가

`art_facing=left|right` 로 적습니다. 기본은 `left` 입니다. 2026-11-16 에 바꾼 슬라임·고블린·리치(정예 포함)와 `_tower` 의 그림은 **오른쪽**을 봅니다(`art_facing=right`). 오우거만 아직 왼쪽입니다.

## 새 적 추가하기

1. 폴더를 만듭니다(영문 소문자·숫자·`-`·`_`). `_`로 시작하면 읽지 않습니다 — 탑 100층용 그림은 그래서 [`_tower`](_tower/README.md)에 대기 중입니다.
2. `enemy.txt`를 쓰고 `idle.png`를 넣습니다.
3. 게임을 켜서 크기와 움직임을 확인합니다.
4. 나머지 시트와 `CREDITS.md`를 채웁니다.

**폴더 이름(키)은 저장 파일의 도감에 기록됩니다. 한 번 정하면 바꾸지 마세요.**

**바탕화면 사냥에 나오는 적은 탑 층 구성을 따릅니다**(탑 100층 T3, 2026-11-18). 드래곤이 머무는 층의
직전 일반 층(`huntFloorFor`)에 적힌 적 중 `role=melee` 인 것이 그 층의 마리 수 비율로 나옵니다.
보스(`role=boss`)는 나오지 않고, 그 층에 일반 적이 없으면 예전처럼 등록된 일반 적 중에서 무작위로 나옵니다.
**폴더를 더하는 것만으로는 바탕화면에 나오지 않습니다** — `assets/tower/floors.txt` 의 층에 적어야 합니다.

## 잘못 적으면 어떻게 되나요

게임을 켤 때 화면 알림으로 어느 파일 몇 행이 잘못됐는지 알려 줍니다. 허용 범위를 벗어난 값도
범위로 맞춘 뒤 알려 줍니다. 잘못된 값이 있어도 게임은 계속 실행됩니다.
