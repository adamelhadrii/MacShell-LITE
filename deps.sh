# MacShell-LITE dependencies, for every mainstream distribution. Sourced by setup.sh and install.sh.
#
# Each dependency is checked by what it provides (a command, a pkg-config library, a file or a font), not by
# package name, so the check works anywhere. To install, each package manager gets a list of candidate names;
# the first one its repositories have is used. Supported: pacman (Arch, Manjaro, EndeavourOS, CachyOS...),
# dnf (Fedora, Nobara...), apt (Debian, Ubuntu, Mint, Pop!_OS...), zypper (openSUSE), xbps (Void).

# NAME | NEED | PROBE | pacman | dnf | apt | zypper | xbps        (candidates separated by spaces, "+" joins
#   NEED: build (to compile glassd), core (the shell will not start without it), extra (one feature needs it)
#   PROBE: cmd:a/b (any of the commands), pc:module, file:path, font:family
DEPS_TABLE='
compiler     |build|cmd:cc/gcc            |gcc                 |gcc                          |build-essential            |gcc                              |gcc
make         |build|cmd:make              |make                |make                         |make                       |make                             |make
pkg-config   |build|cmd:pkg-config/pkgconf|pkgconf             |pkgconf-pkg-config           |pkgconf pkg-config         |pkgconf-pkg-config pkg-config    |pkgconf pkg-config
gtk3         |build|pc:gtk+-3.0           |gtk3                |gtk3-devel                   |libgtk-3-dev               |gtk3-devel                       |gtk+3-devel
gtk-layer-shell|build|pc:gtk-layer-shell-0|gtk-layer-shell     |gtk-layer-shell-devel        |libgtk-layer-shell-dev     |gtk-layer-shell-devel            |gtk-layer-shell-devel
json-glib    |build|pc:json-glib-1.0      |json-glib           |json-glib-devel              |libjson-glib-dev           |json-glib-devel                  |json-glib-devel
wayland      |build|pc:wayland-client     |wayland             |wayland-devel                |libwayland-dev             |wayland-devel                    |wayland-devel
wayland-scanner|build|cmd:wayland-scanner |wayland             |wayland-devel                |libwayland-bin             |wayland-devel                    |wayland-devel
wayland-protocols|build|pc:wayland-protocols|wayland-protocols |wayland-protocols-devel      |wayland-protocols          |wayland-protocols-devel          |wayland-protocols
zlib         |build|pc:zlib               |zlib                |zlib-ng-compat-devel zlib-devel|zlib1g-dev               |zlib-devel                       |zlib-devel
hyprland     |core |cmd:Hyprland/hyprland |hyprland            |hyprland                     |hyprland                   |hyprland                         |hyprland
waybar       |core |cmd:waybar            |waybar              |waybar                       |waybar                     |waybar                           |Waybar
hyprlock     |core |cmd:hyprlock          |hyprlock            |hyprlock                     |hyprlock                   |hyprlock                         |hyprlock
hypridle     |core |cmd:hypridle          |hypridle            |hypridle                     |hypridle                   |hypridle                         |hypridle
wireplumber  |core |cmd:wpctl             |wireplumber         |wireplumber                  |wireplumber                |wireplumber                      |wireplumber
networkmanager|core|cmd:nmcli             |networkmanager      |NetworkManager               |network-manager            |NetworkManager                   |NetworkManager
curl         |core |cmd:curl              |curl                |curl                         |curl                       |curl                             |curl
libnotify    |core |cmd:notify-send       |libnotify          |libnotify                    |libnotify-bin              |libnotify-tools                  |libnotify
grim         |core |cmd:grim              |grim                |grim                         |grim                       |grim                             |grim
slurp        |core |cmd:slurp             |slurp               |slurp                        |slurp                      |slurp                            |slurp
wl-clipboard |core |cmd:wl-copy           |wl-clipboard        |wl-clipboard                 |wl-clipboard               |wl-clipboard                     |wl-clipboard
wallpaper    |extra|cmd:awww/swww         |awww swww           |swww awww                    |swww awww                  |swww awww                        |swww awww
quickshell   |extra|cmd:qs/quickshell     |quickshell          |quickshell                   |quickshell                 |quickshell                       |quickshell
mpvpaper     |extra|cmd:mpvpaper          |mpvpaper            |mpvpaper                     |mpvpaper                   |mpvpaper                         |mpvpaper
jq           |extra|cmd:jq                |jq                  |jq                           |jq                         |jq                               |jq
imagemagick  |extra|cmd:magick/convert    |imagemagick         |ImageMagick                  |imagemagick                |ImageMagick                      |ImageMagick
python       |extra|cmd:python3           |python              |python3                      |python3                    |python3                          |python3
bluetooth    |extra|cmd:bluetoothctl      |bluez-utils         |bluez                        |bluez                      |bluez                            |bluez
brightnessctl|extra|cmd:brightnessctl     |brightnessctl       |brightnessctl                |brightnessctl              |brightnessctl                    |brightnessctl
kitty        |extra|cmd:kitty             |kitty               |kitty                        |kitty                      |kitty                            |kitty
playerctl    |extra|cmd:playerctl         |playerctl           |playerctl                    |playerctl                  |playerctl                        |playerctl
hyprsunset   |extra|cmd:hyprsunset        |hyprsunset          |hyprsunset                   |hyprsunset                 |hyprsunset                       |hyprsunset
cliphist     |extra|cmd:cliphist          |cliphist            |cliphist                     |cliphist                   |cliphist                         |cliphist
wtype        |extra|cmd:wtype             |wtype               |wtype                        |wtype                      |wtype                            |wtype
pactl        |extra|cmd:pactl             |libpulse            |pulseaudio-utils             |pulseaudio-utils           |pulseaudio-utils                 |pulseaudio-utils libpulseaudio
upower       |extra|cmd:upower            |upower              |upower                       |upower                     |upower                           |upower
sounds       |extra|cmd:canberra-gtk-play |libcanberra         |libcanberra-gtk3             |gnome-session-canberra libcanberra-gtk3-module|canberra-gtk-play|libcanberra-progs libcanberra
sound-theme  |extra|file:/usr/share/sounds/freedesktop/index.theme|sound-theme-freedesktop|sound-theme-freedesktop|sound-theme-freedesktop|sound-theme-freedesktop|sound-theme-freedesktop
wf-recorder  |extra|cmd:wf-recorder       |wf-recorder         |wf-recorder                  |wf-recorder                |wf-recorder                      |wf-recorder
hyprpicker   |extra|cmd:hyprpicker        |hyprpicker          |hyprpicker                   |hyprpicker                 |hyprpicker                       |hyprpicker
tesseract    |extra|cmd:tesseract         |tesseract+tesseract-data-eng|tesseract+tesseract-langpack-eng|tesseract-ocr+tesseract-ocr-eng|tesseract-ocr+tesseract-ocr-traineddata-english|tesseract-ocr
qrencode     |extra|cmd:qrencode          |qrencode            |qrencode                     |qrencode                   |qrencode                         |qrencode
pdftoppm     |extra|cmd:pdftoppm          |poppler             |poppler-utils                |poppler-utils              |poppler-tools                    |poppler-utils
ffmpeg       |extra|cmd:ffmpeg            |ffmpeg              |ffmpeg-free ffmpeg           |ffmpeg                     |ffmpeg-7 ffmpeg-6 ffmpeg         |ffmpeg
zenity       |extra|cmd:zenity            |zenity              |zenity                       |zenity                     |zenity                           |zenity
power-profiles|extra|cmd:powerprofilesctl |power-profiles-daemon|power-profiles-daemon       |power-profiles-daemon      |power-profiles-daemon            |power-profiles-daemon
font-inter   |extra|font:Inter            |inter-font          |rsms-inter-fonts             |fonts-inter                |google-inter-fonts inter-fonts   |font-inter
font-symbols |extra|font:Symbols Nerd Font|ttf-nerd-fonts-symbols|                           |fonts-symbols-nerd-font    |symbols-only-nerd-fonts          |nerd-fonts-symbols-ttf
'

