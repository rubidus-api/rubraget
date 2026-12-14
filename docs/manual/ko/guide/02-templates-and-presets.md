# 템플릿, 프리셋 및 버전 비교

RubraGet은 유연한 URL 템플릿·와일드카드 패턴 매칭과 로컬 Windows 설치 감지를 결합하여, 실제로 업데이트가 필요한 패키지만 받아 설치할 수 있게 해 줍니다.

## 기본 Rubra 프리셋

실행 시 `rubidus-api` 계열 6개 프로젝트의 기본 프리셋을 자동으로 채우며, 업그레이드 시에도 사용자가 추가한 프리셋과 다운로드 이력을 그대로 유지합니다.

| 프리셋 | 기본 릴리스 대상 | MSI 매칭 규칙 |
|---|---|---|
| `RubraGet` | `rubidus-api/rubraget` | `rubraget-*{1}*.msi` (UpgradeCode `{8A4F2C1E-6B9D-4E3A-9C7B-2F5E1D8A4C60}`) |
| `RubraView` | `rubidus-api/rubraview` | `rubraview-*{1}*.msi` (UpgradeCode `{C3CBE9C7-8E3F-4E2D-9E98-A28BD69E5714}`) |
| `RubraKey` | `rubidus-api/rubrakey` | `rubrakey-*{1}*.msi` |
| `RubraBox` | `rubidus-api/rubrabox` | `rubrabox-*{1}*.msi` |
| `RubraSpice` | `rubidus-api/rubraspice` | `rubraspice-*{1}*.msi` |
| `RubraPack` | `rubidus-api/rubrapack` | `rubrapack-*{1}*.msi` |

각 기본 프리셋은 기본적으로 `https://api.github.com/repos/rubidus-api/<repo>/releases?per_page=20`을 조회해 사용 가능한 릴리스 자산을 탐색합니다.

![Windows 11에서 로컬 설치 버전과 원격 GitHub 최신 버전을 비교 표시하는 RubraGet Presets 탭](../../../../screenshots/presets-tab.png)

## GitHub 저장소 확장과 템플릿

`owner/repo` 또는 `https://github.com/owner/repo`를 입력하고 **Expand Repo**를 누르면 다음 두 항목이 자동 생성됩니다.

- **URL 패턴**: `https://github.com/<owner>/<repo>/releases/download/v{1}/<repo>-*{1}*.msi`
- **인덱스 URL**: `https://api.github.com/repos/<owner>/<repo>/releases?per_page=20`

URL 템플릿은 최대 16개의 `{token}` 자리표시자(`{1}`, `{version}`, `{arch}` 등)와 `rg_index_match`의 `*` 와일드카드 매칭을 지원합니다. 인덱스 페이지나 GitHub JSON 응답에 여러 버전·자산 후보가 있으면 Windows 스타일 자연 비교(`rg_natural_compare`)로 가장 높은 버전을 선택합니다.

## 로컬 설치 버전 감지와 상태 판정

`.msi` 설치를 제안하거나 실행하기 전에 다음 순서로 로컬 설치 버전을 조회합니다.

1. **Windows Installer (`msi.dll`)**: `UpgradeCode`로 설치 제품을 열거(`MsiEnumRelatedProductsW` + `MsiGetProductInfoW`)하고, 내려받은 `.msi` 패키지의 `Property` 테이블(`MsiOpenDatabaseW`)도 필요 시 참조합니다.
2. **제거 레지스트리**: 64비트 `HKLM`, `WOW6432Node`, `HKCU`의 `Uninstall` 키에서 `DisplayName` / `DisplayVersion`을 검색합니다.
3. **실행 파일 버전 (`version.dll`)**: `exe_path`가 지정된 경우 `GetFileVersionInfoW`로 `VS_FIXEDFILEINFO` 및 문자열 버전을 읽습니다.

`rg_version_compare`는 앞의 `v`/`V`를 제거하고 3자리와 4자리 MSI 버전의 끝 `.0`(`0.1.0`과 `0.1.0.0`)을 같게 정규화한 뒤 다섯 상태로 분류합니다.

| 상태 | 의미 | 동작 |
|---|---|---|
| `Update needed` | 원격 최신 버전 > 설치된 버전 | 다운로드 및 업그레이드 대상으로 안내 |
| `Not installed` | 원격 패키지 존재, 로컬 미설치 | 신규 다운로드 및 설치 준비 완료 |
| `Up to date` | 설치 버전과 원격 최신 버전 동일 | 자동 설치 건너뜀 |
| `Local newer` | 로컬 버전 > 원격 최신 버전 | 자동 설치 건너뜀 |
| `Unknown` | 원격 또는 로컬 버전 미조회 | 프리셋 확인 또는 상세 정보 점검 |
