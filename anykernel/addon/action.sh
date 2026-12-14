#!/system/bin/sh
# Interactive Kprofiles switcher for BakaSU / KernelSU Manager Action button
KP_NODE="/sys/module/kprofiles/parameters/kp_mode"
KP_CONF="/data/adb/gauguin_kp_mode"

if [ ! -e "$KP_NODE" ]; then
  echo "[ERROR] Kprofiles sysfs not found. Please flash the new kernel first."
  exit 1
fi

CUR=$(cat "$KP_NODE" 2>/dev/null | tr -cd '0-9')
case "$CUR" in
  1) NEXT=2; LABEL="2 (Balanced)" ;;
  2) NEXT=3; LABEL="3 (Performance)" ;;
  *) NEXT=1; LABEL="1 (Battery)" ;;
esac

echo "$NEXT" > "$KP_NODE"
echo "$NEXT" > "$KP_CONF"

echo "========================================"
echo " Gauguin HyperOS4 Kernel Addon v1.8"
echo "========================================"
echo " Kprofiles Mode : $LABEL"
echo " Auto Screen-Off: $(cat /sys/module/kprofiles/parameters/auto_kprofiles 2>/dev/null)"
echo " Adreno Idler   : $(cat /sys/module/adreno_idler/parameters/adreno_idler_active 2>/dev/null) ($(cat /sys/module/adreno_idler/parameters/adreno_idler_idlewait 2>/dev/null)/$(cat /sys/module/adreno_idler/parameters/adreno_idler_idleworkload 2>/dev/null)/$(cat /sys/module/adreno_idler/parameters/adreno_idler_downdifferential 2>/dev/null))"
echo " CPU Min Freqs  : cpu0=$(cat /sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq 2>/dev/null || echo N/A) cpu6=$(cat /sys/devices/system/cpu/cpufreq/policy6/scaling_min_freq 2>/dev/null || echo N/A)"
echo " Board Temp (mC): $(cat /sys/class/thermal/thermal_message/board_sensor_temp 2>/dev/null || echo N/A)"
echo " ZRAM Algorithm : $(cat /sys/block/zram0/comp_algorithm 2>/dev/null || echo N/A)"
echo " ZRAM Mem Limit : $(awk '{print $4}' /sys/block/zram0/mm_stat 2>/dev/null || echo N/A)"
echo " Watermark Scale: $(cat /proc/sys/vm/watermark_scale_factor 2>/dev/null)"
echo " Swappiness     : $(cat /proc/sys/vm/swappiness 2>/dev/null)"
echo " top-app CPUs   : $(cat /dev/cpuset/top-app/cpus 2>/dev/null)"
echo " kswapd CPUs    : $(cat /dev/cpuset/kswapd/cpus 2>/dev/null)"
echo " display uclamp : min=$(cat /dev/cpuctl/display/cpu.uclamp.min 2>/dev/null) lat=$(cat /dev/cpuctl/display/cpu.uclamp.latency_sensitive 2>/dev/null)"
echo " loc_sys_service: $(getprop init.svc.loc_sys_service 2>/dev/null || echo stopped)"
echo " Metis Stats    : $(cat /sys/module/metis/parameters/metis_stats 2>/dev/null || echo N/A)"
echo " Millet SendSuc : $(grep -E 'send_suc|send_fail' /proc/millet/millet_stat 2>/dev/null | tr '\n' ' ' || echo N/A)"
echo "========================================"
