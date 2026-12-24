# Check rooms from home and make a picture of the leaning views: bash tools/rooms.sh out.png room...
o=$1; shift
echo $* | tr ' ' '\n' | xargs -P 6 -n 1 bash tools/view_one.sh | sort -V | grep -v "wrong=0 wrong-on-actors=0"
a=; for r in $*; do n=$(printf %03d $r); grep -H "^room" output/view/err_$n.txt; a="$a output/view/r${n}_left.png output/view/r${n}_right.png"; done
/c/Python314/python tools/sheet.py $o 4 0.5 $a
