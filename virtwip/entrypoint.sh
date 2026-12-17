#!/bin/sh
# SEGGER's J-Link software may not be redistributed, so it is not in the
# image: virtwip-docker mounts the host's /opt/SEGGER (read-only). Put the
# newest JLink_* on PATH for RIOT's jlink.sh (JLinkExe).
for dir in $(ls -d /opt/SEGGER/JLink_V* /opt/SEGGER/JLink 2>/dev/null | sort -V); do
    jlink=$dir
done
if [ -n "$jlink" ]; then
    PATH=$jlink:$PATH
    export PATH
fi
exec "$@"
