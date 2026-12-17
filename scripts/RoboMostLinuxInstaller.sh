#!/bin/sh
set -eu
version='@VERSION@'
app_name='@APP_NAME@'
payload_line='@PAYLOAD_LINE@'
payload_hash='@PAYLOAD_HASH@'
all_components='@ALL_COMPONENTS@'
file_manifest='.robomost-installed-files'
legacy_manifest='.robomost-legacy-files'
lego=112
zmrobo=896
arduino=13312
spatial=2056
vex=16384
roboforma=32768

normalize_install_language() {
    case "$1" in
        zh|zh-Hans|zh_Hans*|zh_CN*|zh_SG*) printf '%s' zh-Hans ;;
        be|be[-_.]*) printf '%s' be ;;
        kk|kk[-_.]*) printf '%s' kk ;;
        en|en[-_.]*) printf '%s' en ;;
        *) printf '%s' ru ;;
    esac
}

install_language=$(normalize_install_language "${LC_ALL:-${LC_MESSAGES:-${LANG:-ru}}}")
@INSTALL_MESSAGES@

fail() {
    printf '%s\n' "$*" >&2
    exit 1
}

usage() {
    printf '%s\n' "$(install_message 21 "$version")" \
        "$(install_message 22)" \
        "$(install_message 23)" \
        "$(install_message 24)" \
        "$(install_message 25)" \
        "$(install_message 26)" \
        "$(install_message 27)" \
        "$(install_message 28)" \
        '--lang ru|en|zh-Hans|be|kk'
}

prefix=$HOME/.local/opt
components=
without_forma=false
uninstall=false
help_requested=false
while [ "$#" -gt 0 ]; do
    case "$1" in
        --help) help_requested=true; shift ;;
        --lang) [ "$#" -ge 2 ] || { usage; exit 2; }; install_language=$(normalize_install_language "$2"); shift 2 ;;
        --prefix) [ "$#" -ge 2 ] || fail "$(install_message 37)"; prefix=$2; shift 2 ;;
        --without-roboforma) without_forma=true; shift ;;
        --components) [ "$#" -ge 2 ] || fail "$(install_message 38)"; components=$2; shift 2 ;;
        --uninstall) uninstall=true; shift ;;
        *) fail "$(install_message 40)" ;;
    esac