deps_rows() { printf '%s\n' "$DEPS_TABLE" | sed '/^[[:space:]]*$/d'; }
trim() { local s="$1"; s="${s#"${s%%[![:space:]]*}"}"; printf '%s' "${s%"${s##*[![:space:]]}"}"; }

# the package manager of this machine: pacman, dnf, apt, zypper, xbps, or nothing
deps_pm() {
    local m
    for m in pacman dnf apt-get zypper xbps-install; do
        if command -v "$m" >/dev/null 2>&1; then
            case $m in apt-get) echo apt ;; xbps-install) echo xbps ;; *) echo "$m" ;; esac
            return
        fi
    done
}

deps_distro() {  # a readable name, from os-release
    ( . /etc/os-release 2>/dev/null && printf '%s' "${PRETTY_NAME:-${NAME:-Linux}}" ) || printf 'Linux'
}

deps_present() {  # deps_present PROBE
    local probe="$1" kind="${1%%:*}" what="${1#*:}" c cs
    case $kind in
        cmd)  IFS=/ read -r -a cs <<< "$what"
              for c in "${cs[@]}"; do command -v "$c" >/dev/null 2>&1 && return 0; done
              return 1 ;;
        pc)   pkg-config --exists "$what" 2>/dev/null || pkgconf --exists "$what" 2>/dev/null ;;
        file) [[ -e $what ]] ;;
        font) local fonts; fonts="$(fc-list 2>/dev/null)"; grep -qiF -- "$what" <<< "$fonts" ;;   # not a pipe: pipefail + grep -q
        *)    return 1 ;;
    esac
}

