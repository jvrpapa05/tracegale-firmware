#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
#
# Installs a Tracegale server on a Linux machine:
#
#   curl -fsSL https://jvrpapa05.github.io/tracegale-firmware/install.sh | sudo bash
#
# It asks for the address your devices will use and whether to open the web app, then installs Docker if it's missing, the
# newest Tracegale in /opt/tracegale, a daily backup, and for a web app on the internet Caddy, which gives it HTTPS.
# Stopped halfway? Run the same command again.
#
# To answer beforehand:  ... | sudo bash -s -- --name fleet.example.com --web yes
#   --name <address>    the name or IP address your devices will use
#   --web yes|no        yes: on the internet at https://<address>, or on your network for a private address. no: on this machine only
# On a server that's already installed, --name puts a new address before those it has, which go on working, and --web yes opens the web app.
#   --no-summary        leave out the title and the text at the end, for a program that shows its own
# The functions are called through work().
# shellcheck disable=SC2317
set -euo pipefail

dir=/opt/tracegale
backups=/var/backups/tracegale
log=/var/log/tracegale-install.log
registry=ghcr.io
images=$registry/jvrpapa05
site=https://jvrpapa05.github.io/tracegale-firmware

bold="" dim="" red="" green="" plain=""
if [ -t 1 ]; then bold=$'\e[1m' dim=$'\e[2m' red=$'\e[31m' green=$'\e[32m' plain=$'\e[0m'; fi

say() { printf '%s\n' "$*"; }
fail() {
  printf '\n%s%s%s\n' "$red" "$1" "$plain" >&2
  shift
  for line in "$@"; do printf '%s\n' "$line" >&2; done
  exit 1
}

# Runs a command with its output in the log, and shows how long it's taking. In a function given to it, each step must say what follows a
# failure: bash doesn't stop there by itself, since work's own result is checked.
work() {
  local text=$1 began=$SECONDS pid
  shift
  printf '\n== %s\n' "$text" >>"$log"
  "$@" >>"$log" 2>&1 &
  pid=$!
  if [ -t 1 ]; then
    while kill -0 "$pid" 2>/dev/null; do
      printf '\r  ..  %s %s%s s%s' "$text" "$dim" "$((SECONDS - began))" "$plain"
      sleep 1
    done
    printf '\r\e[K'
  fi
  if wait "$pid"; then
    printf '  %sok%s  %s\n' "$green" "$plain" "$text"
  else
    printf '  %s!!%s  %s\n' "$red" "$plain" "$text"
    return 1
  fi
}
failed() {
  fail "$1" "The last lines of $log:" "$(tail -n 12 "$log" | sed 's/^/    /')" "" "Once that's solved, run the same command again."
}

# Questions go to the person's terminal, since the script itself may come through standard input. The answer is left in $answer, and ask is
# never called in $(...): behind a pipe, Ubuntu 26.04's sudo stops the process that reads the terminal and wakes only the script's own.
answer=""
ask() {
  answer=""
  printf '%s' "$1" >/dev/tty
  IFS= read -r answer </dev/tty || true
}
# With what each answer does, so that the person can choose.
yes_or_no() {
  say "$1"
  say "  ${bold}Y${plain}  $2"
  say "  ${bold}N${plain}  $3"
  ask "Y or N [Y]: "
  case "$answer" in [Nn]*) return 1 ;; *) return 0 ;; esac
}

is_address() { [[ "$1" =~ ^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$ ]]; }
is_private() { [[ "$1" =~ ^(10\.|127\.|169\.254\.|192\.168\.|172\.(1[6-9]|2[0-9]|3[01])\.|100\.(6[4-9]|[7-9][0-9]|1[01][0-9]|12[0-7])\.) ]]; }
all_private() {
  local a
  for a in $(ip -4 -o addr show scope global | sed 's/.*inet \([0-9.]*\).*/\1/'); do is_private "$a" || return 1; done
}
in_use() { [ -n "$(ss -ltnH "sport = :$1" 2>/dev/null)" ]; }
setting() {
  (
    umask 077
    { grep -v "^$1=" "$dir/.env" 2>/dev/null || true; printf '%s=%s\n' "$1" "$2"; } >"$dir/.env.new"
  )
  mv "$dir/.env.new" "$dir/.env"
}

