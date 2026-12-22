"""替换测试进程的 curl。仅检查合成输入，独立重算签名，不访问外网。"""
import datetime
import hashlib
import hmac
import json
import pathlib
import sys
import urllib.parse


def sha(s):
    return hashlib.sha256(s.encode()).hexdigest()


def sign(seed, *parts):
    key=seed.encode()
    for segment in parts:
        key=hmac.digest(key,segment.encode(),"sha256")
    return key.hex()


def response(cfg):
    path=pathlib.Path(cfg)
    assert path.stat().st_mode & 0o777 == 0o600
    values={}
    headers={}
    for line in path.read_text().splitlines():
        key,sep,value=line.partition(" = ")
        if not sep or not value.startswith('"'):
            continue
        value=json.loads(value)
        if key=="header":
            name,data=value.split(": ",1)
            headers[name.lower()]=data
        else:
            values[key]=value
    url=urllib.parse.urlsplit(values["url"])
    data=values["data-raw"]
    assert values["request"]=="POST"
    text="fixture 你好 + & $ ? 1234567890 𠮷"
    manual="manual" in data
    if manual: text="manual "+text
    if url.hostname=="api-free.deepl.com":
        assert headers["authorization"]=="DeepL-Auth-Key key:fx"
        assert json.loads(data)=={"text":[text],"target_lang":"ZH-HANS",**({"source_lang":"EN"} if manual else {})}
        return {"translations":[{"text":"deepl"}]}
    if url.hostname=="translation.googleapis.com":
        assert headers["x-goog-api-key"]=="key"
        assert json.loads(data)=={"q":[text],"target":"zh-CN","format":"text",**({"source":"en"} if manual else {})}
        return {"data":{"translations":[{"translatedText":"google"}]}}
    if url.hostname=="api.cognitive.microsofttranslator.com":
        assert headers["ocp-apim-subscription-key"]=="key" and headers["ocp-apim-subscription-region"]=="westus"
        assert json.loads(data)==[{"Text":text}] and "to=zh-Hans" in url.query
        assert urllib.parse.parse_qs(url.query).get("from")==(["en"] if manual else None)
        return [{"translations":[{"text":"microsoft"}]}]
    if url.hostname in ("openapi.youdao.com","fanyi-api.baidu.com"):
        form={k:v[0] for k,v in urllib.parse.parse_qs(data).items()}
        assert form["q"]==text and form["from"]==("en" if manual else "auto")
        if "appid" in form:
            assert form["sign"]==hashlib.md5(("key"+text+form["salt"]+"secret").encode()).hexdigest()
            return {"trans_result":[{"dst":"baidu"}]}
        short=text[:10]+str(len(text))+text[-10:]
        assert form["sign"]==sha("key"+short+form["salt"]+form["curtime"]+"secret")
        return {"translation":["youdao"]}
    if url.hostname=="tmt.tencentcloudapi.com":
        assert json.loads(data)["Source"]==("en" if manual else "auto")
        stamp=headers["x-tc-timestamp"]
        day=datetime.datetime.fromtimestamp(int(stamp),datetime.timezone.utc).strftime("%Y-%m-%d")
        body=sha(data)
        keys="content-type;host;x-tc-action"
        hashed=sha(f"POST\n/\n\ncontent-type:application/json; charset=utf-8\nhost:{url.hostname}\nx-tc-action:texttranslate\n\n{keys}\n{body}")
        sig=sign("TC3secret",day,"tmt","tc3_request",f"TC3-HMAC-SHA256\n{stamp}\n{day}/tmt/tc3_request\n{hashed}")
        assert headers["authorization"].endswith("Signature="+sig)
        return {"Response":{"TargetText":"tencent"}}
    assert url.hostname=="translate.volcengineapi.com"
    assert json.loads(data).get("SourceLanguage")==("en" if manual else None)
    stamp=headers["x-date"]
    day=stamp[:8]
    body=sha(data)
    keys="content-type;host;x-content-sha256;x-date"
    hashed=sha(f"POST\n/\n{url.query}\ncontent-type:application/json\nhost:{url.hostname}\nx-content-sha256:{body}\nx-date:{stamp}\n\n{keys}\n{body}")
    sig=sign("secret",day,"cn-north-1","translate","request",f"HMAC-SHA256\n{stamp}\n{day}/cn-north-1/translate/request\n{hashed}")
    assert headers["authorization"].endswith("Signature="+sig)
    return {"TranslationList":[{"Translation":"volcengine"}]}


if __name__=="__main__":
    assert sys.argv[1]=="-K"
    print(json.dumps(response(sys.argv[2])))
    print("200",end="")
