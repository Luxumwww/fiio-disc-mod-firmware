# 独占：本 worker 已拿到锁，清掉上一轮遗留的 syncthing 实例（孤儿进程）
# 否则两个实例同时跑（各 15~22MB anon）会把 120MB 内存挤到 OOM
for stale in $(ps | awk '/[s]yncthing-disc2/ {print $1}'); do
    kill -TERM "$stale" 2>/dev/null
done
