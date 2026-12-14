#!/system/bin/sh
# Companion boot tuning for gauguin 4.19.325-bakasu (v1.8)

for i in $(seq 1 30); do
  [ "$(getprop sys.boot_completed)" = "1" ] && break
  sleep 2
done
sleep 10

# 1. Kprofiles: restore saved mode/auto_kprofiles or default to 2 (Balanced) + Y
KP_CONF="/data/adb/gauguin_kp_mode"
KP_AUTO_CONF="/data/adb/gauguin_auto_kp"
KP_MODE="2"
KP_AUTO="Y"
if [ -f "$KP_CONF" ]; then
  SAVED=$(cat "$KP_CONF" 2>/dev/null | tr -cd '0-3')
  [ -n "$SAVED" ] && KP_MODE="$SAVED"
fi
if [ -f "$KP_AUTO_CONF" ]; then
  SAVED_AUTO=$(cat "$KP_AUTO_CONF" 2>/dev/null | tr -cd 'YNyn01')
  case "$SAVED_AUTO" in
    N|n|0) KP_AUTO="N" ;;
    Y|y|1) KP_AUTO="Y" ;;
  esac
fi
if [ -d /sys/module/kprofiles/parameters ]; then
  echo "$KP_AUTO" > /sys/module/kprofiles/parameters/auto_kprofiles 2>/dev/null || true
  echo "$KP_MODE" > /sys/module/kprofiles/parameters/kp_mode 2>/dev/null || true
fi

# 2. Adreno Idler (Adreno 619, idlewait 50ms < 80ms kgsl idle_timer for 253MHz downscaling)
if [ -d /sys/module/adreno_idler/parameters ]; then
  echo Y > /sys/module/adreno_idler/parameters/adreno_idler_active 2>/dev/null || true
  echo 5 > /sys/module/adreno_idler/parameters/adreno_idler_idlewait 2>/dev/null || true
  echo 5000 > /sys/module/adreno_idler/parameters/adreno_idler_idleworkload 2>/dev/null || true
  echo 25 > /sys/module/adreno_idler/parameters/adreno_idler_downdifferential 2>/dev/null || true
fi

# 3. CPUset, Uclamp, Schedutil & Input Boost
# Fix ROM post_boot lock restricting top-app strictly to big cores 6-7 & move kswapd/bg off big cores
echo 0-7 > /dev/cpuset/top-app/cpus 2>/dev/null || true
echo 0-5 > /dev/cpuset/kswapd/cpus 2>/dev/null || true
[ -e /dev/cpuset/background/cpus ] && echo 0-3 > /dev/cpuset/background/cpus 2>/dev/null || true

# Uclamp per-cgroup tuning (Linux 4.19 expects 0..100 percentage or max; cpu0 cap=452, cpu6 cap=1024)
echo 0 > /dev/cpuctl/top-app/cpu.uclamp.min 2>/dev/null || true
echo max > /dev/cpuctl/top-app/cpu.uclamp.max 2>/dev/null || true
echo 1 > /dev/cpuctl/top-app/cpu.uclamp.latency_sensitive 2>/dev/null || true

echo 0 > /dev/cpuctl/foreground/cpu.uclamp.min 2>/dev/null || true
echo max > /dev/cpuctl/foreground/cpu.uclamp.max 2>/dev/null || true
echo 1 > /dev/cpuctl/foreground/cpu.uclamp.latency_sensitive 2>/dev/null || true

echo 12 > /dev/cpuctl/display/cpu.uclamp.min 2>/dev/null || true
echo max > /dev/cpuctl/display/cpu.uclamp.max 2>/dev/null || true
echo 1 > /dev/cpuctl/display/cpu.uclamp.latency_sensitive 2>/dev/null || true

echo 15 > /dev/cpuctl/touch/cpu.uclamp.min 2>/dev/null || true
echo max > /dev/cpuctl/touch/cpu.uclamp.max 2>/dev/null || true
echo 1 > /dev/cpuctl/touch/cpu.uclamp.latency_sensitive 2>/dev/null || true

for grp in foreground_window rt; do
  echo 1 > "/dev/cpuctl/$grp/cpu.uclamp.latency_sensitive" 2>/dev/null || true
