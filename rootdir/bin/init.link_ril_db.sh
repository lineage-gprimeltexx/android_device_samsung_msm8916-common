#!/vendor/bin/sh
# The legacy Samsung RIL reads these names in the old provider directory.
# Leave existing files and all app ownership and permissions untouched.
src=/data/user_de/0/com.android.providers.telephony/databases
dst=/data/data/com.android.providers.telephony/databases
[ -d "$src" ] && [ -d "${dst%/*}" ] || exit 0
[ -d "$dst" ] || mkdir -m 0700 "$dst" || exit 1
for name in telephony.db nwk_info.db; do
    [ -f "$src/$name" ] || continue
    [ ! -e "$dst/$name" ] && [ ! -L "$dst/$name" ] || continue
    ln -s "$src/$name" "$dst/$name" || exit 1
done
