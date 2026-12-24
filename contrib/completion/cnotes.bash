# bash completion for cnotes. Installed by `make install`; or source it from
# ~/.bashrc:  . /path/to/cnotes/contrib/completion/cnotes.bash
# Completes commands, options, note names, tags and the vault directory.

_cnotes_help_topics="links pictures tasks repeats search tags daily templates folders print sessions snapshots certs changes handoff incidents baselines hardening patches findings databases sql inventory capture network subnet nmap tables reports publish sync vim settings tutorial courses commands keys"
_cnotes_commands="attach list search links backlinks mentions headings properties rename-property trash restore tags daily new rename move delete check tasks done remind ssh connect sftp import status inventory fanout backup backups backup-diff snapshot snapshots snapshot-diff certs scan capture nmap jobs engagement loot ir case baseline drift harden patches findings finding cvss net log ticket tickets snip report timesheet table sql secret handoff change changes publish spell print sync subnet config setup tutorial guide help playground course dump"

# The --vault given so far on the line, as arguments for cnotes.
_cnotes_vault_args() {
    local i
    for ((i = 1; i < COMP_CWORD; i++)); do
        case "${COMP_WORDS[i]}" in
            -V|--vault) printf '%s\n' --vault "${COMP_WORDS[i+1]/#\~/$HOME}"; return ;;
            --vault=*) local v=${COMP_WORDS[i]#--vault=}; printf '%s\n' --vault "${v/#\~/$HOME}"; return ;;
        esac
    done
}

