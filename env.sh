# usage: . ./env.sh
# set IDF_PATH if ESP-IDF is not in ~/esp/esp-idf
[ -d "$HOME/esp/pybin" ] && export PATH="$HOME/esp/pybin:$PATH"
. "${IDF_PATH:-$HOME/esp/esp-idf}/export.sh"
