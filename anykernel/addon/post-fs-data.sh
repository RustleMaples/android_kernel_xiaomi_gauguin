#!/system/bin/sh
# Pre-select zstd (Level 1) before vendor init.qcom.post_boot.sh activates zram0
if [ -e /sys/block/zram0/comp_algorithm ] && [ "$(cat /sys/block/zram0/disksize 2>/dev/null)" = "0" ]; then
  echo zstd > /sys/block/zram0/comp_algorithm 2>/dev/null || true
fi

# Ensure HyperOS 4 system_server/surfaceflinger/inputflinger can write Metis nodes
if [ -d /sys/module/metis/parameters ]; then
  chown root:system /sys/module/metis/parameters/* 2>/dev/null || true
  chmod 0666 /sys/module/metis/parameters/* 2>/dev/null || true
  chmod 0444 /sys/module/metis/parameters/version /sys/module/metis/parameters/metis_stats 2>/dev/null || true
fi
if [ -e /dev/metis ]; then
  chmod 0666 /dev/metis 2>/dev/null || true
fi

# Allow system_server to read/write KProfiles parameters cleanly
if [ -e /sys/module/kprofiles/parameters/kp_mode ]; then
  chcon u:object_r:sysfs_power:s0 /sys/module/kprofiles/parameters/kp_mode 2>/dev/null || true
  chown root:system /sys/module/kprofiles/parameters/kp_mode 2>/dev/null || true
  chmod 0660 /sys/module/kprofiles/parameters/kp_mode 2>/dev/null || true
fi
if [ -e /sys/module/kprofiles/parameters/auto_kprofiles ]; then
  chcon u:object_r:sysfs_power:s0 /sys/module/kprofiles/parameters/auto_kprofiles 2>/dev/null || true
  chown root:system /sys/module/kprofiles/parameters/auto_kprofiles 2>/dev/null || true
  chmod 0660 /sys/module/kprofiles/parameters/auto_kprofiles 2>/dev/null || true
fi
