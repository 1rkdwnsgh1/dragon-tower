# 현재 상태

**세션을 시작할 때 이 문서와 [INDEX.md](INDEX.md) 만 읽는다.** 나머지는 INDEX 의 라우팅 표를 보고
그 작업에 필요한 것만 읽는다.

작업을 끝낼 때 이 문서를 같은 PR 에서 고친다. **낡은 상태 문서는 없는 것보다 해롭다.**

최종 갱신: 2026-11-30 (CI 고침: clang constexpr 오류·강철룡 정적 분석 경고)

---

## 한눈에

- [강철룡 스킬 5 용광 융단폭격](characters/steel-dragon.md#스킬-5--용광-융단폭격-v11) V1.1을 통합했다. 기존 FLY에 프레임별 복부 발사구를 연결했다. 자동 전진하며 바로 아래에 2·2·2로 투하하고, 마지막 투하 뒤 3초간 이동 속도 20% 증가와 비행 자세를 유지한다. 발당 피해는 2.85배다.

- [강철룡 스킬 4 용광로 브레스](characters/steel-dragon.md#스킬-4--용광로-브레스-v31) V3.1을 통합했다. Bonestorm 기반 3.46초 브레스에 입 기준 L4 트랙과 지속 피해를 연결했다. Windows Release·CTest 8/8 및 렌더러 비교를 완료했다. 실제 플레이 성능과 밸런스는 검수 중이다.

- [강철룡 스킬 3 방열 칼날환](characters/steel-dragon.md#스킬-3--방열-칼날환-v61) V6.1은 PR #129를 통해 main에 병합됐다. 4초 몸통 부착 레이어, 0.25초 광역 피해, 세 번의 3발 관통 사출을 적용했다. 사용자 실전 검수와 밸런스 확정이 남았다.

- [강철룡 스킬 2 노심 과열파](characters/steel-dragon.md#스킬-2--노심-과열파-용광-해방형)를 PR #129에 연동한다. 시전자 중심 단발 광역 피해와 자세별 갑주 냉각을 유지하며 Work 승인 V2 폭발 시트(중심 화염·검은 연기·원형 파동)를 적용했다. 신규 연출과 실제 플레이는 사용자 검수 대상이다.

- [강철룡 스킬 1 용광 폭렬탄](characters/steel-dragon.md#스킬-1--용광-폭렬탄)을 후속 브랜치에서 적용했다. 지정 대상 포탄, 직접·주변 일회 피해, V3를 보존한 12프레임 이중 충격파를 연결했다. 사용자 시각·실전 검수와 밸런스 조정이 남았다.

- [강철룡 A안](characters/steel-dragon.md)의 IDLE V3·HEAVY VENT V5 및 FLY 본체·추진 화염 V2·VENT V2를 [PR #123](https://github.com/1rkdwnsgh1/dragon-tower/pull/123) 브랜치에 적용했다. 사용자가 Windows에서 IDLE·FLY·WALK 본체를 확인했다. MOVE에 WALK VENT V2.1 검은 배기와 날개 하부 보조 배기·불씨를 연결했다. Windows Release·CTest·시트·문서 검사와 렌더러 검수를 통과했다. 플레이 중 FX 가독성·전환 검수와 보행 미끄러짐 조정은 남아 있다. BASIC ATTACK 10F V1과 HEAT LEAK, 화염탄 V2, 명중 FX V2를 연결했다. 사용자가 Windows에서 기본공격을 검수하고 병합을 승인했다. HIT·DEATH·REST 본체는 구형 임시 시트다.

- 각성 화석룡 골각 사출을 망령룡의 11번째 스킬로 연결했다. 각성은 다시 수동 사용하기 전까지 유지하며, 대기·이동에 각성 시트를 사용하고 기본 공격은 조준 거리 제한 없는 골각 사출을 반복하며 첫 표적에 명중할 때까지 유도한다. Windows 빌드·자동 전투 테스트·미리보기 검수를 진행했으며 바탕화면·탑 실전 확인이 남아 있다. [제작 진행 및 검수](characters/revenant-dragon-progress.md#awakened-bone-shot-2026-11-23)

| 항목 | 상태 |
|---|---|
| 버전 | **v1.9** (플레이 가능) |
| 저장소 | **공개(public)** — 2026-11-17 전환 |
| CI | #129·#131 이후 `main` quality 가 clang 빌드 오류(`heatBladeTorso` constexpr)와 clang-tidy 새 지적으로 실패 → **#134 에서 고침**(`Vec2` 생성자 constexpr, 강철룡 투사체 optional 확인). 합치면 정상 |
| 자동 작업 큐 | **없음** — 두 큐 모두 종료 (11-15 20:00, 11-17 08:00) |
| 이전 병합 | 그림 캐시 #105, 망령룡 영혼·궁극기 #106 |
| 알려진 문제 | **1건** — [known-issues.md](known-issues.md) 4번 `make_sheet.py` 가 칸을 꽉 채우는 그림에 안 맞는다(우회 있음). 1~3번은 고쳤다 ([#77](https://github.com/1rkdwnsgh1/dragon-tower/issues/77) → #82, [#78](https://github.com/1rkdwnsgh1/dragon-tower/issues/78) → #80, [#79](https://github.com/1rkdwnsgh1/dragon-tower/issues/79) → #83). **Windows 확인 59~78번과 그림자 가르기 타격 프레임 4개가 남아 있다** |

- 망계의 업화는 [날개 B안과 입 A+B안](characters/revenant-dragon-progress.md#nether-soulfire-wing-mouth)에 [지면 접촉과 지속 화염 시각 사양](characters/revenant-dragon-skills-v1.md#지면-접촉과-지속-화염-시각-사양)을 적용했다. [Windows 실전 확인 항목](windows-checklist.md#망계의-업화)을 참고한다.
- 망령룡 `skill.9` 망계의 업화에 전용 본체를 대기 골격 크기에 맞춰 1.26배 보정하고, 바닥과 입 앵커를 본체와 동일한 변환에 맞췄다. 캐릭터 크기 연동과 도약·착지 각 0.4초를 적용한다. [임시 수치와 에셋](characters/revenant-dragon-skills-v1.md#망계의-업화-구현-검수값)과 [Windows 체크리스트](windows-checklist.md#망계의-업화)를 참고한다.
- 제작 중인 캐릭터 모션과 스킬은 [미리보기 도구](character-pipeline.md#모션과-스킬-미리보기)에서 확인할 수 있다.
- [망계의 업화](characters/revenant-dragon-nether-soulfire.md)는 연출·지속 피해 구간과 원본 ZIP 5개를 정리했다. 본체 모션은 검토용이며 게임 적용은 대기 중이다.
- 저주의 안개 V2(#101)는 PNG 50칸을 장판 수명 5초에 맞춰 재생한다. #99·#100에서 같은 장판의 저주 중첩과 적 머리 위 표시를 통합했다. [망령룡 제작 진행사항](characters/revenant-dragon-progress.md)
- 숨결·저주의 안개처럼 큰 효과가 프레임을 떨어뜨리던 문제를 **모든 스프라이트 공통 그림 캐시**로 고쳤다([측정](implementation-notes.md#그림-캐시--스프라이트효과-공통-2026-11-19)). 새 스킬 효과도 따로 할 일이 없다. Windows 실제 확인은 [windows-checklist.md](windows-checklist.md) 79~84번.
- 망령룡 WALK24는 **#96으로 main 병합 완료**. 이번 에셋 PR은 FLY24도 게임용 시트로 반영하며 기존 비행과 원본을 보존한다. [WALK24 기록](characters/revenant-dragon-progress.md#walk24-2026-11-19)·[FLY24 기록](characters/revenant-dragon-progress.md#fly24-2026-11-19)에 검사 결과와 Windows 실제 재생 미검증 항목이 있다. 기존 작업 순서와 스킬 효과 수치 조정 대기는 유지한다.

- 망령룡 [저주 중첩 PR 1](game-design.md#확정-망령룡-저주-중첩-2026-11-19)은 영혼 탄 명중과 저주의 안개에 연결했다.

- 저주 중첩 UI는 적 머리 위에 아이콘·중첩 수·남은 시간 게이지를 표시한다. [Windows 확인 항목](windows-checklist.md#망령룡-저주-중첩-ui)을 추가했다.
- 영혼 자원 PR 2(#104)는 궁극기 PR #106에 포함된다. 영혼 수확 해제 후 처치당 1개, 최대 10개를 세션 동안 보유하고 상태창에 표시한다. 같은 탑 도전의 층 이동에서는 유지한다.

- [궁극기 충전 PR 3](game-design.md#확정-망령룡-궁극기-충전-2026-11-19)은 영혼 자원 PR 2(#104)에 의존한다. 실제 발동과 피해는 같은 브랜치의 죽음의 행렬 변경에서 구현했다.

- 죽음의 행렬은 [수동 궁극기 규칙](game-design.md#확정-죽음의-행렬-발동-규칙-2026-11-19)에 따라 화면 전체의 적을 추적하는 독립 군세 세 발을 순차 발사한다. 4K 전장 반대편 도달과 영혼 소비는 자동 테스트로 확인했다. Windows 실물 확인은 [체크리스트](windows-checklist.md#망령룡-죽음의-행렬)를 따른다.

## 자동 행동·망령룡 전투 통합 개선

- 작업 브랜치 `feat/dragon-combat-polish-batch`. 최신 main `d9a50be` 기준. 모션 분리 → 비행 가중치 → 접힌 영혼 표시 → 안개 점검 → 저주 갱신·폭발 → 숨결 → 궁극기 순서로 체크포인트를 남겼다.
- [통합 규칙](game-design.md#자동-행동과-망령룡-전투-개선-2026-11-19)과 [검수 결과](windows-checklist.md#자동-행동과-망령룡-통합-검수)를 참고한다. 안개 원본 50프레임은 유지한다.

## 탑 선택창과 단독 100층

- 상태창에서 탑 선택창을 열고 1~100층 중 도전할 층을 고른다. 5의 배수는 중간 보스(단독), 10의 배수는 필드 보스(**4마리 파티**, T7)다. 높은 층을 목록 위에 배치하고 탑 그림이 스크롤을 따라 움직인다.
- 개체별 실제 돌파 층과 계정 첫 돌파 층을 저장한다. 임시 적 구성과 기록 이관은 [탑 100층 설계](tower-100-design.md#단독-100층과-탑-선택창)에 기록했다. 에셋 슬롯은 [스킨 문서](../assets/ui/README.md#탑-선택창)에 있다.

## 궁극기 전용 칸·클릭 통과·상태창 배치 (2026-11-20)

- 궁극기는 장착 칸 밖의 전용 칸이다(키 5·상태창 아이콘 클릭, 자동 모드는 AI). 새 궁극기는 `dragon.txt` 에 `ultimate=yes`(·`ultimate_resource=souls`)만 적으면 된다. [규칙](game-design.md#확정-궁극기-전용-칸-2026-11-20)
- 효과·장판·투사체·숨결은 클릭 통과. 상태창 접기 버튼은 맨 왼쪽, 탑 도전은 스킬 칸 아래. 영혼 수확 효과를 작고 옅게.
- Windows 실제 확인은 [체크리스트](windows-checklist.md#궁극기-전용-칸클릭-통과상태창-배치-2026-11-20).

## 운영 방식

- **main 에 직접 커밋하지 않는다.** 브랜치 → PR.
- 소스코드 수정은 **두 사람이 하루씩 번갈아** 맡는다. 소스를 맡지 않는 날에는 각자 자기 드래곤
  에셋을 만든다. 같은 날 둘이 코드를 고치면 기능이 충돌하고, 각자 AI 를 돌려 결론이 어긋난다.
- 드래곤은 **1인 1종**. 추가는 `assets/dragons/<키>/` 폴더를 만드는 것으로 끝난다(코드 수정 없음).

## 막혀 있는 것 — 사람이 정해야 진행된다

내용은 원본에만 적는다. 여기는 **무엇이 누구를 기다리는지**만 적는다.

| 기다리는 것 | 누가 | 원본 |
|---|---|---|
| 게임 중 캐릭터 교체를 "가(미리보기)"로 할지 "나(기능)"로 할지 | 사람 | [game-design.md 10장](game-design.md#10-확정-사항과-남은-미결정-사항) |
| 원소 체계 (탑 100층에서 뺐고 새로 설계하기로 함) | 사람 | [tower-100-design.md 3장](tower-100-design.md#3-미결정--정해지기-전에는-중립값으로-둔다) |
| 적의 정체·세계관 → 정해지면 탑 변주 이름을 붙인다 | 사람 | [game-design.md 10장](game-design.md#10-확정-사항과-남은-미결정-사항) |
| 망령룡 스킬 수치·판정 프레임·기술 설계 승인 | 사람 | [characters/revenant-dragon-skills-v1.md 8장](characters/revenant-dragon-skills-v1.md) |
| 자동 사냥 사망 위험의 허용 수준 | 사람 | [game-design.md 10장](game-design.md#10-확정-사항과-남은-미결정-사항) |
| 스킬 자동 채움을 끌 수 있게 할지 | 사람 (보류 — 칸을 비워 두고 싶은 사람이 실제로 있는지 먼저 본다) | [decisions.md D](decisions.md#d-망령룡-장판-스킬-중복-2026-11-15) |
| 작업표시줄 띠가 바탕화면을 얼마나 먹어도 되는지 (지금은 작업표시줄과 같은 높이) | 사람 | [known-issues.md 1번](known-issues.md) |
| **영혼 수확 연출을 체력이 가득 찼을 때도 띄울지** — 지금은 회복량이 0이면 연출도 없다(기존 회복 연출 조건 그대로) | 사람 | [windows-checklist.md 78번](windows-checklist.md) |
| 드래곤 첫 제작 목표 종 수 (2명 기준으로 다시 정해야 한다) | 사람 | [character-pipeline.md 1장](character-pipeline.md) |

## 순서가 걸려 있는 것 — 앞 작업이 끝나야 집는다

| 할 일 | 앞에 끝나야 하는 것 | 근거 |
|---|---|---|
| 깊이감 축 C (사냥터 고르기) | **탑 10층** | [decisions.md C](decisions.md#c-깊이감-축-c--자동-사냥-2026-11-15) |
| 깊이감 축 B (탑 진입 변주) | **탑 10층 + 층별 보상** | [decisions.md B](decisions.md#b-깊이감-축-b--탑-진입-변주-2026-11-15) |
| 탑 100층 후속 T8 | T6(경제·상점)·T7(필드 보스 4마리 파티) 넣음(2026-11-24). 필드 보스 패턴은 10층 슬라임 왕부터 하나씩(2026-11-25 10층 넣음). 다음은 20층 고대 세계수, T8 몬스터 행동 | [tower-100-design.md 6장](tower-100-design.md#6-단계-계획-브랜치-하나--pr-하나) |
| **스킬 효과 수치 조정**(`fx_alpha`·`fx_scale`·`fx_offset_*`·단계 길이·띠 높이) | **Windows 확인 59~78번** | 이 환경에서는 `src/win` 을 실행할 수 없어 수치가 맞는지 볼 수 없다 |
| 죽음의 행렬 에셋 승인 | [Windows 연출·성능 검수](windows-checklist.md#망령룡-죽음의-행렬) | 복구 원본의 리뷰용 시트를 적용했으며, 잔상과 대형 배율은 실제 확인 필요 |

## 사람이 Windows 에서 확인할 것

이 환경에서는 `src/win` 을 실행할 수 없다. 쌓인 확인 항목은 [windows-checklist.md](windows-checklist.md).
