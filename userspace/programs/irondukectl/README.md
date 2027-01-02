# `irondukectl`

Operator command-line utility for managing Iron Duke volumes on VictoriOS.

## Usage

```sh
irondukectl [--no-colour] [--json] <command> [path]
```

Supported commands: `mkfs`, `subvol`, `snapshot`, `send`, `recv`, `scrub`, `workspace`, `provenance`, `vector`, `bootenv`, and `conformance`.

## Accessibility

Set `NO_COLOR=1` or pass `--no-colour` to suppress terminal escape sequences. Pass `--json` for structured machine-readable diagnostics containing zero escape bytes.

## Verification

- Local `SysML` v2 model: `models/sysml/irondukectl_reqs.sysml`
- Local `Z3` proof: `verification/smt/irondukectl_proof.py`
- Host unit tests: `irondukectl_tests` and `irondukectl_asan_tests`
- Manual page: `docs/man/man1/irondukectl.1`
