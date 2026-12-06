#!/system/bin/sh
# Companion boot tuning for gauguin 4.19.325-bakasu

for i in 1 2 3 4 5 6; do
  [ "$(getprop sys.boot_completed)" = "1" ] && break
  sleep 5
done
sleep 5

# 1. Kprofiles: restore saved mode or default to 2 (Balanced)
KP_CONF="/data/adb/gauguin_kp_mode"
KP_MODE="2"
if [ -f "$KP_CONF" ]; then
  SAVED=$(cat "$KP_CONF" 2>/dev/null | tr -cd '0-3')
  [ -n "$SAVED" ] && KP_MODE="$SAVED"
fi
if [ -d /sys/module/kprofiles/parameters ]; then
  echo Y > /sys/module/kprofiles/parameters/auto_kprofiles 2>/dev/null || true
  echo "$KP_MODE" > /sys/module/kprofiles/parameters/kp_mode 2>/dev/null || true
fi

# 2. Adreno Idler (Adreno 619)
if [ -d /sys/module/adreno_idler/parameters ]; then
  echo Y > /sys/module/adreno_idler/parameters/adreno_idler_active 2>/dev/null || true
  echo 15 > /sys/module/adreno_idler/parameters/adreno_idler_idlewait 2>/dev/null || true
  echo 20 > /sys/module/adreno_idler/parameters/adreno_idler_downdifferential 2>/dev/null || true
fi

# 3. Schedutil rate limits (A55 little + A77 big)
echo 500 > /sys/devices/system/cpu/cpu0/cpufreq/schedutil/up_rate_limit_us 2>/dev/null || true
echo 20000 > /sys/devices/system/cpu/cpu0/cpufreq/schedutil/down_rate_limit_us 2>/dev/null || true
echo 500 > /sys/devices/system/cpu/cpu6/cpufreq/schedutil/up_rate_limit_us 2>/dev/null || true
echo 10000 > /sys/devices/system/cpu/cpu6/cpufreq/schedutil/down_rate_limit_us 2>/dev/null || true

# 4. ZRAM: switch to zstd (6GB) if not already active on zstd
if [ -e /sys/block/zram0/comp_algorithm ]; then
  CUR_ALG=$(cat /sys/block/zram0/comp_algorithm 2>/dev/null)
  case "$CUR_ALG" in
    *"[zstd]"*)
      ;;
    *"zstd"*)
      if swapoff /dev/block/zram0 2>/dev/null; then
        echo 1 > /sys/block/zram0/reset 2>/dev/null || true
        echo zstd > /sys/block/zram0/comp_algorithm 2>/dev/null || true
        echo 6442450944 > /sys/block/zram0/disksize 2>/dev/null || true
        mkswap /dev/block/zram0 >/dev/null 2>&1 || true
        swapon /dev/block/zram0 2>/dev/null || true
      fi
      ;;
  esac
fi
if [ -e /sys/block/zram0/mem_limit ]; then
  echo 1342177280 > /sys/block/zram0/mem_limit 2>/dev/null || true
fi

# 5. 6GB VM tuning (Linux 5.8 swappiness 0..200 + ZRAM page-cluster=0)
echo 130 > /proc/sys/vm/swappiness 2>/dev/null || true
echo 0 > /proc/sys/vm/page-cluster 2>/dev/null || true
echo 16384 > /proc/sys/vm/min_free_kbytes 2>/dev/null || true
echo 8192 > /proc/sys/vm/extra_free_kbytes 2>/dev/null || true
echo 40 > /proc/sys/vm/watermark_scale_factor 2>/dev/null || true
echo 2 > /proc/sys/vm/kswapd_threads 2>/dev/null || true

# 6. Boeffla Wakelock Blocker (clean by default; optional user list at /data/adb/gauguin_wl_block.conf)
WL_NODE="/sys/class/misc/boeffla_wakelock_blocker/wakelock_blocker"
WL_CONF="/data/adb/gauguin_wl_block.conf"
if [ -w "$WL_NODE" ]; then
  if [ -f "$WL_CONF" ]; then
    tr -d '\r\n' < "$WL_CONF" > "$WL_NODE" 2>/dev/null || true
  else
    echo -n "" > "$WL_NODE" 2>/dev/null || true
  fi
fi
