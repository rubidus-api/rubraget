[English](README.md) · 한국어 · [프로젝트 페이지](https://rubidus-api.github.io/rubraget/) · [릴리스](https://github.com/rubidus-api/rubraget/releases/latest) · [매뉴얼](https://rubidus-api.github.io/rubraget/ko/manual/index.html)

# <img src="docs/assets/icon.svg" alt="" width="32" height="32" align="absmiddle"> RubraGet

`proven_c_lib`, `slit_gui_lib`, Win32/WinAPI를 기반으로 ISO C23으로 구현한 네이티브 Windows x64 GitHub 릴리스 다운로더 및 MSI 설치 관리 도구입니다.

![Windows 11에서 GitHub 릴리스와 로컬 버전을 비교 중인 RubraGet Presets 탭](screenshots/presets-tab.png)

RubraGet은 [ReteGet](https://github.com/rubidus-api/reteget_apk)의 Windows 대응 앱으로, 미리 등록된 GitHub 저장소(기본 Rubra 시리즈 6종 및 사용자 지정 저장소·URL 템플릿)에서 최신 릴리스를 조회하고, 로컬에 설치된 버전과 비교해 업데이트가 필요할 때 검증된 HTTPS 이어받기와 무결성 검사를 거쳐 `msiexec.exe` 설치를 진행합니다.

![템플릿 치환과 완료된 MSI 다운로드 대기열을 보여 주는 Queue & URL 탭](screenshots/queue-tab.png)

## 주요 기능

- **설치 버전 비교 및 업데이트 안내**: Windows Installer `UpgradeCode`(`msi.dll`), `Uninstall` 레지스트리, 실행 파일 `VERSIONINFO`(`version.dll`)를 조회해 로컬 설치 버전과 원격 최신 버전을 비교(`v` 접두사 및 4자리 MSI `.0` 정규화 포함)하고 `Not installed`, `Update needed`, `Up to date`, `Local newer` 상태로 분류합니다.
- **Rubra 기본 프리셋과 URL 템플릿**: `RubraGet`, `RubraView`, `RubraKey`, `RubraBox`, `RubraSpice`, `RubraPack` 기본 프리셋을 내장하며, `owner/repo` 확장, `{token}` 템플릿 치환, `*` 와일드카드 매칭, 자연 정렬 기반 최신 버전 선택을 지원합니다.
- **이어받기 및 검증 HTTPS**: `proven_c_lib` TLS + Windows `crypt32` 루트 인증서 저장소, `https://` -> `http://` 다운그레이드 시 사용자 확인, 강한 ETag / `Last-Modified` 기반 `If-Range` `.part` 이어받기(`2초`/`5초`/`10초` 백오프), 자격 증명 마스킹·내보내기 제거, `SHA256SUMS` 및 GitHub 자산 `digest` 검증(`MD5`/`SHA1`/`SHA256`/`SHA512`)을 수행합니다.
- **안전한 `msiexec.exe` 실행 및 자기 업데이트·자기 삭제**: `CreateProcessW`로 Windows 시스템 `msiexec.exe`를 직접 실행합니다(기본 `/i "<path>" /qb`, 전체 UI 선택 가능, 최신/상위 버전은 자동 설치 건너뜀). 자기 업데이트는 `%TEMP%\rubraget-updater.exe`(`--self-update`) 헬퍼를 거쳐 파일 잠금 없이 교체·재실행하며, `Settings -> Uninstall RubraGet...`에서 자체 삭제되는 `.bat` 스크립트로 MSI 제거(`/x`) 또는 포터블 파일 정리를 수행합니다.
- **설치 모드 / 포터블 모드 자동 전환**: 기본적으로 `%LOCALAPPDATA%\RubraGet\`을 사용하며, `rubraget.exe` 옆에 `rubraget.ini`가 있으면 포터블 모드로 동작합니다.

## 다운로드 및 설치

[GitHub Releases](https://github.com/rubidus-api/rubraget/releases/latest)에서 배포본과 오프라인 매뉴얼을 내려받을 수 있습니다.

- `rubraget-<version>.msi` — Windows x64 설치 패키지(`Program Files\RubraGet`, 시작 메뉴 바로가기, `UpgradeCode` 업그레이드 지원).
- `rubraget-<version>-win-x64.exe` — 정적 링크 단독 실행 파일(같은 폴더에 빈 `rubraget.ini`를 두면 포터블 모드).
- `rubraget-manual-<version>-ko.pdf` / `rubraget-manual-<version>-en.pdf` — 인쇄용 PDF 매뉴얼.

## 빌드와 검증

```sh
cc nob.c -o nob
./nob test                   # Linux ASan + UBSan 환경에서 코어 및 루프백 HTTP 테스트
./nob build -target windows  # build/windows/rubraget.exe 교차 컴파일
sh scripts/dist.sh           # dist/ 단독 실행 파일, .msi 생성·lint, SHA256SUMS 스테이징
```

모든 C 번역 단위는 `-std=c23 -Wall -Wextra -Werror`로 컴파일됩니다.

## 검증 현황

- **검증 완료 (`v0.1.2`)**:
  - Linux ASan + UBSan + 누수 검사 단위 및 루프백 `proven_http_server` 테스트 (`./nob test`, `T001`–`T011`).
  - MinGW-w64 Windows x64 교차 빌드 (`./nob build -target windows`) 및 `rubrapack lint` (오류 0, 경고 0).
  - Windows 11 VM 실기 검증: `rubraget-tests.exe`, `0.1.1 -> 0.1.2` `/qb` MSI 메이저 업그레이드, `--self-update` 헬퍼 실 업그레이드·자동 재실행, MSI·포터블 모드 `.bat` 자기 삭제, 실 GitHub Releases `crypt32` TLS 조회 및 `.msi` 다운로드 + SHA-256·`queue.ini` 저장, `UpgradeCode`/Uninstall 레지스트리 기반 로컬 버전 비교 확인.
- **추후 검토 항목**: 기업 프록시/WPAD 환경 지원.

## 문서

- [프로젝트 홈페이지 및 웹 매뉴얼](https://rubidus-api.github.io/rubraget/)
- [한국어 매뉴얼](docs/manual/ko/README.md) · [English Manual](docs/manual/en/README.md) · [매뉴얼 목록](docs/manual/README.md)
- [변경 이력](CHANGELOG.md) · [제3자 고지](THIRD_PARTY_NOTICES.md) · [MIT 라이선스](LICENSE)