# Adds the lines of "$1" that start with the word being completed (ignoring
# case; for a path, its last part counts too), quoted for the shell.
_cnotes_add() {
    local cur=$2 line
    cur=${cur//\\/}                       # "C\ No" as typed -> "C No"
    cur=${cur#[\"\']}
    cur=${cur,,}
    while IFS= read -r line; do
        [[ -n $line ]] || continue
        local low=${line,,}
        if [[ $low == "$cur"* || ${low##*/} == "$cur"* ]]; then
            COMPREPLY+=("$(printf '%q' "$line")")
        fi
    done <<< "$1"
}

_cnotes() {
    local cur=${COMP_WORDS[COMP_CWORD]} prev=${COMP_WORDS[COMP_CWORD-1]}
    local -a vault
    mapfile -t vault < <(_cnotes_vault_args)
    COMPREPLY=()

    case $prev in
        -V|--vault)
            compopt -o dirnames 2>/dev/null
            COMPREPLY=($(compgen -d -- "$cur"))
            return ;;
        --template)
            _cnotes_add "$(cnotes "${vault[@]}" list 2>/dev/null | sed -n 's|^templates/||p')" "$cur"
            return ;;
        --at|--copies|--lines) return ;;
        --printer)
            _cnotes_add "$(lpstat -e 2>/dev/null)" "$cur"
            return ;;
    esac

    # the command and the arguments after it
    local cmd= i nargs=0
    for ((i = 1; i < COMP_CWORD; i++)); do
        case ${COMP_WORDS[i]} in
            -V|--vault) ((i++)) ;;
            --template|--at|--printer|--copies|--lines) ((i++)) ;;
            -*) ;;
            @) ;;                           # user@host: bash splits at the @
            *) [[ ${COMP_WORDS[i+1]} == @ ]] && continue
               if [[ -z $cmd ]]; then cmd=${COMP_WORDS[i]}; else ((nargs++)); fi ;;
        esac
    done

    if [[ $cur == -* ]]; then
        local opts="--vault --json --xlsx --help --version"
        case $cmd in
            rename|move|delete|rename-property|restore) opts+=" --dry-run" ;;
            ssh|connect) ((nargs == 0)) && opts+=" --record --no-record --dry-run" ;;
            sftp) ((nargs == 0)) && opts+=" --pane --dry-run" ;;
            setup) opts+=" --check" ;;
            tutorial) opts+=" --lesson --restart" ;;
            import) ((nargs == 0)) && { COMPREPLY=($(compgen -W "ssh-config csv ansible nmap masscan rustscan naabu nuclei httpx ffuf feroxbuster gobuster testssl nessus burp nikto schema" -- "$cur")); return; }
                    opts+=" --folder --update --replace --dry-run" ;;
            status) opts+=" --tsv --timeout" ;;
            inventory) opts+=" --csv --template" ;;
            report) opts+=" --from --to" ;;
            sync) ((nargs == 0)) && { COMPREPLY=($(compgen -W "setup create status" -- "$cur")); return; } ;;
            timesheet) opts+=" --from --to" ;;
            table) opts+=" --csv" ;;
            sql) opts+=" --save --write --csv --timeout" ;;
            secret) opts+=" --check" ;;
            handoff) opts+=" --save --days --xlsx" ;;
            change) opts+=" --close --title" ;;
            changes) opts+=" --all" ;;
            publish) opts+=" --to --title --dry-run" ;;
            spell) opts+=" --add" ;;
            print) opts+=" --printer --copies --lines --dry-run --browser --list" ;;
            attach) opts+=" --clipboard --print --dry-run" ;;
            playground) opts+=" --reset" ;;
            course) opts+=" --lesson --restart --verify --quiz --practice --exam --count --minutes --seed --progress --review" ;;
            snapshot-diff) opts+=" --with" ;;
            fanout) opts+=" --jobs --timeout --no-note --command --dry-run" ;;
            backup) opts+=" --jobs --timeout --command --dry-run" ;;
            subnet) opts+=" --split" ;;
            log) opts+=" --ticket --spent --close" ;;
            ticket) opts+=" --copy --close --reopen" ;;
            tickets) opts+=" --all" ;;
            snip) opts+=" --copy" ;;
            scan) opts+=" --ports --names --add --folder --timeout" ;;
            capture) opts+=" -i --interface --filter --count --seconds --sudo --note --dry-run" ;;
            nmap) opts+=" --sudo --bg --folder --label --resume --dry-run" ;;
            jobs) ;;
            engagement) opts+=" new --dir" ;;
            loot) ;;
            ir) opts+=" here pieces --sudo --days --only --history --note --no-note --dry-run" ;;
            case) opts+=" new add --dir --at" ;;
            baseline) opts+=" here all --sudo --replace --jobs --no-note --dry-run" ;;
            harden) opts+=" here all checks --sudo --accept --quiet --jobs --no-note --dry-run" ;;
            patches) opts+=" here all --sudo --refresh --note --quiet --jobs --no-note --dry-run" ;;
            findings) opts+=" --all --json --csv --xlsx" ;;
            finding) opts+=" collect new at rate fixed open accept false merge report --severity --cvss --at --why --html --docx --dry-run" ;;
            cvss) opts+=" 3.1 4.0 --json" ;;
            drift) opts+=" here all --last --accept --quiet --jobs --no-note --dry-run" ;;
            net) opts+=" --note --dry-run" ;;
            snapshot) opts+=" --jobs --timeout --dry-run" ;;
            certs) opts+=" --ports --days --jobs --timeout --dry-run" ;;
            tasks) opts+=" --all" ;;
            new) opts+=" --template" ;;
            remind) opts+=" --scheduled --at" ;;
        esac
        COMPREPLY=($(compgen -W "$opts" -- "$cur"))
        return
    fi

    if [[ -z $cmd ]]; then
        COMPREPLY=($(compgen -W "$_cnotes_commands" -- "$cur"))
        [[ ${#COMPREPLY[@]} -eq 0 ]] && { compopt -o dirnames 2>/dev/null; COMPREPLY=($(compgen -d -- "$cur")); }
        return
    fi

    case $cmd in
        links|backlinks|mentions|headings|properties|delete|print)
            ((nargs == 0)) && _cnotes_add "$(cnotes "${vault[@]}" list 2>/dev/null)" "$cur" ;;
        rename-property)
            ((nargs == 0)) && _cnotes_add "$(cnotes "${vault[@]}" properties 2>/dev/null | cut -f1)" "$cur" ;;
        restore)
            ((nargs == 0)) && _cnotes_add "$(cnotes "${vault[@]}" trash 2>/dev/null | cut -f3 | sed 's|^\.trash/||; s|\.md$||')" "$cur" ;;
        sql|secret|capture|ir|baseline|drift|harden|patches|findings)
            ((nargs == 0)) && _cnotes_add "$(cnotes "${vault[@]}" ssh 2>/dev/null)" "$cur" ;;
        nmap)                               # a profile, then hosts, folders, #tags
            if ((nargs == 0)); then
                COMPREPLY=($(compgen -W "find top full udp svc vuln os profiles" -- "$cur"))
            fi
            _cnotes_add "$(cnotes "${vault[@]}" ssh 2>/dev/null)" "$cur" ;;
        jobs)
            ((nargs == 0)) && COMPREPLY=($(compgen -W "log stop clear" -- "$cur")) ;;
        net)                                # a check, then a host
            if ((nargs == 0)); then
                COMPREPLY=($(compgen -W "ping trace dns port http" -- "$cur"))
            elif ((nargs == 1)); then
                _cnotes_add "$(cnotes "${vault[@]}" ssh 2>/dev/null)" "$cur"
            fi ;;
        ssh|connect|sftp)                   # a host; user@ kept in front
            if ((nargs == 0)); then
                local user=
                [[ $cur == *@* ]] && user=${cur%@*}@
                [[ $prev == @ ]] && user=@     # readline replaces from the @
                _cnotes_add "$(cnotes "${vault[@]}" ssh 2>/dev/null)" "${cur#*@}"
                COMPREPLY=("${COMPREPLY[@]/#/$user}")
            fi ;;
        rename|move|done)
            ((nargs == 0)) && _cnotes_add "$(cnotes "${vault[@]}" list 2>/dev/null)" "$cur" ;;
        attach)                             # a note, then files
            if ((nargs == 0)); then
                _cnotes_add "$(cnotes "${vault[@]}" list 2>/dev/null)" "$cur"
            else
                compopt -o filenames 2>/dev/null; COMPREPLY=($(compgen -f -- "$cur"))
            fi ;;
        help)                               # (cnotes help TOPIC: a word for each)
            ((nargs == 0)) && COMPREPLY=($(compgen -W "$_cnotes_help_topics" -- "$cur")) ;;
        search)
            if [[ ${cur#\\} == \#* ]]; then
                _cnotes_add "$(cnotes "${vault[@]}" tags 2>/dev/null | cut -f1 | sed 's/^/#/')" "$cur"
            else
                COMPREPLY=($(compgen -W "tag: file: path: content: line: task: task-todo: task-done:" -- "$cur"))
                compopt -o nospace 2>/dev/null
            fi ;;
    esac
}

complete -F _cnotes cnotes
