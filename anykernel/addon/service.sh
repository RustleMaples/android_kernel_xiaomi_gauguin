#!/system/bin/sh
# Companion boot tuning for gauguin 4.19.325-bakasu (v1.6)

for i in $(seq 1 30); do
  [ "$(getprop sys.boot_completed)" = "1" ] && break
  sleep 2
done
sleep 10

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

# 2. Adreno Idler (Adreno 619, balanced for HyperOS 4 background blur)
if [ -d /sys/module/adreno_idler/parameters ]; then
  echo Y > /sys/module/adreno_idler/parameters/adreno_idler_active 2>/dev/null || true
  echo 25 > /sys/module/adreno_idler/parameters/adreno_idler_idlewait 2>/dev/null || true
  echo 3500 > /sys/module/adreno_idler/parameters/adreno_idler_idleworkload 2>/dev/null || true
  echo 20 > /sys/module/adreno_idler/parameters/adreno_idler_downdifferential 2>/dev/null || true
fi

# 3. CPUset, Uclamp, Schedutil & Input Boost
# Fix ROM post_boot lock restricting top-app strictly to big cores 6-7 & move kswapd/bg off big cores
echo 0-7 > /dev/cpuset/top-app/cpus 2>/dev/null || true
echo 0-5 > /dev/cpuset/kswapd/cpus 2>/dev/null || true
[ -e /dev/cpuset/background/cpus ] && echo 0-3 > /dev/cpuset/background/cpus 2>/dev/null || true

# Uclamp per-cgroup tuning (Linux 4.19 expects 0..100 percentage or max)
echo 10 > /dev/cpuctl/top-app/cpu.uclamp.min 2>/dev/null || true
echo max > /dev/cpuctl/top-app/cpu.uclamp.max 2>/dev/null || true
echo 1 > /dev/cpuctl/top-app/cpu.uclamp.latency_sensitive 2>/dev/null || true

echo 0 > /dev/cpuctl/foreground/cpu.uclamp.min 2>/dev/null || true
echo max > /dev/cpuctl/foreground/cpu.uclamp.max 2>/dev/null || true
echo 1 > /dev/cpuctl/foreground/cpu.uclamp.latency_sensitive 2>/dev/null || true

for grp in display touch; do
  echo 15 > "/dev/cpuctl/$grp/cpu.uclamp.min" 2>/dev/null || true
  echo max > "/dev/cpuctl/$grp/cpu.uclamp.max" 2>/dev/null || true
  echo 1 > "/dev/cpuctl/$grp/cpu.uclamp.latency_sensitive" 2>/dev/null || true
done

for grp in foreground_window rt; do
  echo 1 > "/dev/cpuctl/$grp/cpu.uclamp.latency_sensitive" 2>/dev/null || true
done

echo 0 > /dev/cpuctl/background/cpu.uclamp.min 2>/dev/null || true
echo 40 > /dev/cpuctl/background/cpu.uclamp.max 2>/dev/null || true
echo 0 > /dev/cpuctl/system-background/cpu.uclamp.min 2>/dev/null || true
echo 50 > /dev/cpuctl/system-background/cpu.uclamp.max 2>/dev/null || true

# Schedutil (A55 little + A77 big)
echo 2000 > /sys/devices/system/cpu/cpu0/cpufreq/schedutil/up_rate_limit_us 2>/dev/null || true
echo 10000 > /sys/devices/system/cpu/cpu0/cpufreq/schedutil/down_rate_limit_us 2>/dev/null || true
echo 85 > /sys/devices/system/cpu/cpu0/cpufreq/schedutil/hispeed_load 2>/dev/null || true
echo 1500 > /sys/devices/system/cpu/cpu6/cpufreq/schedutil/up_rate_limit_us 2>/dev/null || true
echo 8000 > /sys/devices/system/cpu/cpu6/cpufreq/schedutil/down_rate_limit_us 2>/dev/null || true
echo 85 > /sys/devices/system/cpu/cpu6/cpufreq/schedutil/hispeed_load 2>/dev/null || true

# Input boost (explicitly set all 8 CPUs so unspecified cores are cleared)
echo "0:1248000 1:0 2:0 3:0 4:0 5:0 6:1401600 7:0" > /sys/devices/system/cpu/cpu_boost/input_boost_freq 2>/dev/null || true
echo 80 > /sys/devices/system/cpu/cpu_boost/input_boost_ms 2>/dev/null || true

