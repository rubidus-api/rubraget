# 다운로드 대기열, 보안 및 MSI 설치

RubraGet은 영구 대기열로 다운로드를 직렬 처리하며, `msiexec.exe`를 호출하기 전에 TLS 인증서·리다이렉트·암호화 해시를 검증합니다.

## 영구 대기열과 `.part` 이어받기

대기열 항목은 활성 설정 폴더의 `queue.ini`에 원자적으로 기록됩니다. 비정상 종료로 `RUNNING` 상태에 남아 있던 항목은 다음 실행 시 `FAILED`로 복원되어 사용자 확인 없이 재실행되지 않습니다.

전송 중인 파일은 `<대상파일>.part`에 기록되며 HTTP `ETag`, `Last-Modified`, `Content-Length` 메타데이터를 함께 유지합니다.

- **강한(strong)** `ETag` 검증자 또는 유효한 `Last-Modified` 타임스탬프가 있을 때만 `If-Range` + `Range: bytes=<offset>-` 이어받기를 요청합니다.
- `206 Partial Content` 응답에서는 `Content-Range` 범위를 검증한 뒤 이어 씁니다.
- `200 OK` 응답은 0바이트부터 깨끗하게 다시 시작합니다.
- `416 Range Not Satisfiable` 응답은 로컬 크기와 서버 `Content-Range` 전체 크기를 대조해 불일치 시 처음부터 다시 받습니다.
- 일시적 오류는 제한된 재시도 간격(`2초`, `5초`, `10초`)으로 백오프합니다.
- 완료 및 해시 검증이 끝나면 `MoveFileExW`로 `.part`를 최종 파일명으로 원자적 교체합니다.

## HTTPS, 다운그레이드 방지 및 체크섬 검증

- **TLS 검증**: `proven_c_lib`(`proven_http_client` + `proven_tls_http_wrap`)와 Windows `crypt32` 시스템 루트 CA 저장소로 HTTPS 인증서를 검증합니다.
- **무단 다운그레이드 차단**: 리다이렉트나 URL이 `https://`에서 `http://`로 내려갈 때는 자동으로 진행하지 않고 항목마다 사용자 확인을 요청합니다.
- **자격 증명 보호**: URL의 사용자 정보(`user:pass@host`)는 UI 로그와 오류에서 마스킹하며, 내보내기 INI/TOML에서는 제거합니다.
- **다중 형식 체크섬 검증**: 일반 16진수 해시, 알고리즘 접두사(`sha256:...`), GNU `SHA256SUMS` 파일, GitHub Releases 자산 `digest` 메타데이터를 스트리밍 `MD5`, `SHA1`, `SHA256`, `SHA512`로 검증합니다.

## 안전한 `msiexec.exe` 실행

RubraGet은 `GetSystemDirectoryW`로 Windows 시스템 디렉터리를 직접 얻어 `CreateProcessW`로 `msiexec.exe`를 실행합니다(`cmd.exe`나 PowerShell을 거치지 않습니다).

- **기본 명령**: `msiexec.exe /i "<다운로드한_msi_경로>" /qb` — 기본 진행 UI를 표시하며 관리자 권한이 필요하면 Windows Installer가 UAC 프롬프트를 띄웁니다. 기본값으로 무음 `/qn`을 쓰지 않습니다.
- **전체 UI 선택**: Settings에서 **Basic MSI UI (`/qb`)** 옵션을 끄면 대화형 마법사 UI(`/i "<path>"`)로 실행합니다.
- **선택적 자동 설치**: 기본값은 비활성(`0`)입니다. 전역 또는 프리셋별로 자동 설치를 켠 경우에도 해시 검증 완료 후 상태가 `Not installed` 또는 `Update needed`일 때만 설치하며, `Up to date`와 `Local newer`는 건너뜁니다.
- **수동 설치**: 내려받은 `.msi`의 **Install** 버튼을 누르면 실행 전 확인 대화상자를 표시합니다.
- **자기 업데이트 도우미 (`--self-update`)**: `RubraGet` 자신을 업데이트할 때는 실행 파일을 `%TEMP%\rubraget-updater.exe`로 복사해 `--self-update` 모드로 실행한 뒤 본 프로세스를 종료합니다. 도우미가 부모 PID 종료를 기다린 뒤 파일 잠금 없이 `msiexec.exe /i "<path>" /qb`를 동기 실행하고, 설치가 끝나면 새 `rubraget.exe`를 재실행하며 다음 시작 시 임시 도우미를 삭제합니다.
- **자기 삭제 (`Settings -> Uninstall RubraGet...`)**: 설치된 `ProductCode` GUID 또는 셸 메타문자가 없는 명시적 포터블 경로(`rubraget.exe`, `rubraget.ini`, `queue.ini`)만 검증한 뒤 `%TEMP%` 작업 디렉터리에서 실행되는 자체 삭제 `.bat` 스크립트를 생성해 부모 PID 종료 대기 후 `%SystemRoot%\System32\msiexec.exe /x {ProductCode}` 실행 또는 포터블 파일을 지우고 스크립트 자신도 삭제(`del /f /q "%~f0"`)합니다.
