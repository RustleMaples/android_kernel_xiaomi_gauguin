
## Auto-install / update Gauguin HyperOS4 Kernel Addon module (BakaSU/KSU)
ADDON_SRC=""
[ -d "$home/addon" ] && ADDON_SRC="$home/addon"
[ -z "$ADDON_SRC" ] && [ -d "./addon" ] && ADDON_SRC="./addon"
if [ -d /data/adb/modules ] && [ -n "$ADDON_SRC" ]; then
  ui_print " "
  ui_print "- Installing Gauguin HyperOS4 Kernel Addon v1.5..."
  MOD_DST="/data/adb/modules/gauguin_hyperos4_kernel_addon"
  rm -rf "$MOD_DST"
  mkdir -p "$MOD_DST"
  cp -rf "$ADDON_SRC/"* "$MOD_DST/"
  chmod 0755 "$MOD_DST" "$MOD_DST/service.sh" "$MOD_DST/post-fs-data.sh" "$MOD_DST/action.sh"
  chmod 0644 "$MOD_DST/module.prop" "$MOD_DST/sepolicy.rule" "$MOD_DST/system.prop"
  ui_print "- Addon module installed to $MOD_DST"
else
  ui_print " "
  ui_print "- Skipping addon module (/data/adb/modules not mounted)"
fi