apt_install() {
  local tries=0
  # A new machine is often still busy with its own first updates.
  until apt-get update -qq; do
    tries=$((tries + 1))
    if [ "$tries" -ge 20 ]; then return 1; fi
    sleep 10
  done
  DEBIAN_FRONTEND=noninteractive NEEDRESTART_MODE=a apt-get install -y -qq -o DPkg::Lock::Timeout=300 -o Acquire::Retries=3 "$@"
}
has_package() {
  local found=""
  # Read whole: grep -q would stop apt-cache early, which counts as a failure under pipefail.
  if command -v apt-cache >/dev/null; then found=$(apt-cache policy "$1" 2>/dev/null || true); fi
  [[ "$found" =~ Candidate:\ [0-9] ]]
}
install_docker() {
  if command -v apt-get >/dev/null; then apt-get update -qq || true; fi
  if has_package docker-compose-v2; then
    apt_install docker.io docker-compose-v2
  else
    curl -fsSL https://get.docker.com -o /tmp/get-docker.sh && sh /tmp/get-docker.sh && rm -f /tmp/get-docker.sh
  fi
  if ! docker info; then systemctl enable --now docker && docker info; fi
}

start() {
  docker compose up --detach --wait || return 1
  # These two read the server's certificate only when they start, and a new address makes a new one.
  if [ "$1" = yes ]; then docker compose restart nginx broker && docker compose up --detach --wait; fi
}
# The addresses asked for, then those the server has already.
all_names() {
  local n all=$1
  for n in ${2//,/ }; do [[ ",$all," == *",$n,"* ]] || all=$all,$n; done
  printf '%s' "$all"
}

get_release() {
  local id
  docker pull -q "$images/tracegale-release:latest" || return 1
  id=$(docker create "$images/tracegale-release:latest") || return 1
  docker cp "$id:/release" - | tar -x && docker rm "$id" && tar -xzf release/bundle.tar.gz && rm -r release
}
log_in() {
  local user token
  say
  say "  Tracegale's packages are still private, so this needs your GitHub account, once it has access:"
  say "  $site/get-started/install/#early-access"
  ask "  GitHub name: "
  user=$answer
  printf '  Token with only read:packages (it stays hidden): ' >/dev/tty
  IFS= read -rs token </dev/tty || true
  printf '\n' >/dev/tty
  if ! printf '%s' "$token" | docker login "$registry" --username "$user" --password-stdin >>"$log" 2>&1; then
    fail "GitHub didn't accept that name and token." "Check that the token is a classic one with read:packages, and run the same command again."
  fi
}

# An IP address can have a public certificate too, from Caddy 2.11 on. Ubuntu and Debian have older ones.
new_caddy() {
  local has
  has=$(caddy version 2>/dev/null | sed 's/^v//; s/ .*//')
  [ "$(printf '2.11\n%s\n' "${has:-0}" | sort -V | head -n 1)" = 2.11 ]
}
# The system's own package where it will do, or else the one from Caddy's makers.
get_caddy() {
  if ! is_address "$1" && has_package caddy; then
    apt_install caddy
  else
    curl -fsSL https://dl.cloudsmith.io/public/caddy/stable/gpg.key -o /usr/share/keyrings/caddy-stable.asc || return 1
    echo "deb [signed-by=/usr/share/keyrings/caddy-stable.asc] https://dl.cloudsmith.io/public/caddy/stable/deb/debian any-version main" \
      >/etc/apt/sources.list.d/caddy-stable.list || return 1
    chmod 644 /usr/share/keyrings/caddy-stable.asc /etc/apt/sources.list.d/caddy-stable.list && apt_install caddy
  fi
}
install_caddy() {
  local new=yes options="" tls="" block
  if command -v caddy >/dev/null; then new=no; else get_caddy "$1" || return 1; fi
  if is_address "$1"; then
    # Such a certificate lasts six days, and Caddy renews it. A browser doesn't say which address it opens, so Caddy has to be told.
    options=$(printf '{\n    default_sni %s\n}\n\n ' "$1") && options=${options% }
    tls=$(printf '\n    tls {\n        issuer acme {\n            profile shortlived\n        }\n    }') || return 1
  fi
  block=$(printf '%s {%s\n    reverse_proxy https://localhost:8444 {\n        header_up Host {host}\n        transport http {\n            tls_insecure_skip_verify\n        }\n    }\n}' "$1" "$tls") || return 1
  if [ "$new" = yes ]; then
    printf '%s%s\n' "$options" "$block" >/etc/caddy/Caddyfile || return 1
  elif ! grep -qF "$1 {" /etc/caddy/Caddyfile 2>/dev/null; then
    printf '\n%s\n' "$block" >>/etc/caddy/Caddyfile || return 1
  fi
  if command -v ufw >/dev/null && [[ "$(ufw status)" == *"Status: active"* ]]; then ufw allow 80,443/tcp || return 1; fi
  systemctl enable caddy && systemctl reload-or-restart caddy
}
# The certificate comes once the address leads here and the ports are open.
web_answers() {
  local end=$((SECONDS + 45))
  while [ "$SECONDS" -lt "$end" ]; do
    if curl -sS -o /dev/null --max-time 5 "https://$1/login"; then return 0; fi
    sleep 3
  done
  return 1
}

main() {
  local name="" web="" summary=yes interactive=no first here port other code url note="" caddy=no guess had="" renamed=no
  while [ "$#" -gt 0 ]; do
    case "$1" in
      --name) name=${2:-}; shift ;;
      --web) web=${2:-}; shift ;;
      --no-summary) summary=no ;;
      *) fail "Unknown option: $1" ;;
    esac
    shift || fail "The last option needs a value."
  done
  case "$web" in "" | yes | no) ;; *) fail "--web takes yes or no." ;; esac

  if [ "$(uname -s)" != Linux ]; then fail "This installs on Linux. For Windows, see $site/get-started/install/"; fi
  if [ "$(id -u)" != 0 ]; then fail "This needs administrator rights. Put sudo before bash, and run it again."; fi
  if [ "$(uname -m)" != x86_64 ]; then fail "Tracegale runs on x86-64 machines, and this is $(uname -m)."; fi
  for port in curl tar ss ip; do
    if ! command -v "$port" >/dev/null; then
      if command -v apt-get >/dev/null; then fail "This machine has no \"$port\" command." "Run this, and then the same command again: apt install -y curl tar iproute2"; fi
      fail "This machine has no \"$port\" command. Install it, and run the same command again."
    fi
  done
  # Someone is there to answer if it writes to a screen and has a terminal. In Windows' Linux there's a terminal even when no one is.
  if [ -t 1 ] && { : >/dev/tty; } 2>/dev/null; then interactive=yes; fi
  touch "$log" && chmod 600 "$log"
  exec </dev/null
  if [ "$summary" = yes ]; then say "${bold}Tracegale installer${plain}" && say; fi

  if command -v docker >/dev/null; then
    case "$(readlink -f "$(command -v docker)")" in
      */snap*) fail "Docker is installed as a snap here, which can't reach $dir." "Remove it with: snap remove docker" "Then run the same command again." ;;
    esac
    # The Compose project's name is the same everywhere, so a second server would take over the first one's data.
    other=$(docker ps -a --filter label=com.docker.compose.project=tracegale --format '{{.Label "com.docker.compose.project.working_dir"}}' 2>/dev/null | sort -u | grep -vFx "$dir" | head -n 1 || true)
    if [ -n "$other" ]; then fail "Tracegale is already on this machine, in $other." "Update it on its Server page. Nothing was changed."; fi
  elif [ -e /proc/sys/fs/binfmt_misc/WSLInterop ] && ip link show docker0 >/dev/null 2>&1; then
    fail "Docker already runs in another Linux on this PC, and two of them can't share its network." "Stop the other one in PowerShell with wsl --terminate <its name>, and run the same command again." "Its names: wsl --list"
  fi

  if [ -f "$dir/.env" ] && grep -q '^TRACEGALE_BACKUP_RECIPIENT=age1' "$dir/.env"; then
    had=$(sed -n 's/^TRACEGALE_SERVER_NAMES=//p' "$dir/.env")
    name=$(all_names "${name:-$had}" "$had")
    if [ "$name" = "$had" ]; then
      say "Tracegale is already installed in $dir, for $had. Making sure that it runs."
      web=${web:-no}
    else
      renamed=yes
      say "Tracegale is already installed in $dir, for $had."
      say "New devices will use ${name%%,*}. Those you have go on with the address they know."
      say
    fi
  else
    guess=$(ip -4 route get 1.1.1.1 2>/dev/null | sed -n 's/.* src \([0-9.]*\).*/\1/p')
    if [ -z "$name" ]; then
      if [ "$interactive" = no ]; then fail "Say which address your devices will use: --name fleet.example.com"; fi
      say "Which address will your devices use to reach this machine?"
      say "${dim}A name such as fleet.example.com is best, since you can move it to another machine later."
      say "No name yet? Use the IP address (on a rented server, the public one your provider shows). You can add a name later.${plain}"
      ask "Name or IP address${guess:+ [$guess]}: "
      name=${answer:-$guess}
      say
    fi
  fi
  if [[ ! "$name" =~ ^[A-Za-z0-9][A-Za-z0-9.,:-]*$ ]]; then fail "\"$name\" isn't a name or an address."; fi
  first=${name%%,*}
  for port in 8443 8883 8444; do
    if [ -z "$had" ] && in_use "$port"; then fail "Port $port is already in use on this machine, and Tracegale needs it." "See by what: ss -ltnp 'sport = :$port'"; fi
  done

  # Who can open the web app: for a private address, that network. For a name or a public address, everyone, with HTTPS from Caddy.
  if is_address "$first" && is_private "$first"; then
    if [[ "$first" == 127.* ]] || ! all_private; then
      web=no
    elif [ -z "$web" ]; then
      web=no
      if [ "$interactive" = yes ] && yes_or_no "Open the web app to your network, at https://$first:8444?" \
        "Any computer on your network can open it, with a username and password." "It opens on this machine only. From elsewhere, you reach it through SSH."; then web=yes; fi
    fi
  elif [[ "$first" == *.* ]]; then
    if is_address "$first" && command -v caddy >/dev/null && ! new_caddy; then
      if [ "$web" != no ]; then note="The Caddy on this machine is older than version 2.11, so it can't give an IP address HTTPS. Update it, and run the same command again with: --web yes"; fi
      web=no
    elif [ -z "$web" ]; then
      web=no
      if [ "$interactive" = yes ] && yes_or_no "Open the web app on the internet, at https://$first?" \
        "You open it from anywhere, with your username and password." "It opens on this machine only. From elsewhere, you reach it through SSH."; then web=yes; fi
    fi
    if [ "$web" = yes ]; then
      caddy=yes
      if ! command -v caddy >/dev/null; then
        for port in 80 443; do
          if in_use "$port"; then fail "Port $port is already in use, and the web app needs it." "Answer no to keep the web app on this machine, and put it behind your own web server: $site/guides/remote-access/"; fi
        done
      fi
    fi
  else
    web=no
  fi
  if [ "$interactive" = yes ]; then say; fi

  if ! docker compose version >/dev/null 2>&1 || ! docker info >/dev/null 2>&1; then
    work "Installing Docker" install_docker || failed "Docker couldn't be installed."
    docker compose version >/dev/null 2>&1 || fail "This Docker has no Compose. Install it, and run the same command again:" "https://docs.docker.com/compose/install/linux/"
  fi

  mkdir -p "$dir"
  cd "$dir"
  here=$(df -Pk /var/lib | awk 'NR == 2 {print int($4 / 1048576)}')
  if [ "$here" -lt 4 ]; then fail "Only $here GB is free on this disk. Tracegale needs at least 4 GB to start."; fi
  # The login goes where the updater looks for it, and only there.
  export DOCKER_CONFIG=$dir/.docker
  if [ -z "$had" ]; then
    if ! work "Getting the newest release" get_release; then
      if ! tail -n 3 "$log" | grep -q -i -E 'denied|unauthorized|no basic auth'; then failed "The release couldn't be downloaded."; fi
      if [ "$interactive" = no ]; then
        fail "Tracegale's packages are still private, so this needs a login:" "    docker --config $dir/.docker login $registry" "Then run the same command again."
      fi
      log_in
      work "Getting the newest release" get_release || failed "The release couldn't be downloaded. Your GitHub account may not have access yet: $site/get-started/install/#early-access"
    fi
  fi
  if [ "$web" = yes ] && [ "$caddy" = yes ]; then
    # Caddy's connections come from the gateway of Docker's network.
    setting TRACEGALE_TRUSTED_PROXY 172.16.0.0/12
    setting TRACEGALE_WEB_URL "https://$first"
  elif [ "$web" = yes ]; then
    setting TRACEGALE_ADMIN_BIND 0.0.0.0
    setting TRACEGALE_WEB_URL "https://$first:8444"
  fi
  if [ -z "$had" ]; then
    work "Installing Tracegale" ./install.sh "$name" "$backups" || failed "Tracegale didn't start."
  else
    setting TRACEGALE_SERVER_NAMES "$name"
    work "Starting Tracegale" start "$renamed" || failed "Tracegale didn't start."
  fi

  # Small systems, such as Ubuntu 26.04's, have the folder but not the program that reads it.
  if ! command -v cron >/dev/null && ! command -v crond >/dev/null && command -v apt-get >/dev/null; then
    work "Installing cron, for a backup every night" apt_install cron || true
  fi
  if [ -d /etc/cron.d ] && { command -v cron || command -v crond; } >/dev/null; then
    if [ ! -f /etc/cron.d/tracegale ]; then echo "15 3 * * * root $dir/backup.sh $backups" >/etc/cron.d/tracegale; fi
    work "Making a backup" ./backup.sh "$backups" || failed "The backup didn't work."
  else
    note="This machine has no cron, so make a backup every day yourself: sudo $dir/backup.sh $backups"
  fi

  url=$(sed -n 's/^TRACEGALE_WEB_URL=//p' .env)
  url=${url:-https://localhost:8444}
  if [ "$caddy" = yes ]; then
    if ! command -v caddy >/dev/null && ! command -v apt-get >/dev/null; then
      note="Caddy isn't on this machine, and the installer can only add it on Ubuntu and Debian. So the web app has no public address yet. To give it one: $site/guides/remote-access/"
      url=https://localhost:8444
    elif ! work "Setting up HTTPS" install_caddy "$first"; then
      failed "Caddy couldn't be set up. Tracegale itself runs, at https://localhost:8444 on this machine."
    elif ! work "Waiting for https://$first" web_answers "$first"; then
      note="https://$first doesn't answer yet. Check that this address leads to this machine, and that ports 80 and 443 are open in your provider's firewall. Caddy keeps trying by itself."
    fi
  fi
  if [ "$summary" = no ]; then exit 0; fi

  code=$(docker compose exec -T server /tracegale setup-code 2>>"$log" | grep -E '^([a-z0-9]{4}-)+[a-z0-9]{4}$' || true)
  say
  say "${bold}Tracegale is running.${plain}"
  say
  say "  Web app   ${bold}$url${plain}"
  if [ -n "$code" ]; then say "  Code      ${bold}$code${plain}   ${dim}for your first account; it works once, for an hour${plain}"; fi
  say "  Devices   $name, ports 8443 (HTTPS) and 8883 (MQTT)"
  say "  Backups   $backups, every night"
  if [ -n "$note" ]; then say && say "$note"; fi
  if [ "$url" = https://localhost:8444 ]; then
    say
    say "The web app opens on this machine only. From another computer, run this there and leave it open:"
    say "    ssh -L 8444:localhost:8444 <user>@${name%%,*}"
  fi
  if [[ "$url" == *:8444 ]]; then say "Your browser will warn about the certificate, since the server makes its own. Continue to the site."; fi
  if [ -f tracegale-backup.key ]; then
    say
    say "${bold}One thing left: the backup key.${plain} Without it, no backup can be restored."
    say "Copy what the first line shows into your password manager, then run the second:"
    say "    sudo cat $dir/tracegale-backup.key"
    say "    sudo rm $dir/tracegale-backup.key"
  fi
}

# In one line, so that a download cut short runs nothing.
main "$@"; exit