done
if [ "$help_requested" = true ]; then usage; exit 0; fi
[ "$uninstall" = false ] || [ -z "$components" ] || fail "$(install_message 43)"
case "$prefix" in /*) ;; *) fail "$(install_message 44)" ;; esac
[ "$(uname -s)" = Linux ] && [ "$(uname -m)" = x86_64 ] ||
    fail "$(install_message 46)"
[ "$(id -u)" -ne 0 ] || fail "$(install_message 47)"
for utility in tar xz tail sha256sum flock find awk xargs; do
    command -v "$utility" >/dev/null || fail "$(install_message 49 "$utility")"
done

umask 022
[ "$uninstall" = true ] || mkdir -p -- "$prefix"
[ -d "$prefix" ] || fail "$(install_message 54)"
prefix=$(cd -- "$prefix" && pwd -P)
target=$prefix/robomost-alpha
case "$target" in *[[:cntrl:]]*) fail "$(install_message 57)" ;; esac
exec 9>"$prefix/.robomost-alpha.install-lock"
flock -n 9 || fail "$(install_message 59)"
if [ -e "$target" ] || [ -L "$target" ]; then
    [ ! -L "$target" ] && [ -d "$target" ] &&
        [ ! -L "$target/.robomost-installation" ] && [ -f "$target/.robomost-installation" ] &&
        [ "$(cat "$target/.robomost-installation")" = 'RoboMost Alpha linux-x86_64' ] ||
        fail "$(install_message 64 "$target")"
fi

applications=${XDG_DATA_HOME:-$HOME/.local/share}/applications
case "$applications" in /*) ;; *) applications=$HOME/.local/share/applications ;; esac
# Desktop entries interpret the escaping in Exec in two passes.
exec_path=$(printf '%s' "$target/robomost" | sed 's/["`$\\]/\\&/g; s/%/%%/g; s/\\/\\\\/g')

safe_installed_path() {
    ancestor=$1
    while [ "$ancestor" != . ]; do
        [ ! -L "$ancestor" ] || return 1
        ancestor=${ancestor%/*}
    done
}

split_file_manifest() {
    LC_ALL=C MANIFEST_FILES="$1" MANIFEST_DIRS="$2" awk '
        BEGIN { files = ENVIRON["MANIFEST_FILES"]; directories = ENVIRON["MANIFEST_DIRS"] }
        function safe(path, relative) {
            relative = substr(path, 3)
            return substr(path, 1, 2) == "./" && relative != "" && path !~ /[[:cntrl:]\\]/ &&
                relative !~ /(^|\/)\.\.?($|\/)/ && relative !~ /(^\/|\/\/|\/$)/
        }
        substr($0, 1, 2) == "F " {
            hash = substr($0, 3, 64)
            path = substr($0, 69)
            if (length(hash) != 64 || hash ~ /[^0-9a-f]/ || substr($0, 67, 2) != "  " || !safe(path)) exit 1
            print substr($0, 3) > files
            next
        }
        substr($0, 1, 2) == "D " {
            path = substr($0, 3)
            if (!safe(path)) exit 1
            print path > directories
            next
        }
        { exit 1 }
    ' "$3"
}

preserve_existing_files() (
    [ -d "$target" ] || return 0
    cd -- "$target"
    : >"$work/old-hashes"
    if [ -e "$file_manifest" ] || [ -L "$file_manifest" ]; then
        [ -f "$file_manifest" ] && [ ! -L "$file_manifest" ] || fail "$(install_message 110)"
        split_file_manifest "$work/old-hashes" /dev/null "$file_manifest" || fail "$(install_message 110)"
    fi
    while IFS= read -r record; do
        path=${record#*  }
        if [ -f "$path" ] && safe_installed_path "$path"; then printf '%s\n' "$record"; fi
    done <"$work/old-hashes" >"$work/old-regular"
    LC_ALL=C sha256sum --check --ignore-missing --strict "$work/old-regular" >"$work/old-results" 2>/dev/null || :
    {
        sed -n 's/: OK$//p' "$work/old-results"
        printf '%s\n' "./$file_manifest" ./.robomost-installation ./RoboMostAlpha.install.ini
    } | tr '\n' '\000' | LC_ALL=C sort -zu >"$work/old-owned"
    find . -mindepth 1 \( ! -type d -o -empty \) -print0 | LC_ALL=C sort -z >"$work/old-entries"
    LC_ALL=C comm -z -23 "$work/old-entries" "$work/old-owned" >"$work/old-personal"
    xargs -0 -r sh -c '
        set -eu
        stage=$1
        backup=$2
        shift 2
        for path do
            if [ -d "$path" ] && [ ! -L "$path" ] && [ -d "$stage/$path" ]; then
                continue
            fi
            directory=${path%/*}
            destination=$stage
            if [ -e "$stage/$path" ] || [ -L "$stage/$path" ] ||
                ! mkdir -p -- "$stage/$directory" 2>/dev/null; then
                destination=$backup
                mkdir -p -- "$destination/$directory"
            fi
            cp -a -- "$path" "$destination/$path"
        done
    ' preserve "$work/new" "$work/personal-backup" <"$work/old-personal"
)

uninstall_app() (
    [ -d "$target" ] || fail "$(install_message 54)"
    work=$(mktemp -d "$prefix/.robomost-uninstall.XXXXXXXX")
    trap 'rm -rf -- "$work"' EXIT
    trap 'exit 1' HUP INT TERM
    manifest="$work/manifest"
    if [ -e "$target/$file_manifest" ] || [ -L "$target/$file_manifest" ]; then
        [ -f "$target/$file_manifest" ] && [ ! -L "$target/$file_manifest" ] || fail "$(install_message 110)"
        manifest="$target/$file_manifest"
    elif ! tail -n "+$payload_line" "$0" | tar -xJOf - "./$legacy_manifest" >"$manifest" 2>/dev/null; then
        # An older package without a file list can still remove the app
        # entry points and leave ownership of its other files undisturbed.
        : >"$manifest"
    fi
    cd -- "$target"
    : >"$work/files"
    : >"$work/directories"
    split_file_manifest "$work/files" "$work/directories" "$manifest" || fail "$(install_message 110)"
    while IFS= read -r record; do
        hash=${record%% *}
        path=${record#"$hash  "}
        if [ -f "$path" ] && safe_installed_path "$path"; then printf '%s\n' "$record"; fi
    done <"$work/files" >"$work/regular"
    # Ignore mismatches: locally modified files must be kept.
    LC_ALL=C sha256sum --check --ignore-missing --strict "$work/regular" >"$work/results" 2>/dev/null || :
    sed -n 's/: OK$//p' "$work/results" | while IFS= read -r path; do
        if safe_installed_path "$path"; then printf '%s\000' "$path"; fi
    done >"$work/remove"
    xargs -0 -r rm -f -- <"$work/remove"
    if [ "$manifest" = "$work/manifest" ] && [ ! -s "$manifest" ]; then
        rm -f -- ./RoboMost ./robomost ./robomost-avr-helper
    fi
    while IFS= read -r path; do
        if safe_installed_path "$path"; then rmdir -- "$path" 2>/dev/null || :; fi
    done <"$work/directories"
    rm -f -- "./$file_manifest" ./RoboMostAlpha.install.ini ./.robomost-installation
    launcher="$applications/robomost-alpha.desktop"
    if [ -f "$launcher" ] && [ ! -L "$launcher" ] && grep -Fxq -- "Exec=\"$exec_path\" %f" "$launcher"; then
        rm -f -- "$launcher"
    fi
    cd -- "$prefix"
    printf '%s\n' "$(install_message 186 "$app_name")"
    if ! rmdir -- "$target" 2>/dev/null; then
        printf '%s\n' "$(install_message 188 "$target")"
    fi
)

if [ "$uninstall" = true ]; then
    uninstall_app
    exit 0
fi

selection=$all_components
if [ -z "$components" ] && [ -f "$target/RoboMostAlpha.install.ini" ]; then
    previous=$(sed -n 's/\r$//; s/^Selected=//p' "$target/RoboMostAlpha.install.ini")
    schema=$(sed -n 's/\r$//; s/^Schema=//p' "$target/RoboMostAlpha.install.ini")
    case "$previous" in
        [0-9]|[1-9][0-9]|[1-9][0-9][0-9]|[1-9][0-9][0-9][0-9]|[1-9][0-9][0-9][0-9][0-9])
            if [ "$schema" = 2 ]; then
                [ "$((previous & all_components))" -ne "$previous" ] || selection=$previous
                vex_option=$(sed -n 's/\r$//; s/^VexOption=//p' "$target/RoboMostAlpha.install.ini")
                if [ -z "$vex_option" ] && [ "$previous" -eq "$((all_components & ~vex & ~roboforma))" ]; then
                    selection=$all_components
                fi
            elif [ -z "$schema" ] && [ "$previous" -le 15 ]; then
                selection=0
                if [ "$((previous & 1))" -ne 0 ]; then selection=$((selection | lego)); fi
                if [ "$((previous & 2))" -ne 0 ]; then selection=$((selection | zmrobo)); fi
                if [ "$((previous & 4))" -ne 0 ]; then selection=$((selection | arduino)); fi
                if [ "$((previous & 8))" -ne 0 ]; then selection=$((selection | spatial)); fi
            fi
            ;;
    esac
fi
case "$components" in
    '') ;;
    all) selection=$all_components ;;
    none) selection=0 ;;
    *)
        selection=0
        list=$components
        while [ -n "$list" ]; do
            case "${list%%,*}" in
                lego) selection=$((selection | lego)) ;;
                zmrobo) selection=$((selection | zmrobo)) ;;
                arduino) selection=$((selection | arduino)) ;;
                3d) selection=$((selection | 8)) ;;
                ev3) selection=$((selection | 16)) ;;
                nxt) selection=$((selection | 32)) ;;
                spike) selection=$((selection | 64)) ;;
                e6) selection=$((selection | 128)) ;;
                m6) selection=$((selection | 256)) ;;
                e7) selection=$((selection | 512)) ;;
                uno) selection=$((selection | 1024)) ;;
                aquarobots) selection=$((selection | 2048)) ;;
                nano) selection=$((selection | 4096)) ;;
                mega) selection=$((selection | 8192)) ;;
                vex) selection=$((selection | vex)) ;;
                roboforma) selection=$((selection | roboforma)) ;;
                *) fail "$(install_message 238 "${list%%,*}")" ;;
            esac
            case "$list" in
                *,) fail "$(install_message 241)" ;;
                *,*) list=${list#*,} ;;
                *) list= ;;
            esac
        done
        ;;
esac

mkdir -p -- "$applications"
work=$(mktemp -d "$prefix/.robomost-install.XXXXXXXX")
desktop_tmp=
retained_backup=
swapped=false
committed=false
cleanup() {
    if [ "$committed" = false ]; then
        if [ "$swapped" = true ]; then
            mv -T -- "$target" "$work/failed"
        fi
        if [ -d "$work/previous" ]; then
            mv -T -- "$work/previous" "$target" || return
        fi
        [ -z "$retained_backup" ] || rm -rf -- "$retained_backup"
    fi
    [ -z "$desktop_tmp" ] || rm -f -- "$desktop_tmp"
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
mkdir -- "$work/new"

printf '%s\n' "$(install_message 272)"
actual_hash=$(tail -n "+$payload_line" "$0" | sha256sum)
[ "${actual_hash%% *}" = "$payload_hash" ] || fail "$(install_message 274)"
printf '%s\n' "$(install_message 275)"
if [ "$without_forma" = true ]; then selection=$((selection & ~roboforma)); fi
# The package generator derives this list from the same component rules as Windows.
while IFS='|' read -r any required path; do
    if [ -n "$path" ] && { [ "$((selection & any))" -eq 0 ] || [ "$((selection & required))" -ne "$required" ]; }; then
        printf '%s\n' "$path"
    fi
done >"$work/exclude" <<'ROBOMOST_COMPONENT_FILES'
@COMPONENT_FILES@
ROBOMOST_COMPONENT_FILES
printf '%s\n' "./$legacy_manifest" >>"$work/exclude"
tail -n "+$payload_line" "$0" | tar --anchored --no-wildcards -X "$work/exclude" -xJf - --no-same-owner -C "$work/new"

result=$(QT_QPA_PLATFORM=offscreen "$work/new/robomost" --version) ||
    fail "$(install_message 288)"
[ "$result" = "RoboMostAlpha $version" ] || fail "$(install_message 289 "$result")"
(
    cd -- "$work/new"
    find . -type f -exec sha256sum -- {} + >"$work/file-hashes"
    find . -depth -mindepth 1 -type d -printf 'D %p\n'
    sed 's/^/F /' "$work/file-hashes"
) >"$work/manifest"
split_file_manifest /dev/null /dev/null "$work/manifest" || fail "$(install_message 296)"
mv -- "$work/manifest" "$work/new/$file_manifest"
printf '%s\n' 'RoboMost Alpha linux-x86_64' >"$work/new/.robomost-installation"
printf '[Components]\nSchema=2\nSelected=%s\nVexOption=1\nFormaOption=1\n[Localization]\nLanguage=%s\nInstallationId=%s\n' \
    "$selection" "$install_language" "${work##*.}" >"$work/new/RoboMostAlpha.install.ini"
if [ -d "$target" ]; then
    printf '%s\n' "$(install_message 301 "$target")"
    preserve_existing_files
    if [ -d "$work/personal-backup" ]; then
        retained_backup=$(mktemp -d "$prefix/robomost-update-backup.XXXXXXXX")
        chmod 700 -- "$work/personal-backup"
        mv -T -- "$work/personal-backup" "$retained_backup"
    fi
fi

desktop_tmp=$(mktemp "$applications/.robomost-alpha.XXXXXXXX")
icon_path=$(printf '%s' "$target/resources/icons/robomost-256.png" | sed 's/\\/\\\\/g')
printf '%s\n' '[Desktop Entry]' 'Type=Application' "Name=$app_name" \
    "Comment=$(install_message 313)" "Exec=\"$exec_path\" %f" "Icon=$icon_path" \
    'Terminal=false' 'Categories=Development;Education;' >"$desktop_tmp"
chmod 644 "$desktop_tmp"

if [ -d "$target" ]; then
    mv -T -- "$target" "$work/previous"
fi
mv -T -- "$work/new" "$target"
swapped=true
mv -fT -- "$desktop_tmp" "$applications/robomost-alpha.desktop"
committed=true

printf '%s\n' "$(install_message 325a "$version")" "$(install_message 325b "$app_name")" \
    "$(install_message 326 "$target")"
if [ -n "$retained_backup" ]; then
    printf '%s\n' "$(install_message 328 "$retained_backup")"
fi
if [ "$((selection & (zmrobo | spatial | 64)))" -ne 0 ] && ! command -v python3 >/dev/null; then
    printf '%s\n' "$(install_message 331)"
fi
if [ "$((selection & (16 | 2048)))" -ne 0 ] && ! command -v g++ >/dev/null && ! command -v clang++ >/dev/null; then
    printf '%s\n' "$(install_message 334)"
fi
exit 0
