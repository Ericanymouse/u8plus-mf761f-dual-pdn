#!/bin/sh
# U8+ (MF761F) boot supervisor for the dual-PDN internet + IMS SMS setup.
#
# Expected invocation from /etc/rc (the stock hook already used on the tested
# device):
#   /mnt/userdata/ims/dstart /bin/sh /mnt/userdata/ims/u10s_run.sh &
#
# The script expects:
#   - /mnt/userdata/ims/u10s.env (see config/u10s.env.example; chmod 600)
#   - a separately supplied safe IMS engine (not included; see
#     docs/engine-requirements.md)
#   - CID 1 = "ims" on wan1 and CID 2 = "ctlte" on wan2 already active
#
# No raw AT ports are opened here. The only vendor helper used is the stock
# /sbin/wan_ipv6.sh, which configures IPv6 on wan1 from the modem's RA.

set -u

BOOT_LOG=/mnt/userdata/ims/u10s_boot.log
LOCK=/tmp/u10s_safe_boot.lock
CONF=${U10S_CONF:-/mnt/userdata/ims/u10s.env}

exec >>"$BOOT_LOG" 2>&1

if [ ! -r "$CONF" ]; then
    echo "[$(date)] missing config: $CONF"
    exit 1
fi
# shellcheck disable=SC1090
. "$CONF"

: "${U10S_IMSI:?U10S_IMSI is required in $CONF}"
: "${U10S_MCC:?U10S_MCC is required in $CONF}"
: "${U10S_MNC:?U10S_MNC is required in $CONF}"
: "${U10S_PCSCF:?U10S_PCSCF is required in $CONF}"

case "$U10S_IMSI" in
    ''|*[!0-9]*)
        echo "[$(date)] invalid U10S_IMSI (must be digits)"
        exit 1
        ;;
esac

U10S_APN=${U10S_APN:-ims}
U10S_ENGINE=${U10S_ENGINE:-/mnt/userdata/ims/u10s-ims.safe}
U10S_LOG=${U10S_LOG:-/mnt/userdata/ims/u10s_sms.log}
U10S_STATUS=${U10S_STATUS:-/mnt/userdata/ims/u10s_status.json}
U10S_OUTBOX=${U10S_OUTBOX:-/mnt/userdata/ims/u10s.outbox}
ENGINE_LOG=${U10S_ENGINE_LOG:-/mnt/userdata/ims/u10s_safe_run.log}
ENGINE_BASE=${U10S_ENGINE##*/}
LOG_MAX_BYTES=${U10S_LOG_MAX_BYTES:-32768}

trim_log() {
    f=$1
    [ -f "$f" ] || return 0
    sz=$(wc -c < "$f" 2>/dev/null)
    set -- $sz
    [ -n "${1:-}" ] || return 0
    if [ "$1" -gt "$LOG_MAX_BYTES" ]; then
        : > "$f"
        echo "[$(date)] log truncated: $f (was ${1}B)"
    fi
}

if [ ! -x "$U10S_ENGINE" ]; then
    echo "[$(date)] IMS engine not executable: $U10S_ENGINE"
    exit 1
fi

trap '' HUP

# Avoid two supervisors on the same boot. /tmp is cleared at boot; a stale lock
# from a previous crashed instance is detected by PID and replaced.
if ! mkdir "$LOCK" 2>/dev/null; then
    old=$(cat "$LOCK/pid" 2>/dev/null)
    if [ -n "$old" ] && [ -d "/proc/$old" ]; then
        echo "[$(date)] boot supervisor already running pid=$old"
        exit 0
    fi
    rm -rf "$LOCK"
    mkdir "$LOCK" 2>/dev/null
fi
echo $$ > "$LOCK/pid"
trap 'rm -rf "$LOCK"' EXIT INT TERM

echo "[$(date)] boot supervisor starting"

has_global_ipv6() {
    awk '$6=="wan1" && $4=="00" {found=1} END{exit !found}' /proc/net/if_inet6
}

setup_wan1_ipv6() {
    iid=$(awk '$6=="wan1" && $4=="20" {h=substr($1,17,16); printf "%s:%s:%s:%s", substr(h,1,4),substr(h,5,4),substr(h,9,4),substr(h,13,4); exit}' /proc/net/if_inet6)
    if [ -z "$iid" ]; then
        echo "[$(date)] wan1 link-local not found"
        return 1
    fi
    echo "[$(date)] configuring wan1 IPv6 with iid=$iid"
    nv set wan1_ipv6_interface_id=$iid
    nv set wan1_local_ipv6_addr=fe80::$iid
    nv set wan1_ipv6_prefix_info=::
    nv set wan1_ipv6_ip=::
    nv set wan1_ipv6_state=::
    /sbin/wan_ipv6.sh linkup pswan 1
    if has_global_ipv6; then
        echo "[$(date)] wan1 IPv6 ready: $(nv get wan1_ipv6_ip)"
        return 0
    fi
    echo "[$(date)] wan1 IPv6 not acquired yet"
    return 1
}

# Wait for the ordinary internet data call (CID2/wan2) to come up.
while ! ip -4 route show default 2>/dev/null | grep -q '^default'; do
    sleep 2
done
echo "[$(date)] default IPv4 route ready"

# Stock firmware brings up only the default WAN. CID1/wan1 may still be DOWN
# after boot; it has no link-local address until it is brought up.
ifconfig wan1 up 2>&1
echo "[$(date)] wan1 brought up; waiting for link-local"

while ! awk '$6=="wan1" && $4=="20" {found=1} END{exit !found}' /proc/net/if_inet6; do
    sleep 2
done
echo "[$(date)] wan1 link-local ready"

# Configure IPv6 via the stock helper, retrying until a global address exists.
while ! has_global_ipv6; do
    setup_wan1_ipv6
    has_global_ipv6 || sleep 5
done

# Reconfigure IPv6 if it disappears later.
(
    while true; do
        sleep 20
        trim_log "$BOOT_LOG"
        trim_log "$U10S_LOG"
        trim_log "$ENGINE_LOG"
        if ! has_global_ipv6; then
            echo "[$(date)] wan1 global IPv6 disappeared; reconfiguring"
            setup_wan1_ipv6
        fi
    done
) &

engine_running() {
    ps | grep -F "$ENGINE_BASE" | grep -v grep >/dev/null 2>&1
}

while true; do
    if engine_running; then
        sleep 10
        continue
    fi
    echo "[$(date)] launching safe engine"
    "$U10S_ENGINE" \
        --mode volte --cid 1 --iface wan1 --apn "$U10S_APN" \
        --imsi "$U10S_IMSI" --mcc "$U10S_MCC" --mnc "$U10S_MNC" \
        --at webat \
        --pcscf "$U10S_PCSCF" \
        --skip-pani \
        --log "$U10S_LOG" \
        --status "$U10S_STATUS" \
        --outbox "$U10S_OUTBOX" >> "$ENGINE_LOG" 2>&1
    rc=$?
    echo "[$(date)] safe engine exited rc=$rc; restarting in 10s"
    sleep 10
done
