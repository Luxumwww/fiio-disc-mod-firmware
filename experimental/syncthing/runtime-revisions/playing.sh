# 修改说明：mq_player 即使空闲也会把 DAC 播放流（pcmC0D3p）常驻在 RUNNING 并持续喂静音，
# 只用 ALSA 状态判定会把"空闲"当成"正在播放"，导致同步 worker 永远停在 stage 4，同步模式无法启动。
# 改为只认真实播放意图：蓝牙播放上报 / DSP 通道激活。
playing() {
    for f in "$run/bt-playback.state" "$run/audio-dsp.state"; do
        [ -r "$f" ] || continue
        while IFS='=' read -r k v; do
            case $k in
                intent) [ "${v:-0}" -ne 0 ] && return 0 ;;
                remote_state) [ "${v:-0}" -gt 0 ] && return 0 ;;
                pure_mask|bt_mask|usbdac_mask|dlna_mask) [ "${v:-0}" -ne 0 ] && return 0 ;;
            esac
        done < "$f"
    done
    return 1
}
