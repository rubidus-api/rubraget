# Third-Party Notices

RubraGet bundles or links against the following third-party or vendored open-source software and build tools.

## proven_c_lib

- Source: vendored in `vendor/proven/` (v0.136.0)
- License: MIT License (`vendor/proven/LICENSE`)
- Copyright (c) 2026 rubidus

`proven_c_lib` itself carries additional upstream notices in `vendor/proven/THIRD_PARTY_NOTICES.md`, summarized below:

- **nob.h** v3.8.2 (Alexey Kutepov) — MIT License or Unlicense (build driver only; not linked into binaries).
- **RFC 7932 Brotli static dictionary & transforms** — IETF Trust BCP 78 / RFC 7932 Section 4.e notice (`vendor/proven/codec/src/brotli_dict.h`).
- **CORE-MATH** (Inria and CERN; Alexei Sibidanov, Paul Zimmermann, Tom Hubrecht, and contributors) — MIT License (`vendor/proven/math/src/cm/`).
- **Unicode CLDR 49.0.0 / UCD 18.0.0 / ICU** — Unicode License V3 (`Copyright (c) 1991-2026 Unicode, Inc.`).

See `vendor/proven/THIRD_PARTY_NOTICES.md` for full verbatim notices and license texts.

## slit_gui_lib

- Source: vendored in `vendor/slit/` (v0.0.7, commit `c4fae64`)
- License: MIT License (`vendor/slit/LICENSE`)
- Copyright (c) 2026 rubidus-api

## Windows System Libraries (Linked Dynamically at Runtime)

On Windows x64, `rubraget.exe` dynamically links standard Windows OS DLLs (`KERNEL32.dll`, `USER32.dll`, `GDI32.dll`, `ADVAPI32.dll`, `SHELL32.dll`, `COMDLG32.dll`, `OLE32.dll`, `MSI.dll`, `VERSION.dll`, `WS2_32.dll`, `BCRYPT.dll`, `CRYPT32.dll`) supplied by Microsoft Windows.
