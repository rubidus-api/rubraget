# 시작하기

RubraGet은 ISO C23(`proven_c_lib`, `slit_gui_lib`, Win32/WinAPI)으로 작성된 네이티브 Windows x64 관리 도구로, GitHub Releases에 배포되는 `.msi` 패키지를 탐색하고 이어받기·무결성 검증 후 간편하게 설치합니다.

## 설치 및 실행 방식

[GitHub Releases](https://github.com/rubidus-api/rubraget/releases/latest)에서 환경에 맞는 배포본을 선택할 수 있습니다.

- **Windows 설치 관리자 (`rubraget-<version>.msi`)**: `Program Files\RubraGet`에 `rubraget.exe`, 문서, 시작 메뉴 바로가기를 설치하고 Windows Installer(`UpgradeCode` `{8A4F2C1E-6B9D-4E3A-9C7B-2F5E1D8A4C60}`)로 등록합니다.
- **단독 실행 파일 (`rubraget-<version>-win-x64.exe`)**: 표준 Windows 시스템 DLL 외 외부 런타임 의존성이 없는 정적 링크 단일 실행 파일입니다.

## 설정 및 저장 위치

RubraGet은 실행 파일 옆 `rubraget.ini` 존재 여부에 따라 설치 모드와 포터블 모드를 자동으로 판별합니다.

| 모드 | 판별 조건 | 설정 및 대기열 파일 | 기본 다운로드 폴더 |
|---|---|---|---|
| 설치 모드 (기본) | 실행 파일 옆에 `rubraget.ini` 없음 | `%LOCALAPPDATA%\RubraGet\rubraget.ini`, `queue.ini` | `%USERPROFILE%\Downloads\RubraGet` |
| 포터블 모드 | 실행 파일 옆에 `rubraget.ini` 있음 | 실행 파일과 같은 폴더의 `rubraget.ini`, `queue.ini` | 설정된 경로 또는 인접 폴더 |

단독 실행 파일을 포터블 모드로 사용하려면 실행 전에 `rubraget-<version>-win-x64.exe` 옆에 빈 `rubraget.ini` 파일을 만들어 두면 됩니다.

## 화면 구성

주 창은 `slit_gui_lib` 기반의 세 탭으로 구성됩니다.

1. **Queue & URL**: 직접 `.msi`/아카이브 URL, GitHub `owner/repo`, 또는 `{placeholder}` URL 템플릿을 입력합니다. 자리표시자에 맞는 입력 상자가 동적으로 나타나며, **Download**, **Save as Preset**, 항목별 **Auto-install MSI** 재정의, 대기열 행 선택/삭제, **Open Downloads** 기능을 제공합니다.
2. **Presets**: 기본 등록된 6개 Rubra 시리즈 프리셋과 사용자 저장소를 표시합니다. 로컬에 설치된 버전과 원격 최신 버전을 비교한 상태 표시, **Check All**, **Update Selected**, 개별 **Check / Download / Install**, **Add Repo / Preset**을 지원합니다.
3. **Settings**: 다운로드 폴더, 전역 **Auto-install downloaded MSI**, 설치 UI 수준(`/i "<path>" /qb` 기본 진행 UI 또는 `/i "<path>"`), INI/TOML 파일·클립보드 **Export / Import**, 그리고 **Maintenance -> Uninstall RubraGet...**(MSI 제거 또는 포터블 파일 정리를 위한 자체 삭제 제거 도우미)을 제공합니다.

![URL 템플릿 치환과 완료된 MSI 다운로드 대기열을 보여 주는 RubraGet Queue & URL 탭](../../../../screenshots/queue-tab.png)

![포터블 설정 경로와 INI/TOML 내보내기·가져오기를 보여 주는 RubraGet Settings 탭](../../../../screenshots/settings-tab.png)
