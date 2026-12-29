#!/usr/bin/env bash
#
# Finds private data in the files that git tracks or will add, and in the
# commits. It finds fixed patterns only, so it does not replace a review.

set -euo pipefail

cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
die() { printf 'error: %s\n' "$*" >&2; exit 1; }

readonly PATTERN='([0-9a-f]{2}:){5}[0-9a-f]{2}|[a-z0-9._+-]+@[a-z0-9-]+\.[a-z]{2,}|(^|[^.a-z])/(home|Users)/[a-z]|(^|[^0-9.])(192\.168|10\.[0-9]{1,3}|172\.(1[6-9]|2[0-9]|3[01]))\.[0-9]{1,3}|(gh[pousr]|github_pat)_[a-z0-9_]{20}|PRIVATE KEY[-]{5}'
readonly ALLOWED='git@github|@users\.noreply\.github\.com|noreply@github\.com'

# Prove that the pattern can match before its silence is used as a result.
# The parts are joined here so that this file does not match its own pattern.
for sample in "aa:bb:cc:dd:ee:""ff" "someone@""example.com" "see /ho""me/someone" "192.168.""1.1"; do
    grep -qiE -- "${PATTERN}" <<<"${sample}" || die "CANNOT CHECK: the pattern does not match ${sample}"
done

# Prints the matching lines of stdin that are not allowed.
matches() {
    local out rc=0
    out="$(grep -iE -- "${PATTERN}")" || rc=$?
    [[ ${rc} -le 1 ]] || die "CANNOT CHECK: grep exited ${rc}"
    [[ -n ${out} ]] || return 0
    rc=0
    grep -vE -- "${ALLOWED}" <<<"${out}" || rc=$?
    [[ ${rc} -le 1 ]] || die "CANNOT CHECK: grep exited ${rc}"
}

files="$(git ls-files --cached --others --exclude-standard -- ':!*.pdf')" || die 'CANNOT CHECK: git ls-files failed'
[[ -n ${files} ]] || die 'CANNOT CHECK: no files'
found=''
while IFS= read -r file; do
    [[ -r ${file} ]] || die "CANNOT CHECK: ${file} is not readable"
    hit="$(matches <"${file}")"
    [[ -z ${hit} ]] || found+="${file}: ${hit}"$'\n'
done <<<"${files}"

if git rev-parse --verify --quiet HEAD >/dev/null; then
    history="$(git log -p --format='%an <%ae>%n%cn <%ce>%n%B' -- . ':!*.pdf')" || die 'CANNOT CHECK: git log failed'
    hit="$(matches <<<"${history}")"
    [[ -z ${hit} ]] || found+="commits: ${hit}"$'\n'
fi

if [[ -n ${found} ]]; then
    printf '%s' "${found}" >&2
    die 'private data found, do not publish'
fi
printf 'ok: no known private data pattern in %s files or in the commits\n' "$(wc -l <<<"${files}")"
