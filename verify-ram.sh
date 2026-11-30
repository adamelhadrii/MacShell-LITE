#!/usr/bin/env bash
# Prints the resident memory of every shell process, then the total against the budget.
# Exit status: 0 within budget, 1 over budget, 2 not all resident parts are running.
BUDGET_MB="${MACSHELL_BUDGET_MB:-90}"

# kernel process names are cut to 15 characters
RESIDENT=(waybar nwg-dock-hyprla swaync)
ON_DEMAND=(fuzzel hyprlock)
HELPERS=(awww-daemon hypridle)

declare -A LABEL=([nwg-dock-hyprla]=nwg-dock-hyprland)
rss_total=0 pss_total=0 swap_total=0 down=0

field() { awk -v k="$1:" '$1 == k { print $2; found = 1 } END { if (!found) print 0 }' "$2" 2>/dev/null || echo 0; }
mb()    { awk -v k="$1" 'BEGIN { printf "%.1f", k / 1024 }'; }

row() {  # row NAME COUNT?  -> prints one line per process, adds to totals when COUNT=1
    local name="$1" count="$2" pid rss pss swap found=1
    for pid in $(pgrep -u "$(id -u)" -x "$name"); do
        rss=$(field VmRSS "/proc/$pid/status")
        swap=$(field VmSwap "/proc/$pid/status")
        pss=$(field Pss "/proc/$pid/smaps_rollup")
        printf '  %-20s %7s %9s %9s %9s\n' "${LABEL[$name]:-$name}" "$pid" "$(mb "$rss")" "$(mb "$pss")" "$(mb "$swap")"
        if [[ $count == 1 ]]; then
            rss_total=$((rss_total + rss)); pss_total=$((pss_total + pss)); swap_total=$((swap_total + swap))
        fi
        found=0
    done
    return $found
}

printf '  %-20s %7s %9s %9s %9s\n' PROCESS PID "RSS MB" "PSS MB" "SWAP MB"

echo "Shell (counted against the budget)"
for p in "${RESIDENT[@]}"; do
    row "$p" 1 || { printf '  %-20s %7s\n' "${LABEL[$p]:-$p}" "DOWN"; down=1; }
done
for p in "${ON_DEMAND[@]}"; do
    row "$p" 1 || printf '  %-20s %7s %9s\n' "$p" "-" "0.0"
done

shell_rss=$rss_total shell_pss=$pss_total shell_swap=$swap_total

echo "Helpers (wallpaper and idle daemon)"
for p in "${HELPERS[@]}"; do row "$p" 1 || true; done

others=$(pgrep -u "$(id -u)" -x 'qs|quickshell|mpvpaper|nm-applet')
if [[ -n $others ]]; then
    echo "Also running, not part of this shell and not counted"
    for p in qs quickshell mpvpaper nm-applet; do row "$p" 0 || true; done
fi

echo
printf 'TOTAL shell:            RSS %s MB   PSS %s MB   swapped %s MB\n' "$(mb $shell_rss)" "$(mb $shell_pss)" "$(mb $shell_swap)"
printf 'TOTAL shell + helpers:  RSS %s MB   PSS %s MB   swapped %s MB\n' "$(mb $rss_total)" "$(mb $pss_total)" "$(mb $swap_total)"
echo "RSS counts shared libraries once per process; PSS splits them between the processes that share them."

if ((down)); then
    echo "RESULT: incomplete, so no verdict. Start the shell first."
    exit 2
fi
if ((shell_rss <= BUDGET_MB * 1024)); then
    echo "RESULT: PASS, shell RSS is within ${BUDGET_MB} MB"
else
    echo "RESULT: FAIL, shell RSS is over ${BUDGET_MB} MB by $(mb $((shell_rss - BUDGET_MB * 1024))) MB"
    exit 1
fi
