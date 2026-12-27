#!/bin/bash
# Gets the third party sources, at the versions this port was tested with, into third_party/.
#   tools/fetch_deps.sh
# The RTL for "make sim" is the one in this repository.
set -e
cd "$(dirname "$0")/.."; mkdir -p third_party

get() # directory, URL, commit
{
    local d=third_party/$1
    if [ "$(git -C "$d" rev-parse --verify -q HEAD 2>/dev/null)" = "$3" ] && [ -e "$d/.git" ]; then echo "$d: ok"; return; fi
    if [ -e "$d" ] && [ ! -e "$d/.git" ]; then echo "$d exists but is not a git clone" >&2; return 1; fi
    git init -q "$d"
    git -C "$d" config core.autocrlf false
    git -C "$d" fetch -q --depth 1 "$2" "$3"
    git -C "$d" checkout -q --detach "$3"      # stops if local changes would be lost
    echo "$d: $3"
}

pids=()
get FreeRTOS-Kernel        https://github.com/FreeRTOS/FreeRTOS-Kernel          c47de1b5fa835d94dca33d393ff0cd9a24fa4945 & pids+=($!)
get lwip                   https://github.com/lwip-tcpip/lwip                   3d896ba0a37ff3ce73270ca5e230707fe47f60e3 & pids+=($!)
get Micro-CDR              https://github.com/eProsima/Micro-CDR                a2b2313a9539983b135209f67b1d5fd203cc0ec1 & pids+=($!)
get Micro-XRCE-DDS-Client  https://github.com/eProsima/Micro-XRCE-DDS-Client    6fe3511ffe14eb9a430db9c15e06f46a5e107b6b & pids+=($!)
rc=0; for p in "${pids[@]}"; do wait "$p" || rc=1; done
[ $rc = 0 ] || echo "FAILED" >&2
exit $rc