# deps_missing [build|core|extra ...]: names of the dependencies that are not there, one per line
deps_missing() {
    local want=" ${*:-build core extra} " name need probe rest
    while IFS='|' read -r name need probe rest; do
        name="$(trim "$name")"; need="$(trim "$need")"; probe="$(trim "$probe")"
        [[ $want == *" $need "* ]] || continue
        deps_present "$probe" || printf '%s\n' "$name"
    done < <(deps_rows)
}

deps_candidates() {  # deps_candidates NAME PM -> the candidate package names for that manager
    local pm="$2" col name need probe p_pacman p_dnf p_apt p_zypper p_xbps
    while IFS='|' read -r name need probe p_pacman p_dnf p_apt p_zypper p_xbps; do
        [[ $(trim "$name") == "$1" ]] || continue
        case $pm in
            pacman) col=$p_pacman ;; dnf) col=$p_dnf ;; apt) col=$p_apt ;; zypper) col=$p_zypper ;; xbps) col=$p_xbps ;;
        esac
        trim "$col"
        return
    done < <(deps_rows)
}

deps_need() {  # deps_need NAME -> build, core or extra
    local name need rest
    while IFS='|' read -r name need rest; do
        [[ $(trim "$name") == "$1" ]] && { trim "$need"; return; }
    done < <(deps_rows)
}

deps_available() {  # deps_available PM PACKAGE: is it in the configured repositories?
    case $1 in
        pacman) pacman -Si -- "$2" >/dev/null 2>&1 ;;
        dnf)    [[ -n $(dnf -q repoquery --latest-limit 1 --qf '%{name}\n' -- "$2" 2>/dev/null) ]] ;;
        apt)    [[ -n $(apt-cache policy -- "$2" 2>/dev/null | sed -n 's/^ *Candidate: //p' | grep -v '(none)') ]] ;;
        zypper) zypper --no-refresh -q search --match-exact -t package -- "$2" >/dev/null 2>&1 ;;
        xbps)   xbps-query -R -- "$2" >/dev/null 2>&1 ;;
        *)      return 1 ;;
    esac
}

deps_refresh() {  # bring the package lists up to date once, so new names are found
    case $1 in
        apt)    sudo apt-get update -qq ;;
        dnf)    sudo dnf -q makecache >/dev/null ;;
        zypper) sudo zypper -q refresh ;;
        xbps)   sudo xbps-install -S >/dev/null ;;
        pacman) sudo pacman -Sy >/dev/null ;;
    esac
}

deps_install_cmd() {  # deps_install_cmd PM PACKAGE... -> runs the install
    local pm="$1"; shift
    case $pm in
        pacman) sudo pacman -S --needed --noconfirm -- "$@" ;;
        dnf)    sudo dnf install -y -- "$@" ;;
        apt)    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -- "$@" ;;
        zypper) sudo zypper --non-interactive install --no-recommends -- "$@" ;;
        xbps)   sudo xbps-install -y -- "$@" ;;
    esac
}

# deps_resolve PM NAME...: prints "NAME pkg1 pkg2" for each name whose packages exist, "NAME" alone otherwise
deps_resolve() {
    local pm="$1" name cand c ok pkgs; shift
    for name in "$@"; do
        pkgs=""
        for cand in $(deps_candidates "$name" "$pm"); do
            ok=1
            for c in ${cand//+/ }; do deps_available "$pm" "$c" || { ok=0; break; }; done
            if ((ok)); then pkgs="${cand//+/ }"; break; fi
        done
        printf '%s %s\n' "$name" "$pkgs"
    done
}

# The Nerd Fonts symbols that the menu bar icons use, from the Nerd Fonts release, where no package has them
deps_symbols_font() {
    local dir="$HOME/.local/share/fonts/symbols-nerd-font" tmp
    deps_present "font:Symbols Nerd Font" && return 0
    command -v curl >/dev/null && command -v tar >/dev/null || return 1
    tmp="$(mktemp -d)"
    if curl -fsSL -o "$tmp/s.tar.xz" https://github.com/ryanoasis/nerd-fonts/releases/latest/download/NerdFontsSymbolsOnly.tar.xz &&
       mkdir -p "$dir" && tar -xJf "$tmp/s.tar.xz" -C "$dir" --wildcards '*.ttf'; then
        fc-cache "$dir" >/dev/null 2>&1 || true
        rm -rf "$tmp"
        return 0
    fi
    rm -rf "$tmp"
    return 1
}