done

echo 0 > /dev/cpuctl/background/cpu.uclamp.min 2>/dev/null || true
echo 25 > /dev/cpuctl/background/cpu.uclamp.max 2>/dev/null || true
echo 0 > /dev/cpuctl/system-background/cpu.uclamp.min 2>/dev/null || true
echo 30 > /dev/cpuctl/system-background/cpu.uclamp.max 2>/dev/null || true

# Release idle 300MHz floor locked by vendor post_boot & curb non-perf spikes
echo 300000 > /sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq 2>/dev/null || echo 300000 > /sys/devices/system/cpu/cpu0/cpufreq/scaling_min_freq 2>/dev/null || true
echo 300000 > /sys/devices/system/cpu/cpufreq/policy6/scaling_min_freq 2>/dev/null || echo 300000 > /sys/devices/system/cpu/cpu6/cpufreq/scaling_min_freq 2>/dev/null || true

# Schedutil (A55 little + A77 big, event-driven RTG/touch response with 300MHz idle)
echo 1000 > /sys/devices/system/cpu/cpu0/cpufreq/schedutil/up_rate_limit_us 2>/dev/null || true
echo 10000 > /sys/devices/system/cpu/cpu0/cpufreq/schedutil/down_rate_limit_us 2>/dev/null || true
echo 85 > /sys/devices/system/cpu/cpu0/cpufreq/schedutil/hispeed_load 2>/dev/null || true
echo 1248000 > /sys/devices/system/cpu/cpu0/cpufreq/schedutil/hispeed_freq 2>/dev/null || true
echo 1248000 > /sys/devices/system/cpu/cpu0/cpufreq/schedutil/rtg_boost_freq 2>/dev/null || true
echo 0 > /sys/devices/system/cpu/cpu0/cpufreq/schedutil/pl 2>/dev/null || true

echo 1000 > /sys/devices/system/cpu/cpu6/cpufreq/schedutil/up_rate_limit_us 2>/dev/null || true
echo 8000 > /sys/devices/system/cpu/cpu6/cpufreq/schedutil/down_rate_limit_us 2>/dev/null || true
echo 85 > /sys/devices/system/cpu/cpu6/cpufreq/schedutil/hispeed_load 2>/dev/null || true
echo 1248000 > /sys/devices/system/cpu/cpu6/cpufreq/schedutil/hispeed_freq 2>/dev/null || true
echo 1248000 > /sys/devices/system/cpu/cpu6/cpufreq/schedutil/rtg_boost_freq 2>/dev/null || true
echo 0 > /sys/devices/system/cpu/cpu6/cpufreq/schedutil/pl 2>/dev/null || true

# WALT migration thresholds
echo 75 > /proc/sys/kernel/sched_upmigrate 2>/dev/null || true
echo 60 > /proc/sys/kernel/sched_downmigrate 2>/dev/null || true

# Input boost (gentle floor without inter-cluster sched_boost)
echo 0 > /sys/devices/system/cpu/cpu_boost/sched_boost_on_input 2>/dev/null || true
echo "0:1248000 1:0 2:0 3:0 4:0 5:0 6:1248000 7:0" > /sys/devices/system/cpu/cpu_boost/input_boost_freq 2>/dev/null || true
echo 60 > /sys/devices/system/cpu/cpu_boost/input_boost_ms 2>/dev/null || true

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

# 5. 6GB VM tuning (zstd L1 6GB ZRAM + lower kswapd churn & UFS wear optimization)
echo 80 > /proc/sys/vm/swappiness 2>/dev/null || true
echo 0 > /proc/sys/vm/page-cluster 2>/dev/null || true
echo 16384 > /proc/sys/vm/min_free_kbytes 2>/dev/null || true
echo 16384 > /proc/sys/vm/extra_free_kbytes 2>/dev/null || true
echo 75 > /proc/sys/vm/watermark_scale_factor 2>/dev/null || true
echo 80 > /proc/sys/vm/vfs_cache_pressure 2>/dev/null || true
echo 1 > /proc/sys/vm/kswapd_threads 2>/dev/null || true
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
