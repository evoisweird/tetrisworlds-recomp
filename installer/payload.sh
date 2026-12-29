# Sourced by make_installer.sh and make_windows_installer.sh.
# make_payload <folder>: the port's source and the recompiler, nothing from the game
make_payload() {
    local pay=$1
    mkdir -p "$pay"/{src,tools,licenses}
    cp "$root/CMakeLists.txt" "$pay"
    cp "$root"/src/*.[ch] "$pay/src"
    cp "$root"/tools/*.py "$pay/tools"
    # The toolkit: only what building and recompiling use
    (cd "$root/xboxrecomp" && { git ls-files; git ls-files -o --exclude-standard; } | sort -u |
        grep -E '^(src|include|tools|templates/runtime|LICENSES)/|^(CMakeLists.txt|LICENSE|NOTICE)$' |
        grep -vE '/test_[^/]*\.py$|\.xbe$|^tools/(conformance|capture)/' |
        while IFS= read -r f; do if [ -f "$f" ]; then printf '%s\n' "$f"; fi; done |
        tar cf - -T -) | (mkdir "$pay/xboxrecomp" && tar xf - -C "$pay/xboxrecomp")
    cp "$root/LICENSE" "$pay/licenses/tetrisworlds-recomp.txt"
    cp "$pay/xboxrecomp/LICENSE" "$pay/licenses/xboxrecomp.txt"
    cp "$pay/xboxrecomp/NOTICE" "$pay/licenses/xboxrecomp-NOTICE.txt"
    cp "$pay/xboxrecomp/LICENSES/LGPL-2.1.txt" "$pay/licenses"
}

# no_game_data <folder>
no_game_data() {
    if find "$1" -type f | grep -iE '\.(xbe|iso|xiso|rcf|p3d|bik)$|/gen/|/output/'; then
        echo "game data in the package" >&2; exit 1
    fi
}
