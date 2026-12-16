"""用短 PCM 帧和本机 WebSocket 服务核对三个实时服务的四种协议。"""
import base64
import gzip
import json
import struct
import threading

from websockets.sync.server import serve

FIRST = b"\x12\x34" * 1600
LAST = b"\x56\x78" * 1600
PROFILES = [("soniox", "stt-rt-v5"), ("aliCloud", "paraformer-realtime-v2"),
            ("aliCloud", "qwen3-asr-flash-realtime"), ("doubaoRealtime", "volc.seedasr.sauc.duration")]


def handle(ws):
    service = int(ws.request.path[1:])
    model = PROFILES[service][1]

    def read():
        return ws.recv(timeout=7)

    def send(item):
        ws.send(json.dumps(item))

    def packet(text, final):
        data = gzip.compress(json.dumps({"result": {"text": text}}).encode())
        ws.send(bytes([0x11, 0x93 if final else 0x91, 0x11, 0]) + struct.pack(">iI", -1 if final else 1, len(data)) + data)

    if service == 0:
        cfg = json.loads(read())
        assert cfg["model"] == model and cfg["api_key"] == "fixture-secret" and cfg["sample_rate"] == 16000
        assert read() == FIRST
        send({"tokens": [{"text": "临时", "is_final": False}]})
        assert read() == LAST and read() == ""
        send({"tokens": [{"text": "完成", "is_final": True}], "finished": True})
    elif service == 1:
        cfg = json.loads(read())
        assert ws.request.headers["Authorization"] == "Bearer fixture-secret"
        assert cfg["header"]["action"] == "run-task" and cfg["payload"]["model"] == model
        send({"header": {"event": "task-started"}})
        for sample, text, final in [(FIRST, "临时", False), (LAST, "完成", True)]:
            assert read() == sample
            send({"header": {"event": "result-generated"},
                  "payload": {"output": {"sentence": {"text": text, "sentence_end": final}}}})
        assert json.loads(read())["header"]["task_id"] == cfg["header"]["task_id"]
        send({"header": {"event": "task-finished"}})
    elif service == 2:
        assert ws.request.headers["Authorization"] == "Bearer fixture-secret"
        assert json.loads(read())["type"] == "session.update"
        send({"type": "session.updated"})
        assert base64.b64decode(json.loads(read())["audio"]) == FIRST
        send({"type": "conversation.item.input_audio_transcription.text", "text": "临时"})
        assert base64.b64decode(json.loads(read())["audio"]) == LAST
        assert json.loads(read())["type"] == "input_audio_buffer.commit"
        assert json.loads(read())["type"] == "session.finish"
        send({"type": "session.finished"})
        send({"type": "conversation.item.input_audio_transcription.completed", "transcript": "完成"})
    else:
        assert ws.request.headers["X-Api-App-Key"] == "fixture-secret"
        assert ws.request.headers["X-Api-Access-Key"] == "test-token"
        assert ws.request.headers["X-Api-Resource-Id"] == model
        cfg = read()
        assert cfg[:4] == b"\x11\x10\x10\0" and json.loads(cfg[8:])["audio"]["rate"] == 16000
        assert read()[8:] == FIRST
        packet("临时",False)
        assert read()[8:] == LAST and read()[1] == 0x22
        packet("完成",True)


def start(env, profiles):
    server = serve(handle, "127.0.0.1", 0)
    env["RCODE_WS_TEST_PORT"] = str(server.socket.getsockname()[1])
    threading.Thread(target=server.serve_forever, daemon=True).start()
    for i, (wire, model) in enumerate(PROFILES):
        key = "fixture-secret | test-token" if wire == "doubaoRealtime" else "fixture-secret"
        profiles.append(dict(id="realtime-"+str(i), name=wire, base="codex-cli", wire="tools."+wire,
                             url="https://example.invalid", key=key, models=[model]))
    return server


def check(client, folder):
    work=client(folder,"local")
    work.setting("toolbox.speech","cloud")
    for i,(wire,model) in enumerate(PROFILES):
        work.setting("toolbox.voiceAgent","realtime-"+str(i))
        work.setting("toolbox.voiceModel",model)
        voice=client(folder,"tool:voice")
        voice.sock.settimeout(15)
        assert json.loads(voice.prefs[0][1])["toolbox.realtime"]==wire
        voice.send("cloudBegin",seq=i+1,ver=voice.prefs[1][4])
        voice.send("cloudChunk",None,None,None,FIRST,seq=i+1)
        assert voice.receive("partial")[0][1]=="临时"
        voice.send("cloudChunk",None,None,None,LAST,seq=i+1)
        voice.send("cloudEnd",seq=i+1)
        while True:
            reply=voice.receive()[0]
            if reply[0]=="partial":
                continue
            assert reply[:2]==["transcript","完成"],reply[:2]
            break
        voice.close()
        print(wire,model,"实时结果、音频帧及最终结果通过")
    work.close()
