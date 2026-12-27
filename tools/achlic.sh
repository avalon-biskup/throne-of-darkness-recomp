# usage: achlic.sh FOLDER : the licences of Recomp Achievements and what it uses
set -e
R=third_party/rl-achievements
cp $R/LICENSE "$1/RecompAchievements-LICENSE.txt"
cp $R/sdk/third_party/rcheevos/LICENSE "$1/rcheevos-LICENSE.txt"
cp $R/sdk/third_party/cjson/LICENSE "$1/cJSON-LICENSE.txt"
