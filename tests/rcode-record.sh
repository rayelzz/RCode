#!/bin/bash
# 只录制测试窗口的纯色区域，用系统 AVFoundation 检查录制与暂停。
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
xcrun clang -fobjc-arc -Isrc -Ithird_party/libuv/include tests/rcode-record.m src/os/tool_region_mac.m src/os/tool_player_mac.m src/base/util.c \
    build-dev/third_party/libuv/libuv.a -framework Cocoa -framework AVFoundation -framework ImageIO -framework CoreImage -framework CoreMedia -framework CoreVideo -framework ScreenCaptureKit -o "$work/record"
movie=$("$work/record" "$work" "$@")
test -s "$movie"
python3 - "$movie" <<'PY'
import json,subprocess,sys
meta=json.loads(subprocess.check_output(["ffprobe","-v","error","-show_streams","-of","json",sys.argv[1]]))
streams=meta["streams"]
assert len(streams)==(3 if sys.argv[1].endswith("fixture.mov") else 1)
v,=[s for s in streams if s["codec_type"]=="video"]
assert v["width"]<=336 and v["height"]<=216
t=float(v["duration"])
colors=subprocess.check_output(["ffmpeg","-v","error","-i",sys.argv[1],"-vf","fps=10,scale=1:1:flags=area","-pix_fmt","rgb24","-f","rawvideo","-"])
frames=list(zip(*[iter(colors)]*3))
print("成片",v["width"],v["height"],"秒数",t,"色块",frames[:2],frames[-2:])
assert .75<t<1.85 and len(frames)>6
assert any(b>r+40 and b>g+40 for r,g,b in frames)
assert any(g>r+40 and g>b+40 for r,g,b in frames)
assert not any(r>g+80 and r>b+80 for r,g,b in frames)
PY
if [ -z "${1:-}" ]; then
    python3 - "$work" <<'PY'
from pathlib import Path
import json,subprocess,sys
def inspect(path):
    return json.loads(subprocess.check_output(["ffprobe","-v","error","-select_streams","v:0","-show_streams","-of","json",str(path)]))["streams"][0]
root=Path(sys.argv[1])
original=float(inspect(root/"fixture.mov")["duration"])
corner=subprocess.check_output(["ffmpeg","-v","error","-i",str(root/"fixture.mov"),"-frames:v","1","-vf","crop=8:8:146:88,scale=1:1:flags=area","-pix_fmt","rgb24","-f","rawvideo","-"])
assert min(corner)>225,corner
print("画中画区域通过")
def audio_tracks(name):
    tracks=json.loads(subprocess.check_output(["ffprobe","-v","error","-show_streams","-of","json",str(root/name)]))["streams"]
    return [a for a in tracks if a["codec_type"]=="audio"]
assert not audio_tracks("silent.mp4") and not audio_tracks("out.gif")
assert len(audio_tracks("out.mp4"))==1
audio=float(audio_tracks("out.mp4")[0]["duration"])
video=float(inspect(root/"out.mp4")["duration"])
assert abs(original-1.3)<.02 and abs(audio-video)<.1,(original,audio,video)
import array,math
def power(name):
    data=subprocess.check_output(["ffmpeg","-v","error","-i",str(root/name),"-vn","-f","f32le","-ac","1","-ar","8000","-"])
    frames=array.array("f",data)
    def tone(freq):
        # 每 20 毫秒独立计算，切片之间不要求同相。
        sums=0
        for i in range(0,len(frames)-160,160):
            section=frames[i:i+160]
            sums+=sum(sum(v*fn(2*math.pi*freq*j/8000) for j,v in enumerate(section))**2 for fn in (math.sin,math.cos))
        return sums
    return [tone(f) for f in (440,880,1200)]
a,b,gap=power("out.mp4")
assert a>50 and b>50 and gap<min(a,b)*.04,(a,b,gap)
a,b,gap=power("fast.mp4")
assert a>30 and b<a*.07 and gap<a*.07,(a,b,gap)
print("两轨混音、单轨静音、无声视频、暂停区间和音画时长通过")
for fmt,codec in [("mp4","h264"),("gif","gif")]:
    out=inspect(root/("out."+fmt))
    assert out["codec_name"]==codec and .1<original-float(out["duration"])<.42,(original,out)
    fast=inspect(root/("fast."+fmt))
    assert abs(float(out["duration"])/2-float(fast["duration"]))<.12,(out,fast)
    print("裁剪导出",fmt,out["duration"],"秒，2 倍速",fast["duration"],"秒")
PY
fi
