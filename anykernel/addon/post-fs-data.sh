#!/system/bin/sh
# Pre-select fast lz4 before vendor init.qcom.post_boot.sh activates zram0
if [ -e /sys/block/zram0/comp_algorithm ] && [ "$(cat /sys/block/zram0/disksize 2>/dev/null)" = "0" ]; then
  echo lz4 > /sys/block/zram0/comp_algorithm 2>/dev/null || true
fi
