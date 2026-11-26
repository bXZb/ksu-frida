SKIPUNZIP=1

MODULE_ID=@MODULE_ID@
RUNTIME="$MODPATH/runtime"
LEGACY=/data/local/tmp/libsec
PREVIOUS="/data/adb/modules/$MODULE_ID/runtime"

if [ "$ARCH" != "arm" ] && [ "$ARCH" != "arm64" ] && [ "$ARCH" != "x86" ] && [ "$ARCH" != "x64" ]; then
  abort "! Unsupported platform: $ARCH"
else
  ui_print "- Device platform: $ARCH"
fi

ui_print "- Extracting module files"
unzip -o "$ZIPFILE" -x 'META-INF/*' -d "$MODPATH" >&2

mkdir -p "$MODPATH/zygisk"
if [ -d "$MODPATH/lib" ]; then
  for so in "$MODPATH/lib"/*.so; do
    [ -f "$so" ] || continue
    mv -f "$so" "$MODPATH/zygisk/$(basename "$so")"
  done
  rm -rf "$MODPATH/lib"
fi

ui_print "- Preparing runtime directory"
mkdir -p "$RUNTIME"

copy_if_missing() {
  name="$1"
  src="$2"
  if [ ! -f "$RUNTIME/$name" ] && [ -f "$src/$name" ]; then
    cp -f "$src/$name" "$RUNTIME/$name"
  fi
}

if [ -d "$PREVIOUS" ] && [ "$PREVIOUS" != "$RUNTIME" ]; then
  ui_print "- Keeping the installed runtime"
  copy_if_missing config.json "$PREVIOUS"
  copy_if_missing libsecmon.so "$PREVIOUS"
  copy_if_missing libsecmon.config.so "$PREVIOUS"
fi

if [ -d "$LEGACY" ]; then
  ui_print "- Moving /data/local/tmp/libsec into the module"
  copy_if_missing config.json "$LEGACY"
  copy_if_missing libsecmon.so "$LEGACY"
  copy_if_missing libsecmon.config.so "$LEGACY"
  rm -rf "$LEGACY"
fi

if [ ! -f "$RUNTIME/config.json" ]; then
  ui_print "- Writing empty target list"
  printf '%s\n' '{ "targets": [] }' > "$RUNTIME/config.json"
elif grep -q '/data/local/tmp/libsec' "$RUNTIME/config.json"; then
  ui_print "- Rewriting library paths into the module runtime"
  sed -i "s#/data/local/tmp/libsec#/data/adb/modules/$MODULE_ID/runtime#g" "$RUNTIME/config.json"
fi

DEFAULT_GADGET_CFG='{"interaction":{"type":"listen","address":"127.0.0.1","port":27042,"on_load":"resume"}}'
if [ ! -f "$RUNTIME/libsecmon.config.so" ]; then
  ui_print "- Writing default gadget config"
  printf '%s\n' "$DEFAULT_GADGET_CFG" > "$RUNTIME/libsecmon.config.so"
fi

if [ ! -f "$RUNTIME/libsecmon.so" ]; then
  ui_print "! No gadget installed. Use WebUI or copy a .so to:"
  ui_print "  $RUNTIME/libsecmon.so"
fi

set_perm_recursive "$MODPATH/zygisk" 0 0 0755 0644
set_perm_recursive "$RUNTIME" 0 0 0755 0644
set_perm "$MODPATH/uninstall.sh" 0 0 0755
set_perm "$MODPATH/module.prop" 0 0 0644
