# 구조 및 빌드 안내

RubraGet은 이식 가능한 ISO C23 코어 로직과 Windows 전용 UI·레지스트리·MSI 연동 계층을 명확히 분리합니다.

## 저장소 구성

| 경로 | 역할 |
|---|---|
| `src/core/` | `<windows.h>` 의존성이 없는 순수 ISO C23 코어 모듈 (`rg_version`, `rg_template`, `rg_index_match`, `rg_http_util`, `rg_checksum`, `rg_resume`, `rg_preset`, `rg_settings`, `rg_queue`, `rg_net`) |
| `src/win/` | Win32 + `slit_gui_lib` 프런트엔드 (`win_main`, `win_ui`, `win_worker`, `win_paths`, `win_installed`, `win_msi`, `rubraget.rc`, `rubraget.ico`) |
| `tests/` | Linux ASan + UBSan + `proven_alloc_check_wrap` 테스트 (`test_core.c`, `test_p1.c`, `test_p2.c` 루프백 HTTP 서버 테스트) |
| `vendor/proven/` | 벤더링된 `proven_c_lib` (`v0.136.0`) |
| `vendor/slit/` | 벤더링된 `slit_gui_lib` (`v0.0.7`) |
| `resources/distribution/` | `rubrapack` `.toml` 설치 패키지 정의 (`rubraget.toml`) |
| `scripts/dist.sh` | `dist/rubraget-<ver>-win-x64.exe`, `rubraget-<ver>.msi`(빌드 + lint), PDF 매뉴얼, `SHA256SUMS` 스테이징 |
| `nob.c` | 단일 C23 빌드 및 테스트 드라이버 |

## 빌드와 테스트

Linux 환경에서는 호스트 C23 컴파일러(`cc`), Windows x64 교차 컴파일러(`x86_64-w64-mingw32-gcc`, `x86_64-w64-mingw32-windres`), `.msi` 패키징 시 `rubrapack`, PDF 매뉴얼 생성 시 `typst`가 필요합니다.

```sh
cc nob.c -o nob
./nob test                   # ASan/UBSan 환경에서 코어 및 루프백 HTTP 테스트 실행
./nob build -target windows  # build/windows/rubraget.exe 교차 컴파일
sh scripts/dist.sh           # dist/rubraget-<ver>.msi, -win-x64.exe, SHA256SUMS 생성
```

모든 C 번역 단위는 `-std=c23 -Wall -Wextra -Werror`로 컴파일됩니다.

## 현재 검증 범위

- **검증 완료 (`v0.1.1`)**:
  - Linux ASan, UBSan, 누수 검사 환경에서 이식 가능한 `src/core/` 단위 테스트와 루프백 `proven_http_server` 통합 테스트 통과 (`./nob test`).
  - MinGW-w64 Windows x64 교차 빌드 (`./nob build -target windows`) 및 `.msi` 정적 검증 (`rubrapack lint`, 오류 0 / 경고 0) 통과.
  - Windows 11 VM 실기 검증: `rubraget-tests.exe` 3회 연속 통과, `msiexec.exe` 무음 설치·제거(`rubraget.msi`), 실제 GitHub Releases `crypt32` TLS 조회 및 `.msi` 다운로드 + SHA-256 검증·`queue.ini` 저장, `UpgradeCode`/Uninstall 레지스트리 기반 로컬 버전 비교(`RubraGet` / `RubraKey`) 확인.
- **추후 확인 범위**: 구버전 RubraGet 설치 상태에서 새 버전 `/qb` 업그레이드 및 자기 업데이트 실기 시나리오, 프록시/WPAD 환경 테스트.
