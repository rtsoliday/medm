#!/usr/bin/env bash

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=tests/lib/qtedm_test_env.sh
source "${SCRIPT_DIR}/lib/qtedm_test_env.sh"

trap 'qtedm_test_cleanup $?' EXIT INT TERM

qtedm_test_setup_env
qtedm_test_start_repeater

QTEDM_BIN="${QTEDM_BIN:-$(qtedm_test_default_qtedm_bin)}"
QTEDM_CONVERT_BIN="${QTEDM_CONVERT_BIN:-}"
QTEDM_BIN="$(qtedm_test_posix_path "${QTEDM_BIN}")"
QTEDM_CONVERT_BIN="$(qtedm_test_posix_path "${QTEDM_CONVERT_BIN}")"

python3 "${SCRIPT_DIR}/testADL_SaveFiles.py" \
  --qtedm "${QTEDM_BIN}" \
  --output "${QTEDM_TEST_TMP_DIR}/qtedmTest.adl" \
  --manifest "${SCRIPT_DIR}/qtedm_roundtrip_manifest.txt" \
  "$@"

if [[ -z "${QTEDM_CONVERT_BIN}" || ! -x "${QTEDM_CONVERT_BIN}" ]]; then
  echo "qtedm-convert binary not found or not executable: ${QTEDM_CONVERT_BIN}" >&2
  exit 1
fi

"${QTEDM_CONVERT_BIN}" --help \
  | grep -q "Exit status: 0 complete, 2 converted with warnings, 1 fatal"

conversion_dir="${QTEDM_TEST_TMP_DIR}/display-import-conversion"
mkdir -p "${conversion_dir}"
set +e
"${QTEDM_CONVERT_BIN}" \
  --output "$(qtedm_test_native_path "${conversion_dir}/converted.adl")" \
  --report "$(qtedm_test_native_path "${conversion_dir}/report.json")" \
  --source-copy "$(qtedm_test_native_path "${conversion_dir}/source.ui")" \
  "$(qtedm_test_native_path "${SCRIPT_DIR}/fixtures/display_import/caqtdm_mixed.ui")"
conversion_status=$?
set -e
if [[ "${conversion_status}" -ne 2 ]]; then
  echo "Expected warning conversion exit status 2, got ${conversion_status}" >&2
  exit 1
fi
test -s "${conversion_dir}/converted.adl"
test -s "${conversion_dir}/report.json"
cmp -s "${SCRIPT_DIR}/fixtures/display_import/caqtdm_mixed.ui" \
  "${conversion_dir}/source.ui"
grep -q "qtedm_tabbed_display" "${conversion_dir}/converted.adl"
grep -q "qtedm_ndarray_image" "${conversion_dir}/converted.adl"
grep -q '"schema_version": 1' "${conversion_dir}/report.json"

set +e
"${QTEDM_CONVERT_BIN}" "$(qtedm_test_native_path "${SCRIPT_DIR}/index.adl")" >/dev/null 2>&1
fatal_status=$?
set -e
if [[ "${fatal_status}" -ne 1 ]]; then
  echo "Expected unsupported-format exit status 1, got ${fatal_status}" >&2
  exit 1
fi

# A -dg position is applied from the event loop after the display opens,
# when the function that scheduled the move has returned.
set +e
"${QTEDM_BIN}" -local -x -dg +10+20 -testExitAfterMs 500 \
  "$(qtedm_test_native_path "${SCRIPT_DIR}/index.adl")" >/dev/null 2>&1
geometry_status=$?
set -e
if [[ "${geometry_status}" -ne 0 ]]; then
  echo "Expected qtedm -dg +10+20 exit status 0, got ${geometry_status}" >&2
  exit 1
fi

# QApplication removes --session from the arguments, so only the program itself
# shows that the name reaches the restore. No session has this name.
session_log="${QTEDM_TEST_TMP_DIR}/session.log"
"${QTEDM_BIN}" -local --session qtedm-cli-test_missing \
  -testExitAfterMs 100 >/dev/null 2>"${session_log}" || true
if ! grep -q "session restore failed: .*qtedm-cli-test_missing" \
    "${session_log}"; then
  echo "qtedm --session did not try to restore the named session:" >&2
  cat "${session_log}" >&2
  exit 1
fi