# 4. ZRAM: standalone setup (zstd L1, 6GB disksize, mem_limit=0 to prevent write-error livelock)
ZRAM_SIZE=6442450944
ZRAM_LIMIT=0
if [ -e /sys/block/zram0/comp_algorithm ]; then
  CUR_ALG=$(cat /sys/block/zram0/comp_algorithm 2>/dev/null)
  CUR_SIZE=$(cat /sys/block/zram0/disksize 2>/dev/null)
  NEED_SETUP=0
  grep -q "^/dev/block/zram0 " /proc/swaps 2>/dev/null || NEED_SETUP=1
  case "$CUR_ALG" in *"[zstd]"*) ;; *) NEED_SETUP=1 ;; esac
  [ "$CUR_SIZE" = "$ZRAM_SIZE" ] || NEED_SETUP=1

  if [ "$NEED_SETUP" -eq 1 ]; then
    DO_SETUP=1
    if grep -q "^/dev/block/zram0 " /proc/swaps 2>/dev/null; then
      swapoff /dev/block/zram0 2>/dev/null || DO_SETUP=0
    fi
    if [ "$DO_SETUP" -eq 1 ]; then
      echo 1 > /sys/block/zram0/reset 2>/dev/null || true
      echo zstd > /sys/block/zram0/comp_algorithm 2>/dev/null || true
      echo "$ZRAM_SIZE" > /sys/block/zram0/disksize 2>/dev/null || true
      mkswap /dev/block/zram0 >/dev/null 2>&1 || true
      swapon -p 32758 /dev/block/zram0 2>/dev/null || swapon /dev/block/zram0 2>/dev/null || true
    fi
  fi
fi
if [ -e /sys/block/zram0/mem_limit ]; then
  echo "$ZRAM_LIMIT" > /sys/block/zram0/mem_limit 2>/dev/null || true
fi

# 5. 6GB VM tuning (zstd L1 6GB ZRAM + UFS wear & standby optimization)
echo 110 > /proc/sys/vm/swappiness 2>/dev/null || true
echo 0 > /proc/sys/vm/page-cluster 2>/dev/null || true
echo 16384 > /proc/sys/vm/min_free_kbytes 2>/dev/null || true
echo 12288 > /proc/sys/vm/extra_free_kbytes 2>/dev/null || true
echo 60 > /proc/sys/vm/watermark_scale_factor 2>/dev/null || true
echo 80 > /proc/sys/vm/vfs_cache_pressure 2>/dev/null || true
echo 2 > /proc/sys/vm/kswapd_threads 2>/dev/null || true
echo 1000 > /proc/sys/vm/dirty_writeback_centisecs 2>/dev/null || true
echo 3000 > /proc/sys/vm/dirty_expire_centisecs 2>/dev/null || true
echo 10 > /proc/sys/vm/stat_interval 2>/dev/null || true

# 6. Storage I/O: curb 512KB dm-* read-ahead cache thrashing & stats overhead
for b in /sys/block/sda /sys/block/sde /sys/block/dm-*; do
  [ -d "$b/queue" ] || continue
  echo 128 > "$b/queue/read_ahead_kb" 2>/dev/null || true
  echo 0 > "$b/queue/iostats" 2>/dev/null || true
  echo 0 > "$b/queue/add_random" 2>/dev/null || true
done

# 7. Boeffla Wakelock Blocker (clean by default; optional user list at /data/adb/gauguin_wl_block.conf)
WL_NODE="/sys/class/misc/boeffla_wakelock_blocker/wakelock_blocker"
WL_CONF="/data/adb/gauguin_wl_block.conf"
if [ -w "$WL_NODE" ]; then
  if [ -f "$WL_CONF" ]; then
    tr -d '\r\n' < "$WL_CONF" > "$WL_NODE" 2>/dev/null || true
  else
    echo -n "" > "$WL_NODE" 2>/dev/null || true
  fi
fi

# 8. Stop broken HyperOS 4 AIDL loc_sys_service if started before system.prop took effect
stop loc_sys_service 2>/dev/null || true
